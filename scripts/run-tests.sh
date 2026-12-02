#!/usr/bin/env bash
# Headless integration test for the boot chain.
#
# The test ISO is built with -dTEST_EXIT. QEMU is started with isa-debug-exit,
# so the last stage that reaches the test hook writes 0x10 and QEMU exits with
# status (0x10 << 1) | 1 == 33.
#
# Hosted runners occasionally lose the tail of the serial stream or reset the
# guest under load, which shows up as exit status 0 with truncated output.
# Retry once with fresh logs before declaring a real failure.
set -uo pipefail

ISO=${1:-build/test/os.iso}
[ -f "$ISO" ] || { echo "run-tests: missing ISO: $ISO" >&2; exit 1; }

QEMU=${QEMU:-qemu-system-x86_64}
TEST_DIR=$(dirname "$ISO")
SERIAL_LOG="$TEST_DIR/serial.log"
QEMU_LOG="$TEST_DIR/qemu.log"
QEMU_DBG="$TEST_DIR/qemu-dbg.log"
EXPECTED_EXIT=33
TIMEOUT=${TEST_TIMEOUT:-45}
ATTEMPTS=${TEST_ATTEMPTS:-3}

MARKERS=(
    "ZENKU STAGE1 OK"
    "boot drive: 0x"
    "ZENKU STAGE2 OK"
    "stage2: unreal mode ready"
    "stage2: e820 entries 0x"
    "stage2: ISO9660 mounted"
    "stage2: stage3 loaded at 0x20000"
    "stage2: ROOT.EXT2 loaded at 0x04000000"
    "stage2: VBE mode 0x"
    "ZENKU STAGE3 OK"
    "stage3: ext2 "
    "stage3: kernel phys 0x"
    "stage3: jumping to kernel"
    "ZENKU KERNEL OK"
    "kernel:"
    "pmm: selftest"
    "vmm: selftest"
    "heap: selftest"
    "vfs: ext2 mounted"
    "kernel: root filesystem ready"
    "kernel: framebuffer banner drawn"
    "kernel: gdt loaded"
    "kernel: idt 256 vectors"
    "kernel: pit configured at 100 Hz"
    "kernel: ps2 keyboard irq1 enabled"
    "kernel: serial irq4 receive enabled"
    "console: ready"
    "kernel: timer running"
    "kernel: ALL TESTS PASSED"
    "kernel: entering idle loop"
)

boot_ok() {
    [ "$STATUS" -eq "$EXPECTED_EXIT" ] || return 1
    for marker in "${MARKERS[@]}"; do
        grep -q "$marker" "$SERIAL_LOG" || return 1
    done
    return 0
}

attempt=1
while :; do
    : > "$SERIAL_LOG"
    : > "$QEMU_DBG"
    set +e
    timeout "$TIMEOUT" "$QEMU" \
        -cdrom "$ISO" \
        -m 2G \
        -machine pc \
        -accel tcg -cpu qemu64 \
        -display none \
        -serial "file:$SERIAL_LOG" \
        -device isa-debug-exit,iobase=0x501,iosize=0x04 \
        -no-reboot \
        -d int,cpu_reset -D "$QEMU_DBG" \
        >"$QEMU_LOG" 2>&1
    STATUS=$?
    set -e

    if boot_ok; then
        break
    fi
    if [ "$attempt" -ge "$ATTEMPTS" ]; then
        break
    fi
    echo "boot attempt $attempt failed (exit $STATUS), retrying..."
    cp "$SERIAL_LOG" "$SERIAL_LOG.attempt$attempt" 2>/dev/null || true
    cp "$QEMU_LOG" "$QEMU_LOG.attempt$attempt" 2>/dev/null || true
    cp "$QEMU_DBG" "$QEMU_DBG.attempt$attempt" 2>/dev/null || true
    attempt=$((attempt + 1))
done

echo "--- serial ---"
cat "$SERIAL_LOG" 2>/dev/null || true
echo "--------------"
echo "qemu exit status: $STATUS (expected $EXPECTED_EXIT)"

if [ "$STATUS" -ne "$EXPECTED_EXIT" ]; then
    echo "FAIL: unexpected QEMU exit status"
    echo "--- qemu log ---"
    cat "$QEMU_LOG" 2>/dev/null || true
    echo "--- last interrupts (tail of qemu -d int) ---"
    tail -n 60 "$QEMU_DBG" 2>/dev/null || true
    exit 1
fi

require() {
    if ! grep -q "$1" "$SERIAL_LOG"; then
        echo "FAIL: missing serial line: $1"
        exit 1
    fi
}

for marker in "${MARKERS[@]}"; do
    require "$marker"
done

echo "PASS: boot chain reached the higher-half kernel"
