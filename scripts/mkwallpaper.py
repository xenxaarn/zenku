#!/usr/bin/env python3
"""Convert a PNG into Zenku's compact wallpaper format (ZWAL).

The desktop compositor blits the raw image directly, so no PNG or zlib code is
needed in the guest. The converter is dependency-free: PNG is decoded with the
Python standard library only.

ZWAL layout (little-endian):
    0  char[4]  magic "ZWAL"
    4  u16      version (1)
    6  u16      width
    8  u16      height
   10  u16      flags (0)
   12  u8[]     RGB888 rows, top to bottom, tightly packed

Usage:
    mkwallpaper.py INPUT.png OUTPUT.wall [--width 960] [--height 720]
"""
import argparse
import struct
import zlib


def decode_png(path):
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit("not a PNG file")

    pos = 8
    width = height = 0
    depth = color = interlace = -1
    idat = []
    while pos + 8 <= len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        pos += 8
        chunk = data[pos:pos + length]
        pos += length + 4
        if kind == b"IHDR":
            width, height, depth, color, _, _, interlace = struct.unpack(
                ">IIBBBBB", chunk)
        elif kind == b"IDAT":
            idat.append(chunk)
        elif kind == b"IEND":
            break

    if depth != 8 or color not in (2, 6) or interlace != 0:
        raise SystemExit("expected 8-bit RGB/RGBA, non-interlaced PNG")

    bpp = 4 if color == 6 else 3
    stride = width * bpp
    raw = zlib.decompress(b"".join(idat))
    rows = []
    prev = bytearray(stride)
    pos = 0
    for _ in range(height):
        kind = raw[pos]
        pos += 1
        row = bytearray(raw[pos:pos + stride])
        pos += stride

        if kind == 1:  # Sub
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
        elif kind == 2:  # Up
            for i in range(stride):
                row[i] = (row[i] + prev[i]) & 0xFF
        elif kind == 3:  # Average
            for i in range(stride):
                left = row[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + ((left + prev[i]) >> 1)) & 0xFF
        elif kind == 4:  # Paeth
            for i in range(stride):
                left = row[i - bpp] if i >= bpp else 0
                up = prev[i]
                corner = prev[i - bpp] if i >= bpp else 0
                p = left + up - corner
                pa = abs(p - left)
                pb = abs(p - up)
                pc = abs(p - corner)
                pred = left if pa <= pb and pa <= pc else (
                    up if pb <= pc else corner)
                row[i] = (row[i] + pred) & 0xFF
        elif kind != 0:
            raise SystemExit("unknown PNG filter %d" % kind)

        rows.append(row)
        prev = row
    return width, height, bpp, rows


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("input")
    ap.add_argument("output")
    ap.add_argument("--width", type=int, default=960)
    ap.add_argument("--height", type=int, default=720)
    args = ap.parse_args()

    width, height, bpp, rows = decode_png(args.input)
    out_w = args.width
    out_h = args.height

    # Right-anchored 4:3 crop, then an integer box downsample. This keeps the
    # subject on the right side of a 16:9 source inside a 4:3 desktop.
    crop_w = height * 4 // 3
    crop_h = height
    if crop_w > width:
        crop_w = width
        crop_h = width * 3 // 4
    x0 = width - crop_w
    y0 = (height - crop_h) // 2

    step_x = crop_w / out_w
    step_y = crop_h / out_h
    if step_x != int(step_x) or step_y != int(step_y):
        raise SystemExit("crop is not an integer multiple of the output size")
    step_x = int(step_x)
    step_y = int(step_y)

    pixels = bytearray(out_w * out_h * 3)
    dst = 0
    for oy in range(out_h):
        r0 = y0 + oy * step_y
        for ox in range(out_w):
            c0 = x0 + ox * step_x
            total = [0, 0, 0]
            for dy in range(step_y):
                row = rows[r0 + dy]
                for dx in range(step_x):
                    i = (c0 + dx) * bpp
                    total[0] += row[i]
                    total[1] += row[i + 1]
                    total[2] += row[i + 2]
            count = step_x * step_y
            pixels[dst] = total[0] // count
            pixels[dst + 1] = total[1] // count
            pixels[dst + 2] = total[2] // count
            dst += 3

    header = b"ZWAL" + struct.pack("<HHHH", 1, out_w, out_h, 0)
    with open(args.output, "wb") as out:
        out.write(header)
        out.write(pixels)


if __name__ == "__main__":
    main()
