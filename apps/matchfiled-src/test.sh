#!/usr/bin/env bash
# Plays MATCH FILED under qemu-arm with scripted input: the real ARM binary,
# with the screen, buttons and sound pointed at files (see src/plat.h).
#   apps/matchfiled-src/test.sh [OUT_DIR]
# Leaves screenshots (PNG) in OUT_DIR, default a fresh folder in $TMPDIR.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
BIN="$HERE/../game/matchfiled/matchfiled.bin"
T="${1:-$(mktemp -d "${TMPDIR:-/tmp}/matchfiled-test.XXXXXX")}"
mkdir -p "$T"
if [ -z "${1:-}" ]; then   # its own folder: kept only on a failure (or KEEP=1); /tmp is RAM and fills
    trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$T"; rm -r -- "$T"; else echo "test folder kept: $T"; fi' EXIT
fi
pass=0 fail=0
ok() { if eval "$2"; then echo "ok   $1"; pass=$((pass + 1)); else echo "FAIL $1"; fail=$((fail + 1)); fi; }

# events: frame type code value  (type 1 key, 3 stick axis)
python3 - "$T/ev.bin" <<'PY'
import struct, sys
A, X, HOME, HELP, R = 288, 291, 294, 296, 293
ev = []
def key(f, code, dur=2):
    ev.append((f, 1, code, 1)); ev.append((f + dur, 1, code, 0))
def stick(f, x):
    ev.append((f, 3, 0, x))
key(5, HELP); key(25, HELP)          # help on and off
key(40, A)                            # start
key(60, X)                            # laser sight on
f = 80
aims = [60, 200, 128, 40, 230, 128, 90, 170]
for i in range(400):                  # aim, then fire, until the game ends
    stick(f, aims[i % len(aims)]); stick(f + 12, 128)
    key(f + 20, A)
    f += 60
open(sys.argv[1], "wb").write(b"".join(struct.pack("<IIHHi", e[0], 0, e[1], e[2], e[3]) for e in sorted(ev)))
print("last scripted frame", f)
PY
FRAMES=${FRAMES:-26000}
: >"$T/fb.raw"
start=$(date +%s)
(cd "$T" && env -i MF_TEST=$FRAMES MF_FB="$T/fb.raw" MF_EV="$T/ev.bin" MF_DSP="$T/snd.raw" MF_DUMP="$T" \
    MF_SHOTS=10,50,70,400,1500,3000 MF_SEED=7 qemu-arm-static "$BIN" >"$T/log.txt" 2>&1)
rc=$?
echo "ran $FRAMES frames in $(( $(date +%s) - start )) s"
ok "exits cleanly" '[ $rc = 0 ]'
ok "sound: one frame of samples per frame" '[ "$(stat -c %s "$T/snd.raw")" = $((FRAMES * 22050 / 60 * 2)) ]'
ok "sound is not silent" 'python3 -c "import sys,struct; d=open(sys.argv[1],\"rb\").read(); s=struct.unpack(\"<%dh\"%(len(d)//2),d); sys.exit(0 if max(map(abs,s))>1000 else 1)" "$T/snd.raw"'
ok "screen written" '[ "$(stat -c %s "$T/fb.raw")" = 230400 ]'
grep -q "quit at score" "$T/log.txt"; ok "log ends with the score" '[ $? = 0 ]'
# --- USB (common/usbin.h): Esc on a keyboard, a pad's button 13 (Home): HOME quits early
for dev in KBD:1 PAD:300; do                      # Esc is key 1; button 13 is code 0x12c (300)
    python3 -c "import struct,sys; open(sys.argv[1],'wb').write(struct.pack('<IIHHi',30,0,1,int(sys.argv[2]),1))" \
        "$T/usb.ev" "${dev#*:}"
    : >"$T/usb.snd"
    (cd "$T" && env -i MF_TEST=100 MF_FB="$T/fb.raw" MF_EV=/dev/null MF_DSP="$T/usb.snd" \
        USBIN_${dev%%:*}="$T/usb.ev" qemu-arm-static "$BIN" >"$T/usb.log" 2>&1)
    ok "USB ${dev%%:*}: HOME quits at frame 30, not 100" \
        'grep -q "usb: " "$T/usb.log" && [ "$(stat -c %s "$T/usb.snd")" -lt $((100 * 22050 / 60 * 2)) ]'
done
# --- the launcher script, under the Caanoo's own BusyBox ash -------------------------
# Paths are moved into a test folder; the menu is a stand-in that leaves a mark.
DUMP="$HERE/../device backup/dump"
BB="$T/bb"
if [ ! -x "$BB/bin/busybox" ]; then
    mkdir -p "$BB" && tar -xf "$DUMP/rootfs.tar" -C "$BB" bin/busybox lib 2>/dev/null
fi
if [ -x "$BB/bin/busybox" ]; then
    FR="$T/fr"; mkdir -p "$FR/usr/ramfs" "$FR/usr/gp2x" "$FR/bin" "$FR/sd/matchfiled"
    for a in ash dirname cp rm sync; do
        printf '#!/bin/sh\nLC_ALL=C LANG= exec "%s" -L "%s" "%s" %s "$@"\n' "$(command -v qemu-arm-static)" "$BB" "$BB/bin/busybox" "$a" >"$FR/bin/$a"
        chmod +x "$FR/bin/$a"
    done
    printf '#!/bin/sh\necho "menu ran from $(pwd)" >"%s/menu_ran"\n' "$FR" >"$FR/usr/gp2x/gp2xmenu"
    chmod +x "$FR/usr/gp2x/gp2xmenu"
    cp "$BIN" "$FR/sd/matchfiled/"
    sed -e "s|/usr/ramfs|$FR/usr/ramfs|g" -e "s|/usr/gp2x|$FR/usr/gp2x|g" \
        "$HERE/../game/matchfiled/matchfiled.gpe" >"$FR/sd/matchfiled/matchfiled.gpe"
    python3 -c "import struct,sys; open(sys.argv[1],'wb').write(struct.pack('<IIHHi',30,0,1,294,1))" "$FR/ev.bin"
    env -i PATH="$FR/bin" MF_TEST=100 MF_FB="$T/fb.raw" MF_EV="$FR/ev.bin" MF_DSP="$FR/snd.raw" \
        "$FR/bin/ash" "$FR/sd/matchfiled/matchfiled.gpe" >"$T/gpe.out" 2>&1
    ok "launcher: HOME quits the game and the menu starts" 'grep -q "menu ran from $FR/usr/gp2x" "$FR/menu_ran" 2>/dev/null'
    ok "launcher: log.txt on the card, RAM log gone" 'grep -q "exit code 0" "$FR/sd/matchfiled/log.txt" && [ ! -e "$FR/usr/ramfs/matchfiled.log" ]'
    ok "launcher: HOME stopped it early (frame 30, not 100)" '[ "$(stat -c %s "$FR/snd.raw")" -lt $((100 * 22050 / 60 * 2)) ]'
else
    echo "skip launcher test: no firmware backup at $DUMP"
fi

for p in "$T"/frame_*.ppm; do magick "$p" "${p%.ppm}.png" && rm -f "$p"; done
echo "passed $pass, failed $fail  ($T)"
exit $((fail > 0))
