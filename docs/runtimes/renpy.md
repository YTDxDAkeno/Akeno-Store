# Ren'Py / Python: Runtime `renpy`

Stand 29. November 2026, Akeno `01.006.004`. Nichts davon lief bisher auf einer PS5.

## Ren'Py 7 (Python 2.7) für Ren'Py-6.99- und 7-Spiele: Stufen

| Funktion | Stufe | Nachweis |
| --- | --- | --- |
| Versionswahl pro Spiel: 8.x → Ren'Py 8, 6.x/7.x → Ren'Py 7 (`engines::renpy_engine`, beim Erkennen und beim Start) | Implementiert · Unter Linux getestet (u. a. DDLC-Layout 6.99.12) | `make -C native engines-unit`, `renpy7-unit` |
| Ren'Py 7.8.7 + CPython 2.7.18 + pygame_sdl2 auf dem Host, eingebettet wie auf der Konsole (`renpy7_main.c`, `renpy7_boot.py`, 63 statisch eingebaute Cython-Module) | **Unter Linux getestet**: „The Question“ als 6.99.12-Spiel markiert über `akeno --play`: Akeno wählt Ren'Py 7, Testlauf Start → Auswahl „To ask her later.“ → Ende → Hauptmenü bestanden, `gl2` auf llvmpipe, Spielstände im Profilordner. Eingaben simuliert (Ren'Pys Testrunner) | `native/tools/renpy7.sh host`, `make -C native renpy7-test` |
| PS5-Bibliotheken (bzip2, libpng 1.6.43, libjpeg-turbo 3.0.2, libwebp 1.3.2, FreeType 2.13.2, HarfBuzz 8.3.0, FriBidi 1.0.13, SDL2_image 2.8.2, FFmpeg 4.3.1 LGPL-Decoder) | **Für PS5 kompiliert** | `native/tools/renpy7.sh ps5-deps` |
| CPython 2.7.18 für die PS5 (`libpython2.7.a`, Module aus `Setup.local` fest eingebaut) | **Für PS5 kompiliert** | `renpy7.sh ps5-python` |
| Ren'Pys und pygame_sdl2s Module für die PS5, `libakeno-renpy7.a` (65 MB) | **Für PS5 kompiliert**; Link-Prüfprogramm mit Akenos SDL2 (GL) + ps5-opengl ohne offene Symbole, `check-module.py` ohne Befund | `renpy7.sh ps5` |
| Im Titel: `AKENO_GL=1 AKENO_RENPY=1 bash ps5/build.sh` (eboot + `assets/renpy7`, 22 MB, Lizenzen `licenses/renpy7-*`) | **Für PS5 kompiliert** (gelinkt, signiert); nicht im Standard-Build | `ps5/build.sh` |
| Robuster Start im eingeschränkten Prozess (`renpy7_boot.py`, 01.006.006): absolute Pfade statt `chdir`, Stufenzeilen `[renpy7] stage: …`, Ren'Pys `log.txt`/`traceback.txt` zeilenweise in `akeno.log`, Ausnahme → zurück zum Hub mit Meldung statt stillem Absturz, GL-Anfrage auf den `ps5gl`/G19-Vertrag beschränkt | **Implementiert** (Syntax geprüft); Host-Testweg unverändert grün | für PS5 kompiliert (Datenskript, mit `assets/renpy7` verpackt) | ⬜ |
| Auf PS5 gestartet / Gameplay verifiziert | – (keine Konsole) | Konsolentest unten |
| Ren'Py 8 auf der PS5 | nicht begonnen (CPython 3.12 kompiliert, Module fehlen); Ren'Py-8-Spiele zeigen im Ren'Py-7-Build eine Begründung | – |

Der Absturz von `01.006.005` („Ren'Py 7 starting“, dann nichts) war im eingeschränkten `/data`-Prozess begründet:
Ren'Py übernahm `stdout`/`stderr` in sein eigenes `log.txt`, und ein GL-Kontext, den der `ps5gl`-Treiber ablehnt
(Debug-/Shared-/GLES-Kontext, falsche Version → G19), beendete den Start ohne weitere Zeile. `renpy7_boot.py` kippt
jetzt Ren'Pys `log.txt`/`traceback.txt` zurück in `akeno.log`, beschränkt die GL-Anfrage über einen Wrapper um
`pygame_sdl2.display.gl_set_attribute` auf genau das, was `integration/SDL2/SDL_ps5g19.c` akzeptiert (ein ungeteilter
Kontext ohne Flags, 3.3–4.6 Core oder Compatibility, kein MSAA/sRGB), und kehrt bei jeder Ausnahme mit Meldung zum Hub
zurück. Auf dem Linux-Host (llvmpipe) greift die GL-Beschränkung nicht, der Host-Testweg bleibt also unverändert.
Mit der `/data`-Freigabe (Route 1–3, `docs/stability.md`) gelingt zusätzlich `chdir`, sonst reichen die absoluten Pfade.

Konsolentest Ren'Py 7 (`AKENO_GL=1 AKENO_RENPY=1 bash ps5/build.sh`, Titel installieren):

1. Ein Ren'Py-7-Spiel (z. B. „The Question“ aus Ren'Py 7.8 SDK oder ein freies itch.io-Spiel mit Ren'Py 7.x)
   importieren. Die Bibliothek muss „Ren'Py 7.x … läuft mit Python 2.7: Akeno spielt es mit Ren'Py 7.8.7“ zeigen.
2. Starten. `akeno.log` muss zeigen: `[play] Ren'Py 7.x.y for … with renpy7`, `[renpy7] Python 2.7.18 … started`,
   `[renpy7] Ren'Py 7 starting`. Hauptmenü erscheint (GL über `ps5gl`), Ton spielt.
3. DualSense: Kreuz = weiter, Auswahl treffen, Optionen/Kreis = Spielmenü, Speichern, Titel beenden,
   neu starten, Laden (Spielstände unter `<Profil>/saves`).
4. Touchpad + Options 2 s: Akeno sendet SDL_QUIT (Ren'Py fragt evtl. „Wirklich beenden?“), zurück zum Hub.
5. Doki Doki Literature Club (6.99.12, vom Nutzer selbst bezogen): Start, Gedicht-Minispiel, erste Speicherung.
6. Bei Absturz: `akeno.log` und `<Spiel>/log.txt`/`traceback.txt` zurückgeben.

Risiken: (a) das `environ` der Konsole – Python liest jetzt eine eigene kleine Umgebung (Dulcamaras Absturz);
(b) libc-Funktionen, die nur gelinkt, nie auf der Konsole aufgerufen wurden (`ps5_python2_shims.c`);
(c) Ren'Pys `gl2` auf ps5-opengl/Mesa (Dulcamara: GL 2.0 ohne Profil funktioniert dort); (d) Speicher: Ren'Py 7
mit großen Spielen (Bild-Cache); (e) Spiele mit eigenem Python, das Interna von 6.99 nutzt; DDLC schreibt in `game/`.


Ren'Py ist die Engine der meisten Visual Novels auf itch.io. Ren'Py hat **keinen Software-Renderer**
(`gl2`, `angle2`, `gles2` setzen alle GL/GLES voraus), deshalb hängt die Runtime auf der Konsole an
der GL-Grundlage ([opengl.md](opengl.md)).

## Stufen

| Funktion | Stufe | Nachweis |
| --- | --- | --- |
| Erkennung `game/*.rpa`/`.rpy`/`.rpyc`, Ren'Py-Version aus `renpy/vc_version.py` (7.4+, 8) bzw. `renpy/__init__.py` (`version_tuple`, 6 bis 7.3), sonst Python-Linie aus `lib/py3-*` / `lib/linux-x86_64` | Implementiert · Unter Linux getestet | `make -C native engines-unit` |
| Versionswahl: Ren'Py 8 (Python 3) → Ren'Py 8; Ren'Py 6/7 (Python 2.7) → Ren'Py 7 (Build mit `AKENO_WITH_RENPY7`), sonst „nicht spielbar“ mit Begründung | Implementiert · Unter Linux getestet | `engines-unit` |
| Spielmodus-Backend (`native/src/play/renpy_backend.cpp`, Schalter `RENPY=1` / `AKENO_WITH_RENPY`) | Implementiert · Unter Linux getestet | `make -C native renpy-test` |
| Ren'Py 8.5.3 + CPython 3.12.12 auf dem Host, „The Question“ über `akeno --play` | **Unter Linux getestet**: Ren'Pys eigener Testlauf `bad_end` (Start, Dialoge, Auswahl, Ende, zurück ins Hauptmenü) **bestanden**, Renderer `gl2` auf llvmpipe, Spielstände im Profilordner. Eingaben simuliert (Ren'Pys Testrunner), kein Mensch | `make -C native renpy-test` |
| CPython 3.12.12 für die PS5 (`libpython3.12.a`) | **Für PS5 kompiliert**: Kern-Interpreter gelinkt, `check-module.py` ohne Befund; Standardbibliothek-Erweiterungen noch nicht statisch eingebaut | `native/tools/renpy.sh ps5-python` |
| Ren'Py-Module (54 Cython-Module, `renpy.pygame`) für die PS5 | nicht begonnen | – |
| Auf PS5 gestartet / Gameplay verifiziert | – | – |

Bekannt auf dem Host: Ren'Pys Testfall `good_end` lief bis `script.rpy` Zeile 190 und überschritt
dann die 2-Sekunden-Grenze, die `testcases.rpy` für „advance until“ setzt (Software-GL unter
Xvfb, Rechner ausgelastet). `bad_end` ist deshalb der Standardtest; `RENPY_TESTCASE=good_end`
probiert den anderen.

Standard-Build: `RENPY=0`, nicht im PS5-Build. Die Runtime initialisiert sich nur im Spielmodus für
ein Profil mit `"runtime": "renpy"`.

## Plan: Ren'Py 6, 7 und 8 auf der PS5 (nach Dulcamara)

[Dulcamara](https://github.com/Oliv3rmoon/Dulcamara) (GPL-3.0-or-later, Titel PPSA75483, Release v2.1.5) spielt
Ren'Py 8.5 (CPython 3.12 + FFmpeg) und Ren'Py 7.8 (CPython 2.7) auf der PS5. Gelesen wurden `Makefile`,
`tools/build-renpy.sh`, `tools/build-renpy7.sh`, `tools/renpy/ps5.sh`, `tools/renpy7/ps5.sh`, `tools/renpy*/Setup.local`,
`tools/renpy*/wheels.txt`, `tools/patches/`, `src/core/renpy/*` und `src/platform/*`.

### Was Dulcamara macht

1. **Host zuerst.** Ein statisches CPython (2.7.18 bzw. 3.12.8) wird für den Build-Rechner gebaut. Es führt
   Cython (0.29.32 für Ren'Py 7, 3.1.4 für Ren'Py 8) und die `setup.py` von pygame_sdl2 und Ren'Py im Modus
   `generate` aus (`PYGAME_SDL2_STATIC=1`, `RENPY_STATIC=1`): heraus kommen die C-Dateien aller Cython-Module
   (`gen-static/`) und eine `Setup`-Liste. Daraus schreibt das Skript `inittab.c` (jedes Modul mit seinem
   vollen Punkt-Namen als eingebautes Modul). Ren'Pys `setup.py` prüft nur, ob die Bibliotheken existieren; leere
   Platzhalter-`.a` reichen.
2. **Motorordner** (`assets/renpy7`, `assets/renpy8`): Ren'Pys und pygame_sdl2s Python kompiliert (`.pyc`),
   `renpy/common` als Quelltext, die Standardbibliothek als unkomprimiertes `lib/python27.zip`, reine
   Python-Pakete (six, future, rsa, ecdsa, requests …) aus PyPI-Wheels mit SHA-256 in `wheels.txt`. Die
   `.rpy` von `renpy/common` kompiliert der Host-Kern einmal vor (`compile`), damit die Konsole sie nicht schreiben muss.
3. **PS5-Cross-Build:** CPython mit `--host=x86_64-unknown-freebsd11` (Patch `python-2.7.18-configure.diff`
   ergänzt FreeBSD als Cross-Ziel), `Setup.local` baut die nötigen C-Module fest ein (kein `dlopen`,
   kein ctypes, kein `_ssl`). Die erzeugten Modul-C-Dateien werden mit `prospero-clang` übersetzt. Bibliotheken:
   PacBrew (SDL2, SDL2_image, FreeType, HarfBuzz, FriBidi, libpng, libjpeg, libwebp, zlib, bzip2, xz) und
   eigenes FFmpeg 4.3.1 (nur LGPL-Decoder, Ren'Pys zwei Patches).
4. **Kern statt Programm:** Ren'Py läuft als libretro-Kern im Dulcamara-Prozess. `sdl_renames.h` lenkt
   `SDL_CreateWindow`, `SDL_GL_SwapWindow`, `SDL_GetTicks`, `SDL_PollEvent`, Audio und Controller auf eigene
   Hooks; Ren'Py zeichnet mit ps5-opengl (Mesa, GL 2.0 ohne Profil) in einen Pbuffer/FBO, den Dulcamara über
   Vulkan (RADV) zeigt. Alles wird mit `ld -r` zu einem Objekt gebunden, Symbole lokalisiert, API umbenannt
   (`renpy7_retro_*`), danach mit `nm` gegen die Konsolen-Stubs geprüft (keine offenen Symbole).
5. **libc-Lücken** (`src/core/renpy/ps5_libc.c`): eigenes `environ`/`getenv`/`setenv` (das Konsolen-`environ`
   ließ Ren'Py 0.2.0 abstürzen), `getcwd`/`chdir`/`realpath` mit eigenem Arbeitsordner, `readlink` (der aus
   `libkernel_sys` stürzte ab), `gmtime_r`/`localtime_r`, `mkstemp`, Prozessfunktionen als `ENOSYS`.
6. **Start** (`python2.c`, `boot2.py`): Python auf eigenem Thread mit 16 MiB Stack, `Py_NoSiteFlag`,
   `PYTHONHOME` = Motorordner, eigener Meta-Path-Finder für eingebaute Punkt-Module, `sys.setdefaultencoding("utf-8")`,
   `RENPY_RENDERER=gl2`, Spielstände über `RENPY_PATH_TO_SAVES`. Versionen: `renpy/` oder `lib/` im Spielordner
   entscheidet Ren'Py 7 oder 8.
7. **/data:** `ps5_unlock.c` (in Akeno schon als `native/src/platform/ps5_unlock.cpp` übernommen).

### Was Akeno übernimmt (und was nicht)

| Teil | Übernahme | Akeno-Datei |
| --- | --- | --- |
| Pins (Ren'Py 7.8.7.25031702, CPython 2.7.18, Cython 0.29.32, Wheels), CPython-Patches, `Setup.local`, FFmpeg-Patches | übernommen | `native/tools/renpy7/` |
| Host-Python, `generate`, `inittab.c`, Motorordner | Rezept angepasst (Akeno-Pfade, GitHub/GitLab statt python.org/ffmpeg.org, die hier gesperrt sind) | `native/tools/renpy7.sh`, `native/tools/renpy7/stages.sh` |
| PS5-Bibliotheken | **eigen gebaut** mit `ps5/tools/ps5-cc` (Akeno hat kein PacBrew); zlib 1.3.2 aus Akenos Build | `native/tools/renpy7/ps5.sh` |
| libretro-Kern, `sdl_renames.h`, FBO-Übergabe, Vulkan | **nicht** übernommen: Akeno startet Ren'Py als normales SDL-Programm im Spielmodus auf Akenos SDL2-Port; Fenster/GL über den `ps5gl`-Treiber (`AKENO_GL=1`), Pad über SDL-GameController, Ton über SDL-Audio (gemeinsame Host-Schicht) | – |
| Start (`python2.c`, `boot2.py`) | angepasst, ohne libretro-Uhr | `native/src/play/renpy/renpy7_main.c`, `renpy7_boot.py` |
| `ps5_libc.c` | nach Bedarf, sobald der Link-Check offene Symbole meldet | `native/src/play/renpy/` |
| Ren'Py 8.5 | gleiche Struktur; Akeno hat CPython 3.12 für die PS5 schon kompiliert (`renpy.sh ps5-python`), Module fehlen | später, nach Ren'Py 7 |

Reihenfolge: zuerst **Ren'Py 7** (Doki Doki Literature Club = 6.99.12 und viele itch.io-Spiele laufen mit
Python 2.7; Ren'Py 7.8 spielt 6.99-Spiele über `config.script_version`), dann Ren'Py 8 auf derselben
Bibliotheksgrundlage (FFmpeg, FreeType … sind für beide gleich).

### Versionswahl

| Spiel (aus `renpy/vc_version.py`, `renpy/__init__.py`, `lib/`) | Runtime-Linie | Motor |
| --- | --- | --- |
| 8.x (Python 3) | `renpy8` | Ren'Py 8.5.3 auf CPython 3.12 |
| 7.x, 6.99.x (Python 2.7) | `renpy7` | Ren'Py 7.8.7 auf CPython 2.7.18 |
| 6.18 bis 6.98 | `renpy6` | Ren'Py 7.8.7 (Versuch; Ren'Py 7 lädt `.rpyc` ab 6.18, ältere nicht) |
| nur `game/` ohne `renpy/` | unbekannt | Ren'Py 8, wenn `.rpyc`/`.py` nicht Python 2 verraten |

Risiken: Spiele mit eigenem Python, das Interna einer alten 6.99-Version nutzt; DDLC prüft Dateien in
`game/` (`firstrun`, Charakterdateien) – das muss beschreibbar sein (Akenos Bibliothekskopie ist es).

## Komponenten und Lizenzen

| Komponente | Pin | Lizenz |
| --- | --- | --- |
| [Ren'Py](https://github.com/renpy/renpy) | Tag `8.5.3.26051504` = `39895c1e017f0b36ffea2447d97eccd69d76ee1c` | MIT (Engine), einzelne Teile LGPL (Ren'Pys `renpy.pygame`, aus pygame_sdl2: zlib/LGPL-2.1) |
| [CPython](https://github.com/python/cpython) | `v3.12.12` = `4a5632fbf9bf59477c540e3f53fa7cdbeea3e3f5` | PSF-2.0 |
| „The Question“ | im Ren'Py-Quellbaum (`the_question/`) | Teil des Ren'Py-Repositorys; nur zum Testen, nicht ausgeliefert |
| Host: FFmpeg, SDL2, SDL2_image, FreeType, HarfBuzz, FriBidi, assimp | Ubuntu-24.04-Pakete | LGPL-2.1+ (FFmpeg-Build ohne GPL-Teile wählen), zlib, FTL, MIT, LGPL-2.1, BSD |

Ren'Py 8.5 bringt pygame_sdl2 als `renpy.pygame` im eigenen Baum mit; ein eigener Pin dafür entfällt.
Ren'Py 8.5 verlangt Python `>=3.12.8,<3.13` (u. a. `reprlib.Repr._lookup`); Ubuntus 3.12.3 reicht nicht,
deshalb baut `renpy.sh host` dasselbe CPython 3.12.12, das auch die PS5 bekommt.

## Einbau in Akeno

- **Ein Ren'Py-8-Motor für alle Ren'Py-8-Spiele:** Akeno spielt das `game/`-Verzeichnis des Spiels mit
  seinem eigenen Ren'Py 8.5, nicht mit dem `renpy/` und `lib/` aus dem Download (das sind
  Windows-/Linux-/macOS-Binärdateien). Ren'Py hält ältere Skripte selbst lauffähig: es liest
  `config.script_version` und schaltet seine Kompatibilitätseinstellungen danach. `.rpa`-Archive
  und `.rpyc` sind plattformunabhängig. Risiko: Spiele mit eigenem Python-Code, der sich auf Interna
  einer bestimmten 8.x-Version verlässt – im Zweifel pro Spiel prüfen.
- **Ren'Py 6 und 7** laufen mit Python 2.7. Akeno erkennt die Version und meldet „läuft mit Python 2.7;
  eine Ren'Py-7-Laufzeit ist geplant“. Eine zweite Laufzeit (Ren'Py 7.8 + Python 2.7) ist dieselbe
  Arbeit noch einmal; Python 2.7 ist seit 2020 ohne Pflege.
- **Spielstände:** `--savedir <Profil>/saves`. Ren'Py schreibt außerdem kompilierte Skripte und Caches
  nach `game/` (wie auf jeder Plattform); Bibliotheksspiele sind Akenos eigene Kopien.
- **Argumente:** `profile.arguments` gehen an Ren'Py (der Host-Test nutzt `test bad_end`).
- **Host-Testweg** `RENPY=1`: `native/build/renpy/host/venv/bin/python renpy.py <Spiel> --savedir …` als
  eigener Prozess. **Konsole:** `akeno_renpy_main` (CPython eingebettet, Ren'Py-Module statisch als
  eingebaute Module über `PyImport_AppendInittab`) hinter `akeno_host_begin`.

```sh
sudo apt install python3-dev libassimp-dev libavcodec-dev libavformat-dev libswresample-dev libswscale-dev \
  libharfbuzz-dev libfreetype6-dev libfribidi-dev libsdl2-dev libsdl2-image-dev libjpeg-dev \
  libssl-dev libffi-dev libbz2-dev liblzma-dev libsqlite3-dev xvfb
native/tools/renpy.sh host        # CPython 3.12.12 (Host), venv, Ren'Pys Module in place (~10 min mit 3 Kernen)
make -C native renpy-test         # baut native/build/host-renpy/akeno (RENPY=1), spielt The Question (bad_end)
native/tools/renpy.sh ps5-python  # CPython 3.12.12 für x86_64-sie-ps5 + Link-Prüfung
```

## CPython auf der PS5

- `configure --host=x86_64-pc-freebsd13` mit `ps5/tools/ps5-cc` (die Titel-libc ist FreeBSDs, wie im
  Ruby-Build von mkxp-z). CPython lässt nur Linux, Cygwin, VxWorks und WASM als Cross-Ziel zu;
  `native/tools/renpy-cpython-cross.py` ergänzt in einer privaten Kopie des erzeugten `configure`
  einen FreeBSD-Zweig. Die Link-Tests von `configure` laufen über `ps5-link` und spiegeln die echte
  Titel-libc (142 Funktionen vorhanden, u. a. `fork`, `dlopen`, `posix_spawn`, `getaddrinfo` nicht).
- Aus: `fork`/`posix_spawn`/`system`/`exec*` (kein `subprocess`), `dlopen` (alle Erweiterungen statisch),
  IPv6, `sem_open`, Test-Module, Docstrings.
- Fehlende libc-Funktionen in `native/src/play/renpy/ps5_python_shims.c` (schwach gebunden):
  `timegm` (selbst implementiert; die SDK-Header deklarieren es, die libc exportiert es nicht),
  `__flt_rounds`, `nl_langinfo` („UTF-8“), `getpwnam`, `chroot`, `closefrom`, `fchdir`, `link`,
  `symlink` (ENOSYS).

## Was für Ren'Py auf der PS5 fehlt (geschätzt 3–5 Wochen bis zum ersten Konsolentest)

1. **Standardbibliothek:** Erweiterungen, die Ren'Py importiert, statisch einbauen
   (`Modules/Setup.local` mit `*static*`: `_struct`, `math`, `_random`, `zlib`, `_pickle`, `_json`,
   `_datetime`, `_bisect`, `_heapq`, `binascii`, `select`, `_socket` (nur für `socket`-Importe),
   `unicodedata`, `_hashlib`/`_sha*`, `array`, `_io`-Abhängigkeiten …). Die `.py`-Bibliothek als
   ZIP unter `/app0` oder `/data/akeno/runtimes/renpy/` (Komponente), `PYTHONHOME` darauf.
2. **Ren'Pys native Module cross-bauen:** 54 Cython-Module (`renpy.gl2.*`, `renpy.pygame.*`,
   `_renpy`, `renpy.audio.renpysound`, `renpy.text.ftfont` …). Abhängigkeiten für die PS5:
   SDL2_image (+ libpng, libjpeg, libwebp), FreeType, HarfBuzz, FriBidi, **FFmpeg** (nur Decoder,
   LGPL-Konfiguration; Ton und Film), assimp (nur für 3D-Modelle, kann zuerst weg).
   `setup.py` kann nicht cross-kompilieren (laut Ren'Py-README); der Weg ist renpy-build
   (MIT, `github.com/renpy/renpy-build`) als Vorlage oder eine eigene Liste der Cython-Ausgaben,
   die mit `ps5-cc` übersetzt und per `PyImport_AppendInittab` registriert werden.
3. **GL:** Ren'Pys `gl2` über SDL mit „ps5gl“ (GL-Build). Ren'Py fragt GL-Erweiterungen und die
   Shader-Version ab; mit Mesa auf der PS5 zu prüfen.
4. **Einbetten:** `akeno_renpy_main`, Vollbild, Rückkehr zum Hub (`akeno_host_should_return` in
   Ren'Pys Ereignisschleife), Pad über SDL-GameController (Ren'Py hat eigene Pad-Belegung).

## Was der Konsolentest prüfen soll (sobald Ren'Py für die PS5 gebaut ist)

1. „The Question“ als Bibliotheksspiel importieren; Hauptmenü erscheint, Ton spielt.
2. Mit dem DualSense: Start, Dialog weiter (Kreuz), Auswahl, Ende, zurück ins Hauptmenü.
3. Speichern, Titel neu starten, Laden: Spielstand im Profilordner.
4. Ein Ren'Py-8-Spiel von itch.io mit `.rpa`-Archiven; ein Ren'Py-7-Spiel muss die Meldung
   „läuft mit Python 2.7“ zeigen und darf nicht starten.
