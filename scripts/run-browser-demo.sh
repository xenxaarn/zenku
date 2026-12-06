#!/usr/bin/env bash
# Boot the Zenku desktop with a writable /data disk and the browser package
# served on the host, ready to `install-browser`.
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
ISO=${1:-$ROOT/build/os.iso}
[ -f "$ISO" ] || { echo "run-browser-demo: missing ISO: $ISO" >&2; exit 1; }

QEMU=${QEMU:-qemu-system-x86_64}
PORT=${PORT:-18090}
DISK=${DISK:-/tmp/opencode/zenku-data.img}

make -C "$ROOT" browser-pkg >/dev/null || {
    echo "run-browser-demo: browser-pkg failed" >&2; exit 1; }

if [ ! -f "$DISK" ]; then
    mkdir -p "$(dirname "$DISK")"
    scripts/mkdataimg.sh "$DISK" 64 ZENKU_DATA mbr >/dev/null
fi

python3 -m http.server --bind 0.0.0.0 --directory "$ROOT/build/pkg" "$PORT" \
    >/dev/null 2>&1 &
SRV=$!
trap 'kill $SRV 2>/dev/null' EXIT
sleep 1

cat <<EOF
============================================================
  Zenku browser demo
------------------------------------------------------------
  In the desktop, open the Terminal and type:

      install-browser http://10.0.2.2:$PORT/browser

  Then click the launcher (bottom-left) and pick "Browser".
============================================================
EOF

exec "$QEMU" -cdrom "$ISO" -m 2G -machine pc -vga std -no-reboot \
    -device e1000,netdev=net0 -netdev user,id=net0 \
    -drive file="$DISK",format=raw,if=ide -boot order=d \
    -serial stdio
