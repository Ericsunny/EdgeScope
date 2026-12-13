# EdgeScope

English · [简体中文](README.zh-CN.md) · [Build and test results](https://github.com/Ericsunny/EdgeScope/actions)

EdgeScope monitors Linux processes and Rockchip devices. Use the C++17 collector on its own, or stream samples over SSH to a dashboard on your workstation. A separate scheduler tracer and an offline comparison tool help investigate latency.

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
| Optional camera source | Accepted results, age breakdown, queue depth, pre-roll, RTSP and errors | Use the native local v2 reader or an optional external monitor. |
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

## Migration checks

See [P09–P13 acceptance and results](docs/migration.md). Both language editions use identical wire fields and measurement rules.

The offline analyzer also accepts legacy S22 CSV. It maps completed_fps to processing and preserves main_fps as the ISP rate. It never invents missing timestamps or session identifiers.

### Native camera input

With a compatible Linux camera supervisor, set `"camera":"native"` and `"target":{"unit":"example.service"}` in a device profile. Or run `build/edgescope --unit example.service --camera --count 3` on the device. Use the actual service name. A supervisor PID can replace the unit. The selected account must match the local publisher. The collector checks the peer and v2 layout, and keeps sampling the host when camera data is unavailable. This path needs only one SSH stream. Legacy profiles remain supported.

### Optional accelerator timing

Only on an approved test target, run `build/edgescope-timing --pid 1234 --seconds 10` with the actual worker PID. For browser controls add `"timing":{"binary":"/opt/example/bin/edgescope-timing","pid":1234}` to that profile. Omit the field to disable controls. Refresh the configured PID after a worker restart. Requires tracefs access and compatible symbols. The gateway never elevates privileges. See [limits and validation](docs/migration.md#p11).

### Per-client and writer detail

Native camera input can read optional v1 preview and writer summaries. Match each client FD to a TCP socket to inspect Send-Q separately from the ring backlog. Queue age, rates, limits and kernel reclaim statistics are shown when supported. Missing or changing sources remain unavailable. No media content is read. See [P12](docs/migration.md#p12).

### Replacement decision

The native input is suitable for routine web monitoring of the tested camera. Keep existing SSH and specialist tools available. The native collector plus sshd used about 1.11% of one core compared with 0.40% for S22 in short, read-only runs. [Measurements, rollback and remaining checks](docs/migration.md#p13).
