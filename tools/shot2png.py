#!/usr/bin/env python3
"""Turn GePatch dev23+ screenshots (ge_patch_shot_*.bin, R+SELECT) into PNGs.

Header: 8 little-endian u32: "PSHO", "T1\\0\\0", width, height, stride (pixels),
fmt (0 565, 1 5551, 2 4444, 3 8888; PSP layout, red in the low bits), t, 0.
Then stride*height pixels. Standard library only.
Usage: tools/shot2png.py FILE.bin [...]   (writes FILE.png next to each)
"""
import struct
import sys
import zlib


def pixel(v, fmt):
    if fmt == 0:
        r, g, b = v & 31, (v >> 5) & 63, (v >> 11) & 31
        return (r * 255 // 31, g * 255 // 63, b * 255 // 31)
    if fmt == 1:
        r, g, b = v & 31, (v >> 5) & 31, (v >> 10) & 31
        return (r * 255 // 31, g * 255 // 31, b * 255 // 31)
    if fmt == 2:
        r, g, b = v & 15, (v >> 4) & 15, (v >> 8) & 15
        return (r * 17, g * 17, b * 17)
    return (v & 255, (v >> 8) & 255, (v >> 16) & 255)


def convert(path):
    data = open(path, "rb").read()
    magic, magic2, w, h, stride, fmt, t, _ = struct.unpack_from("<8I", data)
    if magic != 0x4F485350 or magic2 != 0x3154:
        raise SystemExit(f"{path}: not a GePatch shot")
    bpp = 4 if fmt == 3 else 2
    need = 32 + stride * h * bpp
    if len(data) < need:
        raise SystemExit(f"{path}: short file ({len(data)} < {need})")
    unit = "<I" if bpp == 4 else "<H"
    rows = bytearray()
    for y in range(h):
        rows.append(0)
        base = 32 + y * stride * bpp
        for x in range(w):
            (v,) = struct.unpack_from(unit, data, base + x * bpp)
            rows.extend(pixel(v, fmt))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(rows), 6)) + chunk(b"IEND", b"")
    out = path[:-4] + ".png" if path.endswith(".bin") else path + ".png"
    open(out, "wb").write(png)
    print(f"{out}: {w}x{h} fmt={fmt} t={t}")


if __name__ == "__main__":
    for p in sys.argv[1:]:
        convert(p)
