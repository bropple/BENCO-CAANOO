#!/usr/bin/env bash
# Check a musl-built Caanoo program: its program headers must lie inside a loaded
# segment, because musl reads them at start-up and the Caanoo's kernel (2.6.24)
# does not load anything outside the segments (it crashed, 2026-12-12).
#   toolchain/check_elf.sh PROGRAM...
set -euo pipefail
for f in "$@"; do
    python3 -I - "$f" <<'PY'
import struct, sys
d = open(sys.argv[1], "rb").read()
assert d[:4] == b"\x7fELF" and d[4] == 1, "not a 32-bit ELF"
phoff, = struct.unpack_from("<I", d, 28)
phentsize, phnum = struct.unpack_from("<HH", d, 42)
end = phoff + phentsize * phnum
loads = [struct.unpack_from("<IIIIII", d, phoff + i * phentsize) for i in range(phnum)]
ok = any(t == 1 and off <= phoff and end <= off + filesz for t, off, va, pa, filesz, memsz in loads)
print(("ok  " if ok else "BAD ") + sys.argv[1] + ": program headers " + ("loaded" if ok else "NOT loaded: link with toolchain/caanoo.ld"))
sys.exit(0 if ok else 1)
PY
    # A core's global variable with a C library function's name replaces that
    # function in a static program, and a call to it jumps into data (FCEUmm's
    # "sync" pointer: crashed saving, 2026-12-12). Before stripping only.
    if arm-none-eabi-nm "$f" >/dev/null 2>&1 && [ -n "$(arm-none-eabi-nm "$f" | head -1)" ]; then
        LIBC="$(dirname "$0")/musl-arm/lib/libc.a"
        bad=$(comm -12 <(arm-none-eabi-nm "$f" | awk '$2 ~ /^[BDCRG]$/ {print $3}' | sort -u) \
                       <(arm-none-eabi-nm "$LIBC" 2>/dev/null | awk '$2 ~ /^[TW]$/ {print $3}' | sort -u))
        if [ -n "$bad" ]; then
            echo "BAD $f: variables named like C library functions: $bad"; exit 1
        fi
        echo "ok  $f: no variable takes a C library function's name"
    fi
done
