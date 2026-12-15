# EdgeScope 应用记录

## 2026-12-15 · P35 正式切换

**起因。** 本机入口配置和板端默认命令仍指向 P34b。它能独立读取原生状态，两个兼容参数却依赖现场缺失的外部路径。选用已做过隔离对照的 P35，保留旧程序与可回退的配置。此次构建、命令、核对和文档由助手执行。无维护者独立操作或掌握度结论。

**复核入口。** [部署过程与判据](p35-deployment.md) · [结果 JSON](../../evidence/2026-12-15-p35/summary.json) · [差异清单](rkcammon.md) · [后续计划](network-plan.md)。本机原始资料按下表保存在忽略目录 `local/evidence/2026-12-15-p35-r1/`。工作日期采用主机时钟，板端绝对日期不参与计算。

| 步骤 | 证据和结果 | 取舍与异常 |
| --- | --- | --- |
| 1 环境 | before.txt、baseline.txt、p34b-devices.json。#68、S26、原生 v4、服务可用、预录就绪，备份摘要与已存发布配置一致 | 首次 VM 连接超时，确认 VM 已开机，重连成功。未调整运行环境时钟 |
| 2 构建 | src.tar、build.log、arm-r2.log、host.log、linux-tests.log、windows-tests.log。第二次交叉构建和主机回归通过 | 首次构建找不到 SDK 动态库，第二次显式设置 SDK 库目录，保留第一次记录 |
| 3 兼容 | stage.txt、pair.log、pair-r2.log、s26、p35、s21、p35r2、trace.log、negative.log、preflight.log | 首轮识别出 v3 与 v2 差异，另取 S21 复核 v2。独立温度读数不作业务错配。错误 PID 和参数无伪成功输出 |
| 4 切换 | install.log、pre-native.json、cutover.log、production-cli.txt、gateway-devices.json、redirect.txt | 保留旧发布，确认只变更工作站配置中的两条可执行路径。网关在回环地址提供服务 |
| 5 在线 | live.sse、live2.sse、detail.http、timing.http、collector.txt。独立 timing 对照完成 | 数据流用固定时限读取，curl 返回 28 是限时结束。以实际收到的记录、停止状态和进程释放判定 |
| 6 连接 | pre-view.json、view.sse、view.http、rtsp-cli.txt、rtsp.txt。一个正常观众解码 180 帧，退出后连接归零 | 不向现役相机注入网络故障。客户端数改变的窗口不作同负载性能对照 |
| 7 复核 | clients-r2.sse、clients-r3.sse。前两次 clients 对照无效，第三轮完成 | 按进程集合与前置基线检查，独立保留各轮。不降低阈值 |
| 8 收尾 | after.txt、fallback.log、finish.ndjson、final.txt。服务身份、预录、健康与归档异常计数核对。旧程序保留。临时目录已清理 | 新增网络功能的实现与验证留到下一阶段。sdk-net.txt 和 net-inventory.txt 记录 SDK 与运行内核能力差异 |

### 下一步

P36 先用已存在的逐连接快照补终端字段，分别测量 #68 和通用 Linux 的取数能力。在固定输入上验证采集的必要性和开销后再进入 P37。P38 先复算历史案例，再判断需要补哪些时间戳。

## 2026-12-15 · P36 隔离开发及验收

[结果与使用边界](p36-validation.md) · [九个成本窗口和哈希](../../evidence/2026-12-15-p36/summary.json)

维护者指定保持轻量和手动分模式，并授权在 #68 空闲时临时加载及卸载两个模块。候选实现、构建、采样、数据整理与复核由自动化助手执行。没有改写相机发布方或执行正式升级。以下按步骤记录。完整日志和未脱敏快照只保留在本地忽略目录 `local/evidence/2026-12-15-p36/`，公开样本按字段筛选。

| 步骤 | 动作、观察和处理 | 本地记录 |
| --- | --- | --- |
| 1 确认基线 | P35 42f5aac，S26 运行包和测试夹具分别核对。回环来自相机 e35e41c，与 c8c5312 同树。先运行 P35 正常与停读，再使用同一输入测试候选。断开重连的 P35 基线在新增夹具后补跑，未冒充开发前采样 | base.tar、camera.tar、p35-loop.log、proofs/base/ |
| 2 读取器 | 在目标复核后才交给 tcp。连接映射只在当前样本有效。测试 12→17 跨 2 秒为 5 和 2.5 段/秒，短结构、计数回退、换代和丢点都不续算。r2 第一次并发构建时断言未拿到完整两行，原轮缺状态，不能断言原因。独立重跑通过。比较夹具给 400 ms 并补打印，生产预算仍为 40 ms，另用零预算验证 limited。r3 正常、慢读、重连与权限注入通过 | r1.log、proofs/r2/{native,retry}.log、proofs/r3/、proofs/final.native |
| 3 内核与降级 | #68 的原始临时构建树已清理，SDK 工作树原构建为 #53。核对运行配置、4.19.232、SDK caaf385a、导出依赖、源文件及 vermagic。仅把原生 inet_diag 和 tcp_diag 在独立目录编成 .ko。未写入 SDK 配置或 Image。r2 在稳定连接上把 ENOENT 误归 changed，r3 加入缺处理器与 FD 检查并缓存缺失。测试前后各 12 组显示 unsupported | diag-build.log、board-bare-full.log、r3-bare.log、unload.log |
| 4 原生与网页 | Windows 首轮 67 通过、1 失败、7 跳过。示例已改按需 clients,tcp，原测试要求常开 cameraDetail。新增基础启动与白名单断言，保留旧选项测试。Windows 重跑 68 通过、7 平台跳过。Linux 最终 75/75，原生测试通过。VM 追踪基础模式仅见程序启动，限时 1 秒的四个 500 ms 样本仅前两个读目标 FD。CLI 回放及真实遥测进入网页网关均核对，未做页面逐像素验证 | win-tests*.log、proofs/final.node、proofs/r3/*.trace、replay.txt、relay-check.log |
| 5 交错预算 | 每轮 nice 10、1 Hz、31 点。初步六轮 CPU 中位数 0.388% / 0.308%。复核发现三轮各有一个额外 camera_service 子进程，全部排除，按同二进制补采三轮。最终仅取进程集合不变的 b/b、c/d、d/e。窗口按服务 serial 和 sent_ns 数据计算，不能以帧均值代表延迟 | p35-*.ndjson、p36-*.ndjson、r3-verified.sha256 |
| 6 真实预览 | 原内核与临时模块各拉一路 180 帧，队列与关联、首点清空、断开和超时回落通过。两个 .ko 先在 VM、Windows、板端比 SHA-256，按 inet_diag、tcp_diag 顺序插入，测试后反序卸载。未强制加载，未启用管理性关闭连接功能。板上 taint 前后均为 4096。tcp 单独测试未带出 writer | before-diag.log、load.log、r3-loaded.log、bare-preview*、diag-preview*、unloaded.log、tcp-only.ndjson |
| 7 日志与计时 | 条件满足后先执行 5 秒只读检查，单独运行受保护计时助手 6 秒，检查 tracefs 实例和事件清理。日志摘要按当前录像进程、年龄和分窗读数。保存态写盘细节只做主机模拟验证 | pre-timing.log、timing.log、timing-health.ndjson、timing-ram.log、post-timing.log、r3-bare.log |
| 8 恢复核对 | 板端隔离文件已清理。P35 哈希、#68 启动 ID 对应 ready、armed=default、S26 实例与 3A 保持，NRestarts=0，无遗留探针或两个诊断模块。没有替换本机网关配置。保留候选，P37/P38 未启动 | restored.log、v2-recheck.ndjson、final.hash |

### 复核入口

* 在独立 Linux 目录运行 `make -j3 test CXXFLAGS="-O2 -Werror"` 和 `node --test web/test.mjs tests/*.test.mjs`。ARM64 交叉编译目标为 `make -j4 all arm/tcp-tests BUILD=arm CXX=aarch64-rockchip-linux-gnu-g++ CXXFLAGS="-O2 -Werror"`。SDK GCC 9.3。未提交源码以测试包哈希定位。
* [回环步骤](../scenarios.md)沿用同一个 all-IDR 输入和 FFmpeg 解码预算。P36 在链接 snapshot.cpp 时加 `-DEDGESCOPE_TCP` 与 agent/tcp.cpp。两版对同一个 tests/cases/reconnect.cpp 链接各自 agent/system.cpp、agent/diagnostics.cpp，P36 同样加宏和 TCP 源文件。静止对照用 build/tcp-tests，模拟无调用权限只对该夹具的 sendto 注入 EACCES。
* 基础命令为 `nice -n 10 edgescope --unit entrance30.service --camera --count 31`，候选只替换可执行文件路径。真实预览用 `--modules clients,tcp --duration 11 --count 13`，普通客户端 FFmpeg 经 RTSP/TCP 收到 180 帧后退出。计时依次使用 `--check-camera entrance30.service --seconds 5` 和 `--camera-unit entrance30.service --seconds 6`。板钟未调整，窗口使用板上单调时钟。
* 只核对了此次 SDK 和 #68 的两个模块。另一块板需重新验证内核源码、配置、符号、架构、授权和卸载路径。配置哈希相同本身不能保证 ABI 兼容。完整命令与产物指纹保留在本轮本地目录。

## 2026-12-15 · P36 正式发布

[部署与恢复步骤](p36-deployment.md) · [机器可读核对结果](../../evidence/2026-12-15-p36-deploy/summary.json)

维护者要求正式发布上一轮验收的版本，并将两个诊断模块保留为按需加载。发布、兼容验证、开发与采样由助手执行。P36 使用候选冻结包，后续 P37 只改本地开发工作树。原始读数、配置备份和校验表留在本机忽略目录 local/evidence/2026-12-15-p36-deploy/。

1. 确认 #68、S26、ready、armed=default、温度、业务健康和无观众。Windows 先备份 devices.json，核实与 P35 版本目录副本一致。比对 VM、Windows 和板端文件，全部通过才在版本目录放置文件。配置 SHA-256 前后分别为 36127aba… 和 8441d507…。候选未自行重新编译，沿用上一轮的原生验收产物。见 before.log、preflight.log、manifest.sha256、web.sha256、installed.sha256。
2. 首次 S21 对照用两个 SSH 会话，只按帧序号配到 15 对，其中 scanning 有两处不同。改在同一远端会话启动两个独立读者，各取 16 个样本。只剔除独立观察的时间、温度、RSS、FD，并单独核对版本字段。复测共同业务字段全等。保留 s21-*.ndjson、s21-r2-* 和 s26-*。没有把首轮作为通过证据。
3. 仅切换板端监控命令和 Windows 网关。核对进程命令行、原配置哈希和无活动订阅。切换后沿用原端口和旧书签。模块仅放入受限目录，无自动加载。核实 web、基础模式、限时选择、RTSP 和计时。短时选择结束后确认回落、板端无助手、临时目录已清理。见 switch.log、play.sse、ffmpeg.log、timing.sse、rates.json、after.log。

## 2026-12-15 · P37 播放端开发

[验收报告与操作入口](p37-validation.md) · [隔离及实板摘要](../../evidence/2026-12-15-p37/summary.json)

选择播放端独立程序。正式服务和浏览器不持有抓包凭据，业务进程不新增逐包工作。原始日志、编译包、报告、依赖指纹和命令保留在 local/evidence/2026-12-15-p37/。隔离测试使用普通用户私有的用户及网络命名空间。真实 RTSP 从已授权相机单独拉流，播放端用一次性进程权限，无持久 setcap 或自动启动。没有在业务网口配置 netem。

| 轮次 | 现象、判断与处理 | 复核入口 |
| --- | --- | --- |
| r1、r2 | VM 只有 libpcap 运行库。依赖用 apt-get download 后在测试目录提取，不改变系统包。r1 新互斥类的头文件未在计时程序引入，补全后编译通过。合成双向报文和 TShark 核对，保留对第 8 条判定的差异 | packages*.log、r1.log、r2.log |
| r3 | 加入自有双连接、限额、管道与故障测试。初轮丢失组发送端报告重传 15 段，接收侧未见重复，不能据此判定无丢失。慢读也可能带来重传 | test-*1.log、stops.log、proof/r3/ |
| r4、r5 | 新建可显式开关的 RTSP 诊断客户端。已连接会话的 SYN 检查一度放在解码前，编译失败，移到完整解码后并核实接口地址。关闭时不产生日志摘要。首次真实开启在 750 条后提前退出，板端健康正常、观众已清空 | r4.log、proof/r5/on.*、after-failure.ndjson |
| r6、r7 | 增加错误分类后复现相邻报文时间戳倒退 2 µs。保留交付顺序和原始时间，单独标记落后时钟高水位的记录，超出保护范围拒绝。添加原数值回归。两次实板供流均到期退出。最终只有合成输入保留 pcap，业务流仅留匿名报头字段 | live-diagnose.log、live-preview*.log、proof/r7/、after.log |
| 复核 | VM 正常、慢读、延迟、丢失、乱序各两轮，另测权限、无流量与退出。对比普通采集器和 P36，x86_64 与 ARM64 在各自构建环境里分别字节一致。完整原生回归通过，Linux Node 75/75。ARM64 只验证普通三程序和离线分析器构建，没有板端抓包 | r7-scenarios*.log、stops7.log、mutex.log、bounds.log、arm.log、proof/r7/native.log、proof/r7/node.log |

P37 当时停止在独立候选，未改正式网关。

## 2026-12-15　P38 从字节区间查帧

[结果及边界](p38-validation.md) · [复算命令和输入](../../evidence/2026-12-15-p38/README.md)。助手实施和验证。原始记录位于 local/evidence/2026-12-15-p38/。本次只修改 EdgeScope 用户态候选，临时 VM 的相机源码副本单独计时，不改现役相机服务。

| 顺序 | 现场、取舍、判据与修正 | 证据 |
| --- | --- | --- |
| 盘点 | 旧 trace 的 RTP 序号从 0 起，不能区别两路客户端。P37 只留报头，合成数据和项目播放器自身接收流可独立使用。先核对历史双端输入与 RFC 4571 输入，保持协议入口分离 | rfc4571.tar、vm-input.log、before.ndjson |
| 历史导入 | 单一缺口假设只匹配 41/64。允许累计 ACK 停在更早缺口后 45/64，跳过跨缺口的 RTP 记录后 60/64。最后把多块 SACK 与每个完整后续记录求交，匹配 62/64，2 条缺字段与原始记录一致。首例 19.905 ms，全部有效值误差 ≤0.005 ms。双端用本地原始测量重新计算分位数 | hol1–hol4.json、hol-final.json、dual1.json、dual-final.json |
| r1 | 重组和交织解析先过多种切分、重传、回绕、乱序、残缺及边界，原生回归通过。常规构建不依赖解析器 | r1.log |
| r2 | 在相机副本插入入环、取环、发送完成打点，按 loopback 对端端口核对连接。单端 210 帧，双端 210 和 179 帧，淘汰 31。SETUP 通告各异，实际 RTP 头的 SSRC 同为 0。此轮缺显式时钟域，未用作阶段时延依据 | r2/、r2-read.log |
| r3 | 加入同机时钟声明、逐包长度及实际 SSRC 核对，保留按帧源戳。单端和双端重新跑，正常路均 210，慢路 180，恢复 0.290 s。增加播放端单独开关和反例 | r3/、r3-node.log |
| r4 | 再跑对照，慢路 180，恢复 0.284 s。第一次 Node 先于 make test，7 个 Linux 用例找不到工具。先构建原生程序再测，80 过、1 条本地历史跳过。首次交叉构建找不到 libisl.so.15，只给该次 SDK 构建补上自带 lib 目录后通过。ASan/UBSan 与时限、互斥、缺参数负例通过 | r4/、native4.log、arm4.log、arm4-fix.log、guards4.log |
| 现役保护 | #68 S26 无事件、零观众才接入，先关后开各 5 秒。关时零输出，开时 167 个完整单元，未启用抓包和诊断模块。逐秒核对温度、健康、预录、观众和计数。结束时 ready、armed=default，3A、服务和 evrec 在原 PID，零观众，未触发新录像 | pre-live.log、post-live.log、off-health.ndjson、on-health.ndjson、r4/on.ndjson |
| r5 | 只更新离线报告和测试，分列各段有效数和打点先后倒置。回环正常路合计 51 次接收打点更早，排除对应发送到收齐耗时。锁定 r4 输入重测，Linux 80 过 1 跳，Windows 74 过 7 跳，均无失败。历史回归在 Windows 执行，Linux 独有用例在 VM 执行。阶段结果只放行独立候选 | report5.tar、r5.log、r4-node.log、proof.sha256 |

## 2026-12-15　SSRC 修复与 P37、P38 正式集成

[正式报告](p38-release.md) · [试验和证据索引](../../evidence/2026-12-15-p38-release/README.md)。以下均由助手执行，原始文件保留在 local/evidence/2026-12-15-p38-release/。

| 步骤 | 现场、判据、变更和处理结果 | 本地证据 |
| --- | --- | --- |
| 基线 | 旧实现的非零 SSRC 测试在短 NAL 失败。用实板 SDK 复现原始 evrec 哈希。选择统一写头、八位十六进制通告，连接建立时去重，避免逐帧加锁 | ssrc-negative.log、build-original.log |
| 修正 | 单包、FU-A、客户端、回绕、关闭通过。全套相机测试首次源包漏了 deploy/entrance30/91-s21.conf，补入同一提交的 deploy 再跑通过。补丁只在副本加测试打点 | ssrc-fixed.log、test-entrance.log、test-entrance2.log |
| x1 | 新播放器按标准解析，保留旧十进制适配，合成测试验证全数字八位、大小写、溢出及重复参数。按需安装拒绝覆盖。固定源一次单端、一次双端，慢端 180/210，恢复 271 ms，30600 包核对一致 | x1-test.log、x1-regression.log、install-guard.log、raw/ |
| 切换 | 验证备份 12 项与旧库 37 文件，确认空闲，临时禁止强杀，原服务退出 0，主采集设备及端口释放，3A 保留。新增 93 号覆盖与独立录像根，12.13 s 就绪。旧时间戳导致 NeedDaemonReload=yes 仍在，已重载并核对实际路径、运行 ELF 和默认启动选择。撤出临时保护 | protected.log、activate.log、post-start.log、service-guard-restore.log |
| 集成 | 首轮 2091 包一致，FFmpeg 91 帧。板端新增离线分析器，VM 独立发布播放端工具，回环网关检查零订阅后切换。基础输出为 0 B。末轮 2104 包一致，末帧到期时未闭合，完整与残缺分别列出。P37 3088 条记录在两种架构上的离线结果同哈希 | real1-stats.log、timeline-stats.log、incomplete.log、p37-stats.log、arm-packets.log |
| 复核 | 网关计时过程中读取仍在写入的 SSE 尾行遇到半条 JSON，完成后从完整文件复核 26 个样本和 11 个计时窗口。curl 以固定时限结束长连接，返回 28。v2/v3 首次按对象引用比较产生 32 项差异，按嵌套值复查后 16 对均一致。巡检纳秒字符串跨位数，改用 64 位整数再比较，保留错误计算。最终未发现重启、助手残留或旧库变化，无新录像事件 | timing.sse、compare.diff、sweep-string-comparison.json、final-status.log |
| 归档 | 终端重定向的旧库清单与 Linux 原文件哈希不同，按行内容一致。改用 scp 保留原始字节，两份原件 SHA256 均为 5793e630…，37 个原文件无变化。板端暂存 14 项逐一与本机副本核对后清理。发布目录、原库和本机私有备份保留 | board-origin/、staging.sha256、release-cleanup.log、proof.sha256 |

## 2026-12-15　P38 正式稳定版与首轮现场排查

[现场复盘](p38-stable.md) · [证据](../../evidence/2026-12-15-p38-stable/README.md)。正式版本与上轮发布一致。助手核对 52 项文件及当前配置，无差异。保持默认开关和原程序。

* 初查没有录像、交付或驱动异常。日志中零观众时环淘汰超过 3 万，旧会话末尾出现 errno=32 或 104。先区分全局环与每客户端计数，避免按日志字面扩环。取当前服务日志和基础样本，182 个环快照的有效长度均为 30。
* 两次普通接入分别限时 9 秒、4 秒。单独开启时间线及限时 clients,tcp。客户端的 13 个有效样本均未观察到 evict 或 skip。两次判死距 PLAY 分别 9.197 和 4.161 秒，均在连接结束附近。TCP_INFO 缺失保持未知。未发现需要升级诊断的依据，未加载模块或启用抓包。
* 复算现场 424 个接收单元和历史受控慢读反例。首轮 287 帧的媒体跨度 9.533 秒，接入时补发缓存可解释短窗计数。历史慢端即使序号连续仍有源时间缺口。维持原参数，当前不作显示或录像交付结论。保留两次正常退出和报错原文，未修改运行逻辑。

## 2026-12-15　冻结 P38，验证录像交付与显示延迟

[业务验收与调试](p38-event-preview.md) · [证据](../../evidence/2026-12-15-p38-event-preview/README.md)。助手复核正式文件 52 项，功能冻结。现役预览 69 秒、2070 帧，逐帧 P95 为 51.607 ms。独立回放先修正末样本判据，再检查自动交付。生产者先退出的轮次出现 closing 缺样，继续送入后续 200 帧的轮次观察到 pending 从 1 回到 0，delivered 为 1。正式服务零新事件。

## 2026-12-15　P38 发布归档与源码导读

[板端与内核导读](../board-kernel.zh-CN.md)按内核计数、设备指标、相机状态、TCP、采样和主动诊断分层。基于 P35 提交后的工作区，另行核对 P38 发布清单。Linux VM 对 Git 导出的源树执行 make -j3 test，使用 -O2 -Werror，另行编译 capture 通过。Windows Node 首轮 72 项通过、9 项跳过。Linux VM 使用 SSRC 修复后的双端样本与两组历史输入，81 项通过，未跳过。归档初查发现换行转换影响证据校验，固定实测文件字节并为校验命令保留 LF 清单。安装清单本身有摘要，保持原始字节。相机侧 [f4f0fc3](https://github.com/Ericsunny/rk3568-camera-driver/commit/f4f0fc3fcb06a8563088274cd53c6338538ee067) 已区分实际编译输入和旧工作区修正。未更改在用程序。
