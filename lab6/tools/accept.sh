#!/usr/bin/env bash
# 在 Linux 文件系统的临时副本运行，原始工程不做构建目录清理。
set -euo pipefail
cd "$(dirname "$0")/.."
for exe in "${GCCPREFIX:-riscv64-unknown-elf-}gcc" "${GCCPREFIX:-riscv64-unknown-elf-}ld" "${GCCPREFIX:-riscv64-unknown-elf-}objcopy" "${GCCPREFIX:-riscv64-unknown-elf-}objdump" "${QEMU:-qemu-system-riscv64}" make python3 timeout tar; do
 command -v "$exe" || { echo "缺少 $exe"; exit 1; }
done
mkdir -p logs
logdir=$(mktemp -d "$PWD/logs/accept-XXXXXXXX")
work=$(mktemp -d /tmp/lab6-check-XXXXXXXX)
trap 'rm -rf "$work"' EXIT
echo "日志目录 $logdir"
tar -C code --exclude=./obj --exclude=./bin --exclude=.git --exclude='*.log' --exclude=.qemu.out -cf - . | tar -C "$work" -xf -
{
 "${GCCPREFIX:-riscv64-unknown-elf-}gcc" --version
 "${QEMU:-qemu-system-riscv64}" --version
} > "$logdir/versions.txt"
for s in rr stride fifo sjf prr cfs; do
 echo "===== $s ====="
 (
  cd "$work"
  rm -f .qemu.out
  if make SCHED="$s" grade >"$logdir/$s-grade.log" 2>&1; then gr=0; else gr=$?; fi
  if [[ -f .qemu.out ]]; then cp .qemu.out "$logdir/$s-injected.log"; fi
  tail -15 "$logdir/$s-grade.log"
  echo "$gr" > "$logdir/$s-grade.status"
  if make clean >"$logdir/$s-build.log" 2>&1 && make -j4 SCHED="$s" build-priority >>"$logdir/$s-build.log" 2>&1; then
    if timeout --foreground -k 3s 45s make SCHED="$s" qemu </dev/null >"$logdir/$s-qemu.log" 2>&1; then qr=0; else qr=$?; fi
    grep -aE 'sched class:|sched result:|init check memory pass|panic' "$logdir/$s-qemu.log" || tail -12 "$logdir/$s-qemu.log"
  else
    qr=1
    tail -12 "$logdir/$s-build.log"
  fi
  echo "$qr" > "$logdir/$s-qemu.status"
 )
done
python3 tools/collect_results.py "$logdir"
