# Changelog

All notable changes to EdgeScope are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/). Before 1.0.0, minor releases may
contain breaking changes; each such change is called out explicitly.

## [Unreleased]

## [0.1.0] - TBD

First public release. EdgeScope is an SSH-native, zero-resident observability
tool for Linux and Rockchip devices: a small C++17 collector on the target
emits NDJSON samples, and a Node.js gateway on the workstation pulls them
over SSH and serves a browser dashboard.

### Added

- Collector (`edgescope`) reading procfs/sysfs and emitting NDJSON
  (`edgescope/1`): process and hardware metrics, Rockchip NPU/ISP indicators,
  DMA-BUF and CMA accounting. Metrics that cannot be read reliably are
  reported as `null`, never fabricated.
- Opt-in, bounded diagnostics: `edgescope-trace` (scheduler/PMU tracing) and
  `edgescope-timing` (active timing diagnosis), both requiring explicit
  duration/authorization.
- Workstation gateway (Node.js 22+, built-in modules only) with SSE dashboard;
  multiple tabs share one collector, released after the last tab closes.
- Offline comparison tool (`tools/report.mjs`) with regression rules that
  return a non-zero exit code when a metric regresses beyond its threshold.
- MIT license and `VERSION` file as the single version source; all three
  binaries and the gateway support `--version` (injected from `VERSION` at
  build time). The local collector path can be set with
  `EDGESCOPE_AGENT_PATH`, falling back to the in-tree build and then a
  packaged `bin/edgescope`.

### Known limitations

- Verified on x86_64 and RK3568 only; RK3588 and other SoCs are not claimed.
- `edgescope-trace` needs perf access and `edgescope-timing` needs tracefs
  access and target symbols; permission failures are reported, not hidden.
- The gateway binds loopback only and has no multi-user authentication; do
  not expose it beyond the workstation.

[Unreleased]: https://github.com/Ericsunny/EdgeScope/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/Ericsunny/EdgeScope/releases/tag/v0.1.0
