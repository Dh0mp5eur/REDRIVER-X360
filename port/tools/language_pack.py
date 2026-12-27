#!/usr/bin/env python3
"""Make a second language's folder for the game: OUT/FRE (or GER, SPA, ITA), after the Driver 2 port.

Usage: python3 -I port/tools/language_pack.py GAME OTHER OUT
GAME    the installed game's Data_Files; OTHER those of the other language, videos (FMVDATA) included.

Only the files that differ from GAME's are copied, unchanged, and listed in FILES.TXT. Put beside the game's files, the folder is
used when the console is in its language (port/common/language.c).
"""
import filecmp
import re
import shutil
import sys
from pathlib import Path

LANGUAGES = ("FRE", "GER", "SPA", "ITA")
# Not the game's: the original's setup program, a trail recorded by its authors, what players write.
SKIPPED = ("config.lang", "config.dat", "trail.dat", "debug.log", "saves/", "replaydata/user/")


def tree(folder):
    return {p.relative_to(folder).as_posix().lower(): p for p in Path(folder).rglob("*") if p.is_file()}


def listed(files):
    """The sounds named by the .DSS lists, as written there."""
    for name, path in files.items():
        if name.endswith(".dss"):
            for line in path.read_text("latin-1").splitlines():
                if line and line[0] not in "; \t":
                    yield name, line.split()[0].replace("\\", "/")


def main(game, other, out):
    ours, theirs = tree(game), tree(other)
    language = [n for n in LANGUAGES if "lang." + n.lower() in theirs]
    if len(language) != 1:
        sys.exit(f"no LANG file of {', '.join(LANGUAGES)} in {other}")
    if "lang." + language[0].lower() in ours:
        sys.exit("the game is already in this language")
    out = Path(out) / language[0]
    if out.exists():
        sys.exit(f"{out} exists: delete it first")

    pack = {n: p for n, p in theirs.items() if not n.startswith(SKIPPED) and
            not (n in ours and filecmp.cmp(p, ours[n], False))}
    names = {n: p.relative_to(other).as_posix() for n, p in pack.items()}
    # The French disc lists CUT_02B(I)_FRENCH.wav but holds CUT_2b(i)_FRENCH.wav.
    left = []
    for listing, sound in listed(theirs):
        key = sound.lower()
        if key in theirs or key in ours:
            continue
        near = re.sub(r"cut_0(\d)", r"cut_\1", key)
        if near in pack:
            names[near] = names[near].rpartition("/")[0] + "/" + Path(sound).name
            print(f"{pack[near].name}: named {Path(sound).name}, as in {listing}")
        else:
            left.append(sound)
    for n, p in sorted(pack.items()):
        to = out / names[n]
        to.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(p, to)
    listing = "".join(sorted(names[n].lower().replace("/", "\\") + "\n" for n in pack))
    (out / "FILES.TXT").write_text(listing, "latin-1", newline="\n")
    print(f"{out}: {len(pack)} files, {sum(p.stat().st_size for p in pack.values()) / 1e6:.0f} MB")
    if left:
        print("listed sounds that are nowhere:", *sorted(set(left)))


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
