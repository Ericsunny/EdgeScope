# P38 实板稳定版记录

[结论和源码入口](../../docs/improvement/p38-stable.md) · [稳定版本](stable.json) · [机器可读结果](summary.json) · [发布清单](../2026-12-15-p38-release/installed.sha256)

2026-12-15，助手只读复核已发布组件，在 #68 实际服务上按顺序建立两次限时普通播放连接。没有重新部署、修改网络或启动永久监控。时间使用各自单调时钟。板上墙钟日期未参与对齐。

| 记录 | 如何核对 |
| --- | --- |
| [ring.csv](ring.csv) | 同一服务实例最近 182 条环记录。检查写入与淘汰增量，以及 next 减 oldest |
| [board.csv](board.csv) | 测试前后日志，去除主机和进程标识。按会话开始、状态、报错和关闭核对，两个客户端实例先后复用槽位 0 |
| [clients.csv](clients.csv) | 13 加 8 个逐秒观察点，末尾均回到基础。无连接或详情已关时字段为空 |
| [receive.csv](receive.csv) | 424 个接收单元。每轮以首个接收时刻和首个 90 kHz 时间戳为原点，保留 RTP 首尾序号、完整性和间隔 |

原始日志留在 EdgeScope 本机 local/evidence/2026-12-15-p38-stable/。运行中的 P38 快照位于 local/releases/p38-072d11b-r1/。先检查真实运行进程、清单、空闲和预录。VM 用 `~/.local/bin/edgescope-preview-check CAMERA_IPV4 --seconds 9 --timeline`，第二轮将 9 改成 4。只连接自有相机，不保存媒体。每轮前核对无观众、无活动写入、无待交付，期间监视温度与健康。板端分别用 `edgescope --unit entrance30.service --camera --modules clients,tcp --duration 10 --count 13` 及 5 秒详情、8 个观察点。报头抓取与模块均保持关闭。

在 EdgeScope 根目录，下面两条依次重放现场时间线与历史慢读对照。第二轮现场输入为 watch4.ndjson。报告用每个接收时刻与前一个时刻做差，按 ceil(p×N) 排序取分位数。缺少发送端逐帧记录时，匹配源帧数为零。

```console
node local/releases/p38-072d11b-r1/tools/report.mjs --timeline local/evidence/2026-12-15-p38-stable/watch9.ndjson
node local/releases/p38-072d11b-r1/tools/report.mjs --timeline-history ../rk3568-camera-driver/evidence/2026-12-11-rtsp-dual-weaknet
```

本地 first.ndjson、after.ndjson 计算同实例业务速率。journal4.log 是单次服务实例日志的最后 1300 行中筛出的 RTSP 记录，包含两轮。watch9、watch4 分别保留 gate、health、客户端输出、传输摘要和复算 JSON。checked.sha256 与 52 个正式发布项逐项比较。原始和派生文件分开存放，未提交本地日志。
