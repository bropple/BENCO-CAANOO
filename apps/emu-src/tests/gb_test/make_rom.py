#!/usr/bin/env python3
"""Build test.gbc: a tiny Game Boy Color test program for the Caanoo emulator's
tests.

Picture: the screen is cleared to tile 0 (blank), so all of it is background
palette 0's color 0, written each vertical blank from the buttons:
  white with nothing held, or cyan if the battery save held the marker when the
  program started; red while A is held, green for B, blue for Start, yellow for
  Up (checked in that order, the first one wins).
Sound: channel 1 plays a steady tone.
Battery save: MBC1 + RAM + battery, 8 KB at $A000. The program writes "BENC"
there at start (after checking for it): the frontend saves it as
saves/gb/test.srm on quitting, and a second run starts cyan.

Color-only (CGB flag $C0), no Nintendo logo: Gambatte starts without a boot ROM
and doesn't check it. Hand-assembled (SM83) by the little assembler below."""
import struct, sys

code = bytearray()
labels, fixups = {}, []
ORG = 0x150

def here(): return ORG + len(code)
def label(n): labels[n] = here()
def b(*xs): code.extend(xs)
def w(v): code.extend(struct.pack("<H", v & 0xFFFF))
def jr(op, n): b(op, 0); fixups.append(("rel", len(code) - 1, n))
def jp(n): b(0xC3); fixups.append(("abs", len(code), n)); w(0)

def ld_a(v): b(0x3E, v)
def ldh_w(r): b(0xE0, r)          # ldh (r),a
def ldh_r(r): b(0xF0, r)          # ldh a,(r)
def st(a): b(0xEA); w(a)          # ld (a),a
def ld(a): b(0xFA); w(a)          # ld a,(a)

# 15-bit colors (red in the low bits)
WHITE, CYAN, RED, GREEN, BLUE, YELLOW = 0x7FFF, 0x7FE0, 0x001F, 0x03E0, 0x7C00, 0x03FF
IDLE = 0xC000                     # work RAM: the idle color, 2 bytes

b(0xF3)                           # di
b(0x31); w(0xFFFE)                # ld sp,$FFFE
ld_a(0x0A); st(0x0000)            # cartridge RAM on
ld_a(WHITE & 0xFF); st(IDLE); ld_a(WHITE >> 8); st(IDLE + 1)
for i, c in enumerate(b"BENC"):
    ld(0xA000 + i); b(0xFE, c); jr(0x20, "nosave")   # cp c; jr nz
ld_a(CYAN & 0xFF); st(IDLE); ld_a(CYAN >> 8); st(IDLE + 1)
label("nosave")
for i, c in enumerate(b"BENC"):
    ld_a(c); st(0xA000 + i)
# the screen off (in a vertical blank), its tile maps and tile 0 cleared
label("wait0"); ldh_r(0x44); b(0xFE, 144); jr(0x20, "wait0")
b(0xAF); ldh_w(0x40)              # xor a; LCDC off
b(0x21); w(0x8000)                # ld hl,$8000
label("clear")
b(0xAF, 0x22)                     # xor a; ld (hl+),a
b(0x7C, 0xFE, 0xA0); jr(0x20, "clear")   # ld a,h; cp $A0; jr nz
# channel 1: a steady tone
ld_a(0x80); ldh_w(0x26)           # sound on
ld_a(0x77); ldh_w(0x24)           # both sides full
ld_a(0x11); ldh_w(0x25)           # channel 1, both sides
ld_a(0x00); ldh_w(0x10)           # no sweep
ld_a(0x80); ldh_w(0x11)           # duty 50%
ld_a(0xF0); ldh_w(0x12)           # volume 15, no envelope
ld_a(0x00); ldh_w(0x13)
ld_a(0x87); ldh_w(0x14)           # period $700, start
ld_a(0x91); ldh_w(0x40)           # screen on, background on, tiles at $8000

label("frame")
label("wait1"); ldh_r(0x44); b(0xFE, 144); jr(0x20, "wait1")
ld_a(0x10); ldh_w(0x00); ldh_r(0x00); ldh_r(0x00)    # the buttons
b(0x2F, 0xE6, 0x0F, 0x47)         # cpl; and $0F; ld b,a: A 1, B 2, Start 8
ld_a(0x20); ldh_w(0x00); ldh_r(0x00); ldh_r(0x00)    # the directions
b(0x2F, 0xE6, 0x04, 0x4F)         # cpl; and $04 (Up); ld c,a
ld(IDLE); b(0x5F); ld(IDLE + 1); b(0x57)             # de = the idle color
for test, color, n in ((0x40, RED, "a"), (0x48, GREEN, "b"), (0x58, BLUE, "st")):   # bit 0/1/3,b
    b(0xCB, test); jr(0x28, "no" + n)                 # bit n,b; jr z
    b(0x1E, color & 0xFF, 0x16, color >> 8); jp("set")  # ld e; ld d
    label("no" + n)
b(0x79, 0xB7); jr(0x28, "set")    # ld a,c; or a; jr z
b(0x1E, YELLOW & 0xFF, 0x16, YELLOW >> 8)
label("set")
ld_a(0x80); ldh_w(0x68)           # background palette 0, color 0
b(0x7B); ldh_w(0x69); b(0x7A); ldh_w(0x69)           # ld a,e; ld a,d
label("wait2"); ldh_r(0x44); b(0xFE, 144); jr(0x28, "wait2")
jp("frame")

for kind, at, n in fixups:
    t = labels[n]
    if kind == "rel":
        d = t - (ORG + at + 1)
        assert -128 <= d <= 127, n
        code[at] = d & 0xFF
    else:
        code[at:at + 2] = struct.pack("<H", t)

rom = bytearray(0x8000)
rom[0x100:0x104] = bytes([0x00, 0xC3, 0x50, 0x01])   # nop; jp $0150
rom[0x134:0x13F] = b"BENCO TEST".ljust(11, b"\0")
rom[0x143] = 0xC0                 # Color only
rom[0x147], rom[0x148], rom[0x149] = 0x03, 0x00, 0x02   # MBC1+RAM+battery, 32 KB, 8 KB RAM
rom[0x14D] = (-sum(rom[0x134:0x14D]) - (0x14D - 0x134)) & 0xFF
rom[ORG:ORG + len(code)] = code
open(sys.argv[1], "wb").write(rom)
print(f"wrote {sys.argv[1]}: {len(code)} bytes of program")
