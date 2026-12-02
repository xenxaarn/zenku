#!/usr/bin/env python3
"""Boot an ISO under QEMU, then poke the monitor for CPU/memory state.

Usage:
    qemu-probe.py [iso] [--addr ADDR] [--len N] [--wait SECONDS]

Prints the serial log, then `info registers`, a virtual read at ADDR, and a
physical read at ADDR. Useful when the boot chain hangs and serial output
stops: the monitor still answers.
"""
import argparse
import os
import re
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)


def monitor(sock_path, commands, timeout=5.0):
    def connect():
        deadline = time.time() + max(timeout, 10.0)
        while time.time() < deadline:
            try:
                s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                s.connect(sock_path)
                return s
            except OSError:
                time.sleep(0.05)
        raise RuntimeError("monitor socket never appeared")

    s = connect()
    s.settimeout(2.0)
    # Drain the banner.
    time.sleep(0.2)
    try:
        s.recv(65536)
    except socket.timeout:
        pass

    out = []
    for cmd in commands:
        if cmd.startswith("__sleep "):
            time.sleep(float(cmd.split()[1]))
            continue
        try:
            s.sendall((cmd + "\n").encode())
        except OSError:
            # Host-side socket reset; reconnect once without restarting QEMU.
            s = connect()
            s.settimeout(2.0)
            s.sendall((cmd + "\n").encode())
        time.sleep(0.25)
        chunk = b""
        try:
            while True:
                part = s.recv(65536)
                if not part:
                    break
                chunk += part
        except socket.timeout:
            pass
        except OSError:
            pass
        text = chunk.decode("utf-8", "replace")
        # Strip readline echo/escape noise.
        text = re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", text)
        lines = [ln for ln in text.splitlines() if ln.strip() and ln.strip().startswith("(") is False]
        out.append("$ " + cmd)
        out.extend(lines)
    s.close()
    return "\n".join(out)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("iso", nargs="?", default=os.path.join(ROOT, "build/test/os.iso"))
    ap.add_argument("--addr", default="0x20070")
    ap.add_argument("--len", type=int, default=32)
    ap.add_argument("--wait", type=float, default=4.0)
    ap.add_argument("--screendump", default="", help="save a framebuffer image")
    ap.add_argument("--keys", default="", help="comma-separated sendkey names")
    ap.add_argument("--mouse", default="", help="relative mouse move as dx,dy")
    ap.add_argument("--click", action="store_true", help="left click after moving")
    ap.add_argument("--action", action="append", default=[],
                    help="scripted monitor action: mouse:DX,DY, click, rclick, "
                         "down, up, key:NAME, sleep:SECONDS, dump:PATH, "
                         "serial:TEXT")
    ap.add_argument("--wait-line", default="",
                    help="wait for this serial line before monitor commands")
    ap.add_argument("--serial-send", default="",
                    help="type this text on COM1 and capture the reply")
    ap.add_argument("--bios", default="",
                    help="firmware image to pass to QEMU (-bios), e.g. OVMF")
    ap.add_argument("--drive", action="append", default=[],
                    help="raw disk image to attach (repeatable)")
    ap.add_argument("--drive-bus", choices=["ahci", "pata"], default="pata",
                    help="controller used for --drive images")
    args = ap.parse_args()

    iso = os.path.abspath(args.iso)
    qemu = os.environ.get("QEMU", "qemu-system-x86_64")
    tmp = tempfile.mkdtemp(prefix="zenku-probe-")
    sock = os.path.join(tmp, "mon.sock")
    serial = os.path.join(tmp, "serial.log")
    serial_sock_path = (os.path.join(tmp, "serial.sock")
                        if (args.serial_send or
                            any(a.startswith("serial:") for a in args.action))
                        else "")
    serial_arg = (f"unix:{serial_sock_path},server=on,nowait"
                  if serial_sock_path else f"file:{serial}")

    qemu_args = [
        qemu,
        "-cdrom", iso,
        "-m", "2G",
        "-machine", os.environ.get("ZENKU_MACHINE", "pc"),
        "-display", "none",
        "-serial", serial_arg,
        "-monitor", f"unix:{sock},server,nowait",
        "-device", "isa-debug-exit,iobase=0x501,iosize=0x04",
        "-no-reboot",
    ]
    extra = os.environ.get("ZENKU_EXTRA", "").split()
    qemu_args += extra
    if args.bios:
        qemu_args[1:1] = ["-bios", args.bios]
    if args.drive:
        # Attached disks can win the firmware's default boot order, and the
        # data image has no boot code. Force the CD-ROM first.
        qemu_args += ["-boot", "order=d"]
        if args.drive_bus == "ahci":
            qemu_args += ["-device", "ahci,id=ahci"]
            for i, path in enumerate(args.drive):
                qemu_args += ["-drive",
                              f"if=none,id=disk{i},"
                              f"file={os.path.abspath(path)},format=raw"]
                qemu_args += ["-device",
                              f"ide-hd,drive=disk{i},bus=ahci.{i}"]
        else:
            for path in args.drive:
                qemu_args += ["-drive",
                              f"file={os.path.abspath(path)},format=raw,"
                              "if=ide"]
    proc = subprocess.Popen(
        qemu_args,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT,
    )

    ser = None
    serial_buf = bytearray()

    def open_serial():
        deadline = time.time() + 5.0
        while time.time() < deadline:
            try:
                s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                s.connect(serial_sock_path)
                s.setblocking(False)
                return s
            except OSError:
                time.sleep(0.05)
        raise RuntimeError("serial socket never appeared")

    def pump(until):
        while time.time() < until:
            if ser is not None:
                try:
                    chunk = ser.recv(65536)
                except BlockingIOError:
                    chunk = b""
                if chunk:
                    serial_buf.extend(chunk)
            time.sleep(0.05)

    def seen_text():
        if ser is not None:
            return bytes(serial_buf).decode("latin-1")
        try:
            with open(serial, "rb") as f:
                return f.read().decode("latin-1")
        except OSError:
            return ""

    try:
        if serial_sock_path:
            ser = open_serial()

        if args.wait_line:
            deadline = time.time() + args.wait
            while time.time() < deadline:
                pump(min(time.time() + 0.05, deadline))
                if args.wait_line in seen_text():
                    pump(time.time() + 0.5)
                    break
        else:
            pump(time.time() + args.wait)

        if args.serial_send:
            text = args.serial_send
            if not text.endswith(("\r", "\n")):
                text += "\r"
            # Send one line at a time. Writing a long script in one burst can
            # overflow the small COM1 receive ring before the shell drains it.
            lines = [line for line in text.replace("\n", "\r").split("\r")
                     if line]
            for line in lines:
                ser.sendall((line + "\r").encode())
                pump(time.time() + 0.06)
            pump(time.time() + 1.5 + 0.05 * len(lines))
        n = args.len
        cmds = []

        def mouse_steps(dx, dy):
            # Keep each PS/2 packet small enough for the 8-bit delta fields.
            while dx or dy:
                sx = max(-40, min(40, dx))
                sy = max(-40, min(40, dy))
                cmds.append(f"mouse_move {sx} {sy}")
                cmds.append("__sleep 0.05")
                dx -= sx
                dy -= sy

        if args.keys:
            cmds += ["sendkey " + key for key in args.keys.split(",")]
        if args.mouse:
            dx, dy = args.mouse.split(",")
            mouse_steps(int(dx), int(dy))
        if args.click:
            cmds += ["mouse_button 1", "mouse_button 0"]
        for action in args.action:
            if action.startswith("mouse:"):
                dx, dy = action[6:].split(",")
                mouse_steps(int(dx), int(dy))
            elif action == "click":
                cmds += ["mouse_button 1", "__sleep 0.12", "mouse_button 0"]
            elif action == "rclick":
                cmds += ["mouse_button 2", "__sleep 0.12", "mouse_button 0"]
            elif action == "down":
                cmds.append("mouse_button 1")
            elif action == "up":
                cmds.append("mouse_button 0")
            elif action.startswith("key:"):
                cmds.append("sendkey " + action[4:])
            elif action.startswith("keyseq:"):
                for key in action[7:].split(","):
                    cmds += ["sendkey " + key, "__sleep 0.08"]
            elif action.startswith("sleep:"):
                cmds.append("__sleep " + action[6:])
            elif action.startswith("dump:"):
                cmds.append("screendump " + os.path.abspath(action[5:]))
            elif action.startswith("mon:"):
                cmds.append(action[4:])
            elif action.startswith("xp:"):
                addr, ln = action[3:].split(",")
                cmds.append(f"xp /{ln}xb {addr}")
            elif action.startswith("serial:"):
                text = action[7:]
                ser.sendall((text + "\r").encode())
                cmds.append("__sleep 0.8")
            else:
                raise RuntimeError("unknown action: " + action)
        if args.screendump:
            cmds.append(f"screendump {os.path.abspath(args.screendump)}")
        cmds += [
            "info tlb",
            "info registers",
            f"x /{n}xb {args.addr}",
            f"xp /{n}xb {args.addr}",
            "info mem",
        ]
        out = monitor(sock, cmds)
        # Drain serial output produced by the monitor commands (for example,
        # a program that exits after a sendkey) before the VM is stopped.
        pump(time.time() + 1.0)
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()

    if ser is not None:
        with open(serial, "wb") as f:
            f.write(serial_buf)

    print("=== serial ===")
    if os.path.exists(serial):
        with open(serial, "rb") as f:
            sys.stdout.write(f.read().decode("latin-1").replace("\0", "\\0"))
    print()
    print("=== monitor ===")
    print(out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
