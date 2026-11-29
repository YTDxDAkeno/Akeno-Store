# .NET (FNA, MonoGame, XNA) und Unity

Stand 29. November 2026, Akeno `01.006.000`. Nichts davon lief bisher auf einer PS5.

## Stufen

| Funktion | Stufe | Nachweis |
| --- | --- | --- |
| Erkennung FNA (`FNA.dll`), MonoGame (`MonoGame.Framework.dll`), XNA (`Microsoft.Xna.Framework.dll`) in Windows-Ordnern → Engine „FNA (Windows, .NET)“ usw., Runtime `windows` | Implementiert · Unter Linux getestet | `make -C native engines-unit` |
| Erkennung Unity Mono / IL2CPP (Windows) | aus `01.005.000` (`runtimes.cpp`, `find_windows_program`) | `make -C native test` |
| Eigene .NET-Runtime (Mono für die PS5) | nicht begonnen – bewertet, siehe unten | – |
| Unity über die Windows-Runtime | hängt an DXVK im Präfix, siehe [windows.md](windows.md) | – |

## .NET-Spiele

**Heute:** Windows-Builds von FNA-/MonoGame-/XNA-Spielen laufen über die Windows-Runtime mit Wine Mono
(`wine.json` `"dependencies": ["mono"]`, siehe [windows.md](windows.md)); FNA/MonoGame zeichnen dort
mit OpenGL (Zink) oder Direct3D 11 (DXVK).

**Eigene Runtime (Bewertung):** Das `libmonosgen-2.0` des Payload-SDKs ist nur der Stub von Sonys
System-Mono (`libmonosgen-2.0.sprx`) für Systemanwendungen – ein Spielprozess lädt es nicht, und es ist
nicht verteilbar ([gl-engines.md](gl-engines.md)). Ein eigener Weg wäre:

| Teil | Projekt / Lizenz | Arbeit |
| --- | --- | --- |
| Laufzeit | [Mono](https://github.com/mono/mono) 6.12 (MIT) mit **Interpreter** (`--enable-interpreter`, kein JIT im Titel) oder Full-AOT bei der Installation | Cross-Build für `x86_64-pc-freebsd`-ähnliches Ziel mit `ps5-cc`; Boehm/SGen-GC und Threads auf der Titel-libc; 2–3 Wochen |
| Klassenbibliothek | Mono-BCL `net_4_x` (MIT/Apache-2.0) | Komponente zum Nachladen (~60 MB) |
| FNA | [FNA](https://github.com/FNA-XNA/FNA) (Ms-PL) + FNA3D (zlib, OpenGL-Treiber über ps5-opengl), FAudio (zlib) auf Akenos SDL2 | FNA nutzt SDL2 – passt zur Host-Schicht; 1–2 Wochen |
| MonoGame | MonoGame DesktopGL (Ms-PL/MIT) mit SDL2 + OpenAL | ähnlich FNA |

Spiele liefern ihre `.exe`/`.dll` als plattformunabhängige CIL; die Windows-spezifischen Teile
(`SDL2.dll`, `FNA3D.dll`) ersetzt Akeno durch die eigenen (FNA macht das auf Linux/macOS genauso über
`dllmap`). **Aufwand gesamt 6+ Wochen**, Interpreter-Leistung für 3D-Spiele fraglich. Empfehlung:
nach LÖVE, Ren'Py und Godot; bis dahin die Windows-Runtime.

## Unity

Die Unity-Laufzeit ist proprietär und an Unitys Plattformverträge gebunden: Akeno portiert sie nicht
und lädt keine Unity-Laufzeit aus fremden Quellen. Unity-Spiele laufen nur, wie sie ausgeliefert werden:

| Build | Weg in Akeno | Grafik | Was fehlt |
| --- | --- | --- | --- |
| **Windows, Mono** (`<Name>_Data/Managed`, `MonoBleedingEdge/`) | Windows-Runtime (Wine) | Direct3D 11 → **DXVK** (Vulkan über RADV aus Prospero Win); alternativ `-force-glcore` → OpenGL über Zink/wined3d | DXVK im Präfix (laut [windows.md](windows.md) noch nicht enthalten); Konsolentest |
| **Windows, IL2CPP** (`GameAssembly.dll`) | Windows-Runtime | wie oben | wie oben; IL2CPP ist nativer Code, für Wine kein Unterschied |
| **Linux** (`<Name>.x86_64` + `UnityPlayer.so`) | Linux-Runtime (ELF-Loader) | `libGL`/Vulkan über GLX/EGL, X11, PulseAudio | X11- und PulseAudio-Nachbildung im Loader, `UnityPlayer.so` braucht viele glibc-Teile – deutlich mehr Arbeit als PokeMMO (SDL3/EGL) |
| **WebGL** | HTML5-Runtime | WebGL 2 | eigener WebKit-Build ([html5.md](html5.md)) |

Die Spielart (Mono/IL2CPP) ändert am Weg nichts: beide brauchen die Windows- bzw. Linux-Runtime.
Direct3D 11 auf der PS5: **DXVK** setzt Vulkan voraus (RADV in Prospero Win). Der Weg über
`wined3d` (D3D11 → OpenGL) mit ps5-opengl wäre die Alternative, falls Vulkan im Titel nicht
verfügbar ist; wined3d ist langsamer und unterstützt nicht jedes D3D11-Feature. `vkd3d` betrifft nur
Direct3D 12 (Unity-Spiele mit DX12-Standard, selten). Unity-Spiele mit Anti-Cheat oder Online-Konto
werden nicht umgangen (siehe [windows.md](windows.md), Abschnitt Fan-MMO).

**Konsolentest Unity (sobald DXVK im Präfix ist):** ein kleines Unity-Windows-Spiel (Mono, D3D11)
bis ins Hauptmenü, Pad über XInput, dann dasselbe mit `-force-glcore`.
