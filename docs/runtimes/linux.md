# Linux-x86-64-Runtime ("linux") und PokeMMO in Akeno

Stand: in Arbeit. Dieses Dokument hält den Entwurf und die Befunde fest; der Abschnitt
[Stand](#stand) sagt ehrlich, was kompiliert, was auf dem Linux-Host getestet und was auf
der PS5 **ungetestet** ist.

## Ziel

Akeno startet Linux-Spiele (x86-64-ELF) **in seinem eigenen Titel**: Spielmodus mit
`--play=<id>` (`native/src/main.cpp` → `native/src/play/play.cpp`), Laufzeit `linux`. Der
ELF-Loader und die Linux-ABI-Schicht stammen aus
[PokeMMO Prospero](https://github.com/Shabbypenguin/PokeMMO-Prospero) (Commit `aa3ff9c`,
GPL-3.0-or-later), das sie wiederum von [PokeMMO-NX](https://github.com/Petit-Prince-dev/PokeMMO-NX)
(Petit_Prince, MIT) übernommen hat. PokeMMO ist das erste Spiel mit eigenem Profil.

## Befunde aus PokeMMO Prospero (`aa3ff9c`)

| Thema | Befund | Folge für Akeno |
| --- | --- | --- |
| Aufbau | `loader/src/elf_*.c` (Mapping, Relokationen, Symbolversionen), `linux_*.c` (Linux-ABI), `game.c` (Start), `platform.h` (einzige Systemschnittstelle) | Saubere Naht: Akeno ersetzt nur die Plattformschicht |
| Abhängigkeiten | ELF-Kern und `linux_*`-ABI hängen nur voneinander und von `platform.h` ab; SDL3-, EGL/GLX-, GTK-Adapter und die Overlays (Tastatur, Linkbox, Ladebildschirm) brauchen EGL/GL; OpenAL (`linux_audio.c`, `linux_al.c`) braucht nur `platformAudio*` | Generischer Kern + OpenAL sind von GL unabhängig; der GL-Teil ist ein eigenes Modul |
| ELF-Formate | nur `ET_DYN` (PIE), x86-64, little endian; Einstieg über ein exportiertes `main` (GraalVM exportiert es) | Normale Programme exportieren `main` nicht: Akeno ergänzt den Einstieg über `e_entry` → `__libc_start_main` |
| Relokationen | `RELATIVE`, `64`, `GLOB_DAT`, `JUMP_SLOT`, `DTPMOD64`, `DTPOFF64` (TLS nur general-dynamic in Bibliotheken) | `TPOFF64` (initial-exec-TLS) und `PT_TLS` im Hauptprogramm gehen nicht: `%fs` gehört der libc des Titels |
| Symbolversionen | gelesen, aber nur Name + Bibliothek verglichen (der Client mischt GLIBC_2.2.5 … 2.34) | übernommen |
| Nicht implementierte Importe | werden an Fallen gebunden, die den Aufruf ablehnen und protokollieren (`linux_trap.c`) | Akeno protokolliert sie in seinem Log |
| `dlopen` | eigene Bibliotheken des Spiels werden echt gemappt (Abhängigkeiten zuerst, TLS-Module, Konstruktoren); „virtuelle" Bibliotheken (SDL3, EGL, OpenAL, GTK) liefern Adressen aus Tabellen | Akeno nutzt dasselbe für SDL2/OpenAL |
| Speicher (PS5) | anonymes `mmap` kann keinen Adressraum reservieren; `sceKernelReserveVirtualRange` + Direct Memory in 64-KiB-Blöcken; Code nur in flexiblem Speicher, RW → `mprotect` RX | Plattformschicht übernimmt das (Akenos Heap nutzt bereits Direct Memory) |
| Verzeichnisse (PS5) | `opendir` in Titeln verboten; `open` + `getdents` | übernommen |
| DNS (PS5) | `getaddrinfo` stürzt in Titeln ab; `sceNetResolver` | übernommen |
| Client-Download | `https://dl.pokemmo.com/download/PokeMMO-Client.zip`; ETag, Zentralverzeichnis und `revision.txt` per Range-Request; nur Linux-x64-Binary und Daten (~93 von 271 MB); CRC-32 jeder Datei; danach ELF-Prüfung | PokeMMO veröffentlicht **keine** SHA-256: Akeno prüft HTTPS-Zertifikat, feste offizielle Adresse, CRC-32, ELF-Kopf |
| ROMs | Kopf-Spielcode (`IRBO`, `BPRE`, …): Schwarz/Weiß Pflicht; Feuerrot, Smaragd, Platin, HeartGold/SoulSilver optional | nach C++ portiert (`native/src/play/linux/pokemmo_*`) |
| Prozessstart | `fork`/`posix_spawn` werden abgelehnt (ein Titel kann keinen zweiten Prozess starten); der eingebaute Client-Updater kann deshalb nicht neu starten | Akeno aktualisiert den Client vor dem Start selbst |

Erreichbarkeit hier: `dl.pokemmo.com` und `pokemmo.com` sind in dieser Build-Umgebung
gesperrt (Proxy 403). Der echte Client wurde daher nicht heruntergeladen und nicht auf dem
Host gestartet.

## Entwurf

### Aufteilung

| Teil | Ort | Baut wann | Inhalt |
| --- | --- | --- | --- |
| Generischer Loader (C) | `native/src/play/linux/loader/` | `AKENO_WITH_LINUX=1` | ELF-Kern, Linux-ABI (Dateien, stdio, printf, Threads, Sync, Speicher, Sockets, epoll/eventfd, zlib, dlopen, Fallen, TLS), OpenAL-Mischer |
| Akeno-Plattformschicht (C) | `native/src/play/linux/platform_akeno.c` | mit dem Loader | `platform.h` für Host und PS5: Log in Akenos Log, Speicher, Verzeichnisse, DNS, Audio über SDL2 |
| Spielmodus-Backend (C++) | `native/src/play/linux_backend.cpp` | mit dem Loader | Profil → Loader-Konfiguration: Wurzel, Mounts, Argumente, virtuelle Bibliotheken |
| ELF-Prüfung (C++) | `native/src/runtime/linux_elf.*` | immer (Kern, Tests) | `DT_NEEDED`, Typ, Architektur, Interpreter, TLS → unterstützt / experimentell / nicht unterstützt |
| PokeMMO-Profil (C++) | `native/src/play/linux/pokemmo*` | immer (Kern, Tests) | Client-Download, ROM-Prüfung und -Import, Startoptionen |
| PokeMMO-GL-Adapter (C) | geholt von `native/tools/linux-runtime.sh` | nur mit OpenGL (`AKENO_LINUX_GL=1`) | SDL3, EGL/GLX, GTK-Dateiauswahl, Bildschirmtastatur |

### Warum der Kern im Repository liegt (vendored)

Der generische Kern ist ab jetzt Akenos eigene Linux-Runtime und wächst mit jedem weiteren
Spiel (neue libc-Funktionen, Einstieg über `__libc_start_main`, Pfade, Plattformschicht).
Als Patchserie gegen einen gepinnten Upstream wäre jede dieser Änderungen schwerer zu prüfen.
Im Repository bleibt jede Datei mit ihrem MIT- und GPL-Hinweis und einer Zeile „Akeno
changes"; `native/tools/linux-runtime.sh check` vergleicht die Dateien mit dem gepinnten
Upstream-Commit. Die PokeMMO-GL-Adapter dagegen ändert Akeno nicht und kann sie ohne
ps5-opengl nicht bauen: sie werden wie EasyRPG zum Bauzeitpunkt am gepinnten Commit geholt.

### Pfade

- Spiel: `/data/akeno/library/<id>/game` (Downloads) oder der Importordner; der Gast sieht es als `/game`.
- Gast-Wurzel `/`: `/data/akeno/library/<id>/root` (`/tmp`, `/home/akeno`).
- Spielstände: `/data/akeno/library/<id>/saves`, im Gast `/home/akeno`.
- Log: Akenos Log (`[linux]`-Zeilen); Ende des Spiels → `platform::restart({"--return=<id>"})`.

## PokeMMO in Akeno (01.006.000)

Ablauf für den Spieler: **Runtimes → Linux → „PokeMMO einrichten“** (`native/src/ui/app_pokemmo.cpp`).

1. **Zustimmung.** Akeno lädt den Client erst, wenn der Spieler im Hub zugestimmt hat (Text: `pokemmo::consent_text()`):
   offizieller, unveränderter Client von `https://dl.pokemmo.com/download/PokeMMO-Client.zip`, PokeMMOs
   Nutzungsbedingungen (`https://pokemmo.com/tos`), Akeno ist nicht mit PokeMMO verbunden, keine ROMs. Gespeichert in
   `<library>/pokemmo/consent.txt`, jederzeit zurückziehbar. `install_client` verweigert ohne Zustimmung jeden Zugriff
   (Unit-Test). **Warum so:** Die Bedingungen von pokemmo.com ließen sich aus der Build-Umgebung nicht lesen (Host
   gesperrt). Belegt ist nur: der offizielle Client wird auch von Drittpaketen (Flathub-Wrapper „nicht vom PokeMMO-Team“)
   zur Installationszeit von PokeMMO geladen, und die Bedingungen werden beim Anmelden im Client angenommen. Ob ein
   automatischer Download durch Akeno erlaubt ist, ist **nicht bestätigt**; deshalb lädt Akeno nur nach ausdrücklicher
   Zustimmung und bietet den Weg ohne Akeno-Download an:
2. **Eigene ZIP.** Wer den Client selbst von `https://pokemmo.com/downloads/` lädt, legt `PokeMMO-Client.zip` in einen
   Importordner; „Eigene PokeMMO-Client.zip verwenden“ richtet ihn mit denselben Prüfungen (CRC-32, nur Linux-x64-Teile,
   ELF-Prüfung) ein (`pokemmo::file_source`).
3. **Eigene ROMs.** „Eigene ROMs importieren“ liest nur die Importordner des Spielers, erkennt die Spiele am Kopf
   (Schwarz/Weiß Pflicht) und kopiert sie in `<library>/pokemmo/roms`. Akeno lädt, bündelt oder nennt keine ROM-Quellen.
4. **Start und Kachel.** Nach der Einrichtung steht „PokeMMO“ als Profil in der Bibliothek (`engine=pokemmo`,
   `runtime=linux`); die Home-Kachel entsteht über den allgemeinen Kachel-Mechanismus (Agent 8) aus diesem Profil.
   `play_blocker` nennt ehrlich, was fehlt (Client, ROM, OpenGL).
5. **Online.** Der Client spricht nur mit PokeMMOs Servern, mit dem Konto des Spielers; Akeno ändert, umgeht oder
   automatisiert nichts davon.

Behobener Fehler: Beim Entpacken las `feed()` den lokalen ZIP-Kopf nur 30 Byte weit und behandelte Dateiname und Extra-Feld
als Daten, sobald der Kopf in einem Stück ankam (immer). Jede echte Client-Installation wäre mit „mehr Daten als
angegeben“/CRC-Fehler gescheitert. Gefunden durch `tests/pokemmo_tests.cpp`.

## Virtuelles SDL2 (Grafik-Adapter)

`native/src/play/linux/linux_sdl2.c`: `libSDL2-2.0.so.0` eines Spiels (DT_NEEDED oder mitgelieferte Datei) wird durch
Akenos eigenes SDL2 ersetzt – auf der PS5 Akenos SDL2-Port (Video, Audio, DualSense), auf dem Host das System-SDL2.
Beide Seiten nutzen die x86-64-System-V-Aufrufkonvention und SDL2s stabile 2.x-ABI; die Tabelle aller öffentlichen
Funktionen erzeugt `linux-runtime.sh` aus der SDL2-Bibliothek, gegen die gelinkt wird (Host 2.30.0: 838 Funktionen; PS5
2.30.12). Umgeschrieben werden nur Dinge mit Gast-Sicht: `SDL_RWFromFile`/`SDL_LoadFile` (Gast-Pfade), `SDL_GetBasePath`
(`/game/…`), `SDL_GetPrefPath` (`~/.local/share/<org>/<app>/` im Spielstand-Ordner), `SDL_getenv`,
`SDL_LoadObject`/`SDL_LoadFunction` (Gast-Bibliotheken über den Loader). SDL2_mixer/_image/_ttf bleiben Dateien des
Spiels; ihre `SDL_`-Importe gehen an das virtuelle SDL2.

Grenzen: SDL_Renderer und Surfaces funktionieren; `SDL_GL_*` braucht OpenGL hinter Akenos SDL2 – die PS5-SDL2 hat nur den
Software-Renderer, GL-Kontexte schlagen dort sauber fehl. Die gemeinsame Host-Schicht `native/src/play/host/` gibt es auf
dem Hauptzweig noch nicht; der Umstieg betrifft nur `linux_sdl2.c` (eine Datei, eine Tabelle). Callbacks (Audio, Timer,
Threads) laufen auf SDL-Threads; Gast-TLS wird pro Thread bei Bedarf angelegt, `pthread_self` des Gasts kennt diese Threads
nicht.

## ABI-Abdeckung echter Spiele

Werkzeug: `python3 -I native/tools/linux-abi-coverage.py --sdl2-table native/build/linux/host/sdl2_table.c ELF…` listet
DT_NEEDED und fehlende glibc-/SDL2-Importe. Untersucht (Ubuntu-24.04-Pakete aus archive.ubuntu.com, nur gelesen):

| Programm | glibc-Importe | fehlten vorher | fehlen jetzt | SDL2-Importe (fehlen) | weitere Bibliotheken |
| --- | --- | --- | --- | --- | --- |
| SuperTux 0.6.3 | 85 | 27 | 0 | 105 (0) | SDL2_image, physfs, OpenAL, vorbisfile, freetype, raqm, **GL/GLEW**, curl, boost |
| OpenTTD 13.4 | 142 | 37 | 0 | 55 (0) | fluidsynth, ICU, fontconfig, lzma, lzo, png, freetype |
| Neverball 1.6 | 73 | 13 | 0 | 48 (0) | SDL2_ttf, **GL**, jpeg, png, vorbisfile, openhmd |
| SuperTuxKart 1.4 | 188 | 57 | 0 | 77 (0) | OpenAL, curl, sqlite, harfbuzz, shaderc, **GL über SDL** |
| Godot 3.5.2 (Editor = Export-Vorlage) | 301 | 76 | 0 | – | **X11 direkt**, GL |
| libSDL2 2.30 selbst | 212 | 74 | 0 | – | (wird durch das virtuelle SDL2 ersetzt) |

PokeMMO: alle Importe des Clients sind seit 01.005.000 gebunden (Upstream-Liste), der Client selbst ließ sich hier nicht
laden. Neu (`loader/src/linux_libc_games.c`, ~230 Einträge): libm-Float/Double, C-Locale-Strings, Wide-Strings,
`__*_chk`-Varianten, `setenv`/`unsetenv`, `select` über `poll`, `sem_trywait/timedwait/getvalue`, `scandir`, `mkstemp`,
`inet_ntop`, `getnameinfo`, gettext (ohne Übersetzung), `signal`/`raise`; abgelehnt wie unter Linux ohne Dienst
(`-1`/`ENOSYS`, `EAGAIN`, `NULL`): `fork`/`exec*`/`popen`/`system`, `inotify`, `shm*`, `iconv`, `getifaddrs`, `res_query`.
Getestet durch `native/tests/linux/games.c`. Fehlende Bibliotheken (GL, X11) bleiben der eigentliche Block: Spiele mit
eigenem GL (SuperTux, Neverball, SuperTuxKart, Godot) brauchen ps5-opengl plus virtuelles libGL; OpenTTD rendert per
SDL2-Software und ist der nächste Kandidat, braucht aber seine Bibliotheken (ICU, fluidsynth …) mitgeliefert.

## Weitere Kandidaten (recherchiert, nicht getestet)

| Spiel | Quelle | Grafik | Einschätzung |
| --- | --- | --- | --- |
| OpenTTD | openttd.org / GitHub (GPL-2.0), offizielle Linux-Builds | SDL2-Software (oder OpenGL) | bester Kandidat: Software-Blitter über virtuelles SDL2 |
| SuperTux | GitHub (GPL-3.0), AppImage | OpenGL oder SDL-Renderer (`--renderer sdl`) | Kandidat mit SDL-Renderer |
| OpenRCT2, Cave Story (NXEngine-evo), Hurrican, Abuse | GitHub (GPL) | SDL2 (Software/Renderer) | Kandidaten, Bibliotheken mitliefern |
| Neverball, SuperTuxKart, Xonotic, 0 A.D. | GitHub/Ubuntu | OpenGL | erst mit ps5-opengl |
| Godot-Exporte (itch.io „Linux“-Uploads) | itch.io | GL/Vulkan, X11 direkt | erst mit GL und X11-/Wayland-Ersatz; nicht in Reichweite |
| itch.io-Spiele mit SDL2 (z. B. Pico-8-Exporte, Love2D-AppImages) | itch.io | SDL2 + GL | einzeln prüfen: `linux-abi-coverage.py` auf das Binary |

## Stand

Stufen: Implementiert · Unter Linux getestet · Für PS5 kompiliert · Auf PS5 gestartet · Gameplay verifiziert ·
Multiplayer verifiziert. Keine Konsole in dieser Umgebung: nichts ist auf der PS5 gestartet.

| Teil | Stufe | Nachweis / was fehlt |
| --- | --- | --- |
| ELF-Loader, Linux-ABI, C/C++-Programme | Unter Linux getestet · Für PS5 kompiliert | `make -C native linux-test`; `AKENO_LINUX=1 bash ps5/build.sh` |
| glibc-Funktionen echter Spiele (`linux_libc_games.c`) | Unter Linux getestet · Für PS5 kompiliert | `tests/linux/games.c`; echte Spiele nicht gestartet (Bibliotheken fehlen) |
| Virtuelles SDL2 | Unter Linux getestet · Für PS5 kompiliert | `tests/linux/sdl2.c` (offscreen-Video, Dummy-Audio); PS5-SDL2-Treiber ungetestet |
| PokeMMO: Zustimmung, eigene ZIP, ROM-Import, Menü | Unter Linux getestet (Unit-Tests) | `make -C native pokemmo-unit`; echter Download nicht möglich (pokemmo.com gesperrt) |
| PokeMMO: Start | Implementiert | braucht OpenGL (`AKENO_LINUX_GL`, ps5-opengl) – nicht in diesem Build |
| PokeMMO: Multiplayer | – | nur über PokeMMOs Server mit dem Konto des Spielers; nicht verifiziert |
| Schalter | `AKENO_LINUX=0` (Standard) / `1` in `ps5/build.sh`; `LINUX=0/1` im Host-Makefile | Hub startet ohne Runtime-Initialisierung |

Dieser Abschnitt wird mit jedem Meilenstein aktualisiert.
