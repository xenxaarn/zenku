#!/usr/bin/env python3
"""End-to-end desktop regression for Zenku's userland compositor.

Boots the ISO, starts wm, and drives the launcher, terminal, About window,
drag, close, and theme switch entirely through QEMU's monitor. Screenshots are
written as PNG so the run can be reviewed without extra tools.

Usage:
    test-wm.py [ISO] [--out DIR] [--accel auto|kvm|tcg] [--timeout SECONDS]
"""
import argparse
import os
import re
import socket
import struct
import subprocess
import sys
import tempfile
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

PANEL_DARK = (21, 22, 24)    # 0x151618
PANEL_LIGHT = (248, 248, 246)  # 0xF8F8F6
TERM_BG = (18, 19, 21)      # 0x121315
MENU_BG = (30, 32, 34)      # 0x1E2022


class VM:
    def __init__(self, iso, accel, timeout):
        self.iso = os.path.abspath(iso)
        self.timeout = timeout
        self.tmp = tempfile.mkdtemp(prefix="zenku-wmtest-")
        self.mon_path = os.path.join(self.tmp, "mon.sock")
        self.ser_path = os.path.join(self.tmp, "ser.sock")
        self.serial = bytearray()
        self.failures = []
        self.results = []
        self.accel = accel
        self.cursor = None
        self.screen = None
        self.proc = None
        self.ser = None

    def start(self):
        if self.accel == "auto":
            self.accel = "kvm" if os.access("/dev/kvm", os.R_OK | os.W_OK) \
                else "tcg"
        args = [
            "qemu-system-x86_64", "-cdrom", self.iso, "-m", "2G",
            "-machine", "pc", "-display", "none",
            "-serial", f"unix:{self.ser_path},server=on,nowait",
            "-monitor", f"unix:{self.mon_path},server,nowait",
            "-device", "isa-debug-exit,iobase=0x501,iosize=0x04",
            "-no-reboot",
        ]
        if self.accel == "kvm":
            args += ["-accel", "kvm", "-cpu", "host"]
        self.proc = subprocess.Popen(args, stdout=subprocess.DEVNULL,
                                     stderr=subprocess.STDOUT)
        self.ser = self._connect(self.ser_path)
        self.mon_sock = self._connect(self.mon_path)
        time.sleep(0.2)
        try:
            self.mon_sock.recv(65536)
        except socket.timeout:
            pass

    def _connect(self, path):
        deadline = time.time() + 5
        while time.time() < deadline:
            try:
                s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                s.connect(path)
                s.settimeout(0.05)
                return s
            except OSError:
                time.sleep(0.03)
        raise RuntimeError("socket did not appear: " + path)

    def stop(self):
        if self.proc:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.proc.kill()

    def _reconnect(self, which):
        """Reopen the monitor or serial socket after a host-side reset."""
        path = self.mon_path if which == "mon" else self.ser_path
        old = self.mon_sock if which == "mon" else self.ser
        try:
            old.close()
        except OSError:
            pass
        new = self._connect(path)
        if which == "mon":
            self.mon_sock = new
            try:
                new.recv(65536)
            except socket.timeout:
                pass
        else:
            self.ser = new
        return True

    def pump(self, seconds):
        deadline = time.time() + seconds
        while time.time() < deadline:
            try:
                part = self.ser.recv(65536)
                if part:
                    self.serial.extend(part)
                    continue
            except socket.timeout:
                pass
            except OSError:
                break
            time.sleep(0.01)

    def wait_serial(self, text, timeout):
        deadline = time.time() + timeout
        while time.time() < deadline:
            if text in self.serial.decode("latin-1"):
                return True
            self.pump(0.1)
        return False

    def send_line(self, text):
        try:
            self.ser.sendall((text + "\r").encode())
        except OSError:
            self._reconnect("ser")
            self.ser.sendall((text + "\r").encode())
        self.pump(0.3)

    def _drain(self):
        while True:
            try:
                if not self.mon_sock.recv(65536):
                    return
            except socket.timeout:
                return
            except OSError:
                return

    def mon(self, cmd, timeout=3.0):
        # HMP echoes input and prints a prompt; a fresh prompt in the buffer
        # may belong to the previous command. Append a cheap query with
        # distinctive output and wait for that instead.
        self._drain()
        try:
            self.mon_sock.sendall((cmd + "\ninfo status\n").encode())
        except OSError:
            # A monitor socket can be reset by the host under load. Reconnect
            # once and resend; the guest is unaffected.
            self._reconnect("mon")
            self.mon_sock.sendall((cmd + "\ninfo status\n").encode())
        data = b""
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                part = self.mon_sock.recv(65536)
                if part:
                    data += part
                    if b"VM status:" in data:
                        break
                    continue
            except socket.timeout:
                pass
            except OSError:
                break
            time.sleep(0.005)
        time.sleep(0.02)
        return data.decode("utf-8", "replace")

    def move_raw(self, dx, dy):
        while dx or dy:
            sx = max(-24, min(24, dx))
            sy = max(-24, min(24, dy))
            self.mon(f"mouse_move {sx} {sy}", timeout=0.8)
            if self.cursor is not None:
                w, h = self.screen
                self.cursor = (max(0, min(w - 1, self.cursor[0] + sx)),
                               max(0, min(h - 1, self.cursor[1] + sy)))
            dx -= sx
            dy -= sy
            time.sleep(0.03)

    def move_to(self, tx, ty):
        if self.cursor is None:
            w, h, pixels = self.shot()
            # wm parks the pointer in the middle of the screen at startup.
            self.cursor = (w // 2, h // 2)
        dx = tx - self.cursor[0]
        dy = ty - self.cursor[1]
        if abs(dx) > 1 or abs(dy) > 1:
            self.move_raw(dx, dy)
        # Dead reckoning is exact: the compositor applies every PS/2 delta
        # (the mouse driver drains the 8042 and never drops a packet). The
        # sprite itself is undetectable over the black wallpaper, so a
        # screenshot scan would be unreliable here.

    def button(self, down):
        self.mon("mouse_button 1" if down else "mouse_button 0", timeout=0.6)
        time.sleep(0.06)

    def click(self, x, y):
        self.move_to(x, y)
        self.button(True)
        self.button(False)
        time.sleep(0.25)
        self.pump(0.05)

    def key(self, name):
        self.mon("sendkey " + name, timeout=0.6)
        time.sleep(0.05)

    def shot(self, name=None):
        path = os.path.join(self.tmp, "shot.ppm")
        for old in (path,):
            if os.path.exists(old):
                os.unlink(old)
        self.mon("screendump " + path, timeout=3.0)
        deadline = time.time() + 3
        while time.time() < deadline:
            if os.path.exists(path) and os.path.getsize(path) > 1024:
                break
            time.sleep(0.02)
        with open(path, "rb") as f:
            data = f.read()
        # P6 header: magic, width, height, maxval, then binary rows.
        pos = 0
        tokens = []
        while len(tokens) < 4:
            while pos < len(data) and data[pos:pos + 1].isspace():
                pos += 1
            if data[pos:pos + 1] == b"#":
                pos = data.find(b"\n", pos) + 1
                continue
            end = pos
            while end < len(data) and not data[end:end + 1].isspace():
                end += 1
            tokens.append(data[pos:end])
            pos = end + 1
        if tokens[0] != b"P6" or tokens[3] != b"255":
            raise RuntimeError("unexpected screendump format")
        w = int(tokens[1])
        h = int(tokens[2])
        self.screen = (w, h)
        pixels = data[pos:]
        if len(pixels) < w * h * 3:
            raise RuntimeError("short screendump")
        if name:
            write_png(os.path.join(self.out, name + ".png"), w, h, pixels)
        return w, h, pixels

    def check(self, label, ok, detail=""):
        self.results.append((label, ok, detail))
        status = "PASS" if ok else "FAIL"
        print("%s: %s%s" % (status, label,
                            (" (" + detail + ")") if detail else ""))
        if not ok:
            self.failures.append(label)


def write_png(path, w, h, rgb):
    raw = bytearray()
    stride = w * 3
    for y in range(h):
        raw.append(0)
        raw += rgb[y * stride:(y + 1) * stride]

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF))

    header = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", header))
        f.write(chunk(b"IDAT", zlib.compress(bytes(raw), 6)))
        f.write(chunk(b"IEND", b""))


def px(shot, x, y):
    w, h, pixels = shot
    i = (y * w + x) * 3
    return pixels[i], pixels[i + 1], pixels[i + 2]


def region_changed(a, b, x0, y0, x1, y1):
    w, h, pa = a
    _, _, pb = b
    for y in range(y0, y1):
        i = (y * w + x0) * 3
        j = (y * w + x1) * 3
        if pa[i:j] != pb[i:j]:
            return True
    return False


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("iso", nargs="?", default=os.path.join(ROOT, "build/os.iso"))
    ap.add_argument("--out", default=os.path.join(ROOT, "build/test/wm"))
    ap.add_argument("--accel", choices=["auto", "kvm", "tcg"], default="auto")
    ap.add_argument("--timeout", type=int, default=600)
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    vm = VM(args.iso, args.accel, args.timeout)
    vm.out = args.out
    try:
        vm.start()
        if not vm.wait_serial("init: exiting with status 0", args.timeout):
            vm.check("boot reaches the shell", False)
            return 1
        vm.send_line("wm")
        if not vm.wait_serial("wm: desktop running", 60):
            vm.check("wm starts", False)
            return 1
        vm.check("wm starts", True)
        time.sleep(1.0)

        desktop = vm.shot("01-desktop")
        wall = px(desktop, 0, 0)
        vm.check("wallpaper image is loaded", wall != (10, 16, 32) and
                 wall != (18, 32, 54), str(wall))
        vm.check("panel is dark", px(desktop, 500, 760) == PANEL_DARK)

        vm.click(26, 746)
        menu = vm.shot("02-launcher")
        vm.check("launcher menu opens", px(menu, 150, 705) == MENU_BG)

        # Launcher is a 3-column icon grid; Terminal is the first cell.
        vm.click(41, 595)
        time.sleep(1.5)
        term = vm.shot("03-terminal")
        vm.check("terminal window opens", px(term, 300, 300) == TERM_BG)

        vm.key("l")
        vm.key("s")
        vm.key("ret")
        time.sleep(0.8)
        ls = vm.shot("04-terminal-ls")
        vm.check("terminal shows ls output",
                 region_changed(term, ls, 80, 70, 320, 270))

        vm.click(26, 746)
        vm.click(133, 641)  # About Zenku: grid row 1, col 2
        time.sleep(1.0)
        about = vm.shot("05-about")
        header = px(about, 300, 120)
        vm.check("About window opens", header != px(desktop, 300, 120))

        # About is the second window: frame at (117,76), title bar y 76..106.
        vm.move_to(317, 91)
        vm.button(True)
        vm.move_to(437, 171)
        vm.button(False)
        time.sleep(0.5)
        drag = vm.shot("06-drag")
        vm.check("window drags",
                 px(drag, 300, 120) != header and
                 px(drag, 300, 200) == header)

        vm.click(785, 171)
        time.sleep(0.8)
        closed = vm.shot("07-close")
        vm.check("window closes", px(closed, 300, 180) == TERM_BG)

        vm.click(26, 746)
        vm.click(87, 687)  # theme toggle: grid row 2, col 1 (after Browser)
        time.sleep(0.8)
        theme = vm.shot("08-light-theme")
        vm.check("theme switches to light", px(theme, 500, 760) == PANEL_LIGHT)

        serial = vm.serial.decode("latin-1")
        vm.check("compositor is still alive", "wm: exiting" not in serial)
        vm.check("no page faults after startup",
                 "page fault" not in serial.split("init: exiting")[-1])
    except Exception:
        vm.pump(0.5)
        print("\n=== unexpected error; serial tail ===")
        print(vm.serial.decode("latin-1")[-6000:])
        raise
    finally:
        vm.stop()

    print("\n%d/%d checks passed" % (len(vm.results) - len(vm.failures),
                                     len(vm.results)))
    if vm.failures:
        print("failed: " + ", ".join(vm.failures))
        print("\n=== serial tail ===")
        print(vm.serial.decode("latin-1")[-4000:])
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
