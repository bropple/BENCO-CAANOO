#!/usr/bin/env bash
# Builds the GPU Test app (apps/apps/gputest/): gputest.bin and its menu art.
#   apps/gputest-src/build.sh
#
# Unlike our other programs (static, musl: emu-src/toolchain/mcc), this one is
# linked against the Caanoo's own shared libraries, because GPH's OpenGL ES
# library (libopengles_lite.so) only loads into a glibc program. The libraries
# come from the firmware dump (ROOTFS, default the device backup's rootfs.tar),
# unpacked to a temporary folder for the link only: nothing of GPH's goes into
# the app; the Caanoo loads its own copies when the program starts.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
APP="$HERE/../apps/gputest"
ROOTFS="${ROOTFS:-$HERE/../device backup/dump/rootfs.tar}"
OUT="${OUT:-$APP/gputest.bin}"
mkdir -p "$APP" "$(dirname "$OUT")"
FW=$(mktemp -d)
trap 'rm -rf -- "$FW"' EXIT
tar xf "$ROOTFS" -C "$FW" usr/lib/libopengles_lite.so usr/lib/libglport.so.0 usr/lib/libglport.so.0.0.0 \
    lib/libc.so.6 lib/libc-2.7.so lib/ld-linux.so.3 lib/ld-2.7.so lib/libm.so.6 lib/libm-2.7.so \
    lib/libstdc++.so.6 lib/libstdc++.so.6.0.9 lib/libgcc_s.so.1

# the porting layer's functions are the program's own, and the GL library must
# find them there (glport.c): exported, nothing else
cat >"$FW/dyn.list" <<'EOF'
{ GLESOAL_Initalize; GLESOAL_Finalize; GLESOAL_GetDisplayDirection; GLESOAL_GetWindowSize;
  GLESOAL_SetWindow; GLESOAL_SetDisplayAddress; GLESOAL_SwapBufferCallback;
  GLESOAL_WaitForDisplayAddressPatched; GLESOAL_Sleep; };
EOF
CFLAGS=(-marm -march=armv5te -mtune=arm926ej-s -mfloat-abi=soft -O2 -Wall -Wextra -Wno-unused-parameter
        -ffreestanding -fno-stack-protector -nostdinc -isystem "$(arm-none-eabi-gcc -print-file-name=include)")
arm-none-eabi-gcc "${CFLAGS[@]}" -nostdlib -o "$OUT" \
    "$HERE/start.S" "$HERE/gputest.c" "$HERE/glport.c" \
    -Wl,--dynamic-linker=/lib/ld-linux.so.3 -Wl,--dynamic-list="$FW/dyn.list" \
    -Wl,-rpath-link="$FW/usr/lib:$FW/lib" -Wl,--no-warn-rwx-segments -Wl,-z,noexecstack \
    "$FW/usr/lib/libopengles_lite.so" "$FW/lib/libstdc++.so.6" "$FW/lib/libm.so.6" \
    "$FW/lib/libgcc_s.so.1" "$FW/lib/libc.so.6" "$FW/lib/ld-linux.so.3" -lgcc
arm-none-eabi-strip "$OUT"
# what the Caanoo's loader will be asked for, and the porting layer offered
arm-none-eabi-readelf -d "$OUT" | grep -q 'libopengles_lite.so' || { echo "BAD: no GL library needed"; exit 1; }
n=$(arm-none-eabi-nm -D --defined-only "$OUT" | grep -c ' GLESOAL_' || true)
[ "$n" = 9 ] || { echo "BAD: $n of 9 porting-layer functions exported"; exit 1; }
echo "built $OUT"

[ "$OUT" = "$APP/gputest.bin" ] || exit 0
# menu art: 22x25 icon, 305x57 banner (the menu hides the banner's left ~50 px)
BG='#0b1408'; GREEN='#78b946'; PHOS='#cdeab0'
F20=/usr/share/fonts/misc/ter-u20b.otb
F14=/usr/share/fonts/misc/ter-u14b.otb
magick -size 22x25 xc:"$BG" -fill none -stroke "$GREEN" -strokewidth 2 \
    -draw "polygon 11,4 19,19 3,19" -stroke "$PHOS" -strokewidth 1 -draw "line 11,4 11,19" \
    PNG32:"$APP/gputest.png"
magick -size 305x57 xc:"$BG" -fill "$GREEN" -draw "rectangle 50,0 304,3" \
    -font $F20 -pointsize 20 -fill "$GREEN" -annotate +62+30 'GPU TEST' \
    -font $F14 -pointsize 14 -fill "$PHOS" -annotate +62+48 "times the Caanoo's 3D chip" \
    -depth 8 PNG24:"$APP/title_gputest.png"
