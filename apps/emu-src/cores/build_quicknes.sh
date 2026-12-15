#!/usr/bin/env bash
# Build the libretro QuickNES core (NES) for the Caanoo, as a static library:
# cores/build/quicknes/libquicknes.a. Sources: cores/quicknes (git clone of
# https://github.com/libretro/QuickNES_Core). Flags follow its "miyoo" platform
# (the same ARM926EJ-S CPU: -DNO_UNALIGNED_ACCESS, no RTTI or exceptions), -O2
# as the other cores. It's C++: compiled with mcxx and libstdc++'s headers
# (MCXX_STL=1) over musl, the C++ library's few pieces from toolchain/cxxrt.cpp.
# Chosen over FCEUmm for speed: 2.4x fewer instructions a frame in Super Mario
# Bros. 3 (cachegrind, 2026-12-13); FCEUmm stays for what QuickNES can't load.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/quicknes"
OUT="$HERE/build/quicknes"
TC="$HERE/../toolchain"
mkdir -p "$OUT"
FLAGS=(-O2 -fomit-frame-pointer -ffast-math -DNDEBUG -D__LIBRETRO__ -DNO_UNALIGNED_ACCESS
       -fno-rtti -fno-exceptions -Wno-narrowing -Wno-multichar -Wno-deprecated-enum-enum-conversion
       -I"$SRC" -I"$SRC/nes_emu" -I"$SRC/libretro" -I"$SRC/libretro/libretro-common/include")
mapfile -t CXX_SRC < <(grep -o 'nes_emu/[A-Za-z0-9_/]*\.cpp\|libretro/libretro\.cpp' "$SRC/Makefile.common" | sort -u)
OBJS=()
NEWEST_H=$(find "$SRC" "$TC/caanoo_stl.h" \( -name '*.h' -o -name '*.hpp' \) -newer "$OUT/flags" 2>/dev/null | head -1 || true)
NEWFLAGS=0
[ "$(cat "$OUT/flags" 2>/dev/null)" = "${FLAGS[*]}" ] || NEWFLAGS=1
build() {   # compiler..., source: compile if the object is older than the source
    local s="${@: -1}"; local o="$OUT/$(echo "${s#$SRC/}" | tr / _).o"
    OBJS+=("$o")
    if [ ! -f "$o" ] || [ "$s" -nt "$o" ] || [ -n "$NEWEST_H" ] || [ "$NEWFLAGS" = 1 ]; then
        "${@:1:$#-1}" "${FLAGS[@]}" -c -o "$o" "$s" 2>>"$OUT/build.log" || { tail -30 "$OUT/build.log"; exit 1; }
    fi
}
: >"$OUT/build.log"
for f in "${CXX_SRC[@]}"; do build env MCXX_STL=1 "$TC/mcxx" "$SRC/$f"; done
build env MCXX_STL=1 "$TC/mcxx" "$TC/cxxrt.cpp"
printf '%s' "${FLAGS[*]}" >"$OUT/flags"
rm -f "$OUT/libquicknes.a"
arm-none-eabi-gcc-ar rcs "$OUT/libquicknes.a" "${OBJS[@]}"
echo "built $OUT/libquicknes.a (${#CXX_SRC[@]} files, $(grep -c 'warning:' "$OUT/build.log" || true) warnings, see build.log)"
