# Observing a live camera / 运行中相机的观测开销

RK3568 · Linux 4.19.232 #68 · AArch64 GCC 9.3 · 100 ticks/s · 2026-12-14

## Test design / 设计

The same service, recorder, inference worker and boot stayed live. No stream clients or recording events were generated. The installed P28 gateway had no viewers. Candidate binaries ran from memory with matching SHA-256 on build and target. No changes to camera, service selection, recording files or installed tools. Test binaries ran at nice 10. This is a short comparison of an idle entrance camera, not a load or endurance test.

同一启动、服务、录像进程和推理进程全程在线。现役 P28 网关无订阅。构建机与实板核对 SHA-256，内存目录运行候选，nice 10。未更改相机、启动选择、录像文件、正式工具，也未人为制造预览或事件。这组短窗仅代表入口空闲状态。

* OFF has no EdgeScope stream. Every arm, including OFF, uses a passive 1 Hz v2 supervisor reference without tracing. The endpoint-only check below removes this continuous reader.
* P28 uses the verified installed binary copied to the same test location. BASIC uses P34 with `--unit entrance30.service --camera`. DETAIL adds `--modules threads,switches,io,fd,devices,clients --duration 40`. No GPU busy polling, PSS, BSP scan or active timing in this sequence.
* OFF、P28、BASIC、DETAIL 各取约 12 秒，再按相反顺序重复。每段使用 1 Hz 的同一只读 v2 参考流，不挂探针。OFF 只关闭 EdgeScope。P28 为现役二进制的同哈希副本。BASIC 为 P34 常规。DETAIL 额外读取线程、切换、进程 I/O、FD 分类、设备与连接，未开 GPU 忙碌率、PSS、BSP 和主动计时。

Take the differences of producer `completed` and `accepted` over `sent_ns`. Match driver sequence against completions. Check instance, errors, pre-roll, queue and clients throughout. Require ≥29.5 fps, ≥14.5 Hz, no new gaps, stale results, encode or return errors. CPU is one-core percent from per-thread schedstat runtime over elapsed time, SSH is the board transport parent only. Wait is runnable delay per second. Vol/invol are voluntary and involuntary context switches per second. Validate task start ticks and membership at both endpoints. Sum deltas and durations across both passes. Ages and DQ-to-complete are 26 snapshots of the latest result or frame per arm. The nearest-rank p95 is sensitive to individual samples.

业务用生产端时间差和完成、接受计数差，驱动序号差须等于完成数。逐轮核对身份、故障、预录、队列和客户端。门槛为至少 29.5 fps、14.5 Hz，丢帧、超龄、编码和归还失败无新增。以线程 schedstat 运行时间计算单核 CPU，SSH 只统计板端传输父进程。Wait 为每秒可运行等待，Vol/Invol 为每秒主动和被动切换。首尾核对线程启动时刻与成员，正反两轮累计差值除以累计时间。年龄和出队到处理完成各取 26 次最新快照，不能代表全部帧。p95 取最近秩，容易受单个样本影响。

| Mode / 模式 | CPU % | SSH % | HWM KiB | fps | Hz | Age avg / p95 ms | DQ → complete avg ms |
|---|---:|---:|---:|---:|---:|---:|---:|
| OFF | — | — | — | 30.001 | 15.001 | 54.92 / 61.76 | 14.37 |
| P28 | 0.925 | 0.037 | 3220 | 30.003 | 14.939 | 54.45 / 57.33 | 14.20 |
| BASIC | 0.355 | 0.041 | 3292 | 29.999 | 14.937 | 54.82 / 59.85 | 14.62 |
| DETAIL | 1.518 | 0.051 | 3276 | 29.988 | 14.974 | 55.74 / 62.40 | 14.28 |

| Role / 线程 | Mode / 模式 | CPU % | Wait ms/s | Vol/s | Invol/s |
|---|---|---:|---:|---:|---:|
| Recorder / 录像主线程 | OFF | 5.171 | 8.907 | 70.049 | 25.982 |
| Recorder / 录像主线程 | P28 | 5.305 | 7.645 | 69.389 | 21.646 |
| Recorder / 录像主线程 | BASIC | 5.281 | 7.927 | 69.188 | 22.858 |
| Recorder / 录像主线程 | DETAIL | 5.177 | 8.960 | 68.601 | 23.902 |
| MPP H.264 | OFF | 1.462 | 4.485 | 62.234 | 0.777 |
| MPP H.264 | P28 | 1.494 | 4.338 | 62.160 | 1.552 |
| MPP H.264 | BASIC | 1.493 | 4.360 | 62.441 | 0.818 |
| MPP H.264 | DETAIL | 1.495 | 5.439 | 62.635 | 1.634 |
| Worker / 推理 | OFF | 17.503 | 3.779 | 134.411 | 10.884 |
| Worker / 推理 | P28 | 17.272 | 3.119 | 134.572 | 7.556 |
| Worker / 推理 | BASIC | 17.149 | 3.912 | 134.655 | 10.182 |
| Worker / 推理 | DETAIL | 17.155 | 3.043 | 134.709 | 7.559 |
| Supervisor / 监管 | OFF | 0.567 | 0.291 | 24.795 | 0.245 |
| Supervisor / 监管 | P28 | 0.585 | 0.318 | 24.791 | 0.204 |
| Supervisor / 监管 | BASIC | 0.577 | 0.386 | 24.780 | 0.327 |
| Supervisor / 监管 | DETAIL | 0.593 | 0.256 | 24.760 | 0.245 |

Observed BASIC CPU was 61.6% lower than P28. The independent 100 Hz tick calculation gave 0.368% vs 0.939%. BASIC vs OFF changed mean age by −0.10 ms and worker wait by +0.13 ms/s. DETAIL vs BASIC changed mean age by +0.93 ms, encoder wait by +1.08 ms/s and recorder main-thread wait by +1.03 ms/s. Workload and scheduler variation remain. No individual module can be assigned these combined effects.

常规采集器较 P28 实测少用约 61.6% 的 CPU，独立 100 Hz 进程计数复核为 0.368% 对 0.939%。常规相对 OFF 的平均年龄变化 −0.10 ms，推理等待 +0.13 ms/s。组合详情相对常规的平均年龄 +0.93 ms，编码线程等待 +1.08 ms/s，录像主线程等待 +1.03 ms/s。调度与负载自身也会波动，不能归因给某一个模块。

## Reference cross-check / 去除持续参考流

OFF, BASIC, BASIC, OFF. Only the two endpoints read the passive camera reference per ~10 s interval. Recorder wait sums all five recorder tasks, including MPP. There are only four age observations per mode here, too few for tail estimates.

每窗约 10 秒，正反序只在首尾取相机计数。录像等待合计五个线程，包含 MPP。每模式只有四条年龄数据，不估尾延迟。

| Mode / 模式 | fps | Hz | Recorder wait ms/s | MPP wait ms/s | Worker wait ms/s |
|---|---:|---:|---:|---:|---:|
| OFF | 30.011 | 14.981 | 12.685 | 4.364 | 3.400 |
| BASIC | 29.997 | 14.949 | 12.373 | 4.058 | 3.651 |

The sign of the worker wait change was similar (+0.25 ms/s). Both controls include endpoint reads. Neither proves zero observer effect.

推理线程等待同向变化约 +0.25 ms/s。两组仍有首尾读取成本，不能证明零扰动。

## Earlier active timing candidate / 早期主动计时候选

[Subsequent P34b fix and completed retests / 后续 P34b 修复与完整复验](active-validation.md)

**Incomplete. No replacement of the installed command.** This section describes an isolated timing candidate outside the accepted P34a release. First attempt was stopped by a test assertion after 2.1 s without a timing row. A delayed fixture and non-attaching preflight passed before the second attempt. The retry included setup in a 15 s budget, with a separate stop before 18 s. Setup measured 495 ms inside the helper. Six complete one-second reports contained 90 matched calls, 91 device-wide RGA jobs and no reported trace loss. Mean RKNN run/get 41.46/5.09 ms, preparation through result 49.27 ms, mean RGA busy estimate 0.665%. Jobs are not per-frame attribution. The helper then emitted `camera safety stop` with nine seconds remaining in the last report. No automatic retry. The exact failed predicate was not logged. The active helper exited before its ending task read. This invalidates the planned during-window thread and helper CPU comparison. Do not substitute an estimate or zero.

**未完整通过，保留系统命令。** 本节为隔离主动计时候选，未纳入已通过的 P34a。首次在 2.1 秒无数据时被验收程序提前终止。延迟样本与无挂载预检通过后补测，安装计入 15 秒预算，另有 18 秒以内撤销保护。助手内测得安装约 495 ms。六个完整秒窗共配对 90 次调用，记录 91 个设备级 RGA 任务，无上报追踪丢失。RKNN run/get 均值 41.46/5.09 ms，准备到结果 49.27 ms，RGA 估算忙碌率 0.665%。不能把设备级任务逐一归给相机帧。末条报告尚余 9 秒，之后助手报安全停止，未自动重试，日志未能区分具体条件。结束快照时助手已退出，主动期间的线程和助手 CPU 对照作废，不能填零。

The independent gateway recorded 10 before, 9 request-active and 4 recovery samples. The request window includes startup and is wider than the six valid timing records. Camera throughput was 30.007/29.999/30.010 fps and 15.057/14.934/15.005 accepted/s. Latest-age means were 55.85/55.21/63.04 ms, including a recovery sample of 89.94 ms. Recovery needed five samples, so this is descriptive only. Peak sampled whole-board busy was 42.22% on the first attempt and 36.62% on the retry. These are system totals, not isolated probe cost. A subsequent independent 10 s passive check gave 29.999 fps, 14.902 Hz and 56.17 ms mean latest age.

网关记录开启前 10 条、请求期间 9 条、恢复 4 条。请求期间含启动，和六条有效计时范围不同。对应帧率 30.007/29.999/30.010，接受率 15.057/14.934/15.005，最新年龄均值 55.85/55.21/63.04 ms。恢复首条为 89.94 ms，只有四条，未达到五条阈值，仅作描述。两次尝试期间整机 CPU 采样峰值 42.22% 和 36.62%，包含其他任务，不能全归给探针。之后另取十秒被动复核为 29.999 fps、14.902 Hz、平均年龄 56.17 ms。

Both attempts ended with no leftover private instances, uprobe definitions or temporary processes. Camera instance and pre-roll were stable, with no new gaps, stale results or encode/return failures. At this point v2 scripts, live RTSP backpressure and active timing still required follow-up.

两次结束均核对私有实例、探针定义、临时进程无残留。相机实例和预录稳定，丢帧、超龄、编码及归还失败无新增。当时旧脚本、真实 RTSP 背压和完整主动计时仍需跟进。

### Reproduction and limits / 复核入口

Build and run the Linux native tests with `make -j2 test CXXFLAGS='-O2 -Werror'`. Run `node --test web/test.mjs tests/*.test.mjs` with Node 22 or later. Rebuild the same source with an AArch64 toolchain. Tested P34a agent SHA-256 `93f552836d67153e40abbd4bcf722bc0529ed34aaab5c059fdd881ef46639f84`. Compare the service counters and read `/proc/<pid>/task/<tid>/{stat,schedstat,status}` at both endpoints. Keep the same sensor, application mode and load. Do not enable active tracing in a routine comparison.

按上面命令执行原生与网页测试，交叉编译核对哈希。首尾读取相同进程、线程及业务累计量，保持传感器、业务模式与负载一致。常规复测不开主动追踪。本轮后续只读预检连续 15 秒共 30 次通过，不能据此推断提前撤销的具体原因或主动复测通过。

A later passive guard run completed 30 checks in 15 seconds. This neither identifies the earlier stop reason nor qualifies active timing.
