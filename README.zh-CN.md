# EdgeScope

[English](README.md) · 简体中文 · [构建与测试结果](https://github.com/Ericsunny/EdgeScope/actions)

**[板端与内核源码导读](docs/board-kernel.zh-CN.md)**　从 Linux 计数、RK3568 驱动、相机事件和 TCP 连接，读到采样开销与短时调度追踪。

看板和离线分析页右上角均可切换语言，偏好保存在本机浏览器。可直接进入[中文看板](http://127.0.0.1:18369/?lang=zh-CN)或[英文看板](http://127.0.0.1:18369/?lang=en)。设备配置中的 labelEn 为可选英文名称。

Linux 与 Rockchip 边缘设备的轻量监测工具。常规采集在目标机运行一个 C++17 进程，按行输出 JSON。无需相机应用、厂商 SDK 或额外的内核模块。

[网页使用和接入设备](web/README.md) · [P01–P04](docs/acceptance.md) · [P05–P08](docs/next.md) · [指标口径](docs/metrics.md) · [实测记录](docs/worklog.md)

**[排障实例与验收标准 · P14–P22](docs/diagnostics.md)** · 查逐帧长尾、触发限量留存、测线程周期、核对持锁、比较业务事件和独立标注交付。`--bsp` 只读设备状态。支持多项回退阈值联合验收，逐项列出输入和结论边界。

[实战排查 · 人员漏录、慢客户端与同输入对照](docs/scenarios.md)

[相机存储告警与版本兼容](docs/storage-alerts.md) · [轻量化采样与实板验收](docs/lightweight.md)

[P23–P28 · 进程资源、DMA-BUF、持续增长提示与实板开销](docs/resources.md)

[P29–P34 · SSH 终端、观测开销与兼容](docs/terminal.md) · [P34b · 主动计时保护与线程扰动实测](docs/active-validation.md)

[P35 · 正式部署与兼容核对](docs/improvement/p35-deployment.md) · [rkcammon 能力取舍](docs/improvement/rkcammon.md) · [P36 · 旧版部署](docs/improvement/p36-deployment.md) · [P38 · 当前稳定版与现场诊断](docs/improvement/p38-stable.md) · [P38 功能冻结 · 事件交付与预览延迟](docs/improvement/p38-event-preview.md) · [P37 / P38 · 正式发布与回退](docs/improvement/p38-release.md) · [P37 · 限时抓包](docs/improvement/p37-validation.md) · [P38 · 从 TCP 字节查源帧](docs/improvement/p38-validation.md) · [P36–P38 · 网络诊断计划与验收](docs/improvement/network-plan.md)

保留 GPU 频率。部分驱动每次读取 GPU 利用率约阻塞 100 ms，因此默认不读该项。使用 P0 或后续采集器时可加 `--gpu-busy`，或在网关设备配置中设置 `"gpuBusy": true`。未测利用率返回 null。

默认读取整机 CPU、进程计数、温度、NPU 与相机健康。`--full` 恢复 P28 分核、设备、线程及自适应相机详情。空闲时也需描述符可加 `--camera-detail`。两端版本匹配时支持 `"compact": true`。详见[采样指南](docs/guide.md#discovery-and-compact-streams--设备发现和紧凑传输)。

![在通用 Linux 虚拟机上用 EdgeScope 查看网络发送速率](docs/linux.png)

## 快速开始

在 Linux 设备或开发机的仓库根目录运行 `make`，用本机 C++17 编译器构建 `build/edgescope`。在交叉编译环境中，通过 `CXX` 指定目标工具链的 g++，并选择独立的 `BUILD` 目录。

`./build/edgescope --count 3` 每秒输出一行，共三行。第一份样本用于建立差分基线。省略次数会持续运行，可按 Ctrl+C 停止。

`make test` 运行本机单元测试，`node --test web/test.mjs tests/*.test.mjs` 覆盖网关、适配器、追踪和对比规则。常规采集无需 sudo，运行账号能读取的系统节点决定可用指标。不要为了得到缺失读数而开放调试接口。

在已构建的 Linux 本机运行 `node web/server.mjs`，再打开 [本机看板](http://127.0.0.1:18369/)。Windows 上可用 OpenSSH 从远程 Linux 设备取数，参阅[接入说明](web/README.md)。网页端用 Node.js 22 或更高版本及浏览器，不需要 npm 安装依赖。

## 数据路径

1. 目标机上的 `agent/main.cpp` 每秒采样。通用 Linux 数据来自 `agent/system.cpp`，Rockchip 扩展在 `agent/rockchip.cpp`。可直接将标准输出交给其他程序。
2. 开发机上的 `web/relay.mjs` 按配置启动本机进程或 SSH 子进程，校验样本并维护有界的内存历史。相同设备配置下的浏览器标签页共用采集进程。
3. `web/server.mjs` 通过本机 HTTP 和 SSE 推送，`web/public/` 显示概览、进程与线程、硬件与 I/O。浏览器关闭后按需释放采集器。目标设备无需开放新的监听端口。

## 选择观察对象

| 选项 | 含义 |
| --- | --- |
| `--pid 1234` | 进程及其线程。将 1234 换成实际进程号。 |
| `--tid 1235` | 先定位线程组，再仅列出该线程及所属进程。 |
| `--name sleep` | 精确匹配 Linux comm，内核可能截短长名称。 |
| `--unit example.service` | 读取 system.slice 下的 cgroup.procs，支持常见 v2 和 v1 systemd 目录。 |

一次只用一种选择器，省略时只看系统。服务按直接成员读取，嵌套子组不递归。每次输出最多 32 个进程和合计 256 个线程，超限标记 truncated。目标消失或无权限时仍有系统样本。

## Rockchip 自动发现

在设备树标识匹配时启用 Rockchip 采集。自动发现 devfreq 频率、RKNPU 专用负载、GPU utilisation、RGA 版本与明确的百分比、RKISP 主副路。没有可读计数器就留空，编码器只报时钟。不会占用视频节点、安装模块或启用探针。

已在 RK3568 上验证部分指标，另有多核 NPU 格式测试。其他 SoC 的真实兼容性需要在相应硬件上验证。

## 按需追踪线程调度

Linux 构建还会生成 `build/edgescope-trace`。例如 `build/edgescope-trace --pid 1234 --trace-ms 500` 在 500 毫秒内订阅该进程现有线程的上下文切换。也可用 --tid 指定单线程。先将 1234 换成自己测试进程的 PID，标准输出写入有足够空间的本机文件。此功能不随普通监控启动。详见[测量边界](docs/metrics.md)。

## 离线分析

在网关运行时打开[离线分析页](http://127.0.0.1:18369/analysis.html)。可读一份看板 CSV 或一份完整的调度事件 NDJSON，再选同类记录对照。文件在本地浏览器解析。

源码版还提供 [Perfetto 逐帧诊断](docs/frames.md)。选择同一次 evrec 采集的主路和副路 CSV，追溯检测结果的源帧，查看就绪时主路持有的缓冲，导出原生时间线和 JSON。可先用[四帧合成示例](examples/frame-pair/)练习。无需网关的命令行入口为 `node tools/frames.mjs --help`。

`node tools/report.mjs examples/a.csv examples/b.csv --rule age_ms:p95:lower:5:3` 用两组教学数据验证回退判定。每组至少 3 点，年龄 P95 越低越好，最多回退 5%。示例从 40 增到 45 ms，超限返回 1。省略规则只输出 JSON 报告。[统计说明](docs/metrics.md)

## 本地安装与卸载

Linux 先完成构建，用 `make install PREFIX="$HOME/.local/edgescope"` 将三个原生程序放入指定目录的 bin 子目录。安装前须确认没有同名文件。浏览器网关仍从源码目录启动。保留当次编译产物，使用 `make uninstall PREFIX="$HOME/.local/edgescope"` 比对三个文件内容后再卸载。不会自动安装服务、模块或开机项。

可使用 `make install DESTDIR="$PWD/stage" PREFIX=/usr/local` 在独立的临时目录准备安装文件。交叉编译时追加原来使用的 BUILD 和 CXX 参数。[实测开销](docs/validation.md) · [阶段验收](docs/next.md)

## 原生相机监控

在受测 RK3568 相机上，EdgeScope 已取代 S22 网页看板。两个浏览器标签页共享一个原生 SSH 采集器。SSH 终端使用 `edgescope camera --lang zh`。P35 可用 `edgescope camera --supervisor PID --count 3` 直接输出 [S21 监管状态 v2 JSON](docs/supervisor-v2.md)，无需另装监控程序。[实板验收报告](docs/migration.md#board-handoff)记录了分段计时、预览积压、写盘压力、故障恢复和验证边界。

1. 在设备上运行 `build/edgescope --unit example.service --camera --count 3`，检查本机 v4/v3/v2 状态接口。将示例替换为实际监督器单元名，也可以指定监督器 PID。运行用户须与发布方同一 UID。采集器会核对对端与消息布局，业务数据不可用时仍采集系统指标。
2. 按[接入说明](web/README.md#可选相机数据源)调整[相机配置示例](web/camera.example.json)。常规监控只需采集器。移除 `timing` 即可关闭主动计时入口，省略 `redirectS22` 则不占用 18368 端口。
3. 启用计时后，`"worker":"camera"` 在每次请求时重新定位当前推理进程。网关检查业务健康、预录、事件和预览连接。只在获准时启动，避免同时用终端挂载探针。[操作指南](web/README.md#加速器计时)也说明了固定 PID 的用法。

可选的 v1 诊断分别展示逐客户端 TCP Send-Q 和环形缓存积压，还可读取写入队列等待时间、吞吐、容量和内核回收数据。采集器不读取音视频载荷。离线分析兼容 S22 CSV，保留 `completed_fps` 作为处理速率，`main_fps` 作为 ISP 采集速率，缺失的时间戳和会话标识留空。

在早期 [P13 开销对照](docs/migration.md#p13)中，原生采集器与 sshd 合计约占单核 1.11%，S22 约占 0.40%。那组短测早于本次主动计时修复。后续实板测试见[逐窗口计时数据](docs/rk3568-timing.csv)。
