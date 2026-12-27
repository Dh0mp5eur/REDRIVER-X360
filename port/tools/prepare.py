#!/usr/bin/env python3
"""Make the game's files from your own Driver (PC) disc: one command.

Usage: python3 -I port/tools/prepare.py IMAGE OUT
IMAGE   an image of the disc: .iso, a raw .bin, or the .cue of a .bin. The language is the disc's.
OUT     a new folder: what to copy beside default.xex.

The music is made of the disc's audio tracks: an .iso does not hold them, and the game is then silent but for its effects.
The image is only read. Tried with the English (.iso) and French (.bin) discs.
"""
import array
import hashlib
import re
import struct
import sys
import wave
import zlib
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))  # -I leaves it out
from language_pack import listed, tree  # noqa: E402

RAW = 2352
SYNC = b"\0" + b"\xff" * 10 + b"\0"
TRACKS = range(2, 11)  # the music the game plays
WINDOWS = (".exe", ".ico")  # the PC programs the setup installs too


class Failure(Exception):
    pass


class Disc:
    """The data track of an image, raw (2352-byte sectors) or not (2048)."""

    def __init__(self, path):
        self.file = open(path, "rb")
        self.raw = self.file.read(12) == SYNC

    def sector(self, lba):
        if not self.raw:
            self.file.seek(lba * 2048)
            return self.file.read(2048)
        self.file.seek(lba * RAW)
        s = self.file.read(RAW)
        start = 24 if len(s) == RAW and s[15] == 2 else 16
        return s[start:start + 2048]

    def chunks(self, lba, size):
        while size:
            s = self.sector(lba)[:size]
            if not s:
                raise Failure("the image is cut short")
            yield s
            lba, size = lba + 1, size - len(s)

    def read(self, lba, size):
        return b"".join(self.chunks(lba, size))

    def files(self):
        """{upper-case path: (sector, size)} of the ISO 9660 tree, and the volume's size in sectors."""
        root, joliet, length = None, False, 0
        for n in range(16, 32):
            d = self.sector(n)
            if d[1:6] != b"CD001" or d[0] == 255:
                break
            if d[0] == 1 and root is None:
                root, length = d[156:190], struct.unpack_from("<I", d, 80)[0]
            if d[0] == 2 and d[88:90] == b"%/":
                root, joliet = d[156:190], True
        if root is None:
            raise Failure("not an image of a CD")
        found = {}
        stack = [(*self.extent(root), "")]
        while stack:
            lba, size, prefix = stack.pop()
            d = self.read(lba, size)
            pos = 0
            while pos < len(d):
                if not d[pos]:  # records never cross a sector
                    pos = (pos // 2048 + 1) * 2048
                    continue
                rec = d[pos:pos + d[pos]]
                pos += d[pos]
                name = rec[33:33 + rec[32]]
                if name in (b"\0", b"\1"):
                    continue
                name = name.decode("utf-16-be" if joliet else "latin-1").split(";")[0]
                if rec[25] & 2:
                    stack.append((*self.extent(rec), prefix + name + "/"))
                else:
                    found[(prefix + name).upper()] = self.extent(rec)
        return found, length

    @staticmethod
    def extent(record):
        return struct.unpack_from("<I", record, 2)[0], struct.unpack_from("<I", record, 10)[0]


def safe(out, name):
    parts = name.replace("\\", "/").split("/")
    parts = [p for p in parts if p]
    if any(p in (".", "..") or ":" in p for p in parts):
        raise Failure(f"unexpected file name {name!r}")
    return out.joinpath(*parts)


def install(disc, files, out):
    """The files of DATA1.CAB (InstallShield 5), listed by DATA1.HDR: what the original setup installs."""
    header = disc.read(*files["DATA1.HDR"])
    signature, version, _, offset = struct.unpack_from("<4I", header)
    if signature != 0x28635349 or version >> 12 != 0x1005:
        raise Failure("DATA1.HDR is not an InstallShield 5 header")
    d = header[offset:]
    table, folders, count = (struct.unpack_from("<I", d, o)[0] for o in (0x0c, 0x1c, 0x28))
    offsets = struct.unpack_from(f"<{folders + count}I", d, table)

    def text(o):
        return d[table + o:d.index(b"\0", table + o)].decode("latin-1")

    names = [text(o) for o in offsets[:folders]]
    cab, cab_size = files["DATA1.CAB"]
    done = 0
    for o in offsets[folders:]:
        name, folder, flags, size, packed, start = struct.unpack_from("<IIHII20xI", d, table + o)
        digest = d[table + o + 42:table + o + 58]
        path = safe(out, names[folder] + "/" + text(name))
        if flags & 8 or path.suffix.lower() in WINDOWS:  # 8: an empty entry
            continue
        if flags != 4 or start + packed > cab_size:
            raise Failure(f"{path.name}: split, obfuscated or stored, which this tool does not read")
        # the file starts anywhere in a sector
        data = disc.read(cab + start // 2048, start % 2048 + packed)[start % 2048:]
        whole, pos = [], 0
        while pos < len(data):
            n = struct.unpack_from("<H", data, pos)[0]
            whole.append(zlib.decompressobj(-15).decompress(data[pos + 2:pos + 2 + n]))
            pos += 2 + n
        whole = b"".join(whole)
        if len(whole) != size or hashlib.md5(whole).digest() != digest:
            raise Failure(f"{path.name}: damaged, the image is bad")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(whole)
        done += 1
    print(f"{done} files of the game")


def movies(disc, files, out):
    names = sorted(n for n in files if n.startswith("FMVDATA/"))
    for n in names:
        path = safe(out, n)
        path.parent.mkdir(parents=True, exist_ok=True)
        with open(path, "wb") as f:
            for chunk in disc.chunks(*files[n]):
                f.write(chunk)
    print(f"{len(names)} movies")


def cue_tracks(cue):
    """{track: (.bin, first sector, end sector)} of the audio tracks, and the data track's .bin."""
    data, tracks, file = None, [], None
    for line in cue.read_text(errors="replace").splitlines():
        line = line.strip()
        if m := re.match(r'FILE\s+"?(.*?)"?\s+\w+$', line, re.I):
            file = cue.parent / m[1]
            if not file.is_file():
                raise Failure(f'{cue.name} refers to "{m[1]}", which is not beside it')
        elif m := re.match(r"TRACK\s+(\d+)\s+(\S+)", line, re.I):
            number, kind = int(m[1]), m[2].upper()
        elif m := re.match(r"INDEX\s+01\s+(\d+):(\d+):(\d+)", line, re.I):
            start = (int(m[1]) * 60 + int(m[2])) * 75 + int(m[3])
            if kind == "AUDIO":
                tracks.append((number, file, start))
            else:
                data = data or file
    if data is None:
        raise Failure(f"{cue.name}: no data track")
    found = {}
    for i, (number, file, start) in enumerate(tracks):
        after = tracks[i + 1] if i + 1 < len(tracks) else None
        end = after[2] if after and after[1] == file else file.stat().st_size // RAW
        found[number] = (file, start, end)
    return found, data


def silent_tracks(image, data_end):
    """Without a .cue: the audio follows the data track, and the tracks are parted by silences."""
    end = image.stat().st_size // RAW
    first = data_end + 151  # a two-second gap, and one sector of noise on the French disc
    if end <= first:
        return {}
    cuts, quiet = [], None
    with open(image, "rb") as f:
        f.seek(first * RAW)
        for n in range(first, end):
            a = array.array("h", f.read(RAW))
            if max(a) <= 8 and min(a) >= -8:
                quiet = n if quiet is None else quiet
                continue
            if quiet is not None and n - quiet >= 60 and quiet > first:
                cuts.append((quiet + n) // 2)
            quiet = None
    edges = [first, *cuts, end]
    return {i + 2: (image, a, b) for i, (a, b) in enumerate(zip(edges, edges[1:]))}


def music(tracks, out):
    if set(tracks) != set(TRACKS):
        print(f"no music: {len(tracks)} audio tracks found, {len(TRACKS)} expected (give the .bin or .cue of the disc)")
        return
    (out / "Music").mkdir()
    for n in TRACKS:
        file, start, end = tracks[n]
        with open(file, "rb") as f, wave.open(str(out / "Music" / f"Track{n:02}.wav"), "wb") as w:
            w.setnchannels(2)
            w.setsampwidth(2)
            w.setframerate(44100)
            f.seek(start * RAW)
            for at in range(start, end, 512):
                w.writeframes(f.read(min(512, end - at) * RAW))
    print(f"{len(TRACKS)} music tracks")


def rename_voices(out):
    """The French disc lists CUT_02B(I)_FRENCH.wav but holds CUT_2b(i)_FRENCH.wav."""
    files = tree(out)
    for listing, sound in list(listed(files)):
        key = sound.lower()
        near = re.sub(r"cut_0(\d)", r"cut_\1", key)
        if key not in files and near != key and near in files:
            path = files.pop(near)
            files[key] = path.rename(path.with_name(Path(sound).name))
            print(f"{path.name}: named {Path(sound).name}, as in {listing}")


def main(image, out):
    image, out = Path(image), Path(out)
    if not image.is_file():
        raise Failure(f"{image} does not exist")
    tracks = None
    if image.suffix.lower() == ".cue":
        tracks, image = cue_tracks(image)
    disc = Disc(image)
    files, length = disc.files()
    if "DATA1.CAB" not in files or "DATA1.HDR" not in files:
        raise Failure("not the disc of Driver for the PC")
    try:
        out.mkdir(parents=True)
    except FileExistsError:
        raise Failure(f"{out} exists: delete it or choose another folder")
    install(disc, files, out)
    movies(disc, files, out)
    rename_voices(out)
    if tracks is None:
        tracks = silent_tracks(image, length) if disc.raw else {}
    music(tracks, out)
    print(f"done: copy what is in {out} beside default.xex")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    try:
        main(*sys.argv[1:])
    except (Failure, OSError) as e:
        sys.exit(f"error: {e}")
