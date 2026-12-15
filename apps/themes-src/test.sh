#!/usr/bin/env bash
# Tests for BENCO Themes against a fake Caanoo root (a fresh mktemp folder,
# built from the stock files in the device backup).
#   apps/themes-src/test.sh
# Runs the device scripts under bash --posix with fake mount/umount/pidof.
# DEVICE_SH=1 runs them with the Caanoo's own BusyBox under qemu instead
# (slow, minutes): this is the run that matters before copying to the SD card.
set -u
CA="$(cd "$(dirname "$0")/../.." && pwd)"
DUMP="$CA/apps/device backup/dump"
FR=$(mktemp -d "${TMPDIR:-/tmp}/bencothemes-test.XXXXXX")
# kept only when a check fails (or KEEP=1), for a look; /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then chmod -R u+w -- "$FR"; rm -r -- "$FR"; else echo "test folder kept: $FR"; fi' EXIT
echo "fake root: $FR"
mkdir -p "$FR/usr/ramfs" "$FR/mnt/ubifs/usr/gp2x" "$FR/mnt/sd/apps" "$FR/bin" "$FR/dev" "$FR/usr/gp2x/locales/en"
tar -xf "$DUMP/rootfs.tar" -C "$FR" usr/gp2x/imgmain usr/gp2x/imgcommon usr/gp2x/imgtitle usr/gp2x/imgmusic usr/gp2x/HYUni_GPH_B.ttf
tar -xf "$DUMP/userdata.tar" -C "$FR/mnt/ubifs" ./usr/gp2x/main_bg.png ./usr/gp2x/list.png
echo "[x]" >"$FR/mnt/ubifs/usr/gp2x/common.ini"
cp -r "$CA/apps/apps/bencothemes" "$FR/mnt/sd/apps/"
APPD="$FR/mnt/sd/apps/bencothemes"
export R="$FR" MOUNTS="$FR/proc_mounts" MEMINFO="$FR/meminfo" NO_MENU=1 FAKE_FB=1 FB="$FR/dev/fb0"
echo "ramfs $FR/usr/ramfs ramfs rw 0 0" >"$MOUNTS"
echo "MemFree:   59196 kB" >"$MEMINFO"
: >"$FB"
cat >"$FR/bin/mount" <<EOF
#!/bin/sh
[ "\$1" = -o ] && [ "\$2" = bind ] && [ -e "\$3" ] && [ -e "\$4" ] || exit 1
echo "ramfs \$4 ramfs rw 0 0" >>"$MOUNTS"
EOF
# Paths listed in \$FR/busy are "in use": plain umount fails, umount -l works.
cat >"$FR/bin/umount" <<EOF
#!/bin/sh
lazy=0; [ "\$1" = -l ] && { lazy=1; shift; }
grep -q " \$1 ramfs" "$MOUNTS" || exit 1
[ \$lazy = 0 ] && [ "\$(cat "$FR/busy" 2>/dev/null)" = "\$1" ] && exit 1   # no grep -x: BusyBox 1.12's differs
grep -v " \$1 ramfs" "$MOUNTS" >"$MOUNTS.t"; mv "$MOUNTS.t" "$MOUNTS"
EOF
printf '#!/bin/sh\nexit 1\n' >"$FR/bin/pidof"
chmod +x "$FR/bin/"*
export PATH="$FR/bin:$PATH"

# DEVICE_SH=1: run the scripts with the Caanoo's own BusyBox 1.12.4 (ash and
# every applet: dd, od, awk, sed...) from the backup, under qemu-arm-static.
# The fakes above still come first on PATH.
SH=(bash --posix); TMO=30
if [ -n "${DEVICE_SH:-}" ]; then
    BB="$FR/bb"; mkdir -p "$BB/root" "$BB/bin"
    tar -xf "$DUMP/rootfs.tar" -C "$BB/root" bin/busybox lib/ld-2.7.so lib/libc-2.7.so lib/ld-linux.so.3 lib/libc.so.6 \
        $(tar -tf "$DUMP/rootfs.tar" | grep -E '^lib/lib(m|crypt)[.-]')
    # 1.12 has no --list: the applets are the comma list after "defined functions:"
    for a in $(LC_ALL=C qemu-arm-static -L "$BB/root" "$BB/root/bin/busybox" 2>&1 | sed -n '/defined functions:/,$p' | sed 1d | tr -d ' \t' | tr ',' ' '); do
        [ -e "$FR/bin/$a" ] && continue
        printf '#!/bin/sh\nLC_ALL=C LANG= exec qemu-arm-static -L "%s" "%s" %s "$@"\n' "$BB/root" "$BB/root/bin/busybox" "$a" >"$BB/bin/$a"
    done
    chmod +x "$BB/bin/"*
    # Only the scripts under test see the device tools; the checks here keep the PC's.
    SH=(env "PATH=$FR/bin:$BB/bin:$PATH" "$BB/bin/ash"); TMO=400
    echo "shell: the Caanoo's BusyBox: $(LC_ALL=C qemu-arm-static -L "$BB/root" "$BB/root/bin/busybox" 2>&1 | head -1)"
fi

# BENCO's own numbers, counted rather than written in: its files, and the
# mounts it makes (one per usr/gp2x/img* folder, the font, the two skin files),
# plus the /usr/ramfs line every fake mount table starts with.
BF="$APPD/themes/benco/files"
NB=$(find "$BF" -type f | wc -l | tr -d ' ')
NM=$(( $(find "$BF/usr/gp2x" -mindepth 1 -maxdepth 1 -type d | wc -l) + $(find "$BF" -type f -name '*.ttf' | wc -l) + $(find "$BF/mnt" -type f | wc -l) + 1 ))
echo "BENCO: $NB files, $NM mounts with /usr/ramfs"

pass=0 fail=0
ok() { if eval "$2"; then echo "PASS $1"; pass=$((pass + 1)); else echo "FAIL $1"; fail=$((fail + 1)); fi; }
mounted() { grep -c " $FR/" "$MOUNTS" | tr -d ' '; }
eng() { "${SH[@]}" -c '. "$1/lib/engine.sh"; shift; "$@"; r=$?; echo "APPLIED=$APPLIED SKIPPED=$SKIPPED"; exit $r' sh "$APPD" "$@"; }

echo "== 1. apply BENCO"
out=$(eng theme_apply "$APPD/themes/benco" 2>&1)
echo "$out" | grep -E 'on:|applied|skip' | head -12
ok "all $NB applied" 'echo "$out" | grep -q "APPLIED=$NB SKIPPED=0"'
ok "folder mounts + font + 2 skin files (+ /usr/ramfs) = $NM" '[ "$(mounted)" = $NM ]'
ok "user-data folder itself not covered" '! grep -q " $FR/mnt/ubifs/usr/gp2x ramfs" "$MOUNTS"'
ok "RAM copy of imgmain has every stock file" '[ "$(ls "$FR/usr/ramfs/bencothemes/usr/gp2x/imgmain" | wc -l)" = "$(ls "$FR/usr/gp2x/imgmain" | wc -l)" ]'
ok "themed file is in the RAM copy" 'cmp -s "$APPD/themes/benco/files/usr/gp2x/imgmain/main_bg.png" "$FR/usr/ramfs/bencothemes/usr/gp2x/imgmain/main_bg.png" || cmp -s "$APPD/themes/benco/files/usr/gp2x/imgmain/main_bg.png" "$FR/usr/ramfs/bencothemes/usr/gp2x/imgmain/main_bg.png" || cmp -s "$(ls "$APPD"/themes/benco/files/usr/gp2x/imgmain/*.png | head -1)" "$FR/usr/ramfs/bencothemes/usr/gp2x/imgmain/$(basename "$(ls "$APPD"/themes/benco/files/usr/gp2x/imgmain/*.png | head -1)")"'
ok "active = benco" '[ "$(eng theme_active | head -1)" = benco ]'

echo "== 2. apply again (reverts first, no double mounts)"
out=$(eng theme_apply "$APPD/themes/benco" 2>&1)
ok "still $NM mounts" '[ "$(mounted)" = $NM ]'

echo "== 3. revert"
out=$(eng theme_revert 2>&1); rc=$?
ok "revert ok" '[ $rc = 0 ]'
ok "no theme mounts left" '[ "$(mounted)" = 1 ]'
ok "RAM copy freed" '[ ! -e "$FR/usr/ramfs/bencothemes" ]'
ok "stock files untouched" 'cmp -s "$FR/usr/gp2x/HYUni_GPH_B.ttf" <(tar -xOf "$DUMP/rootfs.tar" usr/gp2x/HYUni_GPH_B.ttf)'

echo "== 3b. revert while a program still has a themed folder open"
eng theme_apply "$APPD/themes/benco" >/dev/null 2>&1
echo "$FR/usr/gp2x/imgmusic" >"$FR/busy"
out=$(eng theme_revert 2>&1); rc=$?
ok "busy folder detached, revert succeeds" '[ $rc = 0 ] && [ "$(mounted)" = 1 ]'
ok "log says which folder was detached" 'echo "$out" | grep -q "imgmusic is in use by: .*detaching it"'
: >"$FR/busy"

echo "== 4. broken theme: only the good files go on"
BT="$APPD/themes/broken"
mkdir -p "$BT/files/usr/gp2x/imgmain" "$BT/files/etc" "$BT/files/mnt/ubifs/usr/gp2x" "$BT/files/usr/gp2x/imgmusic"
magick "$APPD/themes/benco/files/usr/gp2x/imgmain/menu_games_loop.png[0]" "$BT/files/usr/gp2x/imgmain/menu_games_loop.png"
cp "$APPD/themes/benco/files/usr/gp2x/imgmain/menu_apps_fontS.png" "$BT/files/usr/gp2x/imgmain/"
echo hi >"$BT/files/etc/passwd"
echo x >"$BT/files/mnt/ubifs/usr/gp2x/common.ini"
echo x >"$BT/files/mnt/ubifs/usr/gp2x/startup0.png"
: >"$BT/files/usr/gp2x/imgmusic/empty.png"
cp "$APPD/themes/benco/files/mnt/ubifs/usr/gp2x/main_bg.png" "$BT/files/mnt/ubifs/usr/gp2x/"
out=$(eng theme_apply "$BT" 2>&1)
echo "$out" | grep -E 'skip|applied'
ok "2 applied, 5 skipped" 'echo "$out" | grep -q "APPLIED=2 SKIPPED=5"'
ok "flattened APNG skipped" 'echo "$out" | grep -q "skip usr/gp2x/imgmain/menu_games_loop.png: stock is animated"'
ok "RAM imgmain keeps the stock animated icon" 'cmp -s "$FR/usr/gp2x/imgmain/menu_games_loop.png" "$FR/usr/ramfs/bencothemes/usr/gp2x/imgmain/menu_games_loop.png"'
ok "settings file not covered" '! grep -q "common.ini" "$MOUNTS"'
eng theme_revert >/dev/null 2>&1

echo "== 5. missing theme, low memory"
out=$(eng theme_apply "$APPD/themes/nope" 2>&1); rc=$?
ok "missing theme fails cleanly" '[ $rc != 0 ] && [ "$(mounted)" = 1 ]'
echo "MemFree:   9000 kB" >"$MEMINFO"
out=$(eng theme_apply "$APPD/themes/benco" 2>&1); rc=$?
echo "$out" | grep -E 'skip|applied' | head -5
ok "low memory: big folders and font skipped, small files still on" 'echo "$out" | grep -q "needs" && [ $rc = 0 ]'
echo "MemFree:   59196 kB" >"$MEMINFO"
eng theme_revert >/dev/null 2>&1

echo "== 6. old BENCO Theme app's mounts are cleaned up too"
mkdir -p "$FR/usr/ramfs/bencotheme/usr/gp2x/imgmain"
echo "ramfs $FR/usr/gp2x/imgmain ramfs rw 0 0" >>"$MOUNTS"
out=$(eng theme_revert 2>&1); rc=$?
ok "old mounts gone" '[ $rc = 0 ] && [ "$(mounted)" = 1 ] && [ ! -e "$FR/usr/ramfs/bencotheme" ]'
rm -rf "$BT"

# --- the app, driven by fake button presses through a FIFO --------------------------
ev() {  # ev TYPE CODE VALUE -> one 16-byte input_event
    python3 -I -c 'import struct,sys; sys.stdout.buffer.write(struct.pack("<IIHHi",1,2,*map(int,sys.argv[1:])))' "$@"
}
press() { ev 1 "$1" 1; ev 0 0 0; ev 1 "$1" 0; ev 0 0 0; }
run_app() {   # run_app EVENTS_FILE
    local fifo="$FR/ev.fifo"
    rm -f "$fifo"; mkfifo "$fifo"
    (cat "$1"; sleep "$TMO") >"$fifo" &
    local w=$!
    EVDEV="$fifo" timeout "$TMO" "${SH[@]}" "$APPD/themes.gpe"
    local rc=$?
    kill $w 2>/dev/null; wait $w 2>/dev/null
    return $rc
}
EVS="$FR/events.bin"

echo "== 7. app: stick right, A  -> BENCO on"
{ ev 3 0 200; ev 0 0 0; ev 3 0 128; ev 0 0 0; press 288; } >"$EVS"
run_app "$EVS"; rc=$?
ok "app exited to menu" '[ $rc = 0 ]'
ok "BENCO applied by the app" '[ "$(mounted)" = $NM ]'
ok "saved as the boot theme" 'grep -qx "theme=benco" "$APPD/settings.txt"'
ok "screen was drawn" '[ -s "$FB" ]'
ok "progress bar reached 100%" 'cmp -s <(dd if="$FB" bs=960 skip=196 count=14 2>/dev/null) <(dd if="$APPD/ui/progress.bgr" bs=960 skip=280 count=14 2>/dev/null)'
ok "log.txt copied to the card, RAM log gone" 'grep -q "applied $NB files" "$APPD/log.txt" && [ ! -e "$FR/usr/ramfs/bencothemes.log" ]'

echo "== 8. app: Y turns apply-at-boot on, Y off, Y on, B exits"
{ press 289; press 289; press 289; press 290; } >"$EVS"
run_app "$EVS"
ok "autorun.ini written" 'grep -q "apps/bencothemes/boot.gpe" "$FR/mnt/sd/autorun.ini"'
ok "autorun.ini has runonce=1" 'grep -q "runonce=1" "$FR/mnt/sd/autorun.ini"'
ok "B left the theme alone" '[ "$(mounted)" = $NM ]'

echo "== 9. someone else's autorun is left alone"
mv "$FR/mnt/sd/autorun.ini" "$FR/ours.ini"
printf '[autorun]\r\nenable=1\r\n[info]\r\npath="game/thing.gpe"\r\n' >"$FR/mnt/sd/autorun.ini"
{ press 289; press 290; } >"$EVS"
run_app "$EVS"
ok "foreign autorun.ini unchanged" 'grep -q "game/thing.gpe" "$FR/mnt/sd/autorun.ini"'
mv "$FR/ours.ini" "$FR/mnt/sd/autorun.ini"

echo "== 10. app: A on the Stock card turns themes off"
{ press 293; press 288; } >"$EVS"        # R moves from BENCO (2) to Stock (wraps to 1)
run_app "$EVS"
ok "theme off" '[ "$(mounted)" = 1 ]'
ok "saved theme cleared" 'grep -qx "theme=" "$APPD/settings.txt"'

echo "== 11. app with no input device: gives up and goes back to the menu"
EVDEV="$FR/no-such-device" timeout "$TMO" "${SH[@]}" "$APPD/themes.gpe"; rc=$?
ok "no hang without buttons" '[ $rc = 0 ]'

echo "== 12. boot hook"
echo "theme=benco" >"$APPD/settings.txt"
"${SH[@]}" "$APPD/boot.gpe"; rc=$?
ok "boot applied BENCO" '[ $rc = 0 ] && [ "$(mounted)" = $NM ]'
ok "booting flag set (menu not seen yet)" '[ -e "$APPD/booting.flag" ]'
# watchdog with a "running" menu clears the flag
printf '#!/bin/sh\nexit 0\n' >"$FR/bin/pidof"
eng theme_revert >/dev/null 2>&1
rm -f "$APPD/booting.flag"
"${SH[@]}" "$APPD/boot.gpe"
sleep 6
ok "watchdog cleared the flag once the menu ran" '[ ! -e "$APPD/booting.flag" ]'
printf '#!/bin/sh\nexit 1\n' >"$FR/bin/pidof"

echo "== 13. boot after a boot where the menu never came up: safe mode"
eng theme_revert >/dev/null 2>&1
touch "$APPD/booting.flag"
"${SH[@]}" "$APPD/boot.gpe"
ok "theme not applied" '[ "$(mounted)" = 1 ]'
ok "apply-at-boot turned off" '[ ! -e "$FR/mnt/sd/autorun.ini" ]'
ok "note left for the app" '[ -s "$APPD/safemode.note" ]'
ok "flag cleared" '[ ! -e "$APPD/booting.flag" ]'

echo "== 14. boot with the saved theme's folder gone"
echo "theme=gone" >"$APPD/settings.txt"
"${SH[@]}" "$APPD/boot.gpe"; rc=$?
ok "stock boot, no error" '[ $rc = 0 ] && [ "$(mounted)" = 1 ]'

echo "== 15a. the app shows the safe-mode note once, then clears it"
{ press 290; press 290; } >"$EVS"        # any key past the note, then B
run_app "$EVS"
ok "note shown and cleared" '[ ! -e "$APPD/safemode.note" ] && grep -q "safemode.bgr" "$APPD/log.txt"'

echo "== 15. export the stock files (X on the Stock card), with BENCO on"
eng theme_apply "$APPD/themes/benco" >/dev/null 2>&1
{ press 292; press 291; press 290; press 290; } >"$EVS"   # L to Stock, X, any key, B
run_app "$EVS"
ok "theme turned off for the export" '[ "$(mounted)" = 1 ]'
ok "imgmain exported in full" '[ "$(ls "$APPD/kit/stock/usr/gp2x/imgmain" | wc -l)" = "$(ls "$FR/usr/gp2x/imgmain" | wc -l)" ]'
ok "exported files are stock, not BENCO" 'cmp -s "$FR/usr/gp2x/imgmain/main_bg.png" "$APPD/kit/stock/usr/gp2x/imgmain/main_bg.png" 2>/dev/null || cmp -s "$FR/usr/gp2x/imgmain/menu_apps_fontL.png" "$APPD/kit/stock/usr/gp2x/imgmain/menu_apps_fontL.png"'
ok "skin files exported" '[ -f "$APPD/kit/stock/mnt/ubifs/usr/gp2x/main_bg.png" ] && [ -f "$APPD/kit/stock/mnt/ubifs/usr/gp2x/list.png" ]'
ok "font not exported" '[ ! -e "$APPD/kit/stock/usr/gp2x/HYUni_GPH_B.ttf" ]'

echo "== 16. the kit's checker against the exported stock folder"
out=$(python3 -I "$APPD/kit/check_theme.py" "$APPD/themes/benco" "$APPD/kit/stock" 2>&1); rc=$?
echo "$out" | tail -1
ok "BENCO passes against the export" '[ $rc = 0 ]'
BT2="$FR/bad2"; mkdir -p "$BT2/files/usr/gp2x/imgmain"; printf '[theme]\nname=Bad\n' >"$BT2/theme.ini"
magick "$APPD/themes/benco/files/usr/gp2x/imgmain/menu_games_loop.png[0]" "$BT2/files/usr/gp2x/imgmain/menu_games_loop.png"
magick -size 10x10 xc:red "$BT2/files/usr/gp2x/imgmain/menu_apps_fontL.png"
out=$(python3 -I "$APPD/kit/check_theme.py" "$BT2" "$APPD/kit/stock" 2>&1); rc=$?
ok "flattened APNG and wrong size caught" '[ $rc = 1 ] && echo "$out" | grep -q "animated" && echo "$out" | grep -q "10x10, stock is 98x37"'

echo "== 17. a hand-drawn card.bmp"
HT="$APPD/themes/handmade"; mkdir -p "$HT/files/mnt/ubifs/usr/gp2x"
printf '[theme]\nname=Hand made\n' >"$HT/theme.ini"
cp "$APPD/themes/benco/files/mnt/ubifs/usr/gp2x/main_bg.png" "$HT/files/mnt/ubifs/usr/gp2x/"
magick -size 320x240 -depth 8 "BGR:$APPD/themes/benco/card.bgr" -flop -alpha off -type TrueColor BMP3:"$HT/card.bmp"
magick -size 320x240 -depth 8 "BGR:$APPD/themes/benco/card.bgr" -flop -depth 8 "BGR:$FR/expected.bgr"
{ press 293; press 293; press 290; } >"$EVS"     # from Stock: R to BENCO, R to handmade, B
run_app "$EVS"
ok "bottom-up BMP converted exactly" 'cmp -s "$HT/.card.bgr" "$FR/expected.bgr"'
ok "shown on screen" 'cmp -s <(head -c 188160 "$FB") <(head -c 188160 "$HT/.card.bgr")'
# the same picture stored top row first (negative height)
python3 -I -c '
import struct, sys
d = bytearray(open(sys.argv[1], "rb").read()); off, = struct.unpack_from("<I", d, 10)
rows = [d[off + i * 960: off + (i + 1) * 960] for i in range(240)][::-1]
struct.pack_into("<i", d, 22, -240); d[off:off + 230400] = b"".join(rows)
open(sys.argv[1], "wb").write(d)' "$HT/card.bmp"
touch -d "+1 min" "$HT/card.bmp"
run_app "$EVS"
ok "top-down BMP converted exactly, after card.bmp changed" 'cmp -s "$HT/.card.bgr" "$FR/expected.bgr"'
magick -size 300x200 xc:red -type TrueColor BMP3:"$HT/card.bmp"; touch -d "+2 min" "$HT/card.bmp"; rm -f "$HT/.card.bgr"
run_app "$EVS"
ok "wrong-size BMP: no card, no crash" '[ ! -e "$HT/.card.bgr" ] && grep -q "must be 320x240" "$APPD/log.txt"'

echo "== 18. no themes at all (the public download: the BENCO theme is built by its owner)"
eng theme_revert >/dev/null 2>&1
mv "$APPD/themes" "$FR/themes.away"; mkdir "$APPD/themes"
: >"$FB"
{ ev 3 0 200; ev 0 0 0; ev 3 0 128; ev 0 0 0; ev 3 0 50; ev 0 0 0; ev 3 0 128; ev 0 0 0; press 288; press 290; } >"$EVS"
run_app "$EVS"; rc=$?
ok "app ran and exited with only Stock to show" '[ $rc = 0 ] && [ -s "$FB" ]'
ok "nothing mounted" '[ "$(mounted)" = 1 ]'
rmdir "$APPD/themes"; mv "$FR/themes.away" "$APPD/themes"

echo
echo "passed $pass, failed $fail"
exit $((fail > 0))
