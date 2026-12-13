# EdgeScope · 轻量化设计复核 / Collector overhead review

2026-12-13 · RK3568 #68 · Linux 4.19.232 · 1 Hz · [分轮数据 / Trials](overhead-review.csv) · [原有门槛 / Original budgets](validation.md)

**建议**　保留按需启动、每设备共享采集器、限时探针。优先将慢设备读取从默认采样路径移出，暂停增加常驻指标。数据来自本轮隔离对照，线上程序未变。

**Recommendation**　Keep on-demand startup, a shared collector per profile and bounded probes. Move slow device reads off the default path before adding always-on metrics. The control build was temporary. Production software is unchanged.

## 1　成本归属 / Attribution

| 模式 / Mode | 单核 CPU / One core | 采样时峰值 / Observed HWM KiB | 每条原始 JSON / Bytes per record |
|---|---:|---:|---:|
| S26 系统 / System | 0.67% | 3000 | 1821 |
| S26 服务 / Unit | 1.00% | 3040 | 3528 |
| P13 服务与相机 / Unit + camera | 1.17% | 2992 | 4907 |
| S26 服务与相机 / Unit + camera | 1.12% | 2992 | 5060 |

- 正式服务仍为 S21，原生采集器走 v2。P13 为实装版本，S26 基于 `2216ed5` 加本地变更，GCC 9.3、C++17、O2。两轮相机对照中间插入服务和基础采样。每轮 15 条、nice 19、输出到 tmpfs。第 1、13 秒分别读取采集器自身的 utime、stime 和启动标识，按实际间隔及 100 Hz 时钟计算。相机模式合并两轮 CPU ticks 与时长，HWM 取第 13 秒观测的最大值。每轮单个 tick 约为 0.083 个百分点。P13 与 S26 的差距不足以证明优化或回退。总线和网络字节、SSH 和浏览器均未包含在表内。
- The native reader negotiated v2 with live S21. P13 was the installed binary. S26 used `2216ed5` plus local changes built with GCC 9.3, C++17 and O2. Service and basic trials ran between the paired camera trials. Each captured 15 samples at nice 19 into tmpfs. At seconds 1 and 13, check collector start identity and read user and system ticks. Divide by actual elapsed seconds and 100 ticks/s. Camera rows pool two windows and use the larger observed HWM at second 13. One tick is about 0.083 percentage points per window. The P13/S26 gap cannot establish a speedup or regression. Bus and transport bytes, SSH and browser cost are excluded.
- 旧参考线为单核 2%、10 MiB。所有实测采集器均在范围内。S26 的存储计数由相机监督器巡检后发布，EdgeScope 读取本机快照。录像目录巡检的 CPU 属于相机服务。本次未测 v4 相对 v2 的独立增量。
- All measured collectors met the prior 2% and 10 MiB reference budgets. The camera supervisor owns archive scans and publishes counters. EdgeScope reads a local snapshot. This comparison does not quantify the incremental cost of a v4 peer.

## 2　同步 GPU 读取 / Blocking GPU read

[采样顺序 / Loop](../agent/main.cpp) · [GPU 读取 / GPU read](../agent/rockchip.cpp) · [相机快照 / Snapshot](../agent/camera.cpp)

- 仅对临时采集器启动 strace。两次各三条，GPU utilisation 的六次首读耗时 100.286–100.456 ms。独立计时不挂跟踪器。对照 B 仅将该读数置空，保留频率等字段。A/B/B/A 各 15 条，均取得有效 v2。差值采用 `camera.now_ns / 1e6 − mono_ms`，从单调时钟采样起点到收到监督器快照，起点精度 1 ms，未计随后附加诊断、编码、网络及渲染。
- Two three-sample strace runs targeted only the temporary collector. Six GPU utilisation reads took 100.286–100.456 ms. Timing trials ran separately without tracing. Control B emits null for that reading only, retaining GPU frequency. Each leg in A/B/B/A produced 15 valid v2 records. The difference between the camera receive timestamp and the sample start uses the monotonic clock with 1 ms start resolution. Later diagnostics, serialization, network and rendering are outside this interval.

| 采样开始到相机快照 / Start to snapshot | n | 中位数 / Median ms | p95 ms | 单核 CPU / One core |
|---|---:|---:|---:|---:|
| A · S26 | 30 | 135.34 | 150.91 | 1.21% |
| B · 跳过 GPU 利用率 / Skip GPU utilisation | 30 | 27.87 | 46.19 | 1.12% |

**结论**　等待时间是主要差异。中位数降低 107.48 ms。CPU 数据不能证明同等比例节省，摄像头的模型耗时、结果年龄和端到端延迟也没有据此改善的证据。

**Interpretation**　Waiting dominates the difference. The median fell by 107.48 ms. CPU savings are uncertain. This says nothing about faster inference, fresher detections or lower camera end-to-end latency.

## 3　订阅和诊断 / Subscriptions and diagnostics

- 现役 P13 网关使用两个本地 SSE 订阅，分别接收 20 与 27 条实时记录，11 条序号及会话重叠。订阅前、末个订阅断开并等待后，均未发现板端采集器。一次 12.71 秒的同进程观察中，采集器与 sshd 合计 15 ticks，约单核 1.18%，RSS 合计 10,624 KiB，包含共享页。sshd 的零增量受时钟粒度限制。订阅重叠由流记录核对，CPU 窗口未单独分离双订阅时段。未挂载推理探针。
- Two local SSE subscriptions on the installed P13 gateway received 20 and 27 live records with 11 common sequence numbers in one session. No agent was observed before subscribing or after the last disconnect and grace interval. A 12.71 s observation of one agent and its sshd gave 15 combined ticks, about 1.18% of a core, and 10,624 KiB combined RSS including shared pages. Zero additional sshd ticks is resolution limited. Stream overlap was checked separately. The CPU window does not isolate the two-subscriber period. No inference probes ran.
- [Relay](../web/relay.mjs) 每个配置共享流，末页退出约 2 秒后停采。历史上限 901 条或 15 分钟。慢客户端写队列超过 512 KiB 时断开。网关进程仍驻留主机。相同设备配置成多个 profile 时仍可能重复采集。
- Relay shares one feed per profile and stops it after about two seconds idle. Retention is capped at 901 points or 15 minutes. Clients with more than 512 KiB queued are disconnected. The host gateway stays resident. Duplicate profiles can duplicate collection.
- [文件访问 / File access](../agent/files.hpp) 会枚举后排序。[进程 / Process](../agent/system.cpp) 的 32 进程、256 线程限制作用在枚举之后。[诊断 / Diagnostics](../agent/diagnostics.cpp) 每次读取相机快照都遍历录像进程的 fd，有客户端时还读 TCP 表。第二次三样本跟踪共 78 次 readlinkat。该开销会随 fd 数量变化，当前现场没有 RTSP 客户端。
- Directory reads collect and sort entries before the process and thread limits of 32 and 256 apply. Native camera diagnostics walk recorder descriptors on each snapshot and read TCP tables with active clients. The second three-sample trace recorded 78 readlinkat calls. This work can grow with descriptor count. No RTSP clients were active.

## 4　下一步验收建议 / Proposed acceptance checks

| 优先级 / Priority | 改动与判据 / Change and gate |
|---|---|
| P0 | 保留默认 1 Hz。GPU 利用率改为按需，默认缺测明确显示未知。相同空闲场景重跑，快照获取 p95 目标低于 60 ms，完整采样的 CPU 与 RSS 保持在原预算内。 / Keep 1 Hz. Make GPU utilisation opt-in with an explicit unknown value. Target snapshot p95 below 60 ms under the same idle workload and retain the current CPU and RSS budgets. |
| P1 | 逐客户端、写入进度详情按需或降频。保留 1 Hz 的主路、检测、预录、卷状态和存储告警。用有无客户端、写入压力、重启及 fd 复用对照验证，缺测不解除告警。 / Gate or decimate per-client and writer detail. Maintain 1 Hz core health and storage alerts. Test clients, writer pressure, restart and descriptor reuse. Missing observations must never clear an alert. |
| P2 | 限制目录读取量与单次字节量，低频刷新设备拓扑。测大进程表、设备热插拔、多个订阅和慢连接。重连不得自动启动探针。 / Bound enumeration and bytes, refresh topology less often, and test large process tables, hotplug, shared subscriptions and slow links. Reconnect must never start tracing. |

以上为候选设计。试验没有改变线上采集器、主机网关、相机服务或正式配置。 / These are proposals. The deployed collector, gateway, recorder and configuration were unchanged.
