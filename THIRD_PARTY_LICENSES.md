# Drittanbieter und Lizenzen

Akeno-Code: GPL-3.0-or-later ([LICENSE](LICENSE)). Der PS5-Titel linkt GPL-3.0-Komponenten (Runtime,
Startcode), deshalb wird er als Ganzes unter der GPL-3.0 verbreitet.

## Im PS5-Titel enthalten

| Komponente | Version / Commit | Verwendung | Lizenz |
| --- | --- | --- | --- |
| [ps5-native-app-boilerplate](https://github.com/drakmor/ps5-native-app-boilerplate) | `470695e` | `app_crt.cpp`, PIE-Layout, `ps5-native-tool` (Build), `sce_module/libc.prx` | GPL-3.0-or-later |
| [ps5-payload-dev/sdk](https://github.com/ps5-payload-dev/sdk) | v0.42 | Header, Systemstubs, libc++/libc++abi/libunwind (statisch) | GPL-3.0 (Dateien mit eigenen Hinweisen; libc++ Apache-2.0 WITH LLVM-exception) |
| [lowbit/ps5-openrct2](https://github.com/lowbit/ps5-openrct2) Runtime | `e2d9a82` | `ps5/runtime/*` | GPL-3.0 |
| [Oliv3rmoon/Dulcamara](https://github.com/Oliv3rmoon/Dulcamara) (SwanStationPS5) | `6ba3c12` | `native/src/platform/ps5_unlock.cpp`: /data-Freigabe beim Homebrew-Enabler (etaHEN 127.0.0.1:9028, Anfragedatei), angepasst; `renpy7_boot.py`/`renpy7_main.c` (Ren'Py-7-Start) | GPL-3.0-or-later |
| [BlackBearReloaded/ps5-native-app-boilerplate](https://github.com/blackbearreloaded/ps5-native-app-boilerplate) (Lapy-Elevation-Client) | über Dulcamara | `native/src/platform/elevation/*` (Client + Wire-Protokoll) und `ps5/tools/build-lapy-helper.py`; drakmors Boilerplate (470695e) liefert keinen Elevation-Helfer | GPL-3.0-or-later (Wire-Protokoll LGPL-2.1-or-later) |
| [PS5-Lapy-JB-Daemon](https://github.com/blackbearreloaded/PS5-Lapy-JB-Daemon) (Einmal-Helfer) | `57fcc19b` | `assets/payload/lapy.elf`, für PPSA90410 aus Quelle gebaut (nur mit `AKENO_LAPY=1`); gibt den laufenden Akeno-Prozess für `/data` frei. Text: `licenses/Lapy-MIT.txt` | MIT |
| [ps5-payload-dev/sdk](https://github.com/ps5-payload-dev/sdk) (nur für den Lapy-Helfer) | v0.45 | getrennter Toolchain allein zum Bauen von `lapy.elf` | GPL-3.0 (Dateien mit eigenen Hinweisen) |
| [ps5-payload-dev/SDL](https://github.com/ps5-payload-dev/SDL) | `ee4c47dc` + OpenRCT2-Patches | Video, Audio, Controller | zlib |
| [Monocypher](https://github.com/LoupVaillant/Monocypher) | `0d85f98` | Ed25519 | CC0 / BSD-2-Clause |
| [yyjson](https://github.com/ibireme/yyjson) | `9ddba00` | JSON | MIT |
| [miniz](https://github.com/richgel999/miniz) | `293d4db` | ZIP | MIT |
| [PicoSHA2](https://github.com/okdshin/PicoSHA2) | `161cb3f` | SHA-256 | MIT |
| [stb](https://github.com/nothings/stb) | `2c980bb` | Bilder, TrueType, PNG | MIT / Public Domain |
| <!-- html5 --> [stb_vorbis](https://github.com/nothings/stb) | `6b5799b` | Ogg-Vorbis-Ton der HTML5-Runtime (`native/third_party/stb/stb_vorbis.c`) | MIT / Public Domain |
| <!-- html5 --> [QuickJS-ng](https://github.com/quickjs-ng/quickjs) | v0.10.1 (`3c9afc9`) | JavaScript der HTML5-Runtime (nur mit `AKENO_HTML5=1`; `native/tools/quickjs.sh`) | MIT |
| <!-- html5 --> [MDN Breakout](https://github.com/end3r/Gamedev-Canvas-workshop) | `5199692` | Testspiel `native/tests/fixtures/html5/breakout` (nicht im Titel) | Code CC0 1.0 |
| [QR Code generator](https://github.com/nayuki/QR-Code-generator) | v1.8.0 | QR-Codes | MIT |
| [Inter](https://github.com/rsms/inter) | 4.x | Schrift | SIL OFL 1.1 (`native/assets/fonts/Inter-LICENSE.txt`) |
| [EasyRPG Player](https://github.com/EasyRPG/Player) | 0.8.1.1 (`78328fa`) | Eingebaute RPG-Maker-2000/2003-Runtime | GPL-3.0-or-later |
| [liblcf](https://github.com/EasyRPG/liblcf) | 0.8.1 (`92c4450`) | RPG-Maker-Datenformate | MIT |
| [pixman](https://gitlab.freedesktop.org/pixman/pixman) | 0.42.2 (Ubuntu-Quellarchiv, SHA-256 `ea1480ef…`) | Pixel-Operationen der RPG-Maker-Runtime | MIT |
| [libpng](https://github.com/pnggroup/libpng) | 1.6.48 (`ea12796`) | PNG-Grafiken der Spiele | libpng License v2 |
| [zlib](https://zlib.net) | 1.3.2 | Kompression (libpng, Player) | zlib |
| [{fmt}](https://github.com/fmtlib/fmt) | 10.2.1 | Textformatierung (nur Header) | MIT |
| [inih](https://github.com/benhoyt/inih) | r58 | INI-Dateien der Spiele | BSD-3-Clause |
| [libogg](https://xiph.org/ogg/) | 1.3.5 (Ubuntu-Quellarchiv, SHA-256 `c4d91be3…`) | OGG-Container der Spielmusik | BSD-3-Clause |
| [libvorbis](https://xiph.org/vorbis/) | 1.3.7 (Ubuntu-Quellarchiv, SHA-256 `0e982409…`) | OGG-Vorbis-Musik der Spiele | BSD-3-Clause |
| [mpg123](https://www.mpg123.de) (libmpg123) | 1.32.10 (Ubuntu-Quellarchiv, SHA-256 `98867a79…`) | MP3-Musik der Spiele | LGPL-2.1-or-later |
| [SpeexDSP](https://www.speex.org) (Resampler) | 1.2.1 (Ubuntu-Quellarchiv, SHA-256 `8c777343…`) | Abtastratenwandlung und Tonhöhe der Musik | BSD-3-Clause |
| [WHATWG Encoding Standard](https://github.com/whatwg/encoding), Index-Tabellen | `7d2e3e0` | Zeichensätze der Spiele ohne ICU (Shift_JIS/CP932, CP949, GBK, Big5, Windows-125x) | BSD-3-Clause (Teile im Quellcode; Standard CC BY 4.0) |
| [Prospero Win](https://github.com/mpereiraesaa/prospero-win) | v0.3.0 (`404cac6`) | Titelseite der Windows-Runtime: PRX-Lader, Startsequenz, VideoOut/AGC, DualSense, AudioOut, USB-HID, Bildschirmtastatur, Profilparser (`native/tools/wine.sh`); `native/src/play/windows/akeno_wine.c` ist aus `native/wine64_main.c` abgeleitet. Ohne Launcher, `/data`-Helfer und Rechte-Client. Text: `licenses/Prospero-Win-LGPL-2.1.txt` | LGPL-2.1-or-later |

**Zur Laufzeit geladen, nicht im Titel:** die Komponente `wine` (Prospero-Win-Release v0.3.0 aus dem
signierten ProsperoStore-Katalog: Wine-PRX- und PE-Module, Mesa/Zink, Schriften; LGPL-2.1-or-later und
weitere, siehe `notices/THIRD_PARTY.md` im installierten Komponentenordner). Akeno verteilt diese Dateien
nicht selbst.

Die Bibliotheksdateien sind mit den SHA-256-Werten aus ProsperoStores `third_party/STORE_SOURCES.json`
geprüft übernommen. Designvorlagen ohne Codeübernahme: MihawkOS/PS5_RetroArch-Forwarder
(Start-Payload, Kacheln), ProsperoStore (`sceHttp`-Transport, Titelordner-Regeln, `_fstatfs`).

<!-- GL foundation (native/tools/opengl.sh) -->
## Nur in GL-Builds (`AKENO_GL=1 bash ps5/build.sh`, Standard: aus)

| Komponente | Version / Commit | Verwendung | Lizenz |
| --- | --- | --- | --- |
| [ps5-opengl](https://github.com/darkxex/ps5-opengl) | 1.0.2 (`6b6bb20`) | OpenGL 4.6 / EGL auf der PS5, Diagnose „OpenGL-Test" | GPL-3.0-or-later |
| [Mesa](https://mesa3d.org) | 26.2.0 (`9f0a761`) + ps5-opengl-Patch | GL-Frontend, GLSL, NIR, Gallium | MIT (einzelne Dateien BSD, Khronos, SGI-B-2.0; Texte in `licenses/ps5-opengl/`) |
| [OpenGNM PSBC](https://github.com/PS4-OpenGNM/opengnm-psbc) | `a92a122` + ps5-opengl-Patch | Shader-Compiler (ACO) | MIT |
| [OpenGNM](https://github.com/PS4-OpenGNM/opengnm) | `4b295ca` | GPU-Register und Pakete | MIT |

<!-- mkxp-z --> Nur in Titeln mit `AKENO_GL=1 AKENO_MKXPZ=1` (`native/tools/mkxpz.sh ps5`; Lizenztexte unter
`licenses/mkxp-z/` im Titel):

| Komponente | Version / Commit | Verwendung | Lizenz |
| --- | --- | --- | --- |
| [mkxp-z](https://github.com/mkxp-z/mkxp-z) | v2.4.2 (`290ffe1`) + `native/src/play/mkxpz/mkxp-z-akeno.patch` | RPG Maker XP/VX/VX Ace | GPL-2.0-or-later |
| [mkxp-z/ruby](https://github.com/mkxp-z/ruby) | mkxp-z-3.1.3 (`4d85560`) | Ruby 3.1 statisch mit Erweiterungen, `.rb`-Teile der Standardbibliothek | Ruby-Lizenz / BSD-2-Clause |
| [tsukuru-player](https://github.com/tragicdiscordly-spec/tsukuru-player) | `9cdcf19` | Teil 1 des mkxp-z-Patches, `native/assets/mkxpz/rgss_compat.rb`, Ruby-Erweiterungsliste | GPL-3.0-or-later |
| [OpenAL Soft](https://github.com/kcat/openal-soft) | 1.23.1 (`d3875f3`) | Ton (SDL2-Ausgabe) | LGPL-2.0-or-later (statisch; Quelle und Bauskript liegen offen) |
| [SDL_sound](https://github.com/mkxp-z/SDL_sound) (mkxp-z-Fork) | `cfb2533` | Tondecoder | zlib |
| [SDL_image](https://github.com/libsdl-org/SDL_image) | 2.8.2 (`abcf63a`) | Bilder (stb_image) | zlib |
| [SDL_ttf](https://github.com/libsdl-org/SDL_ttf) | 2.22.0 (`4a318f8`) | Schrift | zlib |
| [FreeType](https://github.com/freetype/freetype) | 2.13.2 (`920c550`) | Schrift | FTL |
| [PhysicsFS](https://github.com/icculus/physfs) | 3.2.0 (`eb3383b`) | Dateizugriff, RGSS-Archive | zlib |
| [Theora](https://github.com/xiph/theora) | 1.1.1 (`7ffd8b2`) | Videos (`Graphics.play_movie`) | BSD-3-Clause |
| libogg/libvorbis, pixman, zlib | EasyRPG-Pins bzw. Payload-SDK | eigene Kopien im mkxp-z-Objekt | BSD-3-Clause / MIT / zlib |

<!-- Ren'Py 7 (native/tools/renpy7.sh) -->
### Nur mit `AKENO_GL=1 AKENO_RENPY=1` (Ren'Py 7, Standard: aus)

| Komponente | Version / Commit | Verwendung | Lizenz |
| --- | --- | --- | --- |
| [Oliv3rmoon/Dulcamara](https://github.com/Oliv3rmoon/Dulcamara) | v2.1.5 | Build-Rezept Ren'Py 7 (Pins, CPython-/FFmpeg-Patches, `Setup.local`, `wheels.txt` in `native/tools/renpy7/`), Start `renpy7_main.c`/`renpy7_boot.py` angepasst aus `src/core/renpy/python2.c`/`boot2.py`, libc-Ersatz nach `ps5_libc.c` | GPL-3.0-or-later |
| [Ren'Py](https://github.com/renpy/renpy) | 7.8.7.25031702 (`b38cc6a`) | Motor `assets/renpy7` und Cython-Module | MIT (Teile LGPL) |
| [pygame_sdl2](https://github.com/renpy/pygame_sdl2) | Zweig `fix-7` (`567424f`) | SDL-Anbindung | zlib, Teile LGPL-2.1 |
| [CPython](https://github.com/python/cpython) | v2.7.18 (`8d21aa2`) | Interpreter, Standardbibliothek | PSF-2.0 |
| [FFmpeg](https://github.com/FFmpeg/FFmpeg) | n4.3.1 (`6b6b9e5`), nur LGPL-Teile | Ton und Film | LGPL-2.1-or-later |
| FreeType 2.13.2 (`920c550`), HarfBuzz 8.3.0, FriBidi 1.0.13, SDL2_image 2.8.2, libpng 1.6.43 (`ed217e3`), libjpeg-turbo 3.0.2, libwebp 1.3.2 (`ca33220`), bzip2 1.0.8 | SHA-256 bzw. Commit in `native/tools/renpy7.sh` | Schrift, Bidi, Bilder, Kompression | FTL, MIT, LGPL-2.1, zlib, libpng, IJG/BSD, BSD-3-Clause, bzip2 |
| Python-Pakete (six, future, rsa, pyasn1, ecdsa, urllib3, certifi, idna, requests, chardet, typing, PySocks) | `native/tools/renpy7/wheels.txt` (SHA-256) | im Motor `lib/site-packages`, je mit Lizenz | MIT, BSD, Apache-2.0, MPL-2.0, LGPL-2.1 (chardet) |

Lizenztexte im Titel: `licenses/renpy7-*`. Die LGPL-Teile sind statisch in den GPL-3.0-Titel gelinkt, dessen
Quelltext vollständig veröffentlicht ist; sie lassen sich ersetzen und neu linken.
<!-- end Ren'Py 7 -->

<!-- end GL foundation -->

## Host-Build

SDL2 und libcurl der Distribution; der Python-Host-Hub nutzt nur die Standardbibliothek.

## Inhalte

Signal Drift (Host-Hub) steht unter MIT ([licenses/SIGNAL-DRIFT.txt](licenses/SIGNAL-DRIFT.txt)).
Katalogtexte und Artwork gehören den jeweiligen Entwicklern und werden zur Laufzeit von den Stores
geladen. Der Test-Fixture-Ordner `native/tests/fixtures/prosperostore` enthält einen unveränderten,
signierten Katalogstand (siehe dortige NOTICE).
