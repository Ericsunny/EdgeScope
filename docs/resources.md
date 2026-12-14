# Process resources / 进程资源

Stages ship independently. A source release does not update a running device. Use a matching gateway and agent for optional switches. Missing metrics stay unavailable on old agents.

各阶段独立发布源码，运行中的设备不会自动更新。可选开关需网关与采集器配套。旧采集器缺失的指标保持不可用。

| Stage / 阶段 | Acceptance before push / 推送前判据 |
| --- | --- |
| P23 | Match kernel CMA, thread totals, open FD counts and soft limits. Exercise truncation, exit and PID reuse. / 对齐内核 CMA、线程总数、FD 数及软限制，覆盖截断、退出、PID 复用。 |
| P26 | Opt-in bounded classification. Deduplicate aliases and shared buffers, reject partial totals. Check live fdinfo. / 按需分类，限制扫描量，去重重复和共享引用，残缺时拒报总量，对照实板 fdinfo。 |
| P24 | Match thread switch rates and per-process I/O on supported Linux. Test resets, gaps and unavailable board counters. / 核对线程切换和进程 I/O 速率，覆盖重置、缺测、板端不支持。 |
| P25 | Opt-in rollup only. Verify PSS with Linux and board readings, no implicit full scan. / 按需只读汇总，核对 Linux 和实板 PSS，禁止隐式扫描完整映射。 |
| P27 | Distinguish sustained growth, plateau and recovery. Never count repeats or clear on missing data. / 区分持续增长、平台和回落，缓存不重复计数，缺测不消警。 |
| P28 | On RK3568 compare P2 and final at 1 Hz in ABBA order. One-core CPU ≤1% basic and ≤1.5% camera, VmHWM ≤5 MiB, camera read offset p95 <60 ms. No service restart, new loss, stale results, encoder or return failures. / 同板 1 Hz 正反序对比，基础与相机单核开销分别不超过 1% 和 1.5%，峰值常驻不超过 5 MiB，读到相机状态的偏移 p95 小于 60 ms。不中断服务，不新增丢帧、超龄、编码或归还失败。 |

## P23 · CMA, threads and FDs / CMA、线程与 FD

`edgescope --unit example.service --count 6` samples memory and field 20 of stat every tick. The Hardware view uses `linux.memory.CmaTotal_kib` and `CmaFree_kib`. Processes shows `thread_count` separately from the listed threads. Every five seconds, read numeric directory entries and the soft open-file limit for selected processes only. No link inspection in this path. Cache `process.fd` by PID and start ticks, using monotonic `sample_ms`. A new identity may wait one cycle. Beyond 4,096 per PID or 8,192 total, count is null. Missing, denied, unlimited and zero are never converted into the same number.

硬件页每拍更新 CMA，进程页用 stat 第 20 项显示线程总数，另列采样线程数。仅对选定进程每 5 秒枚举一次数字目录项并读取 FD 软限制，默认不解析链接。按 PID 与启动时钟缓存，单调时间戳标明实际采样时刻，新身份最多等一轮。每进程上限 4096，整轮 8192。超限不报总数，缺失、拒绝和无限制均不伪装成零。

RK3568 #68, Linux 4.19.232, 15 samples. Three refreshes matched procfs across supervisor, recorder and detector. Threads 1/5/1, FDs 12/24/16, soft limits 1024. CMA total 16,384 KiB. A separate read showed 8 KiB free, refresh samples 12/0/0 KiB. Free pages fluctuate. They cannot establish allocation failure or identify a buffer owner. Unit fixtures cover missing data, measured zero, clipping, cache expiry and PID reuse.

同板 15 拍，三次刷新均与独立读取的进程计数一致。管理、录像、检测进程分别为 1/5/1 线程，12/24/16 个 FD，软限制均为 1024。CMA 总量 16384 KiB，另读空闲 8 KiB，三次刷新为 12/0/0 KiB。空闲页会波动，不能据此判定分配失败或归因某个进程。替身覆盖缺测、真零、截断、缓存过期和 PID 复用。
