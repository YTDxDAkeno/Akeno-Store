# Windows-Runtime in Akeno (Wine nach Prospero Win)

Stand: 2026-11-29 (Akeno 01.006.000). Dieses Dokument beschreibt, wie Akeno Windows-Spiele **im
eigenen Titel** startet – ohne PC, ohne MihawkOS, ohne anderen Launcher –, auf welcher Grundlage
(Prospero Win, LGPL-2.1-or-later) und was davon wie weit geprüft ist. Statusstufen wie im übrigen
Projekt:

**Implementiert** · **Unter Linux getestet** · **Für PS5 kompiliert** · **Auf PS5 gestartet** ·
**Gameplay verifiziert** · **Multiplayer verifiziert**

Kein Teil der Windows-Runtime hat bisher „Auf PS5 gestartet“ erreicht. Bekannt vom Nutzer: der
Ausweichbuild **ohne** Wine (`AKENO_WINE=0`) startet auf der PS5 und lädt alle Kataloge; der
Standardbuild **mit** Wine (eboot oberhalb 4 GiB) ist auf der Konsole noch nicht gestartet worden.

## 0. Stufen der Teile dieses Stands

| Teil | Stufe | Beleg |
| --- | --- | --- |
| Wine-Präfix ohne PC/wineboot (`play/wine_prefix.*`) | Unter Linux getestet | `make -C native wine-unit`; mit `AKENO_WINE_RUNTIME=` aus der **echten** Release-ZIP (SHA-256 `b17c5daf…`): 1555 Module, 548 COM-Registrierungen, 20 winsxs-Manifeste, 16 082 Schlüssel, 0 Fehler |
| Präfix nach der Komponenten-Installation im Hub (Fortschritt im Download-Job) | Implementiert, Für PS5 kompiliert | `installer.cpp` (Block „Windows runtime“) |
| Präfix im Spielmodus, falls noch keiner da ist (Rückfall) | Implementiert, Unter Linux getestet (Erzeugung) | `prepare_wine_launch` |
| `/data`-Rechte: lstat-EPERM-Erkennung, Präfix nach `/download0` | Implementiert, Für PS5 kompiliert | nur auf der Konsole prüfbar |
| Spieleinstellungen `wine.json` (Präfix eigen/geteilt, Windows-Version, DLL-Overrides, Auflösung, Argumente, Grafik, Ansicht, Eingabe) | Unter Linux getestet | `wine-unit`, `wine-check` (Prospero Wins eigener Parser liest die Werte) |
| Windows-Version je Programm (`AppDefaults\<exe>\Version` in `user.reg`) | Unter Linux getestet | `wine-unit` |
| Wine Mono 11.3.0 / Wine Gecko 2.47.4: Download im Hub, SHA-256 aus Wines `addons.c` | Unter Linux getestet (Mono: echter Download über den GitHub-Spiegel des Mono-Maintainers, Prüfsumme gleich) | `AKENO_WINE_NET=1 wine-unit` |
| Installation von Mono/Gecko im Präfix (msiexec im selben Prozess) | Implementiert | ungetestet: braucht Wine |
| Installer-Erkennung NSIS / Inno Setup / MSI, stille Installation nach `<Spiel>/_installed` | Unter Linux getestet (Erkennung, Startprofil, Übernahme des installierten Programms) | `wine-unit` |
| itch.io: Windows-`.exe`-Uploads (portabel oder Installer) installierbar, ZIP bevorzugt | Unter Linux getestet (Auswahl) | `wine-unit` `test_itch_exe_uploads` |
| ZIP/tar/tar.gz-Spielordner (Store-Pfad) | Unter Linux getestet (bestehender Installer + itch-Agent) | `make test` |
| 7z/RAR-Spielordner | **nicht implementiert** (kein Decoder im Build) | – |
| Bild (Present-Sink), Ton (AudioOut), DualSense (XInput), Vollbild | Code geprüft, Für PS5 kompiliert | siehe 6. |
| Wine selbst im Container laufen lassen | **nicht möglich**: Ubuntus `wineserver` 9.0 bricht hier mit `free(): invalid pointer` ab | – |
| `make -C native wine-check` | Unter Linux getestet: 27 Prüfungen, 0 Fehler | |
| `bash ps5/build.sh` (mit Wine) und `AKENO_WINE=0 bash ps5/build.sh` | Für PS5 kompiliert (signiert, `integrity: valid`) | siehe 5. |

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
native/src/play/wine_launch.*         Start vorbereiten: Komponente, Präfix (anlegen, /download0-Rückfall),
                                      wine.json, Installer-/Abhängigkeitsläufe, Profiltext im Prospero-Win-Format
native/src/play/wine_prefix.*         Präfix ohne wineboot: wine.inf, Registrierung, winsxs, Wine-.reg-Format
native/src/play/wine_setup.*          wine.json, Installer-Erkennung, Wine Mono/Gecko (Pins, Download)
native/assets/wine/wine.inf           Wines Setup-Skript (loader/wine.inf.in bei Wine 490f6d5, LGPL-2.1+)
native/src/play/windows_backend.cpp   Spielmodus: PS5 → akeno_wine_run(); Host (WINE=1) → System-wine
native/src/play/windows/akeno_wine.c  PS5-Seite, LGPL-2.1-or-later, aus wine64_main.c v0.3.0 abgeleitet
native/tools/wine.sh                  holt Prospero Win v0.3.0, baut libakeno-wine.a + AGC-Importstubs
native/tests/wine_check.cpp           Akenos Profile gegen Prospero Wins eigenen Parser (make wine-check)
native/tests/wine_tests.cpp           Präfix, Registrierung, Installer, wine.json, itch-.exe (make wine-unit, Teil von make test)
```

Ablauf eines Starts (ein Programm pro Prozess, wie Prospero Win):

1. Hub: „Spielen“ → fehlt die Komponente, lädt Akeno sie (171 MB, signierter Katalog) und legt
   danach **im selben Download-Job** das geteilte Präfix an („Wine-Präfix wird angelegt“). Nennt
   `wine.json` Wine Mono/Gecko und fehlen die Pakete, lädt der Hub sie zuerst (Hinweis, danach
   erneut „Spielen“).
2. Der Hub startet den Titel neu mit `--play=<id> [--from-hub]`. `run_windows()` →
   `prepare_wine_launch()`: Komponente, `wine.json`, Programm **oder** Installer, Präfix (fehlt es,
   wird es jetzt angelegt), Rechteprüfung, Windows-Version, Abhängigkeitslauf. Fehler kommen als
   deutsche Meldung zurück in den Hub.
3. Der Profiltext geht an `akeno_wine_run()` (Prospero Wins Parser, `ntdll.prx`, Sinks,
   `__wine_main`). `wine.log` beginnt mit Präfix, Sandbox-Flag, Installer-Flag und dem Profil.
4. Ende: wie bisher Neustart in den Hub bzw. zum Home-Bildschirm.

Nicht übernommen aus Prospero Win: Launcher, `/data`-Helfer samt Rechte-Client
(`pw_data_mount`, `pw_lapy_elevation`, `lapy.elf`), Skriptmodus, ps5log-Client, zweiter Spieler.

### 3.1 Datenlayout

```text
/data/akeno/runtimes/wine/component.json          Eintrag der Komponente (Version, SHA-256, Quelle)
/data/akeno/runtimes/wine/<version>/wine/...      Wine aus der Release-ZIP (win/ → hier)
/data/akeno/runtimes/wine/<version>/notices/...   Lizenzen und SOURCES.txt der Release
/data/akeno/runtimes/wine-prefix/default/         geteiltes Präfix, von Akeno angelegt (akeno-prefix.json)
/data/akeno/runtimes/wine-deps/                   Wine Mono / Gecko (.msi, SHA-256 geprüft)
/data/akeno/runtimes/wine-input/<name>.input      Tastenbelegungen ([input] preset = name)
/data/akeno/runtimes/wine-cache/                  Shader-Cache (MESA_SHADER_CACHE_DIR)
/data/akeno/library/<id>/profile.json             runtime "windows", program, workdir, arguments
/data/akeno/library/<id>/wine.json                optional: Einstellungen des Spiels (3.3)
/data/akeno/library/<id>/game/                    Spieldateien; game/_installed/ nach einem Installer
/data/akeno/library/<id>/prefix/                  eigenes Präfix ("prefix": "own"; Platzhalter-DLLs, ~3 MB)
/data/akeno/library/<id>/wine.profile             optional: Prospero-Win-Profil statt des generierten
/data/akeno/library/<id>/logs/wine.log            Wines Ausgabe des letzten Starts (+ wine.previous.log)
/download0/akeno/wine-prefix[-<id>]/              Präfix im Titelspeicher, wenn lstat() auf /data verweigert wird (4.)
```

### 3.2 Das generierte Profil

```ini
[application]
id = <library-id>
name = <Titel, bereinigt>
executable = Z:\data\akeno\library\<id>\game\Game.exe
working_directory = Z:\data\akeno\library\<id>\game
arguments = <profile.json "arguments"> <wine.json "arguments">     ; nur wenn gesetzt
prefix = default
runtime = wine-wow64
architecture = pe64 | pe32                    ; aus dem PE-Kopf
graphics = auto | dxvk | opengl | gdi         ; wine.json "graphics"
dll_overrides = <wine.json>                   ; nur wenn gesetzt (WINEDLLOVERRIDES)
[display]
desktop = 1920x1080 | <wine.json "resolution">
view = window | desktop                       ; nur wenn gesetzt
scaling = fit
show_fps = false
[input]
mode = xinput | keyboard                      ; wine.json "input"
preset = <wine.json "input_preset">           ; nur wenn gesetzt
```

`make -C native wine-check` liest genau diese Varianten mit Prospero Wins eigenem v0.3.0-Parser.
Ein `wine.profile` neben dem Spiel ersetzt das generierte Profil weiterhin.

### 3.3 Einstellungen je Spiel: `wine.json`

```json
{ "schema": 1, "prefix": "shared", "windows_version": "win7", "dll_overrides": "d3d9=n,b",
  "resolution": "1280x720", "arguments": "-windowed", "graphics": "dxvk", "view": "window",
  "input": "xinput", "input_preset": "", "dependencies": ["mono"] }
```

| Schlüssel | Wirkung | Prüfung |
| --- | --- | --- |
| `prefix` | `shared` (Standard, `runtimes/wine-prefix/default`) oder `own` (`library/<id>/prefix`, Platzhalter-DLLs, wenige MB) | nur diese zwei Werte |
| `windows_version` | `HKCU\Software\Wine\AppDefaults\<exe>\Version` in `user.reg`, vor jedem Start gesetzt/entfernt | win11 … win95 (Wines Namen) |
| `dll_overrides` | Profil `dll_overrides` → `WINEDLLOVERRIDES` | Prospero Wins Zeichensatz |
| `resolution` | `[display] desktop` (virtueller Desktop/Ausgabe), skaliert auf 1080p | 320x200 bis 3840x2160 |
| `arguments` | an die Profil-Argumente angehängt | 512 Zeichen, eine Zeile, 32 Wörter |
| `graphics`, `view` | Profilwerte | auto/dxvk/opengl/gdi, window/desktop |
| `input`, `input_preset` | `xinput` (DualSense als XInput-Controller 0) oder `keyboard` (Tasten; für reine DirectInput-Spiele) | a-z, 0-9, `-`, `_` |
| `dependencies` | `mono`, `gecko-x86`, `gecko-x86_64` | nur diese drei |

Eine ungültige `wine.json` stoppt den Start mit der Begründung (kein stilles Ignorieren). Ein
Einstellungsmenü im Hub gibt es noch nicht; die Datei wird per FTP abgelegt.

## 4. Wine-Präfix: von Akeno selbst angelegt

### 4.1 Wie Prospero Win es macht

Prospero Win (v0.3.0) legt **keine** Präfixe auf der Konsole an: Patch
`0550-ntdll-ps5-no-process-creation.patch` schaltet die Prozesserzeugung ab („the prefix is
initialised offline“), `wineboot` scheitert dort „cleanly (`c00000bb`)“ (`docs/WINE_PS5_BUILD.md`),
und `tools/pw_install.py`/`pw_prefix.py` erzeugen das Präfix am PC mit derselben Wine-Version
(Wine `490f6d5`) und übertragen es per FTP. Die Release enthält kein Präfix und kein `wine.inf`
(nur `share/wine/nls`, `fonts`, Zertifikate – geprüft an der echten ZIP). Bekannt aus Prospero Wins
Hardwarelauf: Wine braucht **beide** Kopien der Module (`system32`/`syswow64` im Präfix und
`lib/wine`), `dosdevices` legt Wine auf der Konsole selbst an, und `wowprospero.dll` muss in
`system32` liegen, mit `HKLM\Software\Microsoft\Wow64\x86 = wowprospero.dll`.

### 4.2 Was Akeno stattdessen macht (`play/wine_prefix.cpp`)

`wineboot --init` besteht aus `rundll32 setupapi,InstallHinfSection` (PreInstall, DefaultInstall,
Wow64Install) plus C-Code in `wineboot.c`. Weil auf der Konsole kein zweiter Prozess startet,
führt Akeno **dieselben Schritte in eigenem Code** aus, nach Wines Regeln beim Wine-Commit der
Release (`490f6d5`):

1. **`wine.inf`** (Wines LGPL-Datei, in Akenos Assets): `PreInstall.ntamd64`,
   `DefaultInstall.ntamd64` (64-Bit-Sicht), `Wow64Install.ntx86` (32-Bit-Sicht) mit `Needs`,
   `AddReg` (alle setupapi-Flags: Typen, NOCLOBBER, APPEND, KEYONLY, 32/64BITKEY, REG_LINK) und
   `AddService`. Verzeichnis-IDs wie setupapi (`%11%` = `system32` bzw. `syswow64` in der
   32-Bit-Sicht, `%16422%` = `Program Files` bzw. `Program Files (x86)`).
2. **Registrierung wie Wines Server**: symbolische Schlüssel (`CurrentControlSet` →
   `ControlSet001`, die `Wow6432Node`-Links aus `[Wow64]`), WoW64-Umleitung (`Wow6432Node`,
   `Classes\Wow6432Node` mit Rückfall auf den 64-Bit-Schlüssel), sortierte Schlüssel, Escape-Regeln
   und Dateiformat von `server/registry.c` (`WINE REGISTRY Version 2`, `#arch=win64`, `#link`,
   `str(2):`, `hex(7):` …). Ein Lader liest `.reg`-Dateien wieder ein (für spätere Änderungen wie
   die Windows-Version).
3. **Module**: jede Datei aus `lib/wine/x86_64-windows` → `system32` (`.sys` → `drivers`), aus
   `i386-windows` → `syswow64`; 16-Bit-Module entfallen (WoW64 ohne 16 Bit). Wahlweise **Kopien**
   (geteiltes Präfix, wie Prospero Win: 362 MB) oder **Wines Platzhalter-DLLs** („Wine placeholder
   DLL“, `setupapi/fakedll.c`; der Lader lädt dann das Builtin aus `lib/wine`, `server/mapping.c`
   + `ntdll/unix/loader.c load_builtin`): 2,6 MB, für eigene Präfixe und `/download0`. Die
   WoW64-CPU (`wowprospero.dll`, `wow64native.dll`) wird immer kopiert.
4. **COM-Registrierung**: die `WINE_REGISTRY`-Ressourcen jedes Moduls (ATL-`.rgs`-Skripte,
   Grammatik von `atl/registrar.c`, Ersetzungen `%MODULE%`, `%SystemRoot%` wie `fakedll.c`). Damit
   sind u. a. DirectSound, MMDevAPI (Ton!), DirectInput, XAudio2, Quartz registriert.
5. **winsxs**: die `WINE_MANIFEST`-Ressourcen (comctl32 v6, gdiplus, msxml, VC80/VC90-Runtimes
   von Wine) als `winsxs/<arch>_<name>_<key>_<version>_<lang>_deadbeef/` plus `manifests/`. Ohne sie
   scheitern Programme mit „Common Controls 6“-Manifest beim Start.
6. **C-Teil von wineboot**: Umgebung (`NUMBER_OF_PROCESSORS`, `PROCESSOR_*`, `OS`), Computername,
   CPU unter `HARDWARE\DESCRIPTION`, `ProfileList` (ProgramData, Public, Profil von `prospero`),
   `HKCU\Environment` (TEMP/TMP), Shell-Ordner, die Benutzerordner von `C:\users\prospero`.
   `Volatile Environment` (bei wineboot flüchtig, jeder Boot neu) speichert Akeno dauerhaft in
   `user.reg`, weil wineboot auf der Konsole nie läuft – ntdll liest daraus USERPROFILE/APPDATA.
7. **Prospero Wins Konsoleneinstellung**: `Wow64\x86 = wowprospero.dll` (statt `wow64cpu.dll`).
8. `.update-timestamp = disable` (kein `wineboot --update`-Versuch), `akeno-prefix.json`
   (Wine-inf-Hash, Modulzahl). Gebaut wird in `<präfix>.akeno-new` und erst am Ende umbenannt; ein
   bestehendes Präfix (auch ein vom PC kopiertes Prospero-Win-Präfix) wird nie überschrieben.

**Nicht nachgebildet** (bewusst, oder auf der Konsole ohnehin wirkungslos): `RegisterDlls`
mit eigenem Code in `DllRegisterServer` (z. B. Typbibliotheken via `RegisterTypeLib`, mshtml-
Sonderfälle), `CopyFiles`/`UpdateInis` (NLS liegen in der Runtime, `win.ini`/`system.ini` legt Wine
bei Bedarf an), KnownDLLs-Sektionen und `KUSER_SHARED_DATA` (macht wineboot bei jedem Boot – läuft
auch bei Prospero Win auf der Konsole nicht), PnP-Geräte, Dienste-Start.

**Vergleich mit echtem wineboot**: geplant war ein Schlüssel-Vergleich gegen `wineboot --init`
derselben Wine-Version auf Linux. Ubuntus Wine 9.0 lässt sich in diesem Container installieren,
sein `wineserver` bricht hier aber sofort mit `free(): invalid pointer` ab (auch ohne Akeno). Der
Vergleich ist damit offen; die Einzelregeln sind gegen Wines Quelltext geprüft (`wine-unit`).

### 4.3 Lizenz und „keine Microsoft-Dateien“

Alles im Präfix stammt aus Wine: `wine.inf` (LGPL-2.1-or-later, unverändert, Kopfzeilen erhalten)
und die Module der Komponente (LGPL-2.1-or-later und die in `notices/` genannten Lizenzen). Die
Registrierung ist eine Auswertung dieser Dateien; die Namen „Microsoft …“ darin sind Schlüssel-
und Assemblynamen, die Wine selbst schreibt. Es werden **keine** Microsoft-Redistributables,
-Schriften oder -DLLs geladen. Akeno verteilt das Präfix nicht; jedes Präfix entsteht auf der
Konsole des Nutzers aus Dateien, die er ohnehin hat. Weitergabe des `wine.inf` im Titel ist unter
der LGPL erlaubt (Quelltext = die Datei selbst; Herkunft: `loader/wine.inf.in` bei
`490f6d5dcbb2a5047345b8af88d114bbcaad69a8`, SHA-256 `3de1d76e…aa53ab`).

## 5. `/data`-Rechte ohne Prospero Wins Helfer

Prospero Win streamt `lapy.elf` an elfldr (`127.0.0.1:9021`), das seinem Titel (PPSA99995)
erweiterte Rechte gibt; ohne sie liefert ein von ShadowMountPlus eingeblendetes `/data` bei
`lstat()` **EPERM**, und Wine endet in `server_init_process` (Prospero Wins
`docs/WINE_PS5_BUILD.md`, „Data directory“). Akeno übernimmt Prospero Wins fertiges `lapy.elf` nicht (es ist für
dessen Titel-ID PPSA99995 signiert), **baut aber seit 01.006.006 einen eigenen Lapy-Helfer für PPSA90410** aus
denselben Upstream-Quellen (`ps5/tools/build-lapy-helper.py`, `native/src/platform/elevation/`, Lizenz MIT) und
ruft ihn im Spielmodus als Route 3 nach den etaHEN-Wegen auf (`docs/stability.md`, „/data-Freigabe“). Auch das
gibt nur den laufenden Akeno-Prozess frei, keine Systemänderung.

Akenos Weg im Titel-Sandkasten:

- Wines Socket-Ordner liegt bei Prospero Wins Build **im Präfix** (`.wineserver`, Patch 0110, kein
  `/tmp`), der Server läuft im selben Prozess. Entscheidend sind also nur die Rechte am Präfix.
- Vor jedem Start prüft Akeno `lstat()` auf `<data>/runtimes` und den Präfix-Ordner. Bei EPERM
  wandert das Präfix nach **`/download0/akeno/wine-prefix`** (bzw. `-<id>` für eigene Präfixe):
  den eigenen Speicher, den jeder Titel ohne Zusatzrechte voll nutzen darf. `downloadDataSize` ist
  512 MiB, deshalb dort immer Platzhalter-DLLs (~3 MB statt 362 MB). Im Log:
  `lstat on /data refused (EPERM): prefix in …`.
- **Grenze/zwei Fälle (01.006.006):** Nach der `/data`-Freigabe in `main()` (Route 1–3) prüft
  `prepare_wine_launch` das System-`lstat` und unterscheidet klar:
  - **Fall A – `/data` lesbar** (ein Enabler hat freigegeben): das Präfix bleibt auf `/data`, Wine läuft wie am
    PC. Log: `[wine] stage: /data readable — prefix stays on /data`.
  - **Fall B – nur der Präfix-Ordner verweigert, Spielordner lesbar:** Präfix nach `/download0` (wie bisher).
  - **Fall C – nicht freigegeben, Spielordner unter `/data` nicht auflistbar:** Akeno startet Wine **nicht**
    (es würde in `server_init_process` ~20 s hängen), sondern meldet sofort und verständlich zurück zum Hub:
    „Windows-Spiele brauchen erweiterte Rechte … Homebrew-Enabler starten“. Log:
    `[wine] stage: /data not listable and no elevation — failing fast (no 20 s hang)`.
- Stufe: Implementiert, Für PS5 kompiliert. Mit der Lapy-/etaHEN-Freigabe entfällt Fall C.
- **01.006.004 (Stabilität):** Der Titel fängt `lstat()`/`access()` jetzt selbst ab und fällt bei EPERM
  auf `stat()` zurück (`ps5/runtime/sandbox.c`). Das gilt nur für Code *im* eboot (EasyRPG, JVM, Akeno).
  Wines `ntdll.prx` ist ein eigenes Modul aus der Komponente und bekommt weiter die Antwort des
  Systems; Prospero Wins eigene `__wrap_lstat`-Schicht (`wine/ps5/pw_wine_cwd_libc.c`) ruft das
  System-`lstat` auf. Deshalb prüft `lstat_refused()` bewusst das **System**-`lstat`
  (`__real_lstat`), und das `/data`-Präfix des Hubs wird im Spielmodus nur genutzt, wenn das System
  `lstat` dort erlaubt (nach Akenos Freigabe-Anfrage in `main()`). Ein `/data`-Präfix über `stat()`/`open()`
  würde Wine in `server_init_process` beenden; statt dieses 20-s-Hängers bricht 01.006.006 jetzt in Fall C
  sofort ab (siehe oben). Im Log vor jedem Start: `[wine] stage: rights (system lstat) data=… runtimes=…
  prefix-folder=… game=…` – steht dort `game=refused`, kann Wine die Spieldateien nicht
  untersuchen; dann hilft nur die volle Freigabe durch
  den Homebrew-Enabler.

## 6. Bild, Ton, DualSense, Vollbild, Offline (Codeprüfung)

| Pfad | Stand im Code (`akeno_wine.c`, Prospero Win v0.3.0) | Was das Präfix beiträgt |
| --- | --- | --- |
| Bild | `pw_wine_set_present_sink` (win32u → BGRA), `pw_videoout_ps5_present_scaled` mit `scaling = fit`; Vulkan-Spiele übernehmen VideoOut (`pw_wine_set_display_release`) | – |
| Vollbild | Desktop = `[display] desktop` (Standard 1920x1080, `wine.json resolution`), Ausgabe auf 1080p skaliert; `view = desktop` für Spiele, die eigene Fenster verschieben | – |
| Ton | `pw_wine_set_audio_sink`: 256 Stereo-Frames, 16 Bit, 48 kHz an den AudioOut-Port; Patch 0120 setzt den Treiber `wineps5` | mmdevapi/DirectSound/XAudio2 werden über COM gefunden – die CLSIDs (`{BCDE0395-…}` MMDeviceEnumerator, `{47D4D946-…}` DirectSound, 64 und 32 Bit) registriert Akenos Präfix (geprüft) |
| DualSense | `pw_wine_set_pad` jede Runde, `pw_wine_rumble` → Vibration; Patch 0470: XInput-Controller 0 als Xbox-360-Pad (045e:028e) | – |
| DirectInput | Wines `dinput` sieht **kein** Pad (kein winebus/HID-Stack im Titel) | Ausweg: `wine.json "input": "keyboard"` (+ Preset) |
| Tastatur/Maus | USB-HID, Bildschirmtastatur, `[input] mouse = left_stick` per Preset | – |
| Offline | Wine braucht kein Netz; Komponente, Präfix und Abhängigkeiten liegen nach dem ersten Laden lokal | – |

Stufe aller Zeilen: Code geprüft und Für PS5 kompiliert – **nicht** Auf PS5 gestartet.

## 7. Installer und Archive

| Format | Erkennung | Unter Wine auf der PS5 |
| --- | --- | --- |
| ZIP, tar, tar.gz | Store-Installer | Spielordner direkt |
| Einzelne `.exe` (itch.io-Upload mit Windows-Kennzeichen) | itch: ZIP bevorzugt, `.exe` nur wenn kein ZIP passt | portables Programm: läuft direkt; Installer: siehe unten |
| NSIS (`0xDEADBEEF` + `NullsoftInst`) | `wine_setup.cpp` | `/S /D=Z:\…\game\_installed`, ein Prozess → möglich. Startet der Installer weitere Programme (VC-Redist, Updater), scheitert dieser Teil |
| MSI | OLE-Signatur + `.msi` | `msiexec /i … /qn TARGETDIR=…` im selben Prozess; **Custom Actions** laufen bei Wine in einem eigenen Prozess und scheitern |
| Inno Setup | `Inno Setup Setup Data (` | **nicht möglich**: `setup.exe` startet `setup.tmp` als zweiten Prozess. Akeno lehnt mit Begründung ab (ZIP-/Portable-Version wählen oder Ordner importieren) |
| 7z, RAR, .tar.xz | – | nicht implementiert (kein Decoder im Build) |

Ablauf: Erster Start = stille Installation (der Hub zeigt danach wieder die Bibliothek), zweiter
Start = das in `_installed` gefundene Programm, das Akeno dann im Profil festhält.

**Abhängigkeiten** nur aus Wines eigenen Projekten: Wine Mono 11.3.0 (`.NET`, MIT u. a.) und Wine
Gecko 2.47.4 (MPL-2.0), Versionen und SHA-256 aus `dlls/appwiz.cpl/addons.c` bei Wine `490f6d5`.
Quelle `dl.winehq.org`, für Mono zusätzlich die Releases des Maintainers auf GitHub
(`madewokherd/wine-mono`; gleiche Bytes, Prüfsumme geprüft). Installation: `msiexec` im Präfix
vor dem nächsten Spielstart. **Keine** Microsoft-Redistributables (VC++, DirectX, .NET von
Microsoft): deren Lizenzen erlauben das Laden durch Dritte nicht zuverlässig, und Wine bringt
eigene Ersatzbibliotheken mit (msvcr*, d3dx9_*, xaudio2_*, Mono).

## 8. Build und Status

Befehle dieses Stands (Linux-Container, 2026-11-29):

- `make -C native test`: core 854, itch 75, wine 99, java 118, stability 134 Prüfungen ohne
  Fehler; `html5` hat einen **zeitabhängigen** Fehler im Keep-Alive-Test
  (`tests/html5_tests.cpp:246`, unter Last ca. 3 von 4 Läufen, auch ohne die Änderungen dieses
  Agenten; Bereich HTML5-Agent).
- `AKENO_WINE_RUNTIME=<entpackte Release>/PPSA99995/win make -C native wine-unit`: 103 Prüfungen,
  Präfix aus den echten Modulen in 0,6 s (Kopien) bzw. 0,3 s (Platzhalter) auf dem Host.
- `make -C native wine-check`: 27 Prüfungen, 0 Fehler.
- `make -C native app`: baut ohne Warnungen.
- `bash ps5/build.sh` (mit Wine): signiertes `eboot.bin`, `integrity: valid`, `check-module.py`
  ohne Befund, `PPSA90410.zip` 5 090 727 Bytes; `assets/wine/wine.inf` liegt im Titel.
- `AKENO_WINE=0 bash ps5/build.sh`: ebenso, 5 007 445 Bytes (ohne Wine, Basis 0 – der Build, der
  laut Nutzer auf der PS5 startet).

### 8.1 Adresslayout und Konverter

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


## 9. Konsolentest (für den Nutzer)

Voraussetzungen: Akeno-Build dieses Stands **mit** Wine (`PPSA90410.zip` aus `bash ps5/build.sh`),
ShadowMountPlus 1.7+, FTP-Zugang. **Kein PC-Präfix nötig.** Startet der Hub mit diesem Build
nicht, ist `AKENO_WINE=0` der Rückweg (bestätigt startfähig).

1. **Hub startet** (Build oberhalb 4 GiB): erstes Ziel überhaupt. Falls nicht: Log/klog mitschicken.
2. **Komponente und Präfix.** Ein Windows-Spiel starten → Download „Windows-Runtime“ (171 MB), danach
   „Wine-Präfix wird angelegt (einmalig)“ mit Fortschritt (362 MB Schreiben; die Konsole drosselt
   nach einigen hundert MB – mehrere Minuten sind normal). Prüfen per FTP:
   `/data/akeno/runtimes/wine-prefix/default/{system.reg,user.reg,akeno-prefix.json}` und
   `…/drive_c/windows/system32/wowprospero.dll`. Akenos Log: `[wine] prefix ready: 1555 modules,
   548 registered, 20 manifests …`.
3. **Test 1 – 64 Bit, GDI:** `winemine.exe` aus `…/wine-prefix/default/drive_c/windows/system32/` in
   einen Ordner im Importordner kopieren, importieren, starten. Erwartet: Minesweeper, Maus über USB.
4. **Rechte:** Steht im Log `lstat on /data refused (EPERM): prefix in /download0/…`, lief der
   Rückfall. Danach muss `wine.log` über `server_init_process` hinaus kommen (`server connected`).
5. **Test 2 – 32 Bit, SDL2 (SDLPoP 1.23, GPL-3.0):** Windows-Ordner importieren, starten; DualSense
   als XInput (Kreuz = A).
6. **Test 3 – Ton:** ein Spiel mit Musik (SDLPoP hat Ton). `wine.log`: `audio=OK`, am Ende
   `audio=<Zahl>` > 0.
7. **Test 4 – Installer (NSIS):** ein freies itch.io-Spiel, das nur einen NSIS-`setup.exe` anbietet.
   1. Start = stille Installation, zurück im Hub; 2. Start = Spiel. `game/_installed/` per FTP prüfen.
8. **Test 5 – wine.json:** `{"schema":1,"windows_version":"winxp","resolution":"1280x720"}` neben
   ein Spiel legen; `wine.log` zeigt das Profil mit `desktop = 1280x720`.
9. **Test 6 – Wine Mono:** ein XNA-/.NET-Spiel mit `{"schema":1,"dependencies":["mono"]}`: der Hub lädt
   83 MB, der nächste Start installiert Mono (msiexec), der übernächste startet das Spiel.
10. **Protokolle mitschicken:** `library/<id>/logs/wine.log`, Akenos Log, bei Abstürzen klog.

## 10. Risiken (offen, nur auf der Konsole klärbar)

1. **Hoher Adressraum** (5.1): der Wine-Build ist auf der Konsole noch nie gestartet.
2. **`/data`-Rechte** (5.): der `/download0`-Rückfall löst das Präfix, nicht die Spieldateien.
3. **Akenos Präfix statt wineboot**: ungetestet gegen einen echten wineboot-Lauf (4.2). Fehlende
   Typbibliotheken oder Sonderregistrierungen zeigen sich als `WINE err:` mit `CLSID`/`typelib`.
4. **Platzhalter-DLLs** (eigene Präfixe, `/download0`): auf dem PC bewährter Wine-Mechanismus;
   mit Prospero Wins Lader nicht geprüft. Rückweg: `"prefix": "shared"`.
5. **PRX aus `/data`**, **Speicher** (Akenos 2-GiB-Heap), **`exit()` von Wine**: wie bisher.
6. **Ein Programm pro Prozess**: Launcher-Ketten, Inno Setup, MSI-Custom-Actions, NW.js gehen nicht.
7. **Erster Start dauert**: Präfix (362 MB) wird bei gedrosseltem Schreiben angelegt.

## 11. Spiele

### 11.1 Prospero Wins Kompatibilitätsliste (v0.3.0, ein Konsolenmodell, Firmware 12.02)

Spielbar: Half-Life, Counter-Strike 1.6, OpenArena 0.8.8 (32 Bit, OpenGL über Zink),
Warcraft III 1.27a, Half-Life 2, GTA IV (32 Bit, DXVK/RADV), Space Cadet Pinball (32 Bit, GDI),
Wine-Minesweeper (64 Bit, GDI). Spielerbericht (nicht vom Maintainer nachgeprüft): Kerbal Space
Program 1.12.5 (Unity, 64 Bit, DXVK) bis Hauptmenü und Testflug, Prospero Win v0.2.0,
Firmware 13.60. prospero-win-profiles (`2db551b`) hat zusätzlich Profile für Atomic Bomberman,
Black Mesa, GTA San Andreas, Resident Evil HD Remaster und SDLPoP.

### 11.2 Typische itch.io-Windows-Spiele

| Engine | Was Wine dafür braucht | Belege |
| --- | --- | --- |
| Unity Mono/IL2CPP (64 Bit) | Direct3D 11 → DXVK im Präfix, Vulkan über RADV; der Crash-Handler-Prozess entfällt | nur KSP-Spielerbericht |
| GameMaker Studio 2 | Direct3D 11 → DXVK | keine |
| Godot 4 (Windows-Export) | Vulkan → winevulkan/RADV; Godot 3: OpenGL → `graphics = opengl` (Zink) per `wine.profile` | keine |
| RPG Maker MV/MZ (NW.js) | Chromium mit mehreren Prozessen | nicht erwartbar (Prozesserzeugung aus) |
| SDL2 (z. B. SDLPoP) | GDI oder OpenGL, XInput | SDLPoP-Profil |

Vorschlag für Katalog-Hinweise (nur Text, nicht eingetragen): „Windows-Spiel – läuft in Akeno mit
Wine aus Prospero Win; auf der PS5 nicht geprüft; Präfix legt Akeno selbst an; Direct3D 11 braucht DXVK, das Akenos Präfix noch nicht hat.“ Konkrete Spiele erst nach einem Konsolentest als „geprüft“ markieren.

### 11.3 Pokémon Revolution Online

**Nicht verifiziert – Seite aus dieser Umgebung nicht erreichbar.** `pokemonrevolution.net`
wird vom Netzwerk-Proxy dieser Umgebung abgewiesen (HTTP 403, „no rule allows this host“), ebenso
`dl.winehq.org`. Offizielle Downloads, Engine und Nutzungsbedingungen konnten deshalb **nicht**
nachgelesen werden. Was ohne Prüfung bekannt ist (Allgemeinwissen, auf der offiziellen Seite zu
bestätigen): ein Fan-MMO mit Unity-Client, Konto-Pflicht, nur online gegen die Server des
Betreibers; Clients für Windows, macOS, Linux und Android.

Folgen für Akeno, ehrlich bewertet:

- Ein Unity-Windows-Client braucht Direct3D 11 → **DXVK** im Präfix. Akenos Präfix enthält kein
  DXVK (Prospero Win installiert es am PC per Rezept; ein DXVK-Download als Abhängigkeit wäre der
  nächste Schritt – zlib-Lizenz, GitHub-Releases, Prospero Wins eigener Build für die Konsole).
  Ohne DXVK ist ein Fehlstart zu erwarten.
- Ein Launcher/Updater als eigener Prozess würde scheitern (ein Programm pro Prozess).
- Netz: Wines `ws2_32.prx` ist Teil der Komponente; Online-Spiele sind mit Prospero Win aber nicht
  verifiziert (Liste 11.1: nur Einzelspieler/LAN-Titel).
- Nutzungsbedingungen: Akeno würde nur den **offiziellen, unveränderten** Client mit dem eigenen
  Konto des Spielers starten – keine Automatisierung, kein Umgehen von Prüfungen, keine eigenen
  Server, kein Weiterverteilen des Clients. Vor einer Katalogaufnahme muss geklärt sein, ob die
  Bedingungen Wine/Kompatibilitätsschichten erlauben und ob der Betreiber Drittplattformen duldet.
  Anti-Cheat wird nicht umgangen.
- Stufe: keine (nicht implementiert, nicht im Katalog).

## 12. Lizenzen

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
- `native/assets/wine/wine.inf`: Wines `loader/wine.inf.in` bei `490f6d5`, LGPL-2.1-or-later,
  unverändert, im Titel unter `assets/wine/`. `play/wine_prefix.cpp` ist eine eigene
  Neuimplementierung von Wines Verhalten (GPL-3.0-or-later), keine Kopie von Wine-Code.
- Zur Laufzeit geladen, nicht verteilt: Wine Mono (MIT u. a.) und Wine Gecko (MPL-2.0), nur auf
  Wunsch eines Spiels (`wine.json`), geprüft mit Wines eigenen SHA-256-Werten.
