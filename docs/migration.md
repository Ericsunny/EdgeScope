# Replacement gates · 替换验收

Test an independent candidate at each step. Commit and push only after the specified check passes. Production cutover is a separate decision. Keep live services, tracing policy and boot configuration unchanged. Treat hardware evidence, isolated fixtures and historical replay separately.

每步先在隔离环境验收，通过后独立提交推送。正式替换另作决定。现役录像、追踪策略和启动配置保持不变。实板、隔离样本和历史回放分别标注。

| Stage | Acceptance | 验收标准 |
| --- | --- | --- |
| P09 | Preserve integer time through 104, 105 and 365 days. Import legacy S22 data without conflating ISP and completion rates. Exercise state and alarm differences. | 验证长时间戳、旧 CSV 双帧率、事件与写入状态、异常提示。 |
| P10 | Read the v2 snapshot directly with owner, length, version and identity checks. Verify live business fields without either old command in the new collector path. | 新进程不调用旧命令，直读 v2，拒绝错包，实板复核业务数据。 |
| P11 | Opt in to bounded accelerator timing. Validate pairing, explicit stop, timeout, lost connection and target exit on isolated tasks. Report unavailable hardware honestly. | 独立任务验证分段计时与四条清理路径。实板 RKNN、RGA 等价性另列。 |
| P12 | Display per-client RTSP backlog and writer phases, queue latency, rates and observer availability. Verify nonzero fixtures, identity changes and unsupported inputs. | 验证逐客户端、写盘诊断、非零积压样本、代次切换与降级。 |
| P13 | Clean builds, staged installation and rollback, comparative full-path measurements, fault checks, bilingual UI and a go/no-go decision. | 干净构建、隔离安装回退、完整链路对照、异常与双语验证，最后判定能否替换。 |

A successful engineering stage is insufficient by itself to retire old tools. A removal decision also requires target-hardware parity for the relevant operational scenarios.

阶段功能验收和下线决策分开。旧组件下线还需要在对应的实际运行场景验证等价性。

## P09

Windows tests passed, including synthetic 104, 105 and 365 day snapshots with a 1 ns handoff. Replayed 19 legacy S22 rows. Of 18 valid pairs, median completion was 30 fps and median main ISP rate was 29.9213 fps. The missing baseline stayed empty. All 36 fields agreed on each of four recorded idle snapshots. Status now distinguishes event activity and writer busy, with volume, generation, non-age rejection counts and warnings.

Windows 测试通过，合成 104、105、365 天样本保留 1 ns 交接时间。回放 S22 历史 19 行，18 对有效点的处理帧率中位数 30、主路采集帧率中位数 29.9213，首点留空。4 份空闲快照每份 36 个字段复核一致。界面区分事件活动和写入忙，补齐存储状态、代次、其他匹配拒绝及异常提示。

## P10

The Linux agent reads local v2 packets via SOCK_SEQPACKET. GCC 9.4 VM tests rejected incorrect peers, truncated and oversized messages, incompatible versions and instance changes. Replaced supervisor fixtures were rediscovered. AArch64 GCC 9.3 build passed. On RK3568, five matching serials had zero differences across the selected supervisor, progress and timing fields. Two simulated subscribers shared one native feed without a legacy reader. The original command was used only as a separate reference.

通过同机 SOCK_SEQPACKET 直读 v2。VM 测试拒绝错误对端、短包、超长包、版本及实例错配，模拟服务更换后重新发现。交叉构建成功。RK3568 上独立参考命令与新采集器的五组相同序号，核对监督器、进度与时效字段无差异。双订阅共享一条原生流，原命令只作独立对照。

## P11

A separate opt-in reader uses private tracefs instances and unique uprobe groups. Global uprobe definitions exist during the session. Attaching can perturb every process mapping the same image, even with PID-filtered reporting. Use only on an approved idle test system. The browser starts one 60 s session per configured profile with no auto-retry. The last viewer leaving closes its pipe. The basic collector never attaches. Verify the worker PID before each run.

The VM fixture produced complete calls. A duration limit, an interrupt, pipe EOF and target exit each left no private instance and the original empty uprobe definition hash. Build with `make test`, run `build/timing-target 9` on an isolated VM, then target its PID in a second terminal. Synthetic scheduler and driver events separated 7 ms asleep from runnable time and paired a 2 ms RGA job. Post CPU subtracts descheduled time. Wait covers sleep to wake inside a submitted ioctl, never pure accelerator execution time. RGA spans driver submission to interrupt across the device. Lost windows are invalid. VM hardware counters stayed null. No probes were attached to the production service.

独立工具使用私有 tracefs 实例和唯一探针组。会话期间存在全局 uprobe 定义，即使按 PID 过滤，映射同一文件的其他进程也可能受扰。只在授权的隔离测试环境使用，每轮核实工作进程号。网页每个配置共享一轮 60 秒计时，不自动重试，最后一页离开即关闭管道。普通采集器不启探针。

虚拟机上执行 `make test` 后运行 `build/timing-target 9`，在另一个终端指定该 PID。实测取得完整调用，超时、显式中断、管道断开和目标退出四种结束路径均无残留实例，全局定义哈希恢复。合成事件验证睡眠至唤醒 7 ms，不含等待调度，RGA 成功配对 2 ms。后处理 CPU 估算扣除被调离时间，NPU 等待只计提交 ioctl 内睡眠到唤醒，不能代表硬件纯执行时间。RGA 统计全设备驱动提交至中断。丢失窗口作废。虚拟机缺失的硬件指标留空，生产相机未挂探针。

## P12

For compatible v1 shared summaries, verify the recorder's parent and start time, pin each descriptor with O_PATH and validate name, type, UID, length, version and sequence before consuming data. A live inode maps a per-client Send-Q. A 90 kHz clock maps ring lag. Oldest wait, current and peak I/O, rate baselines by generation, capacity rejects and optional reclaim / throttle decisions now have separate fields. The panels do not load a kernel observer.

Three isolated Linux test passes used two loopback endpoints, a bounded 64 KiB send with a small receive buffer, nonzero TCP backlog, PLAY / SETUP, 600 ms ring lag, 66 ms peak queue wait and 8 ms reclaim fixtures. Disconnection, wrong owner, odd sequence, unsupported version and stale preview degraded safely. Gateway tests covered new generations, counter reset and gaps. The RK3568 read-only comparison matched five serials. The live system had no RTSP clients and an idle writer, so nonzero load and kernel data are fixture evidence only.

针对兼容的 v1 摘要，校验录像进程的父进程与启动时间。用 O_PATH 固定对象，核对名称、类型、属主、长度、版本和发布序列。通过套接字 inode 关联 TCP Send-Q，按 90 kHz 换算环形缓存滞后。分别显示最早排队、当前与峰值 I/O、分代速率、容量拒绝、可选内核回收和限速判断。面板不加载内核观测模块。

隔离 Linux 样本连续通过三轮。回环连接使用小接收缓存和一次 64 KiB 发送，验证非零 Send-Q。共享区样本覆盖 PLAY、SETUP、600 ms 环形缓存积压、66 ms 排队峰值、8 ms 回收，以及断开、父进程不符、奇数序列、未知版本与预览过期。网关覆盖代次切换、计数回退与时间缺口。RK3568 五组同序号基础快照一致，现场无 RTSP 客户且写入空闲，非零负载与回收数据仅有隔离证据。
