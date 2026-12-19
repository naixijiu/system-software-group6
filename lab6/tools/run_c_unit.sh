#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p logs .host-build
cc="${HOSTCC:-gcc}"
"$cc" -std=gnu99 -O2 -Wall -Wextra -Wno-unused-parameter -fno-builtin \
  -D__riscv_xlen=64 \
  -Icode/libs -Icode/kern/process -Icode/kern/trap -Icode/kern/mm \
  -Icode/kern/debug -Icode/kern/schedule \
  code/kern/schedule/default_sched_stride.c \
  code/kern/schedule/challenge2_cfs.c \
  code/kern/schedule/stride_c_tests.c \
  code/kern/schedule/challenge2_cfs_tests.c \
  -c
# Move the four known products, without touching unrelated files.
for name in default_sched_stride challenge2_cfs stride_c_tests challenge2_cfs_tests; do
  mv "$name.o" ".host-build/$name.o"
done
"$cc" -std=gnu99 -O2 -Wall -Wextra -c tools/host_adapter.c -o .host-build/host_adapter.o
"$cc" .host-build/default_sched_stride.o .host-build/challenge2_cfs.o \
  .host-build/stride_c_tests.o .host-build/challenge2_cfs_tests.o \
  .host-build/host_adapter.o -o .host-build/c_scheduler_tests
.host-build/c_scheduler_tests | tee logs/c-scheduler-unit.log
