# HTML5-Runtime (Web-Spiele offline im Vollbild, ohne Browser-Oberfläche)

Stand: 29.11.2026. Stufen: **kompiliert**, **Host getestet**, **PS5 ungetestet**.

| Teil | Stand |
| --- | --- |
| Lokaler Spieleserver `native/src/runtime/html5.{hpp,cpp}` (Loopback-HTTP, Range, MIME, COOP/COEP, vorkomprimierte Dateien) | kompiliert (Host + PS5), Host getestet (`make test`, 64 Prüfungen mit echten HTTP-Anfragen) |
| Spielerkennung (`inspect_game`: RPG Maker MV/MZ, Godot, Unity, Construct, Phaser, HTML5) | kompiliert, Host getestet |
| Engine-Vertrag (`html5::Launch`, `html5::Html5Engine`) | kompiliert; **keine Engine eingebaut** |
| Runtime-Status `html5` | bleibt **Geplant** |

## 1. Befund: wie die beiden PS5-WebKit-Ports gebaut sind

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

## 2. Umsetzung in Akeno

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

## 3. Blocker und Aufwand

1. **WPE WebKit für Akeno bauen** (Parallax' `port/deps/build.sh` und `port/webkit/build.sh` als
   Vorlage, GPL-3.0/LGPL): Abhängigkeiten (GLib, libsoup, Cairo/Skia, ICU 76, GStreamer …), WebKit am
   Stand 15486a0178 mit Parallax' Patches, libc++ 19, ps5-opengl oder RADV/ANGLE. Rechenzeit und
   Speicher übersteigen diese Umgebung (4 geteilte CPUs) bei weitem. Aufwand: 1-2 Wochen für einen
   lauffähigen Kiosk-UIProcess in Akeno, plus Konsolentests.
2. **Kiosk-Shell in Akenos Spielmodus:** UIProcess ohne Browser-UI (Parallax' `ps5browser.c` ohne
   Tabs/Menüs, `wpe-ps5`-Backend übernehmen), Gamepad-Modus als Standard, Content-Rule-Liste „nur
   127.0.0.1:<port>“. 3-5 Tage.
3. **Hilfsprozesse:** Child-ELF des eigenen Builds im Akeno-Titel mitliefern und über elfldr
   (127.0.0.1:9021) starten; der Titel muss sich wie Parallax entsperren (etaHEN). Ohne elfldr kein
   Start – das ist auf etaHEN-Konsolen Standard.
4. Danach: Bibliotheks-Installer für HTML5-Spiele (itch.io-Web-Builds) – der Installer legt Spiele
   schon unter `library/<id>/game` ab.

Ein Host-Test mit einer echten Engine (z. B. WPE oder WebKitGTK des Systems) wurde nicht gebaut:
die Pakete sind hier nicht installiert, und ein Test des PC-Browsers sagt nichts über die PS5-Engine.

## 4. Test auf der Konsole (sobald 1-3 erledigt sind)

1. Akeno mit eingebauter Engine bauen, Child-ELF im Titel; etaHEN mit elfldr aktiv.
2. Ein HTML5-Spiel (z. B. ein RPG-Maker-MV-Projekt oder ein itch.io-Web-Build) in die Bibliothek legen.
3. Starten: Bild im Vollbild ohne Browser-Elemente, DualSense im Spiel (Gamepad API), Ton ohne
   Klick, Spielstand nach Neustart noch da (`<saves>/webdata`).
4. Netzwerk trennen: das Spiel startet trotzdem (nur Loopback). Akeno-Protokoll: `[html5] serving …`.
