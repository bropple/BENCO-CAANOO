#!/usr/bin/env bash
# Build the libretro Snes9x 2002 core (SNES) for the Caanoo, as a static library:
# cores/build/snes9x2002/libsnes.a. Sources: cores/snes9x2002 (git clone of
# https://github.com/libretro/snes9x2002). Flags follow its "miyoo" platform (the
# same ARM926EJ-S CPU): the ARM-tuned renderer (ARM_ASM), the C CPU and sound CPU,
# LAGFIX, FAST_ALIGNED_LSB_WORD_ACCESS. The core's src/ is compiled from a copy
# with its inline assembly made safe for GCC 14 (fix_snes_asm.py: build/snes9x2002/src).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/snes9x2002"
# SNES_TAG=o2 SNES_OPT="-O2": another build to compare, in build/snes9x2002-o2
OUT="$HERE/build/snes9x2002${SNES_TAG:+-$SNES_TAG}"
TC="$HERE/../toolchain"
mkdir -p "$OUT"
FLAGS=(${SNES_OPT:--O2 -flto} -fomit-frame-pointer -ffast-math -fno-unroll-loops -DNDEBUG=1
       -DFAST_ALIGNED_LSB_WORD_ACCESS -DARM_ASM -DRIGHTSHIFT_IS_SAR -finline -fsigned-char
       -fstrict-aliasing -DHAVE_STRINGS_H -DHAVE_STDINT_H -DHAVE_INTTYPES_H -D__LIBRETRO__
       -DUSE_SA1 -DLAGFIX -Wno-unused-parameter -Wno-parentheses -Wno-comment
       -Wno-error=incompatible-pointer-types -Wno-error=implicit-function-declaration -Wno-error=int-conversion
       -I"$SRC" -I"$SRC/libretro" -I"$SRC/libretro/libretro-common/include" -I"$OUT/src")
UNITS=(apu apuaux c4 c4emu cheats cheats2 clip data dsp1 fxemu fxinst globals dma memmap cpu
       cpuexec cpuops sa1 sa1cpu sdd1 sdd1emu snapshot soundux spc700 srtc
       ppu rops mode7new mode7 mode7add mode7add1_2 mode7sub mode7sub1_2 mode7prio
       mode7addprio mode7add1_2prio mode7subprio mode7sub1_2prio gfx16 tile16 tile16add
       tile16add1_2 tile16fadd1_2 tile16sub tile16sub1_2 tile16fsub1_2)
# SNES_ASM=1: PocketSNES's ARM assembly CPU (65816) and sound CPU (SPC700) cores
# instead of the C ones, as the core's Makefile.common builds them (ASM_CPU,
# ASM_SPC700). Their offsets into the C structures were checked against the
# compiler (2026-12-12: all 48 match). The sources .include each other as
# lowercase ".s": lowercase copies are made next to them.
ASM_SRC=()
# SNES_ASM=cpu: the assembly 65816 only, with the C SPC700.
if [ "${SNES_ASM:-0}" = 1 ] || [ "${SNES_ASM:-0}" = cpu ]; then
    FLAGS+=(-DASMCPU)
    UNITS+=(os9x_asm_cpu)
    for f in os9x_65c816_global os9x_65c816_spcasm os9x_65c816_spcc; do ASM_SRC+=("$OUT/src/$f.S"); done
fi
if [ "${SNES_ASM:-0}" = 1 ]; then
    FLAGS+=(-DASM_SPC700)
    for f in spc700a spc_decode; do ASM_SRC+=("$OUT/src/$f.S"); done
fi
C_SRC=()
for f in "${UNITS[@]}"; do C_SRC+=("$OUT/src/$f.c"); done
C_SRC+=("$OUT/libretro/libretro.c" libretro/libretro-common/streams/memory_stream.c)   # libretro.c: patched copy
OBJS=()
build() {   # compiler, source: compile if the object is older than the source
    local s="$2"; [ "${s#/}" = "$s" ] && s="$SRC/$s"
    local o="$OUT/$(basename "$(dirname "$s")")_$(basename "$s").o"
    OBJS+=("$o")
    # headers count too: a fixed header rebuilds everything that may use it
    if [ ! -f "$o" ] || [ "$s" -nt "$o" ] || [ "$NEWEST_H" -nt "$o" ] || [ "$NEWFLAGS" = 1 ]; then
        local extra=()
        case "$s" in *.S) extra=("-Wa,-I$OUT/src");; esac   # their .include "x.s"
        "$1" "${FLAGS[@]}" "${extra[@]}" -c -o "$o" "$s" 2>>"$OUT/build.log" || { tail -30 "$OUT/build.log"; exit 1; }
    fi
}
: >"$OUT/build.log"
python3 -I "$HERE/fix_snes_asm.py" "$SRC/src" "$OUT/src" >"$OUT/asm_fixes.txt"
python3 -I "$HERE/fix_snes_asm.py" "$SRC/libretro" "$OUT/libretro" >/dev/null   # its PATCHES (Fast sound)
tail -1 "$OUT/asm_fixes.txt"
NEWEST_H=$(ls -t "$OUT"/src/*.h | head -1)
NEWFLAGS=0
[ "$(cat "$OUT/flags" 2>/dev/null)" = "${FLAGS[*]}" ] || NEWFLAGS=1
if [ ${#ASM_SRC[@]} -gt 0 ]; then
    for f in "$OUT"/src/*.S; do cmp -s "$f" "${f%.S}.s" || cp "$f" "${f%.S}.s"; done
fi
for f in "${C_SRC[@]}" "${ASM_SRC[@]}"; do build "$TC/mcc" "$f"; done
printf '%s' "${FLAGS[*]}" >"$OUT/flags"
rm -f "$OUT/libsnes.a"
arm-none-eabi-gcc-ar rcs "$OUT/libsnes.a" "${OBJS[@]}"   # gcc-ar: LTO objects too
echo "built $OUT/libsnes.a ($(grep -c -E 'warning:' "$OUT/build.log" || true) warnings, see build.log)"
