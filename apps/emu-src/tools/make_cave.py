#!/usr/bin/env python3
"""Make the Cave Story game folders for the Caanoo's Cave Story player (cave.bin,
NXEngine): roms/cave/<game>/ with Doukutsu.exe and data/ in each.

  python3 -I tools/make_cave.py OUT [PSP_FOLDER]

OUT/roms/cave/Cave Story/      the original freeware game, from NXEngine's clone
                               (cores/nxengine/datafiles: Doukutsu.exe, data/)
OUT/roms/cave/Cave Story 4E/   with PSP_FOLDER (a PSP release of a data mod: its
                               data.csz): the original with the mod's files on top,
                               and a Doukutsu.exe with the mod's stage table

A PSP release's data.csz (2026-12-13, the user's "Cave Story 4E"): 4 bytes (the
unpacked size), then zlib. Unpacked: "Cave", 8 bytes, the file count, then
96 bytes a file (the name, 64; size and offset, 4 each; 24 more), then the
files. The freeware game's names (data/Stage/Pens1.tsc...), its stage table as
data/maps.dat (95 entries of 200 bytes, as in Doukutsu.exe at 0x937B0), and
PSP-only files (sounds as WAV, music, fonts) that NXEngine takes from
Doukutsu.exe instead: those are left out. Of the rest, a file the original has
replaces it under the original's name (the PSP names differ in case: Bk0.pbm,
bk0.pbm; the Caanoo's SD card doesn't care, Linux does), a new one (4E's e_Mimi
map, NpcSwede sheet) is added, and new credit pictures (data/Art/credit19.bmp)
go to endpic/, where NXEngine looks. Nothing of the game is changed beyond
that. The games stay on this machine and the player's card; never in the apps.
"""
import os
import shutil
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
NX = os.path.join(HERE, "..", "cores", "nxengine", "datafiles")
STAGES_AT, STAGES_LEN = 0x937B0, 95 * 200
PSP_ONLY = ("data/org/", "data/sfx/", "data/font/", "data/art/", "data/maps.dat",
            "data/stage/scriptsource/")


def copy_original(dest):
    if os.path.exists(dest):
        shutil.rmtree(dest)
    os.makedirs(dest)
    shutil.copy2(os.path.join(NX, "Doukutsu.exe"), dest)
    shutil.copytree(os.path.join(NX, "data"), os.path.join(dest, "data"))


def unpack_csz(path):
    d = open(path, "rb").read()
    size = struct.unpack("<I", d[:4])[0]
    raw = zlib.decompress(d[4:])
    if len(raw) != size or raw[:4] != b"Cave":
        sys.exit("make_cave: %s is not a data.csz this knows" % path)
    n = struct.unpack("<I", raw[12:16])[0]
    files = {}
    for i in range(n):
        e = raw[16 + i * 96:16 + (i + 1) * 96]
        name = e[:64].split(b"\0")[0].decode("latin1").replace("\\", "/")
        fsize, off = struct.unpack("<II", e[64:72])
        parts = name.split("/")
        if name.startswith("/") or ".." in parts or off + fsize > len(raw):
            sys.exit("make_cave: a bad entry in %s: %r" % (path, name))
        files[name] = raw[off:off + fsize]
    return files


def make_mod(dest, psp):
    files = unpack_csz(os.path.join(psp, "data.csz"))
    copy_original(dest)
    # the original's names, by lower case
    have = {}
    for root, _, names in os.walk(dest):
        for f in names:
            rel = os.path.relpath(os.path.join(root, f), dest).replace(os.sep, "/")
            have[rel.lower()] = rel
    replaced = added = credits = 0
    for name, data in sorted(files.items()):
        low = name.lower()
        if low.startswith("data/art/credit") and low.endswith(".bmp"):
            n = int(low[len("data/art/credit"):-4])
            if n > 18:                      # the original's 1-18 come from Doukutsu.exe
                os.makedirs(os.path.join(dest, "endpic"), exist_ok=True)
                open(os.path.join(dest, "endpic", "credit%02d.bmp" % n), "wb").write(data)
                credits += 1
            continue
        if low.startswith(PSP_ONLY) or low.endswith((".wav", ".org", ".ds_store")):
            continue
        rel = have.get(low)
        if rel:
            if open(os.path.join(dest, rel), "rb").read() != data:
                open(os.path.join(dest, rel), "wb").write(data)
                replaced += 1
        else:
            p = os.path.join(dest, name)
            os.makedirs(os.path.dirname(p), exist_ok=True)
            open(p, "wb").write(data)
            added += 1
    # the stage table: the mod's, in its own copy of Doukutsu.exe
    table = files.get("data/maps.dat")
    exe = os.path.join(dest, "Doukutsu.exe")
    e = bytearray(open(exe, "rb").read())
    if table is None or len(table) != STAGES_LEN or e[STAGES_AT:STAGES_AT + 32] != table[:32]:
        sys.exit("make_cave: no stage table this knows in %s" % psp)
    changed = sum(1 for i in range(95)
                  if e[STAGES_AT + i * 200:STAGES_AT + i * 200 + 200] != table[i * 200:i * 200 + 200])
    e[STAGES_AT:STAGES_AT + STAGES_LEN] = table
    open(exe, "wb").write(e)
    print("%s: %d files replaced, %d added, %d credit pictures, %d stages changed"
          % (os.path.basename(dest), replaced, added, credits, changed))


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out = os.path.join(sys.argv[1], "roms", "cave")
    os.makedirs(out, exist_ok=True)
    copy_original(os.path.join(out, "Cave Story"))
    print("Cave Story: the original")
    if len(sys.argv) > 2:
        make_mod(os.path.join(out, "Cave Story 4E"), sys.argv[2])


main()
