"""Generates src/shell/dev/vjjjj.ico (the application icon) with the standard library only.

Design: dark rounded square, a "V" drawn as two glowing strokes with a magenta-to-cyan gradient.
Run: python scripts/make_icon.py
"""
import math
import os
import struct
import zlib

SIZES = [16, 24, 32, 48, 64, 256]


def seg_dist(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    t = max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy)))
    return math.hypot(px - (ax + t * dx), py - (ay + t * dy))


def pixel(u, v):
    """u, v in 0..1. Returns premultiplied-free RGBA floats 0..1."""
    # rounded square mask
    r = 0.2
    qx = max(abs(u - 0.5) - (0.5 - r), 0.0)
    qy = max(abs(v - 0.5) - (0.5 - r), 0.0)
    d = math.hypot(qx, qy) - r
    return d


def render(n):
    rows = []
    aa = 1.0 / n
    for y in range(n):
        row = bytearray()
        for x in range(n):
            acc = [0.0, 0.0, 0.0, 0.0]
            ss = 4
            for sy in range(ss):
                for sx in range(ss):
                    u = (x + (sx + 0.5) / ss) / n
                    v = (y + (sy + 0.5) / ss) / n
                    box = pixel(u, v)
                    if box > 0:
                        continue
                    # background: deep violet vertical gradient
                    bg = (0.07 + 0.05 * v, 0.05, 0.13 + 0.08 * (1 - v))
                    # the V: two strokes meeting at the bottom
                    w = 0.075 if n >= 32 else 0.11
                    dv = min(seg_dist(u, v, 0.22, 0.22, 0.5, 0.80), seg_dist(u, v, 0.78, 0.22, 0.5, 0.80))
                    core = max(0.0, min(1.0, (w - dv) / (aa * 1.5) + 0.5))
                    glow = math.exp(-((dv / (w * 2.2)) ** 2)) * 0.55
                    t = u
                    col = (1.0 * (1 - t) + 0.15 * t, 0.25 * (1 - t) + 0.9 * t, 0.85 * (1 - t) + 1.0 * t)
                    rgb = [bg[i] + col[i] * glow for i in range(3)]
                    rgb = [rgb[i] * (1 - core) + (0.55 + 0.45 * col[i]) * core for i in range(3)]
                    acc[0] += rgb[0]
                    acc[1] += rgb[1]
                    acc[2] += rgb[2]
                    acc[3] += 1.0
            cnt = ss * ss
            a = acc[3] / cnt
            if a > 0:
                c = [min(1.0, acc[i] / acc[3]) for i in range(3)]
            else:
                c = [0, 0, 0]
            row += bytes([int(c[0] * 255 + 0.5), int(c[1] * 255 + 0.5), int(c[2] * 255 + 0.5), int(a * 255 + 0.5)])
        rows.append(bytes(row))
    return rows


def png(n, rows):
    raw = b"".join(b"\x00" + r for r in rows)

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def main():
    images = [png(n, render(n)) for n in SIZES]
    header = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    entries = b""
    for n, data in zip(SIZES, images):
        entries += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    out = os.path.join(os.path.dirname(__file__), "..", "src", "shell", "dev", "vjjjj.ico")
    with open(out, "wb") as f:
        f.write(header + entries + b"".join(images))
    print("wrote", os.path.normpath(out))


if __name__ == "__main__":
    main()
