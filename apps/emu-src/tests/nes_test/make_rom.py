#!/usr/bin/env python3
"""Build test.nes: a tiny NES test program for the Caanoo emulator's tests.

Picture: the background is on, but every tile is blank, so the whole screen is
the backdrop color (palette entry $3F00), set each vertical blank from the
first controller:
  white ($30) with nothing held, or cyan ($2C) if the battery save held the
  marker when the program started; red ($16) while A is held, green ($2A) for
  B, blue ($12) for Start, yellow ($28) for Up (checked in that order, the
  first one wins).
Sound: square wave 1 plays a steady tone.
Battery save: NROM with the battery bit, 8 KB at $6000. The program writes
"BENC" there at start (after checking for it): the frontend saves it as
saves/nes/test.srm on quitting, and a second run starts cyan.

Hand-assembled (6502) by the little assembler below. NROM-128: 16 KB of
program at $C000 (mirrored at $8000), 8 KB of blank tiles."""
import struct, sys

code = bytearray()
labels, fixups = {}, []
ORG = 0xC000

def here(): return ORG + len(code)
def label(n): labels[n] = here()
def b(*xs): code.extend(xs)
def w(v): code.extend(struct.pack("<H", v & 0xFFFF))
def rel(op, n): b(op, 0); fixups.append(("rel", len(code) - 1, n))
def absref(op, n): b(op); fixups.append(("abs", len(code), n)); w(0)

def lda_i(v): b(0xA9, v)
def ldx_i(v): b(0xA2, v)
def sta(a): b(0x8D); w(a)
def lda(a): b(0xAD); w(a)

PAD, IDLE = 0x00, 0x01          # zero page: the buttons read, the idle color
WHITE, CYAN, RED, GREEN, BLUE, YELLOW = 0x30, 0x2C, 0x16, 0x2A, 0x12, 0x28

label("reset")
b(0x78, 0xD8)                   # sei, cld
ldx_i(0xFF); b(0x9A)            # txs
lda_i(0); sta(0x2000); sta(0x2001); sta(0x4010)
for n in ("vb1", "vb2"):        # two vertical blanks: the PPU is ready
    label(n); b(0x2C); w(0x2002); rel(0x10, n)     # bit $2002; bpl
# the battery save: cyan if it held "BENC" already, then (re)write it
lda_i(WHITE); b(0x85, IDLE)
for i, c in enumerate(b"BENC"):
    lda(0x6000 + i); b(0xC9, c); rel(0xD0, "nosave")   # cmp #c; bne
lda_i(CYAN); b(0x85, IDLE)
label("nosave")
for i, c in enumerate(b"BENC"):
    lda_i(c); sta(0x6000 + i)
# square 1: a steady tone (duty 50%, constant volume 15, period $0FD)
lda_i(0x01); sta(0x4015)
lda_i(0xBF); sta(0x4000)
lda_i(0x08); sta(0x4001)        # no sweep
lda_i(0xFD); sta(0x4002)
lda_i(0x00); sta(0x4003)
lda_i(0x80); sta(0x2000)        # NMI on
lda_i(0x0A); sta(0x2001)        # background on, left 8 pixels too
label("loop"); absref(0x4C, "loop")

label("nmi")
b(0x48)                         # pha
lda_i(1); sta(0x4016); lda_i(0); sta(0x4016)
ldx_i(8)
label("read")
lda(0x4016); b(0x4A); b(0x26, PAD)                 # lsr a; rol PAD: A ends in bit 7
b(0xCA); rel(0xD0, "read")                         # dex; bne
b(0xA6, IDLE)                   # ldx IDLE
for mask, color, n in ((0x80, RED, "a"), (0x40, GREEN, "b"), (0x10, BLUE, "st"), (0x08, YELLOW, "up")):
    b(0xA5, PAD); b(0x29, mask); rel(0xF0, "no" + n)                 # lda PAD; and; beq
    ldx_i(color); absref(0x4C, "set")
    label("no" + n)
label("set")
lda(0x2002)
lda_i(0x3F); sta(0x2006); lda_i(0x00); sta(0x2006)
b(0x8E); w(0x2007)              # stx $2007
lda_i(0); sta(0x2006); sta(0x2006); sta(0x2005); sta(0x2005)
lda_i(0x80); sta(0x2000)
b(0x68, 0x40)                   # pla, rti

for kind, at, n in fixups:
    t = labels[n]
    if kind == "rel":
        d = t - (ORG + at + 1)
        assert -128 <= d <= 127, n
        code[at] = d & 0xFF
    else:
        code[at:at + 2] = struct.pack("<H", t)

prg = bytearray(code) + bytes(0x4000 - len(code))
prg[0x3FFA:0x4000] = struct.pack("<HHH", labels["nmi"], labels["reset"], labels["nmi"])
# 16 KB, 8 KB tiles, battery, mapper 1 (MMC1, as Zelda II): QuickNES's mapper 0
# has no cartridge RAM (no NROM game has a battery); MMC1 has it on from power-up,
# and with one 16 KB bank both its halves are this one
header = b"NES\x1a" + bytes([1, 1, 0x12, 0]) + bytes(8)
open(sys.argv[1], "wb").write(header + prg + bytes(0x2000))
print(f"wrote {sys.argv[1]}: {len(code)} bytes of program")
