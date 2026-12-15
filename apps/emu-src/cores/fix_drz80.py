#!/usr/bin/env python3
"""Fix DrZ80's block input instructions (INI, IND, INIR, INDR) in a copy of
PicoDrive's cpu/DrZ80/drz80.S. build_picodrive.sh runs it on build/picodrive/src
after each rsync; the clone in cores/picodrive stays as cloned.

  python3 -I fix_drz80.py path/to/drz80.S

The bug (libretro/picodrive 1890c29 and its master, 2026-12-13): each handler
moves HL before it stores the byte read, so the byte lands at HL+1 (IND, INDR:
HL-1). A real Z80 stores at HL, then moves HL. Phantasy Star (Master System)
saves the tile map under each window with INI and writes it back when the
window closes: one byte off, tile numbers and attributes swap, and closing a
window leaves garbage (the user's find, 2026-12-13, a chest's YES/NO box in a
dungeon). The store also overwrote r1, which the flag code after it still used.

The fix follows PicoDrive's upstream (irixxxx/picodrive, which fixed it): flags
first, then the store at HL, then HL moves; INI and INIR take (C+1) in the H/C
flag sum, IND and INDR (C-1). Upstream's extra undocumented-flag work for INIR and
INDR (copyFlag35_PC, ed_io_r_fix: not in this copy) is left out; the flag register
is set as this copy's other handlers set it.
"""
import sys

def handler(name, label, hl_op, c_op, repeat):
    c_sign = "+" if c_op == "add" else "-"
    lines = [
        ";@%s" % name,
        "%s:" % label,
        "\topIN_C",
        "\tsub z80bc,z80bc,#1<<24",
        "\tand z80f,r0,#0x80",
        "\tmov z80f,z80f,lsr#(7-NFlag)\t\t\t\t\t;@NFlag set by bit 7",
        "\tmov r1,z80bc,lsl#8",
        "\t%s r1,r1,#0x01000000" % c_op,
        "\tadds r1,r1,r0,lsl#24",
        "\torrcs z80f,z80f,#(1<<CFlag)|(1<<HFlag)\t;@ CF & HF set if (HL) + ((C%s1) & 0xFF) > 0xFF" % c_sign,
        "\tand r2,r1,#0x07<<24\t\t\t;@ ((HL)+(C%s1))&7^B" % c_sign,
        "\tldr r1,[cpucontext,#tables]",
        "\teor r2,r2,z80bc",
        "\tldrb r2,[r1,r2,lsr #24]\t\t\t;@ PZS[((HL)+(C%s1))&7^B] & VF" % c_sign,
        "\tcopyFlag35 z80bc",
        "\tand r2,r2,#1<<VFlag",
        "\torr z80f,z80f,r2",
        "\tmovs r1,z80bc,asr#24\t\t\t;@ B",
        "\torrmi z80f,z80f,#1<<SFlag",
        "\torreq z80f,z80f,#1<<ZFlag",
    ]
    if repeat:
        lines += ["\tsubne z80pc,z80pc,#2", "\tsubne z80_icount,z80_icount,#5"]
    lines += [
        "\twritemem8HL\t\t\t\t;@ (HL) = the byte read, then HL moves (caanoo fix)",
        "\t%s z80hl,z80hl,#1<<16" % hl_op,
        "\tfetch 16",
    ]
    return "\n".join(lines) + "\n"

FIXED = [  # name, label, HL, C in the flag sum, repeats
    ("INI", "opcode_ED_A2", "add", "add", False),
    ("IND", "opcode_ED_AA", "sub", "sub", False),
    ("INIR", "opcode_ED_B2", "add", "add", True),
    ("INDR", "opcode_ED_BA", "sub", "sub", True),
]

path = sys.argv[1]
s = open(path).read()
if "(caanoo fix)" in s:
    sys.exit(0)                               # already fixed
for name, label, hl_op, c_op, repeat in FIXED:
    start = s.find(";@%s\n%s:\n" % (name, label))
    if start < 0:
        sys.exit("fix_drz80: %s (%s) not found as expected: is drz80.S a newer version?" % (name, label))
    end = s.find("\tfetch 16\n", start)
    old = s[start:end]
    # what the fix replaces: HL moved straight after the read, before the store
    if "opIN_C\n\t%s z80hl,z80hl,#1<<16\n" % hl_op not in old or old.count("writemem8HL") != 1:
        sys.exit("fix_drz80: %s isn't the code this fix expects" % name)
    s = s[:start] + handler(name, label, hl_op, c_op, repeat) + s[end + len("\tfetch 16\n"):]
open(path, "w").write(s)
print("fix_drz80: INI, IND, INIR, INDR store at HL before moving it")
