#!/usr/bin/env bash
# Build the device tests into the System Test app (apps/apps/systest/):
#   kdiag.bin   no C library: aux vector, sound devices, kuser helper version
#   systest.bin musl: memory, clock, threads/TLS, generated code, devices, speed
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
RT="$HERE/../../matchfiled-src/src"
APP="$HERE/../../apps/systest"
mkdir -p "$APP"
arm-none-eabi-gcc -marm -march=armv5te -mtune=arm926ej-s -mfloat-abi=soft -O2 -ffreestanding \
    -fno-unwind-tables -fno-asynchronous-unwind-tables -nostdlib -static -Wl,-e,_start \
    -o "$APP/kdiag.bin" "$RT/rt.c" "$HERE/kdiag.c" -lgcc
# (the linker's three known warnings are hidden; a failed build stops here)
if ! "$HERE/../toolchain/mcc" -O2 -Wall -o "$APP/systest.bin" "$HERE/systest.c" >"$APP/.build.log" 2>&1; then
    cat "$APP/.build.log"; rm -f "$APP/.build.log"; exit 1
fi
grep -v -E 'variable-size enums|GNU-stack|deprecated' "$APP/.build.log" || true
rm -f "$APP/.build.log"
# the flush must really be called: GCC silently drops it otherwise, and qemu can't tell
n=$(arm-none-eabi-objdump -d "$APP/systest.bin" | grep -c -E 'bl.*<(caanoo_clear_cache|__clear_cache)>' || true)
[ "$n" -ge 2 ] || { echo "BAD: systest calls the cache flush $n times, want 2"; exit 1; }
echo "ok  systest calls the cache flush $n times"
arm-none-eabi-strip "$APP/kdiag.bin" "$APP/systest.bin"
"$HERE/../toolchain/check_elf.sh" "$APP/systest.bin"
echo "built $APP/kdiag.bin and systest.bin"
