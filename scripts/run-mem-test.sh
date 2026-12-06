#!/usr/bin/env bash
# libc allocator regression: patterns survive free/realloc and freed space is
# coalesced and reused instead of growing the heap.
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
ISO=${1:-$ROOT/build/os.iso}
[ -f "$ISO" ] || { echo "run-mem-test: missing ISO: $ISO" >&2; exit 1; }

LOG=$(mktemp "${TMPDIR:-/tmp}/zenku-mem.XXXXXX")
trap 'rm -f "$LOG"' EXIT

if ! python3 "$ROOT/scripts/qemu-probe.py" "$ISO" \
    --wait 45 --wait-line "user: /init returned to the kernel" \
    --serial-send "$(printf 'stop\rsh\r/bin/memtest\rexit')" \
    --action sleep:6 \
    > "$LOG" 2>&1; then
    echo "run-mem-test: probe failed"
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

check "memtest: patterns ok"
check "memtest: reuse ok"

echo "PASS: libc malloc/free integrity and coalescing"
