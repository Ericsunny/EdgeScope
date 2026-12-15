# P35 · Native supervisor v2 JSON / 原生监管状态 v2 JSON

> [2026-12-15 · P35 deployment / 正式切换](improvement/p35-deployment.md) · The tested board now uses P35 for the terminal and native gateway. Earlier acceptance results below describe their original builds. 受测设备已切换到 P35。下文保留各轮当时的安装状态和测试条件。

[English guide](guide.md#legacy-input) · [中文指南](../web/README.md#旧版输入) · [Passive terminal / 只读终端](terminal.md) · [Paired measurements / 对照数据](supervisor-v2.json)

## Use / 使用

From the repository root after a Linux build, replace 1234 with the current **supervisor** PID. On a systemd board, `systemctl show entrance30.service -p MainPID --value` reads it. Do not pass the recorder or inference PID. Run the collector as the publisher's effective UID in the same Linux network namespace.

以下命令从仓库根目录运行。1234 代表本次服务的**监管进程** PID。上面的 systemctl 命令只读取主进程号，服务重启后需重新查询。不要填录像或推理进程号。采集器与发布方须处于相同 Linux 网络命名空间，使用相同有效 UID。

| Command / 命令 | Output / 输出 |
|---|---|
| `build/edgescope camera --supervisor 1234 --interval 1 --count 3` | Three S21 v2 JSON lines, no host envelope / 三行 S21 v2 原始 JSON，无外层结构 |
| `build/edgescope --supervisor 1234 --count 3` | Same stream for a gateway passing the flag directly / 网关直接传参时使用同一接口 |
| `build/edgescope camera --legacy --count 3` | Native passive panel. No old program or active probes / 原生只读终端，无旧程序调用和主动探针 |
| `build/edgescope --unit entrance30.service --camera --count 3` | Normal edgescope/1 records with embedded camera data and v4/v3/v2 negotiation / 常规采集，内嵌相机状态并协商版本 |

The compatibility CLI accepts `--basic`. An optional symlink named `rkcammon` pointing at the collector also recognizes the supervisor options. Installation creates no alias. The legacy panel uses EdgeScope's layout. The separate S22 `--dashboard` protocol with host and timing controls is outside the v2 supervisor interface. Use native mode for storage health. A v2 record cannot confirm a clean archive.

兼容入口接受 `--basic`，也能识别指向采集器的同名旧命令软链接，安装过程不创建别名。兼容面板使用 EdgeScope 布局。S22 的 `--dashboard` 还包含主机信息和计时控制，属于另一套协议。存储健康应使用原生采集，v2 不含归档核查结果，不能据此报正常。

## Contract / 接口约定

- [Transport](../agent/camera.cpp) opens one read-only abstract Unix sequenced-packet connection to the supervisor's **v2** endpoint per sample. Check peer UID/PID, version, announced and actual size (480 bytes), frame layout and instance. The initial supervisor instance is pinned for the stream. A valid empty startup frame and a closing recorder of −1 are representable. These states remain unavailable to the normal live reader. Newer packets are never relabeled v2.
- [CLI](../agent/main.cpp) prints one flushed line per snapshot, 1–60 s interval, default 1 s. Omit count to stream, or request 1–10,000,000 samples. Invalid arguments exit 2. An unavailable or invalid first packet, later read failure, instance change or failed stdout exits 1. No synthetic success record is printed. SIGINT or SIGTERM ends sampling. A received record is a snapshot, not a liveness guarantee.
- [Additional fields](../agent/supervisor.cpp) read the recorder's RSS and numeric descriptor count and the highest readable thermal-zone temperature. RSS is KiB, temperature is millidegrees Celsius. Missing RSS and FD count use −1. An empty, failed or over-4,096 FD walk uses −1. A task change during inspection discards both values. Missing temperature uses null. No FD link resolution, tracing, extra monitor or generic host sampling is required.
- Both encoders share the frame fields and validity checks for result age. v2 uses JSON integer tokens, including the instance and nanosecond values. Use a lossless integer parser or [decodeSnapshot](../web/camera.mjs) before conversion to JavaScript numbers. The native envelope continues to quote timestamps and the instance. Object member order in the native envelope may change. A result cannot be older than 200 ms at acceptance or two seconds at observation. Invalid age is null. `stale` comes from `reject[1]`.

每次采样只连一次 v2 状态套接字，检查对端身份、版本、声明和实际长度、帧格式及实例。绑定首条监管实例，允许启动时的空帧和关闭时的 recorder = −1，常规实时模式仍拒绝这两种状态。不会把高版本报文直接改成 v2。

每条记录独占一行并立即刷新，间隔 1–60 秒，默认 1 秒。省略次数则持续采样，指定时为 1–10,000,000 条。参数错误返回 2，首包不可用、后续读取失败、实例变化或输出失败返回 1，标准输出不补假数据。SIGINT、SIGTERM 可结束采样。收到快照不代表相机仍健康。

额外读取录像进程 RSS、数字 FD 数量、可读温区最高温。内存单位 KiB，温度为毫摄氏度。RSS 与 FD 未知时为 −1。FD 为空、读取失败或超过 4,096 项时返回 −1。进程身份在读取中变化时丢弃两项，温度未知为 null。不解析链接目标，不启动追踪或其他监控程序。

v2 的实例号与纳秒值保持十进制整数。JavaScript 用户须在普通数值转换前使用无损解析器，避免超过 2^53 时丢失精度。常规格式保留字符串时间戳与实例号，成员顺序可能变化。结果从源帧到接受最长 200 ms，接受至观测最长 2 秒，时间链无效时年龄为 null，超龄计数来自六项拒绝原因中的第二项。

## Acceptance · 2026-12-14 / 验收

| Step / 步骤 | Gate / 标准 | Evidence / 结果 |
|---|---|---|
| 1. Contract / 接口 | Freeze field order and types against S21 / 按 S21 固定顺序和类型 | [CLI fixture](../tests/v2.cpp) checks 21 top-level, 51 frame and 6 age keys / 校验 21、51、6 个字段 |
| 2. Independence / 独立性 | No external monitor or trace / 无外部监控和探针 | Linux VM without the old command, execve and connect checks passed / VM 无旧命令，系统调用复核通过 |
| 3. Failure behavior / 异常 | Reject wrong peer, length, version, lifetime and partial updates / 拒绝错误身份、长度、版本和跨实例数据 | [Unit](../tests/unit.cpp) and CLI tests cover empty/closing frames, truncation, instance changes, missing metrics and uint64 precision / 含空帧、退出、截断、实例切换、缺测及大整数 |
| 4. Board / 实板 | Match serials, types and counters, verify old readers / 核对序号、类型、计数及旧解析器 | 16/16 pairs byte-identical. P28, P34b and current EdgeScope readers accepted every row / 16 组逐字节一致，三版均读通 |
| 5. Regression / 回归 | ≥29.5 fps, ≥14.5 Hz, stable service, no new errors, no probe or leftovers / 吞吐、实例、业务和清理通过 | 29.998 fps, 14.932 Hz, unchanged pre-roll, no gaps, stale, encode or return failures / 预录正常，四项异常均为零 |

Use `make -j2 test CXXFLAGS='-O2 -Werror'` on Linux and `node --test web/test.mjs tests/*.test.mjs` for gateway and CLI coverage. The [negative CLI tests](../tests/camera-cli.test.mjs) include the optional alias. The ARM64 binary was built with GCC 9.3, native tests with GCC 9.4. No production deployment. The board kept P34b, S26, kernel 4.19.232 #68 and the original gateway. Both the baseline and candidate ran at nice 10 with one-second sampling. Each used a separate connection. Pair by instance and frame serial before comparing values. Matching timestamps across independent runs are not guaranteed.

上述命令用于 Linux 严格构建、主机测试、网关与命令行回归。ARM64 使用 GCC 9.3，主机使用 GCC 9.4。只在独立内存目录运行候选，板端仍为 P34b、S26、4.19.232 #68，正式网关不变。对照程序均为 nice 10、1 Hz。两端分别连接，先按实例与帧序号配对，不能假设每次独立运行的时间戳都相同。

| 12.02 s window / 窗口 | Scheduled time / 调度运行 ms | One core / 单核 % | VmHWM KiB |
|---|---:|---:|---:|
| S21 | 16.266 | 0.135 | 1332 |
| EdgeScope v2 | 18.131 | 0.151 | 1380 |

Single-thread runtime from schedstat divided by uptime delta. The 1.865 ms difference is a short-window observation. It excludes SSH and does not establish a stable regression or improvement. Both streams were 21,137 bytes. During 14.934 s of producer time, driver sequence and completed frames each advanced 448 and accepted results advanced 223. Mean latest result age was 55.33 ms. The separate gateway test produced eight live samples after warm-up. v2 storage remained unknown. Native v4 still reported audit counters. Startup, closing and invalid packets used fixtures only. No active timing, event injection, busy preview or long-run validation.

单线程执行时间取 schedstat 差值，除以 uptime 差值计算占比。1.865 ms 差异只是短窗观测，不含 SSH，不能据此判定持续回退或提速。两份流各 21,137 字节。生产端 14.934 秒内，驱动序号与完成帧均增加 448，接受 223 个结果，最新结果年龄样本均值 55.33 ms。另用隔离网关验证，预热后取得 8 条实时样本。v2 存储状态未知，原生 v4 仍有巡检计数。启动、关闭、异常报文仅用模拟发布端验证，未挂主动探针、制造事件或预览负载，也未做长期测试。
