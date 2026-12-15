#!/usr/bin/env bash
# Checks the GPU Test program under qemu, with the Caanoo's own loader and
# libraries from the firmware dump (no 3D engine here, so no GL is run):
#   - it starts, every symbol found (LD_BIND_NOW: all resolved before main);
#   - the GL library's porting-layer calls go to our functions (glport.c), not
#     to GPH's libglport (the loader's bindings, LD_DEBUG);
#   - the tile writers, the assembly one too, agree with the table writer;
#   - the results screen (--selftest, made-up numbers) is drawn (PNG=file.png
#     keeps a picture of it).
#   apps/gputest-src/test.sh   (keeps its folder only on failure)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOTFS="${ROOTFS:-$HERE/../device backup/dump/rootfs.tar}"
BIN="${BIN:-$HERE/../apps/gputest/gputest.bin}"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
W=$(mktemp -d)
ok=0
# the firmware's folders unpack read-only: writable again before removing
trap '[ $ok = 1 ] && { chmod -R u+w -- "$W"; rm -rf -- "$W"; } || echo "kept $W"' EXIT
mkdir -p "$W/root"
tar xf "$ROOTFS" -C "$W/root" lib usr/lib
set +e
fail=0
check() { if [ "$1" = 0 ]; then echo "ok  $2"; else echo "BAD $2"; fail=1; fi; }

LD_BIND_NOW=1 LD_DEBUG=bindings "$QEMU" -L "$W/root" "$BIN" --selftest "$W/results.ppm" >"$W/out.txt" 2>"$W/bind.txt"
check $? "starts with the firmware's loader, every symbol found"
grep -q 'selftest: wrote' "$W/out.txt"; check $? "draws the results screen"
grep -q 'writers agree' "$W/out.txt"; check $? "the texture writers (C and assembly) put every texel where the layout says"
for f in GLESOAL_Initalize GLESOAL_Finalize GLESOAL_SwapBufferCallback GLESOAL_WaitForDisplayAddressPatched; do
    grep -E "libopengles_lite.so .*to .*gputest.bin.*\`$f'" "$W/bind.txt" >/dev/null
    check $? "the GL library calls our $f"
done
! grep -E "to .*libglport.so.0 .*\`GLESOAL_" "$W/bind.txt" >/dev/null
check $? "nothing goes to GPH's porting layer"
[ -n "${PNG:-}" ] && magick "$W/results.ppm" "$PNG"
[ $fail = 0 ] && { ok=1; echo "ALL OK"; } || { echo "FAILED"; exit 1; }
