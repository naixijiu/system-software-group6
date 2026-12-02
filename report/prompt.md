# Lab5 普通任务 Prompt

## A（2513613 李佳凝）

### Prompt 1：系统调用、双向异常返回与进程控制

[PROMPT]

以 B/C 已完成的工作包为基线，实现 A 的模块一、四及 Lab3 恢复：补齐 `syscall.c` 的九个 `sys_*` 和分发入口、`trap.c` 的异常/中断处理、`trapentry.S` 的恢复宏和 C 入口，以及 `do_exit/do_yield/do_kill`。保留原实验注释，本人区域用学号 2513613；不覆盖 B/C 的实现；联调若发现阻塞所需公共依赖，单独列明最小修复与证据。先核对接口，再给最小补丁、真实验证和问题说明。若原测试因编译优化消除目标指令而出现兼容性差异，允许统一调整用户程序调试优化级别，保留内核优化和原评分/测试源码，记录反汇编、实际参数及回归结果。

[RELY]

用户库约定 a0 为调用号、a1～a5 为参数、a0 为返回值；`ecall` 为 4 字节。B 提供创建、装载、等待及调度，C 提供地址空间复制、引用计数、`cow_resolve(mm,addr)` 与安全写回。`SAVE_ALL` 使用 sscratch 换栈，trapframe 含 32 个通用寄存器和 status/epc/tval/cause，共 36 个机器字。当前为单 hart。

[GUARANTEE]

合法调用分发到对应 do_*，越界或空表项返回 `-E_INVAL`；指针按实际访问范围检查。用户 ecall 只推进一次 epc，COW 写缺页成功保持 epc 重试。返回 U 态前 sscratch 保存内核栈顶，返回 S 态保持为零，sp 最后恢复。时钟中断重设下一事件并提出调度请求。退出先切换启动页表，只有最后 mm 持有者释放用户页/页表；留下僵尸 PCB/内核栈给 wait，唤醒父进程并把子进程移交 init。yield 置调度标志；kill 置退出标志并唤醒可中断等待者。保护 idle/init，拒绝无效目标，不修改评分逻辑，不伪造日志。

[SPECIFICATION]

- syscall：Pre 为 current/tf 有效；Post 为按约定传参和写回；Case 包括九个入口、负号/越界/未实现编号及非法用户指针。
- trap/restore：Pre 为 SAVE_ALL 保存完整现场；Post 为 U/S 双向恢复及用户异常退出；Case 包括用户 ecall、时钟抢占、COW 成功/失败、真正只读写入及内核异常。
- exit：Pre 为当前不是 idle/init；Post 为 mm 引用释放、僵尸及退出码建立、父进程唤醒、孤儿移交且不再返回；Case 包括共享 mm、COW 多引用页、已有僵尸子进程。
- yield/kill：Pre 为合法当前进程或 PID；Post 为重新调度或退出请求生效；Case 包括可中断睡眠、重复 kill、无效 PID 和受保护进程。
- 验证：记录构建、实际用户程序与 cowtest；完整评分由 B 组织，若本环境也能执行则保留原始结果；不把历史夹具日志当联调证据。

### Prompt 2：双重 GDB、QEMU 与 TCG

[PROMPT]

依据实际 ELF 和当前 QEMU 版本，整理并尽可能执行用户 ecall→内核 syscall→sret 的客户机调试，再用宿主 GDB 观察 QEMU 的异常处理与返回；给出命令、寄存器观测、源码解释及真实状态。

[RELY]

内核 ELF 为 `bin/kernel`，所选用户 ELF 为 `obj/__user_<name>.out`，用户符号须另行加载。客户机 GDB 接 QEMU gdbstub，宿主 GDB 调试 QEMU 进程，两者职责不同。宿主级源码调试需要匹配版本的 QEMU 调试符号及 ptrace 权限。

[GUARANTEE]

用反汇编确定实际 ecall/sret 地址，不硬编码示例地址；避免将首次进入用户态的 sret 当系统调用返回。分清 TCG 翻译阶段与生成代码执行阶段，说明翻译块缓存使翻译断点不一定每次触发。保存真实命令和输出，未执行步骤标为待验证，不编造截图或互动经历。

[SPECIFICATION]

Pre：代码可启动，内核/用户符号可读，双重调试所需工具与权限齐备。Post：记录 ecall 前、异常入口、syscall 返回、sret 前后 PC/特权状态/参数与结果，解释 QEMU 对应流程；若受阻则交付可执行步骤和确切阻塞。Case：用户符号缺失、同名 syscall、地址变化、缓存翻译块、宿主断点暂停导致客户机 GDB 无响应。


## B（2512558 张爱迪）

### Prompt 1：创建并加载第一个用户进程

[PROMPT]

- 任务：完成 Lab5 功能模块二，在 C 已恢复的内存基础上补齐 `alloc_proc`、`proc_init`、`kernel_thread`、`init_main`、`user_main`、`kernel_execve`、`do_execve`、`load_icode` 和 `do_wait`，把系统从只有内核线程推进到首个用户程序在 U 态运行并在退出后被父进程回收。
- 操作要求：以当前 C 工作包为代码基线，只在 B 的进程基础、用户装载和公共辅助区域修改；参考只读的 Lab4 最终仓库恢复进程 PCB、内核栈和调度基础，保留 C 的 `do_fork/copy_mm` 及 A 的退出、trap、syscall 实现，不整文件覆盖。保留实验注释，把 B 区域的 `YOUR CODE` 替换为学号 `2512558`；接口不一致时先说明本模块对 `do_exit`、`forkret/__trapret`、`copy_to_user` 和 mm 回收契约的依赖。
- 输出要求：给出最小补丁、完整启动调用链、ELF 装载过程、trapframe 关键字段、失败资源归属和真实构建/运行结果；若 A 的接口尚未接入，只验证 B 文件可独立编译并明确阻塞点，不补假系统调用或修改评分逻辑。

[RELY]

- 指导书列出的模块二函数为 `init_main`、`alloc_proc`、`kernel_thread`、`do_wait`、`user_main`、`kernel_execve`、`do_execve`、`load_icode`；`proc_init` 负责先建立 idleproc，再由它创建 initproc。
- 当前 `proc.c` 中 B 区域仍是骨架；`proc.h` 已有 `exit_code`、`wait_state`、`cptr/yptr/optr`，并声明了 `do_wait/do_execve`。C 的 `copy_mm` 已按无 mm、CLONE_VM、普通复制三种路径实现，B 的 `do_fork` 调用应沿用现有 `alloc_proc → setup_kstack → copy_mm → copy_thread → 登记关系 → wakeup_proc` 结构。
- 既有辅助接口包括 `setup_kstack/put_kstack`、`setup_pgdir/put_pgdir`、`get_pid/hash_proc/unhash_proc`、`set_links/remove_links`、`mm_create/mm_map/exit_mmap/mm_destroy`、`pgdir_alloc_page/get_page`、`copy_to_user` 和 `schedule`。
- RISC-V trapframe 使用 `gpr.s0/s1` 传递内核线程入口和参数，用 `status` 的 `SSTATUS_SPP/SSTATUS_SPIE` 控制 `sret` 的返回特权级和中断状态；用户栈区为 `[USTACKTOP-USTACKSIZE, USTACKTOP)`，第一条用户指令入口来自 ELF 的 `e_entry`。
- Makefile 将 `obj/__user_<name>.out` 作为二进制目标链接进内核，`KERNEL_EXECVE/KERNEL_EXECVE2` 通过对应起止符号取得 ELF 内容和大小；完整 `make grade` 由 B 在 A/C 接口齐备后执行。

[GUARANTEE]

- `alloc_proc` 返回不会误用未初始化字段的 PCB：状态为 `PROC_UNINIT`、`pid=-1`、内核栈和 trapframe 为空、`pgdir=boot_pgdir_pa`，并清零 context、名称、等待状态和全部父子兄弟链接。
- `kernel_thread` 构造合法的内核线程 trapframe，使新线程首次恢复后进入 `kernel_thread_entry` 并以 `fn(arg)` 开始执行；initproc 始终为 pid 1，父进程为 idleproc。
- `init_main` 创建 `user_main` 并持续等待所有用户态子进程退出，最后一个子进程回收后进程树、进程数、空闲页和 kmalloc 占用恢复到预期状态。
- `load_icode` 只接受范围合法的 ELF32/ELF64 头及 `PT_LOAD` 段；正确映射段权限、复制文件内容、清零 BSS、建立用户栈，并把入口、用户栈顶和用户态 `sstatus` 写入 trapframe。
- `kernel_execve` 不能只调用 `do_execve` 后返回到内核 C 栈；地址空间准备成功后必须转入 `forkret/__trapret/sret` 返回路径。`do_execve` 在装载前释放旧 mm 的当前持有权，失败时清理新建资源并按既有退出契约处理。
- `do_wait` 区分指定 pid 与任意子进程，正确睡眠和唤醒；回收僵尸子进程前通过 `copy_to_user` 写回退出码并检查 bool 返回值，禁止绕过 COW 直接解引用用户指针。最后在临界区解除哈希和进程树关系，释放内核栈及 PCB。
- 所有失败路径按资源申请逆序回滚，避免泄漏、重复释放或留下已登记但不可运行的进程；不修改评分脚本，不以预期输出代替真实运行记录。

[SPECIFICATION]

- **alloc_proc**
  - Pre-Condition：kmalloc 和进程全局链表已可初始化，调用者尚未分配 PID。
  - Post-Condition：返回字段完整且安全的未初始化 PCB；分配失败返回 NULL。
  - Case：普通新建、idleproc 特判、initproc 创建、后续等待字段和进程关系复用。
- **proc_init / kernel_thread**
  - Pre-Condition：页管理、VMM 和调度器基础已初始化，current 可设为 idleproc。
  - Post-Condition：idleproc 复用 bootstack 且 pid 为 0；initproc 为可运行内核线程、pid 为 1，并通过共享内核 mm 路径创建。
  - Case：PCB 或内核栈分配失败触发 panic、首次 context/trapframe 恢复、内核线程参数传递。
- **init_main / user_main**
  - Pre-Condition：initproc 已进入 `init_main`，`user_main` 尚是内核线程。
  - Post-Condition：`user_main` 选择 TEST 指定程序或默认 `exit`，通过 `kernel_execve` 转为用户进程；`init_main` 在全部子进程回收后输出稳定收尾信息。
  - Case：无 TEST、`-DTEST=<program>`、创建 user_main 失败、多个用户或孙进程退出。
- **do_execve / load_icode**
  - Pre-Condition：二进制位于内核可访问内存，当前进程准备替换映像。
  - Post-Condition：旧 mm 按引用计数回收；新 mm、pgdir、VMA、代码/数据/BSS、用户栈和 trapframe 完整建立，CPU 可从 `e_entry` 在 U 态执行。
  - Case：头部或段范围非法、空段、BSS 跨页、页分配失败、栈映射失败、旧 mm 仍被 CLONE_VM 共享。
- **kernel_execve**
  - Pre-Condition：`do_execve` 成功且 `current->tf` 已配置为用户入口现场。
  - Post-Condition：控制流经 `forkret` 进入统一 trap 返回路径，不再像普通函数一样返回 `user_main`。
  - Case：首次从 S 态进入 U 态、exec 失败时交给既有 `do_exit` 路径处理。
- **do_wait**
  - Pre-Condition：调用者是具有子进程的父进程，退出码指针可为 NULL 或合法用户可写地址。
  - Post-Condition：找到并回收一个目标僵尸子进程，退出码安全写回，父进程被唤醒后重新扫描；无合格子进程时返回 `-E_BAD_PROC`。
  - Case：等待指定子进程、等待任意子进程、子进程未退出时睡眠、非法退出码指针、父进程被终止、`waitpid` 重复等待。
- **验证**
  - Pre-Condition：A 的 syscall/trap 接口已接入，代码能够完整构建。
  - Post-Condition：运行默认程序和 `make build-cowtest` 对应的用户程序，检查 `kernel_execve` 输出、用户态返回、wait 回收和 `init check memory pass`；保存真实命令、日志和必要截图。

## C（2513582 张子芊）

### Prompt 1：恢复内存管理基础

[PROMPT]

- 任务：以本次 lab5.zip 解压的 lab5_new 为代码根目录，补全 C 负责的 kern/mm/default_pmm.c、kern/mm/pmm.c 中 Lab2/Lab4 缺失代码，为用户进程复制建立内存基础。
- 操作要求：参考本工作区 lab4_github_20261120/code/kern/mm/ 的历史实现，按函数迁移并适配本次内存信息与 Sv39，不整文件覆盖。保留实验注释和原署名，本人填写处注明学号 2513582；不修改 A/B 的函数或评分文件。
- 输出要求：给出最小补丁、迁移说明和实际核对结果；受其他模块缺失阻塞时说明依赖，不补桩掩盖问题。

[RELY]

- default_pmm.c 的 Lab2 区域缺失，basic_check/default_check 已存在。
- pmm.c 已有 get_pte、get_page、page_remove_pte、unmap_range、exit_range；需要恢复页初始化和 Lab4 页映射缺失部分。
- pmm.h 提供页分配、映射及引用计数接口；get_pte 按 PDX1/PDX0/PTX 遍历 Sv39 页表。

[GUARANTEE]

- 补齐默认分配器及管理器定义，支持空闲块按地址管理、首次适应分配、拆分和相邻合并。
- 恢复适配本次布局的 page_init、page_insert、page_remove；保留现有辅助实现，避免重复定义。
- 引用计数、TLB 和失败资源处理正确，不修改原检查断言。

[SPECIFICATION]

- **空闲页管理**
  - Pre-Condition：可管理物理页区间合法，初始化顺序正确。
  - Post-Condition：占用页不进入空闲表；分配返回连续页或 NULL；释放恢复空闲数量并合并相邻块。
  - Case：恰好分配、拆分、内存不足、前后相邻合并。
- **page_insert / page_remove**
  - Pre-Condition：页目录有效，待映射页及权限合法。
  - Post-Condition：插入成功返回 0，失败返回负错误码；删除仅影响目标映射，引用归零才释放页，TLB 与新映射一致。
  - Case：新映射、覆盖不同页、同页更新权限、删除不存在映射；同页更新不能误释放物理页。
- **基础核对**
  - Pre-Condition：对应检查可运行，或有真实依赖阻塞。
  - Post-Condition：记录物理页和页表检查的实测结果；未运行项目明确写为未验证，不把预期输出作为实测。

### Prompt 2：实现模块三——完整普通 fork 复制链

[PROMPT]

- 任务：完成 kern/process/proc.c 的 do_fork、copy_mm，kern/mm/vmm.c 的 dup_mmap，以及 kern/mm/pmm.c 的 copy_range，先实现普通复制版，不启用 COW。
- 操作要求：保持现有签名，仅修改 C 的函数及必要局部辅助代码；保留注释，将本人区域 YOUR CODE 替换为 2513582。不修改 A 的退出控制或 B 的初始化、装载、调度和公共辅助函数；缺少依赖时列出接口需求。
- 输出要求：提供最小补丁、完整调用链、成功/失败资源归属和可复现验证步骤；环境齐备时运行普通复制测试并保留真实日志、截图，否则说明阻塞。

[RELY]

- 调用链为 do_fork → copy_mm → dup_mmap → copy_range；copy_range 的现有参数含 bool share，实施前核对其调用语义，不默认等同于 COW 或 CLONE_VM。
- CLONE_VM 表示共享同一个 mm；普通 fork 新建 mm。mm_create 初始计数为 0，mm_destroy 要求计数为 0。
- proc.c 已有 setup_kstack/put_kstack、setup_pgdir/put_pgdir、get_pid、hash_proc、set_links；set_links 会登记链表/父子关系并增加 nr_process。alloc_proc、copy_thread 和调度基础由 B 提供。
- exit_mmap 按已登记 VMA 清理用户页及页表；user/forktest.c 创建并等待 32 个子进程。

[GUARANTEE]

- 普通 fork 保证父返回子 PID、子返回 0，PCB、栈、上下文、PID、进程树和地址空间完整后才发布/唤醒。
- 区分内核线程无用户 mm、CLONE_VM 共享 mm、普通 fork 独立复制三条路径；引用数与锁成对处理。
- VMA 区间/权限保持，普通页复制内容相同但物理页独立；跳过空洞，地址推进不溢出，不复制内核映射。
- 局部失败按逆序回收：尚未映射的新页由局部释放，已登记 VMA/页由上层统一清理，禁止重复释放。
- 核对原始评分逻辑不变；完整 make grade 由 B 组织，不接管 A 的双重 GDB。

[SPECIFICATION]

- **copy_range**
  - Pre-Condition：源/目标页目录不同且有效，区间合法、页对齐且非空，目标区间无映射。
  - Post-Condition：成功返回 0，目标页内容与权限符合源语义，物理页独立；失败返回负错误码，部分目标映射可被上层安全回收。
  - Case：有效页、空洞、跨页表区间、数据页/页表分配失败；明确 share=true 的实际支持策略。
- **dup_mmap**
  - Pre-Condition：目标 mm/页目录已建立且无用户 VMA，源 mm 已按约定保护。
  - Post-Condition：独立 VMA 正确登记到目标，map_count 与映射一致；中途失败仍可被 exit_mmap/mm_destroy 清理。
- **copy_mm**
  - Pre-Condition：子 PCB 尚未发布，current 和必要辅助接口有效。
  - Post-Condition：按三种路径设置子 mm/pgdir，成功才提交持有引用；失败不改变父 mm，恢复锁并释放本次资源。
- **do_fork**
  - Pre-Condition：进程/调度基础和上述复制接口已完成，tf 有效。
  - Post-Condition：成功返回唯一子 PID，子进程可运行；进程上限或任一分配失败时不留下半初始化进程，计数/链表/哈希正确。
- **普通复制验证**
  - Pre-Condition：A/B 基础链路已接入。
  - Post-Condition：验证 forktest、父子修改隔离、权限、失败回滚与回收；以物理页/PTE/引用数辅助证明复制行为，保存实际命令、版本、日志和必要截图。
