#!/usr/bin/env bash
# Builds the PS1 emulator's GPU helper: game/emu/bin/ps1gpu.bin (p1gl.h,
# ps1gpu.c). Like gputest (gputest-src/build.sh, which says why), it's linked
# against the Caanoo's own glibc and GPH's OpenGL ES library, unpacked from the
# firmware dump to a temporary folder for the link only; it uses gputest's
# declarations (glapi.h), start code and porting layer (glport.c).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
GT="$HERE/../../gputest-src"
APP="$HERE/../../game/emu/bin"
ROOTFS="${ROOTFS:-$HERE/../../device backup/dump/rootfs.tar}"
OUT="${OUT:-$APP/ps1gpu.bin}"
mkdir -p "$(dirname "$OUT")"
FW=$(mktemp -d)
trap 'rm -rf -- "$FW"' EXIT
tar xf "$ROOTFS" -C "$FW" usr/lib/libopengles_lite.so usr/lib/libglport.so.0 usr/lib/libglport.so.0.0.0 \
    lib/libc.so.6 lib/libc-2.7.so lib/ld-linux.so.3 lib/ld-2.7.so lib/libm.so.6 lib/libm-2.7.so \
    lib/libstdc++.so.6 lib/libstdc++.so.6.0.9 lib/libgcc_s.so.1
cat >"$FW/dyn.list" <<'EOF'
{ GLESOAL_Initalize; GLESOAL_Finalize; GLESOAL_GetDisplayDirection; GLESOAL_GetWindowSize;
  GLESOAL_SetWindow; GLESOAL_SetDisplayAddress; GLESOAL_SwapBufferCallback;
  GLESOAL_WaitForDisplayAddressPatched; GLESOAL_Sleep; };
EOF
CFLAGS=(-marm -march=armv5te -mtune=arm926ej-s -mfloat-abi=soft -O2 -Wall -Wextra -Wno-unused-parameter
        -ffreestanding -fno-stack-protector -nostdinc -isystem "$(arm-none-eabi-gcc -print-file-name=include)")
arm-none-eabi-gcc "${CFLAGS[@]}" -nostdlib -o "$OUT" \
    "$GT/start.S" "$HERE/ps1gpu.c" "$GT/glport.c" \
    -Wl,--dynamic-linker=/lib/ld-linux.so.3 -Wl,--dynamic-list="$FW/dyn.list" \
    -Wl,-rpath-link="$FW/usr/lib:$FW/lib" -Wl,--no-warn-rwx-segments -Wl,-z,noexecstack \
    "$FW/usr/lib/libopengles_lite.so" "$FW/lib/libstdc++.so.6" "$FW/lib/libm.so.6" \
    "$FW/lib/libgcc_s.so.1" "$FW/lib/libc.so.6" "$FW/lib/ld-linux.so.3" -lgcc
arm-none-eabi-strip "$OUT"
arm-none-eabi-readelf -d "$OUT" | grep -q 'libopengles_lite.so' || { echo "BAD: no GL library needed"; exit 1; }
n=$(arm-none-eabi-nm -D --defined-only "$OUT" | grep -c ' GLESOAL_' || true)
[ "$n" = 9 ] || { echo "BAD: $n of 9 porting-layer functions exported"; exit 1; }
echo "built $OUT"
