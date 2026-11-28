# Windows-Runtime in Akeno (Wine nach Prospero Win)

Stand: 2026-11-28. Dieses Dokument beschreibt, wie Akeno Windows-Spiele **im eigenen Titel**
startet, auf welcher Grundlage (Prospero Win, LGPL-2.1-or-later) und was davon wie weit
geprüft ist. Statusstufen wie im übrigen Projekt:

- **kompiliert** – baut mit Akenos PS5-Toolchain (clang-18, x86_64-sie-ps5) bzw. auf dem Host,
- **Host getestet** – durch `make -C native test` auf Linux geprüft,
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
| Neuester `main` beim Prüfen | `18115ce` (2026-11-01) – **nicht** verwendet, siehe ABI |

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
(Prüfdatei `win/wine/lib/wine/x86_64-unix/ntdll.prx`). Das stimmt mit dem Paketskript überein.
Die Lizenztexte liegen **außerhalb** von `win/`; Akeno übernimmt sie zusätzlich (siehe 6.).

## 2. ABI-Kopplung zwischen Titel und PRX-Modulen

Die PRX-Module der Release-ZIP wurden gegen die Titelseite von Prospero Win **bei v0.3.0**
gebaut. Akeno spricht dieselben Schnittstellen und muss deshalb genau diesen Stand verwenden.
Die Schnittstelle besteht aus:

1. **PRXDESC1-Exporttabelle** (`wine/ps5/pw_wine_prx.h`): Die Firmware führt bei
   Anwendungs-PRX weder `module_start` aus noch löst `sceKernelDlsym` deren Exporte auf. Jedes
   Wine-Modul trägt daher eine Tabelle `{Name, Adresse}` mit der Kennung `"PRXDESC1"`, die der
   Titel in den Segmenten des geladenen Moduls sucht (`sceKernelLoadStartModule`,
   `sceKernelGetModuleInfo`, Datensatz 0x160 Bytes, Segmente ab 0x108, Anzahl bei 0x148).
2. **Sink-Schnittstelle** (`wine/ps5/pw_wine_sink.h`), über Exporte von `ntdll.prx`:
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
     muss seinen eigenen VideoOut-Handle vorher schließen;
   - `pw_cwd_set(host_dir)` – logisches Arbeitsverzeichnis (ein Titel kann nicht `chdir`);
   - `dlsym` – Wines eigener Lader, u. a. für `pw_videoout_quiesce`, `pw_videoout_idle`,
     `pw_videoout_show_tiled` aus `libvulkan.prx`.
3. **Umgebung**: `WINEPREFIX`, `WINE_PS5_NTDLL_DIR`, `WINELOADERNOEXEC=1`, `WINEARCH=wow64`,
   `HOME`, `USER=prospero`, `WINEDEBUG`, `WINE_PS5_VIEW`, `WINE_PS5_DESKTOP`,
   `MESA_SHADER_CACHE_DIR`, `WINE_PS5_WOW64_CPU` (32-Bit-CPU), `WINEDLLOVERRIDES`.

Akeno übernimmt die Titelseite deshalb als Quelltext aus Prospero Win **am Tag-Commit
`404cac6`** (Abruf und Prüfung des Commits durch `native/tools/wine.sh`), nicht aus einem
neueren `main`.

## 3. Was Akenos PS5-Titel gegenüber Prospero Win anders macht (Risiken)

| Punkt | Prospero Win | Akeno | Folge |
| --- | --- | --- | --- |
| Adresslayout des eboot | `ps5-pie-high.ld`: `.text` ab `0x100000000` („keep the low PE32 address range free for fixed-base games“) | bisher `ps5-pie.ld`: `.text` ab 0 | Mit Wine braucht Akeno das hohe Layout; beide Dateien unterscheiden sich nur in dieser Basisadresse (geprüft per `diff`). |
| Heap | Systemheap des Titels (libc.prx) | `ps5/runtime/heap.c`: bis zu 2 GiB Direktspeicher für `malloc` | Weniger Direktspeicher für Wine und das Spiel. Risiko auf der Konsole. |
| SDL | keins | SDL2 im eboot (Hub, EasyRPG) | Im Windows-Spielmodus wird SDL nicht initialisiert; VideoOut/Pad/Audio öffnet allein die Wine-Seite. |
| `/data`-Zugriff | eigener Hilfs-Payload `lapy.elf` (für die Titel-ID PPSA99995 gebaut), der dem Prozess erweiterte Rechte gibt | **nicht übernommen**; Akeno nutzt das von ShadowMountPlus 1.7+ eingeblendete `/data` | Prospero Win dokumentiert, dass ein nur eingeblendetes `/data` bei `lstat()` `EPERM` liefert und Wine dann in `server_init_process` endet. Ob das bei Akeno zutrifft, ist der **erste Konsolentest**. |
| Laufzeitort | `/app0/win/...` oder `/mnt/sandbox/PPSA99995_000/app0/win/...` | `/data/akeno/runtimes/wine/<version>/...` | PRX aus `/data` statt aus dem Titelabbild: ungetestet, ob der Lader das zulässt. |
| Wine-Präfix | auf dem PC mit gleichem Wine erstellt und übertragen (`tools/pw_install.py`, `pw_prefix.py push`) | dieselbe Bedingung | Auf der Konsole läuft kein `wineboot` (Prozesserzeugung ist aus). Akeno kann kein Präfix erzeugen. |

## 4. Wine-Präfix

Prospero Win: „The PS5 side doesn't run installers itself: its Wine has process creation turned
off“ und in `tools/pw_prefix.py`: „the console cannot make them (wineboot does not run there)“.
Ein Präfix braucht `system.reg`, `user.reg`, `userdef.reg`, `drive_c/windows/system32` (eigene
Kopien von Wines DLLs, rund 300 MB), `wowprospero.dll` in `system32` und den Registry-Wert
`HKLM\Software\Microsoft\Wow64\x86 = wowprospero.dll`. Symbolische Links (Laufwerke `c:`/`z:`)
kann ein PS5-Titel nicht anlegen; Prospero Win hält sie in `.pw-symlinks`-Tabellen.

Akeno sucht das Präfix eines Spiels in dieser Reihenfolge und startet Wine nur, wenn eines
existiert (`system.reg` vorhanden):

1. `<data>/library/<id>/prefix` (eigenes Präfix des Spiels),
2. `<data>/runtimes/wine-prefix/default` (von allen Spielen geteilt).

Fehlt beides, zeigt der Hub eine deutsche Meldung mit dem Weg über Prospero Wins PC-Werkzeuge
(oder dem Kopieren eines vorhandenen `/data/prospero-win/prefix`).

## 5. Spiele

*(wird ergänzt: Pokémon Revolution Online, typische itch.io-Engines, Kompatibilitätsliste)*

Prospero Wins Kompatibilitätsliste (COMPATIBILITY.md bei v0.3.0, ein Konsolenmodell,
Firmware 12.02): spielbar sind Half-Life, Counter-Strike 1.6, OpenArena 0.8.8 (32 Bit, OpenGL
über Zink), Warcraft III 1.27a, Half-Life 2, GTA IV (32 Bit, DXVK/RADV), Space Cadet Pinball
(32 Bit, GDI), Wine-Minesweeper (64 Bit, GDI). Spielerbericht: Kerbal Space Program 1.12.5
(Unity, 64 Bit, DXVK) bis Hauptmenü und Testflug, mit Prospero Win v0.2.0, Firmware 13.60.
Keine Einträge für GameMaker, Godot, RPG Maker MV/MZ (NW.js) oder Unity IL2CPP.

## 6. Lizenzen

*(wird ergänzt)*
