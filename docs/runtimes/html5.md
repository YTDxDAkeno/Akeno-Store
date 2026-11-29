# HTML5-Runtime (Web-Spiele offline im Vollbild, ohne Browser)

Stand: 29.11.2026 (Akeno 01.006.000). Akeno hat jetzt eine **eigene Spiel-Runtime** für
heruntergeladene HTML5-Spiele: QuickJS-ng (JavaScript-Interpreter, kein JIT) mit Canvas 2D,
`<audio>`/Web-Audio-Teilmenge, Gamepad API, `localStorage` im Spielstand-Ordner, Timern und
XHR/`fetch` auf die Spieldateien – im Spielmodus von Akeno, ohne Adressleiste, ohne Browser, ohne
zweite App. Stufen: Implementiert · Unter Linux getestet · Für PS5 kompiliert · Auf PS5 gestartet ·
Gameplay verifiziert · Multiplayer verifiziert.

| Teil | Stufe |
| --- | --- |
| Seiten-Runtime `native/src/play/html5/web_page.{hpp,cpp}` + `prelude.js.inc` (DOM-Ausschnitt, Events, Timer, rAF, XHR/fetch, Blob/URL, TextEncoder, atob/btoa, localStorage, Gamepad API, Audio-Element, Web-Audio-Teilmenge, ES-Module) | Implementiert · Unter Linux getestet (`make html5-page`) · Für PS5 kompiliert |
| Canvas 2D in Software `canvas2d.{hpp,cpp}` (Pfade, Bögen, Kurven, kantengeglättete Füllung non-zero/even-odd, Striche, Transformationen, Clip, Verläufe, Muster, drawImage, fillText mit Inter, get/putImageData, 7 Compositing-Arten) | Implementiert · Unter Linux getestet · Für PS5 kompiliert |
| Ton `audio_mixer.{hpp,cpp}` (WAV, Ogg Vorbis über stb_vorbis; 48 kHz Stereo, 256 Stimmen) | Implementiert · Unter Linux getestet (Dekodieren und Mischen; kein Hörtest) |
| Spielmodus `html5_backend.cpp` (SDL-Fenster, SDL-Ton, DualSense → Gamepad API + Tasten, Maus, Neu laden, Beenden) | Implementiert · Unter Linux getestet (Spielmodus mit Bildschirmfoto, siehe 5.) · Für PS5 kompiliert |
| Echtes Spiel: MDN Breakout (CC0, unverändert) | Unter Linux getestet (headless bis Game-Over, 1064 Bilder; im Spielmodus) |
| Auf PS5 gestartet / Gameplay verifiziert | **nein** (keine Konsole) |
| WebGL, WebAssembly, IndexedDB, WebSockets, MP3 | **fehlt** (siehe 6.) |
| Loopback-Spieleserver `native/src/runtime/html5.{hpp,cpp}` | wie bisher getestet; von der QuickJS-Runtime nicht gebraucht (sie liest die Dateien direkt), bleibt für eine spätere volle Web-Engine |

Schalter: Host `make HTML5=1` (Standard) / `HTML5=0`; PS5 `AKENO_HTML5=1 bash ps5/build.sh`
(Standard `0`, bis ein Konsolentest vorliegt). Die Runtime startet nur im Spielmodus für ein Spiel
mit Runtime `html5`, nie beim Hub-Start. Ohne Schalter bleibt `html5` im Runtime-Manager „Geplant“,
mit Schalter „Integriert (Stufe 1: Canvas 2D)“.

## 1. Befund (Stand 01.005): wie die beiden PS5-WebKit-Ports gebaut sind

### Parallax Browser (`rikleigh/parallax-browser`, GPL-3.0; WebKit LGPL-2.1/BSD-2-Clause)

- Titel `PPSA99207` ist der **UIProcess** (`port/webkit/apps/title/ps5browser.c`) mit eigenem
  WPE-Plattform-Backend (`port/webkit/wpe-ps5/`): Bild über ps5-opengl-EGL bzw. ANGLE auf RADV,
  DualSense, Systemtastatur (`port/webkit/README.md:8-11`).
- **WebProcess und NetworkProcess** sind ein eigenes Payload-ELF `ps5wk-child.elf`
  (`apps/child/ps5wk-child.cpp`), das der Titel über den lokalen elfldr startet (README.md:12-13;
  `wpe-ps5/PS5LaunchProtocol.h:24,45`: Port 9021). JavaScriptCore mit JIT, Skia auf der CPU.
- **WebKit ist eine statische Bibliothek** (`WebKit_LIBRARY_TYPE STATIC`), gelinkt in den eboot und in
  das Child-ELF (README.md:1841-1843).
- Titelordner (`apps/title/package.sh`): `eboot.bin`, `sce_module/libc.prx` (Zeile 237),
  `ps5wk-child.elf` (Zeile 253), `runtime/` mit ICU-Daten, Schriften, CA-Bündel, Startseite
  (Zeilen 269-284; README.md:1771-1780: 330 Dateien, 92 MB, beim ersten Start nach
  `/data/ps5webkit` kopiert), `ui/`, `adblock/`.
- Der Titel entsperrt sich vor dem Start der Kindprozesse (etaHEN-Unjail in `spike_title_init`,
  `ps5browser.c:3823-3828`). WebGL über einen GPU-Prozess im Titel, Web Audio, Gamepad-Modus
  (README.md:39-45, 697-711).

### ProsperoWeb (`kvaps/ProsperoWeb`, GPL-3.0-or-later; WebKit PlayStation-Port)

- `PRWB00001/eboot.bin` ist die UI als nativer Titel, `prosperoweb.elf` das Payload für WebProcess und
  NetworkProcess (README.md:50).
- „A privileged ELF loader is required. The sandboxed title cannot create its own processes
  (`rfork_thread` … `EPERM`)“ (README.md:35); `rfork`+`ptrace`+`execve` aus dem großen App-Prozess
  bringt die Konsole zum Absturz (`docs/ps5-runtime.md:276-282, 327`).
- Keine GPU-Beschleunigung, kein WebGL, kein Web Audio (README.md:38-39) – für Spiele ungünstiger
  als Parallax.
- Studie `docs/spike-inprocess-webkit.md`: WebProcess/NetworkProcess als Threads im Titel sind nur mit
  einem großen, dauerhaften Umbau von WTF möglich (ein „Main Thread“ pro Prozess, ~1000
  Dispatch-Stellen, synchrone IPC); nicht realistisch.
- `docs/no-elfldr.md`: etaHEN startet den elfldr auf 9021 selbst; ohne ihn geht es nicht.

### Folge für Akeno

Eine Engine-Komponente aus dem signierten ZIP (z. B. `ps5wk-child.elf` + `runtime/` aus `PPSA99207`)
reicht **nicht**: Die UIProcess-Hälfte von WebKit steckt im eboot des Browsers, und UIProcess und
Kindprozess müssen aus **demselben Build** stammen (WebKits IPC-Nachrichten werden pro Build
erzeugt). Akeno müsste WPE WebKit am selben Stand mit denselben Patches selbst bauen, die UIProcess-
Seite in den eigenen eboot linken und das Child-ELF des eigenen Builds über den elfldr starten. Den
Browser-Titel selbst zu starten widerspricht der Architektur (Spiele laufen in Akeno).

Was Akeno für den Spielmodus schon hat: den Start eines Payloads über den elfldr
(`platform::send_to_loader`, auch der Akeno-Start nutzt `ps5/payload/launch.c`) und SDL2 für Pad und Ton.

## 2. Welche Engine? Vergleich für einen Einzelprozess-Port auf der PS5

Randbedingungen (belegt): Ein Titel kann keinen Prozess starten (`rfork_thread` → `EPERM`,
ProsperoWeb README.md:35; Akenos Linux-Runtime: `fork`/`posix_spawn` abgelehnt,
docs/runtimes/linux.md). Ausführbarer Code liegt in Titeln in flexiblem Speicher, wird RW
geschrieben und dann per `mprotect` RX gesetzt (docs/runtimes/linux.md, Zeile „Speicher (PS5)“).
Gleichzeitig schreib- und ausführbare Seiten (RWX), wie sie ein klassischer JIT nutzt, sind für
Akeno **nicht belegt**; Parallax lässt JavaScriptCore mit JIT im Child-ELF laufen, das der
privilegierte elfldr startet – nicht im Titel. Ein JIT im Titel müsste W^X umschalten oder doppelt
mappen; das ist ungetestet. Deshalb: **die Engine muss ohne JIT brauchbar sein.**

| Kandidat | Ein Prozess? | JIT nötig? | Grafik/Ton/Pad | Lizenz | Bewertung |
| --- | --- | --- | --- | --- | --- |
| WebKit (WPE/PlayStation-Port wie Parallax/ProsperoWeb) | nein: UIProcess + Web-/NetworkProcess; als Threads laut ProsperoWebs `docs/spike-inprocess-webkit.md` nicht realistisch (WTF-Hauptthread pro Prozess, ~1000 Dispatch-Stellen, synchrone IPC) | JSC hat einen LLInt ohne JIT; Parallax nutzt JIT | WebGL (ANGLE/ps5-opengl), GStreamer | LGPL-2.1/BSD; Ports GPL-3.0 | sehr hoch: 1-2 Wochen Bau (GLib, libsoup, Skia, ICU, GStreamer), übersteigt diese Umgebung; plus elfldr und etaHEN-Unjail. Wiederverwendbar (GPL-3.0, verträglich): Parallax' `wpe-ps5`-Backend und Bauskripte – aber nur mit dem Mehrprozess-Modell. **Zurückgestellt.** |
| Servo-Komponenten | mehrthreadig in einem Prozess möglich | SpiderMonkey (Interpreter möglich) | WebGL über surfman | MPL-2.0 | sehr hoch: kein Rust-Target für die PS5 |
| V8 `--jitless` | ja | nein | nur JS, Shim nötig | BSD-3 | hoch: GN-Bau, eigene Plattformschicht, ~30 MB; ohne JIT kein Vorteil gegenüber einem schlanken Interpreter |
| JavaScriptCore allein (LLInt) | ja | nein | nur JS, Shim nötig | LGPL-2.1/BSD | mittel-hoch: WTF/ICU-Abhängigkeit, CMake-Port nötig |
| Duktape | ja | nein | nur JS | MIT | gering, aber nur ES5.1: moderne Spiele (Klassen, async, Module) laufen nicht |
| **QuickJS-ng + eigener Shim** (Ejecta-Prinzip: JS-Engine, Canvas/Audio/Gamepad nativ) | **ja** | **nein** (Bytecode-Interpreter) | Canvas 2D in Software, Ton über SDL, Pad über SDL-Gamecontroller; WebGL später über ps5-opengl | **MIT** | **gering**: 5 C-Dateien, für die PS5 in 20 s gebaut (`native/tools/quickjs.sh`), ES2023 mit Modulen, Promises, `FinalizationRegistry` |
| Ultralight | – | – | – | proprietär | ausgeschlossen |

**Entscheidung:** QuickJS-ng v0.10.1 (Commit `3c9afc9943323ee9c7dbd123c0cd991448f4b6c2`, MIT) mit
Akenos eigener Browser-Umgebung auf SDL. Läuft in einem Titelprozess, braucht weder JIT noch
elfldr, baut sofort für `x86_64-sie-ps5`, und Akeno kontrolliert jede Schnittstelle (nur die
Spieldateien, nur `<saves>/webdata`, kein Netz). Preis: kein vollständiger Browser – Spiele, die
CSS-Layout oder DOM-Text als Oberfläche nutzen, sowie WebGL-/WebAssembly-Exporte laufen in Stufe 1
nicht. WebKit bleibt die Option für eine spätere volle Web-Engine.

Leistung: ein Interpreter ist bei reiner Rechenlast vielfach langsamer als ein JIT; Canvas-Spiele
verbringen ihre Zeit meist im (hier nativen) Zeichnen. Für große Engines (Phaser 3, Construct 3,
RPG Maker MZ mit PixiJS) ist die Bildrate ohne Konsolenmessung offen – und sie brauchen ohnehin
WebGL (Stufe 2).

## 3. Aufbau der Runtime

- `web_page.cpp`: liest die Startseite (`inspect_game`), führt `<script>` in Dokumentreihenfolge
  aus (auch `src=`, `defer`/`async` danach, `type=module` mit Modul-Lader auf die Spieldateien),
  legt `<canvas>`, `<img>`, `<div>` … als Elemente an, liest Hintergrundfarben aus `<style>` und
  `style=`, `<body onload>`. Native Bindungen `__ak.*` (Flächen, Bilder über stb_image inkl.
  `data:`-URLs, Dateien, Speicher, Ton) und die Klasse `CanvasRenderingContext2D`.
- `prelude.js.inc`: `window`, `document` (getElementById, querySelector, createElement …),
  Events (Keyboard/Mouse/Pointer/Wheel/Gamepad), `requestAnimationFrame`, Timer,
  `performance.now`, `XMLHttpRequest`, `fetch`, `Blob`, `URL`, `FileReader`, `TextEncoder/Decoder`,
  `localStorage` (in `<saves>/webdata/localStorage.json`, höchstens einmal pro Sekunde und beim
  Beenden geschrieben), `navigator.getGamepads()` (Standard-Mapping), `Audio`, `AudioContext`
  (decodeAudioData, BufferSource, Gain). `indexedDB` und `Worker` sind absichtlich `undefined`,
  damit Bibliotheken (localforage) auf localStorage ausweichen.
- Bild: die größte angehängte Canvas, über ihrem CSS-Hintergrund, mit Seitenverhältnis auf den
  Bildschirm skaliert (Ränder in der Body-Farbe). Fenster wie der Hub (PS5: Vollbild über Akenos
  SDL2, Software-Renderer).
- Eingabe: DualSense als Gamepad 0. Spiele, die nur die Tastatur lesen, bekommen vom Pad Tasten,
  bis sie `navigator.getGamepads()` aufrufen (dann keine doppelten Eingaben): Steuerkreuz/linker
  Stick = Pfeile, Kreuz = Enter, Kreis = Escape, Quadrat = Leertaste, Dreieck = Shift, L1/R1 =
  Bild auf/ab, Options = Escape. **Create + Options zusammen beendet** das Spiel (PC: F10 oder
  Fenster schließen); `window.close()` beendet ebenfalls, `location.reload()` lädt neu.
- Offline: XHR/fetch auf andere Origins schlagen fehl (wie ohne Netz), externe `<script src>`
  werden übersprungen und protokolliert; `WebSocket` meldet `error`/`close`.
- Ton startet ohne Benutzergeste (Autoplay); MP3/AAC liefern ein `error`-Event.

## 4. Schon vorhanden: Offline-Spieleserver, Erkennung, Engine-Vertrag

### Offline-Spieleserver (`html5::Server`)

Ein installiertes Spiel (`/data/akeno/library/<id>/game`) wird von Akeno selbst über HTTP auf
`127.0.0.1` ausgeliefert, Port vom System gewählt, mit einem zufälligen 20-Zeichen-Pfadpräfix pro
Start. Kein Internetzugriff nötig. Warum Loopback statt `file://`: Web-Exporte erwarten `fetch()`/XHR
der eigenen Dateien, `application/wasm` für WebAssembly-Streaming, Byte-Bereiche für Audio/Video und
Cross-Origin-Isolation (COOP/COEP) für `SharedArrayBuffer` (Godot 4 mit Threads, Emscripten-Pthreads).

- GET/HEAD, HTTP/1.1 mit Keep-Alive, höchstens 32 Verbindungen, 2 s Empfangs-Timeout.
- Pfade: Prozent-Dekodierung, kein `..`, keine versteckten Namen (`.git`), kein NUL/Backslash;
  Ordner → `index.html`; anderes Präfix → 404.
- `Range: bytes=a-b | a- | -n` → 206 mit `Content-Range`, ungültig → 416; mehrere Bereiche → ganze Datei.
- `.br`/`.gz` (Unity) → `Content-Encoding` und der Typ der inneren Endung.
- Kopfzeilen immer: `Cross-Origin-Opener-Policy: same-origin`, `Cross-Origin-Embedder-Policy:
  require-corp`, `Cross-Origin-Resource-Policy: same-origin`, `Cache-Control: no-cache`,
  `X-Content-Type-Options: nosniff`.

### Spielerkennung (`html5::inspect_game`)

RPG Maker MV/MZ (`js/rpg_core.js` / `js/rmmz_core.js`, auch unter `www/`), sonst `index.html` oben
oder im einzigen Unterordner, sonst die einzige `.html`-Datei. Godot (mit Thread-Erkennung), Unity,
Construct, Phaser aus der Startseite. Passt zu `detect_game()` (RPG Maker MV/MZ → `html5`).

### Engine-Vertrag (`html5::Launch`, `html5::Html5Engine`)

Was jede eingebaute Engine erfüllen muss: Startseite `url` vom Loopback-Server; **nur** diese Origin
(`offline`: alle anderen Anfragen per Content-Rule-Liste abweisen, wie die Adblocker beider Ports es
mit WebKits Content Rule Lists tun); Daten (localStorage, IndexedDB, Cache) nur unter
`<saves>/webdata`; 1920×1080 Vollbild ohne Adressleiste, Tabs, Menüs oder Zeiger; Gamepad API mit
dem DualSense (Standard-Mapping); Audio-Autoplay ohne Benutzergeste; Beenden über `window.close()`
oder das Akeno-Menü, danach zurück in den Hub wie bei den anderen Runtimes.

## 5. Tests

- `make -C native html5-page` (Teil von `make test`, 84 Prüfungen): Farben; Rasterung
  (Kantenglättung, Transformationen, Bögen, even-odd, Clip, Verlauf, drawImage mit
  Quellrechteck, ImageData); HTML-Zerlegung; Umgebung (XHR, fetch, offline-Ablehnung, 404,
  Timer, rAF, Tasten, Gamepad-Events, localStorage über zwei Starts); Ton (WAV-Dekodierung mit
  Umtastung 22,05 → 48 kHz, Mischung, Schleife, Stopp); **MDN Breakout**
  (`native/tests/fixtures/html5/breakout`, CC0, Herkunft in `SOURCE.txt`): Ziegel, Schläger,
  Text, Ballbahn nach 30 Bildern, Schläger per Pad-Taste, weiter bis zum Game-Over (1064 Bilder)
  ohne Skriptfehler.
- `native/tests/html5/play.sh <akeno> <arbeitsordner>`: Breakout durch Akenos echten Spielmodus
  (`--play=breakout`, SDL-Fenster unter Xvfb, Ton-Treiber dummy), ArrowRight in Bild 40-70
  gedrückt, Bildschirmfoto nach 90 Bildern: Ziegel, Text „Score: 0 / Lives: 3“ in Inter, Ball, der
  Schläger ist an den rechten Rand gefahren, grauer Canvas-Hintergrund (#eee aus dem CSS).
- PS5: QuickJS und alle Dateien unter `native/src/play/html5/` mit `ps5/tools/ps5-cc`/`ps5-c++`
  übersetzt; ganzer Titel mit `AKENO_HTML5=1 bash ps5/build.sh` gebaut, gelinkt, signiert,
  `check-module.py` ohne Befund (ZIP 5 597 229 Bytes, Lizenz `licenses/QuickJS-ng-MIT.txt`).
  Nicht auf einer Konsole gestartet.

## 6. Nächste Stufen

1. **Konsolentest** (7.), Bildrate bei 1080p messen. Die Canvas wird pro Bild in Software
   zusammengesetzt und über den SDL-Software-Renderer skaliert.
2. **WebGL 1/2** auf GLES über ps5-opengl: `getContext('webgl')` als Bindung an GLES 3 im
   SDL-GL-/EGL-Fenster, das der OpenGL-Agent bereitstellt (`SDL_GL_*`; auf der PS5 EGL mit
   nativem Fenster 0). Danach Canvas 2D wahlweise auf GL. Voraussetzung für PixiJS, RPG Maker MZ,
   Phaser/Construct im WebGL-Modus. Der Haken ist bereits da: `__ak.webgl` (Prelude ruft es, wenn
   vorhanden).
3. **WebAssembly** ohne JIT: Interpreter wie WAMR (Apache-2.0, „fast interpreter“) oder wasm3 (MIT)
   als `WebAssembly`-Objekt – für Godot-, Unity- und Emscripten-Exporte; Threads/SharedArrayBuffer
   erst danach.
4. **IndexedDB** auf Dateien in `<saves>/webdata/idb/` (Schlüssel/Wert genügt localforage,
   Construct und Unitys `/idbfs`).
5. **WebSockets** nur zu Hosts, die das Spiel selbst verwendet: Liste im Spielprofil, beim
   Einrichten bestätigt, Verbindung über Akenos HTTP-/TLS-Schicht. Bis dahin meldet `WebSocket`
   sofort `error`/`close`.
6. MP3/AAC-Ton, Text/HTML-Overlays (DOM-Text wird nicht gezeichnet), Video.

Bekannte Grenzen von Stufe 1: `strokeText` füllt; Strichenden immer `butt`, Ecken rund;
Schatten und `filter` werden ignoriert; `isPointInPath` ist immer `false`; Text nur in Inter (jede
CSS-Schriftfamilie); Radialverläufe nur konzentrisch genau; `toDataURL` liefert eine leere URL.

## 7. Test auf der Konsole

1. `AKENO_HTML5=1 bash ps5/build.sh`, Titel installieren (etaHEN/elfldr wird **nicht** gebraucht).
2. Breakout als Spiel anlegen: `native/tests/fixtures/html5/breakout` nach
   `/data/akeno/library/breakout/game` kopieren und als HTML5-Spiel importieren (oder ein
   `profile.json` wie in `tests/html5/play.sh` mit `"runtime": "html5"`).
3. Starten: Bild füllt die Höhe, graue Spielfläche auf weißem Rand, Ball bewegt sich, Steuerkreuz
   bewegt den Schläger, kein Zeiger, keine Browser-Elemente.
4. Create + Options zusammen → zurück im Hub. Akeno-Log: `[html5] Seite index.html …`,
   `[html5] beendet nach N Bildern`; Fehler als `[html5] Fehler: …`.
5. Bildrate: der Ball läuft 2 px pro Bild; sichtbar langsamer heißt unter 60 Bilder/s – N Bilder
   und Spieldauer aus dem Log notieren.
6. Ein Spiel mit `localStorage`-Spielstand zweimal starten: Stand bleibt
   (`<saves>/webdata/localStorage.json`).
7. Ein Spiel mit `.ogg`-Ton: Ton ohne Tastendruck.
