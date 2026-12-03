#!/usr/bin/env bash
# Network smoke test: boot with a QEMU user-mode NIC and verify the e1000
# driver comes up and the IPv4/ARP/ICMP path answers the gateway.
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
ISO=${1:-$ROOT/build/os.iso}
[ -f "$ISO" ] || { echo "run-net-test: missing ISO: $ISO" >&2; exit 1; }

LOG=$(mktemp "${TMPDIR:-/tmp}/zenku-net.XXXXXX")
trap 'rm -f "$LOG"' EXIT

export ZENKU_EXTRA="-device e1000,netdev=net0 -netdev user,id=net0"

if ! python3 "$ROOT/scripts/qemu-probe.py" "$ISO" \
    --wait 40 --wait-line "user: /init returned to the kernel" \
    > "$LOG" 2>&1; then
    echo "run-net-test: probe failed"
    tail -60 "$LOG"
    exit 1
fi

check() {
    if ! grep -q "$1" "$LOG"; then
        echo "FAIL: missing: $1"
        tail -60 "$LOG"
        exit 1
    fi
}

check "e1000: "
check "net: 10.0.2.15/24 gw 10.0.2.2"
check "net: loopback ping ok"
check "net: arp gateway ok"

echo "PASS: e1000 up; ICMP loopback works; ARP resolved the gateway"
