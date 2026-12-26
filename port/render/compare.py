#!/usr/bin/env python3
"""Usage: compare.py PATH/NAME BUILD... Turns NAME.<build>_<frame>.ppm into .png and says how each
build's pictures differ from the first build's: pixels, mean and largest difference of a channel, and
the pixels off by more than 16. Where some are, NAME.diff-<build>_<frame>.png shows them. Also says
whether the frame traces of the game's state are the same."""
import glob
import os
import struct
import sys
import zlib


def read(path):
    with open(path, "rb") as f:
        assert f.readline() == b"P6\n"
        w, h = map(int, f.readline().split())
        f.readline()
        return w, h, f.read()


def write(path, w, h, data):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    rows = b"".join(b"\0" + data[y * w * 3:(y + 1) * w * 3] for y in range(h))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(rows, 1)) + chunk(b"IEND", b""))


base, builds = sys.argv[1], sys.argv[2:]
name = os.path.basename(base)
first = builds[0]
bad = 0
for path in sorted(glob.glob(f"{glob.escape(base)}.{first}_*.ppm")):
    frame = path[-9:-4]
    w, h, a = read(path)
    write(path[:-4] + ".png", w, h, a)
    line = f"{name} {frame}: {len(set(a[i:i + 3] for i in range(0, len(a), 3 * 97)))} colours"
    for other in builds[1:]:
        try:
            _, _, b = read(f"{base}.{other}_{frame}.ppm")
        except OSError:
            line += f"; {other} missing"
            bad = 1
            continue
        write(f"{base}.{other}_{frame}.png", w, h, b)
        if a == b:
            line += f"; {other} identical"
            continue
        # only the rows that differ are gone through: Python is slow
        d = b"".join(bytes(w * 3) if p == q else bytes(abs(x - y) for x, y in zip(p, q))
                     for p, q in ((a[i:i + w * 3], b[i:i + w * 3]) for i in range(0, len(a), w * 3)))
        big = [max(t) for t in zip(d[::3], d[1::3], d[2::3])]
        n, far = sum(1 for x in big if x), sum(1 for x in big if x > 16)
        line += f"; {other} {n * 100 / len(big):.2f}% pixels differ, mean {sum(d) / len(d):.3f}, max {max(d)}, {far} by over 16"
        if far:
            write(f"{base}.diff-{other}_{frame}.png", w, h, bytes(min(255, x * 4) for x in d))
    print(line)
for path in glob.glob(f"{glob.escape(base)}.*_*.ppm"):
    os.remove(path)
traces = []
for n in builds:
    try:
        with open(f"{base}.{n}.trace") as f:
            traces.append(f.read())
    except OSError:
        traces.append(None)
for n, t in zip(builds[1:], traces[1:]):
    print(f"{name}: game state of {n} {'identical' if t and t == traces[0] else 'DIFFERENT'} "
          f"({len((traces[0] or '').splitlines())} lines)")
sys.exit(bad)
