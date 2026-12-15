#!/usr/bin/env python3
"""Pixel-art sprites for DumpOS. Stdlib only: writes RGBA PNGs.

Usage: sprites.py OUTDIR
Writes chip.png, chip_happy.png, sd.png, sparkle.png at 1x; scaling is done
later with ImageMagick (-filter point) so the pixels stay crisp.
"""
import os
import struct
import sys
import zlib

PAL = {
    ".": (0, 0, 0, 0),
    "K": (0x2B, 0x1B, 0x17, 255),  # outline / pupils
    "O": (0xD9, 0x77, 0x57, 255),  # chip body (warm terracotta)
    "o": (0xB5, 0x58, 0x3A, 255),  # body shade
    "h": (0xF2, 0xA8, 0x8A, 255),  # body highlight
    "W": (0xFF, 0xFF, 0xFF, 255),  # eye white
    "c": (0xF0, 0x8C, 0x7C, 255),  # blush
    "S": (0xD0, 0xD0, 0xD8, 255),  # pin
    "s": (0x8C, 0x8C, 0x99, 255),  # pin shade
    "d": (0x00, 0x00, 0x00, 90),   # ground shadow
    "B": (0x34, 0x40, 0x5A, 255),  # sd card body
    "G": (0xE3, 0xB3, 0x41, 255),  # sd contacts
    "L": (0xED, 0xE7, 0xDA, 255),  # sd label
}

BLANK = "." * 22
EDGE = "....KKKKKKKKKKKKKK...."
LEGS = ".......KK....KK......."
FEET = "......KKK....KKK......"
SHADOW = ".....dddddddddddd....."

# Inside of the chip, x=5..16 (12 px), rows 3..18.
FACE_OPEN = [
    "hhhhooooOOOo",
    "hOOOOooOOOOo",
    "hOOOOOOOOOOo",
    "hOOOOOOOOOOo",
    "hOOOOOOOOOOo",
    "hOWWWOOWWWOo",  # eyes look right, toward the SD card
    "OOWKKOOWKKOo",
    "OOWKKOOWKKOo",
    "OOWWWOOWWWOo",
    "OcOOOOOOOOco",
    "OOOOKOOKOOOo",
    "OOOOOKKOOOOo",
    "OOOOOOOOOOOo",
    "OOOOOOOOOOOo",
    "OOOOOOOOOOOo",
    "oooooooooooo",
]
FACE_HAPPY = FACE_OPEN[:5] + [
    "hOOOOOOOOOOo",
    "OOOKOOOOKOOo",  # ^ ^
    "OOKOKOOKOKOo",
    "OOOOOOOOOOOo",
] + FACE_OPEN[9:]

PIN_TOP = {4, 8, 12, 16}
PIN_BOT = {5, 9, 13, 17}


def chip(face):
    rows = [BLANK, BLANK, EDGE]
    for i, inner in enumerate(face):
        y = 3 + i
        if y in PIN_TOP:
            pre, suf = ".SSS", "SSS."
        elif y in PIN_BOT:
            pre, suf = ".sss", "sss."
        else:
            pre, suf = "....", "...."
        rows.append(pre + "K" + inner + "K" + suf)
    rows += [EDGE, LEGS, LEGS, FEET, SHADOW, BLANK]
    return rows


SD = [
    "KKKKKKKK...",
    "KBGBGBGBK..",
    "KBGBGBGBBK.",
    "KBBBBBBBBBK",
    "KBLLLLLOLBK",
    "KBLLLLOLLBK",
    "KBLOLOLLLBK",
    "KBLLOLLLLBK",
    "KBLLLLLLLBK",
    "KBBBBBBBBBK",
    "KBBBBBBBBBK",
    "KBBBBBBBBBK",
    "KBBBBBBBBBK",
    "KKKKKKKKKKK",
]

SPARKLE = [
    "...h...",
    "...O...",
    ".O.O.O.",
    "hOOOOOh",
    ".O.O.O.",
    "...O...",
    "...h...",
]


def write_png(path, rows):
    w = len(rows[0])
    for r in rows:
        assert len(r) == w, (path, r, len(r), w)
    raw = b""
    for r in rows:
        raw += b"\x00" + b"".join(bytes(PAL[ch]) for ch in r)

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, len(rows), 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    write_png(os.path.join(out, "chip.png"), chip(FACE_OPEN))
    write_png(os.path.join(out, "chip_happy.png"), chip(FACE_HAPPY))
    write_png(os.path.join(out, "sd.png"), SD)
    write_png(os.path.join(out, "sparkle.png"), SPARKLE)


if __name__ == "__main__":
    main()
