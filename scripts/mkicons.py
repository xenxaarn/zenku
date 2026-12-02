#!/usr/bin/env python3
"""Pack PNG app icons into Zenku's icon format (ZICO).

The compositor blits RGBA icons directly, so no PNG or zlib code is needed in
the guest. The converter uses only the Python standard library.

ZICO layout (little-endian):
    0  char[4]  magic "ZICO"
    4  u16      version (1)
    6  u16      count
    8  u16      width
   10  u16      height
   12  u16      flags (0)
   14  u8[]     count * width * height RGBA8888, top to bottom

Usage:
    mkicons.py OUTPUT.icons ICON.png [ICON.png ...]
"""
import struct
import sys
import zlib


def decode_png(path):
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit("not a PNG file: " + path)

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

        if kind == 1:
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
        elif kind == 2:
            for i in range(stride):
                row[i] = (row[i] + prev[i]) & 0xFF
        elif kind == 3:
            for i in range(stride):
                left = row[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + ((left + prev[i]) >> 1)) & 0xFF
        elif kind == 4:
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
    if len(sys.argv) < 3:
        raise SystemExit("usage: mkicons.py OUTPUT.icons ICON.png ...")
    out_path = sys.argv[1]
    inputs = sys.argv[2:]

    decoded = []
    for path in inputs:
        decoded.append(decode_png(path))

    width, height = decoded[0][0], decoded[0][1]
    for w, h, _, _ in decoded:
        if (w, h) != (width, height):
            raise SystemExit("icons must share one size")

    payload = bytearray()
    for w, h, bpp, rows in decoded:
        for row in rows:
            for x in range(width):
                i = x * bpp
                r, g, b = row[i], row[i + 1], row[i + 2]
                a = row[i + 3] if bpp == 4 else 0xFF
                payload += bytes((r, g, b, a))

    header = b"ZICO" + struct.pack("<HHHHH", 1, len(decoded), width, height, 0)
    with open(out_path, "wb") as out:
        out.write(header)
        out.write(payload)


if __name__ == "__main__":
    main()
