# GL-basierte Engines in Akeno: Machbarkeit und Reihenfolge

Stand 29. November 2026 (Akeno 01.006.000). Nichts davon ist auf einer PS5 getestet. Stufen: **kompiliert**,
**Host getestet** (Linux-PC), **PS5 ungetestet** / **PS5 geprüft**.

Grundlage aller Einträge ist die GPU-Grafik aus [opengl.md](opengl.md): ps5-opengl liefert
OpenGL 4.6 Core/Compatibility und EGL im Titel. Ohne sie bleibt auf der PS5 nur der
Software-Renderer von SDL, den Akeno für den Hub nutzt.

## Übersicht

| Engine | Abhängigkeiten | Lizenz | Gebaut | Größter Blocker | Aufwand | Reihenfolge |
| --- | --- | --- | --- | --- | --- | --- |
| GL-Grundlage (ps5-opengl) | Mesa 26.2.0, OpenGNM PSBC, AGC | GPL-3.0+ / MIT | siehe [opengl.md](opengl.md) | Konsolentest | – | 1 |
| RPG Maker XP/VX/VX Ace (mkxp-z) | Ruby 3.1, SDL2, SDL_image/ttf/sound, OpenAL, PhysFS, Vorbis, Theora, pixman, uchardet, GL 3.3 | GPL-2.0+ | Host (Testweg), siehe [mkxp-z.md](mkxp-z.md) | Ruby + mkxp-z für die PS5 cross-bauen, SDL mit GL-Treiber | 2–4 Wochen | 2 |
| LÖVE 11.5 (Lua) – [love.md](love.md) | LuaJIT 2.1 (ohne JIT), SDL2, OpenAL Soft, FreeType, GL 2.1/3.3 | zlib, MIT | Host getestet (Ordner, `.love`, fused `.exe` über `akeno --play`); LuaJIT für PS5 kompiliert | LÖVE-Abhängigkeiten cross-bauen, SDL-GL | 1–2 Wochen | 2 (größter Nutzen für itch.io) |
| Ren'Py 8 – [renpy.md](renpy.md) | CPython 3.12, renpy.pygame, SDL2, FFmpeg, GL 2 | MIT, PSF, zlib, LGPL | Host getestet („The Question“ über `akeno --play`); CPython für PS5 kompiliert | Stdlib-Erweiterungen statisch, 54 Ren'Py-Module + FFmpeg cross | 3–5 Wochen | 3 |
| Ren'Py 6/7 | CPython 2.7 | MIT, PSF | erkannt, als nicht spielbar gemeldet | zweite Laufzeit mit Python 2.7 | wie Ren'Py 8 | später |
| Godot 3.6 (GLES3) – [godot.md](godot.md) | eigene Plattformschicht, GL 3.3 | MIT | Erkennung mit Version aus dem PCK-Kopf | `platform/ps5` (Vorlage: Homebrodot Switch, MIT) | 3–4 Wochen | 4 |
| Godot 4 (Compatibility) | Plattform-Port, GL 3.3 | MIT | Erkennung | wie Godot 3, plus Vulkan nicht verfügbar | 6–10 Wochen | 5 |
| Unity – [dotnet-unity.md](dotnet-unity.md) | – (proprietäre Laufzeit) | proprietär | Erkennung Mono/IL2CPP | kein Port möglich; DXVK im Wine-Präfix | – | über Windows-/Linux-Runtime |
| SDL2/SDL3-Spiele (nativ) | SDL mit GL-Treiber | zlib | – | Quellcode nötig, sonst Linux-Runtime; SDL3: [sdl3.md](sdl3.md) | je Spiel | über Linux-Runtime |
| .NET/Mono (FNA, MonoGame) – [dotnet-unity.md](dotnet-unity.md) | Mono (Interpreter), FNA3D (GL), SDL2, FAudio | MIT, Ms-PL, zlib | Erkennung (Windows-Builds → Windows-Runtime) | Mono für den Titel selbst bauen | 6+ Wochen | 6 |

## Ren'Py und Python

- **Ren'Py 8** (MIT) braucht Python 3.9+ (CPython, PSF-Lizenz), **pygame_sdl2** (zlib/LGPL),
  SDL2, SDL2_image, FreeType/HarfBuzz, **FFmpeg** (Ton und Film) und **OpenGL ES 2 / GL 2**
  (Ren'Pys Modell-Renderer `gl2`). **Ren'Py 7** nutzt Python 2.7.
- CPython lässt sich ohne JIT für eine fremde Plattform bauen (`--host`, `--with-build-python`,
  `Modules/Setup.local` für statische Erweiterungen). Für die PS5 nötig: alle Erweiterungen
  statisch (kein `dlopen`), eingefrorene Standardbibliothek oder eine ZIP auf `/data`, `ctypes`
  und `subprocess` weg, `getaddrinfo` nicht verwenden (siehe Linux-Runtime).
- Einen brauchbaren Software-Pfad gibt es nicht: Ren'Py 8 kennt die Renderer `gl2`, `angle2`
  und `gles2`, alle setzen GL/GLES voraus (nach der Ren'Py-Dokumentation, nicht am Quelltext
  geprüft). Für Akeno heißt das: Ren'Py kommt erst nach der GL-Grundlage.
- Ren'Py-Spiele liefern ihre `.rpyc`/`.rpa` plattformunabhängig aus; Akeno braucht pro großer
  Ren'Py-Version eine eigene Laufzeit (7.x mit Python 2, 8.x mit Python 3).
- Reine Python-Spiele (pygame) brauchen dieselbe CPython-Laufzeit plus pygame (LGPL); für die
  meisten genügt SDL2 ohne GL.
- **Aufwand:** CPython statisch für `x86_64-sie-ps5` 1–2 Wochen; pygame_sdl2, FFmpeg und
  Ren'Py-Module (Cython) 2–4 Wochen; Konsolentests offen.

## Godot

- **Godot 3** (GLES2/GLES3) und **Godot 4** (Vulkan, Direct3D 12, *Compatibility* = GL 3.3/ES 3):
  Export-Vorlagen gibt es nur für Desktop, Mobile und Web. Für die PS5 bräuchte es einen eigenen
  Plattform-Port (`platform/ps5`: Fenster/EGL, Eingabe über SDL oder ScePad, Audio, Dateisystem,
  Threads). Als Vorlage taugen die Linux-Plattform (X11 ohne X11) und Konsolen-Community-Ports.
- Renderer auf der PS5: GLES3/Compatibility über ps5-opengl. Vulkan steht im Titel nicht zur
  Verfügung (RADV läuft nur in den Prospero-Win/MihawkOS-Aufbauten, nicht als Akeno-Grundlage).
- `.pck` ist portabel: Eine PS5-Vorlage derselben Godot-Version spielt die `.pck` eines
  Linux-/Windows-Exports, solange das Spiel keine nativen GDExtension-/GDNative-Bibliotheken
  oder C# (Mono-Build) nutzt. Die Version muss exakt passen (Akeno erkennt `GDPC` und liest die
  Engine-Version aus dem Kopf).
- **Über Akenos Linux-Runtime** (ELF-Loader nach PokeMMO Prospero): Ein Linux-Export ist eine
  Godot-ELF mit glibc, X11/Wayland, libGL, ALSA/PulseAudio. Der Loader müsste X11 und ALSA
  nachbilden (PokeMMO braucht nur SDL3/EGL); das ist mehr Arbeit als die Vorlage selbst.
  Empfehlung: eigene PS5-Vorlage für Godot 3.6 (GLES3) zuerst, dann Godot 4.x Compatibility.
- **Aufwand:** Godot 3 4–6 Wochen, Godot 4 6–10 Wochen (je Engine-Version eine Vorlage).

## Unity

Unity-Laufzeiten sind proprietär; ein Port ist ausgeschlossen. Unity-Spiele laufen nur als
Windows-Build über die Windows-Runtime (Wine nach Prospero Win, Direct3D über DXVK) oder als
Linux-Build über die Linux-Runtime (Unity-Player-ELF mit libGL/Vulkan, X11, PulseAudio – braucht
dieselben Nachbildungen wie Godot-Linux-Exporte). IL2CPP- und Mono-Builds unterscheiden sich
dabei nicht.

## SDL2/SDL3-Spiele

Native SDL-Spiele mit Quellcode: neu kompilieren gegen Akenos SDL (Software-Renderer) oder, für
GL-Spiele, gegen SDL mit dem GL-Treiber von ps5-opengl (siehe [opengl.md](opengl.md)).
Binäre Linux-Builds laufen über die Linux-Runtime; PokeMMO Prospero zeigt das für SDL3 + EGL.
Windows-Builds über die Windows-Runtime.

## .NET / Mono (FNA, MonoGame)

- Windows-.NET-Spiele: über die Windows-Runtime (Wine Mono bzw. die mitgelieferte .NET-Laufzeit).
- Nativer Weg: Mono (MIT) als Interpreter oder Full-AOT für `x86_64-sie-ps5`, **FNA** (Ms-PL)
  mit **FNA3D** (GL-Treiber über ps5-opengl), SDL2 und FAudio; MonoGame entsprechend mit seinem
  GL-Backend. Ohne JIT ist das wie auf iOS: AOT der Spiel-Assemblys bei der Installation oder
  der Mono-Interpreter.
- **`libmonosgen-2.0.so` im Payload-SDK** ist der Stub des PS5-Systemmoduls
  `libmonosgen-2.0.sprx` (916 `mono_*`-Funktionen), also Sonys eigener Mono-Laufzeit für
  Systemanwendungen. Ein Spielprozess lädt dieses Modul nicht; `ps5/tools/build-runtime.sh`
  schließt den Stub deshalb aus (ein Import davon wäre zur Laufzeit null). Auch rechtlich ist es
  keine Grundlage: Es ist eine Systemkomponente, keine verteilbare Laufzeit. Akeno müsste Mono
  selbst bauen und mitliefern.
- **Aufwand:** 6+ Wochen; nach Ren'Py und Godot.

## Empfohlene Reihenfolge

Stand `01.006.000` (Agent 7): Reihenfolge nach „die meisten echten itch.io-Spiele zuerst“.

1. GL-Grundlage auf der Konsole prüfen (`OpenGL-Test` unter Diagnose) und den SDL-Treiber „ps5gl“.
2. **LÖVE** für die PS5 (LuaJIT liegt schon vor): kleinste Abhängigkeitsliste, viele Jam-Spiele,
   fused Windows-Builds laufen damit ohne Wine.
3. mkxp-z für die PS5 (Ruby 3.1 statisch, dann mkxp-z) – Pokémon-Essentials-Spiele.
4. **Ren'Py 8** (CPython 3.12 liegt schon vor; danach Stdlib-Module, Ren'Py-Module, FFmpeg).
5. Godot 3.6, danach Godot 4 Compatibility.
6. Mono/FNA.

SDL3: Laufzeiten dieser Datei nutzen SDL2 (LÖVE 11, Ren'Py, Godot-Schicht über die Host-Schicht).
LÖVE 12 wird SDL3 verlangen; dann gilt die Empfehlung aus [sdl3.md](sdl3.md) (schmale SDL3-Fassade
über Akenos SDL2), nicht ein zweites SDL im Titel.

Quellen: [Pokémon-Essentials-Releases (mkxp-z ab v20)](https://github.com/Maruno17/pokemon-essentials/releases),
[ps5-opengl](https://github.com/darkxex/ps5-opengl), [mkxp-z](https://github.com/mkxp-z/mkxp-z).
