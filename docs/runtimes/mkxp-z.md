# RPG Maker XP / VX / VX Ace: mkxp-z

Stand 29. November 2026.

| Stufe | Stand |
| --- | --- |
| Erkennung (`runtimes.cpp`) | eingebaut, getestet (`make -C native test`) |
| Host | **kompiliert, Host getestet**: Ruby 3.1.3 + SDL_sound + mkxp-z 2.4.2; das eigene RGSS1-Testspiel läuft über `akeno --play` (Sprite gezeichnet, Bild zurückgelesen: bestanden) |
| PS5 | **Für PS5 kompiliert** (`AKENO_GL=1 AKENO_MKXPZ=1`): mkxp-z 2.4.2 + Ruby 3.1.3 + alle Bibliotheken im Eboot; **auf der Konsole noch nie gestartet** (siehe „PS5-Stand", „Konsolentest") |

## Komponenten und Lizenzen

| Komponente | Pin | Lizenz |
| --- | --- | --- |
| [mkxp-z](https://github.com/mkxp-z/mkxp-z) | `v2.4.2` = `290ffe11` | GPL-2.0-or-later (mit Akenos GPL-3.0-or-later vereinbar) |
| Ruby (MRI), mkxp-z-Zweig [mkxp-z/ruby](https://github.com/mkxp-z/ruby) | `mkxp-z-3.1.3` = `4d85560c` | Ruby-Lizenz / BSD-2-Clause |
| [SDL_sound](https://github.com/mkxp-z/SDL_sound) (mkxp-z-Fork) | `git` = `cfb2533e` | zlib |
| SDL2, SDL2_image, SDL2_ttf, OpenAL Soft, PhysFS, libvorbis/ogg, libtheora, pixman, uchardet, FreeType, libpng, libjpeg, zlib | Host: Ubuntu-24.04-Pakete | zlib, LGPL-2.0+ (OpenAL Soft), MIT/BSD |
| Grafik | OpenGL 3.3 Core oder GL ES 2 | – |

Warum 2.4.2 und nicht der neueste Stand: 2.4.2 ist das letzte Release und das, was
Spiele ausliefern. Der Entwicklungszweig baut fast alles als Meson-Unterprojekte aus
Tarballs von Hosts, die hier gesperrt sind, und bringt ANGLE mit.

Pokémon Essentials läuft ab v20 auf mkxp-z (laut Essentials-Release-Notes: „Updated to mkxp-z
2.2.0"). Spiele auf Essentials v20/v21 bringen deshalb `mkxp.json` und eine
mkxp-z-`Game.exe` mit. Vom Auftraggeber genannt, hier aber nicht an öffentlichen Quellen
bestätigt: Infinite Fusion, Reborn und Rejuvenation nutzen mkxp-z mit Ruby 3.1. Insurgence
basiert auf einer alten Essentials-Version für das originale RGSS1 (XP). Solche Spiele laufen
unter mkxp-z meist, scheitern aber an Win32API-Aufrufen (`Win32API.new`), die mkxp-z nur
teilweise nachbildet. Für Akeno heißt das: Die wichtigsten Fan-Spiele sind bereits für mkxp-z
geschrieben. Ihre Skripte erwarten Ruby 3.1, daher bleibt Ruby auf dem Zweig `mkxp-z-3.1.3`.

## RTP

Akeno liefert kein RTP aus. Spiele, die eins brauchen, lesen die eigene Kopie des Spielers:
`<Daten>/rtp/xp`, `<Daten>/rtp/vx` oder `<Daten>/rtp/vxace` (auf der PS5
`/data/akeno/rtp/…`). Akeno trägt den passenden Ordner als `"RTP"` in die mkxp-z-Konfiguration
ein. Fan-Spiele bringen ihre Grafiken meist selbst mit und brauchen kein RTP.

## Einbau in Akeno

- **Erkennung:** `Game.rgss3a` oder `Data/Scripts.rvdata2` (VX Ace), `Game.rgss2a` oder
  `Data/Scripts.rvdata` (VX), `Game.rgssad` oder `Data/Scripts.rxdata` (XP). Liegt `mkxp.json`
  daneben, heißt die Engine „… (mkxp-z)". Runtime-ID `mkxpz`.
- **Spielmodus** (`native/src/play/mkxpz_backend.cpp`, nur mit `AKENO_WITH_MKXPZ`): mkxp-z liest
  `mkxp.json` aus dem Arbeitsordner. Akeno schreibt dazu eine eigene Datei nach
  `<Bibliothek>/<id>/config/mkxp.json`: die `mkxp.json` des Spiels (Kommentare erlaubt), ergänzt
  um `gameFolder`, `RTP`, `fullscreen`, auf der Konsole `winResizable: false`, und `preloadScript`
  (zuerst `rgss_compat.rb`, dann die Skripte des Spiels). Den Spielordner selbst ändert Akeno nicht.
- **Host:** mkxp-z liest `mkxp.json` nicht im Arbeitsordner, sondern in `$SRCDIR` (sonst neben
  der Binärdatei); der Host-Weg setzt `SRCDIR` auf den Konfigurationsordner. Für die Konsole
  wird mkxp-z mit `WORKDIR_CURRENT` gebaut. `MKXPZ=1` startet die mkxp-z-Binärdatei aus `native/tools/mkxpz.sh host` als eigenen
  Prozess. Das ist ein reiner Testweg wie `WINE=1`. Auf der Konsole ist mkxp-z wie EasyRPG in
  das `eboot.bin` gelinkt (`akeno_mkxpz_main`, `AKENO_MKXPZ=1`).

```sh
sudo apt install ruby autoconf automake libtool bison libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev \
  libopenal-dev libphysfs-dev libvorbis-dev libtheora-dev libuchardet-dev libpixman-1-dev \
  libfreetype-dev libpng-dev libjpeg-dev libyaml-dev libffi-dev xvfb
native/tools/mkxpz.sh host                 # Ruby, SDL_sound, mkxp-z nach native/build/mkxpz/host
make -C native app MKXPZ=1
native/tools/mkxpz.sh test                 # eigenes RGSS1-Testspiel über akeno --play unter Xvfb
```

Das Testspiel (`native/tests/mkxpz/run.sh`) wird beim Test erzeugt: `Game.ini` und
`Data/Scripts.rxdata` (mit Rubys Marshal geschrieben). Es enthält weder RTP noch fremde Daten.
Host-Besonderheiten des Builds: `-Dstatic_executable=false`, `-Dshared_fluid=false` (MIDI über
FluidSynth nur, wenn zur Laufzeit vorhanden), leere `libiconv.a`/`libcharset.a` (glibc hat
`iconv`), `-ltheoradec`, Build-Ordner im Quellbaum (eingebettete Assets). Das Skript zeichnet ein Sprite, liest das Bild mit `Graphics.snap_to_bitmap` zurück und
schreibt das Ergebnis.

## PS5-Stand (01.006.004)

Stufen: Implementiert · Unter Linux getestet · Für PS5 kompiliert · Auf PS5 gestartet · Gameplay verifiziert.

| Baustein | Stufe |
|---|---|
| Ruby 3.1.3 statisch mit Erweiterungen | **Für PS5 kompiliert**: `native/tools/mkxpz.sh ps5-ruby` → `native/build/mkxpz-ps5/libruby-full.a` (libruby-static + `enc`/`trans` + statische Erweiterungen `zlib`, `stringio`, `strscan`, `date`, `json` (parser/generator), `monitor`, `digest` (md5/sha1/sha2), `pathname`, `cgi/escape`, `rbconfig/sizeof`, `fcntl`, `etc`; echtes `Init_ext`/`Init_enc` statt der Platzhalter, wie tsukuru-player es zusammenfügt). Einbettungs-Testprogramm (`ruby_init`, `require 'zlib'`) linkt und besteht `check-module.py`. Baseruby ist der Host-Build 3.1.3 (gleiche Version). |
| mkxp-z-Abhängigkeiten | **Für PS5 kompiliert** (`mkxpz.sh ps5`, gepinnte Quellen): OpenAL Soft 1.23.1 (SDL2-Ausgabe, CMake mit `ps5/cmake/ps5.cmake`), PhysFS 3.2.0, SDL_image 2.8.2 (PNG/JPG/BMP/GIF/TGA über stb_image, PNG/JPG speichern), SDL_ttf 2.22.0 + FreeType 2.13.2 (ohne HarfBuzz), SDL_sound (mkxp-z-Fork, eingebaute Decoder), Theora 1.1.1 (Decoder), Ogg/Vorbis und pixman aus den EasyRPG-Pins |
| mkxp-z 2.4.2 selbst | **Für PS5 kompiliert** mit `native/src/play/mkxpz/mkxp-z-akeno.patch` (siehe unten), ohne MiniFFI/Win32API (kein `dlopen`), ohne HTTPS |
| Symbol-Isolation gegen EasyRPG | **Für PS5 kompiliert**: alles (mkxp-z, Ruby, OpenAL, Bibliotheken, zlib) per `ld.lld -r` zu einem Objekt, `llvm-objcopy -G akeno_mkxpz_main -G akeno_mkxpz_version`: nur diese beiden bleiben global; das Eboot linkt mit EasyRPG (das ebenfalls `Bitmap`, pixman, vorbis, zlib mitbringt) ohne Konflikt |
| `AKENO_MKXPZ=1` in `ps5/build.sh` (bricht ab ohne `AKENO_GL=1`) | **Für PS5 kompiliert**: `AKENO_GL=1 AKENO_MKXPZ=1 bash ps5/build.sh` erzeugt ein Eboot (rund 43 MB), das `check-module.py` besteht; Lizenzen unter `licenses/mkxp-z/`, Kompatibilitätsskript unter `assets/mkxpz/` |
| Erkennung XP/VX/VX Ace → `mkxpz` | **Unter Linux getestet** (`make -C native test`), jetzt auch ein bis drei Ebenen tief (Download-ZIP mit Spielordner, `Game.exe` daneben wird nicht als Windows-Spiel genommen) |
| RTP | eigene Kopie des Spielers: `/data/akeno/rtp/xp`, `/vx`, `/vxace` → `"RTP"` in der erzeugten `mkxp.json` |
| Auf PS5 gestartet / Gameplay | **nein** – noch nie auf einer Konsole gelaufen; der OpenGL-Test (Diagnose → OpenGL-Test) ist ebenfalls noch offen |

### Was der Patch an mkxp-z ändert (`mkxp-z-akeno.patch`)

1. Aus **tsukuru-player** (tragicdiscordly-spec/tsukuru-player @ `9cdcf190`, GPL-3.0-or-later, der
   einzige gefundene RGSS-Player für die PS5; XP/VX/Ace über mkxp-z mit Ruby 3.1 und Mesa llvmpipe):
   `__FreeBSD__` als Linux-artige Plattform, Ruby-1.8-Verhalten für XP-Skripte (`String#[]` gibt
   Bytes, Byte-Regexps, „superclass mismatch"), DLL-Lader-Skripte übersprungen, `MKXP_*`-Einstellungen.
   Dazu unverändert sein `rgss_compat.rb` (`native/assets/mkxpz/`), das Akeno als `preloadScript`
   vor jedes Spiel lädt (Win32API-Platzhalter, `GetAsyncKeyState` aus Pad/Tastatur, CRLF-Textmodus …).
2. **Akeno-Einbettung** (`AKENO_MKXPZ_EMBED`):
   - `akeno_mkxpz_main` statt `main`; jeder Startschritt als `[mkxp-z] stage: …` in akeno.log
     (SDL-Ereignisse, Konfiguration, SDL_image/ttf/sound, Audiogerät, RGSS-Thread, SDL-Video,
     Fenster, GL-Kontext, GL-Funktionen, OpenAL-Kontext, Engine-Zustand, Ruby/Skripte, Ende);
     `Debug()`-Zeilen als `[mkxp-z] …`, Meldungsfenster des Spiels als `[mkxp-z] message box: …`.
   - ps5-opengls SDL-Treiber bedient Fenster und GL-Kontext nur auf dem Thread, der SDL-Video
     gestartet hat. Deshalb startet der RGSS-Thread (64 MB Stack, wie bei tsukuru-player)
     SDL-Video, öffnet **ein** festes 1920×1080-Fenster ohne `RESIZABLE` und den GL-Kontext
     (Kompatibilitätsprofil, ohne Debug-Flag), zeichnet und räumt am Ende selbst ab; der
     Hauptthread verarbeitet nur Ereignisse. mkxp-z skaliert das Spiel in das Fenster.
   - Touchpad + Options 2 s halten beendet das Spiel (Ereignisschleife wacht alle 100 ms auf).
   - `System.data_directory` (Spielstände von mkxp-z-Spielen) = Spielstandordner des Profils.
   - Fehler (auch Ruby-Ausnahmen und „Skript hängt") gehen an Akeno zurück, der Spielmodus kehrt
     mit Fehlermeldung zum Hub zurück; nichts wartet auf stdin.
3. **Im Objekt umgeleitet** (`mkxpz.sh`): `exit`, `_exit`, `_Exit`, `abort` → zurück zum Hub statt
   Prozessende. `lstat`/`access` bleiben Importe und laufen über Akenos Eboot-weiten Wrapper
   (`ps5/runtime/sandbox.c`: `stat()`, wenn der Spielmodus abgewiesen wird).
4. **Kleine Ersatzteile im Objekt:** `uchardet`/`iconv` (`akeno_mkxpz_text.c`: ASCII, UTF-8 oder
   Windows-1252 – die Konsolen-libc hat kein iconv; betrifft nur `mkxp.json` und den Fenstertitel),
   `getaddrinfo`/`getnameinfo` als Fehlschlag (`akeno_mkxpz_net.c`, HTTPLite der Spiele schlägt
   sauber fehl), eine leere TLS-Init-Funktion für OpenAL (`akeno_mkxpz_tls.c`).

Statische Initialisierer im Objekt (Tabellen von OpenAL, `std::string`-Konstanten) laufen wie bei
jedem gelinkten Code beim Titelstart; sie öffnen kein Gerät. Initialisiert wird mkxp-z nur im
Spielmodus für ein XP/VX/Ace-Spiel.

### Bauen

```sh
native/tools/mkxpz.sh host                        # einmal: Host-Ruby 3.1.3 (Baseruby) + Host-mkxp-z
native/tools/mkxpz.sh ps5                         # Ruby, Bibliotheken, mkxp-z → native/build/mkxpz-ps5/libakeno-mkxpz.a
AKENO_GL=1 AKENO_MKXPZ=1 bash ps5/build.sh        # Titel mit OpenGL und mkxp-z
native/tests/mkxpz/make-console-test.sh           # Testspiel für die Konsole → native/build/mkxpz-console-test/
```

Der Standard-Build (`bash ps5/build.sh`) enthält mkxp-z nicht.

## Konsolentest (Reihenfolge)

Voraussetzung: Titel aus `AKENO_GL=1 AKENO_MKXPZ=1 bash ps5/build.sh` installiert (mit Wine/Linux/
HTML5/Java zusammen ungetestet, siehe Risiken).

1. **OpenGL-Test zuerst:** Diagnose → OpenGL-Test. Schlägt er fehl, kann mkxp-z nicht zeichnen;
   dann `/data/akeno/akeno.log` (Zeilen `[gl]`) einschicken.
2. **Eigenes Testspiel:** `native/tests/mkxpz/make-console-test.sh` auf dem PC, den Ordner
   `akeno-mkxpz-test` nach `/data/akeno/games/` kopieren, in der Bibliothek „In Akeno spielen".
   Erwartet: blauer Bildschirm mit orangem Quadrat und Text „Bild zurueckgelesen: bestanden",
   nach Kreuz oder 20 s zurück zum Hub. Danach prüfen:
   - `/data/akeno/games/akeno-mkxpz-test/akeno-mkxpz-test.txt` enthält „bestanden" (Ruby, zlib, GL-Rücklesen);
   - in `/data/akeno/launch/last-play.log` die `[mkxp-z] stage:`-Zeilen bis „scripts ended" –
     bricht es ab, ist die **letzte** Stage-Zeile die Stelle (z. B. „SDL video on the RGSS
     thread", „window", „OpenGL context", „audio device …");
   - Ton gibt es im Testspiel nicht.
3. **Infinite Fusion (eigener Download des Spielers):** den entpackten Spielordner (mit `Game.ini`,
   `Data/Scripts.rxdata`, `mkxp.json`) nach `/data/akeno/games/` kopieren, „In Akeno spielen".
   Erwartet: Titelbildschirm, Steuerung mit dem DualSense (mkxp-z-Standardbelegung: Kreuz = C,
   Kreis = B), Musik. Prüfen: Spielstand anlegen und laden (liegt im Profil-Spielstandordner),
   Touchpad + Options 2 s → zurück zum Hub. Bei Abbruch `last-play.log` einschicken
   (`[mkxp-z] error:`/`message box:`-Zeilen zeigen Ruby-Fehler mit Skriptname).
4. Danach Reborn, Rejuvenation, Insurgence (alle ungeprüft).

## Risiken und offene Punkte

- **Nie auf der Konsole gelaufen.** Ungeprüft sind: ps5-opengl mit einem Kompatibilitätskontext
  (mkxp-z nutzt GL-2-Shader; der Treiber reicht Compat bis 4.6 an EGL durch), Ruby-Threads und
  -Signale (Timer-Thread, `sigaltstack`), 64-MB-Thread-Stack, OpenAL über SDL-Audio, Speicherbedarf
  großer Essentials-Spiele.
- **Ruby-Standardbibliothek in Ruby (`.rb`) fehlt** auf der Konsole: C-Erweiterungen sind
  eingebaut, aber z. B. `require 'json'` oder `'set'` braucht die `.rb`-Teile. Spiele, die sie
  laden, scheitern mit `LoadError` (steht im Log). Nächster Schritt: eine Auswahl aus
  `lib/ruby/3.1.0` als Asset mitliefern und in `rubyLoadpath` eintragen.
- Kein Win32API/MiniFFI: Aufrufe beantwortet `rgss_compat.rb` mit 0 bzw. Pad-Zuständen.
- MIDI braucht FluidSynth (nicht vorhanden): MIDI-Musik bleibt stumm.
- HTTP aus Spielen (Infinite Fusion lädt eigene Sprites nach) schlägt fehl; das Spiel nutzt dann
  seine eingebauten Sprites.
- Shift-JIS-Fenstertitel werden falsch dargestellt (unsichtbar auf der Konsole).
- Zusammen mit `AKENO_JAVA=1` nicht gebaut; das Eboot wird dann noch größer.

## Wiederverwendung und Recherche

- **tsukuru-player** (GPL-3.0-or-later, tragicdiscordly-spec/tsukuru-player, Fork edisnord):
  Launcher + EasyRPG + mkxp-z + Outsider für die PS5 als ELF-Programme über den websrv-Launcher,
  Zeichnen mit Mesa llvmpipe (OSMesa per `dlopen`). Übernommen: der mkxp-z-Patch (Teil 1 oben),
  `rgss_compat.rb`, die Liste der statischen Ruby-Erweiterungen und das Zusammenfügen von
  `libruby-static.a` mit `enc`/`ext`, der 64-MB-RGSS-Thread. Nicht übernommen: OSMesa/llvmpipe
  (Akeno nutzt ps5-opengl), sein Pfad-Shim (Akeno hat `sandbox.c`), GNU libiconv (gesperrter Host).
- **outsider-ps5** (edisnord, GPL-3.0): nur RPG Maker MV/MZ.
- Sonst kein PS4/PS5-Port von mkxp-z oder einem RGSS-Player gefunden (ein PlayStation-Classic-Build
  von mkxp-z existiert, ARM, nicht verwendbar).

## Host-Notiz (29.11.2026)

`native/tests/mkxpz/run.sh` besteht weiter („bestanden"). Der Host-Prozess von mkxp-z endet unter Xvfb
nach dem Test aber mit einem Signal (Akeno meldet Code -1); betrifft nur den ungepatchten Host-Testweg
(eigener Prozess), nicht den eingebetteten Konsolenweg. Der Host-Weg setzt jetzt `LD_LIBRARY_PATH` auf
`native/build/mkxpz/host/lib`, weil der gemeinsame Build-Cache verschoben wurde (RPATH zeigte ins Leere).
