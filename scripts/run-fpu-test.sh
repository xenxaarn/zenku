#!/usr/bin/env bash
# Floating-point regression: two processes hammer the FPU concurrently so the
# timer preempts them mid-calculation. Correct results prove the kernel saves
# and restores the vector state across context switches.
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
ISO=${1:-$ROOT/build/os.iso}
[ -f "$ISO" ] || { echo "run-fpu-test: missing ISO: $ISO" >&2; exit 1; }

LOG=$(mktemp "${TMPDIR:-/tmp}/zenku-fpu.XXXXXX")
trap 'rm -f "$LOG"' EXIT

if ! python3 "$ROOT/scripts/qemu-probe.py" "$ISO" \
    --wait 45 --wait-line "user: /init returned to the kernel" \
    --serial-send "$(printf 'stop\rsh\r/bin/fputest\rexit')" \
    --action sleep:8 \
    > "$LOG" 2>&1; then
    echo "run-fpu-test: probe failed"
    tail -40 "$LOG"
    exit 1
fi

check() {
    if ! grep -q "$1" "$LOG"; then
        echo "FAIL: missing: $1"
        tail -40 "$LOG"
        exit 1
    fi
}

check "fputest: child H500=6792 ok"
check "fputest: parent H1000=7485 ok"

echo "PASS: user-space floating point and FPU context switching"
