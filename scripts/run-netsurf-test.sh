#!/usr/bin/env bash
# NetSurf support-library regression: parse an HTML document with the real
# Hubbub HTML5 parser into a libdom document and read the root element back.
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
ISO=${1:-$ROOT/build/os.iso}
[ -f "$ISO" ] || { echo "run-netsurf-test: missing ISO: $ISO" >&2; exit 1; }

LOG=$(mktemp "${TMPDIR:-/tmp}/zenku-ns.XXXXXX")
trap 'rm -f "$LOG"' EXIT

if ! python3 "$ROOT/scripts/qemu-probe.py" "$ISO" \
    --wait 45 --wait-line "user: /init returned to the kernel" \
    --serial-send "$(printf 'stop\rsh\r/bin/nstest\rexit')" \
    --action sleep:6 \
    > "$LOG" 2>&1; then
    echo "run-netsurf-test: probe failed"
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

check "nstest: root element <HTML>"
check "nstest: p display=block color=#ff0000"
check "nstest: ok, parsed"

echo "PASS: Hubbub parsed HTML into a libdom document; libcss cascade applied"
