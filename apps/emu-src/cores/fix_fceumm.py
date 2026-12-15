"""FCEUmm for the Caanoo's ARM926 (16 KB data cache, slow memory), written to
OUT/: patched copies of src/ppu.c, src/fceu.c and src/x6502.c, compiled in
place of the originals (build_fceumm.sh).

1. ppu.c: its 4-byte memcpy()s of pixels become direct 32-bit loads and stores.
   FCEUmm reads and writes pixels four at a time through memcpy(&w, p, 4), to
   keep within C's aliasing rules; its comment says that's one 32-bit move on
   ARM. Not on ARMv5 (no unaligned loads): unless GCC knows p is 4-byte aligned
   it calls memcpy, about 15,000 times a frame for the sprite line alone. Super
   Mario Bros. under qemu spent about a quarter of its time in memcpy
   (2026-12-12). The buffers are aligned (the frame from malloc, x and n step by
   4; sprlinebuf is made aligned here); a may_alias type keeps the access
   within GCC's rules.

2. fceu.c, x6502.c, ppu.c: the 6502's reads and writes skip the handler tables
   where a whole 2 KB page is plain cartridge ROM or RAM. Every read went
   ARead[A](A): a 256 KB table of function pointers (and BWrite, another 256 KB
   for writes), 16 times the data cache, then a call. Super Mario Bros. took
   15-18 ms a frame at 533 MHz, about 60% of it the 6502, CartBR alone 11%
   (device, 2026-12-13). Now a 32-byte table of page kinds comes first: 1, the
   page reads through CartBR (Page[A >> 11][A]); 2, it is the 2 KB of RAM or a
   mirror; 0, anything else, by the handler as before. The kinds are worked out
   again from the tables wherever FCEUmm changes them (SetReadHandler,
   SetWriteHandler, the Game Genie's flush, the PPU's power-on), so a page is
   only ever read the quick way while its handlers are exactly the ones the
   quick way stands for: the same results, which the benchmark checks.
   Inlined at every access, as here: X6502_Run grows from 30 KB to 48 KB (the
   instruction cache is 16 KB). Called instead (noinline), 25 KB but slower
   under qemu. On the device, inlined: Super Mario Bros. 15-18 ms a frame to
   14-15 (2026-12-13). Not enough for Super Mario Bros. 3, so the NES moved to
   QuickNES; FCEUmm is nes_fceumm.bin, for the games QuickNES can't play.

3. ppu.c, RefreshLine: the background's state for the line (pshift, atlatch,
   both static, and the globals XOffset and hdnes_active) is copied into locals
   for the line and written back at its end. Every pixel is a byte store, which
   C lets alias anything, so GCC loaded and stored them again around the 8
   stores of each tile: about 120 instructions a tile, RefreshLine 30% of the
   core's instructions (cachegrind, x86, 2026-12-13). Nothing the tile loop
   calls (PPU_hook, the MMC5 and HD pack helpers) reads them.

    python3 -I fix_fceumm.py SRC/src OUT
"""
import os
import sys

src, out = sys.argv[1], sys.argv[2]

SCAN = '''
/* caanoo: the kind of each 2 KB page, for the 6502's quick reads and writes
   (cores/fix_fceumm.py): 1 cartridge (CartBR), 2 RAM, 0 the handler */
uint8_t caanoo_rkind[32], caanoo_wkind[32];
void caanoo_map_scan(int32_t start, int32_t end)
{
	int32_t p, x;
	if (start < 0) start = 0;
	if (end > 0xFFFF) end = 0xFFFF;
	for (p = start >> 11; p <= end >> 11; p++) {
		int32_t a = p << 11;
		readfunc r = ARead[a];
		writefunc w = BWrite[a];
		int rk = r == CartBR ? 1 : (r == ARAML || r == ARAMH) && a < 0x2000 ? 2 : 0;
		int wk = (w == BRAML || w == BRAMH) && a < 0x2000 ? 2 : 0;
		for (x = a + 1; x < a + 0x800 && (rk || wk); x++) {
			if (rk == 1 && ARead[x] != CartBR) rk = 0;
			if (rk == 2 && ARead[x] != ARAML && ARead[x] != ARAMH) rk = 0;
			if (wk == 2 && BWrite[x] != BRAML && BWrite[x] != BRAMH) wk = 0;
		}
		caanoo_rkind[p] = (uint8_t)rk;
		caanoo_wkind[p] = (uint8_t)wk;
	}
}
'''

PATCHES = {
    "ppu.c": [
        ('#include        "fceu-types.h"\n',
         '#include        "fceu-types.h"\n'
         '/* caanoo: 4-byte aligned pixel words (cores/fix_fceumm.py) */\n'
         'typedef uint32_t __attribute__((may_alias, aligned(4))) caanoo_u32a;\n'
         'void caanoo_map_scan(int32_t start, int32_t end);\n'),
        ("static uint8_t sprlinebuf[256 + 8];",
         "static uint8_t sprlinebuf[256 + 8] __attribute__((aligned(4)));"),
        ("\t\t\tmemcpy(&w, target + x, 4);",
         "\t\t\tw = *(const caanoo_u32a *)(target + x);"),
        ("\t\t\tmemcpy(target + x, &w, 4);",
         "\t\t\t*(caanoo_u32a *)(target + x) = w;"),
        ("\t\tmemcpy(&t, sprlinebuf + n, 4);",
         "\t\tt = *(const caanoo_u32a *)(sprlinebuf + n);"),
        ("\tuint32_t smorkus = RefreshAddr;\n\n\t#define RefreshAddr smorkus\n",
         "\tuint32_t smorkus = RefreshAddr;\n\n\t#define RefreshAddr smorkus\n"
         "\t/* caanoo: the line's state in locals (cores/fix_fceumm.py) */\n"
         "\tuint32_t caanoo_pshift[2] = {pshift[0], pshift[1]}, caanoo_atlatch = atlatch;\n"
         "\tconst uint8_t caanoo_xoffset = XOffset;\n"
         "\tconst int caanoo_hdnes = hdnes_active;\n"
         "\t#define pshift caanoo_pshift\n\t#define atlatch caanoo_atlatch\n"
         "\t#define XOffset caanoo_xoffset\n\t#define hdnes_active caanoo_hdnes\n"),
        ("#undef vofs\n#undef RefreshAddr\n",
         "#undef vofs\n#undef RefreshAddr\n"
         "#undef pshift\n#undef atlatch\n#undef XOffset\n#undef hdnes_active\n"
         "\tpshift[0] = caanoo_pshift[0], pshift[1] = caanoo_pshift[1], atlatch = caanoo_atlatch;\n"),
        ("\tBWrite[0x4014] = B4014;\n}",
         "\tBWrite[0x4014] = B4014;\n\tcaanoo_map_scan(0x2000, 0x47FF);\n}"),
    ],
    "fceu.c": [
        ('#include  "vsuni.h"\n',
         '#include  "vsuni.h"\n'
         'void caanoo_map_scan(int32_t start, int32_t end);\n'),
        ("   RWWrap = 0;\n}",
         "   RWWrap = 0;\n   caanoo_map_scan(0, 0xFFFF);\n}"),
        ("\telse\n\t\tfor (x = end; x >= start; x--)\n\t\t\tARead[x] = func;\n}",
         "\telse\n\t\tfor (x = end; x >= start; x--)\n\t\t\tARead[x] = func;\n\tcaanoo_map_scan(start, end);\n}"),
        ("\telse\n\t\tfor (x = end; x >= start; x--)\n\t\t\tBWrite[x] = func;\n}",
         "\telse\n\t\tfor (x = end; x >= start; x--)\n\t\t\tBWrite[x] = func;\n\tcaanoo_map_scan(start, end);\n}"),
        ("static DECLFR(ARAMH)\n{\n\treturn RAM[A & 0x7FF];\n}\n",
         "static DECLFR(ARAMH)\n{\n\treturn RAM[A & 0x7FF];\n}\n" + SCAN),
    ],
    "x6502.c": [
        ("static INLINE uint8_t RdMemNorm(uint32_t A) {\n\treturn(_DB = ARead[A](A));\n}\n\n"
         "static INLINE void WrMemNorm(uint32_t A, uint8_t V) {\n\tBWrite[A](A, V);\n}",
         "extern uint8_t caanoo_rkind[32], caanoo_wkind[32];   /* fceu.c, cores/fix_fceumm.py */\n"
         "extern uint8_t *Page[32];\n"
         "static INLINE uint8_t RdMemNorm(uint32_t A) {\n"
         "\tuint32_t k = caanoo_rkind[A >> 11];\n"
         "\tif (k == 1) return(_DB = Page[A >> 11][A]);\n"
         "\tif (k == 2) return(_DB = RAM[A & 0x7FF]);\n"
         "\treturn(_DB = ARead[A](A));\n}\n\n"
         "static INLINE void WrMemNorm(uint32_t A, uint8_t V) {\n"
         "\tif (caanoo_wkind[A >> 11] == 2) RAM[A & 0x7FF] = V;\n"
         "\telse BWrite[A](A, V);\n}"),
    ],
}

os.makedirs(out, exist_ok=True)
n = 0
for name, patches in PATCHES.items():
    text = open(os.path.join(src, name), encoding="latin-1").read()
    for old, new in patches:
        assert text.count(old) == 1, (name, old)
        text = text.replace(old, new)
        n += 1
    dst = os.path.join(out, name)
    if not os.path.exists(dst) or open(dst, encoding="latin-1").read() != text:
        open(dst, "w", encoding="latin-1").write(text)
print(f"patched {n} places in {', '.join(PATCHES)}")
