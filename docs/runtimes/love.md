# LÖVE (Lua): Runtime `love`

Stand 29. November 2026, Akeno `01.006.000`. Nichts davon lief bisher auf einer PS5.

LÖVE ist auf itch.io eine der häufigsten Engines für kleine und Jam-Spiele; viele werden als
`.love`-Datei oder als Windows-Build mit `love.dll` („fused“) verteilt. Akeno spielt beide Formen
mit seiner eigenen LÖVE-Laufzeit, ein Windows-Build braucht dafür kein Wine.

## Stufen

| Funktion | Stufe | Nachweis |
| --- | --- | --- |
| Erkennung: Ordner mit `main.lua`, `.love`, Windows-Build mit `love.dll` + `lua51.dll` (ZIP am Programmende), Version aus `conf.lua` | Implementiert · Unter Linux getestet | `make -C native engines-unit` (66 Prüfungen für alle Engines dieser Datei) |
| Spielmodus-Backend (`native/src/play/love_backend.cpp`, Schalter `LOVE=1` / `AKENO_WITH_LOVE`) | Implementiert · Unter Linux getestet | `make -C native love-test`: eigenes Testspiel als Ordner, `.love` und fused `.exe` über `akeno --play`, Bild zurückgelesen (Pixel geprüft), Ergebnis über `love.filesystem.write` im Spielstandordner des Profils – alle drei **bestanden** (LÖVE 11.5, LuaJIT 2.1, llvmpipe) |
| LuaJIT 2.1 für die PS5 (nur Interpreter) | **Für PS5 kompiliert** (statische Bibliothek, Test-ELF gelinkt, `check-module.py` ohne Befund) | `native/tools/love.sh ps5-luajit` |
| LÖVE selbst für die PS5 | Probe-Übersetzung: **304 von 328** C++-Dateien von LÖVE 11.5 übersetzen mit `ps5-c++` (`-fexceptions -frtti`, wie EasyRPG) gegen Akenos PS5-SDL2 und das PS5-LuaJIT; die 24 übrigen scheitern nur an fehlenden Headern der Abhängigkeiten (OpenAL 7, Ogg 4, zlib 3, FreeType 3, modplug 2, Vorbis 1, mpg123 1, enet-Include-Pfad 1) und 2 reinen Windows-Dateien. Nicht gelinkt | Probe am 29.11. (nicht als Skript eingecheckt) |
| Auf PS5 gestartet / Gameplay verifiziert | – | – |

Standard-Build: `LOVE=0` (Host) bzw. nicht im PS5-Build. Die Runtime erscheint als „Geplant“, bis
LÖVE für die Konsole linkt. Sie initialisiert sich nur im Spielmodus für ein Profil mit
`"runtime": "love"`; der Hub-Start berührt sie nie.

## Komponenten und Lizenzen

| Komponente | Pin | Lizenz |
| --- | --- | --- |
| [LÖVE](https://github.com/love2d/love) | `11.5` = `6eb8d546736d5915a8b5af30b2cf33456dfdcb1a` | zlib |
| [LuaJIT](https://github.com/LuaJIT/LuaJIT) | `v2.1` = `b82d612fe6d4d9901e63cb9fb9d7ddd201b03180` | MIT |
| In LÖVE enthalten: PhysFS, Box2D, glad, lodepng, stb, utf8, … | im LÖVE-Quellbaum | zlib, MIT, BSD |
| Host: SDL2, OpenAL Soft, FreeType, libmodplug, Vorbis, Theora, mpg123 | Ubuntu-24.04-Pakete | zlib, LGPL-2.0+ (OpenAL, mpg123), Public Domain (modplug), BSD |

Alles mit Akenos GPL-3.0-or-later vereinbar. Für den PS5-Build kommen OpenAL Soft (LGPL, statisch
gelinkt: Objektdateien oder Quellen für das Neulinken mitliefern) und FreeType (FTL/GPL-2.0) dazu.

## Einbau in Akeno

- **Erkennung** (`native/src/runtime/engines.cpp`, Blöcke `// ---- LÖVE` in `runtimes.cpp`):
  - Ordner mit `main.lua`, wenn `conf.lua` oder `main.lua` `love.` aufruft (Solar2D und andere
    nutzen auch `main.lua`), auch ein bis zwei Ordner tiefer wie in Download-ZIPs.
  - `.love`: ZIP mit `main.lua` an der Wurzel.
  - Fused-Windows-Build: `love.dll` und `lua51.dll` neben einer `.exe`, an deren Ende ein ZIP mit
    `main.lua` hängt. Akeno liest den End-of-Central-Directory-Satz und rechnet den Versatz des
    angehängten Archivs aus. Solange die LÖVE-Runtime im Build fehlt, die Windows-Runtime aber da
    ist, bleibt so ein Spiel bei der Windows-Runtime (wie Godot-Windows-Exporte).
  - Version: `t.version = "11.4"` aus `conf.lua` (Kommentare werden übersprungen). Spiele für
    **LÖVE 0.10 und älter** gelten als nicht spielbar („andere API, ältere LÖVE fehlt“): Farben
    0–255 statt 0–1, umbenannte Module. Ohne Versionsangabe startet Akeno mit 11.5 und sagt das.
- **Spielmodus:** LÖVE bekommt den Ordner, die `.love` oder die fused `.exe` als Argument (LÖVEs
  PhysFS hängt das ZIP am Programmende ein). Spielstände schreibt LÖVE nach
  `$XDG_DATA_HOME/love/<identity>`; Akeno setzt `XDG_DATA_HOME` auf den Spielstandordner des
  Profils. Den Spielordner beschreibt Akeno nicht.
- **Host-Testweg:** `LOVE=1` startet die LÖVE-Binärdatei aus `native/tools/love.sh host` als eigenen
  Prozess (wie `MKXPZ=1`). **Konsole:** LÖVE soll als `akeno_love_main` in den Titel gelinkt werden
  und läuft über die Host-Schicht (`akeno_host_begin` wählt in GL-Builds SDLs Treiber „ps5gl“,
  bevor LÖVE sein GL-Fenster öffnet).

```sh
sudo apt install cmake ninja-build libsdl2-dev libopenal-dev libfreetype-dev libluajit-5.1-dev \
  libmodplug-dev libvorbis-dev libtheora-dev libmpg123-dev zlib1g-dev xvfb
native/tools/love.sh host          # LÖVE 11.5 nach native/build/love/host/bin/love (rund 2 min mit 2 Kernen)
make -C native love-test           # baut native/build/host-love/akeno (LOVE=1) und spielt das Testspiel dreimal
native/tools/love.sh ps5-luajit    # LuaJIT für x86_64-sie-ps5 + Link-Prüfung
```

## LuaJIT auf der PS5

LuaJIT 2.1 kennt die PS5 selbst (`__PROSPERO__` → `LJ_TARGET_PS5`, `LJ_TARGET_CONSOLE`): Der JIT ist
aus (`LJ_OS_NOJIT`), weil ein Titel keinen beschreib- und ausführbaren Speicher bekommt; es läuft der
schnelle Assembler-Interpreter. Akeno baut über LuaJITs Makefile mit `ps5/tools/ps5-cc` und denselben
Schaltern wie LuaJITs eigenes `src/ps5build.bat`: `LUAJIT_DISABLE_JIT`, `LUAJIT_DISABLE_FFI`
(FFI-Callbacks bräuchten erzeugten Code), `LUAJIT_USE_SYSMALLOC`, `LUAJIT_NO_UNWIND`. `buildvm` läuft
auf dem Build-PC und bekommt dieselben Schalter, sonst passen die Bibliothekstabellen nicht.
Folge für Spiele: Code, der `require("ffi")` zwingend braucht, läuft nicht (LÖVE selbst nutzt FFI nur
optional). Leistung: Interpreter statt JIT – für 2D-Spiele meist ausreichend, unter Last zu messen.

## Was für LÖVE auf der PS5 fehlt (geschätzt 1–2 Wochen bis zum ersten Konsolentest)

1. **GL-Fenster:** LÖVE 11 rendert mit OpenGL 2.1/3.3 bzw. GLES 2/3 über SDL. Dafür braucht es den
   SDL-Treiber „ps5gl“ aus GL-Builds (`AKENO_GL=1`, siehe [opengl.md](opengl.md)) – vorhanden,
   aber auf der Konsole ungetestet.
2. **Abhängigkeiten cross-bauen:** FreeType, OpenAL Soft mit SDL2-Ausgabe (statt ALSA/Pulse),
   libmodplug, Theora, Vorbis/Ogg, zlib, mpg123. Ogg/Vorbis/mpg123/zlib stecken schon im
   EasyRPG-Archiv; für LÖVE müssen sie ohne doppelte Symbole geteilt werden (gemeinsame
   Bibliothek oder Symbolisolierung). Notfalls Theora (`love.video`) und modplug zuerst weglassen.
3. **LÖVE einbetten:** `love.cpp` → `akeno_love_main`, Rückkehr zum Hub über die Host-Schicht
   (`akeno_host_should_return` in `love.run` bzw. im Ereignis-Pump), Vollbild 1920×1080 erzwingen,
   DualSense ist über SDL schon ein GameController (LÖVE `love.joystick`/`gamepad*`).
4. **Konsolentest:** Bild, Ton, Pad, Spielstände, Rückkehr.

## Was der Konsolentest prüfen soll (sobald LÖVE für die PS5 gebaut ist)

1. Das Testspiel aus `native/tests/love/run.sh` (ein Ordner, eine `.love`, eine fused `.exe`) in die
   Bibliothek importieren und starten: orangenes Quadrat auf Blau, danach Rückkehr zum Hub.
2. Datei `<Daten>/library/<id>/saves/love/akeno-love-test/akeno-love-test.txt` muss „bestanden“
   enthalten.
3. Ein echtes LÖVE-11-Spiel mit Pad-Unterstützung (Steuerung, Ton, Spielstand nach Neustart).
