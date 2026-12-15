#!/usr/bin/env bash
# The NES cores' cost on the PC, with the Caanoo's caches: native (x86) builds
# of FCEUmm (with cores/fix_fceumm.py's changes) and QuickNES, each run under
# valgrind's cachegrind for FRAMES frames of each ROM (harness.c: Start at frame
# 100, then right held, B, and A every 40 frames), caches as the ARM926's: 16 KB,
# 4-way, 32-byte lines. Prints instructions and first-level misses a frame, the
# harness's own picture conversion left out. How QuickNES was chosen
# (2026-12-13): SMB3, FCEUmm 2.2 M instructions a frame, QuickNES 0.9 M.
# x86 counts, not ARM ones: for comparing, not for timing.
#   tools/cachegrind/compare_nes.sh [FRAMES] ROM...
# Its work folder (objects, cachegrind files) goes in ${TMPDIR:-/tmp} and is
# deleted at the end; KEEP=1 keeps it (for cg_annotate).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
CORES="$HERE/../../cores"
FRAMES=1200
[[ "${1:-}" =~ ^[0-9]+$ ]] && FRAMES=$1 && shift
[ $# -gt 0 ] || { echo "usage: $0 [FRAMES] ROM..."; exit 1; }
command -v valgrind >/dev/null || { echo "needs valgrind"; exit 1; }
W=$(mktemp -d "${TMPDIR:-/tmp}/nes-cachegrind.XXXXXX")
[ "${KEEP:-0}" = 1 ] && echo "work folder $W (kept)" || trap 'rm -r -- "$W"' EXIT

python3 -I "$CORES/fix_fceumm.py" "$CORES/fceumm/src" "$W/fceumm-patched" >/dev/null
gcc -O2 -g -c -o "$W/harness.o" "$HERE/harness.c" -I"$CORES/quicknes/libretro/libretro-common/include"

# FCEUmm: its unix source list, the patched ppu.c, fceu.c and x6502.c in place
F="$CORES/fceumm"
read -r -a C <<<"$(make -s -C "$F" -f Makefile.libretro platform=unix print-SOURCES_C | sed 's/^SOURCES_C=//')"
mkdir -p "$W/fceumm"
for f in "${C[@]}"; do
    s="$F/$f"
    case "$f" in src/ppu.c|src/fceu.c|src/x6502.c) s="$W/fceumm-patched/${f#src/}";; esac
    gcc -O2 -g -w -DNDEBUG -D__LIBRETRO__ -DPATH_MAX=1024 -DFCEU_VERSION_NUMERIC=9900 -DFRONTEND_SUPPORTS_RGB565 \
        -DHAVE_NTSC_FILTER -DHAVE_HDPACK '-DGIT_VERSION="x"' -Dsync=jyasic_sync \
        -I"$F/src/ntsc" -I"$F/src/drivers/libretro" -I"$F/src/drivers/libretro/libretro-common/include" \
        -I"$F/src" -I"$F/src/input" -I"$F/src/boards" -c -o "$W/fceumm/$(echo "$f" | tr / _).o" "$s" &
done
wait
gcc -o "$W/run_fceumm" "$W/harness.o" "$W"/fceumm/*.o -lm

# QuickNES: its sources from Makefile.common
Q="$CORES/quicknes"
mkdir -p "$W/quicknes"
for f in $(grep -o 'nes_emu/[A-Za-z0-9_/]*\.cpp\|libretro/libretro\.cpp' "$Q/Makefile.common" | sort -u); do
    g++ -O2 -g -w -fno-rtti -fno-exceptions -DNO_UNALIGNED_ACCESS -D__LIBRETRO__ -I"$Q" -I"$Q/nes_emu" \
        -I"$Q/libretro" -I"$Q/libretro/libretro-common/include" -c -o "$W/quicknes/$(echo "$f" | tr / _).o" "$Q/$f" &
done
wait
g++ -o "$W/run_quicknes" "$W/harness.o" "$W"/quicknes/*.o -lm

printf '%-28s %-9s %12s %10s %10s\n' ROM core 'instr/frame' 'D1 miss/f' 'I1 miss/f'
for rom in "$@"; do
    for core in fceumm quicknes; do
        out="$W/cg.$core.$(basename "$rom" | tr -c 'A-Za-z0-9.\n' _)"
        (cd "$W" && valgrind -q --tool=cachegrind --cache-sim=yes --I1=16384,4,32 --D1=16384,4,32 \
            --LL=32768,4,32 --cachegrind-out-file="$out" "./run_$core" "$rom" "$FRAMES" >/dev/null)
        python3 -I - "$out" "$FRAMES" "$(basename "$rom")" "$core" <<'PY'
import sys
path, frames, rom, core = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
events, tot, video = [], None, [0] * 20
fn = ""
for line in open(path):
    if line.startswith("events:"): events = line.split()[1:]
    elif line.startswith("summary:"): tot = list(map(int, line.split()[1:]))
    elif line.startswith("fn="): fn = line[3:].strip()
    elif fn == "video" and line[:1].isdigit():
        for i, v in enumerate(map(int, line.split()[1:])): video[i] += v
def get(name): i = events.index(name); return (tot[i] - video[i]) / frames
print(f"{rom[:28]:<28} {core:<9} {get('Ir'):12,.0f} {get('D1mr') + get('D1mw'):10,.0f} {get('I1mr'):10,.0f}")
PY
    done
done
