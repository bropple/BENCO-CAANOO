#!/usr/bin/env bash
# Turn an emulator log's "profile top:" line into time per function.
#   tools/profile.sh log.txt [cores/build/snes.elf]
# The elf must be the unstripped copy of the very build that wrote the log.
set -euo pipefail
LOG=$1
ELF=${2:-"$(cd "$(dirname "$0")/.." && pwd)/cores/build/snes.elf"}
total=$(grep -o -E '^profile: [0-9]+' "$LOG" | tail -1 | awk '{print $2}')
grep -E '^profile top:' "$LOG" | tail -1 | tr ' ' '\n' | grep ':' | grep -v top | while IFS=: read -r a n; do
    f=$(arm-none-eabi-addr2line -f -e "$ELF" "0x$a" | head -1)
    echo "$n $f"
done | awk -v t="$total" '{s[$2]+=$1; all+=$1} END {for (f in s) printf "%5.1f%%  %s\n", 100*s[f]/t, f; printf "%5.1f%%  (the top blocks, of %d samples)\n", 100*all/t, t}' | sort -rn
