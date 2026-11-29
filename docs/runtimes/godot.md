# Godot 3 und 4: Runtime `godot`

Stand 29. November 2026, Akeno `01.006.000`. Nichts davon lief bisher auf einer PS5.

## Stufen

| Funktion | Stufe | Nachweis |
| --- | --- | --- |
| Erkennung `.pck` (Kopf `GDPC`) und eingebettetes Paket am Ende eines Exports (`<u64 Größe>` + `GDPC`), Engine-Version und PCK-Format aus dem Kopf | Implementiert · Unter Linux getestet | `make -C native engines-unit` |
| Godot-Windows-Export (Programm + `.pck`) läuft bis dahin über die Windows-Runtime | unverändert aus `01.005.000` | – |
| PS5-Plattformschicht für Godot 3.6 | **nicht begonnen** – bewertet, siehe unten | – |
| Godot 4.x Compatibility | nicht begonnen | – |

Standard-Build: Runtime „Geplant“, kein Build-Schalter, solange nichts linkt. Wenn der Port beginnt:
`AKENO_GODOT3=0/1` in `ps5/build.sh`, `AKENO_WITH_GODOT3`, Start nur im Spielmodus.

## Versionserkennung

`.pck`-Kopf: `"GDPC"`, `u32` PCK-Format, `u32` Major, Minor, Patch der Engine, die das Paket schrieb.
Format 1 = Godot 3.x, 2 = Godot 4.0–4.3, 3 = Godot 4.4+. Exporte mit eingebettetem Paket tragen
am Dateiende `u64 Paketgröße` und noch einmal `"GDPC"`; Akeno rechnet den Anfang zurück und liest
dort den Kopf. Die Anzeige wird „Godot 3.6.0“ usw. (`Detection::engine_version`).

Eine PS5-Vorlage muss **genau** zur Engine-Version des Pakets passen (Godot prüft Major/Minor; Patch-
Unterschiede gehen meist, Akeno sollte die Patch-Version mitführen). Nicht spielbar trotz Vorlage:
Spiele mit GDNative/GDExtension-Bibliotheken (`.so`/`.dll` neben dem Paket) und C#-Spiele
(Godot-Mono: `data_*/` mit Assemblys). Beides kann Akeno an den Dateien erkennen.

## Bewertung des Ports

**Grundlage:** [Godot](https://github.com/godotengine/godot) `3.6.3-stable` (`a3378686…`, MIT).
Godot 3.x hat keine Konsolen-Plattform im offenen Quelltext; offizielle Konsolenports (W4 Games,
Lone Wolf, Pineapple Works u. a.) sind proprietär und an Sonys SDK gebunden – keine Grundlage.

**Offene Vorlage:** [Homebrodot](https://github.com/Homebrodot/Godot) (MIT, Godot-Fork für Homebrew),
Zweig `main/3.5` = `5eccbcef` (Feb. 2024): `platform/switch` (libnx, EGL/GLES3, ~1300 Zeilen) und
`platform/vita` (~1500 Zeilen). Der Zweig `3.6` enthält die Konsolenplattformen noch nicht
(nur die Upstream-Plattformen, geprüft per `git ls-tree`). Die Switch-Schicht zeigt, was eine
PS5-Schicht braucht:

| Teil | Switch (Homebrodot) | PS5 (Akeno) |
| --- | --- | --- |
| `OS`-Klasse | `OS_Switch` auf `OS_Unix`-Basis | `OS_PS5` auf `OS_Unix` (FreeBSD-libc), ohne `execute`/`fork` |
| GL-Kontext | `context_gl_switch_egl.cpp` (EGL, GLES3) | EGL aus ps5-opengl, oder SDL-Fenster über `akeno_host_window_open(AKENO_HOST_WINDOW_GL)` |
| Pad | `joypad_switch.cpp` (HID) | SDL-GameController über `akeno_host_controller()` (Godots `JoypadLinux` braucht udev, daher eigene kleine Klasse) |
| Audio | `audio_driver_audren` | SDL-Audio über `akeno_host_audio_open` mit Callback (Godots `AudioDriverSDL` gibt es in 3.x nicht; eigener ~200-Zeilen-Treiber) |
| Dateisystem | romfs + sdmc | Spielordner + `user://` → Spielstandordner des Profils |
| Build | SCons `platform=switch` | SCons `platform=ps5` mit `ps5-cc`/`ps5-c++`, `tools=no target=release`, Module ohne `mbedtls`-Netz zuerst |

**Renderer:** Godot 3 GLES3 (bzw. GLES2-Fallback) auf Mesa von ps5-opengl – GL 4.6 Core/Compat ist
mehr als GLES3 verlangt; Godot 3 nutzt auf Desktop GL 3.3. Godot 4: nur der Compatibility-Renderer
(GL 3.3); Forward+/Mobile brauchen Vulkan, das im Titel nicht zur Verfügung steht.

**Aufwand:** Godot 3.6 rund 3–4 Wochen bis zum ersten Konsolentest (Plattformschicht 1–2 Wochen,
Cross-Build der ganzen Engine mit SCons und die C++-Laufzeit des Titels 1 Woche, Fehlersuche), danach
je weitere 3.x-Version wenige Tage. Godot 4 Compatibility 6–10 Wochen (neue `DisplayServer`-API,
RenderingDevice ohne Vulkan abschalten, Threads). Der Engine-Build selbst dauert mit 2 Kernen etwa
eine Stunde; mit den hier geteilten 4 Kernen war das in dieser Runde nicht drin.

**Warum nicht über die Linux-Runtime:** Ein Godot-Linux-Export ist eine glibc-ELF mit X11, libGL,
ALSA/PulseAudio. Der Loader müsste X11 und ALSA nachbilden (PokeMMO braucht nur SDL3/EGL) – mehr
Arbeit als die eigene Vorlage, und die Vorlage spielt jede passende `.pck` (auch aus Windows-Exporten).

## Reihenfolge

1. `platform/ps5` für 3.6.3 aus Homebrodots Switch-Schicht ableiten, `godot.sh fetch/ps5` mit Pins.
2. Host-Test der Schicht als `platform=x11`-freie Variante (SDL-Fenster) mit einem eigenen kleinen
   Projekt (`.pck` über Godots `--export-pack` aus einem selbst geschriebenen Projekt; keine fremden Spiele).
3. Konsolentest mit derselben `.pck`, dann Godot 4.x Compatibility.
