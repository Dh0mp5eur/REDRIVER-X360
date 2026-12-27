#!/usr/bin/env python3
"""Usage: games.py default.log. One table row per game of the console's log ([start] lines), to compare graphics
options: how well it held 50 pictures a second, and whether the processor or the graphics chip limits it.
Seconds spent paused are left out, and so is each game's first [render] line, which began before it."""
import re
import sys

SEEN, BAD = 30, 25	# pictures a second: below the first told, below the second it shows
NUMBERS = re.compile(r"\d+")


def numbers(line, *patterns):
    return [int(re.search(p, line).group(1)) for p in patterns]


games = []
for line in open(sys.argv[1], encoding="latin-1"):
    if "[start] ====" in line:
        games.append({"title": line.split("========")[1].strip(), "options": "", "game": [], "time": [], "scene": [],
                      "render": [], "changes": [], "gaps": 0, "first": True})
        continue
    if not games:
        continue
    g = games[-1]
    if "[start]" in line and not g["options"]:
        g["options"] = line.split("[start]")[1].strip()
    elif "[change]" in line:
        g["changes"].append(line.split("now:")[1].strip())
    elif re.search(r"\[game\] level \d", line):
        g["game"].append(numbers(line, r"(\d+) frames,", r"(\d+) ticks", r"ticks in (\d+) ms", r"longest frame (\d+)", r"(\d+) us idle"))
    elif "[time]" in line:
        g["time"].append(numbers(line, r"drawing (\d+)", r"map (\d+)", r"cars (\d+)", r"pedestrians (\d+)", r"mirror (\d+)",
                                 r"traffic (\d+)", r"physics (\d+)", r"work: (\d+)", r"work: \d+, (\d+)", r"work: \d+, \d+, (\d+)", r"paused: (\d+)"))
    elif "[sound] a minute" in line:
        g["gaps"] += numbers(line, r"minute: (\d+) gaps")[0]
    elif "[scene]" in line:
        g["scene"].append([int(n) for n in NUMBERS.findall(line)])
    elif "[render]" in line and "frames in" in line:
        if g["first"]:
            g["first"] = False
        else:
            g["render"].append(numbers(line, r"(\d+) frames in", r"(\d+) draws", r"(\d+) triangles", r"GPU busy (\d+)", r"at most (\d+), \d+ us waiting"))

for n, g in enumerate(games, 1):
    print(f"\n{n}. {g['title']}\n   {g['options']}")
    for c in g["changes"]:
        print(f"   changed to: {c}")
    rows = [(a, t) for a, t in zip(g["game"], g["time"]) if t[10] == 0 and a[0] and t[1]]	# no map drawn: loading
    if not rows:
        print("   no whole 5 seconds of play")
        continue
    frames, ticks, ms = (sum(a[i] for a, _ in rows) for i in range(3))
    mean = lambda f: sum(f(a, t) * a[0] for a, t in rows) / frames / 1000
    print(f"   {ms / 1000:.0f} s of play, {frames * 1000 / ms:.1f} pictures/s (slowest 5 s: {min(a[0] * 1000 / a[2] for a, _ in rows):.1f}), "
          f"{ticks - frames} lost; longest {max(a[3] for a, _ in rows) / 1000:.1f} ms; "
          f"over 16/18/20 ms: {sum(t[7] for _, t in rows)}/{sum(t[8] for _, t in rows)}/{sum(t[9] for _, t in rows)}")
    for a, t in rows:
        rate = a[0] * 1000 / a[2]
        if rate < SEEN:
            print(f"   {'TOO SLOW' if rate < BAD else 'slow'}: {rate:.1f} pictures/s for 5 s, map {t[1] / 1000:.1f} ms, mirror {t[4] / 1000:.1f}, cars {t[2] / 1000:.1f}, pedestrians {t[3] / 1000:.1f}")
    idle = mean(lambda a, t: a[4])
    print(f"   processor: {idle:.1f} ms free of 20 (least in 5 s: {min(a[4] for a, _ in rows) / 1000:.1f}); "
          + ", ".join(f"{name} {mean(lambda a, t: t[i]):.1f}" for i, name in enumerate(("drawing", "map", "cars", "pedestrians", "mirror", "traffic", "physics"))))
    if g["render"]:
        total = sum(r[0] for r in g["render"])
        draws, triangles, busy = (sum(r[i] * r[0] for r in g["render"]) / total for i in (1, 2, 3))
        most = max(r[3] for r in g["render"]) / 1000
        print(f"   graphics chip: busy {busy / 1000:.1f} ms (most in 5 s: {most:.1f}, one frame: {max(r[4] for r in g['render']) / 1000:.1f}); "
              f"{draws:.0f} draws, {triangles:.0f} triangles")
        work = 20 - min(a[4] for a, _ in rows) / 1000
        print(f"   nearest its limit: the {'processor' if work >= most else 'graphics chip'} ({max(work, most):.1f} of 20 ms in the worst 5 s)")
    print(f"   sound: {g['gaps']} gaps (told once a minute)")
    if g["scene"]:
        s = g["scene"]
        print(f"   cars {sum(x[0] for x in s) / len(s):.0f} (most {max(x[1] for x in s)}), pedestrians {sum(x[2] for x in s) / len(s):.0f} "
              f"({max(x[3] for x in s)}), lamps {sum(x[4] for x in s) / len(s):.0f} ({max(x[5] for x in s)}), smoke most {max(x[7] for x in s)}, debris most {max(x[9] for x in s)}")
