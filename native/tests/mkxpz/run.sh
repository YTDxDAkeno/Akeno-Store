#!/usr/bin/env bash
# Akeno Gaming Hub - host test of the RPG Maker XP runtime (mkxp-z) through Akeno's play mode.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   native/tests/mkxpz/run.sh [akeno binary]   (build: make -C native app MKXPZ=1, tools/mkxpz.sh host)
#
# Builds a tiny RGSS1 game of its own (Game.ini + Data/Scripts.rxdata written with Ruby's
# Marshal; no RTP, no third-party data), registers it as a library profile in a scratch data
# folder and plays it with `akeno --play=<id>` under Xvfb. The game script draws a sprite,
# reads the screen back with Graphics.snap_to_bitmap and writes the result next to itself.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
native=$(cd "$here/../.." && pwd)
akeno=${1:-$native/build/host/akeno}
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
game="$work/game"
mkdir -p "$game/Data" "$work/data/library/mkxpz-test"

printf '[Game]\r\nLibrary=RGSS102E.dll\r\nScripts=Data\\Scripts.rxdata\r\nTitle=Akeno mkxp-z Test\r\nRTP1=\r\n' >"$game/Game.ini"
cat >"$work/main.rb" <<'RUBY'
result = "nicht gelaufen"
begin
  sprite = Sprite.new
  sprite.bitmap = Bitmap.new(640, 480)
  sprite.bitmap.fill_rect(0, 0, 640, 480, Color.new(0, 0, 255))
  sprite.bitmap.fill_rect(100, 100, 200, 200, Color.new(255, 128, 0))
  30.times { Graphics.update }
  shot = Graphics.snap_to_bitmap
  inner = shot.get_pixel(200, 200)
  outer = shot.get_pixel(20, 20)
  ok = inner.red == 255 && inner.green == 128 && inner.blue == 0 && outer.blue == 255 && outer.red == 0
  result = "RGSS #{$RGSS_VERSION rescue "?"} Ruby #{RUBY_VERSION} innen #{inner.red},#{inner.green},#{inner.blue} " \
           "aussen #{outer.red},#{outer.green},#{outer.blue} " + (ok ? "bestanden" : "falsch")
rescue Exception => e
  result = "Fehler: #{e.class}: #{e.message}"
end
File.open("akeno-mkxpz-test.txt", "w") { |f| f.write(result + "\n") }
exit
RUBY
ruby -rzlib -e 'File.binwrite(ARGV[1], Marshal.dump([[1, "Main", Zlib::Deflate.deflate(File.read(ARGV[0]))]]))' \
    "$work/main.rb" "$game/Data/Scripts.rxdata"

cat >"$work/data/library/mkxpz-test/profile.json" <<EOF
{"schema":1,"id":"mkxpz-test","title":"Akeno mkxp-z Test","engine":"rpgmakerxp","runtime":"mkxpz",
 "folder":"$game","saves":"$work/data/library/mkxpz-test/saves","source":"import","installed":1}
EOF
ALSOFT_DRIVERS=null AKENO_DATA_DIR="$work/data" timeout 120 xvfb-run -a -s "-screen 0 1280x720x24" "$akeno" --play=mkxpz-test >"$work/log.txt" 2>&1 || true
grep -E "\[play\]" "$work/log.txt" || true; [[ -z ${MKXPZ_TEST_LOG:-} ]] || cp "$work/log.txt" "$MKXPZ_TEST_LOG"
if [[ ! -f $game/akeno-mkxpz-test.txt ]]; then
    tail -20 "$work/log.txt"
    cat "$work/data/launch/play-error.txt" 2>/dev/null || true
    echo "mkxp-z test: no result" >&2
    exit 1
fi
cat "$game/akeno-mkxpz-test.txt"
grep -q "bestanden" "$game/akeno-mkxpz-test.txt"
