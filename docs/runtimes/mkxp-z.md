# RPG Maker XP / VX / VX Ace: mkxp-z

Stand 28. November 2026.

| Stufe | Stand |
| --- | --- |
| Erkennung (`runtimes.cpp`) | eingebaut, getestet (`make -C native test`) |
| Host | **kompiliert, Host getestet**: Ruby 3.1.3 + SDL_sound + mkxp-z 2.4.2; das eigene RGSS1-Testspiel läuft über `akeno --play` (Sprite gezeichnet, Bild zurückgelesen: bestanden) |
| PS5 | **teilweise**: Ruby 3.1.3 für PS5 kompiliert und testgelinkt, GL-Fenster über SDL für PS5 kompiliert; mkxp-z selbst noch nicht gebaut (siehe „PS5-Stand") |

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
  um `gameFolder`, `RTP` und `fullscreen`. Den Spielordner selbst ändert Akeno nicht.
- **Host:** mkxp-z liest `mkxp.json` nicht im Arbeitsordner, sondern in `$SRCDIR` (sonst neben
  der Binärdatei); der Host-Weg setzt `SRCDIR` auf den Konfigurationsordner. Für die Konsole
  wird mkxp-z mit `WORKDIR_CURRENT` gebaut. `MKXPZ=1` startet die mkxp-z-Binärdatei aus `native/tools/mkxpz.sh host` als eigenen
  Prozess. Das ist ein reiner Testweg wie `WINE=1`. Auf der Konsole soll mkxp-z wie EasyRPG in
  das `eboot.bin` gelinkt werden (`akeno_mkxpz_main`).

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

## PS5-Stand (01.006.000)

| Baustein | Stufe |
|---|---|
| GL-Fenster über SDL (`ps5gl`, Host-Schicht) | Für PS5 kompiliert ([opengl.md](opengl.md), [host-layer.md](host-layer.md)) |
| Ruby 3.1.3 statisch (`libruby-static.a`, x86_64-sie-ps5) | **Für PS5 kompiliert**: `native/tools/mkxpz.sh ps5-ruby`; ein Einbettungs-Testprogramm (`tests/mkxpz/ruby_ps5_link.c`: `ruby_init`, `rb_eval_string`) linkt mit `ps5-link` und besteht `check-module.py`. Nicht gestartet. |
| libc-Lücken für Ruby | `native/src/play/mkxpz/ps5_ruby_shims.c` (12 Funktionen: `__flt_rounds`, `nl_langinfo`, `crypt`, `chown`, `umask`, `setgid`, `getpwnam`, `endpwent`, `execl`, `execle`, `popen`, `pclose` – schwach, ENOSYS) |
| Ruby-Erweiterungen (zlib u. a.) | nicht gebaut: der Testlink nutzt ein leeres `Init_ext`. Essentials braucht `Zlib` → nächster Schritt `ext/zlib` statisch mit der zlib des Payload-SDK |
| mkxp-z-Abhängigkeiten (SDL_sound, PhysFS, pixman, FreeType, Ogg/Vorbis, OpenAL Soft, SDL2_image/ttf, uchardet) | nicht gebaut |
| Symbol-Isolation gegen EasyRPG | Verfahren geprüft (Host-Probe): mkxp-z samt Ruby und eigenen Bibliotheken mit `ld.lld -r` zu **einem** Objekt zusammenfassen, dann `llvm-objcopy -G akeno_mkxpz_main` – alle definierten Symbole außer dem Einstieg werden lokal, offene Verweise (libc, SDL, GL) bleiben global. Zwei Klassen `Bitmap` und eine globale Variable gleichen Namens linkten so ohne Konflikt und liefen getrennt. EasyRPG bringt u. a. `Bitmap::*` und pixman mit; eine Umbenennung im Quelltext ist damit nicht nötig. |
| `AKENO_MKXPZ=1` (setzt `AKENO_GL=1` voraus) | nicht eingebaut (erst wenn mkxp-z selbst für die PS5 baut) |
| RTP | aus der eigenen Kopie des Spielers: `akeno_host_rtp_dir("xp"/"vx"/"vxace")` → `<data>/rtp/xp|vx|vxace`, an mkxp-z als `RTP` in `mkxp.json` |
| Auf PS5 gestartet / Gameplay | nein |

Konfiguration des Ruby-Cross-Builds: `--host=x86_64-pc-freebsd13` (die Konsolen-libc ist FreeBSDs),
`--disable-shared --with-static-linked-ext --disable-dln --disable-jit-support`, ohne
openssl/readline/dbm/gdbm/fiddle/pty/syslog/etc/socket/io-console/psych/ripper/objspace; Cache-Variablen
für Dinge, die Configure beim Cross-Build falsch erkennt (`fork`, `vfork`, `daemon`, `qsort_s`,
`dladdr`, `dlopen`, `crypt_r`, ELF-Backtrace). Baseruby: Host-Ruby. Gebaut wird in
`native/build/mkxpz-ps5` (nicht im gemeinsamen Cache).

## Blocker für die PS5 und Aufwand

1. **GL im SDL-Fenster:** mkxp-z erzeugt sein Fenster mit `SDL_WINDOW_OPENGL`. Dafür braucht
   Akenos SDL den GL-Treiber aus ps5-opengl als zweiten Videotreiber ([opengl.md](opengl.md)).
   Rund 2–3 Tage.
2. **Ruby 3.1 statisch für `x86_64-sie-ps5`:** Cross-Build mit `--host`, Host-Ruby als
   `baseruby`, Erweiterungen statisch (`zlib`, `fiddle` aus, `socket` aus). Dazu Ersatz für
   fehlende libc-Funktionen über `ps5/runtime/libc.c`, kein `fork`/`exec`. Rund 1 Woche.
3. **Abhängigkeiten für die Konsole:** SDL2_image, SDL2_ttf/FreeType, SDL_sound, OpenAL Soft
   (mit SDL-Ausgabe statt ALSA), PhysFS, Vorbis/Theora, uchardet, pixman (aus dem EasyRPG-Build
   wiederverwendbar). Rund 1 Woche.
4. **Einbetten:** `main` als `akeno_mkxpz_main`, dazu Symbol-Isolation gegen EasyRPG
   (beide definieren globale Klassen wie `Graphics`, `Audio`, `Input`): mkxp-z per `ld -r` zu
   einem Objekt zusammenfassen und nur den Einstieg global lassen. Ruby-Threads und Speicher
   (16-KiB-Seiten) auf der Konsole prüfen. Rund 3–5 Tage.

Zusammen etwa **2–4 Wochen** bis zum ersten Konsolentest.
