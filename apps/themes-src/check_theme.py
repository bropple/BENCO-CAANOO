"""Check a BENCO Themes theme against the Caanoo's stock files.

  python3 check_theme.py THEME_DIR STOCK_DIR
  python3 check_theme.py THEME_DIR ROOTFS_TAR USERDATA_TAR

THEME_DIR has theme.ini and files/ (mirroring the real paths). STOCK_DIR is
the kit/stock folder the app exports (X on the Stock card); the two tars are a
full device backup (only the names, and the stock images being replaced, are
read). Needs only Python 3.6 or newer, nothing else, on any computer.

Prints one line per problem and exits 1 if any is an
ERROR, i.e. something the device would skip or that could break the menu:
  - a path the app won't touch (only usr/gp2x/... and mnt/ubifs/usr/gp2x/...,
    images, fonts and sounds), or with no stock file of that exact name
  - an image that isn't what its name says, or a PNG whose size differs from
    the stock one
  - a stock animated PNG replaced by a still one (the menu shows a black
    screen instead of itself)
WARN lines are worth a look but don't stop the build. A "RAM_KB n" line says
how much RAM the theme takes on the device while it is on.
"""
import configparser
import os
import struct
import sys
import tarfile

if len(sys.argv) not in (3, 4):
    sys.exit(__doc__)
theme = sys.argv[1]
files = os.path.join(theme, "files")
errors = warnings = 0


def err(msg):
    global errors
    errors += 1
    print(f"ERROR {msg}")


def warn(msg):
    global warnings
    warnings += 1
    print(f"WARN  {msg}")


def png_info(data):
    """(width, height, chunk list) of a PNG, or None if it isn't one."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        return None
    i, chunks = 8, []
    while i + 8 <= len(data):
        n, t = struct.unpack(">I4s", data[i:i + 8])
        chunks.append((t, data[i + 8:i + 8 + n]))
        i += 12 + n
    w, h = struct.unpack(">II", chunks[0][1][:8])
    return w, h, chunks


def anim(chunks):
    """Animation structure: acTL plus each fcTL without its sequence number."""
    out = []
    for t, d in chunks:
        if t == b"acTL":
            out.append(("acTL", d))
        elif t == b"fcTL":
            out.append(("fcTL", d[4:]))
    return out


# --- theme.ini ------------------------------------------------------------------
ini = configparser.ConfigParser(interpolation=None)
try:
    ini.read(os.path.join(theme, "theme.ini"), encoding="utf-8")
    name = ini.get("theme", "name")
except (configparser.Error, OSError) as e:
    err(f"theme.ini: needs a [theme] section with name= ({e.__class__.__name__})")
    name = None
if name and len(name) > 34:
    warn(f"theme.ini: name is {len(name)} characters; the card fits about 34")
if not os.path.isdir(files):
    err("no files/ folder")
    sys.exit(1)

# --- stock files ------------------------------------------------------------------
# stock_size: every stock file a theme may replace -> its size (None if unknown);
# stock_bytes(rel): the stock file's contents, or None if we don't have them.
wanted = []
for dirpath, _, names in os.walk(files):
    for n in names:
        wanted.append(os.path.relpath(os.path.join(dirpath, n), files).replace(os.sep, "/"))
SKIN = ("mnt/ubifs/usr/gp2x/main_bg.png", "mnt/ubifs/usr/gp2x/list.png")
stock_size, stock_data = {}, {}
if len(sys.argv) == 3:
    stock_dir = sys.argv[2]
    if not os.path.isdir(os.path.join(stock_dir, "usr", "gp2x")):
        sys.exit(f"{stock_dir}: not a stock folder (export one with X on the app's Stock card)")
    for dirpath, _, names in os.walk(stock_dir):
        for n in names:
            p = os.path.join(dirpath, n)
            stock_size[os.path.relpath(p, stock_dir).replace(os.sep, "/")] = os.path.getsize(p)
    stock_size.setdefault("usr/gp2x/HYUni_GPH_B.ttf", None)   # always there; not exported
    stock_bytes = lambda rel: open(os.path.join(stock_dir, *rel.split("/")), "rb").read() \
        if stock_size.get(rel) is not None else None
else:
    with tarfile.open(sys.argv[2]) as t:
        for m in t.getmembers():
            rel = m.name.lstrip("./")
            if m.isfile() and rel.startswith("usr/gp2x/"):
                stock_size[rel] = m.size
                if rel in wanted:
                    stock_data[rel] = t.extractfile(m).read()
    with tarfile.open(sys.argv[3]) as t:
        for m in t.getmembers():
            rel = "mnt/ubifs/" + m.name.lstrip("./")
            # Only the two skin images: the rest of the user data (Wi-Fi
            # profiles and settings) is never read.
            if rel in SKIN and m.isfile():
                stock_size[rel] = m.size
                stock_data[rel] = t.extractfile(m).read()
    stock_bytes = stock_data.get

# --- every theme file ---------------------------------------------------------------
EXT = (".png", ".bmp", ".jpg", ".gif", ".ttf", ".wav")
for rel in sorted(wanted):
    path = os.path.join(files, rel)
    parts = rel.split("/")
    if rel.startswith("usr/gp2x/"):
        if len(parts) > 4:
            err(f"{rel}: too deep (only usr/gp2x/<file> and usr/gp2x/<folder>/<file>)")
            continue
    elif rel.startswith("mnt/ubifs/usr/gp2x/"):
        if len(parts) > 5:
            err(f"{rel}: too deep")
            continue
    else:
        err(f"{rel}: outside usr/gp2x/ and mnt/ubifs/usr/gp2x/: the app won't use it")
        continue
    if not rel.lower().endswith(EXT):
        err(f"{rel}: not an image, font or sound: the app won't use it")
        continue
    if rel not in stock_size:
        low = {k.lower(): k for k in stock_size}
        hint = f" (stock has {low[rel.lower()]}: names must match exactly)" if rel.lower() in low else ""
        err(f"{rel}: no stock file by that name to replace{hint}")
        continue
    data = open(path, "rb").read()
    if not data:
        err(f"{rel}: empty")
        continue
    low = rel.lower()
    if low.endswith(".png"):
        orig_data = stock_bytes(rel)
        mine, orig = png_info(data), png_info(orig_data) if orig_data else None
        if mine is None:
            err(f"{rel}: not a PNG")
            continue
        if orig and mine[:2] != orig[:2]:
            err(f"{rel}: {mine[0]}x{mine[1]}, stock is {orig[0]}x{orig[1]}")
        if orig and anim(orig[2]):
            if not anim(mine[2]):
                err(f"{rel}: stock is an animated PNG, this one is still (black screen risk)")
            elif anim(mine[2]) != anim(orig[2]):
                warn(f"{rel}: animated, but frames/timing differ from stock")
    elif low.endswith(".ttf"):
        if data[:4] not in (b"\x00\x01\x00\x00", b"OTTO", b"true"):
            err(f"{rel}: not a TrueType/OpenType font")
        elif len(data) > 20 * 1024 * 1024:
            warn(f"{rel}: {len(data) // 1048576} MB is a lot of RAM on a Caanoo")
    elif low.endswith(".wav"):
        if data[:4] != b"RIFF":
            err(f"{rel}: not a WAV file")
    elif low.endswith(".bmp") and data[:2] != b"BM":
        err(f"{rel}: not a BMP")
    elif low.endswith(".jpg") and data[:2] != b"\xff\xd8":
        err(f"{rel}: not a JPEG")
    elif low.endswith(".gif") and data[:3] != b"GIF":
        err(f"{rel}: not a GIF")

# --- RAM it takes while on, the way lib/engine.sh copies it ---------------------------
# A folder under usr/gp2x/ without subfolders is copied whole (stock files
# included) with the theme's on top; any other file takes its own size.
# Everything stays in RAM until the theme is turned off or the Caanoo restarts.
sizes = {rel: os.path.getsize(os.path.join(files, rel)) for rel in wanted}
stock_dirs = {k.rsplit("/", 1)[0] for k in stock_size}
ram, merged = 0, set()
for rel in wanted:
    d = rel.rsplit("/", 1)[0]
    if d.startswith("usr/gp2x/") and not any(x.startswith(d + "/") for x in stock_dirs):
        merged.add(d)
    else:
        ram += sizes[rel]
for d in merged:
    for k, n in stock_size.items():
        if k.rsplit("/", 1)[0] == d:
            ram += sizes.get(k, n or 0)
print(f"RAM_KB {(ram + 1023) // 1024}")

print(f"{os.path.basename(os.path.normpath(theme))}: {len(wanted)} files, {errors} errors, {warnings} warnings")
sys.exit(1 if errors else 0)
