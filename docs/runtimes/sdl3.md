# SDL3 für Runtimes: Bewertung

Stand 01.006.000, OpenGL-Agent. Für Runtimes, die SDL3 verlangen (z. B. PokeMMOs SDL3-Adapter in
der Linux-Runtime, Agent 7).

## Ausgangslage

- Akenos Titel linkt **SDL 2.30.12** aus ps5-payload-devs Fork (`release-2.30.x-ps5`, Commit
  `ee4c47dc`) mit Akenos Patches (`ps5/patches/sdl`). Darin stecken die PS5-Treiber: VideoOut
  ("ps5"), Audio, DualSense (ScePad, Touchpad), IME-Tastatur; in GL-Builds zusätzlich "ps5gl".
- ps5-payload-dev hat **keinen SDL3-Fork** (geprüft per `git ls-remote`: nur der 2.30-Zweig; ein
  Repository `ps5-payload-dev/SDL3` existiert nicht öffentlich).
- **sdl2-compat** (libsdl-org, zlib, aktuell `release-2.32.74`) ist die SDL2-API *über* SDL3. Es
  hilft also nur, wenn SDL3 selbst auf der PS5 läuft – die umgekehrte Richtung (SDL3-API über SDL2)
  gibt es offiziell nicht.

## Wege

| Weg | Aufwand | Bewertung |
|---|---|---|
| A. SDL3 auf die PS5 portieren (Video/Audio/Joystick/IME-Treiber nach SDL3s Treiber-API neu, dazu "ps5gl"), dann sdl2-compat für die bestehenden SDL2-Nutzer | 3–5 Wochen | Sauber, aber zwei SDL-Generationen im Titel oder Umstellung von Hub und EasyRPG; hohes Risiko für den Hub |
| B. Schmale SDL3-Fassade über Akenos SDL2 (nur die Funktionen, die der jeweilige Adapter importiert; Namen wie `SDL_CreateWindow` kollidieren, daher als eigene Bibliothek mit Präfix im Loader der Linux-Runtime aufgelöst) | 3–7 Tage je Verbraucher | **Empfohlen.** Die Linux-Runtime löst Importe ohnehin selbst auf; SDL3-Symbole lassen sich auf `akeno_sdl3_*` umbiegen, die auf SDL2 bzw. die Host-Schicht (`akeno_host.h`) zeigen |
| C. Den Verbraucher auf SDL2 zurückbauen | je nach Programm | Nur bei offenem Quelltext möglich |

## Empfehlung

Weg B: Agent 7 listet die SDL3-Importe des Adapters (`readelf --dyn-syms`), die Fassade bildet sie
auf SDL2 ab (Fenster/GL über `akeno_host_window_open`, Gamepad über `akeno_host_controller`,
Audio-Streams über `akeno_host_audio_open` mit Callback). SDL3-Gamepad-, Audio-Stream- und
Property-APIs unterscheiden sich deutlich von SDL2; Abbildung pro Funktion prüfen, nicht raten.
Weg A erst, wenn mehrere Runtimes viel von SDL3 brauchen.

## Stufen

| Funktion | Stufe |
|---|---|
| Bewertung | Implementiert (Dokument) |
| SDL3-Fassade | nicht begonnen |
