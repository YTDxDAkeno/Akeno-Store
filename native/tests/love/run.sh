#!/usr/bin/env bash
# Akeno Gaming Hub - host test of the Lua runtime (LÖVE 11.5) through Akeno's play mode.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   native/tests/love/run.sh [akeno binary]   (build: native/tools/love.sh host, make -C native app LOVE=1)
#
# Writes a tiny LÖVE game of its own (conf.lua + main.lua, no third-party data) and plays it three
# ways with `akeno --play=<id>` under Xvfb: as a folder, as a .love file and as a "fused" Windows
# build (a stand-in program header with the game's ZIP appended, as love.exe + game.love). The game
# draws two rectangles, reads the frame back with love.graphics.captureScreenshot, checks two
# pixels and writes the result with love.filesystem.write, i.e. into the profile's saves folder.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
native=$(cd "$here/../.." && pwd)
akeno=${1:-$native/build/host/akeno}
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

src="$work/src"
mkdir -p "$src"
cat >"$src/conf.lua" <<'LUA'
function love.conf(t)
    t.identity = "akeno-love-test"
    t.version = "11.5" -- the LÖVE line this game was made for
    t.window.title = "Akeno LÖVE Test"
    t.window.width = 640
    t.window.height = 480
end
LUA
cat >"$src/main.lua" <<'LUA'
local frame, done = 0, false
local function finish(text)
    love.filesystem.write("akeno-love-test.txt", text .. "\n")
    love.event.quit()
end
function love.draw()
    love.graphics.clear(0, 0, 1)
    love.graphics.setColor(1, 0.5, 0)
    love.graphics.rectangle("fill", 100, 100, 200, 200)
    frame = frame + 1
    if frame == 10 and not done then
        done = true
        love.graphics.captureScreenshot(function(image)
            local ir, ig, ib = image:getPixel(200, 200)
            local orr, og, ob = image:getPixel(20, 20)
            local ok = ir > 0.95 and ig > 0.45 and ig < 0.55 and ib < 0.05 and ob > 0.95 and orr < 0.05
            local major, minor, revision = love.getVersion()
            finish(string.format("LÖVE %d.%d.%d %s, %s innen %.2f,%.2f,%.2f aussen %.2f,%.2f,%.2f %s",
                major, minor, revision, jit and jit.version or _VERSION, love.graphics.getRendererInfo(),
                ir, ig, ib, orr, og, ob, ok and "bestanden" or "falsch"))
        end)
    end
end
LUA

# Layouts: folder, .love, fused program (MZ stand-in + ZIP; LÖVE's PhysFS finds the ZIP at the end).
mkdir -p "$work/folder" "$work/archive" "$work/fused"
cp "$src"/*.lua "$work/folder/"
python3 -I -c 'import sys, zipfile
with zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_DEFLATED) as z:
    for name in ("conf.lua", "main.lua"):
        z.write(sys.argv[2] + "/" + name, name)' "$work/archive/akeno-test.love" "$src"
{ printf 'MZ'; head -c 4094 /dev/zero; cat "$work/archive/akeno-test.love"; } >"$work/fused/AkenoTest.exe"
: >"$work/fused/love.dll"
: >"$work/fused/lua51.dll"

failed=0
play() {
    local id=$1 folder=$2 program=$3
    local data="$work/data-$id"
    mkdir -p "$data/library/$id"
    cat >"$data/library/$id/profile.json" <<EOF
{"schema":1,"id":"$id","title":"Akeno LÖVE Test","engine":"love","runtime":"love","folder":"$folder",
 "program":"$program","saves":"$data/library/$id/saves","source":"import","installed":1}
EOF
    ALSOFT_DRIVERS=null SDL_AUDIODRIVER=dummy AKENO_DATA_DIR="$data" timeout 120 \
        xvfb-run -a -s "-screen 0 1280x720x24" "$akeno" --play="$id" >"$work/log-$id.txt" 2>&1 || true
    local result="$data/library/$id/saves/love/akeno-love-test/akeno-love-test.txt"
    if [[ -f $result ]] && grep -q "bestanden" "$result"; then
        echo "$id: $(cat "$result")"
    else
        echo "$id: FEHLER" >&2
        grep -E "\[play\]" "$work/log-$id.txt" | tail -5 >&2 || true
        tail -10 "$work/log-$id.txt" >&2
        cat "$data/launch/play-error.txt" 2>/dev/null >&2 || true
        failed=1
    fi
}
play love-folder "$work/folder" ""
play love-archive "$work/archive" "akeno-test.love"
play love-fused "$work/fused" "AkenoTest.exe"
exit $failed
