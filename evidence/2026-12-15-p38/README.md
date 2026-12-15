# P38 复核入口

[验收口径与结果](../../docs/improvement/p38-validation.md) · [分阶段计数与分位数](summary.json) · [四帧摘录](example.ndjson) · [单字节查询结果](lookup.json)

助手执行本次开发与测试。源码在 EdgeScope 基线 42f5aac 的未提交工作区，含前序 P36/P37。相机主工作区为 929700c，VM 发送副本取自另一个工作区 e35e41c5b318e4d3bfd550e8ff6ff00b2c762200。两者与板上 S26 的运行证据分开。正式组件未替换。

## 可直接回放

在 EdgeScope 根目录，第一条读取两组相邻帧，只查连接 1 上的一个字节。第二条只改变连接号，对照相同字节位置。两者命中的 RTP 扩展序号均为 3366，源序号依次为 96、66。第三条读取全部四帧，应有 4 个匹配且无歧义。摘录来自 r4 的两条连接，保留 first 为 3315、3366 的收发记录，session 中的全量帧数替换为摘录标记。

```console
node tools/report.mjs --timeline evidence/2026-12-15-p38/example.ndjson 1 4518540
node tools/report.mjs --timeline evidence/2026-12-15-p38/example.ndjson 0 4518540
node tools/report.mjs --timeline evidence/2026-12-15-p38/example.ndjson
```

[sources.sha256](sources.sha256) 从仓库根目录核对，包含实现、测试和示例。[artifacts.sha256](artifacts.sha256) 对应 VM r4 的原生与交叉构建。[history.sha256](history.sha256) 对应相机仓库 evidence 下的双端原始文件和下文单独提取的 lan-at。原始媒体、地址和设备标识不随示例保存。

## Linux 隔离验证

VM Linux 5.4.0-216-generic x86_64，GCC 9.4，Node 24.22.1。Windows Node 24.15.0。先构建测试程序再跑网关测试，防止 Linux 的原生子进程缺失。前两条分别执行原生回归和仅按需构建的播放器。后两条用地址和未定义行为检查器复核解析器，12 秒超时用于限制测试进程。

```console
make -j3 test CXXFLAGS="-O2 -Werror"
make build/edgescope-preview-check CXXFLAGS="-O2 -Werror"
g++ -std=c++17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer tests/timeline.cpp -o build/asan
timeout 12 build/asan
```

测试使用上轮冻结的单帧 1280×720 H.264，67562 B，SHA256 为 `4ba9a68ef794f7dfdb4b10280bda0f5141045465dfea60cef37611d12ee39392`。相机副本中的 tools/rtsp_hub.c 为 `581c1b478e55c6e55bcbebda696d3e1070c2d6609e5c90954ea00dbef434ae48`，src/preview/rtsp_policy.c 为 `043780b97208e06295150e819cc4c98d0e8881aa1dac9eb7aa916d47aac4bee7`。相邻目录 deps 仅解包 libavcodec-dev 和 libavutil-dev 7:4.2.7-0ubuntu0.1 的头文件，链接 VM 现有 libavcodec.so.58 与 libavutil.so.56。测试不用摄像头，也不接收外部目标。

只在新的临时构建目录操作。前两条复制相机源码并精确应用三处计时钩子，后续命令编译发送端、策略、解码端。链接时包裹 send 以独立记录实际发送边界。只对临时副本打补丁。

```console
cp -R ../camera ./hub
patch -d hub -p1 --fuzz=0 <tests/cases/timeline-hub.patch
cc -O2 -Wall -Wextra -Werror -pthread -DENTRANCE_NEXT -Ihub -c tests/cases/timeline-hub.c -o build/loop.o
cc -O2 -Wall -Wextra -Werror -c hub/src/preview/rtsp_policy.c -o build/policy.o
g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -Iagent -isystem ../deps/usr/include/x86_64-linux-gnu tests/cases/timeline-viewer.cpp build/loop.o build/policy.o -Wl,--wrap=send -l:libavcodec.so.58 -l:libavutil.so.56 -o build/viewer
```

分别记录单端、双端资源和元数据。输出文件独占创建，重测使用新目录。14 秒为整次测试的上限。最后一条启用逐包、逐帧和恢复断言。时间类数值受调度影响，固定输入的包边界和 PTS 可重复核对。

```console
/usr/bin/time -v -o alone.cost timeout 14 build/viewer alone ../idr.h264 alone.ndjson
/usr/bin/time -v -o dual.cost timeout 14 build/viewer dual ../idr.h264 dual.ndjson
EDGESCOPE_TIMELINE_CASE=. node --test web/test.mjs tests/*.test.mjs
```

ARM64 交叉编译使用 SDK 的 aarch64-rockchip-linux-gnu-g++ 9.3 和配套 lib 目录，构建参数为 `BUILD=arm CXXFLAGS="-O2 -Werror" all arm/edgescope-preview-check`。只验证编译和摘要，播放端实际工作在 VM。普通采集器和 P36 在同架构同工具链下分别比对，ARM64 另与板上正式文件核对。

## 本机保留的输入和结果

相机仓库的 12 月 11 日原始双端记录在本地 evidence。12 月 7 日只从 882aaaaa789799f03250e681fe4616500c99f01b 导出 lan-at 下的 hol.json、ip.csv、receive.csv 和 sync.json。以下命令在 EdgeScope 根目录读原始文件。两个导入器独立，均不读取历史 summary.json。Windows 的完整测试同时设置 EDGESCOPE_TIMELINE_CASE、EDGESCOPE_DUAL_HISTORY、EDGESCOPE_HOL_HISTORY，分别指向 r4 和这两个目录，执行 `node --test web/test.mjs tests/*.test.mjs`。

```console
node tools/report.mjs --timeline-history ../rk3568-camera-driver/evidence/2026-12-11-rtsp-dual-weaknet
node tools/report.mjs --timeline-hol local/evidence/2026-12-15-p38/evidence/2026-12-07-board-tcp-rtx/lan-at
```

本地原始证据在 `local/evidence/2026-12-15-p38/`。r1–r4 源包和 report5 增量包在 scp 后分别核对 SHA256。r4/alone.ndjson、dual.ndjson、on.ndjson、off.ndjson 为本次原始元数据，带 final 的 JSON 是最终报告，历史复算在 dual-final.json、hol-final.json。r4/native.log、node.log、node2.log 和 r5.log 保留编译前后差异。r4-node.log 为 Windows 结果。pre-live、post-live、off-health、on-health 保存实板状态，proof.sha256 索引本地输入、输出和日志。

实板先由 `ssh rkboard` 核对启动历史、armed、温度、正式文件摘要、3A 与服务实例，用 `edgescope --unit entrance30.service --camera --count 1` 确认预录就绪、无观众、无事件。播放端在 `ssh rk3568` 以普通用户执行 `build/edgescope-preview-check CAMERA_IPV4 --seconds 5`，第二次追加 `--timeline`。外层 timeout 9，地址由 rkboard 别名解析。每次另取 6 条健康样本并核对退出。采集器从未加载两个诊断模块，播放器没有请求抓包权限。
