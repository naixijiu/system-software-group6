#!/usr/bin/env bash
# B (2512558): build and run one finite workload under four scheduler classes.
set -euo pipefail
cd "$(dirname "$0")/.."

for exe in "${GCCPREFIX:-riscv64-unknown-elf-}gcc" \
           "${QEMU:-qemu-system-riscv64}" timeout make; do
  command -v "$exe" || exit 1
done

out=logs/b-qemu-workload
mkdir -p "$out"
summary="$out/summary.log"
: >"$summary"

policies=(rr fifo sjf prr)
for scheduler in "${policies[@]}"; do
  echo "=== $scheduler ==="
  make -C code clean >"$out/$scheduler-clean.log" 2>&1
  make -C code SCHED="$scheduler" build-challenge1_workload \
    2>&1 | tee "$out/$scheduler-build.log"

  rc=0
  timeout --foreground -k 3s 25s "${QEMU:-qemu-system-riscv64}" \
    -machine virt -nographic -bios default -kernel code/bin/ucore.img \
    >"$out/$scheduler-qemu.log" 2>&1 || rc=$?
  case "$rc" in 0|124) ;; *) exit "$rc" ;; esac

  grep -aE 'sched class:|\[B QEMU\]|init check memory pass\.' \
    "$out/$scheduler-qemu.log" | tee -a "$summary"
  grep -aqF 'init check memory pass.' "$out/$scheduler-qemu.log"
done
