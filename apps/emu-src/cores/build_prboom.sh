#!/usr/bin/env bash
# Build the libretro PrBoom core (Doom, Doom II, Final Doom, Freedoom, Chex Quest,
# Heretic and their add-on WADs) for the Caanoo, as a static library:
# cores/build/prboom/libprboom.a. Sources: cores/prboom (git clone of
# https://github.com/libretro/libretro-prboom). Its own Makefile does the build,
# "unix" platform as a static archive, with the "miyoo" platform's flags (the
# same ARM926EJ-S CPU) and no threads (one core: its render threads would only
# cost). The Makefile runs on a copy of the sources in build/prboom/src, so the
# clone stays clean.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/prboom"
OUT="$HERE/build/prboom"
TC="$HERE/../toolchain"
OSDEF="-D__linux__ -D__linux -D__unix__ -D__unix"      # our compiler doesn't say it's Linux
ARGS=(platform=unix STATIC_LINKING=1 HAVE_THREADS=0 WANT_FLUIDSYNTH=0
      CC="$TC/mcc" AR=arm-none-eabi-gcc-ar fpic= TARGET=libprboom.a
      GIT_VERSION="\" $(git -C "$SRC" rev-parse --short HEAD)\"")
# CFLAGS in the environment: on make's command line it would replace the
# Makefile's own "CFLAGS += ..." (its include paths and defines)
# (-I inc: the stand-in for a kernel header musl doesn't bring, made below)
export CFLAGS="-ffast-math -fomit-frame-pointer $OSDEF -I$OUT/inc -Wno-missing-field-initializers"
# its Makefile doesn't track flags: new settings, a fresh copy
if [ "$(cat "$OUT/flags" 2>/dev/null)" != "${ARGS[*]} $CFLAGS" ]; then rm -rf "${OUT:?}/src"; fi
mkdir -p "$OUT/src" "$OUT/inc/linux"
# libretro-common's file code includes <linux/falloc.h> on Linux for two
# constants musl's <fcntl.h> already defines: an empty header will do
[ -f "$OUT/inc/linux/falloc.h" ] || echo '/* empty: musl <fcntl.h> has FALLOC_FL_* */' >"$OUT/inc/linux/falloc.h"
# copy what changed (sizes and times), keeping the objects from the last build
rsync -a --exclude .git --exclude '*.o' "$SRC/" "$OUT/src/"
# the Adlib music's resampler in integers (no FPU): see fix_prboom.py. rsync
# brings the clone's file back each time, so it's changed each time.
python3 -I "$HERE/fix_prboom.py" "$OUT/src"
if ! make -C "$OUT/src" "${ARGS[@]}" -j"$(nproc)" >"$OUT/build.log" 2>&1; then
    grep -B2 -A8 -E 'error|Error' "$OUT/build.log" | head -50; exit 1
fi
# libretro-common's folder reading: its Makefile leaves it out of static builds
# (RetroArch, linked with a core, brings its own); our frontend doesn't, so its
# own rules compile it and it joins the archive
D=libretro/libretro-common/file/retro_dirent.o
make -C "$OUT/src" "${ARGS[@]}" "$D" >>"$OUT/build.log" 2>&1 || { tail -20 "$OUT/build.log"; exit 1; }
arm-none-eabi-gcc-ar rcs "$OUT/src/libprboom.a" "$OUT/src/$D"
cp "$OUT/src/libprboom.a" "$OUT/libprboom.a"
printf '%s' "${ARGS[*]} $CFLAGS" >"$OUT/flags"
echo "built $OUT/libprboom.a ($(grep -c 'warning:' "$OUT/build.log" || true) warnings, see build.log)"
