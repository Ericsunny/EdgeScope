# EdgeScope

[![Linux CI](https://github.com/Ericsunny/EdgeScope/actions/workflows/check.yml/badge.svg?branch=main)](https://github.com/Ericsunny/EdgeScope/actions/workflows/check.yml)
[![Release v0.1.0](https://img.shields.io/badge/release-v0.1.0-087f75)](https://github.com/Ericsunny/EdgeScope/releases/tag/v0.1.0)
[![MIT license](https://img.shields.io/badge/license-MIT-405773)](LICENSE)
· [简体中文](README.zh-CN.md) · [Operator guide](docs/guide.md)

**Diagnose Linux process and camera latency over SSH.** EdgeScope runs a small C++17 collector on demand, streams samples to a local dashboard and compares saved runs against regression limits. The target needs no resident EdgeScope service, Node.js runtime or extra listening port.

![EdgeScope offline analysis loads two CSV files and flags a 12.5% increase in P95 result age](docs/demo.gif)

*Offline demo with synthetic [A](examples/a.csv) and [B](examples/b.csv) snapshots. P95 result age rises from 40 to 45 ms, exceeding the 5% limit.*

## Quick start

### Compare two runs without a device

Use **Node.js 22+** on your workstation. The gateway and CLI use built-in modules only. The commands below use a Linux shell with curl, tar and sha256sum. You can also download the [release files](https://github.com/Ericsunny/EdgeScope/releases/tag/v0.1.0) manually.

```sh
set -e
base=https://github.com/Ericsunny/EdgeScope/releases/download/v0.1.0
pkg=edgescope-workstation-0.1.0
curl -fLO "$base/$pkg.tar.gz"
curl -fLO "$base/SHA256SUMS"
grep -F "  $pkg.tar.gz" SHA256SUMS | sha256sum -c -
tar -xzf "$pkg.tar.gz"
cd "$pkg"
node tools/report.mjs examples/a.csv examples/b.csv > report.json
node web/server.mjs --config web/config.example.json
```

Open [Offline analysis](http://127.0.0.1:18369/analysis.html?lang=en) directly. Load `examples/a.csv` as A and `examples/b.csv` as B. Choose **Result age** and **P95**, leave the allowed regression at **5%** and set the minimum samples per group to **3**. The page processes files in the browser without contacting a device. Press Ctrl+C to stop the gateway.

For a single evrec recording, use [Perfetto frame diagnostics](docs/frames.md) in the source checkout. Pair the main and side CSVs in the offline page or run `node tools/frames.mjs --help`. Follow a result back to its source and inspect concurrent buffer holds. The [synthetic example](examples/frame-pair/) needs no device.

To use the same A/B rule in CI, run this from the extracted workstation directory in a fresh shell.

```sh
node tools/report.mjs examples/a.csv examples/b.csv --rule age_ms:p95:lower:5:3
```

Expect JSON with `"verdict": "fail"` and **exit code 1**. Three samples per group demonstrate the rule. For real comparisons, match the hardware, workload and sampling interval. Percentiles describe snapshots and can include repeated observations of one frame.

### Sample a Linux target

On the target, start in a fresh directory. The following installs or upgrades three binaries under `$HOME/.local/edgescope/bin`. Choose an unused prefix for a separate installation.

```sh
set -e
case "$(uname -m)" in
  x86_64) arch=x86_64 ;;
  aarch64|arm64) arch=arm64 ;;
  *) echo "Build from source for this architecture" >&2; exit 1 ;;
esac
base=https://github.com/Ericsunny/EdgeScope/releases/download/v0.1.0
pkg=edgescope-agent-0.1.0-linux-$arch
curl -fLO "$base/$pkg.tar.gz"
curl -fLO "$base/SHA256SUMS"
grep -F "  $pkg.tar.gz" SHA256SUMS | sha256sum -c -
tar -xzf "$pkg.tar.gz"
PREFIX="$HOME/.local/edgescope" sh "$pkg/scripts/install.sh"
"$HOME/.local/edgescope/bin/edgescope" --version
"$HOME/.local/edgescope/bin/edgescope" --count 3
```

Expect `edgescope 0.1.0` and three newline-delimited JSON samples at one-second intervals. The first establishes a baseline for rates. Add `--pid 1234` with your process ID to collect process counters.

### Stream live data over SSH

1. On the workstation, verify the host key and check that `ssh -o BatchMode=yes my-board true` works with your SSH alias. The remote host needs `nice`.
2. Copy [web/config.example.json](web/config.example.json) to `devices.json`. Keep one device, set `ssh` to your alias and `binary` to the absolute path printed by the installer. Remove `target` for system metrics or set it to your service.
3. Run `node web/server.mjs --config devices.json` and open the [live dashboard](http://127.0.0.1:18369/?lang=en). Keep the gateway on loopback. It has no multi-user authentication.

## What to investigate

| Question | Evidence | Guide |
| --- | --- | --- |
| Was a thread running or waiting for CPU? | Compare runtime with runnable wait. Use a bounded scheduler trace for switch events. | [Diagnostics](docs/diagnostics.md) |
| Is memory growing under load? | Track RSS, faults, file descriptors and available DMA-BUF counters. | [Process resources](docs/resources.md) |
| Where did camera latency increase? | Compare result age, queue depth and writer pressure with a compatible camera status source. | [Field scenarios](docs/scenarios.md) |
| Did a change regress a workload? | Export dashboard CSV files and compare distributions with a JSON report. | [Metrics](docs/metrics.md) |

## Data flow and limits

The collector reads procfs and sysfs and writes `edgescope/1` NDJSON to stdout. The gateway reads it locally or over SSH and sends server-sent events to the browser. Tabs share a collector per profile. Closing the last tab releases it after a two-second grace period.

- **Coverage.** Release smoke tests ran on x86_64 and arm64 Linux. Prior board validation covers RK3568. RK3588 is unverified. Missing counters appear as `null`. GPU utilization is opt-in with `--gpu-busy` because some drivers block on reads.
- **Active diagnostics.** Use only with authorization. `edgescope-trace` needs perf access. `edgescope-timing` needs tracefs and target symbols. See [timing safeguards](docs/active-validation.md).
- **Compatibility.** Match the gateway and agent release. See [schemas and platforms](docs/compatibility.md) and the [changelog](CHANGELOG.md).

## Guides and validation

- [Setup, cross-compilation and removal](docs/guide.md) · [Terminal monitoring](docs/terminal.md) · [Lightweight sampling](docs/lightweight.md) · [Measured overhead](docs/validation.md)
- [Camera profile](web/camera.example.json) · [Supervisor protocol](docs/supervisor-v2.md) · [Storage alerts](docs/storage-alerts.md) · [Board migration](docs/migration.md)
- [Board and kernel guide (中文)](docs/board-kernel.zh-CN.md) · [Field diagnosis](docs/improvement/p38-stable.md) · [Event and preview latency](docs/improvement/p38-event-preview.md) · [Deployment and rollback](docs/improvement/p38-release.md)

## Build and contribute

From a source checkout on Linux with Make, a C++17 compiler and Node.js 22+, run the native suite before the JavaScript tests.

```sh
make -j2 test
node --test web/test.mjs tests/*.test.mjs
```

For a local dashboard, run `node web/server.mjs` after building. For bug reports, include the version, kernel, architecture, command and a minimal sanitized sample. For pull requests, include a regression test and list any hardware checks you performed.

## License

[MIT](LICENSE)
