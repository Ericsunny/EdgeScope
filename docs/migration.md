# Replacement gates · 替换验收

Test an independent candidate at each step. Commit and push only after the specified check passes. Production cutover is a separate decision. Keep live services, tracing policy and boot configuration unchanged. Treat hardware evidence, isolated fixtures and historical replay separately.

每步先在隔离环境验收，通过后独立提交推送。正式替换另作决定。现役录像、追踪策略和启动配置保持不变。实板、隔离样本和历史回放分别标注。

| Stage | Acceptance | 验收标准 |
| --- | --- | --- |
| P09 | Preserve integer time through 104, 105 and 365 days. Import legacy S22 data without conflating ISP and completion rates. Exercise state and alarm differences. | 验证长时间戳、旧 CSV 双帧率、事件与写入状态、异常提示。 |
| P10 | Read the v2 snapshot directly with owner, length, version and identity checks. Verify live business fields without either old command in the new collector path. | 新进程不调用旧命令，直读 v2，拒绝错包，实板复核业务数据。 |
| P11 | Opt in to bounded accelerator timing. Validate pairing, explicit stop, timeout, lost connection and target exit on isolated tasks. Report unavailable hardware honestly. | 独立任务验证分段计时与四条清理路径。实板 RKNN、RGA 等价性另列。 |
| P12 | Display per-client RTSP backlog and writer phases, queue latency, rates and observer availability. Verify nonzero fixtures, identity changes and unsupported inputs. | 验证逐客户端、写盘诊断、非零积压样本、代次切换与降级。 |
| P13 | Clean builds, staged installation and rollback, comparative full-path measurements, fault checks, bilingual UI and a go/no-go decision. | 干净构建、隔离安装回退、完整链路对照、异常与双语验证，最后判定能否替换。 |

A successful engineering stage is insufficient by itself to retire old tools. A removal decision also requires target-hardware parity for the relevant operational scenarios.

阶段功能验收和下线决策分开。旧组件下线还需要在对应的实际运行场景验证等价性。

## P09

Windows tests passed, including synthetic 104, 105 and 365 day snapshots with a 1 ns handoff. Replayed 19 legacy S22 rows. Of 18 valid pairs, median completion was 30 fps and median main ISP rate was 29.9213 fps. The missing baseline stayed empty. All 36 fields agreed on each of four recorded idle snapshots. Status now distinguishes event activity and writer busy, with volume, generation, non-age rejection counts and warnings.

Windows 测试通过，合成 104、105、365 天样本保留 1 ns 交接时间。回放 S22 历史 19 行，18 对有效点的处理帧率中位数 30、主路采集帧率中位数 29.9213，首点留空。4 份空闲快照每份 36 个字段复核一致。界面区分事件活动和写入忙，补齐存储状态、代次、其他匹配拒绝及异常提示。

## P10

The Linux agent reads local v2 packets via SOCK_SEQPACKET. GCC 9.4 VM tests rejected incorrect peers, truncated and oversized messages, incompatible versions and instance changes. Replaced supervisor fixtures were rediscovered. AArch64 GCC 9.3 build passed. On RK3568, five matching serials had zero differences across the selected supervisor, progress and timing fields. Two simulated subscribers shared one native feed without a legacy reader. The original command was used only as a separate reference.

通过同机 SOCK_SEQPACKET 直读 v2。VM 测试拒绝错误对端、短包、超长包、版本及实例错配，模拟服务更换后重新发现。交叉构建成功。RK3568 上独立参考命令与新采集器的五组相同序号，核对监督器、进度与时效字段无差异。双订阅共享一条原生流，原命令只作独立对照。
