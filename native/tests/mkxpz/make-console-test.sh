#!/usr/bin/env bash
# Akeno Gaming Hub - writes the RPG Maker XP test game for the first console test of mkxp-z.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   native/tests/mkxpz/make-console-test.sh [out-dir]   (default: native/build/mkxpz-console-test)
#
# The same self-made RGSS1 game as run.sh (Game.ini + Data/Scripts.rxdata, written with Ruby's
# Marshal; no RTP, no third-party data), but made to be looked at: it draws a blue screen with an
# orange square, reads the picture back, shows the result as text and plays for 20 seconds (or
# until Cross is pressed), then ends. The result also goes to akeno-mkxpz-test.txt in the game
# folder and to akeno.log. Copy the folder "akeno-mkxpz-test" to /data/akeno/games on the PS5.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
native=$(cd "$here/../.." && pwd)
out=${1:-$native/build/mkxpz-console-test}
game="$out/akeno-mkxpz-test"
rm -rf "$game"
mkdir -p "$game/Data"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

printf '[Game]\r\nLibrary=RGSS102E.dll\r\nScripts=Data\\Scripts.rxdata\r\nTitle=Akeno mkxp-z Test\r\nRTP1=\r\n' >"$game/Game.ini"
cat >"$work/main.rb" <<'RUBY'
result = "nicht gelaufen"
lines = []
begin
  back = Sprite.new
  back.bitmap = Bitmap.new(640, 480)
  back.bitmap.fill_rect(0, 0, 640, 480, Color.new(0, 0, 255))
  back.bitmap.fill_rect(100, 100, 200, 200, Color.new(255, 128, 0))
  30.times { Graphics.update }
  shot = Graphics.snap_to_bitmap
  inner = shot.get_pixel(200, 200)
  outer = shot.get_pixel(20, 20)
  ok = inner.red == 255 && inner.green == 128 && inner.blue == 0 && outer.blue == 255 && outer.red == 0
  require 'zlib'
  crc = Zlib.crc32("Akeno")
  result = "RGSS #{$RGSS_VERSION rescue "?"} Ruby #{RUBY_VERSION} innen #{inner.red},#{inner.green},#{inner.blue} " \
           "aussen #{outer.red},#{outer.green},#{outer.blue} zlib #{crc} " + (ok && crc == 670680525 ? "bestanden" : "falsch")
  lines = ["Akeno mkxp-z Test", "Ruby #{RUBY_VERSION}, RGSS #{$RGSS_VERSION rescue '?'}",
           ok ? "Bild zurueckgelesen: bestanden" : "Bild zurueckgelesen: FALSCH", "Kreuz beendet (sonst nach 20 s)"]
rescue Exception => e
  result = "Fehler: #{e.class}: #{e.message}"
  lines = ["Akeno mkxp-z Test", result[0, 60]]
end
begin
  File.open("akeno-mkxpz-test.txt", "w") { |f| f.write(result + "\n") }
rescue Exception
end
text = Sprite.new
text.bitmap = Bitmap.new(640, 160)
text.y = 320
lines.each_with_index { |line, i| text.bitmap.draw_text(8, i * 36, 624, 32, line) }
1200.times do
  Graphics.update
  Input.update
  break if Input.trigger?(Input::C)
end
exit
RUBY
ruby -rzlib -e 'File.binwrite(ARGV[1], Marshal.dump([[1, "Main", Zlib::Deflate.deflate(File.read(ARGV[0]))]]))' \
    "$work/main.rb" "$game/Data/Scripts.rxdata"
echo "$game"
