#!/usr/bin/env bash
# Build the libretro NXEngine core (Cave Story, and its data mods) for the
# Caanoo, as a static library: cores/build/nxengine/libnxengine.a. Sources:
# cores/nxengine (git clone of https://github.com/libretro/nxengine-libretro).
# Its source list is read from its Makefile.common; the files are compiled on a
# copy in build/nxengine/src that fix_nxengine.py changes (data mods), so the
# clone stays clean. C++ without the C++ library (no exceptions, no RTTI);
# operator new and the rest come from toolchain/cxxrt.cpp.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/nxengine"
OUT="$HERE/build/nxengine"
TC="$HERE/../toolchain"
mkdir -p "$OUT/src" "$OUT/obj" "$OUT/inc/linux"
# libretro-common's file code includes <linux/falloc.h> on Linux for two
# constants musl's <fcntl.h> already defines: an empty header will do
[ -f "$OUT/inc/linux/falloc.h" ] || echo '/* empty: musl <fcntl.h> has FALLOC_FL_* */' >"$OUT/inc/linux/falloc.h"
rsync -a --exclude .git --exclude datafiles --exclude '*.tar' "$SRC/" "$OUT/src/"
python3 -I "$HERE/fix_nxengine.py" "$OUT/src"
S="$OUT/src"
C="$S/nxengine"
L="$C/libretro/libretro-common"
FLAGS=(-O2 -fomit-frame-pointer -ffast-math -DNDEBUG -D__LIBRETRO__ -DINLINE=inline
       -D_GNU_SOURCE=1 -D__linux__ -D__linux -D__unix__ -D__unix -DFRONTEND_SUPPORTS_RGB565
       -DMIN_AUDIO_PROCESSING_PER_FRAME
       -I"$OUT/inc" -I"$C" -I"$C/graphics" -I"$C/libretro" -I"$L/include" -I"$C/sdl/include"
       -Wno-write-strings -Wno-narrowing -Wno-multichar)
CXXONLY=(-fno-exceptions -fno-rtti)
# the source list: every $(CORE_DIR)/... and $(LIBRETRO_COMM_DIR)/... .c/.cpp in
# Makefile.common (no Windows-only files)
mapfile -t LIST < <(grep -o -E '\$\((CORE_DIR|EXTRACTDIR|LIBRETRO_COMM_DIR)\)/[^ \\]+\.(c|cpp)' "$S/Makefile.common" \
    | grep -v -E '_uwp|_win32' \
    | sed -e "s#\$(EXTRACTDIR)#$C/extract-auto#" -e "s#\$(CORE_DIR)#$C#" -e "s#\$(LIBRETRO_COMM_DIR)#$L#" | sort -u)
# libretro-common's folder reading and rhmap's string hash, used by the core
# but listed only for the dynamic build
for f in "$L/file/retro_dirent.c"; do [ -f "$f" ] && LIST+=("$f"); done
NEWFLAGS=0
[ "$(cat "$OUT/flags" 2>/dev/null)" = "${FLAGS[*]}" ] || NEWFLAGS=1
NEWEST_H=$(find "$C" -name '*.h' -newer "$OUT/flags" 2>/dev/null | head -1 || true)
OBJS=()
: >"$OUT/build.log"
build() {   # compiler..., source
    local s="${@: -1}"; local o="$OUT/obj/$(echo "${s#$S/}" | tr / _).o"
    OBJS+=("$o")
    if [ ! -f "$o" ] || [ "$s" -nt "$o" ] || [ -n "$NEWEST_H" ] || [ "$NEWFLAGS" = 1 ]; then
        "${@:1:$#-1}" "${FLAGS[@]}" -c -o "$o" "$s" 2>>"$OUT/build.log" || { grep -B2 -A6 'error' "$OUT/build.log" | head -40; exit 1; }
    fi
}
for f in "${LIST[@]}"; do
    case "$f" in
        *.cpp) build "$TC/mcxx" "${CXXONLY[@]}" "$f" ;;
        *) build "$TC/mcc" "$f" ;;
    esac
done
build env MCXX_STL=1 "$TC/mcxx" "${CXXONLY[@]}" "$TC/cxxrt.cpp"
printf '%s' "${FLAGS[*]}" >"$OUT/flags"
rm -f "$OUT/libnxengine.a"
arm-none-eabi-gcc-ar rcs "$OUT/libnxengine.a" "${OBJS[@]}"
echo "built $OUT/libnxengine.a (${#OBJS[@]} files, $(grep -c 'warning:' "$OUT/build.log" || true) warnings, see build.log)"
