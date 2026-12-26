#!/usr/bin/env python3
"""Usage: sheet.py OUT.png COLUMNS PICTURE.png... Pictures of compare.py's, a third of their size, side by side."""
import struct
import sys
import zlib

out, columns, paths = sys.argv[1], int(sys.argv[2]), sys.argv[3:]
rows = []
for i in range(0, len(paths), columns):
    small = []
    for path in paths[i:i + columns]:
        data = open(path, "rb").read()
        at, idat = 8, b""
        while at < len(data):
            n, kind = struct.unpack(">I4s", data[at:at + 8])
            if kind == b"IHDR":
                w, h = struct.unpack(">II", data[at + 8:at + 16])
            if kind == b"IDAT":
                idat += data[at + 8:at + 8 + n]
            at += n + 12
        raw = zlib.decompress(idat)
        lines = [raw[y * (w * 3 + 1) + 1:(y + 1) * (w * 3 + 1)] for y in range(0, h - 2, 3)]
        small.append([b"".join(line[x:x + 3] for x in range(0, w * 3 - 8, 9)) for line in lines])
    blank = [bytes(len(line)) for line in small[0]]
    small += [blank] * (columns - len(small))
    rows += [b"\0" + b"".join(parts) for parts in zip(*small)]


def chunk(kind, body):
    return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))


with open(out, "wb") as f:
    f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", (len(rows[0]) - 1) // 3, len(rows), 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(b"".join(rows), 6)) + chunk(b"IEND", b""))
