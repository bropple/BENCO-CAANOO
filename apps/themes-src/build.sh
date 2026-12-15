#!/usr/bin/env bash
# Builds the BENCO Themes app for the SD card: apps/apps/bencothemes/ and
# apps/apps/bencothemes.ini.
#   apps/themes-src/build.sh
#
# - the app's screens (raw 320x240 BGR frames) and launcher art
# - every theme in themes-src/themes/<id>/ (theme.ini + files/, optional
#   preview.png): checked against the stock firmware (check_theme.py), given
#   a card (its screen in the app), and copied into the app's themes/ folder.
# The scripts that run on the device (themes.gpe, boot.gpe, lib/engine.sh)
# live in apps/apps/bencothemes/ itself.
#
# The stock files (GPH's, from your own Caanoo) come from STOCK_FROM, the
# kit/stock folder the app exports (X on the Stock card), or else from a device
# backup in DUMP. They are only read: to check themes, and for the Stock card's
# picture (STOCK_PICTURE=0, or no backup: a card without it).
# APP= builds into another app folder, THEMES= takes themes from another folder
# (publish/make_release.sh: neither GPH's picture nor the BENCO theme).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$HERE/../.."
APP="${APP:-$ROOT/apps/apps/bencothemes}"
UI="$APP/ui"
DUMP="${DUMP:-$ROOT/apps/device backup/dump}"
THEMES="${THEMES:-$HERE/themes}"
STOCK_FROM="${STOCK_FROM:-}"
B="$HERE/build"
mkdir -p "$UI" "$APP/themes" "$B"
W=$(mktemp -d "$B/work.XXXXXX")
trap 'chmod -R u+w -- "$W"; rm -r -- "$W"' EXIT   # the work folder goes when this ends, failed or not (/tmp is RAM)

BG='#0b1408'; GREEN='#78b946'; DEEP='#3f5c28'; PHOS='#cdeab0'; LCD='#8aa878'; DIM='#55703f'
T12=/usr/share/fonts/misc/ter-u12n.otb
T12B=/usr/share/fonts/misc/ter-u12b.otb
T14=/usr/share/fonts/misc/ter-u14n.otb
T16B=/usr/share/fonts/misc/ter-u16b.otb
T20B=/usr/share/fonts/misc/ter-u20b.otb

# the green title bar every screen shares; the title goes in with -annotate +8+17
HDR=(-fill "$GREEN" -draw "rectangle 0,0 319,23" -font "$T16B" -pointsize 16 -fill "$BG")
bgr() { magick "$1" -alpha off -depth 8 "BGR:$2"; [ "$(stat -c %s "$2")" = 230400 ]; }

# message NAME TITLE BODY: a full screen with wrapped text.
message() {
    magick -size 320x240 xc:"$BG" "${HDR[@]}" -annotate +8+17 "$2" \
        \( -size 296x190 -background "$BG" -fill "$PHOS" -font "$T14" -pointsize 14 caption:"$3" \) \
        -geometry +12+38 -composite "$W/$1.png"
    bgr "$W/$1.png" "$UI/$1.bgr"
}

# --- 1. message screens -------------------------------------------------------------
# Progress bar, drawn by the app at row 196 of the applying, exporting and
# booting screens: 21 frames (0%, 5% ... 100%), each 320x14, one after another.
for k in $(seq 0 20); do
    w=$(( k * 246 / 20 ))
    args=(-size 320x14 xc:"$BG" -fill none -stroke "$DEEP" -draw "rectangle 12,1 261,12" -stroke none)
    [ $w -gt 0 ] && args+=(-fill "$GREEN" -draw "rectangle 14,3 $((13 + w)),10")
    magick "${args[@]}" -font "$T12" -pointsize 12 -fill "$PHOS" -annotate +272+11 "$((k * 5))%" "$W/progress_$(printf %02d $k).png"
done
magick "$W"/progress_??.png -append -alpha off -depth 8 "BGR:$UI/progress.bgr"
[ "$(stat -c %s "$UI/progress.bgr")" = $((21 * 14 * 960)) ]

message applying 'BENCO THEMES' 'Applying...

The bar below shows how far it has got. The menu comes back when it is done.'
message booting 'BENCO THEMES' 'Applying your theme...'
message failed 'COULD NOT APPLY' "This theme couldn't be applied, so the menu stays stock.

Details are in log.txt in this app's folder on the SD card."
message partial 'APPLIED, MOSTLY' "Some of this theme's files were skipped and stay stock (wrong place, wrong type, or not enough memory).

Details are in log.txt in this app's folder."
message other 'APPLY AT BOOT' "Can't change this: the SD card already has another autorun (autorun.ini or autorun.gpu at its root), or this app isn't on the SD card.

Other autoruns are left alone on purpose."
message exporting 'EXPORTING' "Copying the menu's own images to kit/stock/ in this app's folder on the SD card. Themes are turned off first, so the copies are the real stock files.

About 11 MB. This takes a little while."
message exported 'EXPORTED' "The stock files are in kit/stock/ in this app's folder.

Copy the ones you want to change into themes/<your theme>/files/, keeping the same folders and names. GUIDE.pdf, in this app's folder, explains the rest.

Press any button."
message exportfail 'EXPORT FAILED' "The stock files couldn't be copied: probably not enough space on the SD card (it needs about 11 MB).

Details are in log.txt in this app's folder."
message safemode 'SAFE MODE' "Last time the Caanoo started, the menu did not come up after the theme was applied, so \"apply at boot\" has been turned off.

The theme itself is still here. Press any button."

# --- 2. the cards' status strips (bottom 44 rows) ------------------------------------
for use in inuse free; do
    for boot in on off other; do
      for kind in '' _stock; do
        args=(-size 320x44 xc:"$BG" -fill "$DEEP" -draw "line 0,0 319,0")
        if [ $use = inuse ]; then
            args+=(-fill "$GREEN" -draw "rectangle 8,5 69,21" -font "$T12B" -pointsize 12 -fill "$BG" -annotate +15+17 'IN USE')
        else
            args+=(-font "$T12B" -pointsize 12 -fill "$PHOS" -annotate +8+17 'A: use this')
        fi
        case $boot in
        on) args+=(-font "$T12B" -pointsize 12 -fill "$GREEN" -annotate +196+17 'AT BOOT: ON') ;;
        off) args+=(-font "$T12" -pointsize 12 -fill "$LCD" -annotate +196+17 'AT BOOT: OFF') ;;
        other) args+=(-font "$T12" -pointsize 12 -fill "$DIM" -annotate +196+17 'AT BOOT: N/A') ;;
        esac
        if [ -n "$kind" ]; then
            args+=(-font "$T12" -pointsize 12 -fill "$LCD" -annotate +8+37 'L/R browse  A use  Y boot  X export  B exit')
        else
            args+=(-font "$T12" -pointsize 12 -fill "$LCD" -annotate +8+37 'L/R browse   A use   Y at boot   B exit')
        fi
        magick "${args[@]}" -alpha off -depth 8 "BGR:$UI/strip_${use}_${boot}${kind}.bgr"
        [ "$(stat -c %s "$UI/strip_${use}_${boot}${kind}.bgr")" = 42240 ]
      done
    done
done

# --- 3. cards ----------------------------------------------------------------------
# card OUT.bgr NAME AUTHOR DESCRIPTION PREVIEW FOOTER
card() {
    local prev=(\( -size 160x120 xc:'#060a05' -font "$T12" -pointsize 12 -fill "$DIM" -annotate +50+64 'no preview' \))
    [ -n "$5" ] && [ -f "$5" ] && prev=(\( "$5" -resize 160x120! \))
    magick -size 320x240 xc:"$BG" "${HDR[@]}" -annotate +8+17 'BENCO THEMES' \
        -fill "$DEEP" -draw "rectangle 7,31 168,152" "${prev[@]}" -geometry +8+32 -composite \
        \( -size 136x40 -background "$BG" -fill "$PHOS" -font "$T16B" -pointsize 16 caption:"$2" \) -geometry +176+32 -composite \
        \( -size 136x14 -background "$BG" -fill "$GREEN" -font "$T12" -pointsize 12 caption:"$3" \) -geometry +176+74 -composite \
        \( -size 136x74 -background "$BG" -fill "$LCD" -font "$T12" -pointsize 12 caption:"$4" \) -geometry +176+92 -composite \
        -font "$T12" -pointsize 12 -fill "$LCD" -interline-spacing 2 -annotate +8+170 "$6" \
        -fill "$DEEP" -draw "line 0,195 319,195" "$W/card.png"
    bgr "$W/card.png" "$1"
}

# Stock card: the Caanoo's own wallpaper, from the export or the backup (only that file is read).
WALL=
if [ "${STOCK_PICTURE:-1}" != 0 ]; then
    if [ -n "$STOCK_FROM" ] && [ -f "$STOCK_FROM/mnt/ubifs/usr/gp2x/main_bg.png" ]; then WALL="$STOCK_FROM/mnt/ubifs/usr/gp2x/main_bg.png"
    elif [ -f "$DUMP/userdata.tar" ]; then tar -xf "$DUMP/userdata.tar" -C "$W" ./usr/gp2x/main_bg.png; WALL="$W/usr/gp2x/main_bg.png"
    fi
fi
card "$UI/stock.bgr" 'Stock' 'by GPH' 'The Caanoo as it came. Pick this and press A to turn themes off.' \
    "$WALL" 'Uses no extra RAM.'
card "$UI/nocard.bgr" '(no card)' '' 'No card.bmp, or one the app could not read (see log.txt). A still works.' \
    '' 'To draw one, see GUIDE.pdf.'

# --- 4. themes ----------------------------------------------------------------------
ini() { python3 -I -c 'import configparser,sys; c=configparser.ConfigParser(interpolation=None); c.read(sys.argv[1], encoding="utf-8"); print(c.get("theme", sys.argv[2], fallback=""))' "$1" "$2"; }
bad=0
for src in "$THEMES"/*/; do
    [ -d "$src/files" ] || continue
    id=$(basename "$src")
    case "$id" in *[!a-z0-9_-]*) echo "theme folder '$id': use only a-z 0-9 _ -"; bad=1; continue ;; esac
    if [ -n "$STOCK_FROM" ]; then stock=("$STOCK_FROM"); else stock=("$DUMP/rootfs.tar" "$DUMP/userdata.tar"); fi
    if ! python3 -I "$HERE/check_theme.py" "$src" "${stock[@]}" >"$W/check_$id.txt"; then
        grep -v '^RAM_KB' "$W/check_$id.txt"
        echo "theme $id has errors: not packaged"; bad=1; continue
    fi
    grep -v '^RAM_KB' "$W/check_$id.txt"
    ram_kb=$(sed -n 's/^RAM_KB //p' "$W/check_$id.txt")
    ram=$(awk -v k="$ram_kb" 'BEGIN { if (k < 1024) printf "%d KB", k; else printf "%.1f MB", k / 1024 }')
    preview="$src/preview.png"
    [ -f "$preview" ] || preview="$src/files/mnt/ubifs/usr/gp2x/main_bg.png"
    [ -f "$preview" ] || preview=""
    n=$(find "$src/files" -type f | wc -l)
    stage="$W/theme_$id"
    mkdir -p "$stage"
    card "$stage/card.bgr" "$(ini "$src/theme.ini" name)" "by $(ini "$src/theme.ini" author)" \
        "$(ini "$src/theme.ini" description)" "$preview" "While on, it keeps $ram of RAM in use,
in games too. (Games get about 80 MB.)"
    cp "$src/theme.ini" "$stage/"
    for f in "$src"/*.txt; do [ -f "$f" ] && cp "$f" "$stage/"; done   # licenses, notes
    cp -r "$src/files" "$stage/files"
    # Replace the packaged copy; the previous one is moved aside, not deleted.
    if [ -e "$APP/themes/$id" ]; then
        mkdir -p "$B/old"
        mv "$APP/themes/$id" "$B/old/$id.$(date +%Y%m%d-%H%M%S)"
    fi
    mv "$stage" "$APP/themes/$id"
    echo "packaged theme $id ($n files, $ram of RAM while on)"
done

# --- 5. the kit: what someone making a theme needs on the SD card ----------------------
# kit/stock/ is not here: the app exports it from the Caanoo itself (X on Stock).
K="$APP/kit"
mkdir -p "$K"
cp "$HERE/check_theme.py" "$K/check_theme.py"
cp "$HERE/kit-README.txt" "$K/README.txt"
# Card template: a 24-bit BMP, 320x240. The app shows rows 0-195; its status
# strip covers the rest. Boxes show where the built cards put things.
magick -size 320x240 xc:"$BG" \
    -fill none -stroke "$DEEP" -draw "rectangle 7,31 168,152" \
    -draw "rectangle 175,31 312,70" -draw "rectangle 175,74 312,88" -draw "rectangle 175,92 312,166" \
    -stroke none -fill "$GREEN" -draw "rectangle 0,0 319,23" \
    -font "$T16B" -pointsize 16 -fill "$BG" -annotate +8+17 'YOUR TITLE BAR' \
    -font "$T12" -pointsize 12 -fill "$LCD" -annotate +40+95 'preview picture' -annotate +40+110 '160 x 120' \
    -annotate +180+46 'theme name' -annotate +180+85 'by you' -annotate +180+106 'a line or two' -annotate +180+120 'about the theme' \
    -fill "$DIM" -annotate +8+178 'Draw anything in rows 0-195.' \
    -fill '#2a1414' -draw "rectangle 0,196 319,239" \
    -fill '#d84a3a' -annotate +8+214 'Rows 196-239: the app draws its' -annotate +8+230 'status strip here. Leave it empty.' \
    -alpha off -type TrueColor -depth 8 BMP3:"$K/card_template.bmp"
python3 -I -c '
import struct, sys
d = open(sys.argv[1], "rb").read()
off, = struct.unpack_from("<I", d, 10); w, h = struct.unpack_from("<ii", d, 18); bpp, comp = struct.unpack_from("<HI", d, 28)
assert d[:2] == b"BM" and (w, h, bpp, comp) == (320, 240, 24, 0) and len(d) >= off + 230400, (w, h, bpp, comp)
' "$K/card_template.bmp"

# --- 6. launcher entry and art --------------------------------------------------------
KIT="$ROOT/skins/benco/build/benco-theme-kit"
if [ -d "$KIT" ]; then
    magick -size 22x25 xc:none \( "$KIT/renders/64/r-triy.png" -resize 22x25 \) -gravity center -composite \
        -depth 8 PNG32:"$APP/bencothemes.png"
    magick -size 305x57 gradient:'#0c1408'-'#060a05' \
        "$KIT/logo/benco-logo-green-1x.png" -geometry +60+7 -composite \
        -font "$T12" -pointsize 12 -fill "$PHOS" -annotate +61+50 'themes. no SD card = stock' \
        \( "$KIT/renders/200/r-triy-scooter.png" -resize x52 \) -geometry +238+3 -composite \
        -fill "$DEEP" -draw 'rectangle 0,56 304,56' \
        -alpha off -depth 8 -strip PNG24:"$APP/title_bencothemes.png"
else
    echo "no BENCO kit in $KIT (run skins/benco/build_theme.sh once): keeping the old launcher art"
fi
printf '[info]\r\nname="BENCO Themes"\r\npath="/bencothemes/themes.gpe"\r\nicon="/bencothemes/bencothemes.png"\r\ntitle="/bencothemes/title_bencothemes.png"\r\n' \
    >"$ROOT/apps/apps/bencothemes.ini"
chmod +x "$APP/themes.gpe" "$APP/boot.gpe"

echo "built $APP (work files in $W)"
exit $bad
