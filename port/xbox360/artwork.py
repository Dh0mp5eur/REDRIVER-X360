"""Usage: artwork.py omni360|aurora|both. Driver's pictures for the console's dashboards.

XBOX_HOST, XBOX_USER, XBOX_PASS: the console's FTP server. Needs Pillow. OMNI360_DIR and AURORA_DIR give
the dashboards' folders when they are not found. ARTWORK_DIR: downloads and copies, ../artworks by default.
artwork.py preview: only make the pictures, in ARTWORK_DIR/preview, without a console.

They are downloaded from the LaunchBox Games Database (one from gamingpastime.com) and belong to their owners: the repository
holds only the links, never the pictures. Only files named after the game's title ID are written.
From the Driver 2 port (REDRIVER2, port/xbox360/artwork.py).
"""
import hashlib
import io
import math
import os
import posixpath
import re
import struct
import sys
import time
import urllib.error
import urllib.request
from concurrent.futures import ProcessPoolExecutor
from ftplib import FTP, all_errors, error_perm
from pathlib import Path

TITLE = "52443101"  # must be TITLE_ID in CMakeLists.txt; Driver 2 is 52443201
PAGE = "https://gamesdb.launchbox-app.com/games/details/20866-driver-you-are-the-wheelman"
SITE = "https://images.launchbox-app.com/"
SOURCES = {  # name: file on SITE or full address, sha256
    "wide": ("https://gamingpastime.com/wp-content/uploads/2022/05/driverf.jpg",  # Omni360's background
             "9622ac7c9a1dc2f1897c07cbad6392a93ba5b7a6f79de24b5385b076f3b82deb"),
    "front": ("e9996a26-b797-4636-9231-170cfd038d81.jpg",
              "f6ab70cc7c7c41d6f0eb5033204425c5bc12c159e35200f1bd811b8c861ab531"),
    "background": ("642a227f-81e6-46ad-b19e-a599eb7b17d9.jpg",
                   "ff11d48b71fa5ce1a8c76a58aabc051fb7d121f236ad2923c8afcc5e8840321c"),
    "logo": ("f43a05ca-e941-4d71-91d7-25b4adbf0dc9.png",
             "b1d1b5acf7725b2589b8f86f3679ef4e0d3d4092299d6fcac1c90e6055c95bd7"),
    "back": ("0fbe9c68-ec5d-4349-b126-d3d09b12c22f.jpg",
             "4031639b2a11a67d96bf8755015041b805d73005300930b11174e74775d3ee31"),
}
NEEDS = {"omni360": ("front", "wide", "logo"), "aurora": ("front", "background", "logo", "back")}
SCENE = (128, 72, 1152, 648)  # the background without its black bars and most of its blurred sides


class Failure(Exception):
    pass


# Download

def download(names, folder):
    """The pictures' files; those already in the folder are not downloaded again."""
    folder.mkdir(parents=True, exist_ok=True)
    files = {}
    for name in names:
        remote, digest = SOURCES[name]
        address = remote if "://" in remote else SITE + remote
        files[name] = path = folder / posixpath.basename(remote)
        if path.exists() and hashlib.sha256(path.read_bytes()).hexdigest() == digest:
            continue
        print(f"downloading {address}", flush=True)
        try:
            request = urllib.request.Request(address, headers={"User-Agent": "artwork.py"})
            with urllib.request.urlopen(request, timeout=60) as answer:
                data = answer.read()
        except urllib.error.HTTPError as e:
            raise Failure(f"This link does not work any more (the site answers {e.code}): {address}\n"
                          f"It is the \"{name}\" picture of SOURCES in artwork.py. The game's pictures: {PAGE}")
        except OSError as e:
            raise Failure(f"Cannot download {address}: {getattr(e, 'reason', e)}\n"
                          "Check the PC's Internet connection, then try again.")
        if hashlib.sha256(data).hexdigest() != digest:
            raise Failure(f"This link does not give the expected picture any more: {address}\n"
                          f"It is the \"{name}\" picture of SOURCES in artwork.py. The game's pictures: {PAGE}")
        path.write_bytes(data)
    return files


# Pictures. Pillow is only imported here.

def pillow():
    try:
        import PIL.Image
    except ImportError:
        raise Failure("The pictures need Pillow, which this Python lacks. Install it, then try again:\n"
                      "  sudo apt install python3-pil       (Debian, Ubuntu)\n"
                      "  python3 -m pip install Pillow      (elsewhere)")
    return PIL.Image


def smooth():
    return pillow().LANCZOS


def fit(image, w, h, x=.5, y=.5):
    """Fills w x h; x and y: which part is kept."""
    k = max(w / image.width, h / image.height)
    image = image.resize((max(w, round(image.width * k)), max(h, round(image.height * k))), smooth())
    left, top = round((image.width - w) * x), round((image.height - h) * y)
    return image.crop((left, top, left + w, top + h))


def widen(image, w):
    return image.resize((w, round(image.height * w / image.width)), smooth())


def trimmed(image):
    return image.crop(image.getchannel("A").getbbox())


def saved(image, kind, **options):
    out = io.BytesIO()
    image.save(out, kind, **options)
    return out.getvalue()


def opened(files):
    Image = pillow()
    art = {name: Image.open(path).convert("RGBA" if name == "logo" else "RGB") for name, path in files.items()}
    art["logo"].paste((0, 0, 0, 0), (1830, 1830, 1848, 1848))  # a speck below the letters
    art["logo"] = trimmed(art["logo"])
    return art


def screen(art):
    return art["background"].crop(SCENE).resize((1280, 720), smooth())


def outlined(logo, w):
    """The logo is black: a white edge keeps it readable on dark pictures."""
    from PIL import ImageFilter
    Image = pillow()
    edge = max(1, round(w / 120))
    black = widen(logo, w - 4 * edge).getchannel("A")
    alpha = Image.new("L", (w, black.height + 4 * edge))
    alpha.paste(black, (2 * edge, 2 * edge))
    image = Image.new("RGBA", alpha.size, (255, 255, 255, 0))
    image.putalpha(alpha.filter(ImageFilter.MaxFilter(2 * edge + 1)).filter(ImageFilter.GaussianBlur(edge / 3)))
    image.paste((0, 0, 0, 255), (0, 0), alpha)
    return image


def omni360_files(files):
    art = opened(files)
    return {
        f"CustomCovers/{TITLE}.jpg": saved(fit(art["front"], 418, 512), "JPEG", quality=95, subsampling=0),
        f"CustomArt/{TITLE}.bg.jpg": saved(art["wide"].resize((1280, 720), smooth()), "JPEG", quality=92, subsampling=0),
        f"CustomArt/{TITLE}.logo.png": saved(widen(art["logo"], 600), "PNG"),
    }


def band(w, h, stripes):
    """The band at the top of a cover, drawn here, with nobody's logo."""
    from PIL import ImageDraw, ImageFont
    image = pillow().new("RGB", (w * 4, h * 4), (250, 250, 250))
    draw = ImageDraw.Draw(image)
    if stripes:
        for left, color in ((.66, (214, 232, 170)), (.70, (150, 198, 60)), (.78, (112, 172, 36)), (.90, (78, 138, 26))):
            x = image.width * left
            draw.ellipse((x, -image.height * 4, x + image.height * 12, image.height * 5.5), fill=color)
    try:
        font = ImageFont.load_default(h * (2 if stripes else 1.9))
    except (TypeError, ImportError, OSError):  # an old Pillow, or one without FreeType: no text
        font = None
    if font:
        draw.text((h * .9, image.height / 2), "XBOX", (120, 176, 40), font, "lm")
        draw.text((h * .9 + draw.textlength("XBOX ", font), image.height / 2), "360", (130, 130, 130), font, "lm")
    return image.resize((w, h), smooth())


def full_cover(art):
    """900x600: back, spine, front."""
    from PIL import ImageEnhance
    Image = pillow()
    cover = Image.new("RGB", (900, 600), (12, 8, 8))
    cover.paste(ImageEnhance.Brightness(fit(art["background"], 429, 600)).enhance(.35), (0, 0))
    back = widen(art["back"], 429)
    cover.paste(back, (0, (600 - back.height) // 2))
    cover.paste(band(159, 43, False).rotate(-90, expand=True), (429, 0))
    title = Image.new("RGBA", art["logo"].size, (255, 255, 255, 0))
    title.putalpha(art["logo"].getchannel("A"))
    title = widen(title, 400).rotate(-math.degrees(math.atan(.265)), expand=True, resample=Image.BICUBIC)
    title = widen(trimmed(title), 190)
    title = title.resize((title.width, min(title.height, 36)), smooth()).rotate(-90, expand=True)
    cover.paste(title, (429 + (43 - title.width) // 2, 300), title)
    cover.paste(band(428, 69, True), (472, 0))
    cover.paste(fit(art["front"], 428, 531), (472, 69))
    return cover


def small_icon(art):
    return fit(art["front"], 64, 64, .5, .3)


def banner(art):
    image = art["background"].crop((320, 330, 1204, 530)).resize((420, 95), smooth())
    logo = outlined(art["logo"], 160)
    image.paste(logo, (252, (95 - logo.height) // 2), logo)
    return image


def aurora_files(files):
    art = opened(files)
    with ProcessPoolExecutor() as pool:
        return {f"GC{TITLE}.asset": asset({2: full_cover(art)}, pool),
                f"GL{TITLE}.asset": asset({0: small_icon(art), 1: banner(art)}, pool),
                f"BK{TITLE}.asset": asset({4: screen(art)}, pool)}


# Aurora's .asset: a 2048-byte header, big endian, then the textures, 4 KB aligned.
#   "RXEA", version 1, size of the textures, bit mask of the slots in use, number of screenshots
#   25 slots of 64 bytes: offset, size, 0, then a D3DTexture (Xenos fetch constant)
# Slots: 0 icon, 1 banner, 2 cover, 4 background, 5 and after screenshots.

def asset(images, pool):
    header, body = bytearray(2048), b""
    for slot, image in images.items():
        w, h = image.size
        pitch = (w + 127) // 128 * 128
        data = texture(image, pitch, pool)
        struct.pack_into(">16I", header, 20 + slot * 64, len(body), len(data), 0,
                         3, 1, 0, 0, 0, 0xffff0000, 0xffff0000,
                         pitch // 32 << 22 | 2, 1 << 6 | 20, (h - 1) << 13 | (w - 1),  # linear DXT5, 16-bit swapped
                         0xd10, 0, 0xa00)
        body += data
    struct.pack_into(">4s4I", header, 0, b"RXEA", 1, len(body), sum(1 << slot for slot in images), 0)
    return bytes(header) + body


def texture(image, pitch, pool):
    w, h = (image.width + 3) // 4 * 4, (image.height + 3) // 4 * 4
    padded = image.crop((0, 0, w, h))
    for y in range(image.height, h):
        padded.paste(image.crop((0, image.height - 1, image.width, image.height)), (0, y))
    data = padded.tobytes()
    rows = [data[y * w * 3:(y + 4) * w * 3] for y in range(0, h, 4)]
    out = bytearray(b"".join(row.ljust(pitch * 4, b"\0") for row in pool.map(dxt5_row, rows, chunksize=4)))
    out += bytes(-len(out) % (pitch * 4 * 32))
    out[0::2], out[1::2] = out[1::2], out[0::2]
    return bytes(out)


def dxt5_row(row):
    """Four lines of RGB pixels."""
    stride, out, known = len(row) // 4, [], {}
    for x in range(0, stride, 12):
        key = b"".join(row[y * stride + x:y * stride + x + 12] for y in range(4))
        if key not in known:
            known[key] = dxt5_block([tuple(key[i:i + 3]) for i in range(0, 48, 3)])
        out.append(known[key])
    return b"".join(out)


def to565(color):
    return tuple(max(0, min(top, round(c * top / 255))) for c, top in zip(color, (31, 63, 31)))


def nearest(pixels, a, b):
    a, b = ([c * 255 / top for c, top in zip(color, (31, 63, 31))] for color in (a, b))
    palette = a, b, [(2 * x + y) / 3 for x, y in zip(a, b)], [(x + 2 * y) / 3 for x, y in zip(a, b)]
    error, indices = 0, []
    for r, g, l in pixels:
        distances = [(r - c[0]) ** 2 + (g - c[1]) ** 2 + (l - c[2]) ** 2 for c in palette]
        best = min(distances)
        error += best
        indices.append(distances.index(best))
    return error, indices


def dxt5_block(pixels):
    """16 opaque pixels: the ends of their main axis, then refined by least squares."""
    mean = [sum(p[i] for p in pixels) / 16 for i in range(3)]
    offsets = [[c - m for c, m in zip(p, mean)] for p in pixels]
    spread = [[sum(d[i] * d[j] for d in offsets) for j in range(3)] for i in range(3)]
    axis = max(offsets, key=lambda d: sum(c * c for c in d))
    if sum(c * c for c in axis) < 1:
        axis = [1, 1, 1]
    for _ in range(6):
        turned = [sum(m * c for m, c in zip(line, axis)) for line in spread]
        length = math.hypot(*turned)
        if length < 1e-6:
            break
        axis = [c / length for c in turned]
    length = math.hypot(*axis)
    axis = [c / length for c in axis]
    along = [sum(c * v for c, v in zip(d, axis)) for d in offsets]
    a, b = (to565([m + t * v for m, v in zip(mean, axis)]) for t in (max(along), min(along)))
    weights, best = (1, 0, 2 / 3, 1 / 3), None
    for _ in range(4):
        error, indices = nearest(pixels, a, b)
        if best and error >= best[0]:
            break
        best = error, a, b, indices
        part = [weights[i] for i in indices]
        aa, bb, ab = sum(t * t for t in part), sum((1 - t) ** 2 for t in part), sum(t * (1 - t) for t in part)
        det = aa * bb - ab * ab
        if abs(det) < 1e-6:
            break
        ax = [sum(t * p[k] for t, p in zip(part, pixels)) for k in range(3)]
        bx = [sum((1 - t) * p[k] for t, p in zip(part, pixels)) for k in range(3)]
        a, b = (to565([(p * m - q * ab) / det for p, q in zip(u, v)]) for u, v, m in ((ax, bx, bb), (bx, ax, aa)))
    _, a, b, indices = best
    a, b = (c[0] << 11 | c[1] << 5 | c[2] for c in (a, b))
    if a < b:
        a, b, indices = b, a, [(1, 0, 3, 2)[i] for i in indices]
    if a == b:
        indices = [0] * 16
    return struct.pack("<BB6xHHI", 255, 255, a, b, sum(i << 2 * n for n, i in enumerate(indices)))


# Console

def listing(ftp, folder):
    """{name: is it a folder}, or None when there is no such folder."""
    try:
        ftp.cwd(folder)
    except error_perm:
        return None
    lines = []
    ftp.retrlines("LIST", lines.append)
    fields = [(line, line.split(None, 8)) for line in lines]
    return {f[8]: line.startswith("d") for line, f in fields if len(f) == 9 and f[8] not in (".", "..")}


def is_omni360(ftp, folder):
    names = {n.lower() for n in listing(ftp, folder) or {}}
    return "omni360.xex" in names or "default.xex" in names and "library.cache" in names


def is_aurora(ftp, folder):
    names = {n.lower() for n in listing(ftp, folder) or {}}
    return "data" in names and ("aurora.xex" in names or "aurora" in posixpath.basename(folder).lower()) \
        and listing(ftp, folder + "/Data/GameData") is not None


def find(ftp, name, variable, is_it):
    """The folder of a dashboard on the console."""
    given = os.environ.get(variable, "").rstrip("/")
    if given:
        if not is_it(ftp, given):
            raise Failure(f"{given} is not {name}'s folder: check {variable}.")
        return given
    if is_it(ftp, "/Game"):  # the folder of whatever runs, often listed again under its drive
        return "/Game"
    found = []
    for drive in listing(ftp, "/") or {}:
        if not re.match(r"hdd1|usb|memunit", drive, re.I):
            continue
        tops = [f"/{drive}/{n}" for n, folder in (listing(ftp, "/" + drive) or {}).items() if folder]
        inside = [f"{top}/{n}" for top in tops if posixpath.basename(top).lower() not in ("content", "cache")
                  for n, folder in (listing(ftp, top) or {}).items() if folder]
        found += [f for f in tops + inside if name.lower() in posixpath.basename(f).lower() and is_it(ftp, f)]
    if not found:
        raise Failure(f"{name} was not found on the console. If it is there, give its folder in {variable}.")
    if len(found) > 1:
        raise Failure(f"{name} is there more than once: {', '.join(found)}. Give the right one in {variable}.")
    return found[0]


def find_omni360(ftp):
    return [find(ftp, "Omni360", "OMNI360_DIR", is_omni360)]


def find_aurora(ftp):
    """The game's own folders: their number depends on the console."""
    data = find(ftp, "Aurora", "AURORA_DIR", is_aurora) + "/Data/GameData"
    games = [f"{data}/{n}" for n, folder in listing(ftp, data).items()
             if folder and re.fullmatch(TITLE + "_[0-9a-f]{8}", n, re.I)]
    if not games:
        raise Failure("Aurora has not detected the game yet. On the console: start Aurora, check that the folder that\n"
                      "holds Driver is in its settings (Content, Manage Paths), let it scan until the game shows up,\n"
                      "then try again.")
    return games


def fetch(ftp, path):
    folder, name = posixpath.split(path)
    here = listing(ftp, folder)
    if not here or name not in here:
        return None
    data = io.BytesIO()
    ftp.retrbinary("RETR " + name, data.write)
    return data.getvalue()


def send(ftp, files, backup):
    """Keeps every file that is about to be replaced, then sends and reads back."""
    old = {path: fetch(ftp, path) for path in files}
    changed = [path for path in files if old[path] != files[path]]
    kept = [path for path in changed if old[path] is not None]
    for path in kept:
        copy = backup / path.lstrip("/")
        copy.parent.mkdir(parents=True, exist_ok=True)
        copy.write_bytes(old[path])
    if kept:
        print(f"{len(kept)} pictures already there: copied to {backup}", flush=True)
    for path in changed:
        folder, name = posixpath.split(path)
        if listing(ftp, folder) is None:
            ftp.mkd(folder)
            ftp.cwd(folder)
        ftp.storbinary("STOR " + name, io.BytesIO(files[path]))
        if fetch(ftp, path) != files[path]:
            raise Failure(f"{path} is not right on the console: try again.")
        print(f"sent {path}", flush=True)
    if len(changed) < len(files):
        print(f"{len(files) - len(changed)} pictures were already right")


DASHBOARDS = {"omni360": (find_omni360, omni360_files), "aurora": (find_aurora, aurora_files)}


def main(which, connect, work):
    """connect: gives an FTP connection. work: the PC folder for downloads and copies."""
    pillow()
    folders, problems = {}, []
    ftp = connect()
    for name in DASHBOARDS if which == "both" else [which]:
        try:
            folders[name] = DASHBOARDS[name][0](ftp)
        except Failure as e:
            problems.append(f"{name}: nothing was sent. {e}")
    ftp.close()
    if folders:
        names = [n for n in SOURCES if any(n in NEEDS[d] for d in folders)]
        sources = download(names, work / "download")
        print("making the pictures", flush=True)
        files = {}
        for name in folders:
            made = DASHBOARDS[name][1]({n: sources[n] for n in NEEDS[name]})
            files.update({f"{folder}/{path}": data for folder in folders[name] for path, data in made.items()})
        ftp = connect()  # again: making them can outlast the console's patience
        send(ftp, files, work / "backup" / time.strftime("%Y%m%d-%H%M%S"))
        ftp.close()
        print("Restart the dashboard to see them.")
    if problems:
        raise Failure("\n".join(problems))
    return 0


def console():
    missing = [v for v in ("XBOX_HOST", "XBOX_USER", "XBOX_PASS") if not os.environ.get(v)]
    if missing:
        raise Failure(f"Set {', '.join(missing)} first.")
    ftp = FTP(os.environ["XBOX_HOST"], timeout=30)
    ftp.login(os.environ["XBOX_USER"], os.environ["XBOX_PASS"])
    return ftp


def preview(work):
    """What the dashboards will show, as ordinary pictures."""
    files = download(SOURCES, work / "download")
    art = opened(files)
    folder = work / "preview"
    folder.mkdir(parents=True, exist_ok=True)
    for path, data in omni360_files(files).items():
        (folder / ("omni360-" + posixpath.basename(path))).write_bytes(data)
    for name, image in (("cover", full_cover(art)), ("icon", small_icon(art)), ("banner", banner(art))):
        image.save(folder / f"aurora-{name}.png")
    print(f"made {folder}")
    return 0


def command(arguments):
    folder = Path(os.environ.get("ARTWORK_DIR", Path(__file__).resolve().parents[3] / "artworks"))
    try:
        if arguments == ["preview"]:
            return preview(folder)
        if len(arguments) != 1 or arguments[0] not in (*DASHBOARDS, "both"):
            return __doc__
        return main(arguments[0], console, folder)
    except (Failure, *all_errors) as e:
        return f"error: {e}"


if __name__ == "__main__":
    sys.exit(command(sys.argv[1:]))
