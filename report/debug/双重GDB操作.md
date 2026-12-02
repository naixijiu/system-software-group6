# A：双重 GDB 操作与实际验证

2026-12-01：客户机异常/返回链路已截图；宿主完成函数断点、汇编及内存验证，未完成 QEMU 源码级调试。宿主本机 QEMU 为 8.2.2，旧接入日志为 10.0.13。以下命令按实际构建和本机环境调整，截图索引见 ../images/截图索引.md。

## 1. 构建与符号

在 code 目录执行：

```sh
make clean
make build-hello
riscv64-unknown-elf-objdump -d obj/__user_hello.out
riscv64-unknown-elf-objdump -d bin/kernel
riscv64-unknown-elf-nm bin/kernel
```

从 sys_putc 的反汇编找 ecall 地址，从内核反汇编找 sret 地址，从 nm 找内核 syscall 与 __alltraps。不要硬编码旧日志地址。首次进入用户态也经过 sret，因此返回路径断点应在已经观察到用户 ecall 后设置。

## 2. 客户机 GDB

终端 1 运行 `make debug`。若当前 QEMU/OpenSBI 无法由原命令正确确定入口，使用：

```sh
qemu-system-riscv64 -machine virt -nographic -bios default \
  -kernel bin/ucore.img -device loader,file=bin/ucore.img,addr=0x80200000 \
  -S -gdb tcp:127.0.0.1:1234
```

终端 2 运行 riscv64-unknown-elf-gdb；也可以使用支持 RISC-V 的 gdb-multiarch：

```gdb
file bin/kernel
set architecture riscv:rv64
set pagination off
target remote 127.0.0.1:1234
add-symbol-file obj/__user_hello.out
disassemble sys_putc
```

接下来逐步执行，尖括号内容必须换成此次 ELF 的实际地址：

```gdb
hbreak *<用户ecall地址>
continue
x/3i $pc
info registers pc a0 a1 sp sstatus sepc scause sscratch
hbreak *<__alltraps地址>
continue
info registers pc a0 a1 sp sstatus sepc scause sscratch
delete breakpoints
hbreak *<内核syscall地址>
continue
p/x current->tf->gpr.a0
p/x current->tf->gpr.a1
p/x current->tf->epc
delete breakpoints
hbreak *<sret地址>
continue
x/i $pc
info registers a0 sstatus sepc sscratch sp
hbreak *<用户ecall地址加4>
continue
info registers pc a0 sp sscratch
```

在本次客户机中，先禁用低地址启动断点，避免分页后无法重新插入；只保留当前阶段所需断点。精确断点比假定一次 si 必然停在异常边界更可靠。本次出现过 si 跨过整个系统调用，故正式记录使用上述明确断点。`syscall` 还会匹配用户内联实现，因此内核断点用精确地址，不能仅输入 `b syscall`。

## 3. 宿主 GDB：函数与汇编层面

宿主 GDB 调试 x86-64 的 QEMU 进程。需要允许调试自己启动的进程；本机已成功执行。没有 QEMU 源码行号与完整结构类型也可按函数符号与汇编验证，但不能写成源码级调试。

```sh
gdb -q -iex 'set debuginfod enabled off' --args /usr/bin/qemu-system-riscv64 \
  -machine virt -nographic -bios default -kernel bin/ucore.img \
  -device loader,file=bin/ucore.img,addr=0x80200000
```

这是宿主独立观察的启动方式；若同一次运行还要连接客户机 GDB，增加 `-S -gdb tcp:127.0.0.1:1234`。分别输入命令，避免多条粘贴被交互提示吃掉。

```gdb
set pagination off
break riscv_cpu_do_interrupt
break helper_sret
run
bt 5
x/18i riscv_cpu_do_interrupt
info registers rdi
```

riscv_cpu_do_interrupt 会处理多种异常，首次命中不一定是用户 ecall。本次一个现场读得异常号 2，继续执行后读得 8；结合客户机 a0=30、a1=0x48、PC=0x8000b4 才对应 hello 的用户请求。

本次使用的异常字段读取为：

```gdb
p/d *(int *)($rdi + 0x2d8)
```

后续在异常函数的实际位置设置断点、由汇编确认 rax 的含义后读取：

```gdb
set $guestenv = $rax + 0x27c0
p/x *(unsigned long long *)($guestenv + 10*8)
p/x *(unsigned long long *)($guestenv + 11*8)
p/x *(unsigned long long *)($guestenv + 0x1230)
```

此处偏移仅是本机 QEMU 8.2.2 的现场记录。不能在任意函数位置直接假设 rax 有相同含义，也不能迁移到另一版本。本次截图不完整显示中间位置断点的全部设置命令，不将上述摘录宣称为可跨版本直接运行的完整脚本。

## 4. sret helper 与 PC 写回

排除首次进入用户态的返回，继续到输出 H 后的 helper_sret，保留有效 guestenv 指针：

```gdb
bt 5
p/x *(unsigned long long *)($guestenv + 0x1230)
finish
p/x $rax
p/x *(unsigned long long *)($guestenv + 0x1230)
x/8i $pc
si
p/x *(unsigned long long *)($guestenv + 0x1230)
```

实际观测：helper_sret 的调用者在 code_gen_buffer；finish 后 rax=0x8000b8，客户机 PC 字段仍为 0xffffffffc0200e08。下一条宿主 mov 将 rax 写入 PC 字段，si 后读值变为 0x8000b8。说明 helper 返回目标地址后，由生成代码完成客户机 PC 的写回。宿主 $pc 与客户机 PC 字段是两种不同地址。

本次未以源码行断点逐行验证 QEMU C 函数，也未逐字段观察全部 CSR。若需要这部分，需取得与运行二进制匹配的调试符号和源码。宿主暂停整个 QEMU 时，客户机 GDB 暂时不响应属于预期现象。
