# BENCO Themes engine: lays a theme over the Caanoo menu's files in RAM.
# Sourced by themes.gpe (the app) and boot.gpe (the boot hook). Plain
# BusyBox 1.12 ash: no arrays, no ${var//}, no tac.
#
# Nothing is written to the internal flash, and the files on it are never
# changed: a theme's files are copied into RAM (/usr/ramfs, a RAM disk) and
# shown in place of the stock ones with bind mounts, which exist only in
# memory. Reverting unmounts them; a reboot without the boot hook is stock.
#
# A theme is a folder: THEMES/<id>/files/ mirrors the real paths, e.g.
#   files/usr/gp2x/imgmain/main_bg.png
#   files/usr/gp2x/HYUni_GPH_B.ttf
#   files/mnt/ubifs/usr/gp2x/main_bg.png
# It only needs the files it changes. Each file is used only if it is safe:
#   - under usr/gp2x/ or mnt/ubifs/usr/gp2x/, and an image, font or sound
#     (so a theme can't touch programs, settings or Wi-Fi profiles)
#   - the stock file it replaces exists (a theme can't add files)
#   - not empty, and copied into RAM in full
#   - if the stock file is an animated PNG, the theme's one is animated too
#     (a flattened one gives a black screen instead of the menu)
# Anything else is skipped and the stock file stays. Folders without
# subfolders under usr/gp2x/ (imgmain, imgcommon...) are copied to RAM whole
# with the theme's files on top and mounted as one; other files (the font,
# the wallpaper on the user-data partition) are mounted one by one.

R="${R:-}"                         # root of the real filesystem ("" = /); tests set it
RAM="$R/usr/ramfs/bencothemes"     # our RAM copies
OLDRAM="$R/usr/ramfs/bencotheme"   # the old BENCO Theme app's copies
MARGIN_KB=8192                     # RAM to always leave free
MOUNTS="${MOUNTS:-/proc/mounts}"   # tests point these at fakes
MEMINFO="${MEMINFO:-/proc/meminfo}"

log() { echo "themes: $*"; }

# progress PERCENT: the app and the boot hook redefine this to draw a bar.
progress() { :; }

# Speed matters: every command started costs real time on the Caanoo's 533 MHz
# CPU, so the per-file work below is shell built-ins only; anything that runs a
# program (ls, strings, cp) runs once per folder, not once per file.

# Mount points under the menu's folders that come from a RAM disk: ours, or
# the old BENCO Theme app's. Deepest first, so nested mounts come off cleanly.
theme_mounts() {
    awk -v a="$R/usr/gp2x/" -v b="$R/mnt/ubifs/usr/gp2x/" \
        '$3 == "ramfs" && (index($2, a) == 1 || index($2, b) == 1) { print length($2), $2 }' \
        "$MOUNTS" 2>/dev/null | sort -rn | sed 's/^[0-9]* //'
}

# Which programs have files open under a mount point (for the log only).
holders() {
    local p
    for p in $(fuser -m "$1" 2>/dev/null); do
        p=${p%%[!0-9]*}
        [ -r "/proc/$p/cmdline" ] && echo "$p:$(tr '\0' ' ' <"/proc/$p/cmdline" | cut -c1-60)"
    done
}

# Back to stock. Returns non-zero if something is still mounted.
# A folder a program still has open (seen on the device: imgmusic, after the
# music player) can't be unmounted; on the last pass it is detached instead
# (umount -l): the stock folder is back at once, and the program keeps the
# theme's copy until it lets go of it.
theme_revert() {
    local pass m left
    for pass in 1 2 3; do              # 3 passes: a path can be mounted twice
        left=0
        for m in $(theme_mounts); do
            umount "$m" 2>/dev/null && continue
            if [ $pass = 3 ]; then
                log "$m is in use by: $(holders "$m" | tr '\n' ' ')- detaching it"
                umount -l "$m" 2>/dev/null && continue
            fi
            log "can't unmount $m yet"; left=1
        done
        [ $left = 0 ] && break
    done
    if [ -n "$(theme_mounts)" ]; then
        log "still mounted:" $(theme_mounts)
        return 1
    fi
    # Free the RAM copies (only ours and the old app's, nothing else).
    [ -d "$RAM" ] && rm -rf "$RAM"
    [ -d "$OLDRAM" ] && rm -rf "$OLDRAM"
    return 0
}

# Which theme is on right now ("" = stock).
theme_active() {
    [ -n "$(theme_mounts)" ] || return 0
    cat "$RAM/active" 2>/dev/null || echo "?"
}

mem_free_kb() { awk '/^MemFree:/ { print $2 }' "$MEMINFO"; }

size_of() { wc -c <"$1" 2>/dev/null | tr -d ' '; }

# Is this PNG animated (has an acTL chunk)? strings, not grep: BusyBox grep
# reads binary files line by line and can stop at a zero byte.
is_apng() { strings "$1" 2>/dev/null | grep -q acTL; }

# The stock files that are animated PNGs (from the firmware); any theme file
# replacing one of them must be animated too. Others are found by
# scan_folder, once per folder, into APNGS ("|path|path|").
APNGS="|"
is_stock_apng() {
    case "$1" in
    usr/gp2x/imgmain/menu_*_loop.png | usr/gp2x/imgmusic/visual_[1-5].png | usr/gp2x/imgwireless/searching.png) return 0 ;;
    esac
    case "$APNGS" in *"|$R/$1|"*) return 0 ;; esac
    return 1
}

# scan_folder REL_DIR: sets SUBDIRS (1 if the stock folder has subfolders) and
# APNGS (its animated PNGs), with one ls and one strings for the whole folder.
scan_folder() {
    SUBDIRS=0
    ls -l "$R/$1" 2>/dev/null | grep -q '^d' && SUBDIRS=1
    APNGS="|$(strings -f "$R/$1"/*.png "$R/$1"/*.PNG 2>/dev/null | grep acTL | sed 's/: .*//' | tr '\n' '|')"
}

# file_ok REL SRC: may the theme's SRC replace stock /REL?
file_ok() {
    case "$1" in
    usr/gp2x/*/*/* | mnt/ubifs/usr/gp2x/*/*) log "skip $1: too deep"; return 1 ;;
    usr/gp2x/* | mnt/ubifs/usr/gp2x/*) ;;
    *) log "skip $1: not a menu file"; return 1 ;;
    esac
    case "$1" in
    *.png | *.PNG | *.bmp | *.BMP | *.jpg | *.JPG | *.gif | *.GIF | *.ttf | *.TTF | *.wav | *.WAV) ;;
    *) log "skip $1: not an image, font or sound"; return 1 ;;
    esac
    [ -f "$R/$1" ] || { log "skip $1: no stock file to replace"; return 1; }
    [ -s "$2" ] || { log "skip $1: empty"; return 1; }
    if is_stock_apng "$1" && ! is_apng "$2"; then
        log "skip $1: stock is animated, this one isn't"; return 1
    fi
    return 0
}

# copy_check SRC DST: copy and make sure all of it arrived.
copy_check() {
    cp "$1" "$2" 2>/dev/null && [ "$(size_of "$1")" = "$(size_of "$2")" ]
}

# theme_apply DIR: put the theme in DIR on (stock first). Sets APPLIED and
# SKIPPED (file counts). Returns non-zero if nothing could be applied.
theme_apply() {
    local dir="$1" files list rel src dst d need free n total step steps lastd
    APPLIED=0 SKIPPED=0
    files="$dir/files"
    [ -d "$files" ] || { log "no files/ in $dir"; return 1; }
    theme_revert || { log "couldn't go back to stock first; not applying"; return 1; }
    mkdir -p "$RAM" || return 1
    list="$RAM/files.list"
    (cd "$files" && find . -type f | sed 's#^\./##' | sort) >"$list"
    progress 2

    # 1. Check every file. Those in a folder without subfolders are grouped
    # per folder (the list is sorted, so a folder's files come together).
    : >"$RAM/leaf.list"
    : >"$RAM/single.list"
    lastd=""
    while IFS= read -r rel; do
        d="${rel%/*}"
        [ "$d" = "$lastd" ] || { lastd="$d"; scan_folder "$d"; }
        file_ok "$rel" "$files/$rel" || { SKIPPED=$((SKIPPED + 1)); continue; }
        # Only the read-only system folders under usr/gp2x/ are merged whole.
        # mnt/ubifs is where the menu saves settings: never cover the folder,
        # or its saves would land in RAM and be lost.
        case "$d" in
        usr/gp2x/*) if [ $SUBDIRS = 1 ]; then echo "$rel" >>"$RAM/single.list"; else echo "$rel" >>"$RAM/leaf.list"; fi ;;
        *) echo "$rel" >>"$RAM/single.list" ;;
        esac
    done <"$list"
    progress 10

    # Progress: 10% for the checks, the rest shared by folders and single files.
    sed 's#/[^/]*$##' "$RAM/leaf.list" | sort -u >"$RAM/leaf.dirs"
    steps=$(( $(wc -l <"$RAM/leaf.dirs") + $(wc -l <"$RAM/single.list") ))
    [ "$steps" -gt 0 ] || steps=1
    step=0

    for d in $(cat "$RAM/leaf.dirs"); do
        step=$((step + 1))
        need=$(du -sk "$R/$d" | awk '{ print $1 }')
        free=$(mem_free_kb)
        if [ -n "$free" ] && [ $((need + MARGIN_KB)) -gt "$free" ]; then
            n=$(grep -c "^$d/" "$RAM/leaf.list")
            log "skip $d: needs ${need} KB of RAM, ${free} KB free"
            SKIPPED=$((SKIPPED + n)); continue
        fi
        mkdir -p "$RAM/$d"
        if ! cp -a "$R/$d"/* "$RAM/$d"/ 2>/dev/null; then
            log "skip $d: couldn't copy the stock folder to RAM"
            SKIPPED=$((SKIPPED + $(grep -c "^$d/" "$RAM/leaf.list"))); rm -rf "$RAM/$d"; continue
        fi
        # The theme's files on top: one cp for the folder; one by one only if that fails.
        grep "^$d/[^/]*$" "$RAM/leaf.list" >"$RAM/dir.list"
        set --
        while IFS= read -r rel; do set -- "$@" "$files/$rel"; done <"$RAM/dir.list"
        n=$#
        if [ $n -gt 0 ] && ! cp -f -- "$@" "$RAM/$d/" 2>/dev/null; then
            n=0
            while IFS= read -r rel; do
                if copy_check "$files/$rel" "$RAM/$rel"; then
                    n=$((n + 1))
                else
                    log "skip $rel: copy failed"; SKIPPED=$((SKIPPED + 1))
                    cp -a "$R/$rel" "$RAM/$rel"     # put the stock one back in the copy
                fi
            done <"$RAM/dir.list"
        fi
        if [ $n -gt 0 ] && mount -o bind "$RAM/$d" "$R/$d"; then
            APPLIED=$((APPLIED + n)); log "on: $d ($n files)"
        else
            log "skip $d: nothing to mount or mount failed"; rm -rf "$RAM/$d"
        fi
        progress $((10 + step * 90 / steps))
    done

    # 2. Files in folders with subfolders (the font, the wallpaper...): one by one.
    while IFS= read -r rel; do
        step=$((step + 1))
        need=$(( ($(size_of "$files/$rel") + 1023) / 1024 ))
        free=$(mem_free_kb)
        if [ -n "$free" ] && [ $((need + MARGIN_KB)) -gt "$free" ]; then
            log "skip $rel: needs ${need} KB of RAM, ${free} KB free"; SKIPPED=$((SKIPPED + 1)); continue
        fi
        mkdir -p "$RAM/${rel%/*}"
        if copy_check "$files/$rel" "$RAM/$rel" && mount -o bind "$RAM/$rel" "$R/$rel"; then
            APPLIED=$((APPLIED + 1)); log "on: $rel"
        else
            log "skip $rel: copy or mount failed"; SKIPPED=$((SKIPPED + 1)); rm -f "$RAM/$rel"
        fi
        progress $((10 + step * 90 / steps))
    done <"$RAM/single.list"

    echo "${dir##*/}" >"$RAM/active"
    log "applied $APPLIED files, skipped $SKIPPED"
    [ $APPLIED -gt 0 ] || { theme_revert; return 1; }
    return 0
}

# theme_export_stock DEST: copy the menu's own (stock) images, sounds and skin
# files to DEST, laid out like a theme's files/ folder, as a starting point
# for making a theme. Themes must be off first, or it would copy themed files.
# Not the font (9 MB): a theme's font can be any TrueType font.
theme_export_stock() {
    local dest="$1" need avail d f n
    [ -z "$(theme_mounts)" ] || { log "export: a theme is still on"; return 1; }
    need=$(du -sk "$R"/usr/gp2x/img* 2>/dev/null | awk '{ s += $1 } END { print s + 512 }')
    avail=$(df -k "${dest%/*}" 2>/dev/null | awk 'NR == 2 { print $4 }')
    if [ -n "$avail" ] && [ "$need" -gt "$avail" ]; then
        log "export: needs ${need} KB on the SD card, ${avail} KB free"; return 1
    fi
    set -- "$R"/usr/gp2x/img*
    n=0
    for d in "$@"; do
        n=$((n + 1))
        [ -d "$d" ] || continue
        mkdir -p "$dest/usr/gp2x/${d##*/}" && cp "$d"/* "$dest/usr/gp2x/${d##*/}/" || return 1
        progress $((n * 95 / $#))
    done
    for f in "$R"/usr/gp2x/*.wav; do
        [ -f "$f" ] && { cp "$f" "$dest/usr/gp2x/" || return 1; }
    done
    mkdir -p "$dest/mnt/ubifs/usr/gp2x" || return 1
    for f in main_bg.png list.png; do
        [ -f "$R/mnt/ubifs/usr/gp2x/$f" ] && { cp "$R/mnt/ubifs/usr/gp2x/$f" "$dest/mnt/ubifs/usr/gp2x/" || return 1; }
    done
    sync
    log "export: stock files copied to $dest"
    return 0
}
