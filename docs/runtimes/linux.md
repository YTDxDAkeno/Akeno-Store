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

## Stand

| Teil | kompiliert | Host getestet | PS5 |
| --- | --- | --- | --- |
| Entwurf und Befunde | – | – | – |

Dieser Abschnitt wird mit jedem Meilenstein aktualisiert.
