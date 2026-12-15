#!/usr/bin/env python3
"""Build test.sms: a tiny Master System test program for the Caanoo emulator's tests.

Picture: the display is on but every tile is blank, so the whole picture is
background color 0, which the program sets every frame (with the border's,
sprite color 0) from the first controller:
  white with nothing held, or cyan if the battery save held the marker when the
  program started; red while button 1 is held, green for button 2, yellow for
  Up (checked in that order, the first one wins); blue for good once Pause was
  pressed (Pause is a separate button that interrupts the Z80, NMI at $0066).
  Magenta instead of white or cyan: reading video memory back went wrong.
Reading video memory back: at start the program writes "BENC" to VRAM $3000
(unused) and reads it into RAM with INI, INI, then INIR (B=2), as Phantasy Star
saves the tile map under its windows. DrZ80 stored each byte one address on
(cores/fix_drz80.py); a real Z80 stores at HL, then moves HL.
Sound: the PSG's tone channel 0 plays a steady tone.
Battery save: the Sega mapper's cartridge RAM ($FFFC bit 3 maps it at $8000).
The program writes "BENC" there at start (after checking for it): the frontend
saves it as saves/sms/test.srm on quitting, and a second run starts cyan.

Hand-assembled (Z80) by the little assembler below: 32 KB, "TMR SEGA" header."""
import struct, sys

code = bytearray(0x8000)
pc = 0
labels, fixups = {}, []

def org(a):
    global pc
    pc = a
def b(*xs):
    global pc
    for x in xs:
        code[pc] = x & 0xFF
        pc += 1
def w(v): b(v & 0xFF, v >> 8)
def label(n): labels[n] = pc
def jr(op, n): b(op, 0); fixups.append(("rel", pc - 1, n))
def jp(op, n): b(op); fixups.append(("abs", pc, n)); w(0)

def ld_a(v): b(0x3E, v)
def out(port): b(0xD3, port)
def vdp_reg(r, v): ld_a(v); out(0xBF); ld_a(0x80 | r); out(0xBF)

IDLE, PAUSED = 0xC000, 0xC001
# --BBGGRR
WHITE, CYAN, RED, GREEN, BLUE, YELLOW, MAGENTA = 0x3F, 0x3C, 0x03, 0x0C, 0x30, 0x0F, 0x33
READ = 0xC010                   # 6 bytes: a guard, "BENC", a guard

org(0x0000)
b(0xF3); b(0xED, 0x56)          # di; im 1
b(0x31); w(0xDFF0)              # ld sp,$DFF0
jp(0xC3, "main")

org(0x0066)                     # NMI: the Pause button
b(0xF5)                         # push af
ld_a(1); b(0x32); w(PAUSED)     # ld (PAUSED),a
b(0xF1); b(0xED, 0x45)          # pop af; retn

org(0x0080)
label("main")
b(0xAF); b(0x32); w(PAUSED)     # xor a; ld (PAUSED),a
# mode 4, display on, no interrupts; name table $3800, sprites $3F00 (none
# drawn: tile 0 is blank), border color sprite palette entry 0
for r, v in ((0, 0x04), (1, 0xC0), (2, 0xFF), (3, 0xFF), (4, 0xFF), (5, 0xFF),
             (6, 0xFB), (7, 0x00), (8, 0x00), (9, 0x00), (10, 0xFF)):
    vdp_reg(r, v)
# the battery save: cyan if it held "BENC" already, then (re)write it
ld_a(0x08); b(0x32); w(0xFFFC)  # cartridge RAM at $8000
ld_a(WHITE); b(0x32); w(IDLE)
for i, c in enumerate(b"BENC"):
    b(0x3A); w(0x8000 + i); b(0xFE, c); jr(0x20, "nosave")     # ld a,(nn); cp c; jr nz
ld_a(CYAN); b(0x32); w(IDLE)
label("nosave")
for i, c in enumerate(b"BENC"):
    ld_a(c); b(0x32); w(0x8000 + i)
# reading video memory back: "BENC" to VRAM $3000, then INI, INI, INIR into RAM
ld_a(0x00); out(0xBF); ld_a(0x70); out(0xBF)              # write to $3000
for c in b"BENC":
    ld_a(c); out(0xBE)
b(0xAF); b(0x32); w(READ); b(0x32); w(READ + 5)           # xor a: the guards 0
ld_a(0x00); out(0xBF); ld_a(0x30); out(0xBF)              # read from $3000
b(0x21); w(READ + 1)            # ld hl,READ+1
b(0x0E, 0xBE)                   # ld c,$BE
b(0x06, 0x04)                   # ld b,4
b(0xED, 0xA2); b(0xED, 0xA2)    # ini; ini
b(0xED, 0xB2)                   # inir (the last 2)
for i, c in enumerate(b"\0BENC\0"):
    b(0x3A); w(READ + i); b(0xFE, c); jr(0x20, "readbad")  # ld a,(nn); cp c; jr nz
jr(0x18, "readok")
label("readbad")
ld_a(MAGENTA); b(0x32); w(IDLE)
label("readok")
# PSG tone 0: period $0FE, full volume
ld_a(0x8E); out(0x7F); ld_a(0x0F); out(0x7F); ld_a(0x90); out(0x7F)

label("loop")
label("vb")                     # wait for the vertical blank (status bit 7)
b(0xDB, 0xBF); b(0xE6, 0x80); jr(0x28, "vb")              # in a,($BF); and $80; jr z
b(0x3A); w(IDLE); b(0x4F)       # ld a,(IDLE); ld c,a
b(0xDB, 0xDC); b(0x47)          # in a,($DC); ld b,a  (low = held)
for mask, color, n in ((0x10, RED, "b1"), (0x20, GREEN, "b2"), (0x01, YELLOW, "up")):
    b(0x78); b(0xE6, mask); jr(0x20, "no" + n)            # ld a,b; and mask; jr nz
    b(0x0E, color); jr(0x18, "set")                       # ld c,color; jr set
    label("no" + n)
b(0x3A); w(PAUSED); b(0xB7); jr(0x28, "set")              # ld a,(PAUSED); or a; jr z
b(0x0E, BLUE)
label("set")
for addr in (0x00, 0x10):       # CRAM 0 (the background) and 16 (the border)
    ld_a(addr); out(0xBF); ld_a(0xC0); out(0xBF)
    b(0x79); out(0xBE)          # ld a,c; out ($BE),a
jp(0xC3, "loop")

for kind, at, n in fixups:
    t = labels[n]
    if kind == "rel":
        d = t - (at + 1)
        assert -128 <= d <= 127, n
        code[at] = d & 0xFF
    else:
        code[at:at + 2] = struct.pack("<H", t)

# header: "TMR SEGA", checksum of $0000-$7FEF, region 4 (export SMS), size $C (32 KB)
code[0x7FF0:0x7FF8] = b"TMR SEGA"
code[0x7FFA:0x7FFC] = struct.pack("<H", sum(code[:0x7FF0]) & 0xFFFF)
code[0x7FFF] = 0x4C
open(sys.argv[1], "wb").write(code)
print(f"wrote {sys.argv[1]}")
