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
