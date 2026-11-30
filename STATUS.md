# Entwicklungsstand

Stand 29. November 2026, Version `01.006.005` (Title-ID `PPSA90410`). Die Abdeckung des
Master-Prompts Punkt für Punkt: [docs/MASTER_PROMPT_COVERAGE.md](docs/MASTER_PROMPT_COVERAGE.md).

Legende: ✅ erreicht · ⬜ offen · — nicht zutreffend

**Architektur seit `01.004.000`:** Spiele laufen in Akeno selbst. Akeno startet seinen eigenen Titel
im Spielmodus neu, eine eingebaute Runtime spielt das Spiel. Weiterleitungen an andere Apps
(Browser, MihawkOS, Emulator-Apps) gibt es nicht mehr ([docs/RUNTIMES.md](docs/RUNTIMES.md)).

**Konsolentest `01.006.005` (Nutzer, 30. November 2026):**

- **RPG-Maker-2000/2003-Spiele laufen auf der PS5** (erste auf der Konsole spielbare Runtime).
- **OpenGL-Test bestanden:** Mesa 26.2.0, „4.6 (Compatibility Profile)“, PS5 AGC, 300 Bilder in 5,07 s,
  Pixel korrekt (über EGL direkt; der SDL-Weg lehnte den Kontext ab: „G19 SDL requires one unshared OpenGL
  context with default flags“).
- Hub startet mit allen Runtimes (Wine, Linux, HTML5, Java, GL, mkxp-z, Ren'Py 7).
- Doki Doki Literature Club (Ren'Py 7) stürzt beim Start ab; letzte Zeile „Ren'Py 7 starting“, davor
  `chdir … failed`. `/data access: no enabler answered` – etaHEN beantwortet die Freigabe nicht.
- Windows-Spiele und HTML5 weiter ohne Erfolg; Hauptmenü-Kacheln erscheinen nicht.

**Konsolentest `01.006.002` (Nutzer, 29. November 2026):**

- **Windows-Runtime auf der Konsole eingerichtet:** Komponente geladen, der Präfix entstand im Hub ohne PC
  (`prefix ready: 1555 modules, 548 registered, 20 manifests, 16092 keys, 379833974 bytes, 0 notes`).
- **Sonic Robo Blast 2 über die GitHub-Route heruntergeladen und installiert** („SDL (Windows) · startet in
  Akeno“).
- **Spielmodus hat weniger Rechte als der Hub:** `lstat` auf `/data` → EPERM (Wine wich auf einen
  Notfall-Präfix aus und blieb hängen); RPG-Maker-Spiele starten jetzt, der Titel stürzt danach ab.
  `01.006.003` fordert im Spielmodus die volle Freigabe bei etaHEN an, sobald `lstat` scheitert.
- Ren'Py-6/7-Spiele (z. B. Doki Doki Literature Club) werden erkannt und abgelehnt: Akeno hat nur Ren'Py 8.

**Konsolentest `01.006.001` (Nutzer, 29. November 2026):**

- Der **KOMPLETT-Build mit Windows-Runtime** (eboot oberhalb von 4 GiB) **startet auf der PS5**, alle
  Kataloge laden. Damit ist das größte Risiko der Windows-Runtime ausgeräumt.
- RPG-Maker-Spiele bleiben schwarz. Das neue Protokoll zeigt die Ursache:
  `[easyrpg] Fehler: Invalid --project-path /data/akeno/library/<id>/game`, danach 0 Bilder. EasyRPG
  prüft Ordner mit `access()`, das für einen PS5-Titel unter `/data` scheitert; danach wartet der Player
  auf eine Taste von stdin, die es auf der Konsole nicht gibt. Außerdem darf ein Prozess nach
  `sceSystemServiceLoadExec` `/data` womöglich nicht auflisten (Erkenntnis aus Dulcamara).
  Behoben in `01.006.002` (siehe CHANGELOG), auf der Konsole noch nicht bestätigt.

**Konsolentest `01.006.000`, Testbuild mit Linux, HTML5, OpenGL und Java (Nutzer, 29. November 2026):**

- Der Hub **startet** mit allen vier optionalen Runtimes im eboot; alle sieben Kataloge laden
  (RecompStore jetzt 237 Einträge).
- **itch.io-Anmeldung per Smartphone funktioniert** auf der Konsole (Kopplungsseite im Titel).
- **itch.io-Download und -Installation funktionieren:** zwei RPG-Maker-2003-Spiele („CONFINIUM“,
  „Mario and Luigi and The Pure Crystals“) liegen mit Cover in der Bibliothek, Engine erkannt.
- **Spielmodus startet:** Akeno startet sich mit `--play=<id>` neu (`sceSystemServiceLoadExec`), die
  EasyRPG-Runtime übernimmt (`RTP: nicht nötig`).
- **Fehler: schwarzes Bild**, die Konsole friert nicht ein. Ursache gefunden: im Spielmodus hat Akeno
  den Startbildschirm des Systems nie ausgeblendet (nur der Hub tat das nach seinem ersten Bild).
  Behoben in `01.006.001`, auf der Konsole noch nicht bestätigt.
- **Absturzschutz funktioniert:** nach zwei abgebrochenen Starts schaltete Akeno EasyRPG selbst ab
  und meldete es; `01.006.001` schaltet es nach dem Update wieder ein.

**Konsolentest `01.005.000` (Nutzer, 29. November 2026):** Der Ausweichbuild **ohne Windows-Runtime**
(`AKENO_WINE=0`) **startet auf der PS5**; alle sieben Kataloge laden über HTTPS (Akeno 38, ProsperoStore
251, GOG 48, Game Jolt 36, Epic 2, itch.io 134, RecompStore 162 Einträge; `akeno.log` des Nutzers).
Diagnose → „Netzwerk testen“ lief auf der Konsole: ProsperoStore, GitHub-API, Akeno-Katalog, RecompStore,
itch.io, Game Jolt, GOG und Epic antworten mit HTTP 200 (`akeno.prev.log`). Installiert und gespielt wurde noch nichts. Offen: ob der Standard-Build mit Windows-Runtime (eboot
oberhalb von 4 GiB) startet.

**Konsolentests (Nutzer, 27. November 2026):**

1. `01.002.000` (erster Build) endete mit **CE-107750-0**: Der gepinnte Modul-Konverter legte das
   RELRO-Segment falsch. Behoben mit dem korrigierten Konverter aus ProsperoStore `0e1f031`;
   `ps5/tools/check-module.py` weist solche Module beim Build ab.
2. Der korrigierte Build **startete auf der PS5**: Oberfläche, Kataloge und Download-Warteschlange
   erschienen (Foto des Nutzers). **Jede Installation scheiterte** mit `sceHttp 0x80431073` (Antwort-Header
   zu groß – GitHub-Weiterleitungen tragen lange Header). Behoben in `01.003.000`, auf der Konsole noch
   nicht bestätigt.

## Stufen der Runtimes in `01.006.000`

Spalten: **Impl.** implementiert · **Linux** unter Linux getestet (echte Dateien über `akeno --play`) ·
**PS5-Build** für PS5 kompiliert, gelinkt und signiert · **Gestartet** auf PS5 gestartet · **Gameplay**
auf PS5 verifiziert · **MP** Mehrspieler verifiziert. ✅ belegt · ⬜ offen · — nicht zutreffend.
Ein Linux-Test ist kein PS5-Nachweis. Der Schalter nennt, wie die Runtime in den PS5-Build kommt;
jede Runtime lässt sich zusätzlich unter Runtimes abschalten und startet nur im Spielmodus ihres Spiels.

| Runtime | Schalter (Standard) | Impl. | Linux | PS5-Build | Gestartet | Gameplay | MP | Fehlt bis spielbar |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Hub, Kataloge, Diagnose-Netzwerktest | immer | ✅ | ✅ | ✅ | ✅ (Build ohne Wine, 29.11.) | — | — | Downloads/Installation auf der Konsole |
| RPG Maker 2000/2003 (EasyRPG 0.8.1.1, OGG/MP3, CJK, RTP, DualSense, Spielstände) | an | ✅ | ✅ | ✅ | ⬜ | ⬜ | — | Konsolentest |
| Windows x86/x64 (Wine aus Prospero Win v0.3.0; Präfix legt Akeno selbst an; NSIS/MSI; `wine.json`) | `AKENO_WINE` an | ✅ | ✅ (Präfix aus echter Release, 1555 Module) | ✅ | ⬜ | ⬜ | ⬜ | Konsolentest (eboot > 4 GiB); DXVK für Unity/D3D11 (u. a. PRO) |
| Linux-ELF (Loader/ABI aus PokeMMO Prospero, virtuelles SDL2) | `AKENO_LINUX` aus | ✅ | ✅ | ✅ | ⬜ | ⬜ | — | Konsolentest; OpenGL für GL-Spiele |
| PokeMMO (offizieller Client mit Zustimmung, eigene ROMs, Kachel) | mit Linux | ✅ | ✅ (22 Prüfungen) | ✅ | ⬜ | ⬜ | ⬜ | OpenGL-Anbindung des Clients |
| OpenGL (ps5-opengl v1.0.2 / Mesa 26.2, SDL-Treiber „ps5gl“) + gemeinsame Host-Schicht | `AKENO_GL` aus | ✅ | ✅ (`--gl-test`) | ✅ | ⬜ | — | — | Konsolentest Diagnose → OpenGL-Test |
| HTML5 (QuickJS-ng ohne JIT, eigenes Canvas 2D/DOM/Gamepad/localStorage auf SDL) | `AKENO_HTML5` aus | ✅ | ✅ (MDN Breakout) | ✅ | ⬜ | ⬜ | — | WebGL, WebAssembly, WebSockets |
| Java (HotSpot + JDK-Natives des OpenJDK-25-Ports im eboot) | `AKENO_JAVA` aus | ✅ | ✅ (Host-JVM 15/15; Mindustry, Shattered Pixel Dungeon starten) | ✅ | ⬜ | ⬜ | — | Konsolentest; LWJGL/Arc-Natives; Klassenbibliothek aus denselben Quellen |
| RPG Maker XP/VX/Ace (mkxp-z 2.4.2, Ruby 3.1) | `AKENO_MKXPZ=1` (aus; braucht `AKENO_GL=1`) | ✅ | ✅ (Testspiel) | ✅ (mit `AKENO_GL=1`) | ⬜ | ⬜ | — | Konsolentest: OpenGL-Test, dann Testspiel, dann Infinite Fusion ([mkxp-z.md](docs/runtimes/mkxp-z.md)) |
| LÖVE 11.5 (LuaJIT ohne JIT) | — | ✅ | ✅ (Ordner, `.love`, fused `.exe`) | ⬜ (LuaJIT für PS5 gebaut) | ⬜ | ⬜ | — | LÖVE und Abhängigkeiten für PS5 |
| Ren'Py 8.5 (CPython 3.12) | — | ✅ | ✅ („The Question“, automatischer Testlauf) | ⬜ (CPython-Kern für PS5 gebaut) | ⬜ | ⬜ | — | Stdlib-, Ren'Py-Module, FFmpeg für PS5 |
| Godot 3/4, .NET/Mono, Unity | — | Erkennung | ✅ (Erkennung mit Version) | ⬜ | ⬜ | ⬜ | — | Godot-Plattformschicht; Mono; Unity über Windows (DXVK)/Linux |

**Store und Plattform in `01.006.000`** (alle: implementiert, unter Linux getestet, für PS5 kompiliert,
auf der PS5 nicht gestartet): itch.io-Gesamtkatalog über alle Feeds (itch.io beendet jeden Feed nach
200 Seiten/7 200 Spielen), Preise mit Währung, `.tar.gz`-Installation, Altersbestätigung; Runtime-Schalter
und Absturzschutz; automatische Hauptmenü-Kacheln mit Cover und Entfernen beim Deinstallieren;
begrenzter Cover-Cache; RecompStore-Importprofile (237 Einträge, 58 mit ROM-Import).

## Native PS5-App (`native/`, `ps5/`)

| Komponente | Implementiert | Kompiliert | Gelinkt | Paketiert | Auf PS5 gestartet | Spielbar / benutzbar | Online-MP verifiziert |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Titelordner `PPSA90410` mit `eboot.bin` (FSELF, signiert, Integrität gültig), `sce_module/libc.prx`, `sce_sys/` | ✅ | ✅ | ✅ | ✅ | ✅ (Nutzer, `01.002.000`) | ✅ | — |
| Installations-ZIP `PPSA90410.zip` (Titelordner oben, wie ProsperoStore/ShadowMountPlus) | ✅ | — | — | ✅ | ✅ | ✅ | — |
| Oberfläche (SDL2, 1920×1080, DualSense/Tastatur) | ✅ | ✅ | ✅ | ✅ | ✅ | Host ✅ / PS5: Anzeige ✅, Bedienung laut Nutzer ✅, Bildrate ungemessen | — |
| HTTPS über `sceHttp` (Konsole) / libcurl (Host) | ✅ | ✅ | ✅ | ✅ | ✅ | Host ✅ / PS5: Kataloge ✅, Downloads ⬜ (0x80431073 in `01.002.000`, Korrektur ungetestet) | — |
| ProsperoStore (signierter Index, Ed25519, Rollback-Schutz) | ✅ | ✅ | ✅ | ✅ | ⬜ | Host live ✅ | — |
| RecompStore (GitHub-Asset mit Digest) | ✅ | ✅ | ✅ | ✅ | ⬜ | Host live: Katalog ✅, Auflösung ⬜ (GitHub-API in der Cloud gesperrt) | — |
| itch.io, Game Jolt, GOG, Epic (Entdecken) | ✅ | ✅ | ✅ | ✅ | ⬜ | Host live ✅ | — |
| Download-Manager + Installer (SHA-256, ZIP-Prüfung, atomarer Tausch, Wiederaufnahme, 3 Versuche) | ✅ | ✅ | ✅ | ✅ | ⬜ | Host live ✅ (DriftCheck, GyroAim real installiert) | — |
| Updates, „Alle aktualisieren", automatische Updates | ✅ | ✅ | ✅ | ✅ | ⬜ | Host-Tests ✅ | — |
| Deinstallation, Lauf-Schutz (`/mnt/sandbox`) | ✅ | ✅ | ✅ | ✅ | ⬜ | Host-Tests ✅ | — |
| Titel starten (Payload über ELF-Loader 9021) | ✅ | ✅ | ✅ | ✅ | ⬜ | ⬜ | — |
| Hauptmenü-Verknüpfungen (Kachel-Titel `PPSA905xx`) | ✅ | ✅ | ✅ | ✅ | ⬜ | Host-Test (Ordner, `param.json`, Icon, `forward.txt`, Payload-Slot) ✅ / PS5 ⬜ | — |
| Engine-Erkennung (Engine, Runtime, spielbar ja/nein) | ✅ | ✅ | ✅ | ✅ | ⬜ | Host-Tests ✅ | — |
| **Spielmodus** (Neustart mit `--play=<id>`, Rückkehr mit `--return=<id>`) | ✅ | ✅ | ✅ | ✅ | ⬜ | Host ✅ (`execv`) / PS5 ⬜ (`sceSystemServiceLoadExec`, wie Prospero Win) | — |
| **Eingebaute RPG-Maker-2000/2003-Runtime** (EasyRPG Player 0.8.1.1 im `eboot.bin`) | ✅ | ✅ | ✅ | ✅ | ⬜ | Host: EasyRPG-TestGame läuft im Spielmodus ✅ / PS5 ⬜ | — |
| Akeno-Bibliothek: Download, Engine-Erkennung, Startprofil, Deinstallation | ✅ | ✅ | ✅ | ✅ | ⬜ | Host-Tests (Fake-Download) ✅ | — |
| itch.io-Downloads über die offizielle API mit eigenem Schlüssel | ✅ | ✅ | ✅ | ✅ | ⬜ | Parser-Tests ✅ / mit echtem Schlüssel ⬜ | — |
| Hauptmenü-Kachel pro Spiel (startet `PPSA90410 --play=<id>`) | ✅ | ✅ | ✅ | ✅ | ⬜ | ⬜ | — |
| Akeno-Katalog (38 kuratierte Spiele, mitgeliefert + neuere Revision aus dem Repository) | ✅ | ✅ | ✅ | ✅ | ⬜ | Host live ✅ | — |
| Kompatibilitätsdatenbank (eigene Testberichte, Nachfrage nach dem Spielen, Export/Import) | ✅ | ✅ | ✅ | ✅ | ⬜ | Host-Tests ✅ | — |
| Diagnose-Tab (System, Speicher, Runtimes, letzter Start, Stores, Netzwerktest, Protokoll, Bericht) | ✅ | ✅ | ✅ | ✅ | ⬜ | Host ✅ | — |

## Spiele und Runtimes

| Was | In Akeno spielbar | Auf der PS5 belegt |
| --- | --- | --- |
| Native PS5-Titel aus ProsperoStore/RecompStore (z. B. PokeMMO Prospero, ProsperoCraft, SuperTuxKart) | ✅ (installieren, starten) | Upstream-Projekte belegen ihre Titel; Start aus Akeno ⬜ |
| RPG Maker 2000/2003 (itch.io, eigene Ordner) | ✅ eingebaute Runtime | ⬜ |
| Windows, Linux, Java, HTML5, Godot, Unity, Ren'Py, .NET, ROMs | ⬜ geplant, als „Nicht kompatibel" markiert | — |

## Host-Entwicklungs-Hub (Python, `core/`, `stores/`, `apps/ps5-hub/web`)

Weiterhin lauffähig: lokaler Web-Hub mit HTML5-Player, Signal Drift, geprüften ZIP-Installationen und
Kompatibilitätsdatenbank. 52 Tests grün; ProsperoStore jetzt mit vollständigem signiertem Index.

## Leistung des Software-Renderers

Die PS5-SDL hat nur den Software-Renderer. Gemessen mit demselben Renderpfad auf dem Linux-Host
(`SDL_RENDER_DRIVER=software`, geteilter Cloud-Xeon 2,3 GHz, 1920×1080): nach der Optimierung
(vorgebackener Hintergrund und Effekte, gecachte Textzeilen, deckende Flächen ohne Blending,
pixelgenaue Ecken) 16 ms pro Frame in allen Tabs, 20–23 ms auf textlastigen Detailseiten; vorher
26–56 ms. Das ist ein Anhaltspunkt, **keine Messung auf der PS5**.

## Tests

| Suite | Ergebnis |
| --- | --- |
| `make -C native test` (C++-Kern, inkl. RFC-8032-Vektoren, echtem signiertem Katalog, Installer-Ende-zu-Ende mit Fake-Transport, Wiederaufnahme, Bibliotheks-Installation, Erkennung, itch.io-API, Spielmodus-Argumente, Kompatibilitätsberichte) | 513 Prüfungen, 0 Fehler |
| Spielmodus auf dem Host (`akeno --play=testgame-2000`, EasyRPG-TestGame 2000, Xvfb) | Titel- und Sprachwahl-Bildschirm gerendert, Ende mit Code 0 |
| `make -C native probe` (live, alle Stores) | 7/7 Kataloge, 517 Einträge nach dem Zusammenführen |
| Live-Installation auf dem Host (`akeno-probe install:PPSA98766 install:PPSA99510`) | beide installiert, Bibliothek erkennt sie |
| `python3 -m unittest discover -s tests` | 52 Tests, 3 Live-Tests übersprungen |
| Live: `AKENO_LIVE_STORES=prosperostore,itch` | grün |
| `bash ps5/build.sh` | `eboot.bin` (mit EasyRPG, 8,9 MB) und `libc.prx` „integrity: valid", Modulprüfung bestanden |

Nächster Schritt ist der Konsolentest von `01.004.000` nach [INSTALLATION.md](INSTALLATION.md#erster-test-auf-der-ps5).
Bei Problemen hilft der Diagnosebericht (Tab „Diagnose" → „Bericht speichern" → `/data/akeno/diagnose.txt`).
