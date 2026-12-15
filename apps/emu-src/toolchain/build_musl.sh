#!/usr/bin/env bash
# Build musl (a small modern C library) for the Caanoo: ARMv5TE, soft-float, static.
# The firmware's glibc 2.7 is too old for a modern compiler; programs built with
# this carry their own C library and need nothing from the firmware.
#   emu-src/toolchain/build_musl.sh        -> emu-src/toolchain/musl-arm/
# Downloads musl 1.2.5 once and checks it against its published SHA-256.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
VER=1.2.5
SHA=a9a118bbe84d8764da0ea0d28b3ab3fae8477fc7e4085d90102b8596fc7c75e4
PREFIX="$HERE/musl-arm"
emutls() {   # per-thread __thread variables (emutls.c), the real cache flush (cacheflush.c)
            # and GCC's __sync_* atomics (atomics.c, an archive: only linked when used)
    "$HERE/mcc" -O2 -c -o "$PREFIX/lib/emutls.o" "$HERE/emutls.c" && echo "built $PREFIX/lib/emutls.o"
    "$HERE/mcc" -O2 -c -o "$PREFIX/lib/cacheflush.o" "$HERE/cacheflush.c" && echo "built $PREFIX/lib/cacheflush.o"
    "$HERE/mcc" -O2 -fno-builtin -c -o "$PREFIX/lib/atomics.o" "$HERE/atomics.c" &&
        rm -f "$PREFIX/lib/libsync.a" && arm-none-eabi-ar rcs "$PREFIX/lib/libsync.a" "$PREFIX/lib/atomics.o" &&
        echo "built $PREFIX/lib/libsync.a"
}
if [ -f "$PREFIX/lib/libc.a" ]; then
    echo "musl already built in $PREFIX"
    if [ "$HERE/emutls.c" -nt "$PREFIX/lib/emutls.o" ] || [ ! -f "$PREFIX/lib/cacheflush.o" ] ||
       [ "$HERE/cacheflush.c" -nt "$PREFIX/lib/cacheflush.o" ] || [ ! -f "$PREFIX/lib/libsync.a" ] ||
       [ "$HERE/atomics.c" -nt "$PREFIX/lib/libsync.a" ]; then emutls; fi
    exit 0
fi
W=$(mktemp -d "${TMPDIR:-/tmp}/caanoo-musl.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$W"; rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
mkdir -p "$W/src" "$W/build"
TAR="$HERE/musl-$VER.tar.gz"
[ -f "$TAR" ] || curl -sSfL -o "$TAR" "https://musl.libc.org/releases/musl-$VER.tar.gz"
echo "$SHA  $TAR" | sha256sum -c --quiet
tar -xzf "$TAR" -C "$W/src"
cd "$W/build"
CC=arm-none-eabi-gcc AR=arm-none-eabi-ar RANLIB=arm-none-eabi-ranlib \
CFLAGS='-marm -march=armv5te -mtune=arm926ej-s -mfloat-abi=soft -fno-short-enums -O2' \
    "$W/src/musl-$VER/configure" --target=arm-linux-musleabi --prefix="$PREFIX" --disable-shared >"$W/configure.log"
make -j"$(nproc)" AR=arm-none-eabi-ar RANLIB=arm-none-eabi-ranlib >"$W/make.log" 2>&1 || { tail -20 "$W/make.log"; exit 1; }
make install AR=arm-none-eabi-ar RANLIB=arm-none-eabi-ranlib >"$W/install.log"
echo "musl $VER built in $PREFIX"
emutls
