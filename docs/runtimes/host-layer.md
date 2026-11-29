# Gemeinsame Host-Schicht (native/src/play/host/)

Eine kleine C-Schnittstelle (`akeno_host.h`, API-Version 1), die jede integrierte Runtime im
Spielmodus benutzt, statt eigene Video-, Audio- oder Pad-Schichten zu öffnen. Sie liegt über Akenos
SDL2-Port (PS5: VideoOut-, Audio- und DualSense-Treiber; OpenGL über ps5-opengl).

Zuständig: OpenGL-Agent. Andere Runtimes binden nur den Header ein.

## Bausteine

| Bereich | Funktionen | Hinweis |
|---|---|---|
| Runtime an/aus | `akeno_host_runtime_built`, `akeno_host_runtime_enabled` | Build-Flag `AKENO_WITH_<X>` plus `guard::runtime_enabled` (Schalter unter Runtimes, `<data>/runtimes.json`, Absturzschutz; `play/guard.hpp`) |
| Sitzung | `akeno_host_begin`, `akeno_host_end`, `akeno_host_error`, `akeno_host_log` | nur im Spielmodus, nie beim Hub-Start |
| Ordner | `akeno_host_saves_dir`, `akeno_host_data_dir`, `akeno_host_rtp_dir("xp"/"vx"/"vxace"/"2000"/"2003")` | RTP nur aus der eigenen Kopie des Spielers |
| Fenster | `akeno_host_window_open` (Software oder GL), `akeno_host_present_pixels`, `akeno_host_present_gl`, `akeno_host_gl_proc` | PS5 immer 1920x1080 Vollbild; GL nur in GL-Builds |
| Audio | `akeno_host_audio_open` (Callback oder Queue), `akeno_host_audio_queue`, `_pause`, `_close` | S16, interleaved |
| Eingabe | `akeno_host_controller`, `akeno_host_pad_read`, `akeno_host_pad_mapping` | DualSense als SDL-Gamecontroller, Akeno-Standardbelegung |
| Rückkehr | `akeno_host_poll`, `akeno_host_should_return`, `akeno_host_return_to_hub` | Touchpad + Options 2 s gedrückt = zurück zum Hub |

## Standardbelegung

Kreuz = Bestätigen, Kreis = Zurück, Options = Menü, Viereck/Dreieck frei für die Runtime.
Touchpad und Options zusammen 2 Sekunden halten beendet das Spiel und startet den Hub neu
(wie `--return=<id>`).

## Videotreiber im Spielmodus

Software-Fenster nutzen den VideoOut-Treiber "PS5" von Akenos SDL. GL-Fenster brauchen
ps5-opengls SDL-Treiber; Akeno trägt ihn als **zweiten** Treiber ein (siehe opengl.md, Stufe 2),
und die Host-Schicht wählt ihn per `SDL_HINT_VIDEODRIVER` nur, wenn eine GL-Runtime ein
GL-Fenster öffnet. Der Hub selbst nutzt ihn nie.

## Dateien

- `native/src/play/host/akeno_host.h` – die öffentliche C-Schnittstelle (für C- und C++-Runtimes)
- `host_core.cpp/.hpp` – ohne SDL: RTP-Arten, Rückkehr-Kombination, Letterbox,
  Pad-Mapping (Unit-Tests: `make -C native host-test`, `tests/host_tests.cpp`)
- `host_sdl.cpp` – die SDL-Umsetzung (Fenster, GL-Kontext, Audio, Pad, Rückkehr)
- An/Aus prüft `play.cpp` über `guard::runtime_enabled` vor **jeder** Runtime; die Host-Schicht fragt
  dieselbe Stelle (keine eigene Liste). `akeno_host_return_to_hub` ruft `guard::mark_clean_exit()`.

## Benutzung (Beispiel)

```c
AkenoHostGame g = {"mkxpz", profile_id, title, folder, saves};
if (akeno_host_begin(&g) != 0) return report(akeno_host_error());
AkenoHostWindowSpec w = {AKENO_HOST_WINDOW_GL, 640, 480, 3, 3, 0, 1};
if (!akeno_host_window_open(&w)) return report(akeno_host_error());
while (akeno_host_poll()) { draw(); akeno_host_present_gl(); }
akeno_host_return_to_hub(0);
```

Einschränkungen des "ps5gl"-Treibers (aus ps5-opengl übernommen): genau **ein** Fenster
1920x1080, nicht skalierbar, doppelt gepuffert RGBA8 ohne MSAA/sRGB, genau ein GL-Kontext
(Core 3.3–4.6 oder Compatibility bis 4.6), Swap-Intervall 0 oder 1, kein Fenster-Resize.
Runtimes rendern in ihre logische Größe und skalieren selbst (mkxp-z tut das).

EasyRPG nutzt die Schicht bisher nur über die gemeinsame An/Aus-Prüfung in `play.cpp`; Fenster,
Audio und Pad öffnet EasyRPGs eigener SDL-Code wie bisher (Umstellung wäre riskant, weil dessen
Hauptschleife SDL selbst verwaltet).

## Stufen

| Funktion | Stufe |
|---|---|
| Header (API 1) veröffentlicht | Implementiert |
| Laufzeit an/aus über `guard::runtime_enabled` | Implementiert (Prüfung selbst: Guard des Leads) |
| GL-Fenster + `SDL_GL_CreateContext` über die Schicht | Unter Linux getestet (OpenGL-Test unter Xvfb/llvmpipe bestanden) · Für PS5 kompiliert (`AKENO_GL=1`) |
| Software-Fenster, Audio, Pad, Rückkehr-Kombination | Implementiert · Für PS5 kompiliert; Kombination und Letterbox per Unit-Test geprüft, kein echtes Pad |
| Auf PS5 gestartet | nein (keine Konsole) |
