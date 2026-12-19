#!/usr/bin/env bash
# Run from a WSL/Linux checkout. No changes to course tests.
set -euo pipefail
cd "$(dirname "$0")/../code"
mode=${1:-smoke}
case "$mode" in
 smoke) policies=(stride cfs);;
 full) policies=(rr stride fifo sjf prr cfs);;
 *) echo 'usage: bash tools/verify_wsl.sh [smoke|full]'; exit 2;;
esac
for exe in "${GCCPREFIX:-riscv64-unknown-elf-}gcc" "${QEMU:-qemu-system-riscv64}" timeout make python3; do
 command -v "$exe" || exit 1
done
out=$(mktemp -d ../logs/run-XXXXXXXX)
echo "Logs: $out"
for s in "${policies[@]}"; do
 echo "=== $s ==="
 make clean >"$out/$s-clean.log" 2>&1
 make SCHED="$s" build-priority 2>&1 | tee "$out/$s-build.log"
 rc=0
 timeout --foreground -k 3s 25s "${QEMU:-qemu-system-riscv64}" -machine virt -nographic -bios default -kernel bin/ucore.img >"$out/$s-qemu.log" 2>&1 || rc=$?
 cat "$out/$s-qemu.log"
 case "$rc" in 0|124) ;; *) exit "$rc";; esac
 grep -F 'sched class:' "$out/$s-qemu.log"
 grep -F 'sched result:' "$out/$s-qemu.log"
 grep -F 'init check memory pass.' "$out/$s-qemu.log"
 if [[ "$mode" == full ]]; then
    make SCHED="$s" grade 2>&1 | tee "$out/$s-grade.log"
 fi
done
