# 采样协议 edgescope/1

一行一条 UTF-8 JSON。seq 从 1 开始，mono_ms 为目标机单调时间，不能当作日历日期。--interval-ms 可设为 250 到 60000。--pipe 供父进程使用，输入关闭或收到任何字节即结束。跨 SSH 重新连接会建立新进程和差分基线。

## Linux

- linux.cpu_pct 为所有核忙碌 tick 增量除以总 tick 增量。idle 和 iowait 计入非忙碌，guest 不重复相加。cores 的 id 取实际 CPU 编号，mhz 先读 scaling_cur_freq。switches_s 为全系统每秒上下文切换数。
- memory 使用 KiB。系统已用内存按 MemTotal 减 MemAvailable 估算。thermal 列出实际热区，毫摄氏度换算为摄氏度。
- disks 为 /sys/block 和 /proc/diskstats 交集中的整盘，跳过 loop 和 ram。读写扇区按 512 字节换算为 B/s。设备可能有分层映射，不直接求和。network 含回环，读 /proc/net/dev 的收发字节。
- target.items 逐项包含 process 和 threads。CPU 以一核 100% 计算，多线程进程可超过 100%。RSS 仅在进程级提供，多个进程的共享页可能重复。minor_faults_s、major_faults_s 是每秒缺页次数。
- 进程和线程使用路径及 /proc/PID/stat 的 starttime 标识，防止 PID 复用时跨实例差分。线程 running_ms_s 与 runnable_wait_ms_s 来自 schedstat 前两列，分别代表每秒实际运行和可运行队列等待的毫秒数。后者不包含设备阻塞，内核可能未启用等待统计，单个零值不能证明没有延迟。
- 首次读数、计数倒退、时差非正或节点缺失返回 null 或空列表。进程名以原始字节转义，不读取命令行和环境变量。

## Rockchip

rockchip 为 null 时使用通用 Linux 视图。启动时从设备树 compatible 判断平台，每次采样重新枚举 devfreq 和 ISP，不要求固定总线地址。

`host.platform` 报告选中的采集适配器及可识别的 compatible。`rockchip.available` 是当次可见的节点或有效读数。false 可能源于权限或设备状态，不代表板卡没有该硬件。见[专项诊断](diagnostics.md)。

| 字段 | 数据来源与限制 |
| --- | --- |
| clocks | /sys/class/devfreq 下的设备名与 cur_freq，Hz 转 MHz。DMC、RKVENC、RKVDEC 等只报时钟。仅在 --gpu-busy 下读取 GPU 的 device/utilisation，默认 busy_pct 为 null。 / GPU utilisation requires --gpu-busy. Missing is null. |
| npu | /sys/kernel/debug/rknpu/load 提供的单个或分核心百分数。仅接收 0 到 100，未知格式留空。不能用 devfreq/load 直接替代。 |
| rga_pct、rga_driver | 仅读取可用的 rkrga/load 明确百分数和 driver_version。没有百分数时不推算利用率。 |
| isp | /proc/rkisp 或 rkisp-virN 文本中 mainpath、selfpath 输出计数、分辨率与累计 frameloss。按节点和通路区分。首样本、分辨率或格式变化、序号或丢帧计数下降时不显示差分帧率。 |

ISP 输出属于驱动层。不能由此推算主程序完成帧率、推理速度或视频实际解码帧率。驱动缺失节点、权限不足和格式异常时不自行提升权限。

## P05 调度事件

独立的 trace/main.cpp 通过 perf_event_open 订阅每个初始线程的 PERF_RECORD_SWITCH。参数必须同时指定 PID 或 TID 及持续时间 100 到 60000 ms。按启动 tick 检查身份。最多 64 个线程，每个线程映射 1 个元数据页和 4 个数据页。未跟踪后创建的线程、子进程和其它任务。内核不支持或拒绝时返回 2，不改变系统设置。只应在获准的测试任务上启用。

edgescope/switch/1 按线程给出单调纳秒字符串 mono_ns、PID、TID、start_ticks、CPU、方向和抢占标志。跨线程按事件时间排序。out 到下次 in 是离核运行间隔，包含可能的就绪等待和设备阻塞，无法细分原因。不能把未标记抢占的切出全部归为 I/O。末条 edgescope/trace-end/1 包含停止原因、线程数、事件量及内核已报告的丢失数。丢失或输出失败返回非零。缺少结束记录视为不完整。

每个线程的订阅由文件描述符持有。正常到期、SIGINT、SIGTERM、目标退出及初始化异常关闭映射和描述符。程序不创建 tracefs 实例或全局探针。请用可及时消费的输出端，阻塞的下游可能延长退出时间并造成丢样。

## P06 可选业务快照

web/camera.mjs 在开发机独立解析 schema_version 2 和 3。服务实例按十进制字符串处理，录像进程、epoch、generation 变化或计数回退重置基线。主路处理速率和检测接受速率取相隔 0.4 至 5.5 秒的 sent_ns 差分。主路序号缺口、驱动丢帧、编码失败与归还失败分别显示。

检测年龄按同一结果的 source_ns、ready_ns、accept_ns 复核。接受年龄不超过 200 ms，结果超过 2 秒或检测状态异常时留空。卷空间超过 20 秒时隐藏。工具按设备单调时钟粗对齐两路最近快照，没有逐帧同步。P09 起纳秒时间戳保留十进制整数，按 BigInt 相减，时长再换算为毫秒。未开启的 RKNN 分段探针不能由快照还原。

## P07 比较和时间线

前端与命令行共享 web/public/stats.mjs。看板输入采用 EdgeScope 导出的未加引号 CSV。只读取数值列，有效的 0 参与统计，空值独立计数。每个 session 内 seq 和 mono_ms 必须递增。文件最多 16 MiB、10 万条记录。调度输入按 TID 与启动时间配对，用整数纳秒相减。不同线程不配对，首尾没有边界的片段不计入，缺结束记录或已有丢失则拒绝。快照时间线只连接同一结果源帧、就绪和接受的三个时间戳。缺少上游时间戳时不推算其组成。

按有效样本升序，P95 取第 ceil(0.95 × N) 项。比较输出均值、P50、P95、P99、最大值的 B − A 以及相对 |A| 的百分数。支持按 metric:stat:lower 或 higher:允许回退百分数:最低样本数 指定规则，重复 --rule 可指定最多 32 个不同的指标与统计量组合。只有超过阈值判超限，恰好相等仍通过。进程退出码 0 为正常报告或符合规则，1 为超限，2 为输入错误，3 为没有已知超限且有指标缺失、样本不足或基线为零。规则只对所选指标生效。

快照 P95 按采样点计，不代表逐帧 P95。调度统计按完整区间计，属于不同分母。程序不会自动判断负载、采样频率和设备是否可比。短窗口尾分位可能等于最大值。
