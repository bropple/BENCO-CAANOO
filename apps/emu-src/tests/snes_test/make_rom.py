#!/usr/bin/env python3
"""Build test.sfc: a tiny SNES test program for the Caanoo emulator's tests.

Picture (backdrop color only, set per line by HDMA channel 0 writing CGRAM 0):
  lines 0-111:   5-line stripes, red then green, alternating (5: rows Full
                 doubles, every 15th, then land on stripe edges: smoothing shows)
  lines 112-223: white; red while SNES A is held, green for B, blue for Start,
                 yellow for Up (checked in that order, the last one wins)
Color math is on for the backdrop, adding a fixed color of 0: the colors stay
the same, but every line goes through the renderer's color-math loop, where a
GCC 14 miscompile of the core's inline assembly once crashed Kirby's Avalanche
(cores/fix_snes_asm.py).
No sound program: the sound chip stays silent.

Hand-assembled (65816, 8-bit A, 16-bit X) by the little assembler below: no
SNES assembler is installed here. LoROM, 128 KB, header at $7FC0."""
import struct, sys

code = bytearray()
labels, fixups = {}, []
ORG = 0x8000

def here(): return ORG + len(code)
def label(n): labels[n] = here()
def b(*xs): code.extend(xs)
def w(v): code.extend(struct.pack("<H", v & 0xFFFF))
def rel(op, n): b(op, 0); fixups.append(("rel", len(code) - 1, n))
def absref(op, n): b(op); fixups.append(("abs", len(code), n)); w(0)

def lda_i(v): b(0xA9, v)
def lda(a): b(0xAD); w(a)
def sta(a): b(0x8D); w(a)
def stz(a): b(0x9C); w(a)
def and_i(v): b(0x29, v)

TABLE_RAM = 0x0200
stripes = [(5, 0x001F if i % 2 == 0 else 0x03E0) for i in range(22)] + [(2, 0x001F)]
groups = stripes + [(112, 0x7FFF)]
table = bytearray()
for n, c in groups:
    table += bytes([n, 0, 0, c & 0xFF, c >> 8])
table += b"\0"
COLOR_LO = TABLE_RAM + len(stripes) * 5 + 3         # the bottom group's color, in RAM
COLOR_HI = COLOR_LO + 1

label("reset")
b(0x78, 0x18, 0xFB)                        # sei; clc; xce: native mode
b(0xC2, 0x10, 0xE2, 0x20)                  # rep #$10 (X 16-bit); sep #$20 (A 8-bit)
b(0xA2); w(0x1FFF); b(0x9A)                # ldx #$1fff; txs
lda_i(0x8F); sta(0x2100)                   # force blank
stz(0x4200); stz(0x420C); stz(0x212C); stz(0x212D)
b(0xA2); w(0)                              # ldx #0: copy the HDMA table to RAM
label("copy")
absref(0xBD, "table")                      # lda table,x
b(0x9D); w(TABLE_RAM)                      # sta TABLE_RAM,x
b(0xE8)                                    # inx
b(0xE0); w(len(table))                     # cpx #len
rel(0xD0, "copy")                          # bne copy
lda_i(0x03); sta(0x4300)                   # HDMA 0: mode 3 (p, p, p+1, p+1)
lda_i(0x21); sta(0x4301)                   # to $2121 (CGADD) and $2122 (CGDATA)
b(0xA2); w(TABLE_RAM); b(0x8E); w(0x4302)  # ldx #table; stx $4302
stz(0x4304)                                # bank 0 (WRAM mirror)
stz(0x2130)                                # color math: add the fixed color,
lda_i(0x20); sta(0x2131)                   # to the backdrop
lda_i(0xE0); sta(0x2132)                   # fixed color 0 (R, G and B)
lda_i(0x0F); sta(0x2100)                   # screen on, full brightness
lda_i(0x01); sta(0x4200)                   # joypad auto-read
sta(0x420C)                                # HDMA channel 0 on (every frame)
label("main")
label("w1"); lda(0x4212); rel(0x10, "w1")  # wait for vblank
label("w2"); lda(0x4212); and_i(0x01); rel(0xD0, "w2")   # and the joypad read
lda_i(0xFF); sta(COLOR_LO); lda_i(0x7F); sta(COLOR_HI)   # white
for reg, bit, col, name in [(0x4218, 0x80, 0x001F, "A"), (0x4219, 0x80, 0x03E0, "B"),
                            (0x4219, 0x10, 0x7C00, "Start"), (0x4219, 0x08, 0x03FF, "Up")]:
    lda(reg); and_i(bit); rel(0xF0, "n" + name)
    lda_i(col & 0xFF); sta(COLOR_LO); lda_i(col >> 8); sta(COLOR_HI)
    label("n" + name)
label("w3"); lda(0x4212); rel(0x30, "w3")  # wait for the picture to start again
rel(0x80, "main")                          # bra main
label("rti"); b(0x40)
label("table"); code.extend(table)

for kind, at, n in fixups:
    t = labels[n]
    if kind == "rel":
        d = t - (ORG + at + 1)
        assert -128 <= d < 128, n
        code[at] = d & 0xFF
    else:
        code[at:at + 2] = struct.pack("<H", t)

rom = bytearray(b"\xFF" * 0x20000)
rom[0:len(code)] = code
h = 0x7FC0
rom[h:h + 21] = b"CAANOO TEST".ljust(21)
rom[h + 0x15] = 0x20                       # LoROM
rom[h + 0x16] = 0x00                       # ROM only
rom[h + 0x17] = 0x07                       # 128 KB
rom[h + 0x18] = 0x00                       # no SRAM
rom[h + 0x19] = 0x01                       # North America (NTSC)
rom[h + 0x1A] = 0x00
rom[h + 0x1B] = 0x00
rti = labels["rti"]
for v in range(0x7FE0, 0x8000, 2):         # every vector: rti; reset: the program
    rom[v:v + 2] = struct.pack("<H", rti)
rom[0x7FFC:0x7FFE] = struct.pack("<H", labels["reset"])
rom[h + 0x1C:h + 0x20] = b"\xFF\xFF\x00\x00"
s = sum(rom) & 0xFFFF
rom[h + 0x1C:h + 0x20] = struct.pack("<HH", s ^ 0xFFFF, s)
open(sys.argv[1] if len(sys.argv) > 1 else "test.sfc", "wb").write(rom)
print(f"test.sfc: {len(code)} bytes of program, checksum {s:04x}")
