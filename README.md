# EdgeScope

Linux 与 Rockchip 边缘设备的轻量监测工具。目标机只运行一个 C++17 进程，按行输出 JSON。无需相机应用、厂商 SDK 或额外的内核模块。

## 快速开始

在 Linux 设备或开发机的仓库根目录运行 `make`，用本机 C++17 编译器构建 `build/edgescope`。在交叉编译环境中，通过 `CXX` 指定目标工具链的 g++，并选择独立的 `BUILD` 目录。

`./build/edgescope --count 3` 每秒输出一行，共三行。第一份样本用于建立差分基线。省略次数会持续运行，可按 Ctrl+C 停止。

`make test` 运行本机单元测试。代码不需要 sudo，运行账号能读取的系统节点决定可用指标。不要为了得到缺失读数而开放调试接口。

[阶段验收](docs/acceptance.md) · [实现记录](docs/worklog.md)
