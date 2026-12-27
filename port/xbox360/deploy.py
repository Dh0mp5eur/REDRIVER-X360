#!/usr/bin/env python3
"""Copy the game to the console over FTP, then check sizes. After the Driver 2 port.

Usage: XBOX_HOST=<ip> XBOX_USER=<user> XBOX_PASS=<password> XBOX_DIR=<folder on the console>
       port/xbox360/deploy.py [new] [xex | packs | log]

nothing default.xex, the PC game's Data_Files: DRIVER_DATA, ../game/pc/Data_Files by default,
        and the other languages: DRIVER_PACKS, ../game/packs by default, if there are any
        (port/tools/language_pack.py). They are only read here.
xex     default.xex alone.
packs   default.xex and the other languages.
log     print default.log.
new     create XBOX_DIR if the console lacks it.

Only missing files and files of another size are sent, so a copy that was cut off goes on with the
same command; default.xex is always sent, last. The options, scores, saves and replays the game has
written on the console are left alone.
"""
import ftplib
import os
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
XEX = REPO / "build-xbox360" / "default.xex"
BLOCK = 256 * 1024
# What the game writes: sent once if it is among the data, never over the player's.
WRITTEN = ("config.dat", "saves/", "replaydata/user/")


def fail(message):
    sys.exit(str(message))


def folder_files(folder):
    return {p.relative_to(folder).as_posix(): p for p in folder.rglob("*") if p.is_file() and p.suffix != ".log"}


class Console:
    def __init__(self):
        needed = ("XBOX_HOST", "XBOX_USER", "XBOX_PASS", "XBOX_DIR")
        missing = [v for v in needed if not os.environ.get(v)]
        if missing:
            fail("set " + ", ".join(missing) + " (see the top of this script)")
        self.base = os.environ["XBOX_DIR"].rstrip("/")
        self.ftp = ftplib.FTP(os.environ["XBOX_HOST"], os.environ["XBOX_USER"], os.environ["XBOX_PASS"], timeout=60)

    def cwd(self, folder=""):
        """False when there is no such folder."""
        try:
            self.ftp.cwd(self.base + ("/" + folder if folder else ""))
            return True
        except ftplib.error_perm:
            return False

    def enter(self, folder):
        self.ftp.cwd("/")
        for part in (self.base + "/" + folder).split("/"):
            if not part:
                continue
            try:
                self.ftp.cwd(part)
            except ftplib.error_perm:
                self.ftp.mkd(part)
                self.ftp.cwd(part)

    def sizes(self, folders):
        """Of the files in these folders of the game's."""
        sizes = {}
        for d in folders:
            if not self.cwd(d):
                continue
            lines = []
            self.ftp.retrlines("LIST", lines.append)
            for line in lines:
                if not line.startswith("d"):
                    field = line.split(None, 8)
                    sizes[d + "/" + field[8] if d else field[8]] = int(field[4])
        return sizes

    def send(self, path, source):
        self.enter(os.path.dirname(path))
        total, sent, shown, start = source.stat().st_size, 0, 0, time.time()

        def progress(block):
            nonlocal sent, shown
            sent += len(block)
            if total > 50 << 20 and (sent - shown >= total / 20 or sent == total):
                shown = sent
                print(f"  {path}: {sent * 100 // total} %, {sent / (time.time() - start) / 1e6:.1f} MB/s", flush=True)

        with open(source, "rb") as f:
            self.ftp.storbinary("STOR " + os.path.basename(path), f, BLOCK, progress)


def main():
    args = sys.argv[1:]
    new = args[:1] == ["new"]
    if new:
        args = args[1:]
    if args == ["log"]:
        console = Console()
        if not console.cwd():
            fail(f"no {console.base} on the console: check XBOX_DIR")
        console.ftp.retrbinary("RETR default.log", sys.stdout.buffer.write)
        return 0
    if args not in ([], ["xex"], ["packs"]):
        fail(__doc__)
    local = {}
    if not args:
        local = folder_files(Path(os.environ.get("DRIVER_DATA", REPO.parent / "game" / "pc" / "Data_Files")))
        if not any(p.lower().startswith("levels/") for p in local):
            fail("no game data to send: set DRIVER_DATA")
    if args != ["xex"]:
        packs = Path(os.environ.get("DRIVER_PACKS", REPO.parent / "game" / "packs"))
        languages = folder_files(packs) if packs.is_dir() else {}
        if args and not languages:
            fail(f"no other language in {packs}: see port/tools/language_pack.py")
        local.update(languages)
    if not XEX.is_file():
        fail(f"no {XEX}: run port/xbox360/build.sh first")
    local["default.xex"] = XEX

    console = Console()
    if not new and not console.cwd():
        fail(f'no {console.base} on the console: check XBOX_DIR, or "deploy.py new" to create it')
    folders = sorted({os.path.dirname(p) for p in local})
    there = console.sizes(folders)

    def wrong(sizes):
        return [p for p, source in local.items() if sizes.get(p) != source.stat().st_size and
                not (p in sizes and p.lower().startswith(WRITTEN))]

    todo = sorted(set(wrong(there)) - {"default.xex"}) + ["default.xex"]
    size = sum(local[p].stat().st_size for p in todo)
    print(f"sending {len(todo)} of {len(local)} files, {size / 1e6:.0f} MB, to {console.base}", flush=True)
    start = time.time()
    for n, path in enumerate(todo, 1):
        console.send(path, local[path])
        if n % 100 == 0:
            print(f"  {n} files, {time.time() - start:.0f} s", flush=True)
    left = wrong(console.sizes(folders))
    print(f"sent in {time.time() - start:.0f} s; missing or wrong size: {len(left)} {left[:10]}")
    return 1 if left else 0


if __name__ == "__main__":
    sys.exit(main())
