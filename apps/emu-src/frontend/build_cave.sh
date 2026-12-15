#!/usr/bin/env bash
# Build the Cave Story player for the Caanoo: frontend/retro.c (-DCORE_CAVE) + the
# NXEngine core, one static program, into apps/game/emu/bin/cave.bin (BENCO Emulators).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TC="$HERE/../toolchain"
CORE="$HERE/../cores"
APP="$HERE/../../game/emu/bin"            # the programs: game/emu/bin/ on the card
bash "$TC/build_musl.sh" >/dev/null
bash "$CORE/build_nxengine.sh"
mkdir -p "$APP"
# the whole library: the enemies' AI (ai/*.cpp) registers itself from static
# constructors that nothing calls by name, so a plain link left it all out and
# every enemy stood still (the user, on the device, 2026-12-14)
LOG=$(mktemp)
if ! "$TC/mcc" -O2 -Wall -DCORE_CAVE -I"$CORE/nxengine/nxengine/libretro/libretro-common/include" \
        -o "$APP/cave.bin" "$HERE/retro.c" \
        -Wl,--whole-archive "$CORE/build/nxengine/libnxengine.a" -Wl,--no-whole-archive >"$LOG" 2>&1; then
    cat "$LOG"; rm -f "$LOG"; exit 1
fi
grep -v -E 'variable-size enums|GNU-stack|deprecated' "$LOG" || true
rm -f "$LOG"
"$TC/check_elf.sh" "$APP/cave.bin"
cp "$APP/cave.bin" "$CORE/build/cave.elf"    # unstripped: crash addresses -> addr2line
arm-none-eabi-strip "$APP/cave.bin"
ls -la "$APP/cave.bin"
