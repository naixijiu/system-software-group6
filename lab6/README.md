# Lab6 进程调度

2026 年 12 月 18 日完成六配置验收。RR、Stride、FIFO、SJF、Priority RR 和简化 CFS 各自执行同一套测试，均为 **60/60**。本轮普通与注入运行均通过内存检查，未出现 panic。

[实验报告](report/report.md) · [普通任务提示词](report/prompt.md) · [扩展任务提示词](report/challenge_prompt.md) · [最终验收日志](logs/accept-ZRQGAlaO/summary.md)

![WSL 下六配置评分结果](report/images/grade-summary.webp)

## 复现

在 WSL 或 Linux 中，安装 RISC-V 交叉工具链、QEMU、GNU Make 和 Python 3 后，从本目录运行以下命令。

```bash
bash tools/accept.sh
```

仅复测 RR 时可使用以下命令。SCHED 支持 rr、stride、fifo、sjf、prr 和 cfs。

```bash
cd code
make clean
make SCHED=rr build-priority
make SCHED=rr qemu
make SCHED=rr grade
```

## 结果和修改说明

- 第七节及 logs/accept-ZRQGAlaO 为本轮验收依据。报告中的早期 0/5、取指异常及 initproc panic 保留作故障分析。
- 评分启动改用 -kernel，等待 SBI 关机并保存串口输出。计时和错误提示同步调整。测试注入器、测试代码、priority.c、匹配条件及分值保持不变。[评分启动与关机差异](patches/A-grade.patch)
- Sv39 非叶项清除 U 位。同步修订 check_pgdir 中的一条权限断言，保留叶项权限检查与实际访存测试。[页表差异](patches/sv39.patch)
- 计数近似反映计算量。评分通过不能代替调度公平性比较，具体数据见报告第五节。
