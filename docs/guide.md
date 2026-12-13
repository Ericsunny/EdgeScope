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

Use `"camera":"native"` with the supervisor PID or unit for v2 on a compatible LP64 host. The agent must share the supervisor UID and be allowed to read the local socket and process metadata. It verifies the sender, instance, message sizes and monotonic times. A stale or incompatible camera should leave the host stream available. Optional v1 preview and writer details require permission to read their metadata. Keep the old profile under a different ID for comparison.

Accelerator timing is a separate, privileged option. Only for an approved test worker, add `"timing":{"binary":"/opt/example/bin/edgescope-timing","pid":1234}`. Verify the PID before starting a session. Profiles using this option are labelled on-demand tracing. Click Sample for 60 s to start, Stop now to cancel. Pausing the view does not stop a shared timing session. Active windows add probe columns to CSV. Check [limitations and cleanup](migration.md#p11). The normal data path uses no probes.

### Legacy input

Add `"camera":{"binary":"/opt/example/monitor-web"}` to a profile for an existing S22 monitor with --dashboard support. For an S21 monitor use `"camera":{"binary":"/opt/example/monitor","supervisor":1234}` with the actual supervisor PID. Update that PID after a restart. Both inputs must run on the same device. EdgeScope starts one additional read-only monitor per active camera profile and never sends probe control bytes.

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
