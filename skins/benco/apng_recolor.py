#!/usr/bin/env python3
"""Recolour an animated PNG (APNG) frame by frame, keeping its structure.

The Caanoo menu's big main-menu icons (imgmain/menu_*_loop.png) and a few
others are APNGs. ImageMagick reads only their first frame, and the menu
shows a black screen if those files lose their animation chunks. So:

  apng_recolor.py IN OUT RECOLOR_SH WORKDIR
      Split IN into standalone PNGs (one per frame), run RECOLOR_SH IN OUT on
      each, and put the new pixels back into IN's chunk layout: same IHDR,
      acTL, fcTL (frame sizes, offsets, delays, dispose/blend), same order.
      Only the image data changes, and sequence numbers are renumbered.

  apng_recolor.py --check STOCK THEME
      Exit 1 unless THEME has the same animation structure as STOCK
      (IHDR, acTL, every fcTL apart from its sequence number, chunk order).
      Non-animated pairs pass.
"""
import os
import struct
import subprocess
import sys
import zlib

SIG = b"\x89PNG\r\n\x1a\n"


def read_chunks(path):
    d = open(path, "rb").read()
    if d[:8] != SIG:
        sys.exit(f"{path}: not a PNG")
    i, out = 8, []
    while i < len(d):
        n, t = struct.unpack(">I4s", d[i:i + 8])
        out.append((t.decode("latin-1"), d[i + 8:i + 8 + n]))
        i += 12 + n
    return out


def chunk(t, data):
    tb = t.encode("latin-1")
    return struct.pack(">I", len(data)) + tb + data + struct.pack(">I", zlib.crc32(tb + data) & 0xFFFFFFFF)


def frames(chs):
    """[(fcTL data, [zlib pieces])] in order; frame 0 may use IDAT."""
    out, cur = [], None
    for t, d in chs:
        if t == "fcTL":
            cur = (d, [])
            out.append(cur)
        elif t == "IDAT" and cur is not None:
            cur[1].append(d)
        elif t == "fdAT":
            if cur is None:
                sys.exit("fdAT before any fcTL")
            cur[1].append(d[4:])
    return out


def shape(chs):
    """Structure to compare: chunk order with data runs collapsed, plus
    IHDR, acTL and every fcTL minus its sequence number."""
    seq, prev = [], None
    for t, d in chs:
        if t in ("IDAT", "fdAT") and t == prev:
            continue
        prev = t
        if t in ("IHDR", "acTL"):
            seq.append((t, d))
        elif t == "fcTL":
            seq.append((t, d[4:]))
        elif t in ("IDAT", "fdAT", "IEND"):
            seq.append((t, None))
    return seq


def check(stock, theme):
    s, t = read_chunks(stock), read_chunks(theme)
    if not any(c == "acTL" for c, _ in s):
        return 0
    if shape(s) != shape(t):
        print(f"APNG structure differs: {theme}")
        return 1
    return 0


def recolor(src, dst, recolor_sh, work):
    chs = read_chunks(src)
    ihdr = dict(chs)["IHDR"]
    w, h, depth, ctype, comp, filt, inter = struct.unpack(">IIBBBBB", ihdr)
    if (depth, ctype, inter) != (8, 6, 0):
        sys.exit(f"{src}: only 8-bit RGBA non-interlaced APNGs handled")
    os.makedirs(work, exist_ok=True)
    base = os.path.splitext(os.path.basename(src))[0]
    new_data = []
    for k, (fctl, pieces) in enumerate(frames(chs)):
        fw, fh = struct.unpack(">II", fctl[4:12])
        fin = os.path.join(work, f"{base}.f{k}.png")
        fout = os.path.join(work, f"{base}.f{k}.out.png")
        with open(fin, "wb") as f:
            f.write(SIG + chunk("IHDR", struct.pack(">IIBBBBB", fw, fh, 8, 6, 0, 0, 0))
                    + chunk("IDAT", b"".join(pieces)) + chunk("IEND", b""))
        subprocess.run(["bash", recolor_sh, fin, fout], check=True)
        oc = read_chunks(fout)
        if dict(oc)["IHDR"] != struct.pack(">IIBBBBB", fw, fh, 8, 6, 0, 0, 0):
            sys.exit(f"{fout}: recolour changed the frame format")
        new_data.append(b"".join(d for t, d in oc if t == "IDAT"))

    out, seq, k, prev = [SIG], 0, -1, None
    for t, d in chs:
        if t == "fcTL":
            k += 1
            out.append(chunk("fcTL", struct.pack(">I", seq) + d[4:]))
            seq += 1
        elif t in ("IDAT", "fdAT"):
            if prev in ("IDAT", "fdAT"):
                continue                      # whole frame written at its first piece
            if t == "IDAT" and k < 0:
                sys.exit(f"{src}: default image outside the animation not handled")
            if t == "IDAT":
                out.append(chunk("IDAT", new_data[k]))
            else:
                out.append(chunk("fdAT", struct.pack(">I", seq) + new_data[k]))
                seq += 1
        else:
            out.append(chunk(t, d))
        prev = t
    with open(dst, "wb") as f:
        f.write(b"".join(out))
    if check(src, dst):
        sys.exit(1)


if __name__ == "__main__":
    a = sys.argv[1:]
    if a and a[0] == "--check" and len(a) == 3:
        sys.exit(check(a[1], a[2]))
    if len(a) == 4:
        recolor(*a)
        sys.exit(0)
    sys.exit(__doc__)
