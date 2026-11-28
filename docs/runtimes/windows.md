# Windows-Runtime in Akeno (Wine nach Prospero Win)

Stand: 2026-11-28. Dieses Dokument beschreibt, wie Akeno Windows-Spiele **im eigenen Titel**
startet, auf welcher Grundlage (Prospero Win, LGPL-2.1-or-later) und was davon wie weit
geprüft ist. Statusstufen wie im übrigen Projekt:

- **kompiliert** – baut mit Akenos PS5-Toolchain (clang-18, x86_64-sie-ps5) bzw. auf dem Host,
- **Host getestet** – durch automatische Tests auf Linux geprüft,
- **PS5 ungetestet** – auf der Konsole noch nie gelaufen. Das gilt für **alles**, was Wine auf
  der PS5 betrifft. Nichts in diesem Dokument behauptet, dass ein Windows-Spiel in Akeno auf der
  PS5 läuft.

## 1. Grundlage: Prospero Win v0.3.0

| Was | Wert (geprüft) |
| --- | --- |
| Projekt | https://github.com/mpereiraesaa/prospero-win, LGPL-2.1-or-later |
| Release | `v0.3.0`, Tag-Commit `404cac6ebbb236d2486d2796fd28b9bd39f2caa6` (2026-10-28) |
| Release-Datei | `prospero-win-v0.3.0.zip`, 171 309 203 Bytes |
| SHA-256 (aus dem signierten ProsperoStore-Datensatz `PPSA99995`) | `b17c5daf19e5053edfbc1ce2588db403ae553592cced39ca92a337bfe1f8eb41` |
| Neuester `main` beim Prüfen | `18115ce` (2026-11-01) – **nicht** verwendet, siehe 2. |

### 1.1 Aufbau der Release-ZIP (aus `tools/package_release.sh` bei v0.3.0)

```text
PPSA99995/
  eboot.bin, sce_sys/, sce_module/libc.prx, lapy.elf     der Prospero-Win-Titel (nutzt Akeno nicht)
  win/wine/lib/wine/i386-windows/                        Wines 32-Bit-PE-Module
  win/wine/lib/wine/x86_64-windows/                      64-Bit-PE-Module, wowprospero.dll, wow64native.dll
  win/wine/lib/wine/x86_64-unix/*.prx                    Wines PS5-Seite: ntdll.prx, win32u.prx,
                                                         wineserver.prx, ws2_32.prx, libvulkan.prx, ...
  win/wine/share/wine/nls/, fonts/, ca-certificates.crt
  win/mesa-zink/{i386,x86_64}-windows/                   OpenGL über Mesa/Zink
  LICENSE, THIRD_PARTY.md, LICENSES/, SOURCES.txt        Lizenzen und Quellstände
```

Die Release-Hinweise im signierten Datensatz bestätigen: „You get a folder called PPSA99995“.
Akenos Komponente `wine` (`native/src/play/components.cpp`) behält daraus `win/`
(Prüfdatei `win/wine/lib/wine/x86_64-unix/ntdll.prx`) – das stimmt mit dem Paketskript überein –
und zusätzlich `LICENSE`, `THIRD_PARTY.md`, `SOURCES.txt` und `LICENSES/` unter `notices/`.
Titel, `eboot.bin` und der Hilfs-Payload `lapy.elf` werden nicht übernommen (Host getestet).

## 2. ABI-Kopplung zwischen Titel und PRX-Modulen

Die PRX-Module der Release-ZIP wurden gegen die Titelseite von Prospero Win **bei v0.3.0**
gebaut. Akeno spricht dieselben Schnittstellen und übernimmt die Titelseite deshalb als Quelltext
genau dieses Stands (`native/tools/wine.sh` prüft den Commit `404cac6`). Dass das nötig ist, zeigt
der Vergleich mit `main` (`18115ce`): dort hat `wine/ps5/pw_wine_sink.h` neue Exporte
(`pw_wine_set_pad_at`, `pw_wine_rumble_at`, `pw_wine_pads_wanted`, `pw_wine_pad_changes`), die die
v0.3.0-`ntdll.prx` nicht hat; auch `native/wine64_main.c` unterscheidet sich (120 Zeilen).

Die Schnittstelle besteht aus:

1. **PRXDESC1-Exporttabelle** (`wine/ps5/pw_wine_prx.h`): Die Firmware führt bei
   Anwendungs-PRX weder `module_start` aus noch löst `sceKernelDlsym` deren Exporte auf. Jedes
   Wine-Modul trägt daher eine Tabelle `{Name, Adresse}` mit der Kennung `"PRXDESC1"`, die der
   Titel in den Segmenten des geladenen Moduls sucht (`sceKernelLoadStartModule`,
   `sceKernelGetModuleInfo`, Datensatz 0x160 Bytes, Segmente ab 0x108, Anzahl bei 0x148).
2. **Sink-Schnittstelle** (`wine/ps5/pw_wine_sink.h` bei v0.3.0), über Exporte von `ntdll.prx`:
   - `__wine_main(argc, argv)` – startet Wine, kehrt nie zurück (eigener Thread, 16 MiB Stack);
   - `__wine_ps5_set_output_sink` – Wines stderr zeilenweise an den Titel;
   - `pw_wine_set_present_sink(int (*)(ctx, bgra, w, h, stride), ctx)` – Bilder von win32u;
   - `pw_wine_post_input(const PwWineInput *)` – Tasten/Maus in Wines Warteschlange
     (`{u32 type, u32 code, i32 x, i32 y, u32 down}`, 20 Bytes);
   - `pw_wine_set_pad(const PwWinePad *)`, `pw_wine_rumble` – DualSense als XInput-Controller 0
     (`{u32 connected, u32 packet, u16 buttons, u8 lt, u8 rt, i16 lx, ly, rx, ry}`);
   - `pw_wine_set_audio_sink(int (*)(ctx, const int16_t *), ctx)` – 256 Stereo-Frames,
     16 Bit, 48 kHz je Aufruf, der Audioport taktet Wines Treiber;
   - `pw_wine_set_display_release` – ein Vulkan-Spiel (DXVK/Zink) übernimmt VideoOut; der Titel
     schließt vorher seinen eigenen VideoOut-Handle;
   - `pw_wine_set_menu` (L3+R3-Menü), `pw_cwd_set(host_dir)` (logisches Arbeitsverzeichnis,
     ein Titel kann nicht `chdir`), `dlsym` (u. a. `pw_videoout_quiesce`, `pw_videoout_idle`,
     `pw_videoout_show_tiled` aus `libvulkan.prx`).
3. **Umgebung**: `WINEPREFIX`, `WINE_PS5_NTDLL_DIR`, `WINELOADERNOEXEC=1` (gesetzt von
   `pw_wine_start.c`), `WINEARCH=wow64`, `HOME`, `USER=prospero`, `WINEDEBUG`, `WINE_PS5_VIEW`,
   `WINE_PS5_DESKTOP`, `MESA_SHADER_CACHE_DIR`, `WINEDLLOVERRIDES`, `SDL_JOYSTICK_RAWINPUT=0`,
   die CPU-/Grafik-/Laufzeitvariablen aus Prospero Wins Profilparser.
4. **Profilformat** (`src/pw_app_profile.c`, `src/pw_game_profile.c`): Pflichtschlüssel in
   `[application]` sind `id, name, executable, working_directory, prefix, runtime, architecture,
   graphics`; unbekannte, doppelte oder fehlende Schlüssel werden abgelehnt; `executable` ist ein
   absoluter DOS-Pfad (höchstens 259 Zeichen) auf `.exe`.

## 3. Aufbau in Akeno

```text
native/src/runtime/runtimes.cpp       Erkennung: find_windows_program(), Eintrag „windows“
native/src/play/library.*             Profilfelder program, workdir, arguments (relativ, geprüft)
native/src/play/wine_launch.*         Start vorbereiten (portabel, Host getestet): Komponente,
                                      Präfix, Z:-Pfade, Argumente, Profiltext im Prospero-Win-Format
native/src/play/windows_backend.cpp   Spielmodus: PS5 → akeno_wine_run(); Host (WINE=1) → System-wine
native/src/play/windows/akeno_wine.c  PS5-Seite, LGPL-2.1-or-later, aus wine64_main.c v0.3.0 abgeleitet
native/tools/wine.sh                  holt Prospero Win v0.3.0, baut libakeno-wine.a + AGC-Importstubs
native/tests/wine_check.cpp           Akenos Profile gegen Prospero Wins eigenen Parser (make wine-check)
```

Ablauf eines Starts (ein Programm pro Prozess, wie Prospero Win):

1. Der Hub startet den Titel neu mit `--play=<id> [--from-hub]` (wie bei EasyRPG).
2. `play::run` liest das Profil, `run_windows()` → `prepare_wine_launch()`:
   Komponente `wine` vorhanden? Programm (`.exe`) gefunden? Präfix vorbereitet?
   Sonst eine deutsche Fehlermeldung, die der Hub nach der Rückkehr zeigt.
3. Der Profiltext (generiert, oder `<data>/library/<id>/wine.profile`, wenn vorhanden) geht an
   `akeno_wine_run()`, das ihn mit Prospero Wins Parser liest, `ntdll.prx` aus der Komponente lädt,
   die Sinks setzt und `__wine_main` startet. Der Haupt-Thread zeigt Bilder (Spinner beim Laden),
   liest DualSense/USB-Tastatur/Maus/Bildschirmtastatur und spielt den Ton.
4. Ende: Wine ruft `exit()` → Akenos `atexit`-Handler → Vulkan-Flips leeren → Neustart in den Hub
   (`--return=<id>`) bzw. zum Home-Bildschirm, wenn eine Kachel das Spiel gestartet hat.
   Options+Create 3 s gedrückt sendet Alt+F4; schließt das Programm nicht binnen 5 s, verlässt
   Akeno es trotzdem.

Nicht übernommen aus Prospero Win: Launcher, `/data`-Helfer samt Rechte-Client
(`pw_data_mount`, `pw_lapy_elevation`, `lapy.elf`), Skriptmodus, ps5log-Client, zweiter Spieler.

### 3.1 Datenlayout

```text
/data/akeno/runtimes/wine/component.json          Eintrag der Komponente (Version, SHA-256, Quelle)
/data/akeno/runtimes/wine/<version>/wine/...      Wine aus der Release-ZIP (win/ → hier)
/data/akeno/runtimes/wine/<version>/mesa-zink/...
/data/akeno/runtimes/wine/<version>/notices/...   Lizenzen und SOURCES.txt der Release
/data/akeno/runtimes/wine-prefix/default/         geteiltes Wine-Präfix (vom Nutzer bereitgestellt)
/data/akeno/runtimes/wine-input/<name>.input      optionale Tastenbelegungen ([input] preset = name)
/data/akeno/runtimes/wine-cache/                  Shader-Cache (MESA_SHADER_CACHE_DIR)
/data/akeno/library/<id>/profile.json             runtime "windows", program, workdir, arguments
/data/akeno/library/<id>/game/                    Spieldateien (heruntergeladen) bzw. Importordner
/data/akeno/library/<id>/prefix/                  optional: eigenes Präfix des Spiels
/data/akeno/library/<id>/wine.profile             optional: Prospero-Win-Profil statt des generierten
/data/akeno/library/<id>/logs/wine.log            Wines Ausgabe des letzten Starts (+ wine.previous.log)
```

### 3.2 Das generierte Profil

```ini
[application]
id = <library-id>
name = <Titel, bereinigt>
executable = Z:\data\akeno\library\<id>\game\Game.exe
working_directory = Z:\data\akeno\library\<id>\game
arguments = <profile.json "arguments">        ; nur wenn gesetzt
prefix = default
runtime = wine-wow64
architecture = pe64 | pe32                    ; aus dem PE-Kopf
graphics = auto                               ; DXVK/Zink kommen aus dem Präfix
[display]
desktop = 1920x1080
scaling = fit
show_fps = false
[input]
mode = xinput                                 ; DualSense als XInput-Controller 0
```

Wer eine Einstellung braucht, die das generierte Profil nicht setzt (Tastenbelegung, `graphics =
opengl`, `dll_overrides`, `[runtime] cpu = translator`), legt ein Profil aus
[prospero-win-profiles](https://github.com/mpereiraesaa/prospero-win-profiles) als
`<data>/library/<id>/wine.profile` ab und passt `executable`/`working_directory` auf den
`Z:\data\akeno\library\<id>\game\...`-Pfad an.

## 4. Wine-Präfix (Voraussetzung, nicht automatisch)

Prospero Win: „The PS5 side doesn't run installers itself: its Wine has process creation turned
off“ und in `tools/pw_prefix.py`: „the console cannot make them (wineboot does not run there)“.
Kein Patch der v0.3.0-Serie erzeugt Präfixe im Prozess (geprüft). Ein Präfix braucht `system.reg`,
`user.reg`, `userdef.reg`, `drive_c/windows/system32` (eigene Kopien von Wines DLLs, rund
300 MB), `wowprospero.dll` in `system32`, `HKLM\Software\Microsoft\Wow64\x86 = wowprospero.dll`
und die Laufwerke `c:`/`z:` als `.pw-symlinks`-Tabellen (ein PS5-Titel kann keine Links anlegen).

Akeno nimmt `<data>/library/<id>/prefix`, sonst `<data>/runtimes/wine-prefix/default`, und
startet Wine nur, wenn eines davon `system.reg` und `drive_c/windows/system32` hat. Sonst erklärt
die Fehlermeldung den Weg über Prospero Wins PC-Werkzeuge (`tools/pw_install.py`,
`tools/pw_prefix.py`, gleiche Wine-Version wie Release 0.3.0) oder das Kopieren eines vorhandenen
`/data/prospero-win/prefix`. Spiele, die Direct3D 10/11 nutzen (Unity, GameMaker Studio 2),
brauchen DXVK im Präfix (Rezeptoption `wine: {dxvk: true}` von `pw_install.py`).

## 5. Build und Status

| Teil | Stand |
| --- | --- |
| Erkennung des Hauptprogramms (Unity/Godot/GameMaker/SDL, Helfer ausgeschlossen, ein Hüllordner) | Host getestet |
| Profilfelder `program`/`workdir`/`arguments`, Pfadprüfung | Host getestet |
| Komponente `wine` inkl. `notices/`, ohne `lapy.elf`/`eboot.bin` | Host getestet (mit nachgebauter ZIP; die echte 171-MB-Datei ist hier nicht ladbar) |
| `prepare_wine_launch` (Komponente, Präfixwahl, `Z:`-Pfade, Argumente, `wine.profile`) | Host getestet |
| Generiertes Profil von Prospero Wins **eigenem** v0.3.0-Parser gelesen, Argumente gleich zerlegt | Host getestet (`make -C native wine-check`) |
| Host-Spielmodus mit System-`wine` (`make -C native WINE=1`) | kompiliert, nicht ausgeführt (kein wine im Container) |
| `libakeno-wine.a` (25 Objekte) + `akeno_wine.c` mit Akenos PS5-Compiler | kompiliert (ohne Warnungen mit `-Wall -Wextra`) |
| eboot mit `AKENO_WITH_WINE`, oberhalb 4 GiB gelinkt, AGC-Importe, signiert, `check-module.py` | kompiliert, PS5 ungetestet |
| Laden von `ntdll.prx` aus `/data`, Wine-Start, Bild/Ton/Pad, Rückkehr in den Hub | **PS5 ungetestet** |

Befehle und Ergebnisse dieses Stands: `make -C native test` (579 Prüfungen, 0 Fehler),
`make -C native wine-check` (17 Prüfungen, 0 Fehler), `make -C native app` (baut),
`bash ps5/build.sh` (signiertes `eboot.bin`, „integrity: valid“, `check-module.py` ohne Befund).
`AKENO_WINE=0 bash ps5/build.sh` soll den Titel ohne Windows-Runtime und im bisherigen Layout bauen
(in diesem Stand nicht ausgeführt).

### 5.1 Adresslayout und Konverter

Prospero Wins Titel liegt ab `0x100000000` (`ps5-pie-high.ld`: „keep the low PE32 address range
free for fixed-base games such as OpenArena“). Akenos Titel lag bisher ab 0 (geladen bei
`0x400000`, der üblichen Basis von 32-Bit-Windows-Programmen). Mit Wine linkt Akeno jetzt ebenfalls
ab `0x100000000`; das Layout wird aus Akenos eigenem `ps5-pie.ld` abgeleitet (beide Dateien
unterscheiden sich nur in dieser Adresse, per `diff` geprüft). Akenos Modulkonverter
(ProsperoStore `0e1f031`) verlangt aber `.text` bei 0 (`sce_module_writer.cpp`, Fehlermeldung
„LLVM text layout is incompatible with the PS5 converter“). Prospero Wins Boilerplate-Fork
`9c0b994` lockert genau das und setzt die Adresse des Textsegments; diese zwei Änderungen baut
`ps5/tools/fetch-toolchain.sh` in einen **zweiten** Konverter (`ps5-native-tool-high`), den nur der
Wine-Build benutzt. Bei Basis 0 ergäben beide Änderungen dieselben Werte wie vorher.

## 6. Konsolentest (für den Nutzer)

Voraussetzungen: Akeno-Build dieses Stands (`PPSA90410.zip`), ShadowMountPlus 1.7+, FTP-Zugang,
ein PC mit Linux für das Präfix.

1. **Komponente.** In Akeno ein Windows-Spiel installieren oder starten: der Hub lädt die
   Komponente „wine“ (171 MB, SHA-256 aus dem signierten Katalog) automatisch. Prüfen per FTP:
   `/data/akeno/runtimes/wine/component.json` und
   `/data/akeno/runtimes/wine/01.000.000/wine/lib/wine/x86_64-unix/ntdll.prx`.
2. **Präfix.** Wer Prospero Win schon nutzt: `/data/prospero-win/prefix` vollständig (mit den
   `.pw-symlinks`-Dateien) nach `/data/akeno/runtimes/wine-prefix/default` kopieren. Sonst auf dem
   PC Prospero Win v0.3.0 klonen, Wine wie in dessen `docs/INSTALLING_GAMES.md` bauen
   (`tools/build_host_wine.sh`), ein Präfix erzeugen und mit `tools/pw_prefix.py` übertragen bzw.
   den Ordner dorthin kopieren.
3. **Test 1 – 64 Bit, GDI, ohne Download:** `winemine.exe` aus `…/wine-prefix/default/drive_c/
   windows/system32/` (falls vorhanden) in einen eigenen Ordner im Akeno-Importordner kopieren,
   in Akeno importieren und starten. Erwartet: Minesweeper im Bild, Maus über USB.
4. **Test 2 – 32 Bit, SDL2, frei:** SDLPoP 1.23 (Prince of Persia, Open Source, GPL-3.0;
   `prince.exe` mit `data/`), in prospero-win-profiles als spielbar eingetragen (GDI, XInput).
   Den Windows-Ordner von SDLPoP in den Importordner legen, importieren, starten. Optional
   `profiles/sdlpop.profile` aus prospero-win-profiles als `wine.profile` mit angepasstem Pfad.
5. **Test 3 – Unity/GameMaker von itch.io** (nur mit DXVK im Präfix): ein kleines, kostenloses
   64-Bit-Spiel. Erwartet ist hier am ehesten ein Fehlschlag; das Protokoll zeigt, wo.
6. **Beenden:** Options+Create 3 s halten → das Spiel bekommt Alt+F4 → Akeno kehrt in den Hub
   zurück.
7. **Protokolle mitschicken:** `/data/akeno/library/<id>/logs/wine.log` und Akenos eigenes Log.
   Wichtige Zeilen: `akeno-wine load status=0` (ntdll geladen), `display present_sink=1 ...`,
   `run status=0`, `loading done`, Fehlerzeilen mit `WINE err:`. Ein Abbruch mit
   `server_init_process` in den `WINE`-Zeilen deutet auf Risiko 1.

## 7. Risiken (offen, nur auf der Konsole klärbar)

1. **`/data`-Rechte.** Prospero Win dokumentiert, dass ein von ShadowMountPlus nur eingeblendetes
   `/data` bei `lstat()` `EPERM` liefert und Wine dann in `server_init_process` endet. Prospero Win
   umgeht das mit einem eigenen Hilfs-Payload, der für die Titel-ID PPSA99995 gebaut ist und die
   Rechte des Prozesses ändert. Akeno enthält diesen Helfer bewusst **nicht** und ändert keine
   Prozessrechte. Tritt der Fehler auf, ist das der Blocker; eine Lösung wäre eine Entscheidung
   des Projekts (z. B. ein Loader, der `/data` vollständig freigibt), keine Codeänderung hier.
2. **PRX aus `/data`.** Prospero Win lädt `ntdll.prx` aus dem Titelabbild (`/app0/win/...`);
   Akeno aus `/data/akeno/runtimes/wine/...`. Ob der Lader der Konsole Module von dort annimmt
   (und die Dateirechte 0755 dort ausreichen), ist ungetestet.
3. **Hohe Basisadresse mit Akenos Konverter.** Die Änderung entspricht dem hardwaregeprüften Fork,
   Akenos neuere RELRO-Behandlung wurde damit aber nie auf der Konsole gestartet. Startet der
   Titel nicht mehr (auch der Hub!), ist `AKENO_WINE=0` der Rückweg.
4. **Speicher.** `ps5/runtime/heap.c` reserviert bis zu 2 GiB Direktspeicher für Akenos `malloc`,
   auch im Windows-Spielmodus. Prospero Win hat diese Reservierung nicht; Wine und das Spiel haben
   bei Akeno entsprechend weniger.
5. **`exit()` von Wine.** Akeno verlässt den Prozess aus einem `atexit`-Handler (wie Prospero Win);
   dass Wines Modul und Akenos eboot dieselbe libc-Instanz nutzen, ist plausibel, aber ungeprüft.
6. **Ein Programm pro Prozess, keine Prozesserzeugung.** Spiele mit Launcher-Kette, NW.js/Chromium
   (RPG Maker MV/MZ) oder Hilfsprozessen sind nicht zu erwarten; Akeno leitet MV/MZ deshalb nicht
   an Wine, sondern an die (geplante) HTML5-Runtime.

## 8. Spiele

### 8.1 Prospero Wins Kompatibilitätsliste (v0.3.0, ein Konsolenmodell, Firmware 12.02)

Spielbar: Half-Life, Counter-Strike 1.6, OpenArena 0.8.8 (32 Bit, OpenGL über Zink),
Warcraft III 1.27a, Half-Life 2, GTA IV (32 Bit, DXVK/RADV), Space Cadet Pinball (32 Bit, GDI),
Wine-Minesweeper (64 Bit, GDI). Spielerbericht (nicht vom Maintainer nachgeprüft): Kerbal Space
Program 1.12.5 (Unity, 64 Bit, DXVK) bis Hauptmenü und Testflug, Prospero Win v0.2.0,
Firmware 13.60. prospero-win-profiles (`2db551b`) hat zusätzlich Profile für Atomic Bomberman,
Black Mesa, GTA San Andreas, Resident Evil HD Remaster und SDLPoP.

### 8.2 Typische itch.io-Windows-Spiele

| Engine | Was Wine dafür braucht | Belege |
| --- | --- | --- |
| Unity Mono/IL2CPP (64 Bit) | Direct3D 11 → DXVK im Präfix, Vulkan über RADV; der Crash-Handler-Prozess entfällt | nur KSP-Spielerbericht |
| GameMaker Studio 2 | Direct3D 11 → DXVK | keine |
| Godot 4 (Windows-Export) | Vulkan → winevulkan/RADV; Godot 3: OpenGL → `graphics = opengl` (Zink) per `wine.profile` | keine |
| RPG Maker MV/MZ (NW.js) | Chromium mit mehreren Prozessen | nicht erwartbar (Prozesserzeugung aus) |
| SDL2 (z. B. SDLPoP) | GDI oder OpenGL, XInput | SDLPoP-Profil |

Vorschlag für Katalog-Hinweise (nur Text, nicht eingetragen): „Windows-Spiel – läuft in Akeno mit
Wine aus Prospero Win; auf der PS5 nicht geprüft; braucht ein vorbereitetes Wine-Präfix (bei
Direct3D 11 mit DXVK).“ Konkrete Spiele erst nach einem Konsolentest als „geprüft“ markieren.

### 8.3 Pokémon Revolution Online

**Nicht verifiziert.** `pokemonrevolution.net` antwortet aus dieser Umgebung mit HTTP 403; weder
Prospero Wins Kompatibilitätsliste noch prospero-win-profiles noch MihawkOS erwähnen das Spiel.
Vor einer Aufnahme in den Katalog sind auf der offiziellen Seite zu prüfen: Engine und Plattformen
des Clients, ob ein Launcher/Updater nötig ist (eigener Prozess – siehe Risiko 6), die Kontopflicht
und ob die Nutzungsbedingungen einen Drittanbieter-Runtime (Wine) erlauben. Ein Online-Spiel mit
Anti-Cheat wird Akeno nicht umgehen.

## 9. Lizenzen

- Akeno: GPL-3.0-or-later.
- In Akenos eboot einkompiliert: Prospero Wins Titelseite bei v0.3.0 (LGPL-2.1-or-later, Dateien
  behalten ihre SPDX-Kennungen) und `native/src/play/windows/akeno_wine.{c,h}`, abgeleitet aus
  `native/wine64_main.c` (LGPL-2.1-or-later, Herkunft im Dateikopf). Das Gesamtwerk wird unter der
  GPL-3.0 verbreitet, was die LGPL-2.1 erlaubt; der Quelltext ist über den Commit in
  `native/tools/wine.sh` eindeutig. `ps5/build.sh` legt `licenses/Prospero-Win-LGPL-2.1.txt` und
  `licenses/Prospero-Win-LICENSING.md` in den Titelordner; `THIRD_PARTY_LICENSES.md` führt den
  Eintrag.
- Die AGC-Importstubs stammen aus Prospero Wins `native/stubs` (LGPL-2.1-or-later), nur zum Linken.
- Die Konverter-Änderung für die hohe Basisadresse stammt aus Prospero Wins Boilerplate-Fork
  (GPL-3.0-or-later), wie der Konverter selbst.
- Zur Laufzeit geladen, nicht von Akeno verteilt: die Komponente `wine` (Wine, Prospero Win,
  Mesa/Zink, FreeType, GnuTLS/nettle u. a.; LGPL-2.1-or-later und weitere) aus dem signierten
  ProsperoStore-Katalog; ihre Lizenztexte bleiben unter `notices/` daneben.
- Keine Sony-Dateien, keine Spieldaten, keine Umgehung von DRM, Anti-Cheat oder Käufen.
