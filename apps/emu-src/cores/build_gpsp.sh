#!/usr/bin/env bash
# Build the libretro gpSP core (GBA, with its ARM recompiler) for the Caanoo, as a
# static library: cores/build/gpsp/libgpsp.a. Sources: cores/gpsp (git clone of
# https://github.com/libretro/gpsp). Flags follow its "miyoo" platform (the same
# ARM926EJ-S CPU) without SMALL_TRANSLATION_CACHE: the Caanoo has the memory.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/gpsp"
OUT="$HERE/build/gpsp${GBA_TAG:+-$GBA_TAG}"   # GBA_TAG, GBA_OPT: a variant build (the benchmark)
TC="$HERE/../toolchain"
mkdir -p "$OUT"
FLAGS=(${GBA_OPT:--O3} -fomit-frame-pointer -ffast-math -DNDEBUG
       -DHAVE_STRINGS_H -DHAVE_STDINT_H -DHAVE_INTTYPES_H -D__LIBRETRO__ -DINLINE=inline
       -DHAVE_DYNAREC -DARM_ARCH -DFRONTEND_SUPPORTS_RGB565
       -I"$SRC/libretro" -I"$SRC/libretro/libretro-common/include" -I"$SRC")
C_SRC=(main.c gba_memory.c savestate.c input.c sound.c cheats.c memmap.c serial.c gbp.c rfu.c
       serial_proto.c libretro/libretro.c gba_cc_lut.c cpu_threaded.c
       libretro/libretro-common/compat/compat_posix_string.c libretro/libretro-common/compat/compat_strl.c
       libretro/libretro-common/compat/fopen_utf8.c libretro/libretro-common/encodings/encoding_utf.c
       libretro/libretro-common/file/file_path.c libretro/libretro-common/file/file_path_io.c
       libretro/libretro-common/streams/file_stream.c libretro/libretro-common/string/stdstring.c
       libretro/libretro-common/time/rtime.c libretro/libretro-common/vfs/vfs_implementation.c)
OBJS=()
build() {   # compiler, source: compile if the object is older than the source
    local o="$OUT/$(echo "$2" | tr / _).o"
    OBJS+=("$o")
    if [ ! -f "$o" ] || [ "$SRC/$2" -nt "$o" ] || [ "$NEWFLAGS" = 1 ]; then
        "$1" "${FLAGS[@]}" -c -o "$o" "$SRC/$2" 2>>"$OUT/build.log" || { tail -30 "$OUT/build.log"; exit 1; }
    fi
}
: >"$OUT/build.log"
# compiler flags changed since the last build: compile everything again
NEWFLAGS=0
[ "$(cat "$OUT/flags" 2>/dev/null)" = "${FLAGS[*]}" ] || NEWFLAGS=1
for f in "${C_SRC[@]}" bios_data.S arm/arm_stub.S; do build "$TC/mcc" "$f"; done
for f in video.cc cpu.cc; do build "$TC/mcxx" "$f"; done
printf '%s' "${FLAGS[*]}" >"$OUT/flags"
rm -f "$OUT/libgpsp.a"
arm-none-eabi-gcc-ar rcs "$OUT/libgpsp.a" "${OBJS[@]}"
echo "built $OUT/libgpsp.a ($(grep -c -E 'warning:' "$OUT/build.log" || true) warnings, see build.log)"
