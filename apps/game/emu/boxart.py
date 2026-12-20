#!/usr/bin/env python3
"""Box art for BENCO Emulators' grid game lists, put on the Caanoo's SD card
from a PC (2026-12-20). Python 3, nothing to install.

    python3 boxart.py                                 # the card it is on: every system's games
    python3 boxart.py /path/to/the/sd/card            # another card, or a copy of one
    python3 boxart.py --system snes --dry-run         # only say what it would do
    python3 boxart.py --redo                          # replace the tiles already there
BOXART.txt beside it says how on Windows, macOS and Linux. On Windows it can be
double-clicked: the window waits for Enter at the end.

It looks at roms/<system>/ on the card, works out which game each file is, gets
that game's box front from libretro-thumbnails (free box art on GitHub, PNGs 512
pixels wide, named by each game's No-Intro or Redump name), shrinks it to the
grid's 64x86 and writes art/<system>/<game>.box. The emulator reads only that
small file, so it never decodes a big PNG while you scroll.

Which game a file is, best first:
  1. its contents: the CRC32 of the ROM (a SNES copier header left out) against
     libretro-database's No-Intro lists; a GBA cartridge's game code (in its
     header, at 0xAC); a PlayStation disc's serial (SLUS-00603: from SYSTEM.CNF on
     the disc, read from .cue/.bin/.img/.iso/.m3u);
  2. its file name, matched to the box art's names (tags in brackets, case and
     punctuation ignored; USA first, then World, Europe, Japan);
  3. art/boxart_names.txt on the card, by hand, for the rest. One a line:
         gb/My odd name.gb = Tetris (World) (Rev 1)
     (the system, the file as it is in roms/, then the box art's name).
A report of what matched how, and what did not, is printed and kept in
art/boxart_report.txt. Downloads are cached in ~/.cache/benco-boxart/.

The tile format (photos.h in the emulator): "BTL1", width and height (16-bit
little-endian), flags, 3 zero bytes, then RGB565 pixels little-endian.
"""
import argparse
import difflib
import json
import os
import re
import struct
import sys
import urllib.error
import urllib.parse
import urllib.request
import zlib

TILE_W, TILE_H = 64, 86
DB = "https://raw.githubusercontent.com/libretro/libretro-database/master/metadat"
THUMBS = "https://raw.githubusercontent.com/libretro-thumbnails"
API = "https://api.github.com/repos/libretro-thumbnails"
AGENT = {"User-Agent": "benco-boxart/1"}

# our system id -> (extensions as the emulator's lists take them, [(DAT, thumbnail repo, extensions or None)])
SYSTEMS = {
    "gb": ("gb|gbc|dmg", [("no-intro/Nintendo - Game Boy Color", "Nintendo_-_Game_Boy_Color", "gbc"),
                          ("no-intro/Nintendo - Game Boy", "Nintendo_-_Game_Boy", None)]),
    "gba": ("gba|bin|agb|gbz|u1", [("no-intro/Nintendo - Game Boy Advance", "Nintendo_-_Game_Boy_Advance", None)]),
    "nes": ("fds|nes|unf|unif", [("no-intro/Nintendo - Family Computer Disk System", "Nintendo_-_Family_Computer_Disk_System", "fds"),
                                 ("no-intro/Nintendo - Nintendo Entertainment System", "Nintendo_-_Nintendo_Entertainment_System", None)]),
    "snes": ("smc|fig|sfc|gd3|gd7|dx2|bsx|swc", [("no-intro/Nintendo - Super Nintendo Entertainment System",
                                                 "Nintendo_-_Super_Nintendo_Entertainment_System", None)]),
    "md": ("md|gen|smd|bin", [("no-intro/Sega - Mega Drive - Genesis", "Sega_-_Mega_Drive_-_Genesis", None)]),
    "sms": ("sms|gg|sg", [("no-intro/Sega - Game Gear", "Sega_-_Game_Gear", "gg"),
                          ("no-intro/Sega - SG-1000", "Sega_-_SG-1000", "sg"),
                          ("no-intro/Sega - Master System - Mark III", "Sega_-_Master_System_-_Mark_III", None)]),
    "ps1": ("bin|cue|img|mdf|pbp|toc|cbn|m3u|chd|iso|exe", [("redump/Sony - PlayStation", "Sony_-_PlayStation", None)]),
    "doom": ("wad", [(None, "DOOM", None)]),
    "cave": ("/Doukutsu.exe", [(None, "Cave_Story", None)]),
}
REGIONS = ["USA", "World", "Europe", "Japan"]
# releases that are not the plain one: last choice for a picture
LESSER = re.compile(r"beta|proto|demo|sample|virtual console|switch online|classic mini|evercade|retro-bit|"
                    r"aftermarket|pirate|unl|hack|kiosk|collection|limited", re.I)


def cache_dir():
    d = os.path.join(os.path.expanduser("~"), ".cache", "benco-boxart")
    os.makedirs(d, exist_ok=True)
    return d


def fetch(url, cache_name=None):
    """the URL's bytes (cached by name if given); None if it is not there"""
    if cache_name:
        p = os.path.join(cache_dir(), cache_name)
        if os.path.exists(p):
            return open(p, "rb").read()
    try:
        with urllib.request.urlopen(urllib.request.Request(url, headers=AGENT), timeout=60) as r:
            data = r.read()
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return None
        raise
    if cache_name:
        open(os.path.join(cache_dir(), cache_name), "wb").write(data)
    return data


# ---------------------------------------------------------------- the lists of games
def read_dat(dat):
    """a clrmamepro DAT: {crc: name}, {serial: name}"""
    raw = fetch(f"{DB}/{urllib.parse.quote(dat)}.dat", dat.replace("/", "_") + ".dat")
    by_crc, by_serial = {}, {}
    if not raw:
        return by_crc, by_serial
    for block in re.findall(r"game \((.*?)\n\)", raw.decode("utf-8", "replace"), re.S):
        m = re.search(r'name "([^"]*)"', block)
        if not m:
            continue
        name = m.group(1)
        for crc in re.findall(r"\bcrc ([0-9A-Fa-f]{8})", block):
            by_crc.setdefault(crc.upper(), name)
        for ser in re.findall(r'serial "([^"]*)"', block):
            for one in re.split(r"[ ,]+", ser):
                if one:
                    by_serial.setdefault(one.upper(), name)
    return by_crc, by_serial


def boxart_names(repo):
    """the box art pictures in a repository (their names without .png), from GitHub's tree listing"""
    cached = os.path.join(cache_dir(), repo + ".boxarts.json")
    if os.path.exists(cached):
        return json.load(open(cached))
    top = json.loads(fetch(f"{API}/{repo}/git/trees/master"))
    sha = next((e["sha"] for e in top.get("tree", []) if e["path"] == "Named_Boxarts"), None)
    names = []
    if sha:
        tree = json.loads(fetch(f"{API}/{repo}/git/trees/{sha}"))
        names = [e["path"][:-4] for e in tree.get("tree", []) if e["path"].lower().endswith(".png")]
    json.dump(names, open(cached, "w"))
    return names


def thumb_name(name):
    """libretro-thumbnails' file name for a game: these characters become _"""
    return re.sub(r'[&*/:`<>?\\|"]', "_", name)


# ---------------------------------------------------------------- who a file is
def crc_of(path, system):
    data = open(path, "rb").read()
    if system == "snes" and len(data) % 1024 == 512:   # a copier's header
        data = data[512:]
    return f"{zlib.crc32(data) & 0xffffffff:08X}", data


def gba_code(data):
    code = data[0xAC:0xB0]
    return code.decode("ascii") if len(code) == 4 and all(48 <= c < 91 for c in code) else None


def iso_reader(path):
    """a function reading 2048-byte sectors of a CD image (raw 2352-byte sectors or plain ISO)"""
    f = open(path, "rb")
    head = f.read(16)
    raw = head[:12] == b"\x00" + b"\xff" * 10 + b"\x00"
    mode = head[15] if raw else 0

    def sector(n):
        if raw:
            f.seek(n * 2352 + (24 if mode == 2 else 16))
        else:
            f.seek(n * 2048)
        return f.read(2048)
    return sector


def ps1_serial(path):
    """SLUS-00603 from the disc's SYSTEM.CNF (BOOT = cdrom:\\SLUS_006.03;1)"""
    low = path.lower()
    try:
        if low.endswith(".m3u"):
            first = next(l.strip() for l in open(path, errors="replace") if l.strip() and not l.startswith("#"))
            return ps1_serial(os.path.join(os.path.dirname(path), first))
        if low.endswith(".cue"):
            m = re.search(r'FILE\s+"?([^"\n]+?)"?\s+BINARY', open(path, errors="replace").read(), re.I)
            return ps1_serial(os.path.join(os.path.dirname(path), m.group(1))) if m else None
        if not low.endswith((".bin", ".img", ".iso", ".mdf")):
            return None
        sector = iso_reader(path)
        pvd = sector(16)
        if pvd[1:6] != b"CD001":
            return None
        root = pvd[156:190]
        lba, size = struct.unpack("<I", root[2:6])[0], struct.unpack("<I", root[10:14])[0]
        d = b"".join(sector(lba + i) for i in range((size + 2047) // 2048))
        at = 0
        while at < len(d):
            n = d[at]
            if n == 0:
                at = (at // 2048 + 1) * 2048
                continue
            name = d[at + 33:at + 33 + d[at + 32]].decode("ascii", "replace").split(";")[0]
            if name.upper() == "SYSTEM.CNF":
                flba = struct.unpack("<I", d[at + 2:at + 6])[0]
                text = sector(flba).decode("ascii", "replace")
                m = re.search(r"BOOT\s*=\s*cdrom:\\?([A-Z]{4})[_-]?(\d{3})\.?(\d{2})", text, re.I)
                return f"{m.group(1).upper()}-{m.group(2)}{m.group(3)}" if m else None
            at += n
    except (OSError, StopIteration, struct.error, IndexError):
        return None
    return None


def norm(s):
    s = re.sub(r"\([^)]*\)|\[[^\]]*\]", " ", s.lower())
    s = re.sub(r",\s*the\b", " ", s)
    s = re.sub(r"^the\s+", "", s.strip())
    return re.sub(r"[^a-z0-9]+", "", s)


def by_region(names):
    """the plain release first; then USA, World, Europe, Japan; then one in English; then the first revision"""
    def rank(n):
        tags = re.findall(r"\(([^)]*)\)", n)
        parts = [p.strip() for t in tags for p in t.split(",")]
        lesser = sum(1 for t in tags if LESSER.search(t))
        region = min([REGIONS.index(p) for p in parts if p in REGIONS] or [len(REGIONS)])
        langs = [p for p in parts if re.fullmatch(r"[A-Z][a-z]", p)]
        rev = sum(1 for t in tags if re.fullmatch(r"rev \w+", t, re.I))   # a revision: only after the region
        return lesser, region, bool(langs) and "En" not in langs, rev, len(tags), len(n)
    return sorted(names, key=rank)


def name_match(game, index):
    """the box art for a file name: same name once tags and punctuation are gone, else the closest (a guess)"""
    k = norm(game)
    if not k:
        return None, None
    if k in index:
        return by_region(index[k])[0], "name"
    close = difflib.get_close_matches(k, list(index), n=1, cutoff=0.88)
    if close:
        return by_region(index[close[0]])[0], "guess"
    return None, None


# ---------------------------------------------------------------- pictures
def png_read(data):
    """a PNG's pixels as rows of (r, g, b) over black; any color type, any depth, not interlaced"""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    at, idat, pal, trns = 8, b"", b"", b""
    while at < len(data):
        n, t = struct.unpack(">I4s", data[at:at + 8])
        c = data[at + 8:at + 8 + n]
        if t == b"IHDR":
            w, h, dep, ct, _, _, il = struct.unpack(">IIBBBBB", c)
        elif t == b"PLTE":
            pal = c
        elif t == b"tRNS":
            trns = c
        elif t == b"IDAT":
            idat += c
        elif t == b"IEND":
            break
        at += 12 + n
    if il:
        raise ValueError("interlaced")
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ct]
    bpp = max(1, ch * dep // 8)
    stride = (w * ch * dep + 7) // 8
    raw = zlib.decompress(idat)
    rows, prev = [], bytearray(stride)
    for y in range(h):
        ft, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        if ft == 1:
            for i in range(bpp, stride):
                line[i] = (line[i] + line[i - bpp]) & 255
        elif ft == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 255
        elif ft == 3:
            for i in range(stride):
                line[i] = (line[i] + ((line[i - bpp] if i >= bpp else 0) + prev[i]) // 2) & 255
        elif ft == 4:
            for i in range(stride):
                a = line[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        out = []
        for x in range(w):
            if dep < 8:
                bit = x * dep
                v = line[bit >> 3] >> (8 - dep - (bit & 7)) & ((1 << dep) - 1)
                if ct == 3:
                    r, g, b = pal[v * 3:v * 3 + 3]
                    a = trns[v] if v < len(trns) else 255
                else:
                    r = g = b = v * 255 // ((1 << dep) - 1)
                    a = 255
            else:
                s = [line[(x * ch + k) * (dep // 8)] for k in range(ch)]   # 16-bit: the high byte
                if ct == 3:
                    r, g, b = pal[s[0] * 3:s[0] * 3 + 3]
                    a = trns[s[0]] if s[0] < len(trns) else 255
                elif ch <= 2:
                    r = g = b = s[0]
                    a = s[1] if ch == 2 else 255
                else:
                    r, g, b = s[:3]
                    a = s[3] if ch == 4 else 255
            out.append((r * a // 255, g * a // 255, b * a // 255))
        rows.append(out)
    return w, h, rows


def fit(w, h, bw, bh):
    if w * bh > h * bw:
        return bw, max(1, (h * bw + w // 2) // w)
    return max(1, (w * bh + h // 2) // h), bh


def shrink(w, h, rows, dw, dh):
    """each output pixel the average of its box of input pixels (the emulator's pic_scale)"""
    out = []
    for y in range(dh):
        y0, y1 = y * h // dh, max((y + 1) * h // dh, y * h // dh + 1)
        line = []
        for x in range(dw):
            x0, x1 = x * w // dw, max((x + 1) * w // dw, x * w // dw + 1)
            k = (x1 - x0) * (y1 - y0)
            r = g = b = 0
            for j in range(y0, y1):
                for p in rows[j][x0:x1]:
                    r += p[0]; g += p[1]; b += p[2]
            line.append(((r + k // 2) // k, (g + k // 2) // k, (b + k // 2) // k))
        out.append(line)
    return out


def tile_bytes(png):
    w, h, rows = png_read(png)
    tw, th = fit(w, h, TILE_W, TILE_H)
    small = shrink(w, h, rows, tw, th)
    px = b"".join(struct.pack("<H", (r & 0xf8) << 8 | (g & 0xfc) << 3 | b >> 3) for line in small for r, g, b in line)
    return b"BTL1" + struct.pack("<HHB3x", tw, th, 0) + px


# ---------------------------------------------------------------- the card
def games_on(card, system):
    exts = SYSTEMS[system][0]
    d = os.path.join(card, "roms", system)
    if not os.path.isdir(d):
        return []
    out = []
    for name in sorted(os.listdir(d), key=str.lower):
        p = os.path.join(d, name)
        if name.startswith("."):
            continue
        if exts.startswith("/"):                # a folder game (Cave Story)
            if os.path.isfile(os.path.join(p, exts[1:])):
                out.append((name, p, name))
            continue
        base, dot, ext = name.rpartition(".")
        if not dot or ext.lower() not in exts.split("|") or os.path.isdir(p):
            continue
        if ext.lower() == "bin" and ("(Track " in name or os.path.exists(os.path.join(d, base + ".cue"))):
            continue                            # the emulator's list leaves these out too
        out.append((name, p, base))
    return out


def by_hand(card):
    p = os.path.join(card, "art", "boxart_names.txt")
    m = {}
    if os.path.exists(p):
        for line in open(p, encoding="utf-8", errors="replace"):
            if "=" in line and not line.lstrip().startswith("#"):
                k, v = line.split("=", 1)
                m[k.strip()] = v.strip()
    return m


def main():
    ap = argparse.ArgumentParser(description="Box art tiles for BENCO Emulators' grid game lists.")
    ap.add_argument("card", nargs="?", help="the SD card's top folder (where roms/ is); "
                    "left out: the card this script is on (it lives in game/emu/)")
    ap.add_argument("--system", action="append", choices=sorted(SYSTEMS), help="only these systems")
    ap.add_argument("--redo", action="store_true", help="replace tiles that are already there")
    ap.add_argument("--dry-run", action="store_true", help="write nothing on the card; only report")
    a = ap.parse_args()
    card = a.card
    if not card:                                # game/emu/boxart.py -> the card's top folder
        card = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
        if not os.path.isdir(os.path.join(card, "roms")):
            sys.exit(f"{card} has no roms/ folder. Run this script from the SD card (game/emu/boxart.py), "
                     "or give the card's top folder after its name.")
    if not os.path.isdir(os.path.join(card, "roms")):
        sys.exit(f"{card}: no roms/ folder there; give the SD card's top folder")
    print(f"the card: {card}")
    hand = by_hand(card)
    report, counts = [], {"written": 0, "there": 0, "missed": 0}
    for system in a.system or sorted(SYSTEMS):
        games = games_on(card, system)
        if not games:
            continue
        print(f"== {system}: {len(games)} games")
        report.append(f"== {system}")
        sources = SYSTEMS[system][1]
        lists = {}                              # repo -> (crc, serial, boxart names, their index)
        for dat, repo, _ in sources:
            crc, ser = read_dat(dat) if dat else ({}, {})
            names = boxart_names(repo)
            index = {}
            for n in names:
                index.setdefault(norm(n), []).append(n)
            lists[repo] = (crc, ser, set(names), index)
        for fname, path, game in games:
            out = os.path.join(card, "art", system, game + ".box")
            if os.path.exists(out) and not a.redo:
                counts["there"] += 1
                report.append(f"   there  {fname}")
                continue
            ext = fname.rpartition(".")[2].lower()
            order = [s for s in sources if s[2] and ext in s[2].split("|")] + [s for s in sources if not s[2]]
            found = how = repo = None
            key = f"{system}/{fname}"
            if key in hand:
                found, how = hand[key], "by hand"
                repo = next((r for _, r, _ in order if thumb_name(found) in lists[r][2]), order[0][1])
            if not found and system == "ps1":
                ser = ps1_serial(path)
                for _, r, _ in order:
                    if ser and ser in lists[r][1]:
                        found, how, repo = lists[r][1][ser], f"disc serial {ser}", r
                        break
            if not found and system not in ("ps1", "doom", "cave") and os.path.getsize(path) <= 64 << 20:
                crc, data = crc_of(path, system)
                for _, r, _ in order:
                    if crc in lists[r][0]:
                        found, how, repo = lists[r][0][crc], f"CRC {crc}", r
                        break
                    code = gba_code(data) if system == "gba" else None
                    if code and code in lists[r][1]:
                        found, how, repo = lists[r][1][code], f"game code {code}", r
                        break
            if found and thumb_name(found) not in lists[repo][2]:   # known, but its picture is named otherwise
                alt, _ = name_match(found, lists[repo][3])
                how += f"; its picture as {alt}" if alt else "; no picture of it"
                found = alt
            if not found:
                for _, r, _ in order:
                    found, h = name_match(game, lists[r][3])
                    if found:
                        how, repo = f"file name ({h})", r
                        break
            if not found:
                counts["missed"] += 1
                report.append(f"   MISSED {fname}")
                print(f"   missed  {fname}")
                continue
            line = f"{fname}  ->  {found}  [{how}]"
            if a.dry_run:
                report.append(f"   would  {line}")
                print(f"   would   {line}")
                continue
            png = fetch(f"{THUMBS}/{repo}/master/Named_Boxarts/{urllib.parse.quote(thumb_name(found))}.png")
            for _ in range(3):              # a git symlink comes back as its target's name: follow it
                if not png or png[:8] == b"\x89PNG\r\n\x1a\n" or len(png) > 400 or b"\n" in png.strip():
                    break
                target = png.decode("utf-8", "replace").strip()
                url = urllib.parse.urljoin(f"{THUMBS}/{repo}/master/Named_Boxarts/x",
                                           "/".join(urllib.parse.quote(p) for p in target.split("/")))
                png = fetch(url)
            if png and png[:3] == b"\xff\xd8\xff":
                counts["missed"] += 1
                report.append(f"   MISSED {line} (the picture is a JPEG: convert it to PNG by hand)")
                print(f"   missed  {line} (a JPEG)")
                continue
            if not png:
                counts["missed"] += 1
                report.append(f"   MISSED {line} (download failed)")
                print(f"   missed  {line} (download failed)")
                continue
            try:
                t = tile_bytes(png)
            except (ValueError, KeyError, zlib.error) as e:
                counts["missed"] += 1
                report.append(f"   MISSED {line} (picture: {e})")
                continue
            os.makedirs(os.path.dirname(out), exist_ok=True)
            open(out + ".new", "wb").write(t)
            os.replace(out + ".new", out)
            counts["written"] += 1
            report.append(f"   wrote  {line}")
            print(f"   wrote   {line}")
    summary = f"{counts['written']} written, {counts['there']} already there, {counts['missed']} missed"
    print(summary)
    report.append(summary)
    if not a.dry_run:
        os.makedirs(os.path.join(card, "art"), exist_ok=True)
        open(os.path.join(card, "art", "boxart_report.txt"), "w", encoding="utf-8").write("\n".join(report) + "\n")
        print("report: " + os.path.join(card, "art", "boxart_report.txt"))
    if counts["missed"]:
        print("Missed ones can be named by hand in art/boxart_names.txt (see the top of this script).")


def run():
    try:                                    # names a console can't show: a ? rather than a crash
        sys.stdout.reconfigure(errors="replace")
    except (AttributeError, ValueError):
        pass
    try:
        main()
    except SystemExit as e:                 # its message before the window waits
        if isinstance(e.code, str):
            print(e.code)
        raise SystemExit(1 if e.code else 0)
    except KeyboardInterrupt:
        print("\nstopped (what was written stays; run it again to go on)")
    except urllib.error.URLError as e:
        why = str(getattr(e, "reason", e))
        if "CERTIFICATE_VERIFY_FAILED" in why:
            print("Python can't check the website's certificate. On a Mac with Python from python.org:\n"
                  "open Applications, Python 3.x, and double-click Install Certificates.command, then try again.")
        else:
            print(f"can't reach the internet ({why}): check the connection and try again.")
    finally:
        # double-clicked on Windows: keep the window open to read what happened
        if os.name == "nt" and len(sys.argv) == 1:
            try:
                input("\nPress Enter to close this window.")
            except EOFError:
                pass


if __name__ == "__main__":
    run()
