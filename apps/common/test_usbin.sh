#!/usr/bin/env bash
# usbin.h's XInput decoding and usbpads.txt, built and run on the PC.
#   apps/common/test_usbin.sh
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
W=$(mktemp -d "${TMPDIR:-/tmp}/usbin-test.XXXXXX")
# kept only when a check fails (or KEEP=1); /tmp is RAM and fills
trap 'st=$?; if [ $st = 0 ] && [ "${KEEP:-0}" != 1 ]; then rm -r -- "$W"; else echo "test folder kept: $W"; fi' EXIT
gcc -O2 -Wall -Wextra -o "$W/test_usbin" "$HERE/test_usbin.c"
"$W/test_usbin" "$W/usbpads.txt"
