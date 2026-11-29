#!/usr/bin/env bash
# Akeno Gaming Hub - starts real open-source Java games through Akeno's JVM path on the Linux host.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   bash tests/java/games.sh <akeno built with JAVA=1> <folder with the JARs>
#
# The JARs are the publishers' official GitHub release assets (not in the repo, not redistributed):
#   Mindustry.jar    https://github.com/Anuken/Mindustry/releases/latest/download/Mindustry.jar (GPL-3.0)
#   ShatteredPD.jar  https://github.com/00-Evan/shattered-pixel-dungeon/releases/download/v4.0.3/ShatteredPD-v4.0.3-Java.jar (GPL-3.0)
# Each game runs for a few seconds under Xvfb (Mesa llvmpipe); the check is that the game's
# engine came up inside Akeno's process (its own log lines in java.log), not that it is playable.
set -euo pipefail

akeno=${1:?usage: games.sh <akeno> <jar folder>}
jars=$(cd "${2:?usage: games.sh <akeno> <jar folder>}" && pwd)
seconds=${GAME_SECONDS:-25}
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
export AKENO_DATA_DIR="$work/data"
unset JAVA_TOOL_OPTIONS _JAVA_OPTIONS JDK_JAVA_OPTIONS
failures=0

game() { # id jar pattern what
    local folder="$work/data/library/$1/game"
    [[ -f $jars/$2 ]] || { echo "  skip: $2 missing"; return; }
    mkdir -p "$folder"
    ln -s "$jars/$2" "$folder/$2"
    cat >"$work/data/library/$1/profile.json" <<EOF
{"schema": 1, "id": "$1", "title": "$1", "engine": "java", "runtime": "java",
 "folder": "$folder", "saves": "$work/data/library/$1/saves", "program": "$2", "arguments": "",
 "source": "import"}
EOF
    timeout "$seconds" xvfb-run -a -s "-screen 0 1280x720x24" "$akeno" --play="$1" >"$work/$1.out" 2>&1 || true
    local log="$work/data/library/$1/saves/java.log"
    if grep -qE -- "$3" "$log" 2>/dev/null; then
        echo "  ok: $4"
    else
        echo "  FAIL: $4"
        failures=$((failures + 1))
    fi
    echo "  --- $1 java.log (tail)"; tail -15 "$log" 2>/dev/null | sed 's/^/    /'
    echo "  --- $1 Akeno log (tail)"; grep -E "\[java\]|\[jvm\]|\[play\]" "$work/$1.out" | tail -8 | sed 's/^/    /'
}

echo "== Mindustry (Arc, SDL2 backend)"
game mindustry Mindustry.jar "\[GL\] Version|Total time to load" "Mindustry: Arc/SDL started in Akeno's JVM"
echo "== Shattered Pixel Dungeon (libGDX, LWJGL 3)"
game shpd ShatteredPD.jar "\[Controllers\] added manager" "Shattered Pixel Dungeon: libGDX started in Akeno's JVM"
((failures == 0)) || { echo "games: $failures failures"; exit 1; }
echo "games: all started"
