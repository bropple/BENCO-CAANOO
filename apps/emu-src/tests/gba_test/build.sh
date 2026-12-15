#!/usr/bin/env bash
# Build test.gba: our own GBA test program (see test.c).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
W=$(mktemp -d "${TMPDIR:-/tmp}/gbatest.XXXXXX")
trap 'chmod -R u+w -- "$W"; rm -r -- "$W"' EXIT   # the work folder goes when this ends, failed or not (/tmp is RAM)
arm-none-eabi-gcc -mcpu=arm7tdmi -marm -O2 -ffreestanding -nostdlib -Wl,-Ttext=0x08000000 \
    -Wl,-e,_start -Wl,--section-start=.text.start=0x08000000 -o "$W/test.elf" "$HERE/start.S" "$HERE/test.c" -lgcc
arm-none-eabi-objcopy -O binary "$W/test.elf" "$HERE/test.gba"
python3 -I - "$HERE/test.gba" <<'PY'
import sys
p = sys.argv[1]; d = bytearray(open(p, "rb").read())
d[0xbd] = (-(sum(d[0xa0:0xbd]) + 0x19)) & 0xff        # header checksum
d += b"\0" * (-len(d) % 4)
open(p, "wb").write(d)
print("built", p, len(d), "bytes")
PY
