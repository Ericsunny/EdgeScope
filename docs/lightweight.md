# Lightweight collector / 轻量化采集

2026-12-13 · [Baseline / 基线](overhead-review.md) · RK3568 #68, S21 v2, 1 Hz

## Acceptance plan / 验收计划

Use temporary binaries only. Each stage compares its immediate predecessor in A/B/B/A order on a quiet live camera, nice 19, 15 samples per leg. Compare successful native snapshots, storage compatibility, resource budgets and cumulative production health. No inference probes, recording writes, restart, deployment or persistent configuration changes. Run the native Linux tests, the gateway suite and separate syscall checks before promotion.

每阶段只使用临时程序，以前一阶段为 A，候选为 B，空闲场景按 A/B/B/A 测量，每轮 15 条，nice 19。验证真实原生快照、存储兼容、资源预算和现役服务累计指标。禁用推理探针，不写录像、不重启、不部署、不改常驻配置。每阶段通过 Linux 原生测试、网页回归及独立系统调用检查后发布源码。

| Stage / 阶段 | Gate / 判据 |
|---|---|
| P0 | No default GPU utilisation reads. Opt-in restores them. Default start-to-snapshot p95 below 60 ms. / 默认不读 GPU 利用率，显式开启可读。默认采样起点到相机快照 p95 低于 60 ms。 |
| P1 | Idle sampling skips recorder descriptor walks. Live demand or explicit detail still works. Keep 1 Hz core and storage data. / 空闲时跳过录像进程 fd 遍历，业务活跃或显式请求时仍可诊断。核心和存储状态维持 1 Hz。 |
| P2 | Fewer directory reads, bounded discovery with hotplug refresh and smaller repeated payloads. Standalone records remain complete. / 减少目录扫描，限制发现开销且支持热插拔刷新，减少重复传输。独立输出保留完整语义。 |

Default camera profile targets ≤1.5% of one core and observed HWM ≤5 MiB. Basic profile target ≤1%. Use the middle 12 seconds of each leg, verify process start time, combine user and system ticks at 100 Hz and divide by elapsed time. HWM is observed at second 13. Compute nearest-rank p95 from all 30 observations per build using `camera.now_ns / 1e6 − mono_ms`. Output bytes exclude SSH framing. Active detail and strace are separate. Keep one production instance, zero gaps, stale rejects, encode and return failures, ready pre-roll, ≥29.5 fps and ≥14.5 accepted/s. Pause on an active event, RTSP client or thermal reading over 75 °C.

默认相机模式目标为单核 CPU ≤1.5%，观测内存高水位 ≤5 MiB，基础模式 CPU ≤1%。核对进程启动标识，按各轮中间 12 秒的进程时钟和实耗时间加权计算，时钟频率 100 Hz。第 13 秒读取高水位。每版本 30 条快照按上式计算，升序第 29 条为 p95。字节数不含 SSH 封装。主动详情和跟踪器另测。生产服务须保持同一实例，预录正常，序号缺口、超龄、编码及归还失败为零，主路 ≥29.5 fps，接受率 ≥14.5 Hz。出现活跃事件、RTSP 客户端或超过 75 °C 则暂停。

## P0 · GPU sampling / GPU 采样

A = S26, B = P0. [Timing series / 分轮数据](lightweight.csv). `--gpu-busy` and profile `"gpuBusy": true` explicitly enable the potentially blocking read. GPU frequency remains available. Default utilisation is null and must stay distinct from a measured zero.

A 为 S26，B 为 P0。仅在显式使用上述选项时读取慢节点，GPU 频率继续显示，默认利用率为未知。采样起点至快照获取耗时不包含随后附加的诊断、JSON 序列化、通信或浏览器渲染。

| Build / 版本 | CPU % | HWM KiB | B/sample | p50 ms | p95 ms | v2 |
|---|---:|---:|---:|---:|---:|---:|
| A | 1.207 | 3040 | 5078 | 129.62 | 147.82 | 30/30 |
| B | 1.124 | 3104 | 5072 | 27.81 | 46.92 | 30/30 |

An initial 15-record candidate leg returned one unavailable snapshot. Production counters stayed healthy. Two follow-up traces across 33 records did not reproduce it. A separate fixture showed that a scanner fork with the same comm could make the unit selector ambiguous. A verified direct child now yields to the parent. Unrelated candidates remain ambiguous. PID, UID, protocol and freshness checks still apply. The first miss has no confirmed cause. The complete rerun is shown above.

首个候选轮次有 1/15 条缺测，生产计数正常。另两轮跟踪合计 33 条未复现。独立夹具确认同名巡检子进程会使服务定位产生歧义，现仅在可核实直接父子关系时选父进程，独立同名进程仍拒绝。继续校验对端身份、协议与时效。不能将首次缺测归因于该问题。表中为修订后整组复测。

Three separate traced records per mode showed 3 → 0 → 3 GPU utilisation opens from S26 to default to explicit opt-in. Native Linux tests passed. Windows Node 45 passed, 4 Linux-only skips. / 每种模式独立跟踪三条，GPU 利用率节点打开次数为 3 → 0 → 3。Linux 原生测试通过，Windows Node 通过 45 项，跳过 4 项 Linux 专用测试。

SHA-256 · `eeea06662c6ac82100f0f29337c71aa0e770118db8db4640eb8bfb8836600c74`

## P1 · Idle diagnostics / 空闲诊断

A = P0, B = P1. [Operator settings / 使用方法](guide.md#native-camera-detail--原生相机详情). `--camera-detail` or `"cameraDetail": true` forces detail. Default demand covers active clients, writing, pressure, and one sample after an observed event counter change. No stale descriptor state survives a missing observation.

A 为 P0，B 为 P1。默认根据客户端、写入、压力以及事件计数变化决定是否采集详情。显式开关可持续读取。未采样时不沿用旧诊断数据。

| Build / 版本 | CPU % | HWM KiB | B/sample | p50 ms | p95 ms | v2 |
|---|---:|---:|---:|---:|---:|---:|
| A | 1.207 | 3136 | 5061 | 32.30 | 47.37 | 30/30 |
| B | 0.999 | 3040 | 4824 | 30.87 | 56.25 | 30/30 |

For three traced samples, readlinkat calls went from 78 to zero while idle and returned to 78 when forced. Idle payload shrank. Snapshot p95 increased in this pair but stayed below 60 ms. The snapshot clock precedes descriptor work. No latency reduction is attributed to this change. Linux fixtures covered demand, counter changes and recorder replacement. No live client or event was generated. Windows Node 46 passed, 4 skipped.

每模式跟踪三条，空闲时 readlinkat 从 78 次降至零，强制详情后恢复为 78 次。空闲数据量下降。本组 p95 上升，仍低于 60 ms。快照计时止于描述符采集之前，不据此认定本项能降低延迟。Linux 夹具覆盖按需触发、计数变化和进程换代。未在现役服务制造客户连接或事件。Windows Node 通过 46 项，跳过 4 项。

SHA-256 · `176cfad6a0a59e45c3bc12f393380265c963c8db7b9322ef7de180c7a36bb5b3`

## P2 · Discovery and transport / 设备发现与传输

A = P1, B = P2. [Limits and profile options / 读取上限和配置](guide.md#discovery-and-compact-streams--设备发现和紧凑传输). The table uses full standalone records. / 表中对照统一输出独立完整记录。

| Build / 版本 | CPU % | HWM KiB | B/sample | p50 ms | p95 ms | v2 |
|---|---:|---:|---:|---:|---:|---:|
| A | 1.166 | 3044 | 4823 | 30.03 | 52.73 | 30/30 |
| B | 0.874 | 3044 | 4848 | 28.72 | 45.74 | 30/30 |

- Over seven samples, getdents64 calls fell from 98 to 58. Opens of the thermal, block and devfreq directories fell from 21 to 6. Samples still contain live metrics. Device names refresh at five-second intervals.
- Standalone records grew by 25 B on average in this pair. With `compact` enabled, seven live records took 33,112 B versus 33,700 B for the same records expanded, saving 588 B (1.74%). A local relay restored all seven. Only the collector-to-gateway stream benefits. No SSH or browser bandwidth estimate is implied.
- In a separate basic run, 15 records took 6 ticks over 12.01 s (0.50% of one core), with observed HWM 3,060 KiB. The byte total was 27,200.
- Linux fixtures covered 4,097 members, oversized files, 257+ device names, hotplug and changing ISP counters. Gateway tests covered a blocked subscriber alongside a healthy one, reconnect, session references and no automatic probe restart. On Windows 48 Node tests passed and four Linux-only tests were skipped.
- The camera worker timing check requires an empty client list. Missing detail must block timing. A local replay of board data confirmed 15/15 idle records blocked it and 3/3 forced-detail records met the check. The timing example requests detail and the UI explains a missing list. No probe was attached.

- 七条样本中，getdents64 从 98 次降到 58 次。温区、磁盘与 devfreq 三类目录打开次数从 21 降到 6。设备名每 5 秒刷新，指标逐次读取。
- 本组独立记录平均增加 25 B。另开紧凑模式后，七条实板记录合计 33,112 B，对相同内容还原为完整格式需 33,700 B，节省 588 B（1.74%）。本机网关七条全部还原。收益限于采集器到网关的记录，未测 SSH 或浏览器流量。
- 基础模式单独采样 15 条，12.01 秒内 6 个时钟节拍，约占单核 0.50%，观测高水位 3,060 KiB，输出共 27,200 B。
- Linux 夹具覆盖 4,097 个服务成员、超限文件、超过 256 个设备名、热插拔与变化的 ISP 计数。网关测试覆盖双订阅、慢连接、重连、会话引用和不自动重启探针。Windows Node 通过 48 项，跳过 4 项仅限 Linux 的测试。
- 自动定位相机计时进程必须确认客户端列表为空。用实板记录在本机回放，空闲时缺少详情的 15 条全部禁止计时，强制详情的 3 条均满足检查。计时示例显式开启详情，界面提示缺少列表的原因。未挂载探针。

## Overall · S26 vs P2 / 独立总对照

A = S26, B = P2. Separate A/B/B/A run, same gates. / 单独重跑一组，验收口径相同。

| Build / 版本 | CPU % | HWM KiB | B/sample | p50 ms | p95 ms | v2 |
|---|---:|---:|---:|---:|---:|---:|
| A | 1.207 | 3028 | 5077 | 131.95 | 149.32 | 30/30 |
| B | 0.749 | 3032 | 4802 | 24.01 | 46.61 | 30/30 |

The CPU result comes from 29 vs 18 process ticks. Treat it as a short idle observation. The 4 KiB HWM difference shows no material memory saving. Across the four accepted comparisons all 240 records included the same recorder identity, pre-roll, result age and v2 volume information. V2 has no S26 extended inspection report. During 1,013.38 s, 41 health checks observed one production instance, ready pre-roll and no restarts. The camera completed 30,402 frames and accepted 15,201 results (30.00 fps and 15.00/s). Gap, stale, encode, return and recovery counters stayed at zero. Peak observed temperature was 52.5 °C. The installed P13 collector and S21 service were unchanged. No real event, client load, long soak or second board was tested.

进程 CPU 对应 29 与 18 个时钟节拍，只能说明空闲短测结果。内存高水位差 4 KiB，未见实质节省。四组验收对照共 240 条均含同一录像实例、预录、结果年龄和 v2 卷信息。v2 不提供 S26 扩展巡检报告。1,013.38 秒内共检查 41 次，生产实例一致、预录就绪、无重启。主路完成 30,402 帧，检测接受 15,201 条，分别为 30.00 fps 和 15.00 次/秒。序号缺口、超龄、编码失败、归还失败及恢复均为零。观测最高温度 52.5 °C。现场 P13 采集器和 S21 服务未变。未在现场制造事件或客户负载，未做长期稳定性和第二块板测试。

### Reproduction / 复核

Linux x86_64 5.4.0, GCC 9.4, AArch64 GCC 9.3, RK3568 Linux 4.19.232, Node 24.15.0 on Windows. Run `make -j2 test CXXFLAGS='-O2 -Werror'` and `node --test web/test.mjs tests/*.test.mjs`. Use separate executable paths in the four legs. Read the collector's stat fields 14, 15 and 22 at seconds 1 and 13, then check VmHWM. Trace only a separate collector run. / 四轮使用各自的程序路径。在第 1 和第 13 秒读取采集进程 stat 的第 14、15、22 列，再取 VmHWM。系统调用另起采集器单测。

```sh
nice -n 19 ./edgescope --unit example.service --camera --interval-ms 1000 --count 15
nice -n 19 strace -T -y -e trace=openat,getdents64,readlinkat,connect ./edgescope --unit example.service --camera --count 7
```

S26 SHA-256 · `0a9d438a1b0cfa766c1ac2a536425169459fbc38a78d1b151db6e6c9a786c45a`

P2 binary / P2 程序

SHA-256 · `0459b15e88a167f974e5421fb58686cb0d54dd3550f8485acc585cfc32ebd5de`
