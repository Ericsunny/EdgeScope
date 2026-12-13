# S26 · Storage alerts / 存储告警

## Scope / 范围

Use the native camera profile with the supervisor PID or unit and the same UID. The agent reads one local snapshot per sample. It needs no access to recordings or recovery commands. The dashboard and CSV expose current observations. Nothing sends notifications externally or starts repairs.

选择原生相机配置，以监督器 PID 或服务单元定位同 UID 的发布进程。每次采样读取一份本机快照。采集器无须打开录像文件或执行恢复命令。网页和 CSV 显示当前观测，不外发消息、不触发修复。

**The scan covers managed archives.** An independent legacy directory needs its own offline assessment. Healthy capture and zero pending jobs cannot establish file integrity. The periodic check validates receipt structure, metadata and sizes. Offline hashes and packet checks are still needed for same-size corruption.

**巡检覆盖受管归档。** 独立的旧库需要离线检查。采流正常、待交付数为零都不能证明历史录像无损。周期检查核对回执结构、元数据和大小，同长度篡改仍需离线摘要和包表核验。

## Contract / 接口

- v4 uses a separate 616-byte endpoint. It retains the v3 recorder frame and adds five 64-bit fields after the 576-byte prefix. The agent checks peer credentials, owner, instance, length and monotonic timestamps. It tries v3 (576) and v2 (480) only when the newer endpoint is absent or refused. The original v1 reader still receives 464 bytes.
- v4 使用独立的 616 字节端点，保留 v3 的录像进程帧结构，在 576 字节前缀后增加五个 64 位字段。采集器核验对端、进程、实例、长度和单调时钟。仅当新端点不存在或拒绝连接时尝试 v3（576）和 v2（480）。原 v1 读者仍收到 464 字节。
- `audited_ns` is the start time of the last successful managed sweep. Zero means no usable evidence. Counts are snapshots, may overlap with conflicts, and must not be added as lost events. `invalid_receipts`, `invalid_media`, `failed_receipts` and `holds` join the existing orphan and conflict counts.
- `audited_ns` 记录最近一次成功受管扫描的起始时间。零表示无可用证据。坏回执、媒体异常、失败回执、挂起任务与原有的未归属段、冲突分别计数。它们可能重叠，不能相加推算丢失事件。

| CSV storage_level | Meaning | 触发条件 |
|---|---|---|
| 2 | Critical | 录像卷不可用，或新鲜巡检中坏回执、媒体异常、失败回执、挂起任一非零 / Volume failure or a fresh positive receipt, media, failure or hold count |
| 1 | Warning | 低空间、未归属段或冲突 / Low space, orphans or conflicts |
| 0 | Clear | 卷可写、冲突为零、有效新鲜巡检各项均为零 / Writable volume, zero conflicts and fresh zero scan counts |
| blank / 空 | Unknown | 未提供、未完成、过期或证据不全，且无其他明确异常 / Unsupported, missing, stale or incomplete evidence without an independent fault |

The freshness limit is **130 seconds** for a 60-second sweep interval. It allows a missed cycle and 10 seconds of scheduling delay. Volume state has its own 20-second limit. v3 can still report orphans, and older sources can still prove volume or conflict risks. Neither can prove a clean v4 scan. Within one continuous camera session, repeated evidence does not raise a second alert. Unknown data never emits a clear transition. Disconnecting or changing the camera session resets this transient state.

受管扫描周期 60 秒，**130 秒**为本轮采用的过期阈值，容许错过一次扫描和 10 秒调度余量。卷状态单独采用 20 秒时效。v3 仍可报告未归属段，旧来源也可提供卷与冲突异常，但不能证明 v4 巡检正常。同一连续会话内重复样本不重复触发，未知数据不触发解除。断开连接或切换相机会话后，临时状态重新建立。

## Acceptance / 验收

2026-12-13 · In a Linux VM, use separate, private duplicates of 122 legacy files and 25 controls. Run the camera scanner and publisher, read the socket with the native agent, and replay the captured packets through Relay and both dashboard languages. Compare the Linux x86_64 agent with the AArch64 agent under QEMU. The test switches datasets and injects a 131-second age. It does not repair 15 historical records.

在 Linux 虚拟机使用 122 个旧文件与 25 个对照文件的独立私有副本。实际扫描器与发布器通过本机套接字向原生采集器提供结果，采集数据经 Relay 和中英文网页回放。对比 x86_64 原生采集器与 QEMU 下的 AArch64 采集器。测试切换数据集并注入 131 秒巡检年龄，告警解除来自健康对照，旧库 15 份空回执未被改写。

| Step / 步骤 | Expected and observed / 判据与结果 |
|---|---|
| 1 | 15 invalid receipts and 18 orphans raise one critical alert / 15 份坏回执和 18 组残件触发一次严重告警 |
| 2 | Repeat without duplicate alert / 相同样本不重复触发 |
| 3 | At 131 s, unknown and unresolved / 131 秒时过期、未知、未解除 |
| 4 | Healthy controls clear the alert / 健康对照触发解除 |
| 5–6 | v3 and v2 remain readable with incomplete audit coverage / 旧接口仍可读，巡检状态未知 |

Linux `make test` and all 48 Node tests passed. Windows passed 44 with four Linux-only skips. Browser checks used captured data and local assets in Chinese at 1440 px and English at 412 px. Both CSV exports retained missing values. No board install, service restart, real power cut or long-duration test.

Linux 原生测试与 48 项 Node 测试均通过。Windows 通过 44 项，跳过 4 项 Linux 专属测试。浏览器使用本地资源及实际联动样本回放，验证 1440 像素中文与 412 像素英文界面，两份 CSV 均保留缺测值。未部署到实板、未重启服务、未验证真实断电或长稳。

[Observations / 观测序列](storage-alerts.csv) · [Agent / 采集器](../agent/camera.cpp) · [Alert logic / 告警判定](../web/camera.mjs) · [Tests / 测试](../tests/storage.test.mjs)

## 2026-12-13 · RK3568 #68 / 实板专项

[69 条判定 / 69 decisions](storage-board.csv) · [Native reader / 原生读取](../agent/camera.cpp) · [Relay](../web/relay.mjs) · [Alert state / 告警状态](../web/camera.mjs)

**Gate / 判据**　One critical transition for 15 invalid receipts and 18 orphan groups. Clear only on fresh healthy evidence. Preserve unknown values on expiry and v2. Verify P13 compatibility and rollback without touching production. / 15 个坏回执和 18 组未归属段只触发一次严重告警。只有新鲜健康证据才能解除。过期及 v2 保留未知。验证 P13 兼容及回退，不切换正式服务。

- On AArch64, the S26 agent connected by PID to an isolated candidate supervisor. Both were real binaries. A double only published progress. Five healthy synthetic event groups remained when the anomaly run was parked. Host Relay replayed all 69 board samples unmodified. Sample 1 raised, 2–59 remained critical and 60 cleared. The next nine stayed clear. The two scan starts were 60.374 s apart. The CSV uses separate origins for sampling and audit deltas.
- 在 AArch64 上，S26 采集器按 PID 连接隔离监督器，二者均为真实程序。录像替身只发进度，临时移走模拟异常轮次后保留 5 组健康对照。主机 Relay 原样回放 69 条实板采样。第 1 条触发，2–59 保持严重，第 60 条解除，之后 9 条持续健康。两次扫描起点间隔 60.374 秒。CSV 的采样与巡检增量各自从首次观测起算。
- A separate browser replay used six samples. Injected expiry at 131 s retained an unresolved incident. Two v2 samples stayed unknown. Chinese at 1440 px and English at 412 px each preserved three missing storage levels in CSV. P13 read the candidate over v2. Both agents read the S21 copy after an isolated selector rollback.
- 另用 6 条样本回放网页，注入 131 秒过期后仍未解除。两个 v2 样本均为未知。中文 1440 像素和英文 412 像素两次 CSV 导出均保留 3 个缺测值。P13 可按 v2 读取候选。测试选择器回退后，新旧采集器均能读取 S21 副本。
- Scope is the managed archive only. Healthy controls say nothing about the separate legacy archive. No production gateway, service switch, cold boot, eMMC durability test or real event. The production recorder stayed on the same instance over 603.320 s.
- 仅覆盖受管录像目录，不能用健康对照推断独立旧库已恢复。未切换线上网关或服务，未验证冷启动、eMMC 持久性和真实事件。603.320 秒内生产录像保持同一实例。
