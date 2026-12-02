#!/usr/bin/env bash
# Interactive smoke test: boot the ISO, type "help" through the QEMU monitor,
# and verify that the PS/2 keyboard path reached the framebuffer console.
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
ISO=${1:-$ROOT/build/os.iso}
[ -f "$ISO" ] || { echo "run-input-test: missing ISO: $ISO" >&2; exit 1; }

LOG=$(mktemp "${TMPDIR:-/tmp}/zenku-input.XXXXXX")
trap 'rm -f "$LOG"' EXIT

# The desktop auto-starts; return to the kernel console first, then type.
if ! python3 "$ROOT/scripts/qemu-probe.py" "$ISO" \
    --wait 60 --wait-line "wm: desktop running" \
    --serial-send "stop" \
    --keys "h,e,p,left,l,ret" --mouse "200,120" > "$LOG" 2>&1; then
    echo "run-input-test: probe failed"
    cat "$LOG"
    exit 1
fi

if ! grep -q "commands: help" "$LOG"; then
    echo "FAIL: edited command did not run"
    tail -20 "$LOG"
    exit 1
fi
if ! grep -q "commands: help" "$LOG"; then
    echo "FAIL: help command did not run"
    tail -20 "$LOG"
    exit 1
fi
if ! grep -q "mouse: pointer active" "$LOG"; then
    echo "FAIL: mouse packets did not reach the desktop"
    tail -20 "$LOG"
    exit 1
fi

echo "PASS: PS/2 keyboard and mouse reached the desktop console"
