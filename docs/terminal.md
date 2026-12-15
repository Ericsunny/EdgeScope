# One collector, two views / 统一采集与双端显示

> [2026-12-15 · P35 deployment / 正式切换](improvement/p35-deployment.md) · The tested board now uses P35 for the terminal and native gateway. Earlier acceptance results below describe their original builds. 受测设备已切换到 P35。下文保留各轮当时的安装状态和测试条件。

P29–P34 · Acceptance plan / 分阶段判据

| Stage / 阶段 | Gate before publishing / 推送前验收 |
| --- | --- |
| P29 | Readable English and Chinese watch, no gateway dependency, stable terminal rows, plain redirected output and matched camera rates / 双语终端独立运行，固定行刷新，重定向纯文本，和网页对照帧率与检测 |
| P30 | No basic per-thread or link walks or automatic detail on pressure. Target ≤0.5% of one core and ≤5 MiB HWM at 1 Hz / 基础模式不遍历线程、不解析链接、压力下不自动升级，实板单核目标 ≤0.5%，高水位 ≤5 MiB |
| P31 | Select modules explicitly on CLI and web. Verify expiry, no unrequested reads and bounded timing / 两端可选，核对超时、未选项零额外读取、主动计时限时 |
| P32 | Check observer cost independently and compare matched workloads. Flag invalid windows and gaps / 独立核对自报，比较同负载业务变化，缺测或负载改变时拒绝归因 |
| P33 | Two terminals and two viewers share identical work. Protect against slow readers, close cleanly / 两个终端与两个页面共用相同采样，慢读者隔离，末位退出无残留 |
| P34 | Verify legacy commands, logs, RTSP and accelerator timing coverage. Keep legacy fallback for uncovered paths / 核对原命令、日志、RTSP 与加速器计时，未覆盖的路径保留旧版回退 |

Use independent temporary binaries. Require the same service, ready pre-roll, at least 29.5 completed frames/s and 14.5 accepted results/s over comparison windows, no new frame gaps, stale results, encoding or return failures. No live traffic injection or service restart.

仅使用独立临时程序。对照期间保持同一服务、预录就绪，完成帧率至少 29.5 fps，检测接受率至少 14.5 Hz。不得新增丢帧、超龄、编码和归还失败。不向现役服务注入负载，不重启业务。

## P29 · Terminal / 终端

Use `edgescope watch --unit example.service --camera` on a device or over `ssh -t`. Add `--lang zh` for Chinese, `--count 1` for a snapshot, or omit the camera and target on generic Linux. Ctrl+C exits. Redirected watch output is plain text. Existing non-watch commands still emit one JSON object per line. For a compactly encoded standalone recording use `edgescope watch --replay < samples.ndjson` (1 MiB maximum per line). Use the normal, self-contained stream rather than gateway host references. Only consume trusted local recordings.

在设备或带终端的 SSH 上使用上述命令。中文加 `--lang zh`，单次查看加 `--count 1`。普通 Linux 可省略相机及目标参数。Ctrl+C 退出。终端只重绘变化行，重定向输出纯文本。原有非 watch 入口继续输出 JSON。回放使用本工具生成且来源可信的独立 NDJSON，每行上限 1 MiB，不使用网关专用主机引用。

The terminal consumes the serialized snapshot without a second process walk. Completion and accepted rates use up to 5.5 seconds of producer timestamps, restarting on identity changes, non-increasing serials, counter regressions and gaps over three seconds. A dash indicates missing data or initial warm-up.

终端直接读取序列化快照，不二次遍历进程。完成率和接受率采用最多 5.5 秒的生产端时间窗。实例变化、序号不递增、计数回退或间隔超过 3 秒时重建基线。短横线表示缺测或尚在建立基线。

**Verified / 已验收** · Linux GCC 9.4, ARM64 GCC 9.3, RK3568 Linux 4.19.232. A strict-build warning in the optional accessor was fixed before rerunning. Native tests, pseudo-terminal and bilingual redirected output passed. The gateway and replay agreed on five live samples ending at 29.99 fps, 14.99 Hz and 58.45 ms last age.

已修正初次严格编译的可选值警告并复测。原生测试、伪终端与双语重定向通过。五条实板样本在网页算法和终端回放中一致，末窗 29.99 fps、14.99 Hz，末次年龄 58.45 ms。

## P30 · Basic by default / 默认常规模式

1 Hz RK3568 test, same idle camera, P28/basic/basic/P28, 15 samples per pass, ticks from the inner 12 seconds (100 Hz). Single-core CPU fell from 0.958% to 0.291% (23 vs 7 ticks across two windows), peak RSS 3204 vs 3244 KiB, mean line 5284 vs 3153 bytes. All 60 v4 snapshots had ready pre-roll with no gaps or stale results. No thread traversal, readlink, process I/O, diskstats or smaps in three basic snapshots under strace. Busy/client suppression was tested with synthetic camera states. No live load injection.

同板同一空闲业务，1 Hz 正反序各 15 条，取中间 12 秒统计。P28 与常规模式分别占单核 0.958% 和 0.291%，内存高水位 3204 和 3244 KiB，行均 5284 和 3153 字节。60 条 v4 预录就绪，无丢帧或超龄。三次常规采样未遍历线程、读链接、进程 I/O、磁盘或 smaps。忙碌与有客户端时不升级使用合成状态测试，未给业务造压。

`--unit`, `--pid` and `--name` use the process thread count. Explicit `--tid` still reads that thread. FD and temperature refresh around every five seconds. Empty arrays may mean skipped. For P28 behavior use `--full`.

常规模式取进程真实线程数，指定 TID 时仍读取该线程。FD 和温度约每五秒更新。空数组可能表示跳过采集。用 `--full` 恢复 P28 采集范围。

## P31 · Timed detail / 限时详情

`edgescope watch --pid 123 --modules threads,switches,io --duration 10`. List names with `--list-modules`. On the gateway, enable a subset on a matching device, e.g. `"modules":["threads","switches","io","fd","pss","devices","clients","gpu","bsp"]`. Process modules need a target and clients needs a native camera. Keep legacy persistent detail flags separate. GPU and PSS can be expensive. The default timed request is 30 s, range 1–60. Expiry or a camera health trip removes the selection at the next tick. Rates warm up again. Tabs share one selection. Manual stops and disconnects reset to basic, with no retry in detail. Legacy flags remain persistent. Active timing is independent, requires explicit operator configuration and a separate action, and accepts `timing.seconds` from 1 to 60. Never use an automatic retry for timing.

命令行使用上述命令，网页在设备配置的 modules 中指定可选项子集。进程类需要目标，clients 需要原生相机。GPU 和 PSS 可能增加负载。默认 30 秒，范围 1–60 秒，到期或相机健康保护触发后下一拍撤销，速率重新建立基线。页面共享选择，手动停止或断连回常规，详情不重试。原常开参数仍有效，与限时模块分开。主动计时须独立配置、手动启动，限时 1–60 秒，不自动重试。

**Verified / 已验收** · Three calls on three targets produced nine I/O reads without task or link traversal. FD-only had 69 link reads, zero task, PSS or process I/O reads. A 4 s combined lease produced four detail samples then three basic samples. An isolated gateway and headless Chromium selected I/O and stopped it on the board. Both languages, allowlists, duplicate rejection, duration bounds, disconnect cleanup and return to basic passed. Physical attachment is reserved for P34.

三个进程三次采集共九次读 I/O，无线程或链接遍历。只开 FD 读链接 69 次，无线程、PSS 或进程 I/O 读取。组合选四秒后连续三条常规。独立网关与 Chromium 实板勾选、停止 I/O 通过。双语、白名单、重复项拒绝、时长边界和断连回落通过。真实挂载留到 P34。

## P32 · Measuring the observer / 观测自身开销

The collector reports its own one-core CPU from process CPU time, 5 s resident/peak samples, interval, missed deadlines, previous NDJSON size and Linux, chip, optional BSP and camera wall times. These grouped timings include waiting. SSH, browser, separate helpers and work induced in the observed task are outside this CPU figure. For an external check use `--no-self`.

采集器用进程 CPU 时钟计算单核占比，每 5 秒取驻留和峰值，报告间隔、超期、前条 NDJSON 字节数及 Linux、芯片、可选 BSP 和相机分组墙钟耗时。墙钟包含等待，采集器 CPU 不含 SSH、浏览器、独立助手或被测业务承担的代价。用 `--no-self` 做开关对照。

The gateway compares up to ten basic samples, the selected interval and up to ten recovery samples, with at least three points per rate and five for completed recovery. First-interval rates are excluded. Changed process or camera identity, workload, faults, temperature ≥75 °C or drift >5 °C, missing health or producer gaps >1.8 s invalidate the comparison. Age is the mean of latest accepted results at sample time. Missing thread rates stay blank. Combined requests measure a combination, without causal attribution.

网页比较最多十条前窗、选中期间和最多十条恢复样本。每段至少三条，恢复至少五条，区间速率剔除首条。进程或相机身份变化、负载变化、故障、温度达到 75°C 或偏移超过 5°C、健康缺测或生产者间隔超过 1.8 秒均拒绝比较。年龄只取每次采样时最新有效结果的均值。未开启线程观测时保持缺测。组合值不分摊到单个模块。

**Verified / 已验收** · Off/on/on/off, two 12 s windows each. External CPU 0.375% vs 0.416%, only one tick apart. Self-reported 0.353% and 0.378%, each within 0.064 percentage point of its external window. Peak 3220 KiB with accounting. No missed deadlines. Manual I/O-only selection in Chromium initially revealed an empty rate column from including the first sample. After correction, 5/5/6 samples gave 29.997/29.984/29.993 fps, 53.74/53.40/53.96 ms age and 0.294/0.341/0.385% CPU.

关闭、开启、开启、关闭各取中间 12 秒。外部 0.375% 和 0.416%，仅差一个计时刻度。自报两轮为 0.353% 和 0.378%，与外测各差不到 0.064 个百分点，峰值 3220 KiB，无超期。浏览器单开 I/O 首轮暴露首条无基线导致整列为空，修复后上述三窗分别为 5、5、6 条。短窗差异不代表稳定增益。

## P33 · Share basic sampling / 共享常规采样

Opt in on both sides with `edgescope watch --share` and `"share":true`. Same executable inode, effective UID/GID, selector, camera flag and interval in the same Linux network namespace use an abstract Unix sequenced-packet socket. The socket checks peer credentials. Treat processes with the same credentials as trusted. No installed daemon. One producer plus forwarding clients, up to 16 subscriptions and 128 KiB per complete record. Shared records always contain host metadata. Cost PID identifies the producer only. For a single reader leave sharing off. A timed web selection temporarily leaves the group and returns when done. Separate detail leases cannot silently extend another diagnostic session.

终端和网页均显式开启共享。同一 Linux 网络命名空间、可执行文件、有效 UID/GID、选择器、相机开关和周期复用抽象 Unix 套接字。校验对端凭据，同凭据进程须可信。无需安装守护进程。每组一个采集器及转发客户端，最多 16 个订阅、每条 128 KiB，含完整主机信息。自报仅含采集器。单读者默认直采。网页限时详情暂离常规组，停止后回组，不为其他用户续期。

**Verified / 已验收** · Two SSH watch readers and English and Chinese Chromium pages saw one producer on RK3568. The first terminal exited after five samples. The other took 15 from that same producer throughout web I/O start and stop. No temporary process after close. On the VM, pausing one reader advanced it from sequence 2 to 17 on resume. The other received 4 through 17 consecutively.

实板两个 SSH 终端和两个中英文页面的采集 PID 一致。首个终端五条后退出，网页单开再停止 I/O，第二个终端十五条采集 PID 未变。最后关闭无残留。虚拟机暂停一个读者，恢复时从序号 2 跳到 17，另一个读者连续收到 4 至 17。

## P34a · Passive compatibility / 被动兼容入口

* `edgescope camera --basic --interval 1 --count 3` provides a passive terminal view. The default target is `entrance30.service`, override with `--unit`. The same executable may be invoked as `rkcammon` in an **isolated directory**. This project does not install that alias. For live ISP path sequences and socket queues select `devices,clients` in watch.
* P36. `edgescope watch --unit entrance30.service --camera --modules clients,tcp --duration 10` shows preview and transport separately. Select just `tcp` with a process or service target for generic Linux. `--full` never enables it. For machine-readable records omit `watch`. The optional socket diagnostics interface adds TCP_INFO fields. A missing interface leaves Send-Q available. No module installation, packet capture or automatic timing is performed.
* P36 可单开 `tcp` 或与 `clients` 组合。按服务选择才能同时覆盖监管进程和其下的录像进程。仅选监管 PID 不会自动纳入其子进程。版本和单位见[验收记录](improvement/p36-validation.md)。
* `edgescope camera --journal-stats` reads at most 100 recent lines from this boot once, returning ring FPS and detection hit percentage with separate ages. The log is never followed. 日志只作交叉核对，原始日志不进统计输出。
* `edgescope camera --journal --count 10` reads at most 200 lines of this boot for the unit using journalctl. Journal messages can contain sensitive data. The status socket supplies the live rates. Journal cadence and hits per log window differ from the producer rate.
* In P34a and P34b the two legacy paths needed an external executable. [P35](supervisor-v2.md) implements `edgescope camera --supervisor PID --count 2` as a native integer v2 stream. `--legacy` selects the passive EdgeScope panel.

上述入口提供只读相机终端，可指定服务、间隔和次数。可在独立目录用同名软链接验证，安装程序不创建系统别名。双路 ISP 序号和发送队列用 watch 的 devices,clients。日志仅取本次启动的指定服务，最多 200 行，可能含敏感信息。业务速率来自状态套接字，日志命中数与日志年龄是另一种口径。

P34a、P34b 的两个兼容入口曾经依赖旧程序。[P35](supervisor-v2.md) 已改为原生输出监管状态 v2 整数 JSON，`--legacy` 直接显示 EdgeScope 只读面板。

**P34a verified / 被动兼容通过** · The isolated entry and alias read the panel, passive fallback and v2 supervisor stream. Journal lines and the live socket agreed on zero RTSP clients. Two ISP counters advanced with no driver loss. Socket change and backpressure parsing have fixture coverage only in this round. The first active build stopped after six reports. See P34b below for the subsequent fix. The original command was retained during that test.

独立入口和临时别名实测面板、旧版只读回退及 v2 数据。日志与实时状态一致，RTSP 客户端为零。两路 ISP 计数递增，驱动丢帧为零。连接变化及背压解析本轮仅用测试数据验证。早期主动候选取得六条计时后提前停止，后续修复见下文 P34b。当时保留原命令。

[Full board comparison, active stop and evidence limits / 实板对照、停止记录和证据边界](observer-board.md)

The first two-sample alias check gave 14.47 Hz over one short interval. A twelve-sample follow-up ended at 30.01 fps and 15.01 Hz. The throughput gates apply to the comparison windows, not single refreshes.

别名首次两条数据只覆盖一个短间隔，显示 14.47 Hz。随后连续十二条末窗为 30.01 fps、15.01 Hz。吞吐判据用于整段对照，单次刷新会有量化波动。

## P34b · Guarded timing / 主动计时保护

[Idle validation, failure reconstruction and measured overhead / 空闲验收、误停复现与扰动量化](active-validation.md)

The corrected resolver accepts a direct scanner child while retaining the unique worker and image checks. Two isolated 11 s requests completed with 314 matched calls and no reported loss. Manual timing has a cost. The helper used 8.59% of a core in matched intervals. Default collection stays passive. The installed P28 and SSH fallback were left in place.

新逻辑允许监管进程的直接巡检子进程同时存在，仍校验唯一推理进程和可执行文件。两次 11 秒隔离计时均完成，共配对 314 次，无上报追踪丢失。匹配窗口内助手占单核 8.59%，只按需启用。默认保持被动采集，正式 P28 与 SSH 排障命令均未替换。

## P35 · Native v2 output / 原生 v2 输出

[Protocol, examples and paired board results / 接口、用例与实板配对结果](supervisor-v2.md)

The supervisor stream pins its initial instance and exits on replacement. It reads the publisher directly without tracing. The default dashboard still negotiates the latest available schema.

监管状态流绑定初始实例，实例变化后退出。采集器直读发布端，不挂探针。默认网页仍协商最新可用版本。
