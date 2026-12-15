# EdgeScope

[Board and kernel implementation guide (Chinese)](docs/board-kernel.zh-CN.md)

English · [简体中文](README.zh-CN.md) · [Build and test results](https://github.com/Ericsunny/EdgeScope/actions)

EdgeScope monitors Linux processes and Rockchip devices. Use the C++17 collector on its own, or stream samples over SSH to a dashboard on your workstation. A separate scheduler tracer and an offline comparison tool help investigate latency.

**[Diagnostic examples and acceptance criteria · P14–P22](docs/diagnostics.md)** · Inspect late frames, trigger bounded captures, measure thread cycles, inspect mutex holds, compare application events and evaluate labeled deliveries. Use `--bsp` for passive device inventory. Multiple regression limits can be checked together. Each example describes its inputs and evidence limits.

[Field investigations · Person events, slow readers and identical-input comparisons](docs/scenarios.md)

[Camera storage alerts and compatibility](docs/storage-alerts.md) · [Lightweight sampling and board gates](docs/lightweight.md)

[P23–P28 · Process resources, DMA-BUF, growth hints and board overhead](docs/resources.md)

[P29–P34 · SSH watch, observer costs and compatibility](docs/terminal.md) · [P34b · Guarded timing and measured thread impact](docs/active-validation.md)

[P35 rollout](docs/improvement/p35-deployment.md) · [Camera tool comparison](docs/improvement/rkcammon.md) · [P36 deployment](docs/improvement/p36-deployment.md) · [P38 stable release and field diagnosis](docs/improvement/p38-stable.md) · [P38 feature freeze, event delivery and preview latency](docs/improvement/p38-event-preview.md) · [P37/P38 release and rollback](docs/improvement/p38-release.md) · [P37 bounded capture](docs/improvement/p37-validation.md) · [P38 byte-to-frame analysis](docs/improvement/p38-validation.md) · [P36–P38 network diagnostics plan](docs/improvement/network-plan.md) (Chinese)

GPU clock reporting stays enabled. GPU utilisation is optional because some drivers block for about 100 ms per read. Use `--gpu-busy` or set `"gpuBusy": true` in the gateway profile with a P0 or newer agent. Missing utilisation is reported as null.

The default now reads aggregate CPU, process counters, thermal sensors, NPU and camera health. Use `--full` to restore P28 per-core, device, thread and adaptive camera detail. Use `--camera-detail` for recorder descriptors even at idle. Matching endpoints support `"compact": true`. See the [sampling guide](docs/guide.md#discovery-and-compact-streams--设备发现和紧凑传输).

![EdgeScope monitoring network traffic on a Linux virtual machine](docs/linux-en.png)

## Quick start

On a Linux machine with a C++17 compiler and Make, run these commands in the repository root.

```sh
make
./build/edgescope --count 3
node web/server.mjs
```

The first command builds the tools. The second prints three JSON records at 1 Hz. The first record establishes a baseline for rates. The third starts the optional dashboard with the local collector. Open the [English dashboard](http://127.0.0.1:18369/?lang=en) or the [Chinese dashboard](http://127.0.0.1:18369/?lang=zh-CN). Use the language switch to change the browser preference.

The gateway uses Node.js 22 or newer and built-in modules only. No Node runtime, camera software, vendor SDK or listening port is required on a remote target. See the [English setup guide](docs/guide.md) for cross-compilation, SSH, monitoring and analysis.

## What you can measure

| Layer | Measurements | Boundary |
| --- | --- | --- |
| Linux | CPU by core, clock speed, memory, temperatures, network and disk rates | Missing counters stay empty. System CPU uses all cores as the denominator. |
| Processes | CPU, resident memory, faults, per-thread runtime and runnable wait | One logical core is 100% for a process. Runnable wait excludes I/O blocking. |
| Rockchip | NPU utilization, GPU load, memory and codec clocks, ISP output rates and driver losses | Availability depends on the kernel and permissions. A clock rate cannot establish utilization. |
| Optional camera source | Accepted results, age breakdown, queue depth, pre-roll, RTSP and errors | Use the native local v4/v3/v2 reader or an optional external monitor. |
| Scheduler | Per-thread switch events and complete on-CPU and off-CPU intervals | Explicit opt-in with a duration. Requires kernel perf access. |

Select one target with `--pid 1234`, `--tid 1235`, `--name sleep` or `--unit example.service`. Without a selector the collector only reads system and hardware metrics. The default interval is one second. `--interval-ms` accepts 250 to 60000. Press Ctrl+C to stop.

## Investigate a delay

1. Open the dashboard and select a process. Compare actual CPU time with runnable wait.
2. On an authorized test machine, run `build/edgescope-trace --pid 1234 --trace-ms 500 > switches.ndjson` with your own test PID. The tracer subscribes to existing threads for half a second and releases its per-task descriptors on exit.
3. Open [offline analysis](http://127.0.0.1:18369/analysis.html?lang=en) to inspect the trace or compare two dashboard CSV files. The analysis page reads files in your browser and never starts a collector.

For a reproducible CLI example, run `node tools/report.mjs examples/a.csv examples/b.csv`. Add `--rule age_ms:p95:lower:5:3` to test a regression threshold. These synthetic samples deliberately raise P95 from 40 to 45 ms, so this rule returns exit code 1. Sample percentiles describe the exported snapshots, not all frames processed by an application.

## Architecture and validation

The agent reads procfs and sysfs, then emits newline-delimited JSON. The workstation gateway shares a collector across tabs, keeps up to 15 minutes of summary data in memory and delivers server-sent events to the browser. Closing the last tab releases that profile after a two-second grace period. Optional adapters have independent failure handling.

Run `make test` on Linux, then `node --test web/test.mjs tests/*.test.mjs` to exercise the gateway, adapters, trace handling and comparison rules. Perf access may be unavailable in CI. The live scheduler checks ran separately on a Linux VM.

Tested on x86_64 Linux and an RK3568 target. Multi-core NPU data has parser coverage only. No RK3588 hardware result is claimed. See the [measurement guide](docs/guide.md) and detailed Chinese records for [P01–P04](docs/acceptance.md), [P05–P08](docs/next.md), [metrics](docs/metrics.md) and [verification](docs/worklog.md).

## Installation and overhead

Use `make install PREFIX="$HOME/.local/edgescope"` to stage the three native tools in a new private directory. The gateway runs from the source tree. See the [installation and removal instructions](docs/guide.md#install-into-a-private-directory) and [measured collector overhead](docs/validation.md).

## Native camera monitoring

EdgeScope replaced the S22 web dashboard on the tested RK3568 camera. Two browser tabs shared one native SSH collector. Use `edgescope camera` over SSH. P35 implements [S21 supervisor v2 JSON](docs/supervisor-v2.md) directly with `edgescope camera --supervisor PID --count 3`. No separate monitor is required. The [board acceptance report](docs/migration.md#board-handoff) covers timing, backlog, writer pressure, recovery and the limits of the test.

1. Check the camera's local v4/v3/v2 status interface with `build/edgescope --unit example.service --camera --count 3`. Use the actual supervisor unit or select its PID. The reader must share the publisher's UID. It checks the peer and message layout. System monitoring continues if camera data is unavailable.
2. Adapt the [camera profile](web/camera.example.json) using the [setup guide](docs/guide.md#optional-camera-adapter). Ordinary monitoring needs only the collector. Remove `timing` for passive monitoring and omit `redirectS22` to leave port 18368 unused.
3. If timing is enabled, `"worker":"camera"` finds the current inference worker at each request. The gateway checks camera health, pre-roll, event activity and preview connections. Start timing only when authorized. Avoid simultaneous tracing from the terminal. The [operator guide](docs/guide.md#accelerator-timing) also covers fixed PIDs.

The optional v1 diagnostics show per-client TCP Send-Q and ring backlog separately, plus writer queue age, throughput, capacity and kernel reclaim when available. The reader does not open media payloads. The analyzer imports legacy S22 CSV, keeping `completed_fps` for processing and `main_fps` for the ISP. Missing timestamps and session IDs stay empty.

In the earlier [P13 cost comparison](docs/migration.md#p13), the collector and sshd together used about 1.11% of one core with native input and 0.40% with S22. Those short windows predate the active timing fix. See [per-window timing results](docs/rk3568-timing.csv) for the later board test.
