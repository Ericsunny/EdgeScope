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

## P26 · DMA-BUF

Use `--fd-detail` or `"fdDetail": true` with a target. Disabled by default. Up to 512 descriptor links per five-second round are classified locally. Only recognized DMA links are checked against fdinfo size and exporter, with device/inode checks around the read. No payloads, paths or exporter strings leave the agent. Missing metadata, detected races or budget exhaustion invalidate affected totals. A directory walk is not an atomic snapshot. Unrecognized link spellings fall under other categories.

目标配置加 `"fdDetail": true` 或命令行加 `--fd-detail`，默认关闭。每 5 秒最多分类 512 条链接。仅对识别到的 DMA 链接读取 fdinfo 的大小和导出者，前后核对设备号与 inode。不读载荷，不输出路径或导出者。缺字段、发现竞态或超限时相应合计无效。目录遍历不具备原子性，未识别的链接形式会归入其他分类。

`process.fd.types.dma` counts FD references and distinct objects per process. `linux.target.dma` deduplicates the selected group and counts distinct objects held by multiple selected PIDs. Never add process totals, PSS or CMA. Kernel fdinfo count includes other references. Shared hardware use does not require FDs in two processes.

进程内按对象去重，目标组再按设备号与 inode 去重，共享指多进程同时持有的可见对象。进程容量不可直接相加，也不能与 PSS 或 CMA 相加。fdinfo 的 count 包含其他引用，硬件共享也未必体现为跨进程持有。

Two board refreshes matched independent fdinfo and stat. Recorder 9 objects / 22,372,352 B, detector 8 / 13,668,352 B. Group 17 references, 17 objects, 36,040,704 B, 0 shared. Fixtures verified aliases within a process and sharing across processes, inconsistent sizes, missing exporter and clipped inspection.

实板两次刷新与独立读取一致。录像 9 个对象 22372352 字节，检测 8 个对象 13668352 字节，合计 17 次引用、17 个对象、36040704 字节，跨进程共享为 0。同进程重复引用、跨进程共享、大小冲突、导出者缺失与扫描截断由替身验证。

## P24 · Task activity / 线程切换与进程 I/O

`--task-detail` or `"taskDetail": true` with a target reads per-thread status and process io each tick. The default path skips both. `threads[].switches` reports voluntary and involuntary switches/s for the listed TID only. The leader does not represent all threads. `process.io` separates storage accounting (read_bytes/write_bytes) from syscall traffic (rchar/wchar). Neither establishes media durability. Use actual monotonic intervals. Initial readings, missing fields, resets, changed identity and gaps over 2.5 intervals yield null rates. Status distinguishes readable, partial, denied and unavailable counters.

对目标启用以上开关，每拍读取所列线程各自的 status 和进程 io，默认跳过。主线程的主动与非主动切换不能代表全进程。区分存储层计账与读写系统调用字节数，均不证明介质已持久化。速率按单调时钟实测间隔计算。首拍、缺字段、计数回退、身份变化和超过 2.5 个周期的间隙显示缺测。状态区分可读、部分可读、无权限和不可用。

VM control wrote and synced 16,384 B in a 500 ms interval. Both write rates were 32,768 B/s, then zero. Two active threads showed 112–114 voluntary switches/s each. Board recorder leader showed 69 voluntary and 22 involuntary switches/s in the final interval. All three processes correctly returned unavailable I/O on #68 (no PID io file, CONFIG_TASKSTATS unset).

Linux 虚拟机在 500 ms 区间内写入并同步 16384 字节，两项写速率均为 32768 B/s，下一拍为零。双线程负载各约 112–114 次主动切换/s。实板录像主线程末拍为主动 69、非主动 22 次/s。#68 未启用 CONFIG_TASKSTATS，缺少进程 io，三个进程均正确显示不可用。

The first P24 build passed GCC 9 but failed the hosted compiler's maybe-uninitialized check. Emit null on missing keys directly. Keep updating baselines on long intervals without resetting a local optional. Warnings remain fatal.

P24 首轮通过 GCC 9，在托管编译器上触发可能未初始化的警告。缺失字段直接输出 null，长间隔仍更新基线，移除局部可选值的重置操作，保留严格警告检查。

## P25 · PSS

`edgescope --pid 123 --pss --count 1` takes a synchronous one-shot reading. In a stream, use `--pss` or `"pss": true` with a target. One background batch reads up to 32 smaps_rollup files at most once every 30 seconds, without queuing more work. No worker and no rollup access by default. The first sample is pending. `process.rollup.sample_ms` records batch start and the panel shows its age. The worker checks start ticks before returning. Shutdown joins any in-flight read. Unsupported kernels never fall back to full smaps.

单次命令同步读取。连续采样在目标配置中按需启用，默认不创建线程、不读取汇总。至多一个后台批次，每 30 秒最多读 32 个进程的 smaps_rollup，不积压下一批。首拍等待，面板按批次开始时间显示年龄。返回前核对启动时钟，退出时等待在途读取结束。内核不支持时不回退到完整 smaps。

PSS apportions resident shared pages. Private is Private_Clean + Private_Dirty. Neither measures physical DMA allocation. Linux VM one-shot 150 KiB PSS, 128 KiB private matched direct reads. On #68 three pending records resolved by the next 1 Hz tick to 726 / 96,191 / 19,846 KiB PSS. Adjacent independent reads differed by at most 10 KiB. Live readings are not simultaneous.

PSS 按共享比例分摊驻留页，私有值合计干净页与脏页，两者都不代表 DMA 物理分配量。虚拟机单次 PSS 150 KiB、私有 128 KiB 与直接读取一致。实板三个进程首拍等待，次拍为 726 / 96191 / 19846 KiB，与前后独立读数相差最多 10 KiB，现场并非同一时刻采样。

## P27 · Growth hints / 资源增长提示

The relay tracks up to 32 PID/start pairs within a single feed. Ignore two initial refreshes per metric. Use seven distinct valid observations, 5–7.5 s apart, spanning at least 30 s. Require no decreases, at least four increases, and net growth of six FDs, four distinct DMA objects or 1 MiB of distinct DMA capacity. Only the latter two require FD detail. Each metric clears after two independent readings at or below its own baseline. Missing data breaks the trend and leaves an existing hint unresolved within the tracking bound. Reconnection or PID reuse starts over. No retained time series of descriptor names, no automatic intervention.

网关只在同一会话中跟踪最多 32 个 PID 和启动时钟组合。每项跳过最初两次刷新，再看七个有效且独立的点，间隔 5–7.5 秒，跨度至少 30 秒。要求无回落、至少四次上升，同时净增达到 6 个 FD、4 个 DMA 对象或 1 MiB 去重容量中的对应门槛。后两项需开启描述符详情。每项连续两次回到基线或以下才解除，缺测打断趋势，在跟踪上限内保留未确认提示。重连或 PID 复用重新计数。不保留描述符名称历史，不自动干预。

These are investigation thresholds. A growing workload can be legitimate. A stable count can hide replacement of objects. The VM opened eight additional descriptors and released them. The 53-sample replay flagged samples 43–52, clearing on the second low observation. Fifteen board samples with all options on showed 17 objects throughout. This short run cannot rule out leaks. Tests cover cached samples, plateaus, resets, gaps, missing values and compact streams. Both dashboard languages were replayed on a separate local port.

门槛只用于提示排查，业务扩张也会触发，计数稳定也可能发生对象替换。虚拟机增开八个 FD 再释放，53 拍回放中第 43–52 拍有提示，第二次独立低值解除。实板开启三项选配的 15 拍始终为 17 个对象，短测不能排除泄漏。测试覆盖缓存、平台、重置、间隙、缺测和紧凑传输。中英文页面在独立本机端口回放验证。

## P28 · Board comparison / 实板对照

2026-12-14 · RK3568 #68 · Linux 4.19.232 aarch64 · S26 v4 · GCC 9.3, C++17, -O2 · 100 ticks/s

A is the installed P2 binary copied into tmpfs. B is the candidate built from the native sources in 6cdc522, unchanged by the P27 gateway and P28 evidence. SHA-256 follows in A/B order. The live gateway and recorder were left in place.

A 是现役 P2 程序在内存盘的副本，B 使用 6cdc522 的原生代码构建。P27 只改网关和相关测试，P28 记录验收，两者均未改变采集器构建输入。下列 SHA-256 按 A/B 排列。未替换现役网关和录像服务。

```text
0459b15e88a167f974e5421fb58686cb0d54dd3550f8485acc585cfc32ebd5de
17ed58e4e8a6e72fe0aa7b49c5d973e992fa232cdc6e35c9e91e38e56cec415b
```

Run each default profile in ABBA order. Use `nice -n 19 ./edgescope --interval-ms 1000 --count 15` for basic and add `--unit entrance30.service --camera` for camera. No client, active event or production probe. Follow the [P2 method](lightweight.md) for middle 12 s CPU, observed VmHWM at second 13, and nearest-rank p95 of `camera.now_ns / 1e6 - mono_ms` across 30 snapshots. Offsets exclude later serialization, transport and display. Bytes are standalone NDJSON, without SSH framing. The optional row adds all three process switches in one separate 15-sample run.

基础与相机默认模式分别按 ABBA 顺序，nice 19，每轮 15 拍。无客户端、无在写事件，不挂载业务探针。沿用 P2 口径，按中间 12 秒的进程时钟和实际时长加权计算单核 CPU，第 13 秒读 VmHWM。各版合并 30 拍按最近秩算快照偏移 p95，不含后续序列化、传输和显示。字节数取独立 NDJSON，不含 SSH。选配行单独开启三个开关实测 15 拍。

| Profile / 配置 | CPU % | HWM KiB | B/sample | p95 ms | v4 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Basic A / 基础 | 0.416 | 3056 | 1812 | — | — |
| Basic B / 基础 | 0.458 | 3192 | 1854 | — | — |
| Camera A / 相机 | 0.999 | 3028 | 5050 | 53.79 | 30/30 |
| Camera B / 相机 | 0.874 | 3216 | 5315 | 48.60 | 30/30 |
| Camera B + options / 相机全选配 | 1.332 | 3464 | 6740 | 60.51 | 15/15 |

Both defaults passed. The basic comparison differed by one tick and camera by three. These short runs do not establish a speedup. Camera B added 188 KiB observed HWM and about 265 B per record. The optional run exceeded the default 60 ms offset target, so keep heavy diagnostics off by default. During 153.397 s covering both comparisons the same healthy instance completed 4,602 frames and accepted 2,301 detections. Ready pre-roll, zero restarts, gaps, stale rejects, encode or return failures. No long-run, loaded-client or production replacement claim.

两组默认配置通过。基础相差一个时钟计数，相机相差三个，短测不足以证明提速。相机 B 观测高水位增加 188 KiB，每条增加约 265 字节。选配全开超出默认 60 ms 偏移目标，保留按需开启。两组对照覆盖 153.397 秒，同一实例完成 4602 帧，接受 2301 条检测结果，预录就绪，重启、丢帧、超龄、编码与归还失败均为零。未验证长稳、客户端负载或生产替换。

A separate syscall check followed only the temporary collector for three records per mode. Both opened three FD directories. Default vs all options showed 0/69 FD link reads, 0/17 fdinfo opens, 0/21 task status reads, 0/9 PID io attempts and 0/3 rollup opens. Neither opened full smaps. In the opt-in run the detector sampled in D at 1 Hz while accepted counters advanced. Finer spot reads showed S, R and D with rknpu_submit_ioctl observed. A periodic sample alone cannot establish a hang.

另用系统调用跟踪只观察临时采集器，每种模式三拍，均打开三个 FD 目录。默认与全选配分别有 0/69 次 FD 链接读取、0/17 次 fdinfo、0/21 次线程状态、0/9 次进程 io 尝试、0/3 次汇总打开，两者均未打开完整 smaps。选配轮次中检测进程在 1 Hz 采样点均为 D，接受数持续推进。更细的抽查见 S、R、D 及 rknpu_submit_ioctl，仅凭定频快照不能认定卡死。

[Sanitized measurements / 脱敏观测](resources-board.json) · [Recompute recorded checks / 复算记录](../tests/resources-board.test.mjs) · `node --test tests/resources-board.test.mjs`
