#!/usr/bin/env bash
# Build the libretro Gambatte core (Game Boy, Game Boy Color) for the Caanoo, as a
# static library: cores/build/gambatte/libgambatte.a. Sources: cores/gambatte (git
# clone of https://github.com/libretro/gambatte-libretro). Flags follow its "miyoo"
# platform (the same ARM926EJ-S CPU: -DDINGUX, 16-bit color). It's C++: compiled
# with mcxx and libstdc++'s headers (MCXX_STL=1) over musl, and the few pieces of
# the C++ library it needs come from toolchain/cxxrt.cpp.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/gambatte"
OUT="$HERE/build/gambatte"
TC="$HERE/../toolchain"
mkdir -p "$OUT"
L="libgambatte/libretro-common"
FLAGS=(-O2 -fomit-frame-pointer -ffast-math -DNDEBUG -D__LIBRETRO__ -DINLINE=inline
       -DHAVE_STDINT_H -DHAVE_INTTYPES_H -DVIDEO_RGB565 -DDINGUX
       -I"$SRC/libgambatte/src" -I"$SRC/libgambatte/include" -I"$SRC/common"
       -I"$SRC/common/resample" -I"$SRC/libgambatte/libretro" -I"$SRC/$L/include")
C_SRC=(libgambatte/libretro/gambatte_log.c libgambatte/libretro/blipper.c
       libgambatte/libretro/cc_resampler.c
       $L/compat/compat_posix_string.c $L/compat/compat_snprintf.c $L/compat/compat_strcasestr.c
       $L/compat/compat_strl.c $L/compat/fopen_utf8.c $L/encodings/encoding_utf.c
       $L/file/file_path.c $L/file/file_path_io.c $L/streams/file_stream.c
       $L/streams/file_stream_transforms.c $L/string/stdstring.c $L/time/rtime.c
       $L/vfs/vfs_implementation.c)
CXX_SRC=()
UNITS=(bootloader cpu gambatte initstate interrupter interruptrequester gambatte-memory sound
       statesaver tima video video_libretro mem/cartridge mem/cartridge_libretro mem/huc3
       mem/memptrs mem/rtc sound/channel1 sound/channel2 sound/channel3 sound/channel4
       sound/duty_unit sound/envelope_unit sound/length_counter video/ly_counter
       video/lyc_irq video/next_m0_time video/ppu video/sprite_mapper)
for f in "${UNITS[@]}"; do CXX_SRC+=("libgambatte/src/$f.cpp"); done
CXX_SRC+=(libgambatte/libretro/libretro.cpp)
OBJS=()
NEWEST_H=$(find "$SRC/libgambatte" "$TC/caanoo_stl.h" -name '*.h' -newer "$OUT/flags" 2>/dev/null | head -1 || true)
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
for f in "${C_SRC[@]}"; do build "$TC/mcc" "$SRC/$f"; done
for f in "${CXX_SRC[@]}"; do build env MCXX_STL=1 "$TC/mcxx" "$SRC/$f"; done
build env MCXX_STL=1 "$TC/mcxx" "$TC/cxxrt.cpp"
printf '%s' "${FLAGS[*]}" >"$OUT/flags"
rm -f "$OUT/libgambatte.a"
arm-none-eabi-gcc-ar rcs "$OUT/libgambatte.a" "${OBJS[@]}"
echo "built $OUT/libgambatte.a ($(grep -c 'warning:' "$OUT/build.log" || true) warnings, see build.log)"
