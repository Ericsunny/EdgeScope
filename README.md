# EdgeScope

Linux 与 Rockchip 边缘设备的轻量监测工具。目标机只运行一个 C++17 进程，按行输出 JSON。无需相机应用、厂商 SDK 或额外的内核模块。

## 快速开始

在 Linux 设备或开发机的仓库根目录运行 `make`，用本机 C++17 编译器构建 `build/edgescope`。在交叉编译环境中，通过 `CXX` 指定目标工具链的 g++，并选择独立的 `BUILD` 目录。

`./build/edgescope --count 3` 每秒输出一行，共三行。第一份样本用于建立差分基线。省略次数会持续运行，可按 Ctrl+C 停止。

`make test` 运行本机单元测试。代码不需要 sudo，运行账号能读取的系统节点决定可用指标。不要为了得到缺失读数而开放调试接口。

[阶段验收](docs/acceptance.md) · [实现记录](docs/worklog.md)

## 选择观察对象

| 选项 | 含义 |
| --- | --- |
| `--pid 1234` | 进程及其线程。将 1234 换成实际进程号。 |
| `--tid 1235` | 先定位线程组，再仅列出该线程及所属进程。 |
| `--name sleep` | 精确匹配 Linux comm，内核可能截短长名称。 |
| `--unit example.service` | 读取 system.slice 下的 cgroup.procs，支持常见 v2 和 v1 systemd 目录。 |

一次只用一种选择器，省略时只看系统。服务按直接成员读取，嵌套子组不递归。每次输出最多 32 个进程和合计 256 个线程，超限标记 truncated。目标消失或无权限时仍有系统样本。

[指标与时间口径](docs/metrics.md)

## Rockchip 自动发现

在设备树标识匹配时启用 Rockchip 采集。自动发现 devfreq 频率、RKNPU 专用负载、GPU utilisation、RGA 版本与明确的百分比、RKISP 主副路。没有可读计数器就留空，编码器只报时钟。不会占用视频节点、安装模块或启用探针。

已在 RK3568 上验证部分指标，另有多核 NPU 格式测试。其他 SoC 的真实兼容性需要在相应硬件上验证。
