#!/usr/bin/env bash
# ps1run.sh NAME RENDER(0/1) FRAMES SHOTS [events-file]: Mega Man Legends (the
# user's own disc, my-games/roms/ps1, never published) under qemu, for the PS1
# renderer work (2026-12-14). RENDER 1: the GPU renderer, 0: software. Dumps
# the frames in SHOTS (RETRO_SHOTS) to $OUT/run_NAME/dump. FSKIP: frameskip
# (default 1). BENCH=1 starts from the save state in slot 3
# (my-games/saves/ps1/legends.st3) with RETRO_BENCH=3. Button scripts in
# ps1_events/: ev_legends (through the start), ev_load1 (loading slot 1),
# ev_shot (a screenshot). OUT: default /tmp/ps1run (RAM: remove when done).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${OUT:-${TMPDIR:-/tmp}/ps1run}"
BIN="$HERE/../../game/emu/bin/ps1.bin"
GAME="$HERE/../../../my-games/roms/ps1"
ST3="$HERE/../../../my-games/saves/ps1/legends.st3"
QEMU="$(command -v qemu-arm-static || command -v qemu-arm)"
d=$OUT/run_$1
rm -rf -- "$d"; mkdir -p "$d/roms/ps1" "$d/dump" "$d/config" "$d/bios" "$d/saves/ps1"
for f in "$GAME"/*; do ln -s "$f" "$d/roms/ps1/"; done
printf 'renderer=%s\nbios=1\nfps=0\nsync=2\nframeskip=%s\n' "$2" "${FSKIP:-1}" >"$d/config/settings_ps1.cfg"
bench=()
if [ "${BENCH:-0}" = 1 ]; then cp "$ST3" "$d/saves/ps1/legends.st3"; bench=(RETRO_BENCH=3); fi
ev="${5:-}"
if [ -n "$ev" ] && [ ! -f "$ev" ] && [ -f "$HERE/ps1_events/$ev" ]; then ev="$HERE/ps1_events/$ev"; fi
if [ -n "$ev" ]; then cp "$ev" "$d/ev"; else : >"$d/ev"; fi
cd "$d"
ulimit -c 0
t0=$(date +%s)
env ${bench[@]+"${bench[@]}"} RETRO_ROOT="$d" RETRO_FB="$d/fb" RETRO_EV="$d/ev" RETRO_DSP=/dev/null RETRO_FRAMES=$3 \
  RETRO_DUMP="$d/dump" RETRO_SHOTS=$4 PS1GL_SOFT=${PS1GL_SOFT:-1} timeout 3000 "$QEMU" -cpu arm926 -r 2.6.24 "$BIN" \
  "$d/roms/ps1/legends.ccd" >"$d/out.txt" 2>"$d/log.txt" || echo "exit $?"
echo "took $(( $(date +%s) - t0 )) s"
