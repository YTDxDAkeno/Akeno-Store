# GPU-Grafik: OpenGL und EGL im Akeno-Titel

Grundlage für alle GL-Runtimes (mkxp-z, Ren'Py, Godot, Linux-Programme mit OpenGL wie PokeMMO).
Stand 28. November 2026.

| Stufe | Stand |
| --- | --- |
| kompiliert (PS5) | ja: SDK gebaut, `AKENO_GL=1 bash ps5/build.sh` linkt und signiert (`integrity: valid`) |
| Host getestet | `OpenGL-Test` (`--gl-test`) mit Mesa llvmpipe unter Xvfb: bestanden |
| PS5 geprüft | **nein** – nichts davon lief bisher auf einer Konsole |
| SDL-Treiber "ps5gl" (01.006.000) | Implementiert · Für PS5 kompiliert (SDL-Variante `.deps/ps5-gl`, `eboot.bin` signiert) · nicht auf PS5 gestartet |
| OpenGL-Test über SDL/Host-Schicht | Unter Linux getestet (llvmpipe, Pixel grün) · Für PS5 kompiliert |

## Was ps5-opengl ist

[ps5-opengl](https://github.com/darkxex/ps5-opengl) (BlackBearReloaded/darkxex, GPL-3.0-or-later),
Version 1.0.2 (`6b6bb20`), ist **Mesa 26.2.0 mit einem eigenen Gallium-Treiber**
(`src/gallium/ps5`). Der Treiber übersetzt NIR mit dem Compiler aus OpenGNM PSBC (ACO aus Mesa,
MIT) in native GPU-Programme und reicht sie über die AGC-Schnittstelle der Konsole ein
(`libSceAgc`, `libSceAgcDriver`); das Bild geht über VideoOut. Es ist **weder RADV/Zink noch
softpipe/llvmpipe**: softpipe wird nur als Gallium-Grundgerüst mitgebaut, gezeichnet wird auf der
GPU (mit CPU-Ausweichpfaden für einzelne Operationen). Das Projekt meldet einen vollständigen
Lauf der Khronos-OpenGL-4.6-Testsuite für SDK 1.0.0 auf einer PS5; 1.0.2 wurde nicht erneut
komplett geprüft.

Ergebnis ist ein statisches SDK: `lib/libPS5OpenGL.a` (Linker-Gruppe über Mesa, PSBC und die
Plattformschicht), Header `EGL/`, `GL/`, `KHR/`, `ps5_opengl_display*.h`, pkg-config/CMake/Make-
Dateien und `manifest.sha256`.

## Build: `native/tools/opengl.sh`

```sh
native/tools/opengl.sh fetch   # Quellen nach native/build/opengl/src
native/tools/opengl.sh ps5     # SDK nach native/build/opengl/ps5/sdk, AGC-Stubs nach .../ps5/stubs
```

| Quelle | Pin | Prüfung |
| --- | --- | --- |
| ps5-opengl | `v1.0.2` = `6b6bb2039f741287ed7f1bc6bc4b2c589709a0ba` | Commit |
| OpenGNM PSBC + PS5-Patch | `a92a1228` | upstreams `fetch-sources.py`: Patch-SHA-256 und Git-Tree `440507d2` |
| OpenGNM, SPIRV-Headers, Vulkan-Headers | aus `dependencies.json` | Commit |
| Mesa 26.2.0 | Tag `mesa-26.2.0` = `9f0a761020bca92f2b07156a0621e5360cb8eca5` (GitHub-Spiegel chaotic-cx/mesa-mirror) | Commit, `VERSION`, Patch muss ohne Fehler greifen |
| meson 1.10.1, Mako, PyYAML, packaging | PyPI, feste Versionen | in eigener venv |
| Payload-SDK v0.42 | Akenos Toolchain (`ps5/tools/fetch-toolchain.sh`) | dasselbe Archiv (`8cfbc7cd…`), das ps5-opengl pinnt |

Abweichung von upstream: ps5-opengl lädt Mesa als Tarball von `archive.mesa3d.org` (SHA-256
`efd4bb08…`). Dieser Host ist in der Build-Umgebung gesperrt. Das Skript nimmt deshalb denselben
Release-Tag aus einem Git-Spiegel, gepinnt per Commit. `toolchain/mesa-ps5.patch` greift dort
vollständig (drei Hunks mit Fuzz 1–2, keine Fehler). Upstreams Tarball-Prüfung (`apply-mesa-ps5-patch.sh`)
entfällt; alles andere sind upstreams eigene Skripte. Weitere Unterschiede: höchstens zwei Jobs
(`BUILD_JOBS`), Compiler-Tests nur mit `AKENO_GL_TESTS=1`, Clang 18 statt des aufgezeichneten
Clang 21.1.8 für Mesa/PSBC.

Voraussetzungen auf dem Host: clang-18/lld-18, cmake, ninja, bison, flex, python3 (3.12+),
glslang-tools, spirv-tools.

## Build-Ergebnis

- `native/tools/opengl.sh ps5`: host-PSBC (erzeugt auch Header für den PS5-Build), PSBC für
  `x86_64-sie-ps5`, Mesa (905 Ninja-Schritte), Installation: **19 Archive, 657 GL-Kernfunktionen,
  2 Importmodule** (`libSceAgc`, `libSceAgcDriver`), Manifest geprüft, SDK 161 MB.
- `AKENO_GL=1 bash ps5/build.sh` (mit Windows-Runtime): `eboot.bin` rund 31 MB, gelinkt,
  signiert, `check-module.py` und `ps5-native-tool --inspect` ohne Befund. Gemeinsamer AGC-Stub:
  21 + 5 Funktionen.
- Dafür nötig: vier libc-Funktionen, die nur Debug-Pfade des Compilers aufrufen
  (`mkstemps`, `openlog`, `popen`, `pclose`, in `native/src/play/gl/runtime_shims.c`, nach
  ps5-opengls `native-app/runtime_shims.c`).
- `bash ps5/build.sh` ohne `AKENO_GL` bleibt unverändert und grün.
- Dauer mit zwei Jobs: rund 1,5 Stunden für das SDK, danach nur noch der Akeno-Build. Ein fertiges SDK mit gültigem `manifest.sha256` wird ohne Fetch/ninja wiederverwendet (`AKENO_GL_REBUILD=1` erzwingt den Neubau).

## Verträgt sich GL mit dem Software-Hub?

Ja, weil Spiele in einem **frischen Prozess** laufen (Spielmodus, Neustart des Titels):

- Der Hub nutzt SDLs VideoOut-Treiber mit dem Software-Renderer. Im Spielmodus startet `main()`
  die Runtime, **bevor** SDL-Video initialisiert wird; der VideoOut-Port des Hubs existiert in
  diesem Prozess nie.
- ps5-opengls EGL öffnet seine eigene Bildausgabe (`eglCreateWindowSurface(display, config, 0, NULL)`,
  natives Fenster 0). Zwei Besitzer der Bildausgabe im selben Prozess sind nicht erlaubt – das
  vermeidet die Trennung nach Prozess.
- **SDL-Treiber "ps5gl" (01.006.000):** Engines, die `SDL_CreateWindow(SDL_WINDOW_OPENGL)`
  aufrufen (mkxp-z, Ren'Py, FNA), brauchen den SDL-Treiber aus `integration/SDL2/SDL_ps5g19.c`.
  Upstream ersetzt damit den VideoOut-Treiber (gleicher Symbolname `PS5_bootstrap`). Akeno baut
  ihn als **zweiten** Treiber ein: `ps5/sdl-gl/SDL_akeno_ps5gl.c` bindet die unveränderte
  Upstream-Datei ein, benennt deren Bootstrap um und registriert `PS5GL_bootstrap` ("ps5gl")
  **hinter** "ps5". `ps5/tools/build-sdl.sh gl <ps5-opengl> <sdk>` baut diese SDL-Variante nach
  `ps5/.deps/ps5-gl` (nur für `AKENO_GL=1`; der normale Build bleibt bei `.deps/ps5`). Der
  Treiber erzeugt sein Gerät nur, wenn `SDL_VIDEODRIVER=ps5gl` ausdrücklich gesetzt ist – fällt
  "ps5" im Hub aus, landet SDL also nie bei EGL. Gewählt wird er ausschließlich von der
  Host-Schicht (`akeno_host_window_open` mit `AKENO_HOST_WINDOW_GL`, [host-layer.md](host-layer.md)).
- Der `OpenGL-Test` geht jetzt zuerst über die Host-Schicht (`SDL_GL_CreateContext`); fehlt
  "ps5gl" oder scheitert er, nimmt er wie bisher EGL direkt. `gl-test.txt` nennt den Weg
  (Zeile `Weg:`).
- Speicher: Das SDK ersetzt den Allokator nicht. Akenos Heap (`ps5/runtime/heap.c`, alle
  malloc-Funktionen umgeleitet) ist mit der Vorgabe „ganz oder gar nicht umleiten" vereinbar.
  ps5-opengls Testtitel setzen in `param.json` größere Seitentabellen
  (`kernel.cpuPageTableSize`/`gpuPageTableSize` 256 MiB, `amm`); ob Akeno das übernehmen muss,
  zeigt erst der Konsolentest.
- AGC-Importstubs: Die Windows-Runtime bringt eigene `libSceAgc.so`/`libSceAgcDriver.so` mit
  (Prospero Win). Mit GL **und** Wine im selben `eboot.bin` braucht es einen gemeinsamen Stub mit
  der Vereinigung beider Symbolmengen.

## Einbau in Akeno

- `native/src/play/gl_test.cpp` (nur mit `AKENO_WITH_GL`): löscht den Bildschirm 5 s lang rot,
  grün, blau, liest ein Pixel zurück und schreibt `<Daten>/launch/gl-test.txt`
  (GL_VENDOR/RENDERER/VERSION, Größe, Bildzeit, Ergebnis). Aufruf: `--gl-test`; im Hub unter
  **Diagnose → OpenGL-Test** (nur in GL-Builds sichtbar); das Ergebnis erscheint danach in den
  Diagnosezeilen.
- Host: `make -C native app GL=1`, dann `akeno --gl-test` (`AKENO_GL_TEST_FRAMES` kürzt den Lauf).
- PS5: `ps5/build.sh` baut ohne GL wie bisher. GL-Build: siehe „Nächste Schritte".
- Die Linux-Runtime erwartet für PokeMMOs GL-Adapter ein GL-Präfix mit `include/EGL`,
  `include/GL`: `native/tools/linux-runtime.sh adapters <cc> native/build/opengl/ps5/sdk ps5`.

## Lizenzen

ps5-opengl GPL-3.0-or-later; Mesa MIT (einzelne Dateien BSD/Khronos); OpenGNM und PSBC MIT;
SPIRV-/Vulkan-Header Apache-2.0/MIT. Alles vereinbar mit Akenos GPL-3.0-or-later. Erst wenn das
SDK in einen ausgelieferten Titel gelinkt wird, kommen die Einträge nach
`THIRD_PARTY_LICENSES.md` und die Lizenztexte in `licenses/` des Titels.

## Nächste Schritte

1. Erledigt: `AKENO_GL=1 bash ps5/build.sh` (Flags, Archive, AGC-Stubs, Lizenztexte).
2. Auf der Konsole: Diagnose → OpenGL-Test, `gl-test.txt` per FTP holen.
3. Erledigt (für PS5 kompiliert): `SDL_ps5g19.c` als zweiter Treiber "ps5gl" in Akenos SDL; Konsolentest: Diagnose → OpenGL-Test, `Weg:` muss „SDL_GL_CreateContext über die Host-Schicht" zeigen.
4. Erledigt: gemeinsamer AGC-Stub für GL + Wine (`opengl.sh stubs`).
5. `param.json`: größere Seitentabellen wie ps5-opengls Testtitel, falls der Konsolentest das verlangt.
