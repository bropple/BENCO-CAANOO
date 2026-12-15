#!/usr/bin/env bash
# Where the synth spends its time, under qemu (about 8x the Caanoo's speed, so
# only the shares mean much): tools/prof.sh SONG.mid [SOUNDFONT.sf2]
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
SONG="$1"; SF="${2:-$HERE/../apps/bencomidi/TimGM6mb.sf2}"
T=$(mktemp -d "${TMPDIR:-/tmp}/midi-prof.XXXXXX")
trap 'chmod -R u+w -- "$T"; rm -r -- "$T"' EXIT   # the work folder goes when this ends, failed or not (/tmp is RAM)
"$HERE/../emu-src/toolchain/mcc" -O2 -w -I"$HERE/src" -I"$HERE/build" -I"$HERE/third_party/TinySoundFont" \
    -o "$T/prof.elf" "$HERE/tests/prof_render.c" "$HERE/src/synth.c" 2>/dev/null
start=$(date +%s.%N)
qemu-arm-static "$T/prof.elf" "$SF" "$SONG" > "$T/samples.txt"
end=$(date +%s.%N)
arm-none-eabi-nm -n "$T/prof.elf" | grep -i ' [tw] ' > "$T/syms.txt"
python3 -I - "$T/samples.txt" "$T/syms.txt" "$start" "$end" <<'PY'
import bisect, collections, sys
syms = [(int(l.split()[0], 16), l.split()[2]) for l in open(sys.argv[2])]
addrs = [a for a, _ in syms]
fn = lambda pc: syms[bisect.bisect_right(addrs, pc) - 1][1]
c = collections.Counter(fn(int(l.split()[0], 16)) for l in open(sys.argv[1]) if l.strip())
n = sum(c.values())
print("qemu: %.1f s for up to 60 s of song" % (float(sys.argv[4]) - float(sys.argv[3])))
for f, k in c.most_common(15): print("%5.1f%% %s" % (100 * k / n, f))
PY
