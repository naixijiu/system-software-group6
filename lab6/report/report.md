# Lab6 实验报告：进程调度

## 实验基本信息

| 项目 | 内容 |
|---|---|
| 实验名称 | Lab6：进程调度 |
| 小组成员 | A：2513613 李佳凝；B：2512558 张爱迪；C：2513582 张子芊 |
| 材料整理日期 | 2026-12-18 |
| 最终验收 | 六种配置的普通 QEMU 和注入测试全部通过，每次 make grade 均为 60/60。详见第七节。 |

### 小组分工

| 成员 | 负责的练习/模块 |
|---|---|
| A：2513613 李佳凝 | 调度框架、alloc_proc 调度字段、时钟中断、公共配置和总集成 |
| B：2512558 张爱迪 | RR、Challenge 1 的 FIFO/SJF/Priority RR、同口径量化比较 |
| C：2513582 张子芊 | 内存及进程复制前置、Stride、比例与溢出分析和测试、Challenge 2 简化 CFS |

[普通任务 Prompt](prompt.md) · [Challenge Prompt](challenge_prompt.md) · [验收汇总](../logs/accept-ZRQGAlaO/summary.md)

第五节记录单项实验及修复前的运行现象，第七节记录最终集成结果。

## 一、实验目的

1. 理解通用调度流程与具体调度算法之间的接口关系。
2. 通过 RR 与 Stride 理解时间片、公平性、优先级及 CPU 份额的关系。
3. 使用斜堆维护最小 Stride，掌握模整数比较的正确性前提。
4. 实现按实际 tick 计费的简化 CFS，比较“选中时收费”与“运行后计费”的差别。
5. 把提示词规格、代码状态与真实测试证据对应起来。

## 二、实验环境

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|---|---|---|---|
| A：2513613 李佳凝 | ChatGPT Codex | GPT-6 | 宿主测试、RV64 静态检查及 WSL 六配置验收 |
| B：2512558 张爱迪 | Codex 桌面应用 | DeepSeek-Flash | 所用版本：DeepSeek-Flash；Windows 下编辑代码，并通过 WSL 完成宿主回调、RV64/QEMU 与统一负载验证 |
| C：2513582 张子芊 | Codex 桌面应用 | GPT-6（C 记录） | Windows 编辑代码；已在 WSL 终端完成宿主编译及接口测试 |

代码基线为实验提供的 `lab6.zip`，前置 C 代码参考本地 Lab5 最终工作目录 `lab5_final_20261206/code`，按函数迁移，不覆盖 Lab6 整文件。最终环境为 WSL、RISC-V 64 位、QEMU 8.2.2 virt、单 hart、128 MiB 内存、SBI 1.0，使用 riscv64-unknown-elf-gcc 10.2.0。[工具版本](../logs/accept-ZRQGAlaO/versions.txt)

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

从 C 的角度，本实验是在已有虚拟内存和用户进程基础上改变 CPU 分配策略。fork 必须先可靠地产生可运行进程，时钟中断才能持续驱动调度；调度器通过回调维护各自的数据结构，框架完成当前进程重新入队、选择、出队和上下文切换。

Stride 将已经获得的调度份额记为累计值，优先执行累计值最小的进程；简化 CFS 则按真实运行 tick、除以权重后累加虚拟时间。两者都试图让“标准化后的服务量”接近，从而实现按权重分配 CPU。

### 3.2 功能的逐步实现

先恢复 C 所属内存、copy_mm/do_fork 和 COW 依赖，再实现 Stride 的五个调度类回调及比较器，随后实现独立 CFS，最后补充接口自测和用户态同口径负载。A 的 PCB 初始化、时钟入口和调度主循环，以及 B 负责恢复的进程现场，是完整内核联调所需的公共基础。B 随后在同一框架下实现 RR 与三个 Challenge 1 调度类，并用生产回调驱动同一 tick 负载完成定量比较。各线可并行实现，最终必须通过 A 的单一类选择和总集成。

宿主回调测试后，A 在 WSL 中运行两种调度类和两项负载。结果与限制见 5.4。

## 四、实验内容与实现

### 前置代码恢复

**负责人：** C，2513582 张子芊。

本实验沿用 Lab5 的虚拟内存、进程复制与 COW 基础。按函数恢复 C 所属的页映射与回收、`copy_range/dup_mmap`、`copy_mm/do_fork` 和用户安全复制，保留 Lab6 新增字段及其他成员代码区域。它们为优先级测试中的 fork、用户内存写入和进程回收提供支撑，具体实现不在本报告重复展开。

启用 COW 时，公共异常入口已接入 `cow_resolve`；CFS 的新进程状态重置已放在 `do_fork` 分配 PID 后。当前宿主调度测试未执行这些内存与进程路径，QEMU 中的 fork、退出与回收结果见 5.4。恢复任务的完整规格见 [普通任务 Prompt：C Prompt 1](prompt.md)。

### 功能模块一：调度器框架准备、代码更新与理解

**负责人** A，2513613 李佳凝。完整规格见 [三组提示词](prompt.md)。按进程创建、节拍处理和公共调度三个阶段分别列出输入状态与可检查结果，避免只要求“实现调度器”而遗漏空队列和异常返回。

#### 任务一　创建进程

从本组 lab5 分支恢复物理页分配、内核线程、进程切换、用户程序加载、系统调用与现场恢复。保留 Lab6 新增的优先级和时间系统调用。B 负责的 copy_thread 等前置逻辑暂沿用本组 Lab5 版本。C 的 do_fork 在分配 PID 后初始化 CFS 旁表，完成登记后调用 wakeup_proc。

alloc_proc 分配失败返回 NULL。成功后保留原进程状态、寄存器现场、页表、父子关系等初值，并补全以下字段。

| 字段 | 初值 | 作用 |
|---|---|---|
| rq | NULL | 尚不属于任何运行队列 |
| run_link | list_init 自环 | 链表节点可安全插入 |
| time_slice | 0 | 首次入队由具体算法分配时间片 |
| lab6_run_pool | skew_heap_init | 父、左、右指针均为空 |
| lab6_stride | 0 | 累计步长从零开始 |
| lab6_priority | 1 | 未指定权重时使用正常的非零起点 |

创建时进程的内核栈、地址空间、PID 尚未全部准备好。若提前入队，调度器可能选中半初始化的进程。

#### 任务二　时钟中断

IRQ_S_TIMER 先续设下一次事件，再将 ticks 加一。即使 current 为空，也要完成这两步。current 有效时进入 sched_class_proc_tick。空闲进程直接置 need_resched，普通进程转到对应的 proc_tick。以 Stride 为例，时间片由 5 减至 0 时请求重新调度。CFS 还会根据虚拟运行时间提前请求调度。

trap 在返回用户态前先恢复原 trapframe 指针，检查退出请求，再检查 need_resched。内核态返回时不会在这里强制切换。idle 循环会主动检查标志，等待和退出也会直接调用 schedule。用户 ecall 使 epc 前进 4 字节，用户写缺页交给 cow_resolve，成功后保持 epc 以重试原指令。

#### 任务三　框架分析

**1. 调度类的五个接口**

| 回调 | 调用时机 | 职责 |
|---|---|---|
| init | sched_init 选定策略后 | 建立空队列和策略初态 |
| enqueue | 唤醒其他进程或重新排队当前进程时 | 插入节点，维护归属、数量和时间片 |
| pick_next | 调度时 | 返回候选进程，空队列返回 NULL |
| dequeue | 选出候选后 | 摘下节点并同步队列状态 |
| proc_tick | 普通进程收到时钟节拍时 | 更新计费和抢占请求 |

函数指针让框架在同一调用点执行不同策略。例如 sched_class_pick_next 只需要返回一个 PCB，选择链表头还是斜堆根由具体实现决定。每种算法都必须遵守同一套入队和出队约定。

**2. 运行队列变化**

本组 Lab5 的 schedule 从 proc_list 轮流查找 PROC_RUNNABLE，遍历时需要跳过阻塞进程。Lab6 保留全局进程表，另用 run_queue 维护等待执行的进程。run_list 适合 RR 队尾插入、队首取出，lab6_run_pool 让 Stride 可直接读取最小累计值的根节点。两种表示供不同算法选择。proc_num 统计排队数量，当前执行者及 idle 不计入。max_time_slice 给出时间片上限。

**3. 核心函数**

sched_init 绑定策略并初始化公共队列。wakeup_proc 在关中断区把非僵尸、尚未就绪的进程改为可运行，清除 wait_state，目标非当前进程时走统一入队接口。schedule 负责原子地完成重排、选择、出队和必要的切换。若当前进程已睡眠或退出，不再入队。若再次选中自己，runs 增加但不会执行上下文切换。

**4. 初始化顺序**

entry.S 建立启动映射和栈后进入 kern_init。清零 BSS、初始化控制台和设备树，再依次初始化物理内存、中断控制、异常入口和虚拟内存。sched_init 初始化 timer_list，绑定编译选定的调度类，令 rq 指向静态队列，设置 MAX_TIME_SLICE=5 并执行 init。默认 rr 对应 default_sched_class。之后 proc_init 创建 idle 和 init，clock_init 设置时钟，intr_enable 开中断，cpu_idle 开始检查调度请求。先建队列再建进程，保证首次唤醒时可安全入队。

**5. 调度流程**

```mermaid
flowchart TD
 A["时钟中断，续设事件并累加 ticks"] --> B{"current 有效？"}
 B -->|否| Z["返回"]
 B -->|是| C{"idle？"}
 C -->|是| D["置 need_resched，idle 循环检查"]
 C -->|否| E["proc_tick 更新计费及标志"]
 E --> F{"返回用户态且需要调度？"}
 F -->|否| Z
 F -->|是| G["schedule 关中断并清标志"]
 D --> G
 P["等待或退出"] --> G
 G --> H{"当前可运行且非 idle？"}
 H -->|是| I["enqueue"]
 H -->|否| J["pick_next"]
 I --> J
 J --> K{"有候选？"}
 K -->|是| L["立即 dequeue"]
 K -->|否| M["选 idle"]
 L --> N["增加 runs"]
 M --> N
 N --> O{"目标不同？"}
 O -->|是| Q["proc_run 切换页表和现场"]
 O -->|否| R["恢复中断状态"]
 Q -->|原调度调用恢复时| R
```

图中省略用户态返回前优先处理退出请求的分支。need_resched 表示调度请求。Stride 在 pick_next 中已增加根节点的累计值，因此必须紧接着摘出该节点，避免在其键值已变化时继续操作堆。

**6. 切换与扩展**

新增算法需提供五个回调及一个 sched_class 对象，在公共代码声明对象并在 Makefile 增加映射。选择 SCHED=stride 时，LAB6_CLASS 展开为 stride_sched_class。切换时重编译 sched.o，使初始化使用新对象。中断、唤醒和进程切换共用原流程。已核对 B 的 fifo_sched_class、sjf_sched_class、prr_sched_class 和 RR 的 default_sched_class。

#### 实测与排错

- RV64 静态检查发现 kmalloc.c 把 unsigned long 传给接收指针的 kva2page，已在调用处显式转换为 void 指针。复查 51 个 C 文件无错误。该检查不包含汇编、链接和启动。
- [宿主框架测试](../logs/a-framework.log) 使用真实 alloc_proc、时钟分支、trap 返回路径、schedule 和两种调度实现。分配器、CPU 切换、硬件和异常处理依赖采用模拟函数。另在宿主单独运行了课程的 [Stride 测试函数](../logs/stride-official-host.log)。
- 首次测试假设晚加入的等权进程必在 5 tick 内获选，Stride 断言失败。原进程已被选中两次，累计值为 0xfffffffe，新进程为 0。模差按有符号数解释为 −2，老进程会再获选一次。这超出固定进程集合的差值界。改为跟踪两个时间片内的实际选择顺序，本例 Stride 等待 10 tick，CFS 等待 2 tick。该结果只描述这组输入。未改动 C 的算法，动态加入时的公平性仍需与 C 核对。
- 原始注入脚本已在临时副本执行成功。WSL 内核运行结果见 5.4。B 补入 RR 后，注入内核包含 RR/Stride 两项且手动 QEMU 均显示 PASS；早期评分未取得串口输出，修订记录见第七节。


### 功能模块二：Round Robin 调度算法

**负责人：** B，2512558 张爱迪。

#### 实现与 Prompt 复核

最终实现位于 `code/kern/schedule/default_sched.c`，导出 `default_sched_class`，名称为 `RR_scheduler`。完整 Prompt 见 `report/prompt.md` 的 B 第 1 节，规格要求与最终代码逐项对应：

- `RR_init()` 初始化 `run_list`、清零 `proc_num`，把非正的 `max_time_slice` 恢复为 `MAX_TIME_SLICE`。
- `RR_enqueue()` 先断言进程当前不在队列，再把非正或超过上限的 `time_slice` 规整到 `max_time_slice`，插入链表尾部并更新 `rq`、`proc_num`。
- `RR_dequeue()` 只接受本队列成员，删除后调用 `list_del_init()`，清空 `rq` 并减少计数。
- `RR_pick_next()` 在空队列返回 `NULL`，非空时返回队首；框架随后负责把被选进程出队。
- `RR_proc_tick()` 每次消耗一个 tick，减到零或遇到已无效的时间片时把时间片归零并设置 `need_resched`。

公共 `schedule()` 在 Lab6 中先通过调度类把仍可运行的当前进程入队，再调用具体类的 `pick_next()` 和 `dequeue()`，最后才 `proc_run()`。Lab5 的同类流程遍历全局 proc_list，跳过非就绪进程；如果只增加调度类却不改 `schedule()`，新算法仍会绕开函数指针，Stride 斜堆和 Challenge 1 队列都无法保持统一状态。反过来，Clock tick 只调用 `sched_class_proc_tick(current)`，所以 RR 的时间片策略不需要写进 `trap.c`。

**边界核对。** 宿主测试实际调用五个生产回调，覆盖空 pick、负数/超上限时间片、同一 tick 到零、已为零时间片再次 tick、出队后的自环链表与空 `rq`、三次交错顺序以及队列计数。重复入队不具有合法调用语义，因此由 `assert(proc->rq == NULL && list_empty(&proc->run_link))` 拒绝，而不是静默制造第二个链表节点。

#### QEMU 与评分证据

`bash tools/verify_b_wsl.sh smoke` 在 WSL 中使用 RV64 工具链重新编译并运行四个配置。RR 的原始日志位于 `logs/b-run-zeV0Icdd/rr-qemu.log`，关键结果为：

```text
sched class: RR_scheduler
child pid 7, acc 456000, time 2010
child pid 3, acc 492000, time 2020
...
sched result: 1 1 1 1 1
all user-mode processes have quit.
init check memory pass.
```

五个不同优先级的持续计算子进程获得近似相同的份额，符合 RR 忽略优先级的定义。累计计数和毫秒值会随仿真宿主时序轻微波动，验收依据是比例关系、调度类名和内存检查。

这张图从本次真实 QEMU 原始日志回放到终端后截取，只裁出调度类、五个子进程、结果和内存检查，不包含启动噪声：

![B RR QEMU evidence](images/b-rr-qemu.png)

RR 原先的宿主边界与交错证据见 `logs/b-scheduler-unit.log`。早期 `make SCHED=rr grade` 已成功完成注入、编译和生成 RR/Stride 测试内核，但公共评分启动路径随后报告 `no $qemu_out`，总分记为 `0/5`；完整记录见 `logs/b-rr-grade.log`。当时尚未取得可用于断言检查的输出。旧启动路径与实际使用的 -kernel 参数不一致。为分离这两种情况，使用正确的 `-machine virt -kernel` 手动启动同一份已注入内核，原始输出见 `logs/b-official-rr-injected-qemu.log`，其中明确出现：

```text
[Test RR Scheduler] PASS
[Test Stride Scheduler] PASS
```

手动启动的日志仅用于定位早期故障。第七节单列正式重跑记录。

#### 优缺点、时间片与扩展

RR 的优点是响应有上界、实现简单、对突发的 CPU 型任务公平；缺点是无优先级区分、频繁上下文切换有开销，而且 I/O 型进程可能因处在睡眠状态而拿不到与 CPU 型进程相同的份额。时间片越小，等待获得 CPU 的时间通常越短、交互响应越好，但切换和缓存/TLB 冷启动开销增大；时间片越大，吞吐量通常越高，却会让其他任务等待更久。本实验 `MAX_TIME_SLICE=5` 是教学值，没有用真实硬件测得性能最优值。

将普通 RR 改为支持优先级时，可以在提示词中增加以下要求。“每个进程按权重分配调度额度，权重 0 按 1 处理。每次选取剩余额度最大的进程，同额时按入队顺序选择，选中后减一。额度用尽后在下次入队时补足。用等权和不等权的长期负载分别验证轮转顺序与服务份额。”具体实现见 Challenge 1。当前框架只有单个全局运行队列和单 hart 状态，没有锁的跨核所有权、迁移队列、亲和性或负载均衡；多核 Prompt 还必须补充每 CPU 运行队列、远程唤醒、锁顺序、负载均衡以及迁移时队列状态原子交接，不能把当前类直接并发调用。

### 功能模块三：Stride Scheduling

**负责人：** C，2513582 张子芊。

#### 模块功能描述

实现文件为 `code/kern/schedule/default_sched_stride.c`，导出 `stride_sched_class`，类名为 `stride_scheduler`。

```c
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
```

`stride_init` 清空链表、斜堆和数量。入队时修复无效时间片，把 `lab6_run_pool` 节点插入斜堆并登记 `proc->rq`、递增数量；不会把累计 stride 重置为零。出队时从斜堆删除指定节点，清空节点和所属指针，递减数量。

`stride_pick_next` 从堆根取得旧 stride 最小进程，把它的值增加 `max(1, BIG_STRIDE / max(priority,1))`；空堆返回 NULL。框架必须紧接着对返回进程执行 dequeue，因为更新根的键值后，尚未删除的堆不能继续用于另一次选取或插入。删除根时只合并原左右子堆，不再使用已更新根的键排序，随后重新入队会恢复有效堆。

tick 只消耗时间片并提出调度请求；它不直接切换进程。非正时间片被规整为零并设置 `need_resched`。idle 不由算法负责入队，应由 A 的框架排除。

#### 最终提示词与生成要求核对

完整正文见 [普通任务 Prompt：C Prompt 2](prompt.md)。提示词明确了选择最小累计 stride、斜堆组织、模减比较、零优先级以及五个回调的状态契约。实现包含全部六个函数和导出对象；独立 C 自测覆盖接口与主要边界。宿主编译及接口测试现已通过；内核运行是否满足比例要求仍需 QEMU 证据。

| 提示词要求 | 对应实现 |
|---|---|
| 最小 stride 与按权重加步长 | 堆根选择及整数步长 |
| 斜堆状态同步 | 入出队更新根、parent、proc->rq 和 proc_num |
| 零/极大优先级 | 0 按 1；除法结果至少为 1 |
| 无符号溢出 | uint32_t 模减后解释为 int32_t 的三值比较 |
| 时间片与空队列 | 空堆 NULL，非法时间片修复，耗尽请求调度 |
| 框架解耦 | 只导出调度类；公共切换交由 A 接入 |

#### 斜堆选择过程

每个 PCB 内嵌一个堆节点，堆根对应当前最小 stride。插入通过 merge 合并单节点堆，移除通过 merge 合并被删除节点的子堆，再连接原父节点。比较器经 `le2proc` 找回 PCB。堆根读取为 O(1)，合并和插入等操作通常按斜堆摊还 O(log n) 分析，单次最坏情况不能保证 O(log n)。

本实现防止重复入队的方式是断言 `proc->rq==NULL`，不是静默忽略。错误队列出队同样断言。提供的正常自测不会故意触发致命断言；重复入队属于单独的预期失败测试，执行步骤见操作文档。

队列状态的规格不只要求选对进程，还要求操作前后资源归属一致：

| 操作 | Pre-Condition | Post-Condition |
|---|---|---|
| 初始化 | 队列尚无有效成员 | 根为空、数量为零，最大时间片为正 |
| 入队 | proc->rq 为空，进程尚未挂入堆 | 进程属于该队列，数量加一，根无父节点 |
| 出队 | 进程属于该队列，数量大于零 | 数量减一，进程所属清空，堆节点三指针清空 |
| 选择 | 堆有效，逻辑跨度满足比较前提 | 返回最小累计值的进程并收费，随后立即出队 |
| tick | 当前进程有效，框架已排除 idle | 正时间片减一，耗尽后提出重新调度请求 |

专项测试在长期选择循环中，每次出队后检查余下 4 个节点，重新入队后检查 5 个节点，并递归核对 parent、所属队列及堆序。这样能发现“选择结果暂时正确，但内部结构已经损坏”的情况。

#### 为什么 CPU 份额近似与优先级成正比

设权重为 wᵢ、步长为 pᵢ≈B/wᵢ，经过 nᵢ 次选择后累计值约为 sᵢ(0)+nᵢpᵢ。调度器总选择最小值，使长期累计值的差保持有界，因此 nᵢpᵢ 近似相等，得到 nᵢ/nⱼ≈wᵢ/wⱼ。

若进程持续可运行且每次充分使用相同长度时间片，CPU 时间与选择次数近似成正比，因此份额约为 wᵢ/Σw。该结论受启动偏差、整数除法、提前 yield/阻塞、中断和测试时间影响。特别是 Stride 在选中时按完整步长收费，进程提前让出时仍已计费；不能无条件把“选择次数成比例”写成任意负载的精确 CPU 时间保证。

极大权重导致整数商为 0 时，本实现使用最小步长 1，因此该范围的不同巨大优先级不再保持精确比例；常规测试的权重 1～5 不受这一饱和影响。

#### 提问 1：为什么 STRIDE_MAX−STRIDE_MIN ≤ PASS_MAX

在固定可运行集合、共同初始值和固定正步长条件下，令 M 为最大步长。初始化的跨度为 0。若某轮所有逻辑累计值位于 [m,m+M]，选中最小值 m 后只会把它增加到 m+p≤m+M；其他值不变，新最小值不小于 m，所以新跨度仍不超过 M。归纳得到结论。这里讨论的是未截断的逻辑累计值。

共同初值或已经满足跨度界是证明前提；它不会自动涵盖任意新加入进程、长时间睡眠后带旧值返回、或任意权重变更。本实验 Stride 保留教学框架的累计值，不额外引入全局放置策略。若要支持相差超过半环的长期休眠场景，需要统一重新放置/重基准或更宽的逻辑计数器；不能声称只靠有符号差就解决任何距离的比较。

#### 提问 2：32 位下 BIG_STRIDE 应取多少

比较采用 `(int32_t)(a->lab6_stride - b->lab6_stride)`：先进行 32 位无符号模减，再按 RISC-V GCC 的有符号表示解释结果，并规范化为 -1、0、1。若真实差绝对值严格小于 2³¹，就能由符号恢复逻辑顺序。恰好相差 2³¹ 无法确定方向，因此不应把它包括在安全范围内。

本实现选择 `BIG_STRIDE=0x7fffffff=2³¹−1`。优先级 0 按 1 处理后，最大步长不超过此值；在前述跨度前提下，任意一对都可正确比较。这个值也提供较高的除法精度，不要求一定选到上限，任何满足范围约束的适当正数都可使用。

跨回绕例子：a=0xfffffff0，b=0x10。a−b 模减后是 0xffffffe0，解释为 −32，因此 a 先执行。a 加上 0x7fffffff 后变为 0x7fffffef，出队再入队后应选择 b。专项测试直接通过真实回调检查这两个选择。

#### 实际实现过程与问题处理

源码阅读发现 `skew_heap_merge` 使用 `comp(a,b)==-1`，因此比较器不能直接返回任意负差值。实现把差值规范化为三值。另一个检查点是库函数删除节点不会自动清空节点字段，故出队后显式 `skew_heap_init`，并清空所属指针。这些问题在实现阶段依据源码契约处理；随后一次宿主编译与测试未观察到编译错误或断言失败，因此本报告记录实际设计处理及验证结果，不额外构造失败迭代。

### Challenge 1：其他基本调度算法与定量比较

**负责人：** B，2512558 张爱迪。

#### 三个独立调度类

实现分别位于 `code/kern/schedule/challenge1_fifo.c`、`challenge1_sjf.c`、`challenge1_prr.c`，由 `challenge1_schedulers.h` 声明 B 的私有接口；公共 `sched.c`、`sched.h`、`proc.[ch]` 和 Makefile 均保持 A 交接状态。它们使用 A 已冻结的 `fifo_sched_class`、`sjf_sched_class`、`prr_sched_class`，不占用 C 的 Stride/CFS 文件。

| 调度类 | 类名 | 选择规则 | 时钟 tick | 目标和局限 |
|---|---|---|---|---|
| FIFO | `fifo_scheduler` | 队首，先到先服务 | 不抢占 | 实现直接，适合无抢占批处理；CPU 型长作业会阻塞后来者 |
| SJF | `sjf_scheduler` | 预计剩余服务最短者，同值保持入队顺序 | 递减估计，不抢占 | 已知服务时可降低平均等待；未来 burst 通常不可知，长作业可能饥饿 |
| Priority RR | `prr_scheduler` | 选剩余信用最大者；同值按队列顺序；信用零者在下次入队时补满权重 | 时间片耗尽触发抢占 | 优先级以权重获得近似比例份额，同时保留 RR 的时间片响应 |

三个类都检查空队列、时间片有效性、重复入队和出队所有权，并同步维护 `run_link`、`rq`、`proc_num`。FIFO 的 `proc_tick()` 故意不设置抢占；SJF 同样不抢占，但它把 `lab6_stride` 当作本配置专用的估计字段。Priority RR 把 `lab6_priority=0` 规整为权重 1，把 `lab6_stride` 当作本配置专用的短期信用，不把它解释为 Stride 调度器的累计 stride。由于每次只选用一种调度类，这些同名字段不会同时承担两种语义。

Priority RR 的真实 QEMU 节选如下。调度类、各优先级计算量和最终比例出现在同一张终端截取中；公开日志保留完整上下文：

![B Priority RR QEMU evidence](images/b-prr-qemu.png)

**SJF 的 burst 估计口径。** 首次入队前，调用者通过 `challenge1_sjf_set_estimate(proc, ticks)` 写入预计剩余 CPU tick；运行时 `proc_tick()` 每次减一。估计值为 0 表示预测只需零 tick，并不表示“没有提供估计”。现有 `alloc_proc()` 把字段初始化为 0，而课程没有用户态设置 burst 估计的接口，因此直接用原版 `priority` 运行 SJF 时，五个子进程同为 0、按 FIFO 破同值，只证明类能接管时钟和队列，不能当作 SJF 优势证据。真实系统可根据历史 burst 做指数平均；本实现把“估计策略”和“调度策略”分开，量化器的理想实验由测试请求预先提供真实 burst，明确测的是估计准确时的下界。要把自定义估计负载纳入 ucore 的正式 QEMU 工作负载，仍需 A 增加受控的测试注入接口，B 没有越权修改公共系统调用。

#### 同一负载的确定性比较

`tools/b_sim.c` 只提供任务到达、完成和 tick 时间线；调度决策全部调用上述生产回调。测试采用 `MAX_TIME_SLICE=5`，时间单位为模拟 tick。混合负载如下，四个算法使用完全相同的五行；SJF 的估计等于真实 burst，是理想信息条件：

| 任务 | 到达 | burst | 优先级 |
|---|---:|---:|---:|
| J0 | 0 | 12 | 1 |
| J1 | 0 | 4 | 2 |
| J2 | 2 | 8 | 3 |
| J3 | 6 | 2 | 1 |
| J4 | 10 | 10 | 4 |

平均完成时间从统一时间原点计；响应时间为首次运行减到达；等待时间为完成减到达再减 burst；吞吐量是 `5 / makespan` 后换算为每 1000 tick 的任务数。`logs/b-algorithm-comparison.log` 的原始结果如下：

| 算法 | 平均完成 | 平均响应 | 平均等待 | makespan | 每 1000 tick 吞吐量 |
|---|---:|---:|---:|---:|---:|
| RR | 25.20 | 7.20 | 14.40 | 36 | 138.888 |
| FIFO | 22.80 | 12.00 | 12.00 | 36 | 138.888 |
| SJF（准确估计） | 18.00 | 7.20 | 7.20 | 36 | 138.888 |
| Priority RR | 20.60 | 9.40 | 9.80 | 36 | 138.888 |

总服务量相同，所以全部完成后 makespan 和吞吐量相同；差异体现在任务何时获得服务。SJF 在该负载上把平均等待从 RR 的 14.40 降到 7.20，但它依赖估计；RR 的首响应优于非抢占 FIFO；Priority RR 在回应高权重与保持短时间片之间折中。本表只说明这一组确定性模型，不足以宣称 SJF 在所有突发未知场景都最好。

第二个负载让四个任务在时刻 0 同时到达，均为 1000 tick 服务量，权重分别为 1、2、3、4，在共同 400 tick 饱和窗口内记录实际服务：

| 算法 | 权重 1 | 权重 2 | 权重 3 | 权重 4 | 现象 |
|---|---:|---:|---:|---:|---|
| RR | 100 | 100 | 100 | 100 | 完全不看优先级 |
| FIFO | 400 | 0 | 0 | 0 | 前面的 CPU 型任务独占窗口 |
| SJF | 400 | 0 | 0 | 0 | 估计相同，按 FIFO 破同值 |
| Priority RR | 40 | 85 | 120 | 155 | 近似按 1:2:3:4 扩大，短窗口有取整边缘 |

长程宿主测试另在 40000 tick、8000 次派发中观察 Priority RR：权重 1..4 实际取得 `800/1601/2400/3199` 次，目标为 `800/1600/2400/3200`；偏差不超过一次派发。该结果验证了权重信用，而不是把 400 tick 窗口的四个整数当作无限精确比例。

#### 真实 QEMU 的统一有限负载

为避免只有文本表格而缺少内核运行结果，新增 B 独占的 `code/user/challenge1_workload.c`：五个子进程先 `yield` 等待同一绝对开始时刻，再分别设置优先级 1..5，每个执行完全相同的运算量 `1000000 × 50` 轮，并在退出码中携带首次派发响应毫秒数和完成毫秒数。`tools/run_b_qemu_matrix.sh` 在四个调度配置下分别清理、构建并运行该负载，完整原始记录位于 `logs/b-qemu-workload/`，汇总为：

| 调度配置 | 平均响应 ms | 平均完成 ms | makespan ms | 每 1000 ms 完成数 |
|---|---:|---:|---:|---:|
| RR | 44.00 | 1034.00 | 1090 | 4.587 |
| FIFO | 436.00 | 650.00 | 1090 | 4.587 |
| SJF（零估计） | 440.00 | 660.00 | 1100 | 4.545 |
| Priority RR | 82.00 | 916.00 | 1120 | 4.464 |

RR 的五个完成时刻集中在 910～1090 ms；FIFO 按当时的就绪顺序形成约 210～220 ms 一档的串行完成；SJF 与 FIFO 几乎相同，直观验证“零估计按入队顺序破同值”的退化。Priority RR 中权重 5 的任务约 630 ms 完成，权重 3、4、2、1 分别为 890、920、1020、1120 ms，高权重整体更早完成；权重 4 略晚于权重 3 的 30 ms 差异来自本次墙钟采样和短窗口，并不改变长程回调测试中的比例结论。

QEMU 表只报告运行毫秒可直接观测的响应、完成、makespan 和吞吐量，没有把包含抢占暂停的墙钟区间冒充纯 CPU 服务时间，因此不据此伪造精确等待时间；精确等待量仍由上面的确定性 tick 模型给出。四份 QEMU 日志均出现相同负载参数、各自真实类名和 `init check memory pass.`。这些墙钟数字会随宿主负载波动，不能与固定的宿主 tick 数值混为同一单位。

#### 适用场景与使用边界

FIFO 适合可预测、以顺序批处理为主且不要求公平响应的系统；交互系统需要抢占，否则一个长循环即可饿死队列。SJF 在 burst 已知或可稳定预测的批处理中最能压缩平均等待，但必须处理估计误差和长作业饥饿。RR 适合要求响应上界和任务之间近似平等的通用场景。Priority RR 适合“先用时间片保证响应，再按权重分配 CPU”的服务分级；权重必须限制为有效值且饥饿边界由最小权重 1 保证，若业务要求硬实时优先级，仍需截止期或带宽保留机制，当前教学实现没有提供该保证。

### Challenge 2：简化 CFS

**负责人：** C，2513582 张子芊。

#### 实现与接口

独立文件 `code/kern/schedule/challenge2_cfs.c/.h` 导出 `cfs_sched_class`，名称为 `cfs_scheduler`，实现 init/enqueue/dequeue/pick_next/proc_tick 五个回调，以及进程状态重置和只读 vruntime 查询接口。

本实现用 PID 索引的旁表存储 PCB owner 与 64 位 vruntime，不增加公共 PCB 字段。MAX_PID=8192 时，在 RV64 上约占 128 KiB 静态内存。新 PID 分配后由 C 所属 `do_fork` 调用 `challenge2_cfs_fork_init`，即使 PID 和 PCB 地址都被复用，也会重置旧历史。旁表只服务一个活动 CFS 队列，不能同时初始化两个活动队列或在运行中重置。

权重 w 限定在 [1,1024]，每次 tick 计费 `ceil(1048576/w)`。等待进程通过链表组织，选择时扫描最小 vruntime，平手按队列顺序。运行进程不在等待队列内，所以每次 tick 同时考虑它与等待队列最小值，单调推进 `min_vruntime`。新任务和落后于 floor 的唤醒任务入队时被放到 floor，避免从零开始无限补偿。

运行进程领先等待最小者超过 1048576 时请求调度；最大连续时间片用尽也请求调度。pick_next 本身不增加 vruntime，因此没有发生 tick 的一次选择或主动让出不会被按完整片计费。tick 以下的运行仍无法精确计量，这是简化的计时粒度限制。

#### 加权公平性的依据

设进程 i 累计获得 tᵢ 个 tick，归一化后的权重为 wᵢ，常数 K=1048576，则其虚拟时间增量约为 tᵢK/wᵢ。持续选择最小虚拟时间，会使不同进程的标准化服务量趋近，从而得到 tᵢ/tⱼ≈wᵢ/wⱼ。权重较大的任务每运行一个 tick 增加的虚拟时间较少，所以能够获得更多运行机会。

实现使用向上取整，避免整数商为零，并且可以只用整数运算。取整引入的小偏差、一个 tick 的计时粒度及抢占粒度都会影响短期结果；权重超过 1024 后统一按 1024 处理。因此这里保证的是所支持权重范围内的近似加权公平，不是任意优先级数值的精确比例。

#### 状态生命周期与规格

| 功能 | Pre-Condition | Post-Condition |
|---|---|---|
| fork 状态重置 | 新 PID 已分配，子进程尚未唤醒 | owner 更新为新 PCB，vruntime 从当前 floor 开始 |
| 入队/唤醒 | 进程不属于任何运行队列，链表节点独立 | 修复时间片，vruntime 不落后于 floor，数量与所属同步 |
| 选择与出队 | 队列状态有效 | 选择最小 vruntime；选择不收费，出队恢复独立节点 |
| tick 计费 | 当前运行进程在等待队列之外 | 按权重收费，联合运行者和等待者推进 floor，必要时请求调度 |

旁表同时记录 owner 指针和 PID，但只依靠二者仍不能识别“同一地址上的 PCB 与 PID 一起复用”。因此显式 fork 钩子不可省略；自测正是让同一 PCB 使用同一 PID，再检查重置后 vruntime 不继承旧值。

#### Stride 与本简化 CFS 的比较

| 对比点 | Stride | 简化 CFS |
|---|---|---|
| 累计量更新时机 | 选中进程时增加步长 | 每次运行 tick 后增加虚拟时间 |
| 选择依据 | 最小 stride | 最小 vruntime |
| 数据结构 | 斜堆 | 链表扫描与独立旁表 |
| 提前让出 CPU | 本次选择已经收取一步 | 按已观察到的 tick 收费，片内不足一个 tick 的运行无法细分 |
| 数值处理 | 32 位回绕，比较依赖半环距离界 | 64 位累计，避免复用 Stride 的 32 位字段 |
| 优先级解释 | 倒数步长，极大权重受最小步长约束 | 线性权重截断到 1～1024 |

#### 最终提示词与规格

完整正文见 [Challenge Prompt：C Prompt 1、2](challenge_prompt.md)。规格把状态生命周期、最小值选择、tick 计费和验证分开，要求实际代码实现；测试必须调用真实回调，不能用独立算法模拟替代内核证据。

#### 与 Linux CFS 的差别

教学实现保留 vruntime 和最小值选择思想，但使用 O(n) 链表扫描、线性截断权重和 tick 计时；没有红黑树、nice 权重表、纳秒计费、多核迁移或组调度。Linux CFS 设计文档描述了红黑树时间线及 `min_vruntime` 等机制；该文档也说明现代公平调度正向 EEVDF 演进，故这里实现的是实验所指的经典 CFS 思路。[Linux 内核 CFS 设计文档](https://docs.kernel.org/scheduler/sched-design-CFS.html)

#### 实际实现与验证状态

实现时采用独立旁表来保持 A 的 PCB 初始化边界，又增加 fork 钩子解决 PID 重用问题。独立测试覆盖 pick 无 tick 不收费、零和超大权重、唤醒 floor、PID/PCB 同时复用、等权和加权 tick 分配。用户在 WSL 执行宿主测试后，这些接口断言全部通过；这证明宿主环境下代码可编译、回调可运行，CFS 的 QEMU 实测见 5.4。

## 五、测试与验证

### 5.1 C 的测试矩阵与证据状态

| 项目 | 可执行证据 | 验证状态 |
|---|---|---|
| Stride 空队列、时间片、权重边界 | stride_c_selftest | 宿主接口测试通过 |
| Stride 斜堆非根删除和节点一致性 | 递归验证 parent、所属、数量和排序 | 宿主接口测试通过 |
| Stride 跨回绕及再次选择 | 两次选择和实际回绕值断言 | 宿主接口测试通过 |
| Stride 1:2:3:4:5 | 15000 次真实回调选择，打印各计数 | 宿主接口测试通过 |
| CFS 状态、计费与 PID 重用 | challenge2_cfs_selftest | 宿主接口测试通过 |
| CFS 等权及加权公平性 | 各 60000 tick 回调驱动，打印分配数 | 宿主接口测试通过 |
| 原始 priority.c | Stride/CFS 各自启动并保存原始输出 | 已运行，见 5.4 |
| 同口径用户负载 | challenge2_fair，五子进程统一绝对时间窗 | 两种策略均完成，见 5.4 |
| 完整内核及评分 | 六配置 make grade | RR 已合并，见第七节 |

宿主接口测试使用真实调度源码、真实 PCB/调度头文件及真实链表/斜堆；宿主适配器只提供输出和 panic。它能检验算法状态，却不会执行 RISC-V 特权指令、上下文切换、实际时钟中断、COW 或用户程序。因此接口测试通过也不能替代内核构建和 QEMU。

### 5.2 priority.c 的观测与比例口径

保留原始 `user/priority.c`，按权重 1～5 比较各子进程 acc。它使用开机以来的绝对时间阈值，而非每个子进程独立运行满 2 秒，且最终 `sched result` 进行了整数舍入。因此应保留原始 acc，再计算 accᵢ/Σacc 与 wᵢ/15 的差；不能只看末行是否精确等于 1 2 3 4 5。

新增 `challenge2_fair.c` 使用同一绝对开始/结束时间，重复相同计算体，父进程回收后打印权重和计数；用 `tools/analyze_fair.py` 生成份额表。仍需警惕 fork 启动超过预留 500ms、调度噪声和短测试窗口，建议重复三次。循环计数是吞吐代理，独立回调测试中的 tick 才是该测试驱动显式记录的 tick，二者不可混称真实内核 CPU 时间。

### 5.3 C 的实际日志与截图

C 在 WSL 执行 `bash tools/run_c_unit.sh`，进程正常返回 shell。原始输出已保存为 [宿主接口测试日志](../logs/c-scheduler-unit.log)，并与用户发回的终端文本核对一致。末行是 `[C scheduler interface suite] PASS (host callbacks; QEMU still required)`。

加权测试中，权重和为 15，理论份额为 wᵢ/15。实际结果如下：

| 权重 | Stride 实测 picks（共 15000 次） | CFS 加权实测 ticks（共 60000） | 两者本次实测份额 | 理论份额 |
|---|---:|---:|---:|---:|
| 1 | 1000 | 4000 | 6.6667% | 6.6667% |
| 2 | 2000 | 8000 | 13.3333% | 13.3333% |
| 3 | 3000 | 12000 | 20.0000% | 20.0000% |
| 4 | 4000 | 16000 | 26.6667% | 26.6667% |
| 5 | 5000 | 20000 | 33.3333% | 33.3333% |

另一次 CFS 等权测试将五个任务权重都置为 1，60000 次 tick 中每个任务恰好获得 12000 次，即各占 20%。本次加权结果的计数比例均为 1:2:3:4:5，与理论份额的相对误差均为 0；表中小数仅为显示舍入。这是当前固定任务集合和确定性测试驱动下的实测结果，不能外推为任何用户负载都没有误差。

Stride 测试统计的是选择次数，断言允许每个目标计数上下浮动 2 次；CFS 测试统计显式调用 proc_tick 的次数，断言允许目标值的 2% 偏差。此次实际结果均恰好等于目标。两种测试没有使用同一“时间”单位，所以这里只比较归一化份额，不据此比较执行速度或真实 CPU 时间。

溢出测试实际选中 PID 100，累计值回绕至 `0x7fffffef`，重新入队后选中 PID 101；边界、非根删除、CFS 唤醒和 PID 重用均打印 PASS。用户提供的真实终端截图如下。QEMU 截图见 5.4。

![Stride 与 CFS 宿主接口测试完整输出](images/scheduler-interface-tests.png)

该截图和日志能证明独立调度模块通过了此次接口测试。它们没有执行 copy_mm、真实 fork、COW 缺页、中断入口或上下文切换，相关整机运行结果另列于 5.4。重复入队的致命断言也没有在这次正常测试中主动触发，不能把它列作本次已运行用例。

### 5.4 WSL 下的 QEMU 联调结果（关机修订前）

A 在同一套 RISC-V 64 位工程中切换 Stride 和简化 CFS，分别运行 priority 与 challenge2_fair。下表为终端截图转录，保留了两次 Stride 原始测试。详见 [逐项计数和份额](../logs/qemu-counts.csv)。

#### 原始 priority 测试

| 调度器 | 权重 1 | 权重 2 | 权重 3 | 权重 4 | 权重 5 | sched result |
|---|---:|---:|---:|---:|---:|---|
| stride-priority-1 | 668000 | 984000 | 1312000 | 1604000 | 1976000 | 1 1 2 2 3 |
| cfs-priority | 456000 | 936000 | 1304000 | 1816000 | 2172000 | 1 2 3 4 5 |
| stride-priority-2 | 636000 | 988000 | 1328000 | 1676000 | 2032000 | 1 2 2 3 3 |

三次测试的 acc 都随权重递增。Stride 首次选择时按默认权重 1 增加累计值，子进程运行后才设置各自的权重。按每个 tick 10 ms、最长 5 tick 一个时间片估算，约 2 秒内只有约 40 个完整时间片。启动顺序、短时间窗与整数舍入均可能影响结果。下一组实验同时改变负载和计时方式，不能单独确定各因素的影响。

#### 统一负载 challenge2_fair

两个调度器均打印了 500 ms 的开始时间与 5500 ms 的结束时间，五个进程共用 5 秒统计窗口。计数份额为本进程 count 除以五个进程的 count 总和。理论份额为权重除以 15。

| 权重 | 理论份额 | Stride count | Stride 份额 | CFS count | CFS 份额 |
|---:|---:|---:|---:|---:|---:|
| 1 | 6.67% | 165823 | 6.55% | 168811 | 6.58% |
| 2 | 13.33% | 321841 | 12.71% | 338225 | 13.19% |
| 3 | 20.00% | 497149 | 19.64% | 506668 | 19.75% |
| 4 | 26.67% | 705608 | 27.87% | 701650 | 27.36% |
| 5 | 33.33% | 841346 | 33.23% | 849564 | 33.12% |

以权重 1 的计数为基准，Stride 为 1.00 ∶ 1.94 ∶ 3.00 ∶ 4.26 ∶ 5.07，CFS 为 1.00 ∶ 2.00 ∶ 3.00 ∶ 4.16 ∶ 5.03。本轮各权重的计数份额与理论份额之间的最大绝对偏差分别为 1.20 和 0.69 个百分点。两者都接近按权重分配的预期。每种配置仅有一轮该负载数据，不能据此断言一种算法长期更公平。循环计数仅近似反映获得的计算量。

#### 退出与验收边界

两次统一负载均打印了 `[C FAIR] complete`。以下五张截图均来自关机修订前。用户进程退出、内存检查通过后，init_main 返回触发了 do_exit 对 initproc 的保护。第七节的最终运行已消除该 panic。上述负载没有单独覆盖 COW 的全部异常分支。

#### QEMU 原始截图

![stride-priority-1](images/stride-priority-1.webp)

![cfs-priority](images/cfs-priority.webp)

![stride-priority-2](images/stride-priority-2.webp)

![stride-fair](images/stride-fair.webp)

![cfs-fair](images/cfs-fair.webp)

### 5.5 B 的阶段测试记录

B 的最小复现入口是 `bash tools/verify_b_wsl.sh smoke`；它先执行 `tools/run_b_unit.sh`，再分别以 `rr`、`fifo`、`sjf`、`prr` 构建并启动原版 `priority`。统一有限负载另由 `bash tools/run_b_qemu_matrix.sh` 运行，结果见前述 QEMU 表与 `logs/b-qemu-workload/summary.log`。本次 WSL 工具链为 `riscv64-unknown-elf-gcc`、`qemu-system-riscv64`。B 在此阶段的四组 QEMU 日志均到达内核、出现对应类名、完成用户进程并打印 `init check memory pass.`；后续 `idleproc/initproc cannot exit` 是现有教学内核的保护性 panic，不是调度断言。

| 策略 | 类名 | 本次 `sched result` | 解释 |
|---|---|---|---|
| RR | `RR_scheduler` | `1 1 1 1 1` | 五进程近似等额，符合无优先级 RR |
| FIFO | `fifo_scheduler` | `1 0 0 0 0` | 持续计算的队首进程不抢占，后来者几乎得不到服务，符合非抢占局限 |
| SJF | `sjf_scheduler` | `1 0 0 0 0` | 原版用户程序没有 burst 估计入口，全部零值按 FIFO 破同值 |
| Priority RR | `prr_scheduler` | `1 2 3 4 4` | 份额随权重上升；末项受墙钟采样和取整影响，接近目标权重 5 |

QEMU 墙钟结果验证真实内核运行趋势；精确到确定性 tick 的等待时间与长程比例仍取自生产回调驱动的 `logs/b-algorithm-comparison.log`，两组数据分开标注。原始 priority 没有提供估计值，SJF 的同值选择接近 FIFO。估计值对顺序的影响以宿主回调测试为依据。

## 六、实验总结与收获

### 对操作系统的理解

#### B（2512558 张爱迪）

调度策略真正依赖的是三项分开的状态：当前进程在不在队列、还可以连续运行多久、下一个应选谁。RR 用链表处理第一和第三项，用 `time_slice/need_resched` 处理第二项；FIFO 故意不消费抢占机会；SJF 改变排序键；Priority RR 则同时维护时间片和长期权重信用。把这些状态混在一起，往往不是“算法不工作”，而是 `rq`、链表节点和计数在 yield、睡眠或重复入队后失配。

公平不是所有进程每轮拿一样多。RR 的公平是响应与调度次数近似相等；Priority RR 的公平是长程服务份额接近权重，同时在每个时间片边界保留重新选择的机会。指标也必须对应目标：SJF 用平均等待说明收益，FIFO 的响应差揭示非抢占代价，吞吐量只在工作量与完成区间一致时才可横向比较。SJF 的 burst 与真实服务之间的信息差，是算法适用性的核心，而非实现细节。

#### A（2513613 李佳凝）

时间片耗尽只提出调度请求，是否切换还取决于返回位置和候选进程。课堂上的抢占在这里分成节拍计费、检查标志和保存现场三步。单 hart 上关闭本地中断能保护队列，多核下还需要跨核同步和负载均衡。

#### C（2513582 张子芊）

调度公平性需要明确计费对象。Stride 的累计值反映调度机会，简化 CFS 的虚拟时间反映 tick 粒度下的加权运行量；提前 yield 时这两种记账方式不同。运行队列只包含等待执行的进程，当前进程在队列外运行，因此队列数量不能直接当成系统全部可运行进程数。

原理课中的比例份额在实验中具体表现为倒数步长或倒数权重计费；抽象优先队列则落实为 PCB 内嵌节点及父子指针。无符号溢出是模运算，正确比较依赖距离界，不能忽略其数学前提。COW 不属于调度策略，却是 priority 测试能够成功 fork 和退出的重要支撑。

实验没有覆盖多核负载均衡、NUMA 迁移、调度组隔离、实时期限保证、现代 EEVDF 的 eligible/deadline 选择，以及高精度计时。这些原理不能从本单 hart 教学实现直接推断。

### AI 协作开发的经验

#### B（2512558 张爱迪）

提示词需要把字段含义、回调调用顺序和“选中候选进程后由框架立即将其出队”讲清楚，否则容易在 pick_next 里重复出队，或把 Stride 字段误用于其他策略。测试先驱动生产回调核对边界和交错，再进入 QEMU；这样能区分算法错误、公共启动错误和测量误差。官方注入测试函数通过而评分外壳产出为空时，应保留两份证据并定位到启动参数，不能用“代码断言都过了”替代正式评分结论。

#### A（2513613 李佳凝）

测试条件也需要核对。晚加入任务的等待时间受已有累计值影响，应记录队列状态和选择顺序，避免把某一种算法的预期套用到所有调度器。

#### C（2513582 张子芊）

提示词先绑定真实接口，再逐项列出前置条件和可检查结果，比只提出算法名称更容易发现遗漏。本次源码检查提前识别了比较器返回值契约、移除后节点清理和 PID 重用问题。测试设计也应同时约束“测了什么”和“没有执行什么”：源代码、自测、QEMU 和评分属于不同层次，待运行结果必须保留待验证状态。



### A 的启动排查记录
Stride 已生成 bin/ucore.img。使用原 loader 时 OpenSBI 显示 Next Address 为 0，手动指定 -kernel 后变为 0x80200000，但仍未见内核首行。检查 entry.S 发现只建立了根页表第 511 项，高地址跳转之前缺少低地址取指映射。参照小组 Lab5 在第 2 项添加临时恒等映射，转入高地址后删除并刷新 TLB，复测已进入 uCore，随后定位到下一个写缺页问题。

### 启动后的首次写缺页
WSL 中已进入 uCore，check_alloc_page 和 check_pgdir 通过。QEMU 首次页异常为 store_page_fault，epc 为 0xffffffffc0206318，tval 为 0x100，对应 check_boot_pgdir 的 strcpy 目标。后续重复的取指异常发生在 0x80200000。此时异常入口尚未由 idt_init 安装。

get_pte 原先给两级非叶项设置了 PTE_U。改用 ptd_create，仅在叶项设置用户权限。沿用本组 Lab5 的兼容性修订，将 check_pgdir 中要求根项 U=1 的断言改为同时检查根项 U=0、用户叶项 U=1。该改动涉及内核自检，保留原始读写测试与评分脚本。补丁见 patches/sv39.patch。修订后 WSL 中已出现 check_boot_pgdir() succeeded!，并完成用户负载。

![修订前首次写缺页](images/fault.webp)


## 七、A 的三人集成与评分复测

### 7.1 启动与退出

早期 grade.sh 使用 loader 装载镜像，并以 -S 暂停 CPU 等待 GDB 连接。WSL 中曾出现 OpenSBI 交接地址为 0 的情况。旧版评分取不到非空串口文件时，仅按默认的 5 分记录该失败，所以 0/5 不能说明六项配置均失败。缺少当时的 QEMU 标准错误，无法单独判明是哪个环节造成空输出。

最终评分统一使用 virt、默认 OpenSBI 和 -kernel bin/ucore.img。评分采用独立串口文件，等待模拟器退出并限制运行时间。每次在新临时目录内执行课程注入，回收前复制 .qemu.out。init_main 回收子进程并通过原有断言后调用 sbi_shutdown，若固件返回仍报错。do_exit 对 idleproc 和 initproc 的保护保留。前文含 panic 的截图来自调整前。

### 7.2 检查范围

与交接前对比，注入器、两份课程测试源文件及原始 priority.c 一致。grade.sh 调整了启动、计时及错误提示。RR 接口、Stride 接口、用户程序和初始化输出分别为 10、10、30、10 分，匹配条件与分值均保持原样。内核 check_pgdir 的历史权限断言调整见前节。三组宿主测试通过，未注入 56 个 C 文件、注入后每种配置 57 个 C 文件通过 RV64 语法检查。对旧手动日志的离线匹配只用于排查，未计入评分。

### 7.3 最终验收结果

2026 年 12 月 18 日，在 WSL 中运行 `bash tools/accept.sh`。六次普通启动和六次注入启动均选中指定调度类，用户进程全部退出，内存检查通过。十二次运行均未出现 panic，普通运行与评分命令的退出码均为 0。每份注入日志均包含 RR 和 Stride 两个接口测试的 PASS 记录。

![六配置验收终端截图](images/grade-summary.webp)

| 配置 | 普通 QEMU 的 sched result | 注入内核 | make grade |
|---|---|---|---|
| rr | [`1 1 1 1 1`](../logs/accept-ZRQGAlaO/rr-qemu.log) | [通过](../logs/accept-ZRQGAlaO/rr-injected.log) | [60/60](../logs/accept-ZRQGAlaO/rr-grade.log) |
| stride | [`1 2 2 3 3`](../logs/accept-ZRQGAlaO/stride-qemu.log) | [通过](../logs/accept-ZRQGAlaO/stride-injected.log) | [60/60](../logs/accept-ZRQGAlaO/stride-grade.log) |
| fifo | [`1 0 0 0 0`](../logs/accept-ZRQGAlaO/fifo-qemu.log) | [通过](../logs/accept-ZRQGAlaO/fifo-injected.log) | [60/60](../logs/accept-ZRQGAlaO/fifo-grade.log) |
| sjf | [`1 0 0 0 0`](../logs/accept-ZRQGAlaO/sjf-qemu.log) | [通过](../logs/accept-ZRQGAlaO/sjf-injected.log) | [60/60](../logs/accept-ZRQGAlaO/sjf-grade.log) |
| prr | [`1 2 3 4 4`](../logs/accept-ZRQGAlaO/prr-qemu.log) | [通过](../logs/accept-ZRQGAlaO/prr-injected.log) | [60/60](../logs/accept-ZRQGAlaO/prr-grade.log) |
| cfs | [`1 2 3 4 5`](../logs/accept-ZRQGAlaO/cfs-qemu.log) | [通过](../logs/accept-ZRQGAlaO/cfs-injected.log) | [60/60](../logs/accept-ZRQGAlaO/cfs-grade.log) |

每一行独立运行同一套 60 分测试。评分检查调度接口、程序执行和初始化输出，没有要求所有策略都得到 1∶2∶3∶4∶5。表中的 sched result 来自普通运行，体现的是短时间窗内的归一化计算量。Stride 和 CFS 的统一负载数据见 5.4，FIFO、SJF 和 Priority RR 的定量比较见 Challenge 1。

### 7.4 原始评分输出

#### rr 本轮 make grade 输出

```text
lab6 injection complete
priority:                (2.2s)
  -check result:                               -RR Scheduler:                             OK
  -Stride Scheduler:                         OK
OK
  -check output:                             OK
Total Score: 60/60
```

#### stride 本轮 make grade 输出

```text
lab6 injection complete
priority:                (2.1s)
  -check result:                               -RR Scheduler:                             OK
  -Stride Scheduler:                         OK
OK
  -check output:                             OK
Total Score: 60/60
```

#### fifo 本轮 make grade 输出

```text
lab6 injection complete
priority:                (2.1s)
  -check result:                               -RR Scheduler:                             OK
  -Stride Scheduler:                         OK
OK
  -check output:                             OK
Total Score: 60/60
```

#### sjf 本轮 make grade 输出

```text
lab6 injection complete
priority:                (2.1s)
  -check result:                               -RR Scheduler:                             OK
  -Stride Scheduler:                         OK
OK
  -check output:                             OK
Total Score: 60/60
```

#### prr 本轮 make grade 输出

```text
lab6 injection complete
priority:                (2.1s)
  -check result:                               -RR Scheduler:                             OK
  -Stride Scheduler:                         OK
OK
  -check output:                             OK
Total Score: 60/60
```

#### cfs 本轮 make grade 输出

```text
lab6 injection complete
priority:                (2.1s)
  -check result:                               -RR Scheduler:                             OK
  -Stride Scheduler:                         OK
OK
  -check output:                             OK
Total Score: 60/60
```
