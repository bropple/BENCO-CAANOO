#!/usr/bin/env bash
# Pictures for the theme guide, all from the real things:
#   - stock menu images from the device backup (rootfs.tar, userdata.tar:
#     only the two skin images are read from the latter)
#   - the app's own screens from apps/apps/bencothemes/ (run themes-src/build.sh first)
#   - R. Triy, copied from BENCmag issue 01's renders
# Small pictures are enlarged by whole numbers with no smoothing, so pixels
# stay pixels in print.
#   apps/themes-src/guide/figures.sh
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$HERE/../../.."
APP="$ROOT/apps/apps/bencothemes"
DUMP="$ROOT/apps/device backup/dump"
MAG="${BENCMAG:-$ROOT/../BENCmag}"
F="$HERE/figures"
mkdir -p "$F/stock" "$F/screens"
W=$(mktemp -d "${TMPDIR:-/tmp}/guide-figs.XXXXXX")
trap 'chmod -R u+w -- "$W"; rm -r -- "$W"' EXIT   # the work folder goes when this ends, failed or not (/tmp is RAM)

# --- stock images: originals (for sizes) and 3x copies (for print) --------------------
STOCK=(
  imgmain/main_bg.png imgmain/menu_games_loop.png imgmain/menu_games_slide.png
  imgmain/menu_games_fontL.png imgmain/menu_games_fontM.png imgmain/menu_games_fontS.png
  imgmain/menu_games_fontL_ko.png imgmain/time3.png imgmain/time_bg.png imgmain/colon.png
  imgmain/option_nor.png imgmain/filelist.png
  imgcommon/top_bar.png imgcommon/list.png imgcommon/select_bar.png imgcommon/select_bar_apps.png
  imgcommon/select_bar_game.png imgcommon/icon_folder.png imgcommon/icon_music.png
  imgcommon/icon_game.png imgcommon/battery_3.png imgcommon/scroll_bg.png imgcommon/scroll_nor.png
  imgtitle/games.png imgtitle/music.png
)
tar -xf "$DUMP/rootfs.tar" -C "$W" $(printf 'usr/gp2x/%s ' "${STOCK[@]}") usr/gp2x/run.wav usr/gp2x/key_move.wav
tar -xf "$DUMP/userdata.tar" -C "$W" ./usr/gp2x/main_bg.png ./usr/gp2x/list.png
for s in "${STOCK[@]}"; do
    mkdir -p "$F/stock/${s%/*}"
    magick "$W/usr/gp2x/$s[0]" -filter point -resize 300% "$F/stock/$s"    # [0]: an APNG's first frame
done
mkdir -p "$F/stock/skin"
for s in main_bg.png list.png; do magick "$W/usr/gp2x/$s" -filter point -resize 300% "$F/stock/skin/$s"; done
# Sizes and animation flags of the originals, for the captions.
python3 -I - "$W" "$F/stock/sizes.txt" "${STOCK[@]}" <<'PY'
import struct, sys
w, out, *names = sys.argv[1:]
rows = []
for n in names:
    d = open(f"{w}/usr/gp2x/{n}", "rb").read()
    rows.append(f"{n} {struct.unpack('>II', d[16:24])[0]}x{struct.unpack('>II', d[16:24])[1]} {'anim' if b'acTL' in d else 'still'} {'alpha' if d[25] in (4, 6) else 'opaque'}")
for n in ("main_bg.png", "list.png"):
    d = open(f"{w}/usr/gp2x/{n}", "rb").read()
    rows.append(f"skin/{n} {struct.unpack('>II', d[16:24])[0]}x{struct.unpack('>II', d[16:24])[1]} still {'alpha' if d[25] in (4, 6) else 'opaque'}")
open(out, "w").write("\n".join(rows) + "\n")
PY

# --- the app's screens, as the Caanoo shows them, at 3x ------------------------------
frame() { magick -size 320x240 -depth 8 "BGR:$1" "$2"; }
screen() {  # screen OUT CARD STRIP
    frame "$2" "$W/c.png"
    magick -size 320x44 -depth 8 "BGR:$3" "$W/s.png"
    magick "$W/c.png" "$W/s.png" -geometry +0+196 -composite -filter point -resize 300% "$F/screens/$1.png"
}
screen benco "$APP/themes/benco/card.bgr" "$APP/ui/strip_inuse_on.bgr"
screen stock "$APP/ui/stock.bgr" "$APP/ui/strip_free_off_stock.bgr"
screen nocard "$APP/ui/nocard.bgr" "$APP/ui/strip_free_off.bgr"
for m in exported partial safemode other failed; do
    frame "$APP/ui/$m.bgr" "$W/m.png"; magick "$W/m.png" -filter point -resize 300% "$F/screens/$m.png"
done
# Transparency, right and wrong: the stock Games label on the stock skin wallpaper.
magick "$W/usr/gp2x/main_bg.png" -crop 150x60+170+90 +repage "$W/bg.png"
magick "$W/bg.png" "$W/usr/gp2x/imgmain/menu_games_fontL.png" -gravity center -composite "$W/ok.png"
magick "$W/usr/gp2x/imgmain/menu_games_fontL.png" -background white -flatten "$W/flat.png"
magick "$W/bg.png" "$W/flat.png" -gravity center -composite "$W/bad.png"
magick "$W/ok.png" "$W/bad.png" +append -filter point -resize 400% "$F/screens/alpha.png"
magick "$APP/kit/card_template.bmp" -filter point -resize 300% "$F/screens/card_template.png"
magick "$APP/bencothemes.png" -filter point -resize 800% "$F/screens/icon.png"
magick "$APP/title_bencothemes.png" -filter point -resize 300% "$F/screens/banner.png"

# --- R. Triy -------------------------------------------------------------------------
mkdir -p "$HERE/renders"
cp "$MAG/issues/01-roster/renders/rtriy_0.png" "$HERE/renders/rtriy_0.png"

echo "figures in $F (work files in $W)"
