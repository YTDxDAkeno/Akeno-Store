#!/usr/bin/env bash
# Akeno Gaming Hub - plays MDN Breakout (tests/fixtures/html5/breakout, CC0) through Akeno's real
# play mode (--play) in an X server without a screen, holds ArrowRight for 30 frames and writes a
# screenshot of the composed game screen. Usage: tests/html5/play.sh <akeno binary> <work dir>
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
here=$(cd "$(dirname "$0")/../.." && pwd)
akeno=$1
work=$2
rm -rf "$work"
mkdir -p "$work/data/library/breakout"
cat >"$work/data/library/breakout/profile.json" <<EOF
{"schema":1,"id":"breakout","title":"MDN Breakout","developer":"MDN","engine":"html5","runtime":"html5",
 "folder":"$here/tests/fixtures/html5/breakout","saves":"$work/saves","program":"","workdir":"","arguments":"",
 "source":"import","version":"","cover":"","sha256":"","owned_files":false,"installed":0,"last_played":0}
EOF
cd "$work"
AKENO_DATA_DIR="$work/data" AKENO_HTML5_FRAMES=${FRAMES:-90} AKENO_HTML5_SHOT="$work/shot.png" \
    AKENO_HTML5_KEYS="40:ArrowRight+,70:ArrowRight-" SDL_AUDIODRIVER=${SDL_AUDIODRIVER:-dummy} \
    timeout 60 xvfb-run -a -s "-screen 0 1280x720x24" "$akeno" --play=breakout 2>&1 | grep -E "\[html5\]|\[play\]" || true
test -s "$work/shot.png"
echo "screenshot: $work/shot.png"
