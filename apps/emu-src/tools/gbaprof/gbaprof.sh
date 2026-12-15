#!/usr/bin/env bash
# Which GBA code a game runs, for finding its idle loop (cores/gpsp/gba_over.h):
# builds gpSP for the PC with its interpreter and a counter on every instruction
# (harness.c), then runs ROM for FRAMES frames. Arguments and INPUT/SHOTS as in
# harness.c. Shots land in OUTDIR (default: the current folder).
#   tools/gbaprof/gbaprof.sh ROM FRAMES [FROM TO]
# Its build folder goes in ${TMPDIR:-/tmp} and is deleted at the end; KEEP=1
# keeps it. DRC=1 runs the Caanoo's build (with the recompiler) under qemu
# instead, counting RAM translation flushes. The ROM is only read: nothing is copied out of it.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
G="$HERE/../../cores/gpsp"
[ $# -ge 2 ] || { echo "usage: $0 ROM FRAMES [FROM TO]"; exit 1; }
ROM="$(realpath "$1")"; shift
OUTDIR="$(realpath "${OUTDIR:-.}")"
W=$(mktemp -d "${TMPDIR:-/tmp}/gbaprof.XXXXXX")
[ "${KEEP:-0}" = 1 ] && echo "work folder $W (kept)" || trap 'rm -r -- "$W"' EXIT

# DRC=1: the Caanoo build instead (cores/build/gpsp/libgpsp.a, its recompiler),
# under qemu: RAM flushes and code translated, per 60 frames
if [ "${DRC:-0}" = 1 ]; then
    QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
    bash "$HERE/../../cores/build_gpsp.sh" >/dev/null
    "$HERE/../../toolchain/mcc" -O2 -DDRC -Wl,--wrap=block_lookup_address_arm \
        -Wl,--wrap=block_lookup_address_thumb -Wl,--wrap=block_lookup_address_dual -I"$G/libretro/libretro-common/include" -o "$W/run" \
        "$HERE/harness.c" "$HERE/../../cores/build/gpsp/libgpsp.a" >"$W/build.log" 2>&1 || { cat "$W/build.log"; exit 1; }
    cd "$OUTDIR" && "$QEMU" -cpu arm926 -r 2.6.24 "$W/run" "$ROM" "$@"
    exit
fi

python3 -I - "$G/cpu.cc" "$W/cpu.cc" <<'PY'
import sys
s = open(sys.argv[1]).read()
hook = 'if (reg[REG_PC] == idle_loop_target_pc && cycles_remaining > 0)'
assert s.count(hook) == 2, 'cpu.cc changed: the hook point is gone'
s = s.replace(hook, 'gbaprof_hit(reg[REG_PC]);\n       ' + hook)
s = 'extern "C" void gbaprof_hit(unsigned int pc);\n' + s
open(sys.argv[2], 'w').write(s)
PY
FLAGS=(-O2 -g -w -DNDEBUG -DHAVE_STRINGS_H -DHAVE_STDINT_H -DHAVE_INTTYPES_H -D__LIBRETRO__ -DINLINE=inline
       -DFRONTEND_SUPPORTS_RGB565 -I"$G/libretro" -I"$G/libretro/libretro-common/include" -I"$G")
L=libretro/libretro-common
mkdir -p "$W/o"
for f in main.c gba_memory.c savestate.c input.c sound.c cheats.c memmap.c serial.c gbp.c rfu.c serial_proto.c \
         libretro/libretro.c gba_cc_lut.c $L/compat/compat_posix_string.c $L/compat/compat_strl.c \
         $L/compat/fopen_utf8.c $L/encodings/encoding_utf.c $L/file/file_path.c $L/file/file_path_io.c \
         $L/streams/file_stream.c $L/string/stdstring.c $L/time/rtime.c $L/vfs/vfs_implementation.c bios_data.S; do
    gcc "${FLAGS[@]}" -c -o "$W/o/$(echo "$f" | tr / _).o" "$G/$f" &
done
g++ "${FLAGS[@]}" -c -o "$W/o/video.o" "$G/video.cc" &
g++ "${FLAGS[@]}" -c -o "$W/o/cpu.o" "$W/cpu.cc" &
gcc "${FLAGS[@]}" -c -o "$W/o/harness.o" "$HERE/harness.c" &
wait
g++ -o "$W/run" "$W"/o/*.o -lm
cd "$OUTDIR" && "$W/run" "$ROM" "$@"
