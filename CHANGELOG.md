# Änderungen

## 01.006.007 – Größerer Akeno-Katalog

- **Katalog von 38 auf 108 Einträge**, 75 davon mit echtem Download: 35 RPG-Maker-2000/2003-Fangames, 20 RPG-Maker-XP/VX/Ace- und Pokémon-Essentials-Spiele, 11 Ren'Py-Visual-Novels (über das itch.io-Konto), Pokémon Infinite Fusion, Mindustry, Shattered Pixel Dungeon, Unciv, SRB2, Luanti, OpenRA, Cataclysm: DDA und Teeworlds. Alle Quellen sind die Seiten der Entwickler; keine Spiegel, keine ROMs.
- **Neue Installationswege:** itch.io-Seiten aus dem Katalog laufen über die offizielle itch.io-API mit dem eigenen Konto; GitHub-Quellarchive werden an einen Commit gebunden und geprüft; einzelne `.jar`-Dateien bleiben unverändert.
- **Titelbilder:** 97 Bildadressen geprüft; 11 Einträge ohne erreichbares offizielles Bild sind begründet markiert.
- Reborn, Rejuvenation, Insurgence und Xenoverse bleiben ohne Direktdownload, weil die Entwickler nur auf eigenen Seiten ohne prüfbare Datei anbieten.
- Kein Eintrag ist auf der PS5 gestartet worden.

## 01.006.006 – Rechte im Spielmodus ohne etaHEN-Befehlsserver

- **Lapy-Hilfsprogramm:** antwortet etaHEN nicht, schickt Akeno den Lapy-JB-Daemon (MIT, aus Quellen
  gebaut) über den ELF-Loader (127.0.0.1:9021) und lässt nur den eigenen laufenden Prozess freigeben –
  wie Dulcamara. Ergebnis in `[akeno] /data access:`.
- **Ren'Py 7:** absolute Pfade statt `chdir`, GL-Anfrage nach dem, was ps5-opengl annimmt, Ren'Pys
  `log.txt`/`traceback.txt` in `akeno.log`, bei Fehlern zurück in den Hub.
- **Wine:** erkennt fehlende Rechte und meldet sie sofort statt 20 s schwarz zu bleiben.
- **OpenGL über SDL:** die Host-Schicht fordert genau den Kontext an, den ps5-opengl annimmt.
- **Store:** Einträge ohne Download heißen „Ohne Download“, reine Browserspiele „Nur online im Browser“.

## 01.006.005 – Ren'Py 7 und RPG Maker XP/VX/Ace im Testbuild

Beides für die PS5 kompiliert und gelinkt, auf der Konsole noch nicht gestartet:

- **Ren'Py 7.8.7** (Python 2.7) für Ren'Py-6.99- und 7.x-Spiele wie Doki Doki Literature Club, nach dem
  Bau-Rezept von Dulcamara (GPL-3.0); Akeno wählt Ren'Py 7 oder 8 je nach Spiel (`AKENO_RENPY=1`, braucht `AKENO_GL=1`).
- **mkxp-z 2.4.2 mit Ruby 3.1** für RPG Maker XP/VX/VX Ace, also auch Pokémon-Essentials-Spiele wie
  Infinite Fusion, mit dem RGSS-Kompatibilitätsskript von tsukuru-player (`AKENO_MKXPZ=1`, braucht `AKENO_GL=1`).
- Beide laufen über OpenGL (ps5-opengl); vorher Diagnose → OpenGL-Test ausführen.

## 01.006.004 – Fehlersuche im Spielmodus

- **EasyRPG-Absturz (wahrscheinliche Ursache):** Die RTP-Suche las `getenv("HOME")`, das ein PS5-Titel
  nicht hat (Nullzeiger). Eigener PS5-Zweig im Player (`player-ps5-platform.patch`), `HOME` zeigt im
  Spielmodus auf den Spielstandordner; `stat()` statt `lstat()`; kein Warten auf stdin.
- **Ganzer Titel:** verweigerte `lstat()`/`access()` antworten über `stat()` (`ps5/runtime/sandbox.c`).
- **Sicherer Start:** stürzt ein RPG-Maker-Spiel in der ersten Minute ab, startet es beim nächsten Mal
  einmal ohne Ton; `library/<id>/config/akeno-ohne-ton.txt` erzwingt das dauerhaft.
- **Protokoll:** jede Startstufe von EasyRPG und Wine steht in `akeno.log` (`stage:`-Zeilen).
- HTML5, Linux und Java hängen bzw. stürzen bei Ton- oder JVM-Fehlern nicht mehr ab.

## 01.006.003 – Volle Rechte im Spielmodus

- Der Spielmodus prüft jetzt `lstat()` auf `/data` (nicht nur das Auflisten) und fordert sonst bei etaHEN
  bzw. LegacyJB/OnionHEN die volle Freigabe an; Protokollzeile `[akeno] /data access:`.
- Das Protokoll der letzten Spielsitzung bleibt in `/data/akeno/launch/last-play.log` erhalten.
- Die ersten 200 Zeilen von Wine stehen als `[wine-out]` in `akeno.log`.

## 01.006.002 – RPG-Maker-Start auf der PS5, Windows-Spiele installierbar

Nach dem Konsolentest von `01.006.001` (Protokoll: „Invalid --project-path“):

- **EasyRPG findet den Spielordner:** `Exists()` prüft auf der PS5 mit `stat()` statt `access()`
  (`player-ps5-exists.patch`).
- **/data-Freigabe im Spielmodus:** Akeno fragt als Erstes in `main()` den Homebrew-Enabler (etaHEN über
  127.0.0.1:9028, LegacyJB/OnionHEN über die Anfragedatei), ob der Prozess `/data` auflisten darf –
  angepasst aus Dulcamara (GPL-3.0-or-later). Das Ergebnis steht als `[akeno] /data listing:` im Protokoll.
- **Kein Hängen bei Player-Fehlern:** Meldet EasyRPG einen Fehler, kehrt Akeno in den Hub zurück und
  zeigt den Grund, statt auf eine Taste von stdin zu warten.
- **Windows-Spiele installierbar:** itch.io-Windows-Spiele und Sonic Robo Blast 2 (offizielle
  GitHub-Veröffentlichung, auf der Konsole aufgelöst und mit GitHubs SHA-256 geprüft) lassen sich in
  Builds mit Windows-Runtime herunterladen. Experimentell; Direct3D-11/Vulkan-Spiele laufen noch nicht.
- **HTML5-Spiele von itch.io installierbar** in Builds mit HTML5-Runtime (Canvas 2D).

## 01.006.001 – Schwarzes Bild im Spielmodus behoben

Nach dem ersten Konsolentest von `01.006.000` (RPG-Maker-Spiele zeigten nur Schwarz):

- **Startbildschirm:** Im Spielmodus blendet Akeno den Startbildschirm des Systems jetzt sofort aus.
  Vorher lief das Spiel darunter, weil nur der Hub ihn nach seinem ersten Bild ausblendete. Betrifft
  alle Runtimes und den OpenGL-Test.
- **Protokoll:** jede Zeile wird sofort geschrieben (vorher gingen beim Beenden mit der PS-Taste die
  letzten Zeilen verloren). EasyRPG-Meldungen stehen jetzt mit `[easyrpg]` in `akeno.log`, und
  `[play] heartbeat`-Zeilen nennen nach 2–60 s, wie viele Bilder ein Spiel gezeigt hat und wie hell sie sind.
- **EasyRPG:** pausiert auf der Konsole nicht mehr bei „Fokus verloren“ (`PauseWhenFocusLost=0`).
- **Absturzschutz:** nach einem Update schaltet Akeno Runtimes wieder ein, die es nach Abstürzen
  selbst abgeschaltet hatte, und sagt es beim Start.
- **Store:** Katalogeinträge zeigen jetzt, ob die nötige Runtime in genau diesem Build enthalten,
  ausgeschaltet oder nicht enthalten ist; die Rubriken „Windows“ und „HTML5“ tragen „(Runtime fehlt)“
  nur noch, wenn das stimmt. Ist die Runtime enthalten, erscheint das Spiel als „Experimentell“.

## 01.006.000 – Universal Runtime Completion

Alles unten ist implementiert, unter Linux getestet und für die PS5 kompiliert; **auf der PS5 gestartet
ist davon nichts.** Neue Runtimes sind einzeln abschaltbar (Build-Schalter und Runtimes-Menü) und
starten nur im Spielmodus ihres Spiels.

- **Windows ohne PC:** Akeno legt den Wine-Präfix selbst an (Wines `wine.inf`, Registrierung, COM,
  Manifeste – ohne wineboot und ohne Microsoft-Dateien), direkt nach dem einmaligen Laden der Runtime.
  Rückfall nach `/download0` bei fehlenden Rechten unter `/data`. `wine.json` je Spiel, Wine Mono/Gecko
  mit Wines Prüfsummen, NSIS- und MSI-Installer still, itch.io-`.exe`-Uploads installierbar.
- **itch.io:** „Gesamtkatalog" über alle Feeds, Genres und 672 Tags (jeder itch-Feed endet nach 200
  Seiten), Preise mit Währung und Rabatt, `.tar`/`.tar.gz`, Altersbestätigung für 18+-Inhalte, gemessene
  Limits in `docs/stores/itch.md`.
- **Stabilität:** Runtime-Schalter, automatisches Abschalten nach zwei frühen Abstürzen, Diagnose je
  Runtime; Kachel-Start bei laufendem Akeno zählt nicht als Absturz.
- **Hauptmenü:** optional automatische Kachel nach jeder Installation mit dem Cover als Symbol; beim
  Deinstallieren verschwindet die Kachel (Loader-Payload wie ProsperoStore).
- **Cover:** begrenzter Cache (256 MiB, LRU, ETag, offline nutzbar, Platzhalter bei Fehlern).
- **Recompilation:** RecompStore vollständig gelesen (SM64, Ship of Harkinian, 2 Ship 2 Harkinian,
  Perfect Dark, GoldenEye …), eigene ROMs per Prüfsumme erkannt und an die richtige Stelle kopiert.
- **Linux/PokeMMO** (`AKENO_LINUX=1`): rund 230 weitere glibc-Funktionen, virtuelles SDL2, PokeMMO-Menü
  mit Zustimmung vor dem Download, eigene ROMs; Fehler beim Entpacken des Clients behoben. Korrektur:
  `01.005.000` enthielt die Linux-Runtime entgegen STATUS.md nicht.
- **OpenGL** (`AKENO_GL=1`): gemeinsame Host-Schicht für Fenster, Ton, DualSense, Spielstände und
  Rückkehr; SDL-Treiber „ps5gl“; OpenGL-Test über SDL.
- **HTML5** (`AKENO_HTML5=1`): eigene Spiel-Runtime ohne Browser (QuickJS-ng, Canvas 2D, DOM,
  Gamepad, localStorage, WAV/OGG).
- **Java** (`AKENO_JAVA=1`): HotSpot und JDK-Natives des OpenJDK-25-Ports für die PS5 gebaut und gelinkt.
- **Weitere Engines (Host):** LÖVE 11.5 und Ren'Py 8.5 laufen unter Linux im Spielmodus; LuaJIT,
  CPython und Ruby sind für die PS5 kompiliert. Erkennung mit Version für LÖVE, Ren'Py, Godot, .NET.
- **Protokoll:** die erste Zeile nennt Version und ob die Windows-Runtime enthalten ist.

## 01.005.000 – Universal-Runtime-Update

Alle Teile sind kompiliert und unter Linux getestet; **nichts davon ist auf der PS5 bestätigt.**

- **Windows-Runtime:** Wine aus Prospero Win v0.3.0 läuft im Akeno-Titel selbst (kein MihawkOS, keine
  fremde Oberfläche). Die rund 171 MB große Komponente wird beim ersten Windows-Spiel einmalig aus dem
  signierten ProsperoStore-Eintrag geladen (SHA-256 geprüft) und von allen Spielen geteilt. Windows-Spiele
  lassen sich importieren; Akeno wählt das Hauptprogramm (Unity, GameMaker, …) selbst.
- **Linux-Runtime:** ELF-Loader und Linux-ABI aus PokeMMO Prospero; Akeno prüft Format und benötigte
  Bibliotheken vor Installation und Start. PokeMMO-Modul: offizieller Client, Prüfung der eigenen ROMs.
- **itch.io-Store:** kompletter Store im Store-Tab – Beliebt, Neu, Top, Kostenlos, Bezahlt, Angebote,
  Genres, Dating-Sims, Visual Novels, Fan-Projekte, „Meine Spiele", 18+ nur mit Jugendschutz-Einstellung;
  Filter nach Plattform, Engine, Preis und Akeno-Kompatibilität; Seiten werden beim Blättern nachgeladen,
  Antworten zwischengespeichert, Limits (HTTP 429) mit Wartezeit beachtet. Kaufprüfung über die eigenen
  Schlüssel. Kopplung per Handy (QR-Code + PIN im Heimnetz) ohne manuell erzeugten API-Schlüssel.
- **RPG Maker 2000/2003:** OGG- und MP3-Musik mit Resampler, japanische/koreanische/chinesische und
  weitere Codepages, RTP-Erkennung (`/data/akeno/rtp/2000`, `/2003`), DualSense-Belegung,
  Spielstände sichern/löschen, ganzzahlige Skalierung.
- **Hauptmenü-Kacheln:** läuft Akeno bereits, beendet der Start-Payload es zuerst und übergibt die
  Spiel-ID zusätzlich über `/data/akeno/launch/next.txt`.
- **Eigene ROMs/ISOs:** Akeno liest Header (N64, GBA, NDS, GameCube/Wii, PS1/PS2-Seriennummer) und
  schlägt passende native Ports oder Recompilations vor.
- **Grundlagen, noch nicht im Standard-Build:** OpenGL (ps5-opengl, `AKENO_GL=1`), mkxp-z für RPG Maker
  XP/VX/Ace (Host), Java-JVM im Akeno-Prozess (Host), HTML5-Offline-Spielserver (Host).

## 01.004.000 – Architekturkorrektur: Spiele laufen in Akeno selbst

- **Keine Weiterleitungen mehr:** Spielen über Parallax Browser, ProsperoWeb, MihawkOS, RetroArch oder
  andere Launcher ist entfernt, ebenso die Installation in MihawkOS. Spiele ohne eingebaute
  Akeno-Runtime sind als „Nicht kompatibel" gekennzeichnet und nennen die fehlende Runtime.
- **Spielmodus:** Akeno startet seinen eigenen Titel mit `--play=<id>` neu
  (`sceSystemServiceLoadExec`); die Runtime spielt im Vollbild und Akeno kehrt danach in den Hub zurück.
- **Erste eingebaute Runtime:** EasyRPG Player 0.8.1.1 für RPG Maker 2000/2003, aus gepinnten Quellen
  gebaut und in Akenos `eboot.bin` gelinkt (dazu liblcf, pixman, libpng, zlib, fmt, inih). Fehlende
  C-Locale-Funktionen für libc++ ergänzt `ps5/runtime/libc.c`.
- **Akeno-Bibliothek:** Download der originalen Spieldateien, Erkennung von Engine und Runtime anhand
  der Dateien, Startprofil in `/data/akeno/library/<id>`. Unpassende Downloads werden nicht installiert.
  Eigene Spiele aus `/data/akeno/games` lassen sich ohne Kopie spielen.
- **itch.io:** RPG-Maker-2000/2003-Spiele aus den itch.io-Feeds lassen sich über die offizielle
  itch.io-API mit dem eigenen API-Schlüssel installieren (`data.json` → Uploads → signierte
  Download-Adresse; der Schlüssel geht nur an `api.itch.io`). Schlüssel über Datei oder
  Bildschirmtastatur.
- **Hauptmenü-Kacheln pro Spiel**, die Akeno direkt im Spielmodus starten.
- **Cover:** keine Buchstaben-Platzhalter mehr; fehlt ein Bild, steht „Kein Cover vom Anbieter"
  daneben. Fehlgeschlagene Bilder werden bis zu dreimal neu geladen; die Diagnose zeigt den letzten
  Bildfehler. Offizielle Logos aus den Projekt-Repositories für kuratierte Einträge.
- **Runtime-Manager** zeigt die Akeno-Runtimes mit Stand und Grundlage; Recherche dazu in
  `docs/RUNTIME_RESEARCH.md`.
- Installer: Ein abgeschlossener Download mit falscher Größe wird nicht mehr dreimal wiederholt;
  Zugangsdaten werden bei Weiterleitungen auf andere Hosts entfernt.

## 01.003.000 – Spiele aus dem Master-Prompt, MihawkOS-Installationen, Kompatibilität, Diagnose

- **Downloads auf der Konsole repariert:** `sceHttp 0x80431073` (Antwort-Header zu groß bei
  GitHub-Weiterleitungen) mit größerer Header-Grenze behoben; abgebrochene Downloads werden bis zu
  dreimal per HTTP-Range fortgesetzt; verständliche Fehlertexte für sceHttp-Codes (der DNS-Fall griff
  wegen einer falschen Bitmaske nie und ist korrigiert).
- **Akeno-Katalog:** 38 kuratierte kostenlose, Online- und Fanspiele aus Abschnitt 9, jedes mit
  tatsächlichem Weg auf die PS5 und ehrlichem Kompatibilitätsstatus; native Ports ergänzen den
  signierten ProsperoStore-Eintrag um Online-, Crossplay- und Steuerungsangaben. Der Katalog liegt
  im Titel und kann durch eine neuere Revision aus dem Repository ersetzt werden.
- **Browserspiele starten direkt:** Parallax Browser (`PPSA99207`) übernimmt die Spieladresse als
  Startargument (lange Adressen über `/data/ps5webkit/open-url.txt`); ProsperoWeb bleibt mit QR-Code.
- **Windows-Spiele in MihawkOS:** Akeno lädt freie Windows-Builds nur mit von GitHub veröffentlichtem
  SHA-256, entpackt sie nach `C:\Games\<Name>`, legt den Bibliothekseintrag
  `/data/ps5proton/games/<id>/game.json` an und startet sie mit `profile=<id>`. Fremde Einträge werden
  nie überschrieben oder entfernt; die Bibliothek zeigt auch Spiele, die in MihawkOS angelegt wurden.
- **Kompatibilitätsdatenbank:** eigene Testberichte (Gesamtstatus plus Start, Gameplay, Grafik, Ton,
  Controller, Online), Nachfrage nach einem Spielstart aus Akeno, Export und Import als JSON; nichts
  wird gesendet.
- **Diagnose-Tab:** System und Firmware, Speicherorte, Runtimes, letzter Start über den ELF-Loader,
  Store-Zustände, Netzwerktest zu allen Stores, Protokoll; „Bericht speichern" schreibt
  `/data/akeno/diagnose.txt`.
- **Neue Bereiche:** Kostenlos, Online & Multiplayer, Singleplayer, Fanprojekte, Indie, Windows
  (MihawkOS), Getestet; neue Regale auf „Entdecken"; Runtimes TrinityXSX und Parallax Browser.
- Übersicht über den Stand jedes Master-Prompt-Abschnitts: `docs/MASTER_PROMPT_COVERAGE.md`.

## 01.002.000 – Korrektur nach dem ersten Konsolentest

- Start schlug mit CE-107750-0 fehl: Das RELRO-Segment des Moduls hatte einen Datei-Offset, der nicht
  zur Adresse passte (älterer Modul-Konverter). Korrigierter Konverter aus ProsperoStore `0e1f031`,
  neue Build-Prüfung `ps5/tools/check-module.py`.
- ZIP enthält Verzeichniseinträge mit Rechten `0777`; Version im Schema `01.xxx.xxx`.

## 01.002.000 – Native PS5-Titel (27. November 2026)

- Neuer nativer C++20-Hub (SDL2) mit dunkelblau-violettem Design, großen Covern, Hero-Banner,
  Regalen, Store-Raster mit Filtern, Bildschirmtastatur, Detailseiten, QR-Codes, Toasts und
  DualSense-Glyphen; identischer Code für Host und PS5.
- PS5-Build mit öffentlichen Werkzeugen: signiertes `eboot.bin`, `libc.prx`, `sce_sys`,
  Installations-ZIP `PPSA90410.zip`; GitHub-Actions-Artefakt.
- Stores: vollständiger signierter ProsperoStore-Katalog (Ed25519, Rollback-Schutz), RecompStore
  (GitHub-Digest), itch.io, Game Jolt, GOG, Epic.
- Download-Manager und Installer mit SHA-256, ZIP-Prüfung, atomarem Tausch, Updates, automatischen
  Updates, Deinstallation und Lauf-Schutz.
- Runtime-Router für ROMs, Disc-Images, Windows-, Flash-, J2ME- und HTML5-Inhalte zu vorhandenen
  PS5-Runtime-Titeln; Starts und Hauptmenü-Verknüpfungen über den ELF-Loader.
- Audit der Codex-Basis ([docs/AUDIT.md](docs/AUDIT.md)); überholte PS5-Pipeline entfernt;
  Python-Host nutzt jetzt ebenfalls den signierten Katalog.

## 0.1.0 – Host-Entwicklungsbuild (Codex)

- Lokaler Web-Hub mit Katalog, Bibliothek, HTML5-Player, Signal Drift und Kompatibilitätsdatenbank.
