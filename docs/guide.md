# EdgeScope operator guide

[English overview](../README.md) · [简体中文](../README.zh-CN.md)

## Prepare the collector

Build on Linux with `make -j2`. For cross-compilation set `CXX` to your target C++17 compiler and set `BUILD` to a different directory, for example `make BUILD=arm CXX=aarch64-linux-gnu-g++`. Check the CPU architecture, dynamic loader and C++ runtime on the target.

Copy only the required executable to a private directory on the device. Compare the local and remote SHA-256 digests before making it executable. Run `./edgescope --count 2` to verify two JSON lines. The collector reads accessible kernel counters. It does not open video devices, load a module, start tracing or change permissions. Use an existing authorized SSH account and a verified host key.

## View remote data

1. On a Windows, Linux or macOS workstation, install Node.js 22+ and OpenSSH. Make sure your SSH alias works without interactive prompts.
2. Copy [the example](../web/config.example.json) to `local/devices.json` in the repository root. Replace SSH aliases and absolute binary paths, then remove any unused entries. The gateway validates remote arguments. The target needs the nice utility.
3. Start `node web/server.mjs --config local/devices.json`. Open [the dashboard](http://127.0.0.1:18369/?lang=en). Use Ctrl+C to stop the gateway. It listens on loopback and has no multi-user authentication. Keep it on a trusted workstation.

Each profile has a unique short id, a label and optionally labelEn. Set ssh for a remote device or local to true for local Linux. The target object accepts just one of pid, tid, name or unit. Name matches the kernel comm exactly. Units cover direct members of system.slice only. Each sample lists up to 32 processes and 256 threads in total. A missing process does not stop host monitoring.

A profile shares one collector among up to eight streams. Pausing freezes the current tab while collection continues. Closing the final tab starts a two-second grace period. A missing first sample after 10 seconds or subsequent silence for 5 seconds starts retries with backoff. A new session starts a new rate baseline. Time series show gaps across sessions.

## Optional camera adapter

Use `"camera":"native"` with the supervisor PID or unit for v4 with v3 and v2 fallback on a compatible LP64 host. The agent must share the supervisor UID and be allowed to read the local socket and process metadata. It verifies the sender, instance, message sizes and monotonic times. A stale or incompatible camera should leave the host stream available. Optional v1 preview and writer details require permission to read their metadata. Keep the old profile under a different ID for comparison.

For the tested camera topology, copy [camera.example.json](../web/camera.example.json) to `local/devices.json`, change the SSH alias, both binary paths and the unit name, then restart the gateway. This example enables both optional features below. Omit either one if it is unnecessary. [中文接入说明](../web/README.md#可选相机数据源)

### Accelerator timing

Camera worker timing requires an empty client list. With P34b, allow `clients` in `modules`, select it alone and let the baseline fill before starting timing. Keep the detail period long enough for setup and recovery. Expiry cancels timing. Alternatively set `"cameraDetail": true` alongside `timing` as in the example, without a module allowlist. For routine monitoring omit both fields. Older agents without the `cameraDetail` switch already supply detail. [P34b board check and cost](active-validation.md)

The `timing` object enables a manual control. A session adds a short-lived timing process and SSH connection. Tracing requires tracefs access and compatible symbols. The gateway never elevates privileges. [Probe scope and cleanup](migration.md#p11)

| Selector inside timing | Behavior |
| --- | --- |
| `"worker":"camera"` | Requires native camera input and a systemd unit. Each start locates a unique supervisor, recorder and inference worker in that unit. The recorder and worker executable must match. |
| `"pid":1234` | Targets an explicitly selected task. Recheck the PID after every restart. This mode bypasses the camera readiness checks. |

Select exactly one. The web gateway checks the automatic mode against a recent, healthy snapshot with valid result age, pre-roll ready, no active recording and no RTSP clients. Both the summary and the client list must confirm zero connections. A SETUP connection alone blocks timing. When these conditions disappear, the camera generation changes or selected error counters increase, the gateway closes the session on the next sample. Disconnects never restart timing automatically.

Select **Start timing** for the configured duration or **Stop now** to end the shared session. Pausing one view keeps timing active. Closing the last tab stops timing immediately. With a camera profile, CSV exports have 25 columns, or 36 when the window includes timing data. Avoid concurrent probes. Use `edgescope camera --basic` for a passive terminal check.

On an authorized test system, first use `build/edgescope-timing --check-camera example.service --seconds 15` to check the process chain, symbols and idle state without attaching. For a short active check use `build/edgescope-timing --camera-unit example.service --seconds 5`. This helper monitors the camera independently. Setup counts towards its budget. A camera stop can report a condition such as `supervisor-ambiguous` or `changed-stale`. Fixed `--pid` mode skips camera protection. Verify cleanup after any interruption.

### S22 bookmarks and rollback

The optional top-level `"redirectS22":true` listens on `127.0.0.1:18368`. Stop the old local web gateway first. Only GET and HEAD requests for the home page, optionally with `?lang=en` or `?lang=zh-CN`, redirect to port 18369. The redirect never forwards streams, commands or external destinations. If 18368 is occupied, the new gateway logs a warning and continues on 18369.

For rollback, stop EdgeScope on the workstation, restart the previous local web gateway and check live updates. Keep the old binary and configuration available. This procedure leaves the camera recorder running. [Board results](migration.md#board-handoff)

### Legacy input

For existing S21 v2 consumers, P35 accepts `"camera":{"binary":"/opt/example/edgescope","supervisor":1234}`. Use the absolute collector path and the current supervisor PID. Refresh it after a restart. The gateway starts an extra read-only stream on the same device using `--supervisor`. [Native v2 contract and test](supervisor-v2.md). Prefer `"camera":"native"` with a unit for a single collector and current storage data.

An existing S22 source can still use `"camera":{"binary":"/opt/example/monitor-web"}`. This separate profile requires the external S22 `--dashboard` protocol. The gateway never sends probe control bytes to that source.

Completed frames and accepted results use application counters over 0.4 to 5.5 seconds. Age uses the source, ready and acceptance timestamps of the same result. Invalid or stale readings are hidden. A reading older than 2 seconds is stale. Storage data expires after 20 seconds. The network summary excludes loopback and can count virtual interfaces twice. The disk summary is available for a single whole disk only. Inspect individual devices on the hardware page.

## Analyze measurements

- Export a 1, 5 or 15 minute window from the dashboard. Gateway time is UTC in the CSV. Use device monotonic time only within a session. Empty cells stay missing, including rates before a second observation.
- To trace your own test task, specify one PID or TID and a 100–60000 ms duration. Up to 64 initial threads are included. Later threads and child processes are excluded. Write to a fast local destination. A blocked consumer can delay exit. If kernel policy denies perf access, use an authorized test environment.
- The analysis page accepts at most 16 MiB and 100000 data records per file. A missing trace footer or reported loss invalidates the trace. Intervals only pair consecutive, opposite switch events for the same thread lifetime. An off-CPU interval can contain runnable delay and blocking. The trace cannot attribute the cause by itself.
- Compare the same workload and hardware. The report includes valid and missing counts, mean, nearest-rank P50/P95/P99, maximum, B minus A and change relative to the absolute baseline. Use the optional CLI rule `metric:stat:direction:limit:min` where direction is lower or higher, limit is percent regression and min is required per group. Exit codes are 0 for success, 1 for regression, 2 for invalid input and 3 for insufficient samples or a zero baseline. The controls on the page start with example thresholds.

The Chinese and English interfaces use identical telemetry, CSV headers and report fields. Language changes do not alter target configuration or the active monitoring session.

## Install into a private directory

After a successful build, choose a new directory owned by your account. For example, `make install PREFIX="$HOME/.local/edgescope"` places all three executables in its bin subdirectory. Use `"$HOME/.local/edgescope/bin/edgescope" --count 2` to verify the collector. The dashboard looks in build/edgescope by default. Point the local profile's binary field at the installed absolute path if you use a different location.

For a staging tree, run `make install DESTDIR="$PWD/stage" PREFIX=/usr/local`. When packaging a cross-build, add the same BUILD and CXX arguments used to build it. Do not run an ARM program on an x86 host.

Keep the original build products. To remove the personal installation use `make uninstall PREFIX="$HOME/.local/edgescope"` with the same build directory. All three installed files must match the original builds before removal. The Makefile refuses to replace existing files and does not remove directories. It installs no services or kernel changes. The workstation gateway runs directly from the source tree.

For troubleshooting, verify that both computers have the expected binary digest and that the configured path survived reboot. An SSH error does not require restarting the monitored workload. [Validation and overhead](validation.md)

## Reproduce an incident

Load `examples/frames.csv` as A in Offline analysis and jump to the next incident at 40 ms. Try `examples/a.csv` and `examples/b.csv` with at least three observations per side. Add the age P95 rule, then select mean main FPS with higher values preferred. The provided samples isolate an age increase at constant FPS. Rules persist only for the current file selection.

The native reader tries v4, v3 and then v2. Admission may remain unknown on older publishers. The platform adapter is selected from device tree. A false availability flag may reflect permissions or a missing observation. [Diagnostic formats, CLI usage and validation](diagnostics.md)

### Native camera detail / 原生相机详情

With P1 and later, the 1 Hz core status, pre-roll, result age and available storage evidence stay live. Descriptor inspection runs when clients, events, queued bytes, writer activity or pressure require it, and once on observed event counter changes in the same recorder instance. Idle diagnostics are null. No previous detail is copied forward. Use `--camera --camera-detail` with a unit or supervisor PID, or set `"cameraDetail": true` on a native gateway profile, for persistent detail including idle periods. This may add descriptor and TCP table work. Keep this field absent for older agents.

从 P1 开始，核心状态、预录、结果年龄和可用存储证据保持 1 Hz。仅在有客户端、事件、排队数据、写入活动或压力时遍历描述符。同一录像实例的开段、封段、失败或拒绝计数变化也触发一次检查。空闲详情为 null，不复用旧值。需要持续查看时，指定服务或监督器 PID 后使用 `--camera --camera-detail`，也可在原生网关配置中设置 `"cameraDetail": true`，代价是额外的描述符和 TCP 表访问。旧采集器省略该配置。

## Process resources / 进程资源

The camera diagnostics above are independent of the [process resource counters](resources.md). Starting at P23, a selected target gets a fresh thread total each tick and a cached numeric FD count every five seconds even when the camera is idle. CMA is system-wide. On a matching agent, add only the detail needed to a device profile with a target. Omit all three options on older devices.

上面的相机诊断与[进程资源计数](resources.md)独立。P23 开始，选定目标每拍更新线程总数，即使相机空闲也每 5 秒计数并缓存数字 FD。CMA 属于整机。目标配置按需选用下列开关，旧采集器全部省略。

| CLI | Profile / 配置 | Cost and scope / 开销与范围 |
| --- | --- | --- |
| `--fd-detail` | `"fdDetail": true` | Link classes and visible DMA objects every 5 s / 每 5 秒分类链接并统计可见 DMA 对象 |
| `--task-detail` | `"taskDetail": true` | Each tick reads selected TID status and PID io / 每拍读取所列线程状态与进程 io |
| `--pss` | `"pss": true` | One background rollup batch every 30 s in streams / 连续模式每 30 秒至多一批后台汇总 |

## Discovery and compact streams / 设备发现和紧凑传输

P2 caches device names for thermal zones, disks, devfreq and ISP nodes. Discovery runs on the first sample and again on the first sample at least five seconds after the last refresh. New devices may appear one refresh later. Measurements are read each time, so a missing reading is never filled with the previous value. Process membership, threads and recorder descriptors are not cached.

P2 只缓存温区、磁盘、devfreq 与 ISP 的节点名。首次采样时发现设备，此后间隔达到 5 秒的第一条样本重新扫描。新设备可能延迟一个刷新周期显示。每次采样仍读取实时值，读不到时不填上次数据。进程归属、线程和录像进程描述符均不缓存。

| Scope / 范围 | Limit and behaviour / 上限和行为 |
|---|---|
| [Common reader](../agent/files.hpp) / 公共读取器 | 256 KiB by default per file, oversized input discarded. Up to 4,096 non-hidden entries per directory and 256 cached names per device directory. / 默认单文件上限 256 KiB，超限整份丢弃。目录最多枚举 4,096 个非隐藏项，每个设备目录最多缓存 256 个名字。 |
| [Process target](../agent/system.cpp) / 进程目标 | Unit membership 64 KiB and 4,096 candidates. Output up to 32 processes and 256 threads. Check `linux.target.truncated`. / 服务成员表上限 64 KiB、4,096 个候选，最多输出 32 个进程、256 个线程。截断时查看该标志。 |
| [Camera](../agent/camera.cpp) / 相机 | An oversized unit cannot identify the owner. More than 512 recorder descriptors makes [detail](../agent/diagnostics.cpp) unavailable. / 成员表超限时拒绝认定相机监督器。录像进程描述符超过 512 个时详情返回未知。 |
| Device lists / 设备列表 | `linux.topology_truncated` or `rockchip.topology_truncated` appears only on clipping. / 仅在设备枚举截断时输出对应标志。 |

For P2 agents and gateways, opt in with `"compact": true` on a device profile. The resulting `--pipe --compact` session sends the full `host` in the first record and `"host_ref": 1` afterwards. The [relay](../web/relay.mjs) restores the object before forwarding a sample. A reference without a host in the same session is invalid. A reconnect starts from a full record. Normal NDJSON stays self-contained. Leave the option unset for old agents and independent line readers.

网关和采集器均为 P2 或后续版本时，可在设备配置中设置 `"compact": true`。网关启动 `--pipe --compact`，首条发送完整主机信息，后续用 `"host_ref": 1` 引用。网关转发前还原对象。当前会话没有主机信息时拒绝引用，重连后重新发送完整首条。默认 NDJSON 每行自足。旧采集器或需要独立解析每行时请省略该选项。
