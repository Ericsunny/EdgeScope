# P34b · Guarded camera timing / 相机主动计时保护与对照

[Terminal and sharing / 终端和共享](terminal.md) · [Earlier interrupted run / 上轮中止记录](observer-board.md)

## Gates / 验收步骤

1. **Review the stop / 还原停止路径**. Distinguish a camera fault from an observer identity failure. Require an observed counterexample, a regression case and explicit limits on historical attribution. 区分真实故障和身份识别失败，保留实板反例、回归用例和历史归因边界。
2. **Validate without attachment / 无挂载复核**. Require matched unit, unique worker, correct executable, same camera, pre-roll, idle client list and no existing trace session. Exercise conflicting roots, multiple workers, wrong image, stale input, counter changes and trace loss. 核对进程链、唯一目标、可执行文件、业务身份、预录、空闲和追踪基线。反例包括多个独立监管进程、多个推理进程、错误镜像、超龄、计数变化及追踪丢失。
3. **Measure / 实板对照**. Compare identical loads before, during and after manual timing. Require at least eight seconds of trace reports, 90 matched calls, RKNN and RGA data, no loss, final remaining time zero, successful process exit and complete thread endpoints. Stop on a health change or disconnect. 同一负载下逐轮记录前、中、后三窗。要求至少八秒报告、90 次配对、RKNN 和 RGA 数据、无追踪丢失、末条剩余零秒、成功退出和完整线程首尾。业务异常或断开立即撤销。
4. **Protect service / 业务保护**. Require at least 29.5 completed frames/s and 14.5 accepted results/s in each window, driver sequence matching completions, same service boot and PIDs, no new gaps, stale results, encode or return errors and no trace leftovers. 每窗完成率至少 29.5 fps、接受率至少 14.5 Hz，驱动序号差等于完成帧数。服务与进程保持一致，丢帧、超龄、编码失败和归还错误无新增。追踪资源必须清零。

## Failure mechanism / 停止机制

In the previous run the only helper error was `camera safety stop`. The helper tested both worker identity and a camera snapshot. The gateway sampled at 1 Hz and could miss a fork lasting only milliseconds. The old resolver rejected *any* second live task named `camera_service`. The camera's [service loop](https://github.com/Ericsunny/rk3568-camera-driver/blob/c8c5312/src/service/supervisor.cpp#L237-L265) forks a short-lived scanner which inherits the name. A healthy frame snapshot can therefore coincide with a zero worker lookup.

上轮助手只记录了 `camera safety stop`，这一分支同时检查推理进程身份和相机快照。网关每秒采样，可能错过毫秒级子进程。相机定期 fork 巡检子进程，进程名继承自监管进程。旧版只要读到第二个同名存活进程就返回零，导致快照健康时仍可能停止。

The initial 36 s passive run passed 70 checks. Another 95 periodic samples missed scanner overlap. In a separate read-only test, a temporary witness checked membership every 15 ms and ran the old and new resolvers in succession when an extra process appeared. Three of four transitions exposed the old duplicate-name rejection. All three matched a direct child of the real supervisor. The new lookup returned the original worker in all four cases. One child was still visible to both implementations. The others could exit between reads. A fixture replays the same topology in both list orders. This reproduces the failure path. The earlier run had no branch identifier, so its exact trigger remains unproven.

首次只读 36 秒、70 次检查均通过，另一组固定周期 95 次未碰到扫描。定位阶段单独使用临时只读程序每 15 ms 检查进程组，仅在发现额外进程时先后调用两版识别逻辑。四次变化中三次捕获原逻辑同名拒绝，均为真实监管进程的直接子进程。新版四次均指向原工作进程。其中一次两版都读到了子进程，其余可能在两次读取间退出。另用固定拓扑、不同枚举顺序做回归。已复现误停路径，历史单次停止没有分支标识，无法证明唯一原因。

## Implementation / 关键设计

* [worker.hpp](../timing/worker.hpp) resolves the unique worker role and its two parents inside a bounded service cgroup. A same-name process is tolerated only as a direct child of that supervisor. A second root, extra worker, changed parent, mismatched executable device/inode/owner or truncated group fails. [main.cpp](../timing/main.cpp) checks the socket owner and recorder against the chain, the worker start time and the tracing lease. The [health guard](../timing/guard.hpp) records which predicate changed. No automatic retry.
* [relay.mjs](../web/relay.mjs) retains a bounded reason code. The dashboard shows probe setup time and helper CPU separately from the normal collector. Client-list leases and timing requests have separate clocks. An incomplete or failed timing window cannot be treated as a successful comparison. A zero countdown must be followed by a successful exit. Manual cancellation and restart between samples were checked in gateway fixtures only.

先按唯一推理角色向上确认录像进程和监管进程，只有该监管进程的直接同名子进程可以共存。独立第二根、重复工作进程、父链变化、可执行文件设备号、inode 或属主不符，以及截断进程组仍被拒绝。对照套接字返回的监管与录像 PID、推理进程启动时刻、健康计数和控制管道。停止原因细分到具体条件，不自动重试。

网页显示安装耗时及助手单核 CPU，与常规采集成本分开。连接详情与计时各自限时。计时中止时对照作废，倒数归零后仍需确认成功退出。手动取消和两次采样间重新发起仅用网关模拟验证。

### Operating procedure / 使用与验证

Build matching agent and helper binaries. `make -j2 test CXXFLAGS='-O2 -Werror'` and `node --test web/test.mjs tests/*.test.mjs` cover Linux and gateway behavior. Run `edgescope-timing --check-camera entrance30.service --seconds 15` for the passive gate. It reads the existing status and checks the symbols without creating a trace session. With a native unit profile, select only `clients` and allow the reference to warm up before manually starting timing. A permanent `cameraDetail` profile can also supply the idle list. Reserve time for setup, cleanup and transport. Use the guarded unit route for cameras. The generic fixed-PID option has no camera health gate.

配套构建采集器和助手。上述 check-camera 命令只读原有状态和符号，不创建跟踪实例。原生相机配置可单选 clients，先建立基线，再手动请求计时。也可使用配置了 cameraDetail 的独立诊断配置。预留挂载、清理和传输时间。相机使用带保护的 unit 入口，通用 PID 模式没有相机健康检查。

The unit helper checks health about every 500 ms during setup and collection, between potentially blocking kernel calls. Shutdown and transport can extend past the configured collection duration. The guard is sampled and cannot detect every transient. The test relay also required recent data, age below 160 ms, temperature below 75 °C and no observer overruns. Those stricter test thresholds are separate from the helper's 200 ms age limit.

安装和采集中，助手约每 500 ms 检查一次业务状态，阻塞的内核调用须待返回。清理与传输另需时间，轮询无法捕获全部瞬时变化。专项验收还要求网关样本新鲜、结果年龄低于 160 ms、温度低于 75 °C 且无采集超时。助手自身的年龄上限为 200 ms。

## RK3568 · 2026-12-14 · Idle validation / 空闲实板验收

**Passed for short manual use / 短时手动诊断通过**. S26 on Linux 4.19.232 #68, 30 fps input and latest15, no client or event. The final passive gate ran 59 checks and received 30 healthy samples in 30 s. The default agent remained byte-identical to P34a. Native tests used GCC 9.4, the ARM64 build used GCC 9.3 and test processes ran at nice 10. No production switch, restart, active legacy probe or generated traffic. [De-identified measurements / 脱敏测量数据](active-samples.json).

同一 S26 服务在无事件、无预览、30 fps 输入和 latest15 条件下运行。最终候选只读 30 秒，59 次保护检查、30 条健康样本通过。常规采集器与 P34a 哈希相同。主机测试使用 GCC 9.4，ARM64 交叉编译使用 GCC 9.3，板端采集与计时使用 nice 10。没有切换现役版本、重启服务、使用旧版主动探针或制造业务流量。

| Run / 轮次 | Budget incl. setup / 含挂载预算 s | Setup wall / CPU ms | Relay end / 网关结束 s | Reports / calls | Result / 结果 |
|---|---:|---:|---:|---:|---|
| 1 | 13 | 564 / 215 | 14.514 | 13 / 187 | Excluded, relay timeout / 网关超时，剔除 |
| 2 | 11 | 474 / 187 | 12.616 | 11 / 157 | Complete / 完整 |
| 3 | 11 | 524 / 208 | 12.671 | 11 / 157 | Complete / 完整 |

1. The diagnostic run reached `left=0` at 14.092 s but lacked a successful SSH close acknowledgement before the 14.5 s outer timeout. No health failure was observed. The gateway rejected the run. After checking cleanup, a delayed-close fixture and a new passive gate, the two independent repeats used a shorter helper budget and seven-second reference intervals. The outer deadline and camera gates stayed unchanged.
2. Both repeats passed 21 checks each. In run 3, report 7 first recorded a same-name direct child. The worker stayed the same and the session completed. The web gateway returned complete comparisons twice. An offline Chromium replay of run 3 showed the final CPU, setup and comparison status in both languages.

1. 定位轮在 14.092 秒收到剩余零秒，但 14.5 秒外层超时前未确认 SSH 正常退出。没有观测到业务异常，网关判失败。核实资源清理、模拟退出延迟、重新完成无挂载预检后，两轮独立复验缩短了助手预算和参考窗，保持外层时限与相机保护阈值。
2. 两轮各通过 21 次检查。第 3 轮第 7 条报告首次记录到同名直接子进程，仍锁定原工作进程并正常结束。网关两轮均返回完整对照。用第 3 轮数据在 Chromium 离线回放，中文与英文均显示末条 CPU、挂载耗时和窗口状态。

### Matched camera windows / 同负载相机对照

Both repeats kept a native unit profile with `cameraDetail` and `taskDetail` enabled, a 1 Hz passive v2 reference and identical SSH sampling. Only the middle interval added the helper and its SSH channel. These are diagnostic costs. For the lightweight baseline see [P34a](observer-board.md). Rates use summed counter deltas divided by summed producer monotonic intervals. In each interval the driver sequence advanced by exactly the completion delta. Ages sample the latest accepted result, eight snapshots per interval and 16 per phase. Nearest-rank p95 here equals the sample maximum. DQ and completion are recorder timestamps. Neither age nor DQ measures glass-to-glass latency.

两轮固定开启原生相机和线程详情，保持 1 Hz 只读 v2 参考流与相同 SSH 采样，仅中间窗增加计时助手及其传输。常规模式成本见 P34a。帧率和接受率按生产端单调时间差与累计计数差合并计算，各窗驱动序号增量均等于完成帧增量。每窗抽取 8 个最新接受结果，每阶段 16 个，按最近秩计算的 p95 等于样本最大值，不能代表全帧分布。DQ 到完成取录像进程两处时间戳。两种时延均不含显示端。

| Phase / 时段 | fps | Hz | Age mean / p95 ms | Ready → accept ms | DQ → complete ms | System CPU % |
|---|---:|---:|---:|---:|---:|---:|
| Before / 前 | 30.000 | 14.928 | 55.52 / 62.24 | 0.391 | 13.998 | 18.69 |
| During / 中 | 30.006 | 15.003 | 54.91 / 61.03 | 0.354 | 14.620 | 20.31 |
| After / 后 | 29.994 | 14.926 | 55.86 / 61.32 | 1.203 | 14.593 | 18.33 |

Before, during and after totals were 418/418/422 completed frames and 208/209/210 accepted results. All six windows exceeded the gates. Whole-board busy rose by 1.80 percentage points relative to the mean of both flanks. The wider gateway request intervals included SSH startup, with 1 Hz system peaks of 41.92% and 39.90%. Their scope includes other work. The dashboard computes its own during-minus-before delta using 10/13/10 samples per repeat, including startup.

前、中、后合计完成 418/418/422 帧，接受 208/209/210 个结果。六个窗口均达标。与两侧均值比，整机忙碌率增加 1.80 个百分点。包含 SSH 启动的网关请求期间，整机 1 Hz 峰值为 41.92% 和 39.90%，包含其他任务。网页本身按每轮 10/13/10 条样本计算开启期间减开启前的差值，包含启动时间。

### Thread disturbance / 线程扰动

Use `/proc/PID/task/TID/{stat,schedstat,status}` endpoints, verifying start ticks and membership. CPU is scheduled runtime as a percentage of one core. Wait is runnable queue time per wall second. Voluntary and involuntary switches are per second. Read time is bracketed by uptime, with a maximum bracket of 180 ms. Two repeats span 14.400/14.480/14.375 s for task rates. The deltas below use during minus the mean of before and after. Helper threads exist only during timing.

每窗首尾核对线程集合及启动时刻。CPU 用调度执行时间折算单核百分比，等待用可运行队列累计时间差除以墙钟秒数，切换分主动与被动。用 uptime 包围读数，最大读取跨度 180 ms。前、中、后合并线程时间为 14.400/14.480/14.375 秒。下表差值为中间窗减去前后两侧均值，CPU 单位为百分点。计时助手与其传输只在中间窗存在。

| Task / 线程 | CPU pp | Wait ms/s | Vol/s | Invol/s |
|---|---:|---:|---:|---:|
| Recorder / 录像主线程 | 0.040 | -0.615 | 3.983 | -3.741 |
| MPP H.264 | 0.005 | 0.538 | -0.574 | 0.235 |
| Worker / 推理 | 1.228 | 0.520 | -0.099 | -1.385 |
| Supervisor / 监管 | 0.045 | -0.051 | 0.014 | -0.210 |
| Agent / 采集器 | 0.013 | 0.147 | -0.158 | 0.788 |
| Agent SSH / 采集传输 | 0.001 | 0.012 | -0.042 | -0.070 |

| Task / 线程 | Phase / 时段 | CPU % | Run queue ms/s | Vol/s | Invol/s |
|---|---|---:|---:|---:|---:|
| Recorder / 录像主线程 | Before / 前 | 5.270 | 8.411 | 68.958 | 23.194 |
| Recorder / 录像主线程 | During / 中 | 5.284 | 8.019 | 72.445 | 19.682 |
| Recorder / 录像主线程 | After / 后 | 5.217 | 8.857 | 67.965 | 23.652 |
| MPP H.264 | Before / 前 | 1.479 | 4.286 | 62.917 | 1.319 |
| MPP H.264 | During / 中 | 1.492 | 4.987 | 62.293 | 1.312 |
| MPP H.264 | After / 后 | 1.496 | 4.612 | 62.817 | 0.835 |
| Worker / 推理 | Before / 前 | 17.568 | 3.632 | 134.028 | 11.250 |
| Worker / 推理 | During / 中 | 18.497 | 4.178 | 134.323 | 9.945 |
| Worker / 推理 | After / 后 | 16.969 | 3.683 | 134.817 | 11.409 |
| Supervisor / 监管 | Before / 前 | 0.587 | 0.333 | 24.792 | 0.486 |
| Supervisor / 监管 | During / 中 | 0.634 | 0.346 | 24.793 | 0.276 |
| Supervisor / 监管 | After / 后 | 0.590 | 0.461 | 24.765 | 0.487 |
| Agent / 采集器 | Before / 前 | 1.153 | 0.681 | 3.056 | 0.903 |
| Agent / 采集器 | During / 中 | 1.061 | 0.674 | 2.901 | 1.796 |
| Agent / 采集器 | After / 后 | 0.944 | 0.371 | 3.061 | 1.113 |
| Agent SSH / 采集传输 | Before / 前 | 0.040 | 0.016 | 1.042 | 0.000 |
| Agent SSH / 采集传输 | During / 中 | 0.043 | 0.029 | 1.174 | 0.000 |
| Agent SSH / 采集传输 | After / 后 | 0.043 | 0.017 | 1.391 | 0.139 |
| Helper / 计时助手 | During / 中 | 8.591 | 22.933 | 665.470 | 20.373 |
| Helper SSH / 计时传输 | During / 中 | 0.039 | 0.003 | 1.105 | 0.000 |

The worker wait delta changed sign across repeats (+2.18 and −1.14 ms/s). The pooled increase is descriptive. The helper used 8.59% of one core with a peak observed HWM of 3,128 KiB. Process ticks gave 8.49% over the same endpoints. Its elapsed-weighted internal meter gave 8.27% over 21.03 s of reports after setup. The normal agent's 1.06% during timing excludes the helper. Trace handling can also charge time to the target and kernel.

推理线程可运行等待两轮分别变化 +2.18 与 −1.14 ms/s，方向相反，合并增量只描述本次现场。助手占单核 8.59%，观测到的内存高水位为 3,128 KiB。同一首尾的进程时钟计数估算为 8.49%。助手按挂载后 21.03 秒报告时长加权自报 8.27%。计时期间采集器的 1.06% 不含助手，部分探针处理也会计入目标任务和内核。

### Timing and cleanup / 计时与清理

22 reports, including the short final intervals, yielded 314 paired calls and 316 device-wide RGA jobs with zero reported trace loss. Call-weighted RKNN run/get were 41.45/5.18 ms, post-processing 0.81 ms and preparation through result 49.38 ms. Mean of the report-level NPU wait estimates was 37.12 ms. This is distinct from runnable wait. Elapsed-weighted RGA busy was 0.658%. Device jobs cannot be assigned one-to-one to camera frames.

22 条报告含末段短窗，配对 314 次推理，记录设备级 RGA 任务 316 个，追踪丢失为零。按调用次数加权，RKNN run/get 为 41.45/5.18 ms，后处理 0.81 ms，准备至结果 49.38 ms。各报告 NPU 等待估算的均值为 37.12 ms，和调度队列等待分开计量。RGA 忙碌率按时长加权为 0.658%，设备级任务不能逐帧归属。

The boot, service invocation, recorder, inference process, 3A and installed binaries were unchanged. From first to final check the camera completed 30,426 frames and accepted 15,212 results, with no gaps, stale results, encoder or return failures. Pre-roll stayed ready. No trace definitions, private instances or temporary processes remained. The two working directories were removed. Keep timing manual and short. Busy RTSP, event writing, sustained load and replacement of the installed tools remain outside this test.

首尾系统启动、服务实例、录像与推理进程、3A 和正式文件一致。全程累计完成 30,426 帧、接受 15,212 个结果，丢帧、超龄、编码与归还失败均为零，预录就绪。无探针定义、私有实例或临时进程残留，已清理两端临时目录。保留手动短测，未覆盖有预览、事件写入和长期负载，也未替换正式工具。

| ARM64 build / 产物 | SHA-256 |
|---|---|
| Agent | `93f552836d67153e40abbd4bcf722bc0529ed34aaab5c059fdd881ef46639f84` |
| Helper | `fbcfaa2aa03c1b50d3de7951c496f32e6e125351794bea1e591a140ba984dbb5` |
