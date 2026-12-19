#!/usr/bin/env bash
# B-only verification. Run from a WSL/Linux checkout with the course toolchain.
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-smoke}
case "$mode" in
  smoke|grade) ;;
  *) echo 'usage: bash tools/verify_b_wsl.sh [smoke|grade]'; exit 2 ;;
esac

bash tools/run_b_unit.sh
for exe in "${GCCPREFIX:-riscv64-unknown-elf-}gcc" \
           "${QEMU:-qemu-system-riscv64}" timeout make; do
  command -v "$exe" || exit 1
done

out=$(mktemp -d logs/b-run-XXXXXXXX)
echo "Logs: $out"
policies=(rr fifo sjf prr)
for scheduler in "${policies[@]}"; do
  echo "=== $scheduler ==="
  make -C code clean >"$out/$scheduler-clean.log" 2>&1
  make -C code SCHED="$scheduler" build-priority \
    2>&1 | tee "$out/$scheduler-build.log"
  rc=0
  timeout --foreground -k 3s 35s "${QEMU:-qemu-system-riscv64}" \
    -machine virt -nographic -bios default -kernel code/bin/ucore.img \
    >"$out/$scheduler-qemu.log" 2>&1 || rc=$?
  cat "$out/$scheduler-qemu.log"
  case "$rc" in 0|124) ;; *) exit "$rc" ;; esac
  grep -aF 'sched class:' "$out/$scheduler-qemu.log"
  grep -aF 'sched result:' "$out/$scheduler-qemu.log"
  grep -aF 'init check memory pass.' "$out/$scheduler-qemu.log"
done

if [[ "$mode" == grade ]]; then
  echo "=== rr grade ==="
  make -C code SCHED=rr grade 2>&1 | tee "$out/rr-grade.log"
fi
