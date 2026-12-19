#!/usr/bin/env bash
# Compile and run B's production callbacks on the host.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p logs .host-build
cc="${HOSTCC:-gcc}"
cflags=(
  -std=gnu99 -O2 -Wall -Wextra -Wno-unused-parameter -fno-builtin
  -D__riscv_xlen=64
  -Icode/libs -Icode/kern/process -Icode/kern/trap -Icode/kern/mm
  -Icode/kern/debug -Icode/kern/schedule
)
sources=(
  code/kern/schedule/default_sched.c
  code/kern/schedule/challenge1_fifo.c
  code/kern/schedule/challenge1_sjf.c
  code/kern/schedule/challenge1_prr.c
  code/kern/schedule/challenge1_b_tests.c
)
objects=()
for source in "${sources[@]}"; do
  name=$(basename "${source%.c}")
  object=".host-build/b-${name}.o"
  "$cc" "${cflags[@]}" -c "$source" -o "$object"
  objects+=("$object")
done
"$cc" -std=gnu99 -O2 -Wall -Wextra -c tools/b_host_adapter.c \
  -o .host-build/b-host_adapter.o
"$cc" "${objects[@]}" .host-build/b-host_adapter.o \
  -o .host-build/b_scheduler_tests
.host-build/b_scheduler_tests | tee logs/b-scheduler-unit.log

"$cc" "${cflags[@]}" -c tools/b_sim.c -o .host-build/b-sim.o
"$cc" -std=gnu99 -O2 -Wall -Wextra -c tools/b_sim_adapter.c \
  -o .host-build/b-sim-adapter.o
"$cc" "${objects[@]}" .host-build/b-sim.o .host-build/b-sim-adapter.o \
  -o .host-build/b_algorithm_comparison
.host-build/b_algorithm_comparison | tee logs/b-algorithm-comparison.log
