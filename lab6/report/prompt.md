# Lab6 普通任务 Prompt

## A（2513613 李佳凝）

### 任务一 进程初始化与前置代码恢复

[PROMPT]

对照本组 lab5 分支和 C 交接包，按缺失函数迁移物理页分配、进程现场、系统调用和异常返回等前置实现。在 proc.c 的 function1-1 处补全 alloc_proc，保留标记并将 YOUR CODE 换为 2513613。列明暂用旧版的 B 区域，不覆盖 C 的复制路径。

[RELY]

以本次 proc.h、list.h、skew_heap.h 为准。kmalloc 可能失败。do_fork 在完成现场、PID 和亲属关系设置后调用 wakeup_proc。

[GUARANTEE]

失败返回 NULL。成功时保留原 PCB 初始语义，运行队列指针为空，链表自环，斜堆节点独立，时间片和 stride 为 0，默认优先级为 1。创建时不入队。

[SPECIFICATION]

检查六个字段的初值、分配失败路径及创建到首次唤醒的顺序。逐函数合并，不用旧文件替换 Lab6 的接口和 CFS fork 钩子。

### 任务二 时钟中断与异常返回

[PROMPT]

在 trap.c 的 function1-2 标记处填写学号 2513613，补齐 IRQ_S_TIMER，恢复其他中断、系统调用、异常及返回路径。接通 C 的 cow_resolve。

[RELY]

使用现有 clock_set_next_event、ticks 和 sched_class_proc_tick。current 在启动早期可能为空。写时复制成功后需要重试原指令。

[GUARANTEE]

每次时钟中断续设一次、计数一次，仅在 current 有效时分派一次节拍。保留其他分支，不在时钟分支实现具体策略。写缺页失败遵循异常退出路径。

[SPECIFICATION]

分别验证无当前进程、idle 和普通进程，区分返回用户态与内核态。核对系统调用推进 epc，写缺页修复后保持 epc。

### 任务三 公共调度与验收

[PROMPT]

补全 schedule，提供 make SCHED=rr、stride、fifo、sjf、prr、cfs 的编译选择。结合实际源码回答模块一六问并画流程图。保留原评分脚本和测试规则，记录真实测试与未完成项。

[RELY]

沿用 sched_class 五个回调。C 提供 stride_sched_class、cfs_sched_class，B 的四个类需独立接入。默认 RR。

[GUARANTEE]

关中断保护调度，清除重调度请求，只重新排队可运行的非空闲进程。选中后立即出队，无候选时回退 idle。更新运行次数，仅在目标不同时切换，恢复中断状态。

[SPECIFICATION]

覆盖空队列、阻塞、同一进程再次被选中及多进程切换。拒绝非法配置，缺失算法不得静默回退。分别记录宿主测试、交叉构建、QEMU 和 grade 的结果。


### 任务四 三人集成与复测

[PROMPT]

比较 B 的工程与 AC 联调版，核对六个类对象，定位 no $qemu_out，调整评分启动与退出路径，按真实输出整理报告。

[RELY]

使用现有 WSL 中成功的 -kernel 启动方式。参考 B 的手动注入日志和 A/C 的原始终端截图。

[GUARANTEE]

保留注入器、课程测试、用户负载、匹配条件和分值。内存检查通过后再请求 SBI 关机。明确披露评分启动和历史页表断言的变化。

[SPECIFICATION]

分开保存普通与注入内核的串口记录，检查实际调度类、两项回调测试、进程退出和内存检查。失败时保留错误，旧截图和宿主结果不得替代本轮评分。

## B（2512558 张爱迪）

> 以下各条的 SPECIFICATION 由 A 在提交整理时从 B 原有提示词和验收要求中归纳，前三段保留原文。

### Prompt 1：实现 Round Robin 调度类

[PROMPT]

在 `kern/schedule/default_sched.c` 的 `//lab6 function2` 位置，依据当前 `sched.h`、`proc.h` 和 `list.h` 实现完整 RR，不修改 `sched.c/sched.h`、时钟中断或 Makefile。导出 `struct sched_class default_sched_class`，类名必须严格为 `RR_scheduler`，接入 init、enqueue、dequeue、pick_next、proc_tick 五个回调。init 建立空链表、清零 `proc_num` 并在最大时间片无效时恢复 `MAX_TIME_SLICE`；enqueue 只接受未入队进程，将无效的 `time_slice` 规整到最大时间片，从队尾插入并同步 `run_link/rq/proc_num`；dequeue 只移除当前队列成员并恢复链表节点和 `rq=NULL`；pick_next 在空队列返回 NULL、非空返回队首且不自行出队；proc_tick 消耗正时间片，归零时设置 `need_resched`，对已经非正的时间片先归零并触发调度。保持注释和学号 2512558，给出宿主回调测试和 QEMU 验证边界。

[RELY]

公共框架在 `schedule()` 中统一完成“当前可运行进程重新入队 -> pick_next -> 对选中者 dequeue -> proc_run”。当前单 hart，时钟中断调用 `sched_class_proc_tick(current)`；`alloc_proc()` 已初始化 `rq=NULL`、自环 `run_link` 和 `time_slice=0`。`list_add_before(head, node)` 插入队尾，`le2proc` 从 `run_link` 取 PCB。

[GUARANTEE]

普通进程每次最多连续运行 `MAX_TIME_SLICE` 个 tick；空队列、无效/耗尽时间片、重复入队断言及正常出队后状态保持一致。RR 不按优先级或历史 CPU 用量改变份额，因而不把 Stride 的 `lab6_run_pool` 当作活动队列。

[SPECIFICATION]

在空队列、单进程和多进程场景下检查 FIFO 顺序、时间片归零、出队后的节点自环及计数；验证重复入队的断言条件。

### Prompt 2：RR 验收材料与边界分析

[PROMPT]

为学号 2512558 整理 RR 的可核查证据：说明 Lab5 的固定链表调度和 Lab6 的调度类框架差异，解释五个回调与公共 `schedule()` 的边界；列出空队列、重复入队、无效时间片、时间片耗尽、`rq/run_link/proc_num` 同步；用同一套生产回调测试顺序和边界，再在 QEMU 中观察类名、`priority` 输出和内存检查。区分宿主回调通过、QEMU 通过、官方 `make grade` 通过三种证据，不得把其中一种写成另一种。

[RELY]

`list_init/list_add_before/list_del_init/list_empty/list_next/le2proc/assert` 为现有接口；类名为 `RR_scheduler`。课程评分还会注入 Stride 测试，因此缺少共同启动参数或 Stride 对象时不能宣称完整评分成功。

[GUARANTEE]

报告包含完整 Prompt、Lab5/Lab6 函数对照、交错顺序、时间片耗尽日志、优缺点和多核扩展限制；最终结果只引用本次真实运行产生的日志。

[SPECIFICATION]

分别列出宿主回调日志、实际调度类、用户程序退出记录、内存检查和独立的评分输出，并解释时间片变化的影响。

## C（2513582 张子芊）

### Prompt 1：恢复虚拟内存、进程复制与 COW 前置代码

[PROMPT]

读取 Lab6 教学骨架，以本地 `lab5_final_20261206/code` 中已完成的 C 区域为参考，恢复 `kern/mm/pmm.c` 的页映射、撤销、页表回收及 copy_range，恢复 `kern/mm/vmm.c` 的 dup_mmap、cow_resolve 和用户安全复制，在 `kern/process/proc.c` 的对应位置补回 copy_mm、do_fork。只迁移必要函数及依赖，不覆盖整文件，不实现 A/B 的 alloc_proc、copy_thread、时钟中断、RR 和公共调度选择。不执行 QEMU、GDB 或评分终端调试，把操作留给用户。保留实验注释，C 所属标记填写 2513582。列出公共依赖和待验证项，不使用历史日志代替本次结果。

[RELY]

Lab6 已有 setup_kstack、put_kstack、setup_pgdir、put_pgdir、get_pid、hash_proc、set_links、wakeup_proc；alloc_proc 和 copy_thread 尚待 A/B 恢复。copy_range 接口最后一项为 bool share。RISC-V 页表软件位范围是 PTE_SOFT=0x300，可使用 PTE_COW=0x100。Lab5 C 实现已具备只读页保护、单引用恢复写权限、多引用复制、失败回收和物理映射安全复制。当前单 hart。

[GUARANTEE]

提供 page_remove、page_insert、unmap_range、exit_range、copy_range、dup_mmap、cow_resolve、copy_from_user、copy_to_user、copy_mm、do_fork；声明所需 PTE_COW/cow_resolve 接口。COW 默认启用并可编译时禁用；A 的 store fault 必须调用 cow_resolve，成功后保持 epc。do_fork 登记 PID 后调用 Challenge 2 的进程状态重置接口，避免 PID 重用继承旧 vruntime。明确它与 B 的 copy_thread、A 的 alloc_proc/异常处理的接入契约。

[SPECIFICATION]

- 页表映射与回收：Pre-Condition 为合法用户区间及有效根页表；Post-Condition 为映射引用计数匹配、同页重复映射不重复计数、仅释放空中间页表；Case 包括空项、跨页表区间、重复映射和分配失败。
- copy_range/dup_mmap：Pre-Condition 为独立的新子地址空间；Post-Condition 为按 VMA 复制权限，COW 仅使原可写页写保护，真正只读页不获写权限；失败由上层清理已登记 VMA 和页表。
- cow_resolve/用户复制：Pre-Condition 为通过 VMA 权限检查的用户访问；Post-Condition 为跨页安全访问，写 COW 前先分离，失败返回错误；Case 包括 ref=1、ref>1、只读页、缺页、内存不足。
- copy_mm：Pre-Condition 为已分配 PCB、内核栈及有效 current；Post-Condition 为无 mm 使用启动页表、CLONE_VM 共享计数、普通 fork 独立 mm；失败撤销部分地址空间。
- do_fork：Pre-Condition 为 A/B 创建与现场接口已就绪；Post-Condition 为失败逆序回收，成功原子登记 PID、亲缘关系及 CFS 新进程状态，然后 wakeup；子进程 a0=0 由 copy_thread 保证。

### Prompt 2：Stride 斜堆调度器

[PROMPT]

在 `kern/schedule/default_sched_stride.c` 的 Lab6 功能三位置实现完整 Stride 调度器，使用真实 `libs/skew_heap.h`，保留注释并填写 2513582。先核对框架 pick_next→dequeue 的调用契约，再实现六个函数和 stride_sched_class。公共 sched.c/sched.h/init/Makefile 留给 A；另附集成说明和专项测试源码。说明 BIG_STRIDE、溢出比较、斜堆状态及比例证明，不能声称未运行的测试已通过。

[RELY]

proc.h 的 lab6_stride/lab6_priority 均为 uint32_t；proc.rq、time_slice、need_resched、lab6_run_pool 已存在。sched.h 提供 max_time_slice 和五个调度类回调。skew_heap 的比较器必须严格返回 -1/0/1，因为 merge 判断 comp(a,b)==-1。skew_heap_remove 不清空被移除节点。default_sched.h 已声明 stride_sched_class。实际内核由单 hart 和关中断保护队列。

[GUARANTEE]

实现 proc_stride_comp_f、stride_init、stride_enqueue、stride_dequeue、stride_pick_next、stride_proc_tick；导出名为 stride_scheduler 的 stride_sched_class。BIG_STRIDE 取 0x7fffffff，使最大步长严格小于 2^31；priority=0 按 1，过大 priority 的整数步长至少为 1。比较先进行 uint32_t 模减，再解释为 int32_t 的有符号差；明确正确性的半环距离前提。入队断言 rq==NULL，出队断言所属及数量，移除后清空 rq/堆节点。不改变公开结构。pick_next 更新被选根的 stride 后，框架须立即 dequeue，期间不得再插入或选取。

[SPECIFICATION]

- proc_stride_comp_f：Pre-Condition 为两个合法堆节点且逻辑差绝对值小于 2^31；Post-Condition 为返回标准三值顺序；Case 为相等、普通大小、0xfffffff0 与 0x10 跨回绕。
- stride_init：Pre-Condition 为独立运行队列；Post-Condition 为链表空、堆根 NULL、proc_num=0、无效 max_time_slice 修复为 MAX_TIME_SLICE。
- enqueue/dequeue：Pre-Condition 为有效 PCB、入队尚无所属或出队属于该队列；Post-Condition 为堆根 parent=NULL，rq/proc_num/节点同步，剩余片无效时补满；重复入队及错误出队明确断言。
- pick_next：Pre-Condition 为堆有效；Post-Condition 为空返回 NULL，否则返回旧最小值并按 max(1,BIG_STRIDE/max(1,priority)) 更新；Requirements 为随后立即出队，下一次入队不重置 stride。
- proc_tick：Pre-Condition 为有效运行进程；Post-Condition 为正时间片减一，到零或初值非法时置 need_resched，不在中断内切换。
- 验证：交付真实 C 接口自测，覆盖状态、非根删除、零/极大优先级、跨回绕和固定负载 1:2:3:4:5；用户执行 priority.c 和 make grade，保留原始输出并区分次数、tick 和 CPU 时间。
