# 采样协议 edgescope/1

一行一条 UTF-8 JSON。seq 从 1 开始，mono_ms 为目标机单调时间，不能当作日历日期。--interval-ms 可设为 250 到 60000。--pipe 供父进程使用，输入关闭或收到任何字节即结束。跨 SSH 重新连接会建立新进程和差分基线。

## Linux

- linux.cpu_pct 为所有核忙碌 tick 增量除以总 tick 增量。idle 和 iowait 计入非忙碌，guest 不重复相加。cores 的 id 取实际 CPU 编号，mhz 先读 scaling_cur_freq。switches_s 为全系统每秒上下文切换数。
- memory 使用 KiB。系统已用内存按 MemTotal 减 MemAvailable 估算。thermal 列出实际热区，毫摄氏度换算为摄氏度。
- disks 为 /sys/block 和 /proc/diskstats 交集中的整盘，跳过 loop 和 ram。读写扇区按 512 字节换算为 B/s。设备可能有分层映射，不直接求和。network 含回环，读 /proc/net/dev 的收发字节。
- target.items 逐项包含 process 和 threads。CPU 以一核 100% 计算，多线程进程可超过 100%。RSS 仅在进程级提供，多个进程的共享页可能重复。minor_faults_s、major_faults_s 是每秒缺页次数。
- 进程和线程使用路径及 /proc/PID/stat 的 starttime 标识，防止 PID 复用时跨实例差分。线程 running_ms_s 与 runnable_wait_ms_s 来自 schedstat 前两列，分别代表每秒实际运行和可运行队列等待的毫秒数。后者不包含设备阻塞，内核可能未启用等待统计，单个零值不能证明没有延迟。
- 首次读数、计数倒退、时差非正或节点缺失返回 null 或空列表。进程名以原始字节转义，不读取命令行和环境变量。
