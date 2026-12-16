# 实验报告

## 实验基本信息

| 项目 | 内容 |
|---|---|
| **实验名称** | Lab 5：用户进程管理与写时复制 |
| **小组成员** | 2513613-李佳凝、2512558-张爱迪、2513582-张子芊 |

### 小组分工

| 成员 | 负责的练习与模块 |
|---|---|
| 2513613-李佳凝（A） | 功能模块一、功能模块四、双重 GDB 调试 |
| 2512558-张爱迪（B） | 功能模块二、Challenge 2、完整评分测试 |
| 2513582-张子芊（C） | 功能模块三、Challenge 1、物理内存管理与写时复制调试 |

---

## 一、实验目的

1. 跟踪用户程序从 ELF 装载、进入用户态到发起系统调用的过程。
2. 理解进程创建、等待和退出时，内核如何分配和回收地址空间、内核栈与进程控制块。
3. 实现写时复制（COW），通过页表项、物理页引用数和父子进程的读写结果验证隔离效果。

---

## 二、实验环境

| 成员 | AI 编程工具 | 底层模型 | 编译与调试环境 |
|---|---|---|---|
| 李佳凝（A） | ChatGPT（Work 模式） | GPT-6 | 接入评分使用 RISC-V GCC 14.2.0、QEMU 10.0.13、GDB 16.3。双重 GDB 调试使用 WSL、QEMU 8.2.2 |
| 张爱迪（B） | Codex 桌面应用 | DeepSeek V4-flash | Ubuntu 24.04.4 LTS、riscv64-unknown-elf-gcc 10.2.0、QEMU 8.2.2、 gdb-multiarch 15.1 |
| 张子芊（C） | Codex 桌面应用 | GPT-6.1-Sol | Ubuntu 22.04（WSL）、RISC-V GCC 10.2.0、QEMU 6.2.0、gdb-multiarch 12.1 |

---

## 三、实验整体逻辑分析

### 3.1 用户进程的运行过程

Lab4 只有内核线程；Lab5 先建立用户程序的地址空间和初始 trapframe，再通过 `sret` 首次进入 U 态。用户通过 `ecall` 请求内核服务，内核保存现场、分发系统调用、完成进程或内存操作，再恢复现场回到用户态。fork、exec、exit、wait 与调度共同完成进程生命周期。

A 负责系统调用、异常返回、exit/yield/kill 及双重 GDB。B 提供创建、装载、等待和调度，C 提供复制与 COW。

### 3.2 进程复制与缺页处理

普通 fork 建立独立的地址空间，启用写时复制时父子进程暂时共享物理页。首次写入触发缺页异常，内核根据旧页的引用数选择复制数据页或恢复写权限，随后返回原指令。

---

## 四、实验内容与实现

### 4.1 功能模块一：系统调用与异常返回

负责人：A（2513613 李佳凝）。

#### 系统调用

本项目约定 **a0 为调用号、a1～a5 为参数、a0 为返回值**，应以项目用户库为准。

| 系统调用 | 内核行为 |
|---|---|
| exit | `do_exit(error_code)` |
| fork | `do_fork(0, tf->gpr.sp, tf)`；父得 PID，子现场 a0 由 B 的 copy_thread 置 0 |
| wait | `do_wait(pid, code_store)`；沿用 COW 安全写回 |
| exec | 校验用户范围及可读、有效的用户 PTE，再调用 `do_execve` |
| yield / kill | `do_yield()` / `do_kill(pid)` |
| getpid | 返回 current->pid |
| putc / pgdir | 输出字符 / 遍历当前 Sv39 页表 |

`syscall()` 先检查编号是否越界、表项是否为空，非法编号返回 `-E_INVAL`，再将结果写回 trapframe 的 a0。负编号转换成大的无符号数，也会被边界判断拒绝。

用户库原实现从变参表中固定读取五项，且用 `sd` 写入四字节 int 返回槽，内联汇编没有完整声明寄存器约束。这是静态检查发现的风险。本次改成固定五参数及显式 a0～a5 寄存器约束，避免读不存在的参数或覆盖返回槽邻近内存。

#### trap 与返回

`CAUSE_USER_ECALL` 先把 epc 加 4，再调用 syscall。COW 写缺页只交给 `cow_resolve(current->mm, tval)`：返回 0 时保持 epc 不变，重新执行原 store；分配失败退出，非法或真正只读写入按用户异常终止。未处理的内核异常 panic。

时钟中断重设下一次定时事件、增加 ticks、每 TICK_NUM 个 tick 置 need_resched；既有 trap 收尾在返回用户态前调度。没有沿用 Lab3 到固定 tick 后停止的测试行为。

`SAVE_ALL` 已保存 36 个机器字。`RESTORE_ALL` 读取保存的 status/epc，根据 SPP 选择返回目标：

| 返回目标 | sscratch | sp |
|---|---|---|
| U 态（SPP=0） | 记录 trapframe 上方的内核栈顶，供下一次用户异常换栈 | 最后恢复用户 sp |
| S 态（SPP=1） | 清零，让嵌套内核异常沿用当前内核栈 | 最后恢复原内核 sp |

先恢复 CSR 和其余通用寄存器，最后恢复 sp；`__alltraps` 用 a0=sp 调用 C 的 trap，`forkrets` 复用统一返回路径。

#### Spec 与 Prompt

`prompt.md` 的 A 部分采用 `[PROMPT] / [RELY] / [GUARANTEE] / [SPECIFICATION]` 四段式，分为功能实现和双重 GDB 两条。先说明目标和基线，再列清 B/C 接口、寄存器约定和上下文布局，接着约束可观察行为，最后按前置条件、后置条件及边界情况组织验证。

| Spec 对象 | 关键保证 | 对应证据 |
|---|---|---|
| syscall | 编号边界、参数与返回值一致，非法指针被拒绝 | 原评分 syscall 注入测试；a_syscall_test |
| restore/trap | U/S 双向换栈、ecall 前进、COW 重试 | 实际 hello GDB；cowtest；评分用户异常程序 |
| exit/wait | 僵尸、退出码、孤儿移交与引用释放一致 | exit、forktest、spin；最终内存检查 |
| yield/kill | 调度请求、受保护 PID、可中断等待唤醒 | yield、spin；a_syscall_test |
| exec 接口 | 用户 ELF 在旧 mm 销毁前保存，失败时暂存区释放 | a_syscall_test 的 5000 字节非法 ELF 子进程 |

初始 Prompt 要求保留 B/C 实现。真实联调发现以下公共依赖阻塞后，追加了最小修复，并单独列清，不以整文件覆盖方式合并。

### 4.2 功能模块二：首个用户进程的创建与装载

负责人：B（2512558 张爱迪）。

首个用户进程的启动链为：

```text
proc_init
  → kernel_thread(init_main)
  → init_main
  → kernel_thread(user_main)
  → user_main
  → kernel_execve
  → do_execve
  → load_icode
  → forkret / __trapret / sret
  → 用户程序 main
```

`alloc_proc` 从内核堆分配 PCB，并把状态设为 `PROC_UNINIT`、PID 设为 -1、内核栈和 trapframe 清零、pgdir 指向启动页表；同时初始化 context、进程名称、退出码、等待状态及父子兄弟链接。`proc_init` 将当前启动现场包装成复用 bootstack 的 idleproc（pid 0），再由 idleproc 创建 initproc（pid 1）。

`kernel_thread` 构造临时 trapframe：`gpr.s0` 保存线程入口，`gpr.s1` 保存参数，`epc` 指向 `kernel_thread_entry`，`status` 设置 `SSTATUS_SPP` 和 `SSTATUS_SPIE` 并清除 `SSTATUS_SIE`。随后通过 `do_fork(..., CLONE_VM, ...)` 创建共享内核地址空间的线程。`copy_thread` 把 trapframe 复制到新内核栈顶，令子线程的 `a0=0`，并设置 context 的首次返回地址为 `forkret`。

`init_main` 创建 `user_main` 后循环调用 `do_wait(0, NULL)`；没有僵尸子进程时父进程进入 `PROC_SLEEPING`，由调度器唤醒后继续扫描。找到僵尸子进程后，`do_wait` 先通过 `copy_to_user` 安全写回退出码，再在关中断区间解除哈希和进程树关系，最后释放内核栈和 PCB。

`user_main` 根据 `TEST` 选择内嵌程序，未定义时默认选择 `exit`，然后调用 `kernel_execve`。`do_execve` 先检查名称并保存到内核局部数组，再回收旧 mm 的当前持有权；`load_icode` 创建新 mm 和 pgdir，检查 ELF 头与程序头范围，按 `PT_LOAD` 的读写执行权限建立 VMA 和页映射，复制文件内容、清零 BSS，并建立 4 页初始用户栈。

用户态首次运行的 trapframe 设置为：

| 字段 | 设置 |
|---|---|
| `epc` | ELF 的 `e_entry` |
| `gpr.sp` | `USTACKTOP` |
| `status` | 清除 `SSTATUS_SPP`，设置 `SSTATUS_SPIE`，清除当前 `SSTATUS_SIE` |
| `satp` | 新 mm 页目录的物理页号，Sv39 模式 |

地址空间建立成功后，`kernel_execve` 通过 `forkrets(current->tf)` 离开普通 C 调用栈，进入统一 trap 返回路径，最终由 `sret` 从 S 态返回 U 态。这样，`init_main → user_main` 的准备工作与用户程序的首次执行通过同一个 trapframe 和返回入口连接起来。

### 4.3 功能模块三：fork 与地址空间复制

负责人：C（2513582 张子芊）。

进程复制的调用顺序为 `do_fork → copy_mm → dup_mmap → copy_range`。do_fork 构造 PCB/栈/上下文，在构造成功后登记进程树和 PID 并唤醒；copy_mm 区分内核线程、CLONE_VM 和普通 fork；dup_mmap 先登记目标 VMA，再复制页映射，让上层错误清理能找到部分构造资源；copy_range 用 share 参数选择物理页复制或 COW 共享，LAB5_USE_COW 控制普通 fork 的策略。CLONE_VM 共享同一个 mm，COW 则是不同 mm 的页映射暂时引用同一物理页。

物理内存管理沿用 first-fit 分配器、page_init、page_insert/page_remove，并修正 exit_range：空的目录项不能阻止空中间表被回收，释放父表前须检查全部兄弟项。

### 4.4 功能模块四：进程控制

负责人：A（2513613 李佳凝）。

- **do_exit**：保护 idle/init；先切换到启动页表并刷新 TLB，再减少 mm_count，最后一个 mm 持有者才执行 exit_mmap、put_pgdir、mm_destroy。随后登记退出码和僵尸态，唤醒等待父进程，把全部子进程移交 init；已为僵尸的子进程也要促使 init 醒来。最后 schedule，不正常返回。PCB 和当前内核栈交给父进程 wait 释放。
- **do_yield**：只置 need_resched，由统一 trap 返回检查触发调度，不改变进程的可运行状态。
- **do_kill**：临界区查找目标，拒绝不存在、受保护或僵尸目标；重复请求返回 `-E_KILLED`。首次请求置 PF_EXITING，若处于可中断等待则唤醒，由已有 trap 或 wait 路径完成退出。

不能在 exit 中释放仍在使用的内核栈；不能在 kill 中直接释放另一个进程；不能把共享 mm 的引用数与 COW 共享物理页的引用数混为一谈。

### 4.5 Challenge 1：写时复制

负责人：C（2513582 张子芊）。

COW 用页表项的软件位 `PTE_COW = 0x100` 记录“本来允许写但暂时共享”的状态。fork 时为原可写页增加共享映射、清写权限并标记 COW；原本只读的代码/常量页不获得 COW 写权限。cow_resolve 同时检查 VMA 写权限、用户叶子 PTE 与 COW 位，不能只凭 PTE_W=0 放行。多引用时先申请并复制新页，再提交映射；失败保留旧页。单引用时在原页恢复写权限。所有映射或权限变化均维护 TLB。

copy_to_user 在合法区间内逐页通过指定 mm 查找映射，必要时分离 COW，再通过该页内核地址写入，避免依赖 current 的用户虚拟地址。内存分离和实际复制放在本地关中断区间中；本实现及测试针对单 hart，不宣称提供完整 SMP 同步。跨页晚期失败可能已写入前缀，不保证整个缓冲区事务性回滚。

#### COW 状态转换表

| 起始状态 | 事件与条件 | 映射、引用与 TLB 动作 | 结束状态/失败行为 |
|---|---|---|---|
| 私有可写，ref=1 | 普通 fork，启用 COW | 建子映射、引用加 1；双方 W 清零、COW 置位；失效父旧翻译 | 共享只读 COW |
| 共享 COW | 再次 fork | 新映射增加一次引用，保留 COW，不能扩成共享可写 | 多方共享 COW |
| 真正只读页 | fork | 可共享但不授予 COW 写资格 | 仍只读；写入拒绝 |
| 共享 COW，ref>1 | 合法写入 | 新分配并复制页，目标映射转向新页；旧页引用减 1，新页引用为 1；刷新 TLB | 目标私有可写，其余映射内容不变 |
| COW，ref=1 | 合法写入 | 不复制，原 PTE 清 COW、置 W；刷新 TLB | 原页私有可写，引用仍为 1 |
| 共享 COW，ref>1 | 新页申请失败 | 不提交新 PTE，不减少旧引用 | 返回 -E_NO_MEM；旧映射保持 |
| 合法用户 COW 缓冲区 | 内核写回 | copy_to_user 校验、分离、逐页写入 | 仅目标 mm 内容改变；晚期失败可能已有前缀写入 |
| 任意用户映射 | exit/exec/解除映射 | 每撤销一个映射减少一份引用；最后引用归零才释放物理页，再回收空页表 | 其他持有者仍有效 |
| 部分构造的子地址空间 | fork 复制失败 | 尚未发布的局部资源立即释放；已登记 VMA/页由 exit_mmap 等上层回收 | 子进程不发布；父映射可能保留合法的单引用 COW |

表中引用表示叶子映射对物理页的持有，不等同于 mm_count；后者管理 mm 本身的共享生命周期。

#### 共享页与写入隔离

父 PID 2 和子 PID 3 起初把地址 0x803000 映射到物理页 0x804d3000。调试器对共享物理页修改一个字节后，两边都读到 10。恢复原值 11 并执行 cow_resolve 后，父进程映射到新页 0x804e4000。此时父页写入 10，子页仍读到 11。两次观察后均恢复了原字节。

Linux Dirty COW 涉及私有映射的并发写权限处理。这里用调试器直接写共享页，观察另一进程读到的值。实验说明，如果内核通过物理地址直接写回，就可能跳过用户页的 COW 检查。因此 `copy_to_user` 在写入前检查当前映射与权限，并在需要时分离共享页。

### 4.6 Challenge 2：用户程序预加载时机

负责人：B（2512558 张爱迪）。

本实验的“预加载”需要区分三个时刻。第一，在构建阶段，Makefile 为 `user/` 下的每个程序生成独立 ELF；链接内核时以 `--format=binary` 把这些 ELF 作为二进制对象链接进 `bin/kernel`，并生成 `_binary_obj___user_<name>_out_start` 和 `_binary_obj___user_<name>_out_size` 符号。第二，在 QEMU 启动阶段，包含这些对象的 `bin/ucore.img` 被装入 `0x80200000`，因此用户程序字节已经随内核镜像位于物理内存中，但此时还没有属于用户进程的页表。第三，在首次 exec 阶段，`user_main` 通过 `kernel_execve → do_execve → load_icode` 选择 ELF、建立用户 mm，并把 `PT_LOAD` 内容复制到对应物理页。

因此，ucore 预先装入的是“内核镜像中的用户程序二进制”，而不是在启动时直接建立完整的用户虚拟地址空间。`load_icode` 才负责解析 ELF、建立 VMA 和 PTE、创建用户栈并设置 trapframe；代码段、数据段和 BSS 到这时才形成当前用户进程可访问的映射。

常见操作系统通常从持久文件系统加载程序。以 Linux 的 `execve` 路径为例，内核先按路径完成目录查找和权限检查，读取并验证 ELF，再为进程建立新的 mm；可执行段可采用文件映射，缺页时从页缓存或磁盘读取，因此程序不必在启动时全部驻留物理内存。文件内容、权限和程序版本由文件系统独立管理，进程可以按路径启动不同程序。

本实验没有面向用户的文件系统和完整的块设备 I/O 栈，采用内嵌二进制可以避免实现路径解析、文件读取和文件映射，并让 QEMU 启动与评分具有明确的固定入口。其代价是更换用户程序必须重新构建内核，内核镜像会包含不再运行的测试程序，运行时不能按路径 exec 任意文件，也没有常见 OS 的文件页缓存和按需装载语义。这些限制是教学实验为突出进程创建、地址空间切换和首批用户态执行而作出的简化。

---

## 五、测试与验证

### 5.1 系统调用、进程控制与双重 GDB

负责人：A（2513613 李佳凝）。

#### 三个终端如何配合

我们用 `hello` 打印的第一个字符 `H` 跟踪一次完整的系统调用。客户机 GDB 观察 RISC-V 寄存器和 uCore，宿主 GDB 观察模拟这颗 CPU 的 QEMU 进程。两端通过系统调用号、字符和指令地址核对同一次请求。

| 顺序 | 终端 | 操作 |
|---|---|---|
| 1 | QEMU | 在 `code/` 下依次执行 `make build-hello`、`make debug`。前者选择用户程序，默认入口为 `exit`。后者用 `-s -S` 在 1234 端口等待调试连接。 |
| 2 | 宿主 GDB | 用 `pgrep -af qemu-system-riscv64` 确认本次 QEMU 的 PID，启动 `sudo gdb`，执行 `attach <PID>`，再用 `continue` 让 QEMU 响应客户机。 |
| 3 | 客户机 GDB | 在 `code/` 下执行 `make gdb`，连接后输入 `set remotetimeout unlimited` 和 `add-symbol-file obj/__user_hello.out`。用 `hbreak forkrets` 和 `continue` 跟踪启动过程，确认 `current->mm` 非空且能读到用户指令后，在 `sys_putc` 的 `ecall` 处停下。 |

客户机停在 `ecall` 时，在宿主 GDB 按 Ctrl+C，执行 `break riscv_cpu_do_interrupt` 和 `continue`，再回到客户机执行 `si`。宿主断点命中时，客户机正在等待 QEMU 回复。检查异常原因及参数后，禁用该断点并在宿主执行 `continue`。客户机沿内核返回路径停在 `sret` 后，用同样的顺序在宿主设置 `break helper_sret`，再由客户机单步触发。宿主用 `finish` 和 `si` 分别检查返回值和写回后的 PC。

#### 客户机 GDB

2026-12-01 本机对 hello 首个输出字符 H（ASCII 72）观测：

| 位置 | 关键状态 |
|---|---|
| 用户 ecall 前 | PC=0x8000b4，a0=30，a1=0x48，用户 sp=0x7ffffed0 |
| __alltraps 第一条指令 | sepc=0x8000b4，scause=8，sscratch=0xffffffffc04cb000；SAVE_ALL 尚未换栈 |
| 内核 syscall 入口 | tf.a0=30，tf.a1=0x48，tf.epc=0x8000b8 |
| sret 前 | a0=0，sepc=0x8000b8，SPP=0，sscratch 已保存内核栈顶 |
| 返回用户程序 | PC=0x8000b8，a0=0，sp 恢复为0x7ffffed0 |

地址仅适用于该次构建。重新编译后应从 ELF 反汇编获取，不照抄。

![客户机异常入口](images/03_guest_ecall_trap.png)

#### 宿主 GDB

本机 QEMU 8.2.2 保留了函数符号，缺少源码行号和完整类型信息。我们用 `bt` 确认调用栈，用 `x/i` 和 `info registers` 分析宿主指令及寄存器，再读取对应的客户机状态字段。动态验证覆盖函数断点与汇编单步。

| 阶段 | 实际观测 |
|---|---|
| 异常处理函数 | 调用栈停在 riscv_cpu_do_interrupt，包含 cpu_exec |
| 区分异常类型 | 首次字段读值得 2，不是用户 ecall；继续后读得 8 |
| 对应用户请求 | 在随后命中的函数内位置观测 a0=0x1e（30）、a1=0x48（H）、客户机 PC=0x8000b4，与客户机异常入口一致 |
| 特权返回 helper | 命中 helper_sret，调用栈来自 code_gen_buffer；此时 PC 字段仍指向内核返回路径 |
| helper 返回 | finish 回到生成代码，rax=0x8000b8，而 PC 字段仍是 0xffffffffc0200e08 |
| TCG 写回客户机 PC | 下一条 mov 将 rax 写入 PC 字段；si 后该字段为 0x8000b8 |

该组证据说明：helper 返回用户地址后，TCG 生成的宿主代码才完成客户机 PC 写回；不能把 `finish` 时尚未变化的 PC 字段误判为返回失败。宿主 `$pc` 是 x86-64 进程的执行地址，客户机 PC 是 QEMU 内存中的 RISC-V 状态字段，两者不能混用。

现场读取用到 CPUState 内偏移 `0x2d8`、环境偏移 `0x27c0` 以及环境中的 PC 偏移 `0x1230`。这些值只记录本次实际二进制的观察方法；它们依赖版本、配置及当前位置的寄存器含义，不是通用 ABI，不应复制到其他 QEMU 版本。仅凭这些截图不声称已逐字段验证全部特权 CSR 更新、异常委托分支或 QEMU C 源码行。

#### 从 QEMU 源码理解两次特权级切换

以下分析对照 QEMU v8.2.2 源码。表中的寄存器和内存值来自实测，特权级和中断使能位的更新逻辑来自源码阅读。

1. **进入内核。** [trans_ecall](https://github.com/qemu/qemu/blob/v8.2.2/target/riscv/insn_trans/trans_privileged.c.inc) 生成触发环境调用异常的代码。运行时，[riscv_cpu_do_interrupt](https://github.com/qemu/qemu/blob/v8.2.2/target/riscv/cpu_helper.c) 按当前特权级确定异常号，并检查异常委托。本次调用来自 U 态，异常号为 8，委托给 S 态处理。QEMU 将当前 PC 保存到 `sepc`，写入 `scause`，在 `SPP` 中记录原特权级，保存并关闭 S 态中断使能，转到 `stvec` 指定的异常入口。
2. **确定返回地址。** 此时 `sepc` 仍指向 `ecall`。uCore 保存现场后，在处理用户环境调用时将 `tf->epc` 加 4，跳过这条 4 字节指令。恢复现场时，这个地址被写回 `sepc`。因此从 `0x8000b4` 到 `0x8000b8` 的变化发生在内核处理阶段。
3. **返回用户态。** `trans_sret` 生成对 [helper_sret](https://github.com/qemu/qemu/blob/v8.2.2/target/riscv/op_helper.c) 的调用。该函数检查权限和地址对齐，读取 `sepc`，根据原 `SPP` 恢复特权级，并将 `SPIE` 的值恢复到 `SIE`。本次 `SPP=0`，所以返回 U 态。函数返回的地址随后由生成的宿主指令写入客户机 PC。

**与 Lab2 的联系。** 两次实验都在 QEMU 的 TCG 模拟模式下运行。TCG 将一段 RISC-V 指令翻译成中间操作，再生成可在宿主 CPU 上运行的机器码。已翻译的代码块可以复用，因此执行同一条指令时，翻译函数未必再次命中。Lab2 关注访存指令执行时的地址转换，软件 TLB 未命中时才需要进一步查找映射。Lab5 关注执行 `ecall` 和 `sret` 时的特权状态变化。指令翻译解决宿主如何执行客户机指令的问题，地址翻译解决客户机虚拟地址对应哪一物理地址的问题。

**调试记录。** 加载用户符号表后，GDB 能显示 `sys_putc` 的名字，读取 `0x8000b4` 却仍提示 `Cannot access memory`。根据 AI 提示检查 `current->name` 和 `current->mm`，发现第一次停在 `forkrets` 时运行的是 `init`，且 `mm=0`。等到 `hello` 的用户映射生效后，同一地址就能读到 `ecall`。这次排查让我们区分了两个条件。GDB 从 ELF 获得符号，CPU 通过当前页表访问指令。

![宿主异常处理现场](images/11_host_ecall_state.png)

![返回后的客户机 PC](images/15_host_pc_after_step.png)

#### 联调问题与修复

| 问题及证据 | 原因与处理 |
|---|---|
| 链接缺少 switch_to、print_pgdir | 恢复 ra/sp/s0～s11 的上下文切换；补当前页表递归查看，识别各级叶子 |
| 开启分页后尚未打印内核信息 | 启动页表只有高地址映射，低 PC 在写 satp 后失去映射；加临时 1GiB 恒等映射，跳到高地址后立即清除 |
| check_pgdir 通过后停在真实地址访问检查 | Sv39 非叶子 U 位必须为零；修正 get_pte 创建目录项的权限，同时把旧自检改成检查叶子 U、目录无 U，未削弱该检查 |
| forktest 内容通过，但 nr_free_pages 自检失败 | 原 SLOB 只把空闲块留在堆中，不返还完整空闲页；释放时回收整页并保留两端碎片，新扩展的 arena 页在分配前不回收 |
| exec 用户映像可能随旧 mm 一起失效 | sys_exec 先检查 VMA/PTE，do_execve 在销毁旧 mm 前暂存用户 ELF；load_icode 后释放暂存区，再处理失败退出 |
| 大块分配可能不足请求尺寸 | find_order 改为按容量向上取整；同时修复 GCC 14 拒绝的 kva2page 参数类型 |
| GDB 的 syscall 断点停在用户内联函数 | 用户/内核同名且存在内联位置；改为根据内核 nm 结果设置精确地址断点 |
| 单步没有按预期停在异常入口或返回点 | 不能假定 gdbstub 的一次 si 就停在特权级切换边界；改用 __alltraps、内核 syscall、sret 和用户返回 PC 的明确断点 |
| divzero 初版扣 7 分 | GCC -O2 消除了实际除法；用户程序统一采用 -Og，复核 DIVW、真实输出及两版 130/130；保留未定义行为边界说明 |
| forktest 偶发缺少整行，但内容/回收检查通过 | 逐字符输出在每 tick 抢占下交错；恢复每 TICK_NUM 个 tick 请求一次抢占的时间片，仍保留 yield 和阻塞调度 |
| 用户本机只出现 OpenSBI，Next Address=0 | 旧包遗漏启动入口参数；将 -kernel bin/ucore.img 补入普通启动、调试及评分命令；用户手动加参后 hello 和回收检查已通过 |
| 早期环境宿主 GDB 无法启动 QEMU | 早期环境拒绝 ptrace；后续已在本机完成函数断点及汇编验证。QEMU 缺少源码行号与完整类型信息，因此不记为源码级调试 |

评分脚本 grade.sh 在 QEMU 启动参数中增加 -kernel；原脚本在 OpenSBI 未映射内核高地址时尝试普通 break，本机旧版 GDB 报 Cannot access memory 后脚本杀死 QEMU，全部测试显示 no $qemu_out。后续改为评分时直接等待 QEMU 结束再读取输出，不依赖 GDB；单独的双重 GDB 实验仍按调试文档执行。判分条件未修改；注入器、tools/test_lab5.c/h 及原有 user 测试源码均未修改。pmm.c 中改动的是过时的内部页表自检与真实实现，不能把它与修改评分逻辑混淆。

#### 评分与运行结果

此前接入验证环境：RISC-V GCC 14.2.0、binutils 2.44、QEMU 10.0.13、GDB 16.3，单 hart、128MiB。以下 a-* 日志来自此前接入验证。本次本机截图来自 WSL，QEMU 为 8.2.2；客户机早期启动截图显示交叉 GDB 10.1。两批环境与地址分别记录。工具在独立目录运行。QEMU/OpenSBI 需要用 `-kernel bin/ucore.img` 指明入口；该参数现已补入 Makefile 的 qemu/debug 目标及 grade.sh 的 QEMU 启动命令，验证包装器仅保留本环境固件搜索路径，没有过滤或替换内核输出。Makefile 新增 `USER_OPT ?= -Og`，统一用于用户库和用户程序；内核仍使用 `-O2`。GDB 命令优先选交叉 GDB，否则选 gdb-multiarch，评分和调试目标共用该选择。

| 检查 | 真实结果 |
|---|---|
| 普通复制版完整 make grade | **130/130** |
| 默认 COW 版完整 make grade | **130/130** |
| cowtest 真实用户进程 | 隔离、多代 fork、跨页、多次 wait 通过，最终内存检查通过 |
| A 的边界与失败测试 | 非法编号、指针、保护 PID、非法 ELF 的退出与回收通过 |
| 客户机 GDB | ecall、异常入口、syscall、sret、用户返回地址均观察到 |
| 本机评分截图 | **130/130**；截图不显示具体 COW 开关 |
| 本机客户机 GDB | 异常入口、syscall、sret、用户返回均有截图 |
| 本机宿主 GDB | **函数断点与汇编验证完成；非源码级调试** |

初版两版均为 123/130，唯一扣分项是 divzero：原程序 `1 / zero` 在 zero=0 时属于 C 未定义行为。GCC 14.2 在原 -O2 下将其优化为比较和分支，打印 `value is 0.`，而脚本期望 -1。旧普通版评分和当时的输出分别保留为 `a-grade-ordinary-O2-history.log`、`a-divzero-O2-history.log`；当前除法指令的反汇编另见 `a-divzero-disassembly.log`。

本轮修复是**构建配置兼容性调整**：在 Makefile 中为全部用户程序及用户库统一设置可覆盖的 `USER_OPT ?= -Og`，内核保留 -O2。相同 GCC 14.2 下已确认原 divzero 生成真正的 `divw`，运行输出 -1；两版完整评分均为 130/130。没有针对 divzero 改返回值、修改测试源码或替换评分输出。`-Og` 同时更适合本实验的 GDB 源码调试。

这并不让 C 除零变成有定义的行为，也不承诺换任意编译器后仍具有相同结果。正确的长期测试应在明确测试指令行为时直接验证 DIVW 的 ISA 语义；本任务保留老师的原测试。需要比较原配置时，先 `make clean`，再使用 `make grade USER_OPT=-O2`；这会恢复当前工具链下的旧差异。独立复测结果见第 5.2 节。

参考：[GCC 14.2 优化选项](https://gcc.gnu.org/onlinedocs/gcc-14.2.0/gcc/Optimize-Options.html)、[RISC-V M 扩展规范](https://github.com/riscv/riscv-isa-manual/blob/main/src/unpriv/m-st-ext.adoc)。

init_main 完成检查后返回，会触发保护 initproc 不退出的 panic。日志中的 `init check memory pass.` 表示收尾断言已通过；后面的这条保护性 panic 不是同一个断言失败。

本节的 `cowtest` 结果仅覆盖用户程序实际执行的场景。物理页映射和引用计数的检查见第 5.3 节。

![评分结果](images/01_grade_130.png)


### 5.2 用户进程装载与完整评分

负责人：B（2512558 张爱迪）。

本组在提交 `4b10aeda7b71512a638b2fd649b8821097619508` 上使用 WSL Ubuntu 22.04、RISC-V GCC 10.2.0、GNU ld 2.42、QEMU 8.2.2 进行独立复测。构建过程包含内核、用户库、全部用户程序和二进制对象链接，最终生成 `bin/kernel` 与 `bin/ucore.img`。

![COW 版 cowtest 构建成功](images/b-01-build-cowtest.png)

`make build-cowtest` 完成后运行 `make qemu`。串口输出先出现 `kernel_execve: pid = 2, name = "cowtest".`，表明 initproc 成功创建 user_main，user_main 又通过 ELF 装载切换为用户进程。随后程序完成父子及多代 fork、跨页隔离、重复 fork/wait 和只读页拒写测试，并输出 `cowtest pass.`、`all user-mode processes have quit.` 与 `init check memory pass.`。

![cowtest 运行与内存收尾检查](images/b-02-cowtest-pass.png)

`init check memory pass.` 之后的 `idleproc/initproc cannot exit.` panic 是 initproc 返回时触发的保护检查。它发生在 B 的进程树、空闲页和 kmalloc 占用断言全部通过之后，不能据此判定用户进程收尾失败。

两种 fork 配置的完整评分结果如下：

| 配置 | 命令 | 结果 |
|---|---|---|
| 默认 COW | `make grade` | **130/130** |
| 普通复制 | `make grade 'DEFS+=-DLAB5_USE_COW=0'` | **130/130** |

![默认 COW 版完整评分](images/b-03-grade-cow-130.png)

![普通复制版完整评分](images/b-04-grade-ordinary-130.png)

两次评分中的 `badsegment`、`divzero`、`softint`、`faultread`、`faultreadkernel`、`hello`、`testbss`、`pgdir`、`yield`、`badarg`、`exit`、`spin` 和 `forktest` 均为 OK。`exit` 与 `forktest` 覆盖了 wait、僵尸回收和多次进程创建；`hello`、`testbss`、`pgdir` 覆盖了用户态返回、BSS 清零和用户栈；`spin` 覆盖 kill 与 wait 的配合。普通复制版反汇编中，`dup_mmap` 调用 `copy_range` 时传入 `share=0`，可确认该次评分实际走完整页复制路径。

本次截图使用 `tee` 保存本地日志时，因临时目录没有 `logs/` 子目录而显示了 `No such file or directory`；这一提示仅针对日志落盘，`make grade` 继续执行并完成全部测试。为保持提交内容精简，仓库不提交运行日志，结果以终端截图和报告记录为准。

### 5.3 进程复制与 COW 测试

负责人：C（2513582 张子芊）。

| 场景 | 实测结果 |
|---|---|
| 多引用页写入 | 旧页引用数 2 → 1，写入方得到新页，COW 位清除、写权限恢复 |
| 单引用页写入 | 物理地址保持 0x804d3000，引用数保持 1，权限掩码由 0x100 变为 0x4 |
| 页分配失败 | 受控模拟分配失败时返回 -4，原 PTE 和引用数 2 保持，调试后恢复空闲页计数 |
| 用户程序回归 | 父子与多代 fork、跨页隔离及重复 fork/wait 通过；真正只读页写入被拒绝，子进程退出状态 -9，父页保留 R |

![多引用页分离前后的映射和引用数](images/cow-gdb-page-split.png)

![只读页拒写、cowtest 与内存检查结果](images/cow-readonly-rejected.png)

加入只读页用例后，`cowtest` 输出 `cowtest pass.` 和 `init check memory pass.`。随后 `init_main` 返回，触发内核对 init 进程退出的保护检查。

---

## 六、实验总结与收获

### 6.1 对操作系统的理解

用户程序装载完成后，系统调用把用户态执行与内核进程管理连接起来。子进程从 fork 返回后拥有独立的执行现场，父子进程仍可共享只读映射。进程退出时，内核逐步释放这些映射，父进程通过 wait 回收退出状态。

| 原理 | 本实验体现与边界 |
|---|---|
| 特权隔离 | U/S 切换由 ecall、异常 CSR、页权限、sret 协作；系统调用不是普通跨函数调用 |
| 上下文切换 | trapframe 保存异常现场；context 保存调度恢复所需的被调用者保存寄存器，两者用途不同 |
| 进程生命周期 | 运行、等待、僵尸、父进程回收及孤儿移交；PROC_RUNNABLE 同时包含当前运行者与可运行者 |
| 引用计数 | mm_count 管理共享地址空间；Page.ref 管理物理页映射；最终持有者释放资源 |
| 写时复制 | fork 后共享，合法写故障时分离；逻辑可写 VMA 不代表当前 PTE 已可写 |
| 临界区 | 本实现用本地关中断保护单 hart 状态；不能据此声称具备 SMP 互斥 |

本实验未完整覆盖文件系统按路径 exec、信号框架、多线程退出语义、多核并发调度、成熟的动态链接、完善的按需调页与交换策略。内嵌 ELF、单 hart 及简化调度是教学实现边界。

普通 `fork` 为子进程建立 PCB、内核栈和页表。COW 将数据页的复制推迟到第一次写入。实验中，当旧页有两个引用时，写入方得到一个新页；当引用数已降到 1 时，只需恢复原页写权限。两条路径都要使旧的 TLB 翻译失效，才能让用户程序按新权限重试原指令。

### 6.2 调试中的收获

检查单引用分支时，第一次执行 `finish` 只退出了内联函数 `page2ppn`，此时页表仍显示旧权限。等到 `cow_resolve` 返回，再次读取同一个页表项，写权限已经恢复，物理页地址保持不变。
