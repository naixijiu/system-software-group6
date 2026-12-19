#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p logs
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# Extract the real initialiser and interrupt handler, replacing only hardware dependencies.
sed -n '/^static struct proc_struct \*$/,/^}/p' code/kern/process/proc.c > "$tmp/alloc.inc"
sed -n '/^void interrupt_handler(/,/^}/p' code/kern/trap/trap.c > "$tmp/irq.inc"
sed -n '/^void trap(/,/^}/p' code/kern/trap/trap.c > "$tmp/trap.inc"
sed -n '/^void exception_handler(/,/^}/p' code/kern/trap/trap.c > "$tmp/exception.inc"
touch "$tmp/sync.h"
sed '/^int main(void)/,$d' tools/host_adapter.c > "$tmp/io.c"
gcc -c "$tmp/io.c" -o "$tmp/io.o"
echo "void test_lab6_rr_scheduler(void); void test_lab6_stride_scheduler(void); int main(void){test_lab6_rr_scheduler();test_lab6_stride_scheduler();return 0;}" > "$tmp/driver.c"
gcc -O2 -std=gnu99 -fno-builtin -ffunction-sections -Wl,--gc-sections -D__riscv_xlen=64 -Icode/libs -Icode/kern/{process,trap,mm,debug,schedule} code/tools/test_lab6.c code/kern/schedule/default_sched.c code/kern/schedule/default_sched_stride.c "$tmp/driver.c" "$tmp/io.o" -o "$tmp/stride"
"$tmp/stride" | tee logs/rr-stride-host.log
for alg in stride cfs; do
 gcc -O2 -std=gnu99 -Wall -Werror -fno-builtin -D__riscv_xlen=64 -DLAB6_CLASS=${alg}_sched_class \
   -I"$tmp" -Icode/libs -Icode/kern/{process,trap,mm,debug,schedule} \
   tools/a_unit.c code/kern/schedule/{default_sched_stride,challenge2_cfs}.c "$tmp/io.o" -o "$tmp/test"
 "$tmp/test"
done | tee logs/a-framework.log
