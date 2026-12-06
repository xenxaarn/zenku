#!/usr/bin/env bash
# Network smoke test: boot with a QEMU user-mode NIC and verify the e1000
# driver, ICMP, ARP, and a real TCP connection to a host HTTP server.
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
ISO=${1:-$ROOT/build/os.iso}
[ -f "$ISO" ] || { echo "run-net-test: missing ISO: $ISO" >&2; exit 1; }

PORT=18080
LOG=$(mktemp "${TMPDIR:-/tmp}/zenku-net.XXXXXX")
trap 'rm -f "$LOG"' EXIT

# Host-side HTTP server. SLIRP forwards guest -> 10.0.2.2:PORT to the host.
python3 - "$PORT" <<'PY' &
import socket, sys
port = int(sys.argv[1])
s = socket.socket()
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(("0.0.0.0", port))
s.listen(4)
s.settimeout(120)
try:
    c, _ = s.accept()
    c.recv(2048)
    body = b"hello from host\n"
    c.sendall(b"HTTP/1.0 200 OK\r\nContent-Length: " +
               str(len(body)).encode() + b"\r\n\r\n" + body)
    c.close()
except Exception:
    pass
s.close()
PY
SRV=$!
trap 'kill $SRV 2>/dev/null; rm -f "$LOG"' EXIT
sleep 1

export ZENKU_EXTRA="-device e1000,netdev=net0 -netdev user,id=net0"

if ! python3 "$ROOT/scripts/qemu-probe.py" "$ISO" \
    --wait 45 --wait-line "user: /init returned to the kernel" \
    --serial-send "$(printf 'stop\rnslookup example.com\rsh\r/bin/tcptest\rwget 10.0.2.2:%s\rwget https://example.com/\rexit' "$PORT")" \
    --action sleep:30 \
    > "$LOG" 2>&1; then
    echo "run-net-test: probe failed"
    tail -60 "$LOG"
    exit 1
fi
kill $SRV 2>/dev/null

check() {
    if ! grep -q "$1" "$LOG"; then
        echo "FAIL: missing: $1"
        tail -60 "$LOG"
        exit 1
    fi
}

check "e1000: "
check "net: dhcp lease"
check "example.com -> "
check "net: loopback ping ok"
check "net: arp gateway ok"
check "tcptest: child received 9 bytes"
check "HTTP/1.0 200 OK"
check "hello from host"
check "wget: connecting to example.com:443 (TLS)"
check "Example Domain"

echo "PASS: e1000, DHCP, DNS, ICMP/ARP, loopback TCP, host TCP, and HTTPS"
