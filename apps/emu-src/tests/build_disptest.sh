#!/usr/bin/env bash
# Build the display test (tests/disptest.c) into the Display Test app
# (apps/apps/disptest/): the video layer's hardware scaling against the
# emulators' software scaler. Its .gpe and .ini are in the app folder already.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
APP="$HERE/../../apps/disptest"
mkdir -p "$APP"
LOG=$(mktemp)
trap 'rm -f -- "$LOG"' EXIT
if ! "$HERE/../toolchain/mcc" -O2 -Wall -o "$APP/disptest.bin" "$HERE/disptest.c" >"$LOG" 2>&1; then
    cat "$LOG"; exit 1
fi
grep -v -E 'variable-size enums|GNU-stack|deprecated' "$LOG" || true
"$HERE/../toolchain/check_elf.sh" "$APP/disptest.bin"
arm-none-eabi-strip "$APP/disptest.bin"
echo "built $APP/disptest.bin"
