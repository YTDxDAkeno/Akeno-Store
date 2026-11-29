# Gemeinsame Host-Schicht (native/src/play/host/)

Eine kleine C-Schnittstelle (`akeno_host.h`, API-Version 1), die jede integrierte Runtime im
Spielmodus benutzt, statt eigene Video-, Audio- oder Pad-Schichten zu öffnen. Sie liegt über Akenos
SDL2-Port (PS5: VideoOut-, Audio- und DualSense-Treiber; OpenGL über ps5-opengl).

Zuständig: OpenGL-Agent. Andere Runtimes binden nur den Header ein.

## Bausteine

| Bereich | Funktionen | Hinweis |
|---|---|---|
| Runtime an/aus | `akeno_host_runtime_built`, `akeno_host_runtime_enabled` | Build-Flag `AKENO_WITH_<X>` plus `<data>/runtimes/disabled.txt` (eine ID pro Zeile) |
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

## Stufen

| Funktion | Stufe |
|---|---|
| Header veröffentlicht | Implementiert |
