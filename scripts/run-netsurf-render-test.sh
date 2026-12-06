#!/usr/bin/env bash
# NetSurf render test: boot Zenku with a data disk carrying `nsrender`
# binary, run it against a URL, and check that NetSurf fetches, lays out and
# renders the page (it reports the page extents and writes a PPM).
#
#   run-netsurf-render-test.sh [iso] [url]
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
ISO=${1:-$ROOT/build/os.iso}
URL=${2:-https://example.com/}
[ -f "$ISO" ] || { echo "run-netsurf-test: missing ISO: $ISO" >&2; exit 1; }

make -C "$ROOT" nsrender >/dev/null || {
    echo "run-netsurf-test: netsurf build failed" >&2; exit 1; }

WORK=$(mktemp -d "${TMPDIR:-/tmp}/zenku-netsurf.XXXXXX")
LOG="$WORK/serial.log"
DISK="$WORK/data.img"
OUTPPM="$WORK/netsurf.ppm"
trap 'rm -rf "$WORK"' EXIT

DEBUGFS=${DEBUGFS:-debugfs}
scripts/mkdataimg.sh "$DISK" 64 ZENKU_DATA mbr >/dev/null
OFFSET=$((2048 * 512))
"$DEBUGFS" -w -R "write $ROOT/build/user/nsrender.elf /nsrender" \
    "$DISK?offset=$OFFSET" >/dev/null 2>&1 || {
    echo "run-netsurf-test: debugfs write failed" >&2; exit 1; }

export ZENKU_EXTRA="-device e1000,netdev=net0 -netdev user,id=net0"

if ! python3 "$ROOT/scripts/qemu-probe.py" "$ISO" \
    --wait 60 --wait-line "wm: desktop running" \
    --serial-send "$(printf 'stop\rsh\r/data/nsrender %s\r' "$URL")" \
    --drive "$DISK" --drive-bus ahci \
    --action sleep:40 \
    > "$LOG" 2>&1; then
    echo "run-netsurf-test: probe failed"
    tail -50 "$LOG"
    exit 1
fi

if ! grep -q "netsurf: content loaded" "$LOG"; then
    echo "FAIL: NetSurf did not load the page"
    grep -a "netsurf:" "$LOG" | tail -20
    exit 1
fi

if ! grep -q "netsurf: wrote" "$LOG"; then
    echo "FAIL: NetSurf did not render the page"
    grep -a "netsurf:" "$LOG" | tail -20
    exit 1
fi

EXT=$(grep -a "netsurf: page extents" "$LOG" | tail -1)
echo "PASS: $EXT (page loaded and rendered)"

# Pull the rendered image back out of the data disk.
"$DEBUGFS" -R "dump /netsurf.ppm $OUTPPM" "$DISK?offset=$OFFSET" \
    >/dev/null 2>&1 || true
if [ -f "$OUTPPM" ]; then
    echo "run-netsurf-test: rendered $(stat -c%s "$OUTPPM") bytes"
    cp "$OUTPPM" "$ROOT/build/netsurf.ppm"
fi
