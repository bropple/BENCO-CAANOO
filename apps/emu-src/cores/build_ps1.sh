#!/usr/bin/env bash
# Build the libretro PCSX ReARMed core (PS1, with Ari64's ARM recompiler) for the
# Caanoo, as a static library: cores/build/pcsx_rearmed/libpcsx.a. Sources:
# cores/pcsx_rearmed (git clone of https://github.com/libretro/pcsx_rearmed).
# Its own Makefile.libretro with its "miyoo" platform: the same ARM926EJ-S CPU
# (-mcpu=arm926ej-s, ARMv5 recompiler, the Unai software GPU). The Caanoo has one
# core: no threads (recompiler, GPU, SPU, CD all run in line), no physical CD.
# Not position-independent (fpic=): one static program.
# Built from a copy (build/pcsx_rearmed[-TAG]/src) changed by fix_ps1.py: the
# GPU renderer's hooks (emu-src/ps1gpu). The clone stays as cloned.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/pcsx_rearmed"
OUT="$HERE/build/pcsx_rearmed${PS1_TAG:+-$PS1_TAG}"
TC="$HERE/../toolchain"
mkdir -p "$OUT"
ARGS=(-f Makefile.libretro platform=miyoo
      CC="$TC/mcc" CXX="$TC/mcxx" CC_AS="$TC/mcc" AR=arm-none-eabi-gcc-ar LD=arm-none-eabi-ld
      STATIC_LINKING=1 fpic= OBJDIR="$OUT/obj" TARGET="$OUT/libpcsx.a"
      NDRC_THREAD=0 USE_ASYNC_CDROM=0 USE_ASYNC_GPU=0 USE_ASYNC_SPU=0 HAVE_PHYSICAL_CDROM=0
      ${PS1_MAKE:-})
# make doesn't see changed flags: rebuild everything when they change
if [ "$(cat "$OUT/flags" 2>/dev/null)" != "${ARGS[*]} src" ] && [ -d "$OUT/obj" ]; then
    mv "$OUT/obj" "$(mktemp -d "$OUT/old.XXXXXX")/"
fi
# copy what changed (sizes and times), then change the copy: rsync brings the
# clone's files back each time, so they're changed each time
mkdir -p "$OUT/src"
rsync -a --exclude .git "$SRC/" "$OUT/src/"
python3 -I "$HERE/fix_ps1.py" "$OUT/src"
if ! make -C "$OUT/src" "${ARGS[@]}" -j"$(nproc)" >"$OUT/build.log" 2>&1; then
    grep -E 'error|Error' "$OUT/build.log" | head -30; exit 1
fi
printf '%s' "${ARGS[*]} src" >"$OUT/flags"
echo "built $OUT/libpcsx.a ($(grep -c 'warning:' "$OUT/build.log" || true) warnings, see build.log)"
