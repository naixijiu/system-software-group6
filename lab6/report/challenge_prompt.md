# Lab6 Challenge Prompt

## A（2513613 李佳凝）

[PROMPT]

为 Challenge 1 和 2 设计公共编译选择与验收脚本，逐项记录缺失实现和实际结果。

[RELY]

沿用现有 Makefile、priority.c 与原始评分脚本。具体算法分别由 B、C 维护。

[GUARANTEE]

策略选择与 TEST 参数独立。日志按配置分开，不修改评分条件，缺少类对象不得替换成其他算法。

[SPECIFICATION]

先检查六种选择及非法输入，再分别执行构建、QEMU 和评分。工具链不全时只报告已完成的检查，区分模拟回调和内核实测。



## B（2512558 张爱迪）

> 以下各条的 SPECIFICATION 由 A 在提交整理时从 B 原有提示词和验收要求中归纳，前三段保留原文。

### Prompt 1：FIFO、SJF、加权 Priority RR

[PROMPT]

在 `kern/schedule/` 新增 B 独占的 `challenge1_fifo.c`、`challenge1_sjf.c`、`challenge1_prr.c` 和公共私有声明 `challenge1_schedulers.h`，分别导出 A 已冻结的 `fifo_sched_class`、`sjf_sched_class`、`prr_sched_class`，名称分别为 `fifo_scheduler`、`sjf_scheduler`、`prr_scheduler`。不修改 `sched.c/sched.h`、`proc.[ch]`、Makefile 或其他成员文件。三个对象共享空队列、异常时间片、重复入队和 `run_link/rq/proc_num` 状态规则。FIFO 为非抢占先来先服务，tick 不设置抢占标记；SJF 也是非抢占，把 `lab6_stride` 作为该配置私有的“预计剩余 CPU tick”，提供入队外设置函数，按估计值升序并以入队顺序破同值，tick 递减估计；Priority RR 把 `lab6_priority` 作为权重并把 0 规整为 1，`lab6_stride` 仅作该配置私有信用，每次派发选择剩余信用最大的队内进程并在同值时保持队列先后，信用耗尽进程下次入队补满权重，tick 仍按时间片抢占。明确 SJF 的估计来自外部服务和当前 PCB 默认值 0 的退化后果。

[RELY]

A 的 Makefile 已能把 `SCHED=fifo|sjf|prr` 转成对应类符号，`sched.c` 已声明三个 extern；公共 `schedule()` 在 pick_next 后立刻 dequeue 选中者。一次只链接一个调度配置，因此同一字段可以在 SJF/PRR 配置中具有不同的私有语义。课程没有提供用户态设置突发估计的系统调用。

[GUARANTEE]

三类可在 ucore 编译和选择，`priority` 可作为最小运行观察；宿主测试调用生产回调验证 FIFO/SJF 非抢占与排序、Priority RR 权重比例及边界。定量比较必须使用完全相同的任务到达、服务量、优先级和 tick 口径；SJF 的理想估计与未知估计退化分别标注。B 可在不修改公共文件的前提下增加用户态统一负载；SJF 若要在 QEMU 中体现估计驱动优势仍需 A 提供受控输入，不能把零估计结果写成 SJF 优势。

[SPECIFICATION]

分别检查 FIFO 的队首选择、SJF 同估计值的稳定排序、Priority RR 的额度扣减和补充；核对各类的入队与出队状态。

### Prompt 2：同负载量化比较

[PROMPT]

为 RR、FIFO、SJF、Priority RR 编写一个只推进到达、完成和 tick 的宿主模拟器；每次 enqueue、pick、dequeue、proc_tick 必须调用上述生产回调，不另写一份算法。使用固定随机种子需求为零的确定性负载：混合负载给出到达、burst、priority，SJF 使用真实 burst 作为理想估计；优先级公平负载让四个同服务量任务同时到达并观察共同 400 tick 窗口。输出平均完成时间、平均响应时间、平均等待时间、makespan、每 1000 tick 吞吐量，以及各优先级在该窗口获得的 tick。解释指标公式、适用范围和测试局限。

[RELY]

`MAX_TIME_SLICE=5`；完成时间从公共时间原点计，响应时间为首次获得 CPU 的时刻减到达时刻，等待时间为完成时刻减到达时刻再减 burst；吞吐量按全部任务数除以 makespan。Priority RR 的长程比例需另用足够长的饱和测试排除 400 tick 窗口的取整边缘。

[GUARANTEE]

每个策略运行相同负载，输出保存在 `logs/b-algorithm-comparison.log`；报告保留原始数值和负载表。模拟器结果表明的是确定性模型中的策略差异，不等同于真实 QEMU 墙钟时间或官方评分。

[SPECIFICATION]

固定任务到达时刻、服务量和权重，逐项记录响应、完成、等待、吞吐及服务份额，注明计时单位和统计窗口。

### Prompt 3：在真实 QEMU 中运行同一有限负载

[PROMPT]

在 `code/user/challenge1_workload.c` 新增 B 独占用户程序，不修改公共 Makefile、调度框架或内核 syscall。创建五个子进程，让它们通过绝对时间屏障共同到达，再分别设置优先级 1..5，并执行完全相同的有限运算量。每个子进程记录首次派发响应和完成时刻，在退出码中安全打包两个小于 16 位的毫秒值；父进程等待全部结果并输出每任务响应、完成、makespan、平均指标和吞吐量。另写 `tools/run_b_qemu_matrix.sh` 依次以 `rr`、`fifo`、`sjf`、`prr` 清理、构建 `build-challenge1_workload`，用 `-kernel` 启动并保存每配置构建和 QEMU 原始日志。只从真实日志截取少量重点到报告图片，不伪造官方评分成功图。

[RELY]

用户态已有 `fork/gettime_msec/yield/lab6_setpriority/waitpid/exit/cprintf`；A 的 Makefile 会通配编译 `code/user`，`build-程序名` 可选择该程序。SJF 没有用户态 burst 设置接口，五个 PCB 的 `lab6_stride` 都是 0，因此该测试中 SJF 应呈现与 FIFO 相同的同值顺序，而不是人为伪装成短作业优先。

[GUARANTEE]

四个配置使用完全相同的任务数、计算量、优先级和共同开始屏障；日志保存在 `logs/b-qemu-workload/`，报告分开呈现 QEMU 墙钟毫秒与确定性 tick 指标。截图只选 RR 等额运行和 Priority RR 加权运行两张重点；官方 RR grade 截图在 A 修正公共启动并取得 5/5 后由最终集成补充。

[SPECIFICATION]

检查四种配置使用同一用户负载，确认五个子进程均被回收。记录毫秒级响应和完成时间，单独标注宿主模拟器提供的等待时间。

## C（2513582 张子芊）

### Prompt 1：独立简化 CFS 调度器

[PROMPT]

为 Lab6 Challenge 2 编写独立的 `kern/schedule/challenge2_cfs.c/.h`，导出 cfs_sched_class，实际实现 tick 计费、最小虚拟运行时间选择和优先级权重，而非仅给设计。参考 Linux 内核 CFS 设计文档的思想，清楚标明教学简化。保持 A/B 公共文件原样，提供 A 接入契约；CFS 进程初始化钩子放在 C 所属 do_fork 成功分配 PID 后。不执行用户的调试终端操作。

[RELY]

工程提供 run_list/run_link、rq、time_slice、need_resched、MAX_PID=8192 和 lab6_priority。调度框架将当前运行进程移出队列，重新调度前若仍可运行会入队。Makefile 通配编译 kern/schedule 的 .c 文件。内核单 hart。Linux CFS 设计文档为 https://docs.kernel.org/scheduler/sched-design-CFS.html，采用 vruntime、最小实体选择及 min_vruntime 思路；本实验不复刻完整 Linux 策略。

[GUARANTEE]

实现 CFS_init、CFS_enqueue、CFS_dequeue、CFS_pick_next、CFS_proc_tick、challenge2_cfs_fork_init 和名为 cfs_scheduler 的 cfs_sched_class。使用独立 64 位 vruntime 旁表，索引 PID，检查范围；fork 重置避免 PID/PCB 重用。权重为 max(1,min(priority,1024))，每 tick 增加 ceil(1048576/weight)，min_vruntime 单调推进；新任务及落后的唤醒任务钳制到 floor。链表扫描选择最小值，平手按队列顺序；计费后领先等待者超过一个最大单 tick 增量可申请抢占，最大连续片也触发调度。不修改 proc.h 和 A 的 alloc_proc。解释 tick 计费误差、线性权重、O(n) 扫描、无 SMP/组调度与纳秒精度。

[SPECIFICATION]

- fork_init：Pre-Condition 为新进程 PID 已分配且尚未唤醒；Post-Condition 为旁表 owner/vruntime 重置到当前 floor，旧 PID 历史不泄漏。
- init/enqueue/dequeue：Pre-Condition 为单个活动 CFS 队列、合法 PID 和有效链表节点；Post-Condition 为队列、proc_num、rq 同步，入队完成 floor 钳制和时间片修复，出队恢复孤立节点。
- pick_next：Pre-Condition 为合法队列；Post-Condition 为选择 64 位 vruntime 最小实体，空队列返回 NULL；Requirements 为不按“选择次数”代替实际 tick 计费。
- proc_tick：Pre-Condition 为当前进程不在等待队列内；Post-Condition 为权重反比增加 vruntime，联合当前与等待队列最小值推进 floor，满足公平性或连续运行上限时请求调度；Case 为零/过大权重、单任务、优先级运行中改变。
- 验证：提交接口级真实 C 自测、等权和 1:2:3:4:5 tick 分配、自愿让出且无 tick 时不收费、唤醒与 PID 复用测试；与 Stride 共享同口径用户负载，保留用户实际编译、QEMU、评分输出。

### Prompt 2：Stride/CFS 专项测试与证据整理

[PROMPT]

编写 C 的调度器专项 C 自测、独立用户负载与日志分析工具，附 A 的接入点和用户可复制执行命令。自测必须调用实际 sched_class 回调，而非另写 Python 算法后称内核通过。提供空队列、时间片、状态同步、Stride 溢出与优先级、CFS 权重与 vruntime 的可复核证据。先完成测试实现，再由用户在课程 Linux 环境执行终端和截图；报告只写真实状态。

[RELY]

原始 user/priority.c 使用全局开机时间 2000ms 阈值，并输出整数归一化 sched result，不能直接当精确 CPU 时间。原 Makefile 支持 make run-<name> 和 make grade，公共调度选择由 A 维护。kernel 内栈有限，数个 PCB 的测试数据应使用静态存储。默认评分脚本及 test_lab6.c 保持原样。

[GUARANTEE]

提供独立头文件及 Stride/CFS 自测入口，打印含真实计数的断言结果；溢出测试至少包含选取、回绕、重新入队后的第二次选择，不只比较两个常量。提供带统一绝对结束时刻和权重标签的用户负载，以及读取原始日志计算 share/归一化次数/相对理论误差的脚本。原始 priority.c 原样保留。调试步骤说明公共骨架依赖、编译、退出 QEMU、日志、完整评分和截图位置。

[SPECIFICATION]

- 接口自测：Pre-Condition 为启动 proc_init 之前、关中断、无活动 CFS 进程；Post-Condition 为每个断言通过后才打印对应 PASS，不调用真实进程切换；Case 包括节点清理、非根删除、无效片、权重边界、连续多轮分配及回绕。
- 用户负载：Pre-Condition 为系统调用、fork/COW、时钟和所选调度器已接入；Post-Condition 为五个独立子进程使用相同截止时间及相同计算体，父进程回收并打印带 weight/count 的记录；Case 为 fork 失败、计数不足、退出码异常。
- 日志分析：Pre-Condition 为真实且完整的五个子进程记录；Post-Condition 为输出实测份额与 weight/sum(weight) 的误差，缺失/重复/零样本报错；Requirements 为不把用户循环次数称为精确 CPU tick，不把分析工具运行当 QEMU 验收通过。
