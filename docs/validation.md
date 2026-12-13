# Verification and overhead

Measured on 2026-12-13. [English guide](guide.md) · [中文过程记录](worklog.md) · [Linux CI](https://github.com/Ericsunny/EdgeScope/actions)

## Native collector

| Target | Selector | Window | CPU ticks | CPU, one core | Peak RSS |
| --- | --- | ---: | ---: | ---: | ---: |
| RK3568, Linux 4.19.232, active camera service | unit | 30.01 s | 32 | 1.07% | 2932 KiB |
| RK3568, existing RKNN worker | pid | 30.02 s | 25 | 0.83% | 2940 KiB |
| x86_64 VM, Linux 5.4, two-thread CPU fixture | pid | 30.01 s | 1 | 0.03% | 3764 KiB |

Each run collected 33 samples at 1 Hz with nice 10. Measurements cover only the native collector. No dynamic tracing was active. Board output went to /dev/null. VM output went to a private sample file. The board and VM are different systems. A single tick on the VM is near the measurement resolution.

CPU percentage is 100 × change in (utime + stime) / CLK_TCK / elapsed time. Read process fields 14 and 15 from /proc/PID/stat, verify that start time stayed the same and measure elapsed time with /proc/uptime. Both kernels reported 100 ticks per second. Peak memory comes from VmHWM in /proc/PID/status. All three observations met the reference limits of 2% of one core and 10 MiB. SSH, the optional camera monitor, the browser and the gateway are excluded. No long-run or end-to-end overhead claim is implied.

One status observation caught the collector in D while sampling the service. It exited normally after its requested sample count. Two snapshots cannot determine the duration or cause of that wait. Independent service counters advanced by 30203 completions and 15102 accepted results in approximately 1007 seconds. Restarts, sequence gaps, stale results, encoding failures and buffer return failures remained zero. That interval includes idle periods. This was a coexistence check, not a controlled workload comparison.

The existing RKNN worker was selected by PID and had the runtime library mapped. A separate standalone inference benchmark would compete with the active service. Standalone RKNN, real RK3588 hardware and sustained stress remain untested.

## Reproduction

1. Run `make -j2 test CXXFLAGS="-O2 -Werror"` on a Linux host. The tests include an activity fixture, built separately from the product. `build/activity --benchmark` prints its PID and runs two CPU and sleep loops for 36 seconds.
2. In another terminal, immediately run `nice -n 10 build/edgescope --pid 1234 --count 33 > cpu.ndjson` using the printed PID. Select the collector's own PID for the overhead calculation. Do not use the target process's CPU time in the numerator.
3. Verify that records belong to the requested target. Check that the collector stops and that the original service invocation is unchanged if you monitor an existing workload.

## Other checks

- GCC 9.4 built and tested the native programs on Linux x86_64. GCC 9.3 cross-built AArch64. The ARM collector digest matched the executable tested on RK3568. The tracer ran only in the VM.
- A 500 ms trace recorded 128 switches for two threads. Per-thread pairing produced 64 on-CPU and 62 off-CPU intervals. Time limits, SIGINT, target exit and denied permissions were exercised. Global probe definitions and tracefs instances did not change.
- Four live S22 snapshots agreed with the existing decoder on 36 business fields each. Seven combined S21 and S22 ages were recomputed from timestamps.
- Two windows of the same running build had 26 age samples each. P95 was 67.23 and 64.61 ms. CLI and browser JSON reports agreed. This difference is ordinary run-to-run variation and does not establish a performance improvement.
- The browser tests covered live system and camera pages, disconnected camera input handling in the relay, persisted language selection, offline file comparison, invalid input and layout widths from 320 to 1440 pixels.
- A private staging directory verified installation, execution and removal. Duplicate installation failed. Changing one installed executable made removal fail before either file was deleted.

## 2026-12-13 · Collector design review

[RK3568 sampling costs and design recommendations / 实板采样成本与设计建议](overhead-review.md) · [Trial data / 分轮数据](overhead-review.csv). Tests separate CPU consumption from blocking time and distinguish the deployed P13 gateway from the isolated S26 collector.

## 2026-12-13 · Lightweight sampling / 轻量化采集

[Acceptance plan and results / 验收计划与结果](lightweight.md) · [Per-leg data / 分轮数据](lightweight.csv). Four independent A/B/B/A comparisons cover S26 to P0, P0 to P1, P1 to P2 and S26 to P2 on RK3568. 四组独立对照均使用隔离程序和空闲相机，测量采集进程的开销及快照获取时间。
