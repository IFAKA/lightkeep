#!/usr/bin/env python3 -I
"""capture_png.py DIR - turn the PPM/PGM passes hal_capture.c wrote under DIR/<scene>/ into PNG (stdlib only: zlib, struct)."""
import os, struct, sys, zlib

def png(path, w, h, ch, data):
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    rows = b"".join(b"\x00" + data[y * w * ch:(y + 1) * w * ch] for y in range(h))
    ct = 2 if ch == 3 else 0
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, ct, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))

def main():
    root = sys.argv[1]
    n = 0
    for d, _, files in os.walk(root):
        for f in files:
            if not f.endswith((".ppm", ".pgm")):
                continue
            p = os.path.join(d, f)
            b = open(p, "rb").read()
            parts = b.split(b"\n", 3)
            w, h = map(int, parts[1].split())
            png(p[:-4] + ".png", w, h, 3 if f.endswith(".ppm") else 1, parts[3])
            os.remove(p)
            n += 1
    print("capture_png: %d passes under %s" % (n, root))

main()
