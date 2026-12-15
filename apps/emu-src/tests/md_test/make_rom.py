#!/usr/bin/env python3
"""Build test.md: a tiny Genesis/Mega Drive test program for the Caanoo emulator's tests.

Picture: the display is on but every tile is blank, so the whole picture is the
backdrop, color 0 of palette 0, which the program sets every frame from the
first controller:
  white with nothing held, or cyan if the battery save held the marker when the
  program started; while held: red for A, blue for Start, green for B, magenta
  for C, yellow for Up (that order wins).
Sound: the PSG's tone channel 0 plays a steady tone.
Battery save: 16 KB of SRAM on the odd bytes from $200001, declared in the
header. The program writes "BENC" there at start (after checking for it): the
frontend saves it as saves/md/test.srm on quitting, and a second run starts cyan.

Hand-assembled (68000): the few instructions it needs are written out as their
words below. 64 KB, the usual header at $100."""
import struct, sys

rom = bytearray(0x10000)
pc = 0x200
labels, fixups = {}, []

def wd(*xs):
    global pc
    for x in xs:
        rom[pc:pc + 2] = struct.pack(">H", x & 0xFFFF)
        pc += 2
def lw(x): wd(x >> 16, x)
def label(n): labels[n] = pc
def bcc(op, n):                 # Bcc.s to a label: op is 0x60 bra, 0x66 bne, 0x67 beq
    global pc
    rom[pc] = op; fixups.append(pc); pc += 2
    labels.setdefault("_refs", []).append(n)

def move_w_imm(v, a): wd(0x33FC, v); lw(a)              # move.w #v,(a).l
def move_l_imm(v, a): wd(0x23FC); lw(v); lw(a)          # move.l #v,(a).l
def move_b_imm(v, a): wd(0x13FC, v & 0xFF); lw(a)       # move.b #v,(a).l
def move_b_d0(a): wd(0x1039); lw(a)                     # move.b (a).l,d0
def move_w_d0(a): wd(0x3039); lw(a)                     # move.w (a).l,d0
def btst_d0(n): wd(0x0800, n)                           # btst #n,d0
def move_w_d1_imm(v): wd(0x323C, v)                     # move.w #v,d1
def move_w_d2_imm(v): wd(0x343C, v)                     # move.w #v,d2
def cmpi_b(v, a): wd(0x0C39, v & 0xFF); lw(a)           # cmpi.b #v,(a).l

VDP_DATA, VDP_CTRL, PSG = 0xC00000, 0xC00004, 0xC00011
PAD_DATA, PAD_CTRL = 0xA10003, 0xA10009
# ----BBB-GGG-RRR-
WHITE, CYAN, RED, GREEN, BLUE, YELLOW, MAGENTA = 0x0EEE, 0x0EE0, 0x000E, 0x00E0, 0x0E00, 0x00EE, 0x0E0E

label("start")
wd(0x46FC, 0x2700)              # move.w #$2700,sr: no interrupts
move_b_d0(0xA10001); wd(0x0200, 0x000F)                 # the version: andi.b #$0F,d0
bcc(0x67, "notmss")             # beq: no TMSS
move_l_imm(0x53454741, 0xA14000)                        # "SEGA" to the TMSS
label("notmss")
for r in (0x8004, 0x8144, 0x8230, 0x8407, 0x8578, 0x8700, 0x8A00, 0x8B00, 0x8C81,
          0x8D3F, 0x8F02, 0x9001, 0x9100, 0x9200):
    move_w_imm(r, VDP_CTRL)     # mode 5, display on, H40, backdrop color 0
move_b_imm(0x40, PAD_CTRL)      # TH as an output
move_b_imm(0x8E, PSG); move_b_imm(0x0F, PSG); move_b_imm(0x90, PSG)
move_b_imm(0x01, 0xA130F1)      # SRAM on (a no-op for a game this small)
move_w_d2_imm(WHITE)
for i, c in enumerate(b"BENC"):
    cmpi_b(c, 0x200001 + 2 * i); bcc(0x66, "nosave")
move_w_d2_imm(CYAN)
label("nosave")
for i, c in enumerate(b"BENC"):
    move_b_imm(c, 0x200001 + 2 * i)

label("loop")
label("w1"); move_w_d0(VDP_CTRL); btst_d0(3); bcc(0x66, "w1")   # out of the blank
label("w2"); move_w_d0(VDP_CTRL); btst_d0(3); bcc(0x67, "w2")   # into the next one
wd(0x3202)                      # move.w d2,d1
move_b_imm(0x40, PAD_DATA); wd(0x4E71, 0x4E71); move_b_d0(PAD_DATA)   # TH high: Up..Right, B, C
for bit, color, n in ((0, YELLOW, "up"), (5, MAGENTA, "c"), (4, GREEN, "b")):
    btst_d0(bit); bcc(0x66, "no" + n); move_w_d1_imm(color); label("no" + n)
move_b_imm(0x00, PAD_DATA); wd(0x4E71, 0x4E71); move_b_d0(PAD_DATA)   # TH low: A, Start
for bit, color, n in ((5, BLUE, "st"), (4, RED, "a")):
    btst_d0(bit); bcc(0x66, "no" + n); move_w_d1_imm(color); label("no" + n)
move_l_imm(0xC0000000, VDP_CTRL)                        # CRAM address 0
wd(0x33C1); lw(VDP_DATA)        # move.w d1,(VDP_DATA).l
wd(0x6000, labels["loop"] - (pc + 2))  # bra.w loop: too far for a short branch
end = pc

for at, n in zip(fixups, labels.pop("_refs")):
    d = labels[n] - (at + 2)
    assert -128 <= d <= 127 and d != 0, n
    rom[at + 1] = d & 0xFF

vec = struct.pack(">II", 0x00FFFE00, 0x200) + struct.pack(">I", 0x200) * 62
rom[0:len(vec)] = vec
hdr = {0x100: b"SEGA MEGA DRIVE ", 0x110: b"(C)BENC 2026.DEC",
       0x120: b"BENCO TEST".ljust(48), 0x150: b"BENCO TEST".ljust(48),
       0x180: b"GM 00000000-00", 0x190: b"J".ljust(16),
       0x1B0: b"RA\xf8\x20", 0x1BC: b" " * 12, 0x1C8: b" " * 40, 0x1F0: b"JUE".ljust(16)}
for a, v in hdr.items():
    rom[a:a + len(v)] = v
rom[0x1A0:0x1B0] = struct.pack(">IIII", 0, len(rom) - 1, 0xFF0000, 0xFFFFFF)
rom[0x1B4:0x1BC] = struct.pack(">II", 0x200001, 0x203FFF)
rom[0x18E:0x190] = struct.pack(">H", sum(struct.unpack(f">{(len(rom) - 0x200) // 2}H", rom[0x200:])) & 0xFFFF)
open(sys.argv[1], "wb").write(rom)
print(f"wrote {sys.argv[1]}: {end - 0x200} bytes of program")
