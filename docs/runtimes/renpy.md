# Ren'Py / Python: Runtime `renpy`

Stand 29. November 2026, Akeno `01.006.000`. Nichts davon lief bisher auf einer PS5.

Ren'Py ist die Engine der meisten Visual Novels auf itch.io. Ren'Py hat **keinen Software-Renderer**
(`gl2`, `angle2`, `gles2` setzen alle GL/GLES voraus), deshalb hängt die Runtime auf der Konsole an
der GL-Grundlage ([opengl.md](opengl.md)).

## Stufen

| Funktion | Stufe | Nachweis |
| --- | --- | --- |
| Erkennung `game/*.rpa`/`.rpy`/`.rpyc`, Ren'Py-Version aus `renpy/vc_version.py` (7.4+, 8) bzw. `renpy/__init__.py` (`version_tuple`, 6 bis 7.3), sonst Python-Linie aus `lib/py3-*` / `lib/linux-x86_64` | Implementiert · Unter Linux getestet | `make -C native engines-unit` |
| Versionswahl: Ren'Py 8 (Python 3) → Runtime; Ren'Py 6/7 (Python 2.7) → „nicht spielbar“ mit Begründung | Implementiert · Unter Linux getestet | `engines-unit` |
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
