# EdgeScope P38 板端与内核源码导读

从一帧录像出发。相机主路约 30 fps，每帧预算约 33.3 ms。某一帧晚了 80 ms，整机 CPU 却不高。要判断线程在哪段时间没有推进，先分清每个观测点能回答的问题。本文到板端一条样本生成为止。

## 先画清数据和观测的边界

```text
业务数据
    ISP 主路 → V4L2 缓冲 → MPP 编码 → H.264 ┬→ 预录环 → 异步写入 → 自动交付
                                            └→ 预览环 → 分客户端发送 → 内核 TCP
    ISP 副路 → RGA → RKNN → 结果匹配 → 触发判定

板端观测
    Linux 内核统计 ── procfs / sysfs / debugfs ──→ System、Rockchip、BSP
    录像进程 ── progress ──→ 监督进程 ── 本机套接字 ──→ camera
    录像进程 ── 两份 memfd 状态 ──────────────────→ diagnostics
    内核 TCP ── socket inode / sock_diag ───────→ tcp
                                                    ↓
                                单调时钟、差分、有效性校验、自身开销
                                                    ↓
                                        每个采样周期一行 JSON

独立短时诊断
    perf_event_open → 上下文切换、硬件计数器
    tracefs → 用户函数边界、调度、驱动提交与系统调用返回
```

正式采集器是板上的 C++17 用户态进程。它不占用相机视频节点，不从主路取走待编码的 buffer。相机服务本身负责产生业务状态。内核负责调度、设备驱动、套接字及性能事件。三者可以分别验证。

## 第一层　内核怎样留下可读数据

### 1.1 CPU 的 25% 是怎样来的

Linux 在进程运行、调度和中断处理时把时间计到相应类别。RK3568 SDK 的 `kernel/sched/cputime.c` 负责相关记账，`fs/proc/stat.c::show_stat` 汇总各 CPU 的 `kcpustat_cpu(i).cpustat[]`，以用户态时钟单位导出。读取 `/proc/stat` 时内核生成文本。这个路径不需要守护进程不断往磁盘写统计日志。

[System::cpu](../agent/system.cpp) 读取前八列。以下是用于解释公式的测试数据。

| 采样 | user | nice | system | idle | iowait | irq | softirq | steal |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| A | 20 | 0 | 0 | 80 | 0 | 0 | 0 | 0 |
| B | 45 | 0 | 0 | 155 | 0 | 0 | 0 | 0 |

按本工具口径，忙时间包括 user、nice、system、irq、softirq 和 steal。其余时间取 idle 和 iowait。guest 已包含在 user 等字段中。A 到 B 忙了 25 个单位，余下 75 个单位，所以该窗口的整机占用为 25 / (25 + 75) = 25%。如果四核中有一核一直繁忙，其余三核空闲，整机也约为 25%。一个关键线程完全可以在此时达到自身的单核上限。

[System::delta](../agent/system.cpp) 与 [rate](../agent/files.hpp) 先按键保存上次累计值，再除以实际采样秒数。CPU 的两项速率相除时，时间会约掉。上下文切换速率直接保留时间分母。假设 ctxt 增加 80 次，间隔 1 秒就是 80 次/秒，间隔 2 秒就是 40 次/秒。首样本没有基线、计数倒退、间隔非正时缺测。瞬时值如可用内存首样本就可读。[测试入口](../tests/unit.cpp)

### 1.2 线程何时真正用上 CPU

| 问题 | 内核接口 | 板端换算 |
| --- | --- | --- |
| 本服务包含哪些进程 | systemd 对应 cgroup 的 cgroup.procs | 按 unit 定位，再核对进程生存期 |
| 进程用了多少 CPU | /proc/PID/stat | utime 与 stime 的增量除以每秒时钟单位和实际秒数，按单核计，多线程可超过 100% |
| 线程运行了多久、排队多久 | /proc/PID/task/TID/schedstat | 运行与可运行等待的纳秒差分换成 ms/s |
| 主动和非主动切换 | 各 TID 的 status | 分线程计数，不能拿进程主线程代表全体 |
| 常驻和分摊内存 | stat、smaps_rollup | RSS 看驻留页，PSS 按共享关系分摊，后者按需读取 |
| 文件与设备资源 | fd、fdinfo、limits | 观察文件描述符增长与分类，结合身份去重，不能把 FD 数直接换成独立物理页数 |

[进程与线程](../agent/system.cpp)用路径加 start_ticks 作为基线键，避免 PID 复用接上旧进程的计数。[资源](../agent/resources.hpp)和[内存汇总](../agent/rollup.hpp)各自管理较慢的读取。CPU 时间有三种分母，整机看所有核，进程看一个核，NPU 负载由设备驱动定义。

回到开头的 80 ms。线程可能在运行，可能已经就绪却排不到核，也可能在等设备。schedstat 的可运行等待只累计第二种。低 CPU、低排队仍可能有很长的睡眠。若要对上具体一次等待，要继续看第六层。

## 第二层　RK3568 设备与驱动

[Rockchip](../agent/rockchip.cpp) 从设备树 compatible 的 NUL 分隔列表识别 SoC，再分别检查运行时节点。节点不存在或读不到时保留可用性信息。设备型号本身不足以证明某个指标可读。

| 入口 | 观察量 | 容易误读的地方 |
| --- | --- | --- |
| /sys/kernel/debug/rknpu/load | 驱动导出的 NPU 负载 | 繁忙比例不能直接换算为检测结果年龄 |
| /proc/rkisp-vir* | mainpath、selfpath 的 frame 和 frameloss | 保持节点、格式和尺寸一致再差分，分开看主副路 |
| /sys/class/devfreq | 当前设备频率 | 频率描述工作点，不能代表实际忙碌比例 |
| /sys/kernel/debug/rkrga/load 或 /proc/rkrga/load | RGA 负载 | 节点与文本格式随 BSP 变化 |
| /sys/class/thermal、/proc/meminfo | 温度、可用内存、Dirty、Writeback、CMA | Dirty 上升提供写回压力线索，不能单独证明某一段录像写慢 |
| /sys/bus/i2c/devices、/sys/class/video4linux、/proc/interrupts | [BSP 清单](../agent/bsp.cpp)与相关 IRQ | 枚举设备与中断只说明内核侧所见，是否持续出帧还要核对帧计数 |

基础模式保留可读的 NPU 负载，跳过 ISP 统计、RGA 和常规 devfreq 遍历。devices 或完整模式再读这些节点。GPU utilisation 单独选择，源码记录了该板一次读取可能睡眠约 100 ms 的原因。不能由线程占用很低推断这一读取没有代价。

## 第三层　为什么只有相机进程知道“录成功了”

内核知道某个线程写了多少数据，但不了解业务里一个事件需要哪些文件、何时算完整。项目把语义放在最先知道结果的进程里，再交给监控读取。

1. 录像进程 evrec 从采集、编码、检测和写入路径汇总累计进度。相机仓库 [channel.c](https://github.com/Ericsunny/rk3568-camera-driver/blob/f4f0fc3fcb06a8563088274cd53c6338538ee067/src/health/channel.c) 使用非阻塞 SOCK_SEQPACKET 发送状态。在通道暂时写不进去时保持最新状态，采集线程无需为每条监控消息等待。
2. [监督进程](https://github.com/Ericsunny/rk3568-camera-driver/blob/f4f0fc3fcb06a8563088274cd53c6338538ee067/src/service/supervisor.cpp)接收进度，加入扫描、队列、交付和错误计数，再通过 [本地状态接口](https://github.com/Ericsunny/rk3568-camera-driver/blob/f4f0fc3fcb06a8563088274cd53c6338538ee067/src/health/status.h)发布快照。AF_UNIX 限定本机通信，SOCK_SEQPACKET 保留每次发送的消息边界。
3. [camera.cpp](../agent/camera.cpp)按监督进程身份接收快照，验证对端、版本、结构长度、实例和时间。常规采集拒绝 closing、生产者无效或过旧的快照。旧 v2 兼容入口有自己的接受规则。
4. 需要连接和写入详情时，[diagnostics.cpp](../agent/diagnostics.cpp)在目标进程 FD 中寻找 rkcam-preview-v1 与 rkcam-evw-v1。memfd 是可通过文件描述符访问的内存文件。这里存放状态。采集器先用 O_PATH 固定对象，再核对名称、类型、大小和所有者，前后读取序列号验证内容一致。最多尝试四轮。这样即使 FD 被复用，也不会误打开摄像头设备。

**一次事件如何对账。** admitted 表示写入请求被接受，opened 表示文件已打开，sealed 表示完成原始片段封口，pending 和 queued 描述待处理与排队状态，delivered 记录交付成功。还需查最终回执及文件。多个计数非零并不意味着指向同一个事件，要核对实例、事件号、分段和时序。

[同板隔离回放](../evidence/2026-12-15-p38-event-preview/README.md)复用了历史真人事件。第 03 轮生产者先退出，常规采集没看到交付增长，日志和回执确认已交付。第 04 轮追加 200 帧后续输入，不写入已经封口的文件。55 个有效样本中，29 个尚未排队，21 个 pending 和 queued 为 1，最后 5 个 delivered 为 1 且队列清空。两轮最终 MP4 均有 226 帧。这里的核心经验是**未知、零和失败要分别处理**。

## 第四层　从一个 RTSP 客户端追到内核 TCP

先问一个范围更小的问题。预览环的 evict 每 5 秒增加 150，谁丢了帧？[现场记录](improvement/p38-stable.md)里，零观众时写入也增加了 150，环仍保留 30 帧。只有客户端游标落在最旧帧之前，才说明该连接有未读画面被覆盖。先看每连接的 evict、skip、lag，再看套接字。

[agent/tcp.cpp](../agent/tcp.cpp) 的数据路径如下。

1. 客户端快照给出 FD，例如 24。这个号码只在所属进程内有意义。从 `/proc/PID/fd/24` 读到 `socket:[inode]`，再检查采集器和目标位于同一网络命名空间。
2. 在 `/proc/self/net/tcp` 或 tcp6 按 inode 找已建立的连接，取发送队列字节数。一行反映内核套接字的发送状态。只凭队列变大无法区分接收端慢读、网络传输问题和短时突发。
3. 显式启用 tcp 时，采集器用 AF_NETLINK 和 NETLINK_SOCK_DIAG 请求 INET_DIAG_INFO。内核的 inet_diag 处理 Internet 套接字诊断，tcp_diag 补充 TCP 协议字段。SDK 的 `net/ipv4/tcp_diag.c::tcp_diag_get_info` 调用 `net/ipv4/tcp.c::tcp_get_info` 填充 tcp_info。由此可在进程外查询，目标程序无需为采集器传出自己的套接字 FD。
4. 按内核实际返回的结构长度解析 RTT、拥塞窗口、累计重传、未发送字节等。读取后复核进程起始时间和 socket inode。连接或播放代次变化时重建基线。重传总数从 12 增至 15 才能说这个窗口新增 3 次。重连后首次看到 15，不能当作新增 15。
5. 没有对应模块时保留 proc 队列，缺少的 TCP 信息保持空值。拒绝访问、接口缺失与内核回复短也分开记录。[P36 核对](improvement/p36-validation.md)中，#68 临时加载 inet_diag.ko 与 tcp_diag.ko 后有 6 个已关联样本，RTT 为 2.163–4.441 ms，5 个有效重传增量为零。该记录只代表当次受控窗口。

两个 .ko 来自 Linux 网络诊断子系统，属于可选依赖。EdgeScope 不主动安装、装卸模块。用户态查询到期和内核模块卸载是两个动作。当前正式部署中，板端 edgescope-packets 用于离线分析已有摘要，常驻进程没有启动抓包。[角色清单](improvement/p38-release.md)

## 第五层　怎样把不同频率的读取放进同一采样周期

先读 [main.cpp](../agent/main.cpp) 的采样循环，再读 [modules.hpp](../agent/modules.hpp) 和 [cost.hpp](../agent/cost.hpp)。

| 模式 | 每轮做什么 | 开销控制 |
| --- | --- | --- |
| 基础 | 整机 CPU、内存、温度、可读 NPU 负载，按目标读取进程与相机概况 | 默认 1 秒，基础温度缓存 5 秒，不逐帧遍历所有线程和 FD |
| 限时详情 | 只解析所选模块，如 threads、switches、io、clients、tcp、devices | 默认 30 秒，允许 1–60 秒，到期回基础。相机健康异常时可提前退回 |
| 完整采样 | 恢复每核、设备、线程及自适应相机细节 | 显式选择，单独的 tcp、GPU 繁忙度和主动探针仍按各自开关控制 |
| 独立诊断 | 指定任务的 perf 事件或一次相机计时窗口 | 独立进程、有限时间、独占主动诊断名额 |

主循环以 steady_clock 计时。每轮将截止时间推进一个周期。若一次读取太慢，计 overruns 并从当前时刻重新安排下一次，避免立刻反复补采。基础采样间隔与视频帧间隔相互独立，1 秒拍一次快照也能由累计完成帧数计算吞吐，但仅凭两次快照无法还原其中某一帧的处理时长。

单轮按 Linux、芯片、可选 BSP、相机、可选 TCP 和 observer 的次序汇总。各模块在同一轮中依次读取，时间上有先后。启用相机详情时，健康异常、预录未就绪、限流、缺口、超龄、编码或归还错误会触发 shed。下一轮释放 TCP 采样状态、重建基础 System，差分项需要重新积累样本。多读者显式选择[本机共享](../agent/share.cpp)时可以共用一个基础生产者。

**观测器自身也要计量。** CLOCK_PROCESS_CPUTIME_ID 统计采集器消耗的 CPU 时间，wall_us 记录各段耗去的实际时间。某段读取花 100 ms，其中大部分在睡眠，CPU 开销可能很小，但仍可能拖慢下一次采样。还要看 RSS、峰值、输出字节与超期次数。板端最后将可用值、空值和状态合成一条 `edgescope/1` 样本。

## 第六层　短时追踪一次长等待

**线程是否被切走。** [edgescope-trace](../trace/main.cpp) 通过 perf_event_open 订阅指定任务的上下文切换，mmap 内核事件环，读时间戳、线程与 CPU。另一个 PMU 模式成组读取 cycles 与 instructions。前者用于定位运行区间，后者用于观察执行工作量。任务变化、事件丢失或权限不足时应检查有效性。两种模式都显式指定目标和时长。

**切走后等的是什么。** [edgescope-timing](../timing/main.cpp) 针对可验证的相机工作进程，从 ELF 符号定位函数偏移，在私有 tracefs 实例按线程过滤。通过 uprobes 和返回探针标出 rga_scale_to、npu_infer、rknn_run、rknn_outputs_get 等函数边界。在支持的内核上，再把 rknpu_submit_ioctl、系统调用返回、sched_switch 和 sched_wakeup 按时间拼回去。[窗口计算](../timing/window.hpp)核对返回状态和事件配对。探针会增加开销，结束后要检查清理状态。[ActiveLease](../agent/active.hpp) 用同一网络命名空间内的抽象套接字名限制主动助手并发。

下面是教学时间线，假设已确认某次切出时线程进入睡眠。单位为 ms。

```text
 0   rknn_run 进入
 3   提交后线程睡眠并被切走
40   sched_wakeup，线程重新具备运行条件
45   sched_switch，线程实际上 CPU
48   rknn_run 返回
```

48 ms 的调用历时里，37 ms 是睡眠到唤醒，5 ms 是唤醒后排队。若其余区间一直在核上，实际运行约 6 ms。优化排队最多直接针对这 5 ms，不能把 48 ms 全部归给 CPU，也不能把 37 ms 直接写成 NPU 纯硬件执行时间。驱动等待、硬件完成、通知和调度边界需要各自的证据。

[P36 的一次 6 秒实测](improvement/p36-validation.md)中，82 次有效配对的 run 和 get 提交后等待按调用加权合计 37.274 ms。该值限于对应的成功样本，与上面例子的数字分开理解。

## 建议阅读顺序

1. 从 [CPU 统计](../agent/system.cpp) 到 [单元测试](../tests/unit.cpp)，先能解释首样本、计数回退和单核分母。
2. 跟 [相机快照](../agent/camera.cpp) 和 [事件回放 CSV](../evidence/2026-12-15-p38-event-preview/event/pass04.csv) 看 opened、sealed、pending、delivered 在何时改变。
3. 用 [每连接状态](../agent/diagnostics.cpp) 和 [TCP 测试](../tests/tcp.cpp) 解释为什么重连要重置基线。
4. 最后读 [计时窗口](../timing/window.hpp) 和 [计时测试](../tests/timing.cpp)，按事件先后拆开一次等待。

内核源码路径按项目使用的 Rockchip 4.19 SDK 树列出。节点格式、导出字段、内核配置和访问权限均可能随平台变化。换平台时先验证通用 Linux 层，再替换设备适配和业务快照。
