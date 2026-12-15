# 2026-12-15  正式发布证据

[部署与回退](../../docs/improvement/p38-release.md) · [结果](summary.json) · [源码](sources.sha256) · [正式文件](installed.sha256) · [工作记录](../../docs/improvement/worklog.md)

助手执行。EdgeScope 使用 42f5aac 工作树的 P36–P38 变更，发布标识取 x1.tar 摘要前七位。相机编译输入为 c8c5312 的归档，叠加 SSRC 修复和线格式测试。S26 工作区 e35e41c 的原始 Git 树与 c8c5312 完全相同。相机 main 的旧发送实现另行修正并单独验证，未作为板上构建源。

## 复算入口

在仓库根目录运行 `sha256sum -c evidence/2026-12-15-p38-release/sources.sha256` 可校验正式发布的选定源码与摘要。installed.sha256 保留 Windows 原始换行，stable.json 按原始字节校验该清单。Linux 上如需按清单逐项核对本机保存的安装副本，仅在输入校验器时去除行末 CR。开发验收目录 2026-12-15-p38 中的源码清单对应发布前的实验快照。正式相机实现见[相机侧修复及验证](https://github.com/Ericsunny/rk3568-camera-driver/tree/f4f0fc3fcb06a8563088274cd53c6338538ee067/evidence/2026-12-15-ssrc-release)。

下面的路径相对 EdgeScope 根目录。第一条使用已发布的工具从旧样本确认偏移 4518540 命中源帧 96，验证旧数据的兼容性。第二条读取本次留在本机的受控双客户端元数据，分别检查 matched、unmatched、ssrc_mismatches、evict 和 catchup。第三条检查实板末轮尾帧及接收间隔。

```console
node local/releases/p38-072d11b-r1/tools/report.mjs --timeline evidence/2026-12-15-p38/example.ndjson 1 4518540
node local/releases/p38-072d11b-r1/tools/report.mjs --timeline local/evidence/2026-12-15-p38-release/raw/dual.ndjson
node local/releases/p38-072d11b-r1/tools/report.mjs --timeline local/evidence/2026-12-15-p38-release/raw/timeline.ndjson
```

板端离线回放使用 `edgescope-packets packets.ndjson`，输入文件为上面 raw 目录的 packets.ndjson，须先在独立路径核对传输摘要。工具按文件工作，无需抓包权限。

## 复现构建与测试

* VM 为 Linux 5.4 x86_64。相机用同一 GCC 9.3 工具链、板上 MPP/RGA/RKNN 头文件和动态库。先从旧源复现 SHA256 为 1f8fd341… 的 evrec。用非零 SSRC 的线格式测试跑旧实现应失败。修正后运行 `make test-rtsp-next test-rtsp-clients` 和 `make test-entrance-next`，后者还需 deploy 目录。正式服务只替换 evrec，保留另七个程序和四份配置。
* EdgeScope 在 VM 用 `make -j3 test CXXFLAGS="-O2 -Werror"` 验证基础代理。另用 `make capture` 构建播放端工具，使用临时解包的 libpcap 头文件和 VM 现有 libpcap.so.0.8。指定空的独立 PREFIX 执行 `make install-player`。重复安装预期失败且三个文件摘要保持不变。ARM64 用同一 SDK 构建 all 和 player，板端只新增离线分析器。
* [固定输入及解码方式](../2026-12-15-p38/README.md)沿用原方案，把计时补丁应用到修复后的临时相机副本。设置 `EDGESCOPE_EXPECT_SSRC=1` 和 `EDGESCOPE_TIMELINE_CASE` 后运行 `node --test web/test.mjs tests/*.test.mjs`。本轮解码端逐帧检查 SETUP 的实际文本编码与线上的值，发送端逐包核对通道和 SSRC。Windows 另外传入两组历史输入目录。Linux Node 24.22.1、Windows Node 24.15.0。
* 播放端以普通用户运行，只有 P37 采集的单次进程临时保留 NET_RAW。测试参数依次为 5 秒逐帧、FFmpeg 91 帧、5 秒基础、5 秒逐帧、6 秒报头。每次接入前确认无观众、健康、预录就绪和无写入，期间逐秒观察，退出后检查临时助手。未开启正式网络的故障注入。

## 本地索引

`local/evidence/2026-12-15-p38-release/` 仅本机保留。commands.md 记录具体构建、切换和校验命令。proof.sha256 覆盖原始文件及计算结果。环境标识、服务配置和备份不加入公开样本。

| 范围 | 原始输入、日志与计算结果 |
| --- | --- |
| 旧版与备份 | s26-backup.tar、board-sdk.tar、backup/、recording-origin.sha256、before-stop.sha256、recordings.exit、build-original.log |
| 复现与修正 | red.tar、ssrc-negative.log、s26-ssrc.patch、ssrc-fixed.log、test-entrance.log、test-entrance2.log |
| 播放端与应用 | x1.tar、x1-test.log、x1-regression.log、arm-x1.log、win-test.log、install-guard.log、raw/、alone.json、dual.json |
| 服务 | stage-camera.log、protected.log、stop-gate.ndjson、activate.log、post-start.log、service-guard-restore.log、new-start.ndjson、end.ndjson、final-status.log |
| 部署与网关 | stage-es.log、board-release.log、vm-release.log、gateway.log、edge.sse、timing.sse、v2.ndjson、v3.ndjson、compare.diff |
| 正常流与收尾 | decoder.ndjson、各次 gate 与 health 样本、incomplete.log、p37-stats.log、arm-packets.log、sweep-string-comparison.json |
