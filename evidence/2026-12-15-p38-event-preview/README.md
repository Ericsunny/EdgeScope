# P38 实板业务验证数据

[验收结论、方法和边界](../../docs/improvement/p38-event-preview.md) · [摘要](summary.json) · [正式文件清单](../2026-12-15-p38-release/installed.sha256)

2026-12-15，助手执行。所有生产观测使用 #68 的同一个 entrance30 实例。回放用独立进程和目录。只保留必要的计数与时间，不在仓库保留真人视频、地址或远程访问配置。

## 复核入口

- [现役窗口](production.csv) 的 window 分为 preview、attempt、writer、delivery、closing、continued。先检查实例和重启标志，再检查各窗口首尾完成计数与 complete_ns。空白代表该项未观测。preview 窗口 119.430 秒完成 3583 帧，接受 1791 次。该窗口包含观看前后空闲期。
- [预览逐帧数据](preview/normal.csv)、[socket 计数](preview/normal-socket.csv)、[阶段起点](preview/phases.json)、preview/clock-*.json 与 [分位数和最大帧](preview/latency.json)。校准组为 preflight、during、mid、after，分别记录主机发送、板端读时钟、主机收回的纳秒值。按时间排序，不按文件名排序。
- [首轮错误](event/pass01.log)、[封口重测](event/pass02.log)、[生产者先退出](event/pass03.csv)及[服务日志](event/pass03.log)、[持续输入](event/pass04.csv)及[服务日志](event/pass04.log)。事件相机快照来自隔离进程。在 available 为 False 的行上保留空值。回放入口没有真实 NPU 心跳，health 不能用来评估现役检测。
- [事件元数据](event/event-N5-07.json)、[逐包清单](event/event-N5-07.packets.csv)、[交付回执](event/event-N5-07.delivery.json)取自第 04 轮。[尾段索引](event/after.csv)的四列为应用帧号、OSD 毫秒数、字节数、关键帧标志。尾段只补充录制结束后的输入，时间精度为毫秒。

## 命令与复算

板端以 `edgescope --unit entrance30.service --camera --interval-ms 500 --modules clients,tcp --duration 60 --count 240` 观察现役预览。回放期间同一 unit 每 500 ms 观察，独立执行 `edgescope --pid SUPERVISOR_PID --camera --interval-ms 250 --count 72` 对准隔离监督进程。交付子进程另用 `--name camera_delivery --modules io --duration 12`，io.status 为 unavailable，未据此推算写盘量。

Windows 播放端使用相机仓库 evidence/2026-12-11-rtsp-dual-weaknet/measurement-inputs.txt 中的 CLOCK PROBE 和 PLAYER。只用 normal。以当前 ELF 的类型、映射和 nm 结果替换旧 PID 和三个相对偏移。读取前三个字段仅用于源戳还原。第一轮读取正在写入的监控尾行失败，改为独立单点核对，成功后才连接。uv 离线缓存首次缺 PyAV，使用隔离的固定版本依赖重试。独立像素核对首次缺 NumPy，改按 Y、U、V 平面的有效宽度逐行取值，去掉 stride 填充。

按冻结文件 `tools/timeline.mjs` 的单连接转换逻辑读取真实 CSV，调用原导出的 clocks、elapsed、phase 和 ranks，区间为 [0,69) 秒。双客户端 history 快捷入口要求两路文件，故单路测量直接使用这些函数，未造第二个客户端。按旧版 Python 统计代码另算相同窗口，逐帧、解码年龄、观看年龄 P50/P95/P99 与最大值一致。P38 会排除最后一个显示时刻之后的采样点。

本机私有 `local/evidence/2026-12-15-p38-event-preview/` 保存 commands.md、逐轮 command-*.txt、编译和传输日志、四轮验证入口、未裁剪 NDJSON、失败临时文件、交付产物和校验记录。实际回放接线与复验说明见相机仓库 `evidence/2026-12-15-p38-event-preview/`。
