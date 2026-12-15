#!/usr/bin/env bash
# Build the libretro FCEUmm core (NES, Famicom, Famicom Disk System) for the
# Caanoo, as a static library: cores/build/fceumm/libfceumm.a. Sources:
# cores/fceumm (git clone of https://github.com/libretro/libretro-fceumm). Its
# file list and flags come from its own Makefile.libretro, "miyoo" platform (the
# same ARM926EJ-S CPU), less -fPIC (one static program); the objects go to
# build/, not next to the sources as its Makefile puts them.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/fceumm"
OUT="$HERE/build/fceumm"
TC="$HERE/../toolchain"
mkdir -p "$OUT"
mk() { make -s -C "$SRC" -f Makefile.libretro platform=miyoo STATIC_LINKING=0 "print-$1" | sed "s/^$1=//"; }
read -r -a C_SRC <<<"$(mk SOURCES_C)"
FLAGS=()
# its GIT_VERSION has a space inside quotes, which splits: dropped, set below
for f in $(mk CFLAGS) $(mk INCFLAGS); do
    case "$f" in -fPIC|*'"'*) ;; -I*) FLAGS+=("-I$SRC/${f#-I}");; *) FLAGS+=("$f");; esac
done
FLAGS+=(-DGIT_VERSION="\"$(git -C "$SRC" rev-parse --short HEAD)\"" -Wno-missing-prototypes -Wno-sign-compare)
OBJS=()
NEWFLAGS=0
[ "$(cat "$OUT/flags" 2>/dev/null)" = "${FLAGS[*]}" ] || NEWFLAGS=1
NEWEST_H=$(find "$SRC/src" -name '*.h' -newer "$OUT/flags" 2>/dev/null | head -1 || true)
: >"$OUT/build.log"
python3 -I "$HERE/fix_fceumm.py" "$SRC/src" "$OUT/patched"   # ppu.c, fceu.c, x6502.c, for the ARM926
compile() {   # source: compile if the object is older than the source
    local s="$SRC/$1" o="$OUT/$(echo "$1" | tr / _).o"
    case "$1" in src/ppu.c|src/fceu.c|src/x6502.c) s="$OUT/patched/${1#src/}";; esac
    if [ ! -f "$o" ] || [ "$s" -nt "$o" ] || [ -n "$NEWEST_H" ] || [ "$NEWFLAGS" = 1 ]; then
        local extra=()
        # jyasic.c's global function pointer "sync" takes the place of the C
        # library's sync() in one static program: the frontend's save then
        # jumped into it (Zelda II, qemu, 2026-12-12)
        case "$1" in src/boards/jyasic.c) extra=(-Dsync=jyasic_sync);; esac
        "$TC/mcc" "${FLAGS[@]}" "${extra[@]}" -c -o "$o" "$s" 2>>"$OUT/build.log.$BASHPID" || { echo "FAILED $1" >>"$OUT/build.log.$BASHPID"; return 1; }
    fi
}
export -f compile; export SRC OUT TC NEWEST_H NEWFLAGS
# FLAGS is an array: passed through a file for the parallel compiles
printf '%s\n' "${FLAGS[@]}" >"$OUT/flags.list"
for f in "${C_SRC[@]}"; do OBJS+=("$OUT/$(echo "$f" | tr / _).o"); done
if ! printf '%s\n' "${C_SRC[@]}" | xargs -P "$(nproc)" -I{} bash -c 'mapfile -t FLAGS <"$OUT/flags.list"; compile "$1"' _ {}; then
    cat "$OUT"/build.log.* >>"$OUT/build.log" 2>/dev/null; rm -f "$OUT"/build.log.*
    grep -B2 -A8 -E 'error|FAILED' "$OUT/build.log" | head -40; exit 1
fi
cat "$OUT"/build.log.* >>"$OUT/build.log" 2>/dev/null || true; rm -f "$OUT"/build.log.*
printf '%s' "${FLAGS[*]}" >"$OUT/flags"
rm -f "$OUT/libfceumm.a"
arm-none-eabi-gcc-ar rcs "$OUT/libfceumm.a" "${OBJS[@]}"
echo "built $OUT/libfceumm.a (${#C_SRC[@]} files, $(grep -c 'warning:' "$OUT/build.log" || true) warnings, see build.log)"
