#!/usr/bin/env bash
# Profile-guided builds of the GBA and SNES emulators (2026-12-13).
#
#   tools/pgo.sh gen gba|snes        the profile-collecting build: GCC counts
#                                    every branch while it plays (slower)
#   tools/pgo.sh use gba|snes DIR    the counts (.gcda files) from DIR, then the
#                                    build GCC lays out with them
#
# Both write cores/build/pgo-<sys>/<sys>_pgo.bin; the core's objects are in
# cores/build/<core>-pgo/. The counts are written on the Caanoo by the Emu
# Training app (apps/apps/emutrain): GCOV_PREFIX points libgcov at the SD card and
# GCOV_PREFIX_STRIP=64 drops the build machine's folders, so every file lands
# flat in one folder under its object's name. Only numbers: no game data.
# Why: the Caanoo's ARM926 has no branch prediction (a taken branch costs a
# pipeline refill) and 16 KB of instruction cache; GCC with real counts makes
# the hot paths fall through and keeps them together.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$HERE/.."
MODE=${1:?gen or use}; SYS=${2:?gba or snes}
case "$SYS" in
    gba) CORE=gpsp; TAGVAR=GBA_TAG; OPTVAR=GBA_OPT;;
    snes) CORE=snes9x2002; TAGVAR=SNES_TAG; OPTVAR=SNES_OPT;;
    *) echo "gba or snes"; exit 1;;
esac
OBJ="$ROOT/cores/build/$CORE-pgo"          # the core's objects (and its .gcda)
OUTDIR="$ROOT/cores/build/pgo-$SYS"        # the program (and the frontend's .gcda)
mkdir -p "$OUTDIR" "$OBJ"
rm -f "$OBJ"/*.gcda "$OUTDIR"/*.gcda       # counts from an earlier round (or a test run) never mix in
BASE="-O2 -flto"
case "$MODE" in
    gen)
        GCOV=$(arm-none-eabi-gcc -marm -march=armv5te -mfloat-abi=soft -print-file-name=libgcov.a)
        OPT="$BASE -fprofile-generate -fprofile-update=single"
        EXTRA="-DPGO_GEN $GCOV"
        ;;
    use)
        DIR=${3:?the folder of .gcda files}
        n=0
        for f in "$DIR"/*.gcda; do
            [ -f "$f" ] || continue
            case "$(basename "$f")" in
                ${SYS}_pgo.bin-*) cp "$f" "$OUTDIR/";;
                *) cp "$f" "$OBJ/";;
            esac
            n=$((n + 1))
        done
        [ "$n" -gt 0 ] || { echo "no .gcda files in $DIR"; exit 1; }
        echo "$n count files from $DIR"
        # -Wno-missing-profile: units the games never ran (a chip no game used)
        # -Wno-coverage-mismatch: a function changed since the counting build
        # (Fast sound, 2026-12-13) is built without counts instead of failing
        OPT="$BASE -fprofile-use -fprofile-partial-training -Wno-missing-profile -Wno-coverage-mismatch"
        EXTRA="-DPGO_GEN $HERE/pgo_stub.c"   # the same source as gen; see pgo_stub.c
        ;;
    *) echo "gen or use"; exit 1;;
esac
rm -f "$OUTDIR/${SYS}_pgo.bin"
env "$TAGVAR=pgo" "$OPTVAR=$OPT" OUTDIR="$OUTDIR" FRONT_EXTRA="$EXTRA" \
    bash "$ROOT/frontend/build_$SYS.sh" 2>&1 | grep -v -E 'lto-wrapper|register range not in ascending order|ltrans.s:'
ls -la "$OUTDIR/${SYS}_pgo.bin"
