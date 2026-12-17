#!/usr/bin/env python3
"""Convert ge_patch_envmap.bin (64x64 PSP 565: R in bits 0-4, G 5-10,
B 11-15, little-endian) into a BMP, scaled up 4x. View it, or make a PNG
with: sips -s format png out.bmp --out out.png

Usage: python3 tools/envmap.py ge_patch_envmap.bin out.bmp [565|5551|4444]
The format argument shows the same bytes as another PSP format would read
them (default 565).
"""
import struct
import sys

W = H = 64
SCALE = 4


def main():
    src, dst = sys.argv[1], sys.argv[2]
    fmt = sys.argv[3] if len(sys.argv) > 3 else "565"
    data = open(src, "rb").read()
    if len(data) != W * H * 2:
        sys.exit("expected %d bytes, got %d" % (W * H * 2, len(data)))
    px = struct.unpack("<%dH" % (W * H), data)
    ow, oh = W * SCALE, H * SCALE
    rows = []
    for y in range(oh - 1, -1, -1):  # BMP rows go bottom-up
        row = bytearray()
        for x in range(ow):
            v = px[(y // SCALE) * W + x // SCALE]
            if fmt == "5551":
                r, g, b = (v & 31) << 3, ((v >> 5) & 31) << 3, ((v >> 10) & 31) << 3
            elif fmt == "4444":
                r, g, b = (v & 15) * 17, ((v >> 4) & 15) * 17, ((v >> 8) & 15) * 17
            else:
                r, g, b = (v & 31) << 3, ((v >> 5) & 63) << 2, (v >> 11) << 3
            row += bytes((b, g, r))
        rows.append(bytes(row))
    body = b"".join(rows)  # ow * 3 = 768, already a multiple of 4
    header = struct.pack("<2sIHHI", b"BM", 54 + len(body), 0, 0, 54)
    info = struct.pack("<IiiHHIIiiII", 40, ow, oh, 1, 24, 0, len(body), 2835, 2835, 0, 0)
    open(dst, "wb").write(header + info + body)


if __name__ == "__main__":
    main()
