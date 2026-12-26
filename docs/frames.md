# 用 Perfetto 查一帧检测结果为什么晚到

先回答两个问题。**这是谁的检测结果？它就绪时，主路又在处理哪一帧？** 第一个问题靠两路日志中的身份字段回答，第二个问题靠时间区间回答。将两者分开，就能检查主路持有缓冲的时间与结果等待是否经常重叠。

## 从四张源帧开始

在源码根目录用 Node.js 22+ 执行，无需安装 npm 包、连接设备或运行网关。示例文件是[合成数据](../examples/frame-pair/)。命令只新建输出文件，重复执行请换文件名。

```sh
node tools/frames.mjs --main examples/frame-pair/main.csv --side examples/frame-pair/main.csv.side.csv --meta examples/frame-pair/main.csv.meta --trace sample.pftrace --report sample.json
trace_processor_shell query --no-agent -f tools/frames.sql sample.pftrace
```

也可在已有网关的**离线分析 → Perfetto 逐帧诊断**中选择同一组文件。点**分析双路**，再点**下一处长尾**或导出。该区域独立于 A/B 对照。浏览器使用本地 File API，CLI 使用本地文件，两个入口均不上传输入或产物。

在官方 Perfetto UI 选择 **Open trace file**，打开 `sample.pftrace`，搜索 `Tail #100`，选中切片后看参数和连接箭头。表中时间相对该帧的驱动时间戳，文件保留原始纳秒值。

| 相对时间 | 轨道与观测 | 能确认什么 |
|---:|---|---|
| 0 ms | Sources · accepted #100 | 第 1 轮驱动帧 100 是结果来源。 |
| 5–20 ms | Main hold · Main #100 | 主路持有源帧缓冲 15 ms。 |
| 40–74 ms | Side worker · Worker #100 | 40 ms 取帧，41 ms 完成缩放，42 ms 归还缓冲，74 ms 得到结果。 |
| 71–86 ms | Main hold · Main #102 | 74 ms 就绪时，主路持有的是 102。 |
| 74–86 ms | Ready to accept · Tail #100 | 从就绪到采纳等了 12 ms，采纳年龄为 86 ms。 |

沿 Flow 从结果回到 worker，再回到源帧 100。源帧另有一条箭头连到主路 100。帧 102 只出现在这条结果的 `holders` 中。帧 101 的主路正常，副路下一包的 `skipped=1` 与序号和计数相符。帧 103 去向未确认，另有一个 `age` 拒绝包。源帧共 4 张，采纳 2 张，确认跳过 1 张，余下 1 张。拒绝包单独计数。

## 换成自己的采集

一次只分析同一采集实例的主路与副路文件。保留原始两份 CSV，优先同时提供 `main.csv.meta`。支持 gzip，按文件头识别。下例按源时间选窗，再只保留每个长尾附近的主帧。

```sh
node tools/frames.mjs --main main.csv.gz --side main.csv.side.csv.gz --meta main.csv.meta.gz --observed observed.json --tail-ms 10 --tails-only --context 3 --trace tails.pftrace --report tails.json
```

- `--observed` 读取 `result.t0` 和 `result.t1`。也可改传 `--from-ns` 与 `--to-ns`，均为十进制纳秒。两种方式互斥。留空取全部主帧。
- 窗口按驱动源时间 `t0 ≤ stamp_ns < t1` 选取。先用完整文件校验和匹配，再统计窗口。就绪或采纳越过右边界的结果仍归源帧。边界外的主路持有期仍参加时间查询。
- `--tail-ms` 取就绪到采纳的下限，默认 10 ms，含等号，最多六位小数。`--focus 1:100` 按 `epoch:driver_seq` 定位一帧，与 `--tails-only` 二选一。`--context` 在同一 epoch 内向前、向后各取 0 到 64 行，默认 2。
- `stats` 和 `tails` 始终描述整个源窗口。表格、`frames` 和时间线按聚焦条件缩小范围。为解释重叠额外带入的持有帧和窗口外的邻帧标为 `context_only`，不再导出它们的结果。拒绝包按包的源时间选窗，因没有可靠的主帧归属，聚焦时仍保留窗口内全部拒绝包。
- [查询文件](../tools/frames.sql)统计实际导出的切片。要复核全窗汇总，请去掉聚焦和仅长尾选项。第一张表从持有期起止事件独立计算重叠，`bad_age` 应为 0。第二张沿两段 Flow 找到等待最久的 20 条结果。后两张列出源帧状态、额外上下文和拒绝原因。

## 核对身份、顺序和耗时

[分析核心](../web/public/frame-pair.mjs)使用 `analyzeFrames(mainText, sideText, options)`。主路 `driver_sequence` 和 `driver_timestamp_ns` 对应副路 `driver_seq` 和 `stamp_ns`。对于 `accepted`，要求上述两项、`epoch`、`frame_seq` 全部一致，且 `generation` 等于 `packet_generation`。包由 `packet_generation + serial` 唯一标识。主路 epoch 与副路 generation 分别计数，允许独立变化。跨代重启后 serial 可以从头开始。

| 量 | 计算与解释 |
|---|---|
| 主路持有期 | `[dq_mono_ns, qbuf_done_mono_ns)`。DMA-BUF 路径包含编码和输入归还。拷贝路径可先 QBUF 后编码。 |
| 副路持有时长 | `result.hold_ns = qbuf_ns − dq_ns`，包括取帧后到缩放完成，以及缩放完成到归还两个区间。 |
| 采纳年龄 | `apply_ns − stamp_ns`，等于 `source_to_dq_ns + scale_ns + return_ns + qbuf_to_ready_ns + lag_ns`。 |
| 就绪到采纳 | `lag_ns = apply_ns − ready_ns`。worker 在发送前记录 ready，接收端在决定采纳时记录 apply。仅凭这两个点无法分离 IPC、调度和主循环等待。 |
| 就绪时主路持有 | 对所有主帧检查 `DQ ≤ ready < QBUF`。正好归还时排除，正好取帧时计入。并行持有时列出全部身份，每条结果只计一次。 |

`QBUF → ready` 包含推理与后处理等经过时间。`cpu_ns` 是 worker 累计进程 CPU 时间。两者均不能直接代表单帧 NPU 执行时间。若长尾集中在持有区间，下一步对齐接收轮询和线程调度事件，再做同负载对照。主路和副路并行，不能把主路持有时长加到结果年龄里。

`N = V + skipped + unobserved`。只有连续两个采纳包同轮、同代、同一非 FIFO 策略、serial 连续、驱动断号与发送丢失计数未增，且取帧数增量和驱动步长都等于后一包 `skipped + 1`，才把两者间能定位的主帧标为跳过。驱动步长按无符号 32 位回绕计算。其余缺口留作 `unobserved`。拒绝包中的 epoch 和 frame_seq 可能来自旧匹配槽，保留原字段与原因，仅画独立事件。`restart` 表示判定连续性重置，不能直接当作 worker 重启。

## 异常记录怎么读

- 主路 `buffer_flags` 原值保留。若设置了 `V4L2_BUF_FLAG_ERROR`，页面和切片标注 V4L2 ERROR，JSON 中 `buffer_error` 为真。计数仍反映日志中实际发生的采纳和取帧，图像质量不可据此判为正常。SQL 按错误标志分组。
- 同一 `packet_generation` 的 worker 串行执行，下一次 DQ 可以早于上次 apply，但不能早于上次 ready。跨代单独校验，允许不同 worker 的区间重叠。累计 CPU 读数不参与排序。
- 源时间戳为 0 的 `age` 或 `generation` 拒绝包无法归属任何源窗口。报告在 `unscoped_rejections` 单列原始包，页面显示数量。即使不选窗口，也不将它们计入 `stats.rejected` 或绘入时间线。不能用 apply 倒推出一个源时间。
- SQL 可在同一 Trace Processor 会话重复执行。CLI 同时导出两份文件时，先独占创建全部目标，再写入。路径冲突时保留已有文件，尝试清理本次预留的空文件。

## 数据边界与复测

- 输入采用样例中的 evrec 列名，允许列重排。要求 UTF-8、无引号的原始字段、LF 或 CRLF 和行末换行。每份文件压缩前后均不超过 4 MiB，每张 CSV 最多 4096 条数据。副路达到轮转容量时会告警，请核对分段。当前入口只读取一个副路文件。
- 主路满容量必须带元数据。存在元数据时校验 schema、单调时钟、计数、截断及写错误。缺列、重复身份、已采纳但源不匹配、非法时间顺序或超过当前匹配器 200 ms 上限都会报错。CLI 输入错误退出码为 2。即使聚焦小窗口，也会检查窗口外的坏行。
- 两份 CSV 没有共同的采集 UUID。调用方仍须确认文件来源。没有元数据时无法证明主路完整，副路末尾恰好缺少整行也可能无法识别。`outside_hold` 只表示已有记录中没有覆盖该时刻的主路持有期。
- 内部用 BigInt 保存单调纳秒，JSON 输出十进制字符串。旧引擎处理超出安全整数范围的 JSON 窗口时请给时间加双引号。[导出器](../web/public/frame-trace.mjs)按 [TracePacket](https://github.com/google/perfetto/blob/main/protos/perfetto/trace/trace_packet.proto) 和 [TrackEvent](https://github.com/google/perfetto/blob/main/protos/perfetto/trace/track_event/track_event.proto) 写原生 protobuf。并行区间分轨，同刻事件用瞬时点，不加人工时间差。每类轨道最多 64 条，文件最多 64 MiB。按单份独立轨迹读取，不与其他时钟域直接拼接。
- 在仓库根目录运行 `node --test tests/frame-pair.test.mjs`。将 `EDGESCOPE_TRACE_PROCESSOR` 设为可信的本地 `trace_processor_shell` 可执行文件路径，即可启用 SQL 往返测试，验证纳秒精度、零时长、并行持有和 Flow。未配置时只跳过该项，查询语法按 v60 验证。

采集端字段可在相机项目的 `tools/evrec_metrics.h`、`src/recorder/dispatch.c` 以及 `src/detect/` 下的 `worker.c`、`selfpath.c`、`result_match.c` 和 `sampling.h` 中核对。
