# 实现与复验记录

设计假设与实测分开记录。公开目录不保存设备访问配置、人员图像或原始进程清单。

## P01 · 独立采集核心

2026-12-13。相机面板依赖业务快照，未启动录像服务时无法单独看主机。建立全新的 C++17 采样入口，按单调时钟定时。标准输出只写 JSON 行，诊断走标准错误。普通模式按次数或信号退出，SSH 模式用 --pipe 感知父端关闭。

在无录像器的 x86_64 Linux 5.4.0-216 上用 GCC 9.4.0 执行 `make -j2 test CXXFLAGS="-O2 -Werror"`，并行构建主机程序与测试，编译告警作为失败。通过。首次 SSH 连接被拒，恢复连接后在独立临时目录重跑。

`build/edgescope --count 3 --interval-ms 250` 取三次样本。三行均能解析为 edgescope/1，序号 1、2、3，mono_ms 为 127633、127897、128142。错误的负次数返回 2。标准输入 EOF 时，60 秒间隔的 --pipe 模式在两秒外层时限内退出。运行依赖仅有 libstdc++、libgcc_s 和 libc。验收通过。

## P02 · Linux 资源与任务

2026-12-13。加入 procfs、sysfs 采集和四种选择器。速率取实际单调时间差。首次 GCC 9 优化构建在频率回退路径报告 maybe-uninitialized，改为先选择原始数据再解析一次，保留 -Werror。重新构建 x86_64 和 AArch64 成功。

- 虚拟机 6 个逻辑核。对临时 sleep 依次使用 --pid、--name 和 --tid，均得到对应任务。首样本 CPU 为 null，下一次为 0。进程退出后为 not_found_or_denied，系统读数继续输出。--unit systemd-journald.service 选中日志服务。冲突的目标选项被拒绝。
- `make test` 通过含括号的任务名、非连续核编号、PID 复用、计数回退、缺页、块设备、网络、调度等待和目标退出检查。
- Linux 4.19.232 AArch64 实板独立临时目录，校验传输摘要后低优先级读取 3 次在运行的 systemd 服务。看到 4 核、2 个温区、4 个块设备、4 个网络接口、3 个进程和 7 个线程。没有停止或重配任何目标。验收通过。

## P03 · Rockchip 适配

2026-12-13。不能由硬编码地址推断芯片能力。测试发现某 NPU 的 devfreq/load 为 100@600000000Hz，而同次检查 RKNPU 调试节点为 56%。因此利用率只取专用节点。缺失 RGA 计数器时保留版本，不使用零填充。

主机 `make test` 通过多核 NPU 人工样本、非法百分数、计数倒退、未知设备等检查。x86_64 虚拟机独立运行时 rockchip 为 null。交叉构建和实板程序 SHA-256 一致。低优先级 4 行采样中，末行识别 RK3568、DMC 1560 MHz、NPU 600 MHz 和 55%、GPU 200 MHz、编解码时钟均为 297 MHz。RGA2 驱动版本可读，负载为空。ISP 主副路首样本速率为空，随后约 29.94、30、30 fps，末次两路累计丢帧均为 0。验收通过。多核 NPU 仅有格式测试。

## P04 · 本机网关与实时看板

2026-12-13。终端整屏刷新容易闪烁。将网页和历史放在开发机，目标设备只负责采样和传输。网关按设备 ID 复用一条进程或 SSH 管道，浏览器使用 SSE。选择设备只能访问本机配置的条目。网页展示详见[操作说明](../web/README.md)。

### 复验记录

1. Windows 开发机 Node.js 24.15。执行 `node --check web/public/app.js` 与 `node --test web/test.mjs`，前端语法和 5 项网关测试通过。第 6 项要求 Linux 上先构建真实采集器，加入 Linux CI。测试覆盖配置边界、拆分 UTF-8、非法数据、超时、重连、历史上限和跨站请求拒绝。
2. `node web/server.mjs --config local/devices.json` 启动本机网关，Chromium 两个页面选择同一 RK3568 配置。远端只看到 1 个采集器。一个页面改看 x86_64 Linux，另一个页面继续显示 AArch64。关闭两页后分别在约 3.5 秒检查，两个目标上的采集器数均为 0。
3. 选中一个含 5 个线程的进程，线程表显示 5 行。悬停读到 NPU 56%，暂停 2.2 秒时间不动，继续后更新。CSV 文件含 14 条数据、每条 12 列。复核发现堆叠块设备可能重复计数，已改为单盘时填汇总并补回归测试。320 至 1280 像素的 9 档窗口均无页面横向溢出，1440 像素桌面已检查，控制台无错误。
4. 只在虚拟机测试连接上关闭 SSH 子进程标准输入。实测约 19 ms 后页面显示中断且 CPU 读数为空，约 2754 ms 后重新收到有效 CPU 值。会话标识变化，序号为 2，历史仍有 15 点。只验证了这次可控 EOF，静默超时使用主机测试。未拔网线或重启设备。

### 开销与共存边界

在 RK3568 的 4.19.232 内核上，使用 P03 采集器按默认 1 Hz 监测含 3 个进程的服务。以 nice 10 运行 62 次，标准输出重定向到 /dev/null。从 /proc/uptime 的 408.96 到 467.98 秒间，进程 utime 和 stime 共增加 53 tick，CLK_TCK 为 100。单核占比约 0.90%，末次 VmHWM 和 VmRSS 均为 2944 KiB。在本次参考线内。未计入 SSH、网关和浏览器，单次测试不足以判定长期或尾延迟影响。

采集器第二次状态采样为 D，进程随后按次数正常退出。另一次业务线程在 NPU ioctl 等待，后续业务计数继续增长。两个瞬时快照不能确定等待时长或因果关系。未调整业务调度或启用追踪。

测试前后两次独立业务快照间隔约 955.29 秒。启动实例、主进程、3A 进程、原监控程序和服务配置摘要保持一致，重启计数 0。完成帧增加 28650，检测接受数增加 14325，序号缺口、编码失败、归还失败计数均为 0。此区间包含未采集时段，未做业务性能 A/B 对照。未进行持久安装。P04 功能验收通过。

## P05 · 按需调度追踪

2026-12-13。为隔离权限和额外开销，独立进程使用按线程绑定的 perf 事件。普通采集器二进制与 P03 同架构构建摘要一致。Linux 5.4 虚拟机执行 `make -j2 test CXXFLAGS="-O2 -Werror"` 通过。首次 AArch64 交叉构建缺少工具链的 libisl.so.15，将该工具链 lib 目录只加入构建会话的 LD_LIBRARY_PATH 后通过。

运行 `build/activity` 得到持续三秒的双线程测试任务。虚拟机普通账号权限不足，采集器返回 2。用虚拟机允许的权限只观测此测试进程，未放宽系统策略。验收结果如下。

| 条件 | 结果 |
| --- | --- |
| --pid 指向测试进程，500 ms | 仅该进程的两个线程，128 个事件 |
| --tid 指向第二个线程，200 ms | 只含目标线程，30 个事件 |
| 4 秒窗口在 0.4 秒发 SIGINT | 结束原因为 signal，104 个事件 |
| 5 秒窗口内测试任务先退出 | 结束原因为 target_exit，424 个事件 |

四次记录数均与末行一致，内核报告丢失数均为 0。前后 tracefs 实例清单和 kprobe_events、uprobe_events 摘要一致，残留追踪进程 0。通过。实板仅核对常规服务快照，未跟踪相机进程。

## P06 · 只读相机适配

2026-12-13。在开发机把相机输入与通用采集分开，避免业务源缺失时影响系统读数。运行 `node --test web/test.mjs tests/*.test.mjs`。本机 9 项通过，3 项只适用 Linux。包含不兼容、过期、身份变化、零值、双路共享与单路故障检查。

实板分别用现有监控器的 --supervisor 和 --dashboard 只读模式取 3 和 4 份快照。7 份结果年龄均可复算，S22 每份的 36 个业务字段与原监控解码结果一致。末次主路 30.03 fps、检测接受 14.85 Hz、结果年龄 58.36 ms。未发送追踪控制字节。

Chromium 两页实测各共享一条系统和相机读取流。切到通用 Linux 后隐藏业务区域，另一页继续采样。导出 9 条数据，每条 25 列，逐条复核有效年龄。360 像素窗口无页面横向溢出。关页后两个采集进程均为零，原服务实例未切换，无新增 tracefs 实例。通过。此处不验证主动启用相机专用探针。

## P07 · 时间线和 A/B 对照

2026-12-13。对照两个真实窗口检验计算与导出路径。版本、硬件和采样方式相同，浏览器分两次独立连接，中间留出超过一分钟的间隔。每组 26 个有效年龄点，P95 为 67.23 和 64.61 ms。命令行与浏览器输出 JSON 深比较一致。单组最低样本切至 100 后显示无法判定，混用 CSV 与调度记录拒绝导出。360 像素无整页溢出，分析页没有发起设备请求。差值仅反映本次窗口波动。

P05 测试记录的 128 个事件还原出 64 个在核和 62 个离核区间，浏览器可选中单段查看原始时间。运行 `node --test web/test.mjs tests/*.test.mjs`，本机 13 项通过，3 项只适用 Linux。包含最近秩、缺失、零分母、越界、方向、丢失、线程交错、超过数值安全范围的时间戳差分、命令行返回码。通过。

## P08a · 英文界面与双语文档

2026-12-13。增加可切换的英文看板、分析页和英文 README。原中文 README 独立保留。仅翻译界面文案，设备及任务名称来自配置和原始数据，不改单调时间或导出字段。

首次打开带 lang 的入口返回 404。原因是路由只接受完整的固定路径，修正为只对两个页面允许 en 和 zh-CN 参数。带额外命令或数据流查询参数的 URL 仍被拒绝。加入 HTTP 和英文覆盖测试。

Chromium 在 320 至 1440 像素的 8 档宽度检查概览、线程、硬件、通用 Linux、离线报告和错误页。无整页横向溢出。中英切换后暂停状态保留，语言偏好在重新打开页面后生效，离线指标和 B 窗口选择均保持。虚拟机和实板双配置验证通过。Windows 本机 Node 测试 14 项通过，3 项仅适用 Linux。

## P08 · 构建、安装和开销

2026-12-13。用独立源码包在全新的 VM 目录核对 SHA-256 后构建。GCC 9.4 主机构建和单元测试通过，GCC 9.3 交叉构建两种程序成功。执行 `make install DESTDIR="$PWD/stage"`，安装后的程序输出两条 JSON。第二次安装被拒绝。换入不匹配的测试文件后，卸载拒绝删除任何程序，换回原文件后卸载通过。另行验证 BUILD=arm 的临时安装。未安装系统服务。

按 1 Hz 各取 33 点，nice 为 10。RK3568 按服务读取时，30.01 秒内 32 tick，占单核 1.07%，VmHWM 2932 KiB。单独选择现有 RKNN 工作进程，30.02 秒内 25 tick，占 0.83%，2940 KiB。虚拟机双线程负载下 30.01 秒内 1 tick，占约 0.03%，3764 KiB，接近统计分辨率。仅计常规采集器，均低于 2% 和 10 MiB 参考线。服务观测末次快照的采集器状态为 D，随后正常退出，未测等待时长与原因。

板上两次独立业务快照相隔约 1007 秒，服务实例、启动选择和原监控配置摘要一致，完成帧增加 30203，接受结果增加 15102，序号缺口、超龄、编码及归还失败均为 0。没有为测试启动第二个推理程序。现有 RKNN 工作进程与独立 RKNN 基准是不同场景。未验独立推理、RK3588 真机和长期稳定性。[英文测量口径及结果](validation.md)

## 2026-12-13 · 轻量化复核

[分项开销、对照与验收建议 / Measurements and proposed gates](overhead-review.md) · [分轮数据 / Trials](overhead-review.csv)。RK3568 上独立对照 P13 与 S26，发现 GPU 利用率同步读取约等候 100 ms。仅在隔离副本中跳过该字段，获取相机快照 p95 从 150.91 降到 46.19 ms。未部署或更改默认行为。早期采样尝试因缺少进程 io 节点或未取得后台 time 输出而舍弃，保留原始记录，最终统一使用进程时钟。首次跟踪遗漏 readlinkat，补测后单列统计。

On RK3568, omitting only the blocking GPU utilisation read in a temporary control reduced sample-start-to-snapshot p95 from 150.91 to 46.19 ms. No deployment or default change. Discarded early trials lacked per-process io or background time output. Retained the records and used process ticks for all comparable trials. A second trace added the missing readlinkat syscall.

## 2026-12-13 · P0–P2 · 轻量化采集 / Lightweight sampling

[验收口径与结果 / Gates and results](lightweight.md) · [分轮记录 / Per-leg measurements](lightweight.csv) · [操作说明 / Operator settings](guide.md#native-camera-detail--原生相机详情)

P0 将 GPU 利用率改为显式选项。保留首次快照缺测记录，补测同名父子进程后重跑。P1 让空闲采集跳过描述符遍历。P2 缓存设备名、限制枚举、支持按会话传输主机信息。复查发现自动计时需要空闲连接列表，计时示例单独开启详情。缺证据仍禁止启动。每步比较前一版，最后用 S26 与 P2 再做一次独立对照。未改动运行中的相机和网关。

P0 makes GPU utilisation optional. The initial missing snapshot is documented. A parent and child fixture preceded a complete rerun. P1 skips idle descriptor walks. P2 bounds discovery, caches device names and supports sending host metadata once per session. Automatic timing requires a client list even when idle, so the timing example enables detail. Missing evidence still blocks timing. Each step has an adjacent comparison and a final separate S26 versus P2 control. The installed camera and gateway were left unchanged.

## P34b · 2026-12-14

[Run details and acceptance gates / 实测过程与验收标准](active-validation.md) · [Samples / 脱敏数据](active-samples.json)

A passive comparison reproduced a scanner fork invalidating the worker lookup. The revised chain check, reason codes, guarded relay and passive preflight passed regression tests. The first diagnostic run lacked a timely close acknowledgement and was excluded. Two shorter runs completed, one during a confirmed scanner overlap. The helper used 8.59% of a core in matched windows. No camera or production monitoring changes.

只读对照复现巡检子进程导致推理目标识别失败。父进程链校验、停止原因、网关保护和无挂载预检通过回归。首次定位未及时确认退出，剔除。缩短预算后两轮完整通过，其中一次捕获同名子进程重叠。助手在匹配窗口占单核 8.59%。未改相机或正式监控。

## P35 · 2026-12-14

[Native supervisor v2 / 原生监管 v2](supervisor-v2.md) · [Measurements / 测量](supervisor-v2.json)

P34b delegated two compatibility commands to an installed monitor. P35 reads the v2 socket, pins its first instance and emits exact integer tokens. The legacy panel now renders locally. Linux fixtures and process tracing verified independence. Two independent passive readers returned 16 identical lines on RK3568. The v2 adapter cannot show v4 archive health. Service and gateway installations stayed unchanged.

P34b 有两个入口转交旧程序。P35 直读 v2 套接字，绑定首个实例，按整数输出，兼容面板也由本程序渲染。Linux 模拟发布端和进程调用记录确认独立运行。实板两路被动读取得到 16 条完全一致的记录。v2 缺少 v4 归档健康信息。未变更正式服务和网关。

## P35 deployment · 2026-12-15

The tested RK3568 now uses P35 for terminal access and the native gateway profile. S21 v2 matched on all 16 business snapshots. One independent temperature reading differed. S26's bundled reader emits v3. See the [deployment log](improvement/worklog.md) and [measurement record](../evidence/2026-12-15-p35/summary.json).

已切换板端命令和本机原生网关。535.591 秒内主路完成 16068 帧，接受 8034 次检测，重启、驱动缺口、超龄、编码与归还错误均无新增。[兼容边界](improvement/p35-deployment.md) · [旧工具取舍](improvement/rkcammon.md) · [分阶段计划](improvement/network-plan.md)

## P36 candidate · 2026-12-15

Added opt-in TCP details, a one-shot camera log summary, per-stage wait statistics and the missing preview and writer fields. Tests on RK3568 verified both queue-only fallback and temporary socket diagnostics. Both kernel modules were removed after testing. P35 remains installed.

限时连接诊断和旧工具补项在独立候选验证。基础采样、连接详情、日志核对和主动计时保持独立。[实测结果和边界](improvement/p36-validation.md) · [过程与失败轮次](improvement/worklog.md) · [测量摘要](../evidence/2026-12-15-p36/summary.json)

## P36 rollout and P37 candidate · 2026-12-15

The board command and local gateway run P36. Both kernel modules are staged for manual use and remain unloaded. P37 is a separate, time-limited player-side diagnostic. Ordinary Linux and ARM64 collector builds remain byte-for-byte identical to the corresponding P36 builds.

[P36 正式发布](improvement/p36-deployment.md)已完成版本核对、业务保护和兼容验证。[P37 独立候选](improvement/p37-validation.md)已验证离线报头分析、限时抓包、五组隔离对照、实板供流和自动退出。[过程记录](improvement/worklog.md)保留失败轮次。

## P38 player timeline · 2026-12-15

[Independent validation](improvement/p38-validation.md) links sender and receiver metadata by connection and byte range. The controlled fixture decoded 600 access units across two runs. The live service exposed no matching sender records. P36 remains deployed.

[P38 验收](improvement/p38-validation.md)覆盖受控双端、慢读恢复、历史复算和实板正常供流。[样本与命令](../evidence/2026-12-15-p38/README.md)可核对两路相同 RTP 序号对应不同源帧的案例。

## P37 / P38 正式集成 · 2026-12-15

[SSRC 修正后的正式复测和回退](improvement/p38-release.md)覆盖播放端按需采集、板端离线分析、网关和新相机服务。两次实板接入共核对 4195 个 RTP 包，SSRC 不一致为零。新录像事件交付未测。

## P38 稳定版现场诊断 · 2026-12-15

[环缓存覆盖、播放器断开与历史慢读](improvement/p38-stable.md)记录两次实板正常接入和一次离线复算。52 个发布项与清单一致，维持基础模式。
