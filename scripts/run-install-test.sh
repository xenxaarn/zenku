#!/usr/bin/env bash
# install-browser test: serve the browser package from the host, install it
# into a writable /data disk, and check the binary and dock manifest land.
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
ISO=${1:-$ROOT/build/os.iso}
[ -f "$ISO" ] || { echo "run-install-test: missing ISO: $ISO" >&2; exit 1; }

make -C "$ROOT" browser-pkg >/dev/null || {
    echo "run-install-test: browser-pkg failed" >&2; exit 1; }
PKG_DIR="$ROOT/build/pkg"

PORT=18090
WORK=$(mktemp -d "${TMPDIR:-/tmp}/zenku-install.XXXXXX")
LOG="$WORK/serial.log"
DISK="$WORK/data.img"
trap 'kill $SRV 2>/dev/null; rm -rf "$WORK"' EXIT

scripts/mkdataimg.sh "$DISK" 16 ZENKU_DATA mbr >/dev/null

python3 -m http.server --bind 0.0.0.0 --directory "$PKG_DIR" "$PORT" \
    >/dev/null 2>&1 &
SRV=$!
sleep 1

# Phase 1: no URL — install-browser copies the package bundled in the ISO.
if ! python3 "$ROOT/scripts/qemu-probe.py" "$ISO" \
    --wait 45 --wait-line "wm: desktop running" \
    --serial-send "$(printf 'stop\rsh\r/bin/install-browser\rls /data/pkg\rexit')" \
    --drive "$DISK" --drive-bus ahci \
    --action sleep:6 \
    > "$LOG" 2>&1; then
    echo "run-install-test: bundled install probe failed"
    tail -40 "$LOG"
    exit 1
fi
if ! grep -q "installed bundled browser" "$LOG"; then
    echo "FAIL: bundled install did not report success"
    tail -30 "$LOG"
    exit 1
fi
if ! grep -q "browser" "$LOG"; then
    echo "FAIL: bundled package did not land in /data/pkg"
    tail -30 "$LOG"
    exit 1
fi
echo "bundled install: PASS"

export ZENKU_EXTRA="-device e1000,netdev=net0 -netdev user,id=net0"

if ! python3 "$ROOT/scripts/qemu-probe.py" "$ISO" \
    --wait 45 --wait-line "wm: desktop running" \
    --serial-send "$(printf 'stop\rsh\r/bin/install-browser http://10.0.2.2:%s/browser\rls /data/pkg\rls /data/apps.d\r/bin/cat /data/apps.d/browser.app\rexit' "$PORT")" \
    --drive "$DISK" --drive-bus ahci \
    --action sleep:10 \
    > "$LOG" 2>&1; then
    echo "run-install-test: probe failed"
    tail -40 "$LOG"
    exit 1
fi
kill $SRV 2>/dev/null

check() {
    if ! grep -q "$1" "$LOG"; then
        echo "FAIL: missing: $1"
        tail -50 "$LOG"
        exit 1
    fi
}

check "install-browser: wrote"
check "install-browser: done"
check "name=Browser"
check "exec=/data/pkg/browser"
check "icon=browser"

# Second boot: the desktop should pick up the installed app in the dock.
: > "$LOG"
if ! python3 "$ROOT/scripts/qemu-probe.py" "$ISO" \
    --wait 45 --wait-line "wm: desktop running" \
    --drive "$DISK" --drive-bus ahci \
    --action sleep:2 \
    > "$LOG" 2>&1; then
    echo "run-install-test: second boot failed"
    tail -40 "$LOG"
    exit 1
fi

check "wm: installed app 'Browser'"

echo "PASS: install-browser downloaded the package into /data and the dock picked it up"
