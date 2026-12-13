# Field investigations / 场景排查

[English](../README.md) · [中文](../README.zh-CN.md)

## Acceptance criteria / 验收条件

| Stage | Acceptance | 验收条件 |
|---|---|---|
| P23 · Person events | Check frame identity and decoding in two historical clips, compare both sampling phases and distinguish raw evidence, original delivery and offline recovery. Reject misaligned input and empty proof. No population recall from selected recordings. | 两段历史片段核对帧身份和解码、比较奇偶采样，分列原码流、原交付和离线恢复。拒绝错位和空凭证。已录片段不计算全量召回率。 |
| P24 · Slow reader | Use an isolated loopback RTSP producer. Compare a normal client alone and with a stalled reader. Observe a real server send queue above 64 KiB, verify 90 normal decoded frames per trial with continuous timestamps and check producer latency and bounded memory. | 虚拟机回环对照单正常端和正常端叠加停读端。要求实测服务端发送队列超过 64 KiB，正常端每轮解码 90 帧且时间连续，核查生产耗时和环内存上限。 |
| P25 · Identical input | Compare the same postprocessor on fixed tensors. Require identical results before timing. Use three ABBA blocks, at least 30 observations per arm, verify input identity, P95 wall and mean CPU. Require improvement of both for a speedup claim. | 固定张量运行同一后处理器。先逐项核对输出，再进行三组 ABBA，每侧至少 30 个样本，校验输入身份、耗时 P95 和 CPU 均值。两项均改善才报告提速。 |

Each stage tests a diagnostic claim. A correctly detected recording failure still needs separate remediation. All camera code used here is pinned to [PR26 source](https://github.com/Ericsunny/rk3568-camera-driver/tree/3e712f01eed0f84b74d0d9052bda06ffff9822bd). No service control, live probes, new camera clients or public recordings.

各阶段验收排查能力。发现的录像故障仍需另行处置。使用上方相机源码版本，不控制正式服务，不向正式进程挂探针，不连接正式视频流，不公开录像。

## P23 · Was a person recorded? / 人员是否留下可用录像

Use a previously decoded Annex B stream with one packet per frame, original frame ledger, S20 phase replay and a separately decoded recovery. Export pixel checksums with FFmpeg `-xerror -err_detect explode -i INPUT -vsync 0 -f framemd5 OUTPUT`. The metadata file contains one observation, for example `{"schema":"edgescope/incident-audit/1","triggerSource":104,"trigger":106,"rawBytes":12345,"mp4Bytes":0,"receiptBytes":0}`. Use actual file lengths, including zero. Bind the input to the archived hashes before analysis.

输入为单帧单包的原码流、原始帧账本、S20 相位回放和另行解码的恢复副本。按上方 FFmpeg 参数分别导出逐帧摘要。元数据填实际触发来源、触发帧和三份文件实测长度，保留空文件的零值。分析前与归档散列核对。

```sh
node tools/report.mjs --incident meta.json phases.csv packets.csv raw.md5 recovered.md5
```

| Selected clip / 选取片段 | Raw and recovered frames / 原片与恢复帧 | Even / Odd opens / 偶奇开段数 | Preroll rejections / 偶奇前情拒绝 | MP4 / receipt bytes observed / 当前长度 |
|---|---|---|---|---|
| A | 159 / 159 | 0 / 1 | 2 / 1 | 0 / 0 |
| B | 337 / 337 | 1 / 1 | 28 / 33 | 0 / 0 |

Both 1080p clips showed a person in visual spot checks every ten frames. Raw and packet SHA-256 matched historical records. In A the even phase reached four hits too early and later had only two in a row with pre-roll available. The odd phase opened at the third hit, frame 195019, potentially carrying a streak across warm-up. Stored metadata also references that source. In B both phases opened. Phase replay uses the compressed main stream and a simplified policy, not the live detector schedule. No new NPU run.

两段 1080p 片段每十帧抽看均有人，原码流与包表 SHA-256 符合历史记录。A 的偶相位曾四连中，但前情未满，此后前情具备时最多连续命中两次。奇相位在 195019 第三次命中时开段，连击可以跨过预热边界，原记录也指向该来源。B 两种相位均开段。相位回放使用压缩主路及简化策略，无法还原在线检测调度，本轮未重新运行 NPU。

All 496 decoded frame checksums matched after offline stream copy assuming 30 FPS. Original timing is approximate in these copies. Both original MP4 and receipt pairs were empty at inspection. The expected exit was 1. A pixel mismatch also returns 1, invalid evidence returns 2 and nonempty files alone return 3 pending verification. The audit passed, original delivery availability failed. Neither the cause of empty files nor the rate of unrecorded people can be inferred from saved events.

隔离副本按假设的 30 FPS 直接封装，原始采集时序只能近似保留。496 帧解码像素摘要全部一致。检查时两组原 MP4 和回执均为空，按预期退出 1。像素不符也返回 1，证据无效为 2，仅知文件非空为 3 待核验。排查通过，原交付可用性失败。空文件成因和未录入人次的比例无法从已存片段推断。

## P24 · Slow RTSP reader / 慢客户端

Use a private Linux VM with FFmpeg. Set CAMERA to the pinned checkout. The optional test links its actual ring and RTSP server with the EdgeScope diagnostic reader. Compile from the EdgeScope root. Generate one keyframe and feed it at 30 Hz for five seconds. Run each trial with fresh output names, alone, stalled, stalled, alone. Both clients use loopback TCP. The stalled reader stops after PLAY and requests a 4096-byte receive buffer.

在独立 Linux 虚拟机安装 FFmpeg。CAMERA 指向上方指定的相机源码。可选测试直接编译真实 RTSP 分发环并调用 EdgeScope 诊断读取器。在 EdgeScope 根目录编译，生成一张关键帧，以 30 Hz 重复投环五秒。按单端、停读、停读、单端顺序使用独立输出名。两个客户端均走本机 TCP，停读端申请 4096 字节接收缓冲，在 PLAY 后停止读取。

```sh
cc -O2 -Wall -Wextra -Werror -pthread -DENTRANCE_NEXT -I"$CAMERA" -c tests/cases/loopback.c -o loop.o
cc -O2 -Wall -Wextra -Werror -c "$CAMERA/src/preview/rtsp_policy.c" -o policy.o
g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -Iagent tests/cases/snapshot.cpp agent/diagnostics.cpp agent/system.cpp loop.o policy.o -Wl,--wrap=send -o loopback
ffmpeg -nostdin -v error -f lavfi -i testsrc2=size=1280x720:rate=30 -frames:v 1 -c:v libx264 -preset ultrafast -qp 16 -f h264 idr.h264
timeout 14 ./loopback stalled idr.h264 normal.md5 samples.ndjson
node tools/report.mjs --preview-trial samples.ndjson normal.md5
```

[Test results / 四轮实测](preview-trials.csv) · Linux 5.4 x86_64 · GCC 9.4 · FFmpeg 4.2.7 · IDR 67562 bytes

In both pressure trials the stalled Send-Q reached 262776 bytes while the healthy reader was active. Each saw 13 overlapping pressure samples, 900 ms maximum visible lag and three observations outside the ring. The server retired the stalled connection (`why=stall`). Ring payload peaked at 2026860 bytes under 2 MiB. Push P95 was 0.410 / 0.396 / 0.446 / 0.377 ms. No evidence of a producer stall here. This exercise bypasses capture and encoding, uses only keyframes and does not measure player rendering, GOP recovery or production-network jitter.

两次停读试验的 Send-Q 均达到 262776 字节。正常端在线期间分别有 13 个样本超过阈值。环内可见最大落后 900 ms，另各有三次游标已出环，服务端因停滞断开慢端。环内载荷峰值 2026860 字节，低于 2 MiB。四次投环 P95 依次为 0.410、0.396、0.446、0.377 ms。此场景未见生产端阻塞。测试绕过采集和编码，全为关键帧，无法判断真实网络抖动、GOP 恢复或最终渲染。

**Timestamp finding / 时间戳问题**

The initial 90-frame trial exposed duplicate startup PTS and mixed server logs with samples. Repeats separated the streams and kept one startup frame plus 90 steady frames. All four runs had 92 channel-0 RTP markers at the send boundary with 3000 ticks between each. The decoder produced 91 frames including an initial repeated zero and 89 continuous steady deltas. Two further runs with `EDGESCOPE_FFMPEG_TRACE=1` showed demuxer packet PTS `NOPTS, 0, 3000` and decoder frame PTS `0, 0, 3000` in both modes. Isolation passed. Continuous decoder PTS from the first frame did not. `isolated` tests pressure isolation, while `firstPtsDelta` records that independent finding.

首轮 90 帧发现启动时间戳重复，且日志混入采样。复测分离输出，保留一帧启动数据和 90 帧稳态数据。四轮发送侧正常端各 92 个 RTP 帧尾标记，步长均为 3000。解码均得到 91 帧，首对为重复零，稳态 89 个间隔全部连续。再开启上述追踪变量各测一轮，两种模式的解复用包 PTS 均为 `NOPTS, 0, 3000`，解码帧为 `0, 0, 3000`。停读隔离通过，启动首帧起的解码时间戳连续性未通过。报告中分别查看 `isolated` 与 `firstPtsDelta`。

## P25 · Identical inputs / 同输入优化对照

[Raw measurements / 144 条逐次数据](decode-paired.csv) · [Harness / 试验入口](../tests/cases/decode.cpp)

Run `node tools/report.mjs --paired docs/decode-paired.csv` to reproduce the analysis without camera dependencies. To collect a new trial, use the pinned camera checkout, Linux C++17, libcrypto development headers and an available CPU. The example uses virtual CPU 2.

可直接运行上面的 Node 命令复算，分析时无需相机依赖。重新测量需指定版相机源码、Linux C++17、libcrypto 开发头文件和可用的 CPU。示例绑定虚拟 CPU 2。

```sh
g++ -std=c++17 -O2 -Wall -Wextra -Werror -I"$CAMERA" tests/cases/decode.cpp "$CAMERA/src/detect/yolo.cpp" -lcrypto -o decode-x86
taskset -c 2 ./decode-x86 > trial.csv
node tools/report.mjs --paired trial.csv
```

Use only a successful producer run. The test passes the same 12 deterministic nine-plane INT8 tensor sets to the same `yolo_decode` binary at threshold 0.45. A scans classes per cell and B scans contiguous cells per class. Cases include empty output, class ties and capacity pressure. Each pass retained 805 boxes in total. Count, order, class, coordinates, scores and peak agreed before timing and after each timed invocation. Input SHA-256 covers the plane bytes. Shape and quantization are fixed by the harness. No new inference was run.

只采纳生产程序成功退出的记录。同一个 `yolo_decode` 可执行文件先后处理 12 组固定的九平面 INT8 张量，阈值 0.45。A 按位置遍历类别，B 按类别连续遍历位置。覆盖空输出、同分及容量压力。每遍合计保留 805 个框。计时前和每次计时后，数量、顺序、类别、坐标、分数和峰值均一致。输入 SHA-256 覆盖张量数据，形状和量化参数由夹具固定。没有重新推理。

| Three ABBA blocks / 三组 ABBA | A | B | B vs A / 变化 |
|---|---:|---:|---:|
| Calls / 计时调用 | 72 | 72 | — |
| Wall P95 / 耗时 P95 | 1.218641 ms | 0.825294 ms | −32.28% |
| Mean thread CPU / 线程 CPU 均值 | 0.925834 ms | 0.594518 ms | −35.79% |

Two warm-up calls per position. Timing covers only the decoder with clock reads, excluding tensor setup, hashing and comparisons. Wall P95 changes by block were −31.92%, −30.58% and −31.32%. Both metrics improved in every block. CPU and monotonic clocks differ slightly in this VM. Compare each clock separately. The report validates pairing and applies EdgeScope's joint gate. A missing block, mixed results or too few samples cannot establish a speedup. Exits are 0 for consistent improvement, 1 for pooled regression, 2 for invalid input and 3 for insufficient or mixed evidence.

每个位置预热两次。计时覆盖后处理函数及读钟开销，排除张量生成、散列和输出核对。三组耗时 P95 分别变化 −31.92%、−30.58%、−31.32%，两指标在每组都改善。该虚拟机线程 CPU 时钟与单调时钟稍有差别，分开比较。配对校验后使用 EdgeScope 联合验收。缺组、方向不一致或样本不足不认定为提速。退出码 0 表示一致改善，1 为汇总回退，2 为输入错误，3 为证据不足或分组结果不一致。

**Scope / 范围** · Linux 5.4 x86_64 VM, GCC 9.4, one vCPU, synthetic inputs. A separate AArch64 GCC 9.3 static build (`-DCHECK_ONLY -static`, omit libcrypto) under QEMU 4.2.1 passed the same output checks. The binary contains 16-lane NEON compare, maximum and select instructions. Emulation supplied no performance numbers. Neither ARM board speedup, end-to-end FPS nor model accuracy was measured.

性能结果限 Linux 5.4 x86_64 虚拟机、GCC 9.4、单虚拟核和合成输入。另用 AArch64 GCC 9.3 静态编译，加 `-DCHECK_ONLY -static` 并去掉 libcrypto，在 QEMU 4.2.1 下通过相同的输出核验。反汇编可见 16 路 NEON 比较、最大值和选择指令。模拟器只校验正确性。本轮未测 ARM 真板提速、整机帧率收益及模型精度。
