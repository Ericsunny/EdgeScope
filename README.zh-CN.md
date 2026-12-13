# EdgeScope

[English](README.md) · 简体中文

看板和离线分析页右上角均可切换语言，偏好保存在本机浏览器。可直接进入[中文看板](http://127.0.0.1:18369/?lang=zh-CN)或[英文看板](http://127.0.0.1:18369/?lang=en)。设备配置中的 labelEn 为可选英文名称。

Linux 与 Rockchip 边缘设备的轻量监测工具。目标机只运行一个 C++17 进程，按行输出 JSON。无需相机应用、厂商 SDK 或额外的内核模块。

[网页使用和接入设备](web/README.md) · [P01–P04](docs/acceptance.md) · [P05–P08](docs/next.md) · [指标口径](docs/metrics.md) · [实测记录](docs/worklog.md)

![在通用 Linux 虚拟机上用 EdgeScope 查看网络发送速率](docs/linux.png)

## 快速开始

在 Linux 设备或开发机的仓库根目录运行 `make`，用本机 C++17 编译器构建 `build/edgescope`。在交叉编译环境中，通过 `CXX` 指定目标工具链的 g++，并选择独立的 `BUILD` 目录。

`./build/edgescope --count 3` 每秒输出一行，共三行。第一份样本用于建立差分基线。省略次数会持续运行，可按 Ctrl+C 停止。

`make test` 运行本机单元测试。代码不需要 sudo，运行账号能读取的系统节点决定可用指标。不要为了得到缺失读数而开放调试接口。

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

## 可选相机适配

可直接读取 v2 状态，也可配置 S21 或 S22 兼容快照源。页面将额外显示主路速率、检测时效、预录、事件写入、交付、RTSP 和错误计数。未配置时只采集通用指标。[接入方法](web/README.md)

## 离线分析

在网关运行时打开[离线分析页](http://127.0.0.1:18369/analysis.html)。可读一份看板 CSV 或一份完整的调度事件 NDJSON，再选同类记录对照。文件在本地浏览器解析。

`node tools/report.mjs examples/a.csv examples/b.csv --rule age_ms:p95:lower:5:3` 用两组教学数据验证回退判定。每组至少 3 点，年龄 P95 越低越好，最多回退 5%。示例从 40 增到 45 ms，超限返回 1。省略规则只输出 JSON 报告。[统计说明](docs/metrics.md)

## 本地安装与卸载

Linux 先完成构建，用 `make install PREFIX="$HOME/.local/edgescope"` 将三个原生程序放入指定目录的 bin 子目录。安装前须确认没有同名文件。浏览器网关仍从源码目录启动。保留当次编译产物，使用 `make uninstall PREFIX="$HOME/.local/edgescope"` 比对三个文件内容后再卸载。不会自动安装服务、模块或开机项。

可使用 `make install DESTDIR="$PWD/stage" PREFIX=/usr/local` 在独立的临时目录准备安装文件。交叉编译时追加原来使用的 BUILD 和 CXX 参数。[实测开销](docs/validation.md) · [阶段验收](docs/next.md)

## 替换验证

参见 [P09–P13 判据与结果](docs/migration.md)。两个语言版本共用采样协议和统计口径。

离线分析兼容旧 S22 CSV，将 completed_fps 映射为处理速率，main_fps 单独保留为 ISP 采集速率。缺失的时间戳和会话不会被补造。

### 原生相机输入

在设备配置设置 `"camera":"native"` 和 `"target":{"unit":"example.service"}`，也可在设备上运行 `build/edgescope --unit example.service --camera --count 3`。将示例替换为实际单元名，也可指定监督器 PID。运行用户需与发布方相同。校验同机对端和 v2 布局，业务不可用时仍采系统数据。原生适配仅用一条 SSH 流，旧配置仍可用。

### 按需加速器计时

仅在获准的测试目标上使用 `build/edgescope-timing --pid 1234 --seconds 10`，将 1234 换成实际推理进程号。网页控制需要在对应设备配置中显式添加 `"timing":{"binary":"/opt/example/bin/edgescope-timing","pid":1234}`。默认关闭，进程重启后要更新 PID。要求有 tracefs 权限和匹配的函数符号，网关不会自动提权。详见[验收与限制](docs/migration.md#p11)。

### 客户端与写入诊断

原生相机输入可读取可选的 v1 预览和写入摘要。按客户 FD 匹配 TCP 套接字，分开展示 Send-Q 和环形缓存积压。支持时显示排队时间、吞吐、容量限制和内核回收。数据缺失或连接变化时明确降级，不读音视频内容。详见 [P12](docs/migration.md#p12)。

### 替换评估

受测相机的日常网页监控可使用原生输入。现有 SSH 和专项工具继续保留。短时只读对照中，原生采集器与 sshd 合计约占单核 1.11%，S22 约占 0.40%。参见[测量、回退和待验证项](docs/migration.md#p13)。
