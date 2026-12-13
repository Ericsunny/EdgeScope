# P14–P22 · Diagnostic acceptance / 专项验收

[English](../README.md) · [中文](../README.zh-CN.md)

| Stage / 阶段 | Acceptance | 验收条件 |
|---|---|---|
| P14 | Frame timelines by epoch and sequence. Reproduce the 42.391 ms completion interval. | 逐帧时间线，按轮次与序号隔离，用纳秒复算 2805 帧的 42.391 ms。 |
| P15 | Bounded incident capture with context, overlaps, boundary and truncation tests. | 异常触发保留前后记录，覆盖重叠、边界及截断。 |
| P16 | Bounded PMU collection. Check cycles, instructions, multiplexing, denial and unsupported events. | 限时 PMU，验证周期、指令、复用、无权限和不可用。 |
| P17 | Separate off-CPU intervals from lock evidence. Verify waits, holds and missing events. | 区分线程离核与锁竞争，验证等待、持锁、丢事件。 |
| P18 | Validate identity, clock, event types and bounds with a non-camera producer. | 通用事件接入，验证身份、时钟、类型、限额及非相机案例。 |
| P19 | Pair labels and verified deliveries once. Distinguish sampling phase, misses and false alarms. | 独立标注与实际交付一对一核对，区分相位、漏录和误报。 |
| P20 | Read-only BSP diagnostics. Distinguish binding, topology and source evidence, including missing nodes. | 只读 BSP 观测，缺节点降级，区分绑定、媒体拓扑与源端证据。 |
| P21 | Joint regression gates with thresholds, zero baselines, missing samples and exit codes. | 多指标同时验收，覆盖阈值、零基线、样本不足和退出码。 |
| P22 | Exercise RK3568 and Linux. Separate additional SoC fixtures from hardware results. | RK3568 与 Linux 验证，其他 SoC 样本隔离，列明实测范围。 |

Use isolated data. No service changes, device reconfiguration or concurrent production probes.
使用隔离数据，不修改服务或硬件设置，不在正式进程并发挂探针。

## Camera admission / 录像准入

The new local snapshot v3 appends six reason counters, cooldown, writer pressure, controller block duration and unproven files. Legacy v2 flags still show a known block. Missing reasons keep admission unknown. Rejection counts can overlap. A green gate does not reserve writer capacity. No upgrade of the recording service is required for the existing dashboard.

本地 v3 追加六项原因计数、冷却、写段器压力、监督器阻止时长及未决文件。兼容 v2 的已知禁止标志。缺少完整信息时显示未知。两个禁止原因可以同时计数，允许不等于已预留写段容量。旧录像服务可继续使用现有看板。

Checks / 验证　Native packet length, identity and v2/v3 tests, web masks 0–3 and delayed apply passed on the host. 主机已验证包长、身份、新旧协议、标志 0–3 及控制延迟。

## P14 · Analyze recorder frame timelines

Load examples/frames.csv in Offline analysis or run `node tools/report.mjs examples/frames.csv`. Device-clock timestamps stay exact until subtraction. No cross-gap completion samples. The historical 3,816-frame S20 recording yielded 3,815 intervals. Frame 2805 took 19.133 ms from DQ to encoder completion, with a 42.391 ms interval since the previous completion. These figures include host work and cannot measure display latency.

在离线分析导入 examples/frames.csv 或用上述命令。使用设备整型时间差，缺口两侧不连线。S20 历史数据 3816 帧得到 3815 个间隔，第 2805 帧出队至编码完成 19.133 ms，完成间隔 42.391 ms。包括应用处理，不代表显示延迟。

## P15 · Capture bounded frame incidents

Offline analysis highlights intervals above a threshold for the selected input. `node tools/report.mjs --watch 40 8 8 < examples/frames.csv` reads a frame stream, emitting NDJSON with eight frames of context on each side where available. Overlaps merge, 1,024 frames cap a burst and boundaries are flagged. The sample triggers on 2805. This needs a supplied CSV stream. The current recorder flushes its file on exit.

离线页可跳到所选输入的异常窗口。示例命令从标准输入读取逐帧记录，按 40 ms 阈值保留前后各 8 帧。已验证 2805 触发、重叠合并、末尾不足、断点和 1024 帧上限。当前录像器退出才刷逐帧文件，未启用实机常驻抓取。

## P16 · Count per-thread user cycles and instructions

`build/edgescope-trace --tid 1234 --pmu-ms 850` measures your chosen test thread (100–60000 ms). `--pid` selects its initial threads. Grouped user cycles and instructions scale by enabled/running time. IPC is null for zero cycles. Denial, task change, unavailable or unscheduled groups fail without fabricated counts. VM refused access. A private RK3568 collector produced 10,088,407 cycles and 4,573,389 instructions (IPC 0.4533). No camera task was targeted. No call stacks or cache claims.

上述命令测指定测试线程，进程模式只看初始线程。用户态周期和指令同组计数，按启用时间与实际运行时间的比值缩放，周期为零不报 IPC。虚拟机拒绝访问，未放宽权限。RK3568 独立低优先级采集器测得 10088407 周期、4573389 指令，IPC 0.4533。无相机进程挂载，不含函数栈或缓存命中率。

## P17 · Separate mutex waits from scheduling gaps

Use `trace/locks.hpp` in a test build as in `tests/locks.cpp`. Give each thread a private bounded log, then write all logs once after join. Import `build/locks.ndjson` or use the report CLI. A VM fixture showed 53.133 ms acquisition and an overlapping prior holder (52.460 ms hold). Wait includes scheduling. No inference from off-CPU alone. Incomplete, overlapping holds and lost logs are rejected.

按 tests/locks.cpp 在测试版本显式接入，线程独享定长缓冲，结束后一次写出，在离线页或 CLI 导入。虚拟机夹具观察到申请 53.133 ms 与前一线程持锁 52.460 ms 存在重叠。申请耗时也含调度，不将离核直接认定为锁等待。缺结束、互斥持有重叠或丢失会拒绝。

## P18 · Import typed application event streams

Use examples/control.ndjson in Offline analysis or the report CLI. One producer per file, one session, consecutive sequence from 1, decimal monotonic nanoseconds, up to 128 named series. Counters cannot rewind. Gauges and counters require consistent units, discrete events require IDs and are counted per stream. A lossless end marker is mandatory. The blind control fixture averaged 10 lux. Session, loss, unit and clock errors were rejected.

离线分析或 CLI 导入 examples/control.ndjson。每份记录限单来源、单会话，序号从 1 连续递增，单调纳秒用十进制字符串，最多 128 个序列。计数器不可回退，瞬时量与计数器单位固定，离散事件带 ID 并按文件计数。必须有无丢失结束标志。窗帘示例均值 10 lux，跨会话、丢失、单位及时钟错误均被拒绝。

## P19 · Match verified deliveries to independent labels

Run `node tools/report.mjs --replay examples/labels.json examples/deliveries.ndjson` or load deliveries as A and select the label file. Use a complete independent observation with matching clock, session and producer. Match each verified source instant once to the earliest ending eligible inclusive window. Only set verified after confirming usable output externally. Synthetic counts were 2 matches, 1 missed, 1 extra and 1 unverified. Separately, 655 historical phase CSV rows gave even/odd opens of 0/1, 1/1 and 0/0 across three clips. These selected clips have no independent denominator.

在离线页选交付流 A 和标注，或执行上方命令。完整独立标注须与输入时钟、会话和来源一致。已由外部确认可用的交付按源时刻匹配最早结束的可用闭区间，每项只匹配一次。合成数据匹配 2、漏录 1、额外 1、未验证 1。三段历史相位表共 655 行，偶/奇开段分别为 0/1、1/1、0/0。已筛选片段缺少独立人次分母，不能计算真实召回。

## P20 · Read passive BSP state and saved media links

`edgescope --bsp --count 2` adds I²C clients, driver links, runtime PM, video parents and decimal IRQ totals (label filter, up to 64 per list). Null means unavailable. Run `node tools/report.mjs --topology graph.txt` on one saved `media-ctl -p` listing per controller. Historical captures yielded 6/18 and 10/10 enabled links. A separate RK3568 run found 33 video class entries, IMX415 bound and active, OV8858 bound and suspended. Both ISP counters advanced 31 with no reported loss. No bus scan or camera device access. Shared IRQ counts, bindings and enabled links cannot prove ACK or RAW transmission.

用上述采样命令读 I²C 客户端、绑定、电源状态、视频父节点及按名称筛选的中断总数。各列表限 64 条，不可用返回 null。离线命令每次解析单个媒体控制器的拓扑记录，历史样本启用 6/18 与 10/10 条。单独实测 RK3568 有 33 个视频类节点，两传感器已绑定，IMX415 活跃、OV8858 挂起。两路 ISP 均前进 31 帧，报告丢失为零。未扫描总线或打开采集设备。共享中断、绑定或链路启用无法证明 ACK 或 RAW 传输。

## P21 · Compare multiple regression limits together

`node tools/report.mjs examples/a.csv examples/b.csv --rule main_fps:mean:higher:0:3 --rule age_ms:p95:lower:5:3` exits 1. FPS held while age P95 rose 12.5%. Raising the latter limit to 12.5 passes. Repeat up to 32 distinct metric/stat pairs. Exit 0 for pass, 1 for any failure, 2 for invalid input, 3 for insufficient evidence without failures. Missing, sparse or zero-baseline data never pass. The bilingual browser test at 390 px also exercised adding/removing rules, replay and frame navigation.

上例帧率不变，年龄 P95 上升 12.5%，超过 5% 限制，退出 1。放宽到 12.5% 时通过。最多 32 个指标与统计量组合。退出码 0 通过、1 任一失败、2 输入无效、3 无失败但证据不足。缺项、样本不足及零基线均不通过。390 像素宽的中英文浏览器测试覆盖增删规则、标注回放与异常帧跳转。

## P22 · Report per-platform capabilities and check Linux fallback

`make -j4 test CXXFLAGS="-O2 -Werror"` and the AArch64 cross-build passed (GCC 9.4 / 9.3). Linux 5.4 x86_64 used `host.platform.adapter=linux`, with no Rockchip data. [Five passive snapshots](p22-samples.csv) from a separate, checksum-verified collector on RK3568 Linux 4.19 show 120 frames on each ISP output over 4.003 s. The v2 publisher advanced 124 completions and 62 acceptances in 4.133478 s of its own timestamps. No gaps, stale results, encode or return failures. Pre-roll stayed ready. NPU load was available, with no RGA percentage. No service restart or installation. This is a short compatibility check. No new performance, cold boot or durability claim.

`host.platform.compatible` records a recognized SoC token. `rockchip.available` flags reflect each reading or enumerated node. RK3588 multi-core plus i.MX6ULL, Tegra234 and BCM2711 fallback were fixture tests only. The latter three retain generic Linux metrics without vendor counters. No hardware test on these SoCs.

上述 Linux 严格构建与测试、AArch64 交叉编译通过，编译器分别为 GCC 9.4 和 9.3。x86_64 Linux 5.4 使用通用适配器，无 Rockchip 数据。RK3568 Linux 4.19 的隔离程序经哈希核对。[五份只读快照](p22-samples.csv)按采集器时钟 4.003 秒两路 ISP 各前进 120 帧。按 v2 发布方时间差 4.133478 秒，完成 124 帧，接受 62 次，缺口、超龄、编码和归还错误为零，预录始终就绪。NPU 负载可读，RGA 无直接利用率。无安装或重启服务。短时兼容检查不能证明性能、冷启动与长期稳定性。

平台字段给出识别到的 SoC 标识。可用性按本次有效读数或枚举节点判定。RK3588 多核和 i.MX6ULL、Tegra234、BCM2711 通用降级仅做样本测试。后三者仅有通用 Linux 指标。上述其他 SoC 实板均未测。
