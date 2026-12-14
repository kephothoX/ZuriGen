#!/usr/bin/env bash
# ---------------------------------------------------------------------------
# run-qemu.sh -- boot the ZuriGen QNX x86_64 image headless and capture the
# serial console.  Runs on Linux or inside WSL2 (uses KVM when available).
#
# Usage: run-qemu.sh <image-dir> <console-log> [timeout-seconds] [--keep-running]
#
# Exits 0 when the console shows "ZG-BOOT RESULT: PASS".
# ---------------------------------------------------------------------------
set -euo pipefail

IMG_DIR="${1:?image dir (contains output/disk-qemu)}"
LOG="${2:?console log path}"
TMO="${3:-420}"
KEEP="${4:-}"

DISK="$IMG_DIR/output/disk-qemu"
[ -f "$DISK" ] || { echo "missing $DISK" >&2; exit 2; }

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$DISK" "$WORK/disk.img"          # never modify the pristine image
: > "$LOG"

if [ -w /dev/kvm ]; then
    ACCEL=(-enable-kvm -cpu host)
    echo "[run-qemu] KVM acceleration: yes"
else
    ACCEL=(-cpu max)
    echo "[run-qemu] KVM acceleration: NO (software emulation; timings are not representative)"
fi

qemu-system-x86_64 "${ACCEL[@]}" -smp 2 -m 1G \
    -drive file="$WORK/disk.img",format=raw,if=ide \
    -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-pci,rng=rng0 \
    -nic user,model=virtio-net-pci \
    -display none -monitor none -serial "file:$LOG" &
QPID=$!

echo "[run-qemu] qemu pid $QPID, console log: $LOG"
END=$(( $(date +%s) + TMO ))
while kill -0 "$QPID" 2>/dev/null; do
    if grep -q "ZG-BOOT DONE" "$LOG" 2>/dev/null; then break; fi
    if [ "$(date +%s)" -ge "$END" ]; then echo "[run-qemu] TIMEOUT after ${TMO}s" >&2; break; fi
    sleep 2
done

if [ "$KEEP" != "--keep-running" ]; then
    kill "$QPID" 2>/dev/null || true
    wait "$QPID" 2>/dev/null || true
fi

grep -q "ZG-BOOT RESULT: PASS" "$LOG"
