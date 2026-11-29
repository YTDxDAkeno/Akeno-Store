# Java-Runtime (JAR-Spiele im Akeno-Titel)

Stand: 29.11.2026 (01.006.000). Stufen: **Implementiert** · **Unter Linux getestet** · **Für PS5
kompiliert** · **Auf PS5 gestartet** · **Gameplay verifiziert** · **Multiplayer verifiziert**.
Nichts in diesem Dokument lief bisher auf einer Konsole. Abschnitte 1–5: Stand 01.005.000;
Abschnitte 6–8: neu in 01.006.000.

| Teil | Stufe |
| --- | --- |
| Spielseite `native/src/runtime/java.{hpp,cpp}`: Manifest, JAR-Prüfung, Startplan, Java-Version aus der Class-Datei, Profile | Implementiert · Unter Linux getestet (`make test`) · Für PS5 kompiliert |
| Backend `native/src/play/java_backend.cpp` (`AKENO_WITH_JAVA`) auf dem Host (JVM des JDK 21 per dlopen) | Unter Linux getestet (`make java-test` 15/15) |
| **HotSpot + Kern-Natives für die PS5, unter Linux gebaut** (`native/tools/java.sh`, Abschnitt 6) | Implementiert · **Für PS5 kompiliert und gelinkt** (`AKENO_JAVA=1 bash ps5/build.sh`: eboot signiert, `check-module.py` ok) · Auf PS5 gestartet: **nein** |
| java.home/user.dir konfigurierbar (Akeno-Patch `native/tools/java-patches/0001-…`) | Implementiert · Für PS5 kompiliert · auf der Konsole ungeprüft |
| Komponente `jvm` (Klassenbibliothek aus ProsperoCraft `PPSA99874`) | eingetragen; Download auf der Konsole ungetestet; **Versionsabgleich mit Akenos VM offen** (6.4) |
| Mindustry (Arc/SDL2) über Akenos JVM-Pfad | Unter Linux getestet (Engine startet, Xvfb/llvmpipe) · PS5: blockiert (Natives, Abschnitt 7) |
| Shattered Pixel Dungeon (libGDX/LWJGL 3) über Akenos JVM-Pfad | Unter Linux getestet (Fenster, GL, OpenAL, Controller-Manager) · PS5: blockiert (Natives) |
| LWJGL 3 / libGDX / Arc-Natives für die PS5 | nur geplant (Abschnitt 7) |
| Standard-Build | `AKENO_JAVA=0`; Runtime-Status `java` bleibt **Geplant**, bis ein Konsolenstart gelingt |

## 1. Befund: wie der PS5-Port die JVM einbettet

Quellen: `ps5-java25-homebrew` (OpenJDK-25-Port, GPL-2.0 mit Classpath-Ausnahme) und
`ProsperoCraft` (Verbraucher). Pfade relativ zu `Development/` bzw. zum ProsperoCraft-Repo.

1. **HotSpot ist statisch im eboot.** `tools/package_java25_jni.py:82` fasst alle Objektdateien von
   `libjvm` mit `ld.lld -r` zu `embedded-jvm.o` zusammen (`tools/java25_embedded_hotspot.py:9-25`
   benennt die Konstruktoren in `.data.rel.ro.jvm_init_array` um, damit sie erst laufen, wenn die
   App sie aufruft). `package_java25_jni.py:250-253` linkt das mit libc, libc++ und den
   `--wrap`-Hüllen für malloc/pthread_create/exit/open in die App. Es gibt **kein libjvm-PRX**.
2. **Die JDK-Natives (java, zip, jimage, net, nio, verify) sind ebenfalls eingebaut**
   (`tools/java25_builtin_runtime.py:22`); `__dlopen`/`__dlsym` sind eine erzeugte Nachschlagetabelle
   über diese eingebauten Bibliotheken, „not a loader for arbitrary ELF modules“
   (`java25_builtin_runtime.py:3-4`). `package_java25_jni.py:164-167` kopiert die `.so`-Dateien nur als
   Pfadidentität nach `assets/java25/lib/`.
3. **Dateien im Titel:** `assets/java25/` mit `lib/modules` (jimage), `conf/`, `release`,
   `lib/security/cacerts` (nur mit HTTPS), `legal/` (`package_java25_jni.py:151-171`), Lizenzen
   unter `licenses/` (`tools/package_native.py:114-120`: OpenJDK `LICENSE`, `ADDITIONAL_LICENSE_INFO`,
   `ASSEMBLY_EXCEPTION`, `EMBEDDED-RUNTIME-NOTICES.md`).
4. **Java-Home ist fest verdrahtet:** Patch `java25/patches/0010-ps5-embedded-runtime-paths.patch:12-16,36`
   setzt `java.home=/app0/assets/java25`, `dll_dir` und `jvm_path` fest; `0016-…:33` vergleicht den
   jimage-Pfad wörtlich, `0033-…:13` den System-Klassenpfad `/app0/assets/java25/jars/`,
   `0027-…:60` setzt `user.dir=/app0`.
5. **Aufruf:** `java25/probe/startup.cpp:121-176`: jimage-Magie prüfen, dann `JNI_CreateJavaVM` mit
   `-Xint -XX:UseAVX=0 -XX:UseSSE=2 -Xms16m -Xmx128m -XX:CompressedClassSpaceSize=32m -Xshare:off
   -XX:+UseSerialGC -XX:ActiveProcessorCount=2 -XX:-UsePerfData` und den Hooks `vfprintf`, `exit`,
   `abort` (Zeilen 138-157). ProsperoCraft nutzt dieselben Optionen (`client/native/bootstrap.cpp:203`).
6. **Module der ProsperoCraft-Runtime:** java.base, java.compiler, java.desktop, java.management,
   java.naming, java.rmi, java.scripting, java.sql, jdk.httpserver, jdk.jfr, jdk.unsupported,
   jdk.zipfs (`server/26.3.lock.json` → `modules`, verwendet in `tools/package_client_vulkan.py:150-151`).
7. **LWJGL/GLFW/OpenAL/JNA/RADV** sind „resident libraries“: als Objekte in den eboot gelinkt
   (`tools/package_client_vulkan.py:182-226`), Java-seitig über einen eigenen LWJGL-Plattform-JAR
   (`lwjgl-3.4.3-ps5-platform.jar`, Zeile 75), der `__dlopen` auf diese Gruppen aufruft
   (`client/native/lwjgl_resident.c:5-8`). Grafik ist Vulkan (RADV) bzw. Zink.
8. **Desktop-AWT fehlt:** Der Port hat nur ein kopfloses ImageIO-Teilstück
   (README „Development/docs/java25-imageio-raster.md“; „do not imply complete desktop AWT“).

**Folge für Akeno:** Aus dem ProsperoCraft-ZIP lässt sich nur die **Klassenbibliothek** als Datei
übernehmen. Der VM-Code steckt in ProsperoCraft's eboot und ist nicht ablösbar. Akeno muss HotSpot
selbst aus demselben gepinnten Stand bauen und in den eigenen eboot linken. Dann passen jimage und VM
zusammen; ProsperoCraft pinnt den Runtime-Stand in `client/runtime.json` (Commit `db3ac845…`).

Lizenz: OpenJDK GPL-2.0 mit Classpath-Ausnahme, Weitergabe erlaubt mit Quellangebot. Der
entsprechende Quelltext ist das Repo `mateo-cogeanu/ps5-java25-homebrew` (Patches unter
`Development/java25/patches/`, OpenJDK-Stand in `Development/java25/upstream.json`). Akeno übernimmt
die `licenses/` des Titels in `notices/` der Komponente.

## 2. Umsetzung in Akeno

### Komponente `jvm` (`native/src/play/components.cpp`)

`prosperostore:PPSA99874` (signierter ProsperoStore-Eintrag, z. B. 01.000.308, 128.697.374 Bytes,
SHA-256 `e1b48dcb…`), behalten wird `assets/java25/`, Marker `assets/java25/lib/modules`,
Hinweise `licenses/`. Akeno prüft den Download gegen den signierten SHA-256 und legt die Dateien unter
`/data/akeno/runtimes/jvm/<version>/` ab (Installer::finish_component). **Nicht verifiziert:** das
echte ZIP (GitHub-Release-Downloads sind hier gesperrt); das Layout ist aus `package_native.py` und
`package_java25_jni.py` abgeleitet. Die Komponente wird nur geladen, wenn ein Build die Java-Runtime
enthält (`App::play` prüft vorher `runtime_built`).

### Spielseite (`native/src/runtime/java.{hpp,cpp}`)

- `parse_manifest`: Hauptabschnitt mit Fortsetzungszeilen, Main-Class, Class-Path, Add-Opens …
- `inspect_jar`: liest nur Einträge und begrenzt viele Klassen (miniz-Stream): höchste
  Class-File-Version (ohne `META-INF/versions/`), LWJGL, libGDX, Arc-SDL, JavaFX, AWT/Swing-Bezüge,
  gepackte Natives.
- `plan_launch`: JAR (Profil `program`, sonst die einzige JAR mit Main-Class) oder
  `program = "class:<Hauptklasse>"`; Klassenpfad wie `java -jar` (das JDK liest `Class-Path` selbst);
  `user.home` und `java.io.tmpdir` im Spielstandsordner; auf der Konsole die Optionen des Ports
  (`console_options`, Heap je Spiel); Argumente über `split_wine_arguments`; Arbeitsordner = Ordner der
  JAR. Pfade außerhalb des Spielordners und ungültige Klassennamen werden abgelehnt.
- `play_blocker`: Java-Version zu neu, JavaFX, und auf der Konsole AWT/Swing, Arc-SDL, LWJGL/libGDX,
  gepackte Natives, jeweils mit deutscher Begründung.

### Backend (`native/src/play/java_backend.cpp`, `AKENO_WITH_JAVA`)

Ablauf wie der OpenJDK-Launcher (`libjli/java.c`): VM auf eigenem Thread (8 MiB Stack), Hauptklasse
über `sun.launcher.LauncherHelper.checkAndLoadMain` (JAR-Modus wertet Manifest-Attribute aus), `static
main(String[])`, danach `DetachCurrentThread` und `DestroyJavaVM` (wartet auf Nicht-Daemon-Threads),
Exit-Code 1 bei Ausnahme. fd 1 und 2 laufen während des Spiels in eine Pipe; jede Zeile geht nach
`<saves>/java.log` und ins Akeno-Protokoll (`[java] …`), HotSpot-Meldungen über den `vfprintf`-Hook
(`[jvm] …`). `System.exit` landet im `exit`-Hook: Ausgabe leeren, dann wie `main()` zurück zum Hub
(bei Start aus dem Hub) bzw. zum Home-Bildschirm.

- Host: `dlopen(<JDK>/lib/server/libjvm.so)`; JDK aus `AKENO_JAVA_HOME` oder dem, das `javac`
  im PATH findet (Makefile `JAVA_HOME_DIR`).
- Konsole: `AKENO_JAVA_EMBEDDED` nimmt `JNI_CreateJavaVM` aus dem eboot, Java-Home ist der Pfad der
  Komponente. Ohne eingebettete VM meldet der Start einen klaren Fehler.

### Profile Mindustry und Stendhal (nur offizielle Downloads)

| | Mindustry | Stendhal |
| --- | --- | --- |
| Download | `https://github.com/Anuken/Mindustry/releases/latest/download/Mindustry.jar` (Asset-Name aus `desktop/build.gradle:58`, README.md:71) | `https://arianne-project.org/download/stendhal.zip` (README.md:42) |
| Start | `Mindustry.jar`, Main-Class `mindustry.desktop.DesktopLauncher` (`desktop/build.gradle:3,61`) | `stendhal-starter.jar` (README.md:52) |
| Java | 17 (README.md:23) | 8+ |
| Grafik/Ton | Arc mit SDL2-Backend: `libsdl-arc64.so` mit GLEW/OpenGL (Arc `backends/backend-sdl/build.gradle:84-98`, `SDL.java:113-128`), `libarc64.so` mit SoLoud/miniaudio (`arc-core/build.gradle:68-90`) | Swing/AWT (`src/games/stendhal/client/stendhal.java:20-30`) |
| Host | startbar, sobald die Dateien liegen (nicht ausprobiert: Release-Downloads hier gesperrt) | startbar mit dem Desktop-JDK (nicht ausprobiert) |
| PS5 | blockiert: Arc-Natives für die PS5 bauen (SDL2 vorhanden, OpenGL über ps5-opengl aus `native/tools/opengl.sh`), Arcs `SharedLibraryLoader` auf eingebaute Bibliotheken umstellen | blockiert: kein Desktop-AWT im Port; Alternative ist der offizielle Web-Client über die HTML5-Runtime (online) |

Die Profile liegen in `java::known_games()`; `make_profile` erzeugt das Startprofil. Beide Anbieter
veröffentlichen keine Prüfsumme. Der Download-Ablauf (Bibliotheks-Installer mit HTTPS und
Größenangabe wie bei itch.io) ist **noch nicht verdrahtet**, weil Größe und Inhalt der Archive hier
nicht abrufbar waren; offen ist auch, ob `stendhal.zip` einen Oberordner hat.

**libGDX/LWJGL3-Spiele:** brauchen LWJGL-Natives (lwjgl, glfw, openal, stb) als eingebaute
Bibliotheken plus OpenGL. ProsperoCraft hat LWJGL 3.4.3 mit GLFW für Vulkan/Zink; ein OpenGL-Weg
über ps5-opengl wäre neu. Natives im JAR (`.so`) kann der Port grundsätzlich nicht nachladen.

## 3. Tests und Ergebnisse

- `make -C native test`: enthält `akeno-java-tests` (Manifest, Class-Path-Grenzen, JAR-Prüfung mit
  synthetischen JARs, Startplan Host/Konsole, Blocker, Profile, Registry/Komponente).
- `make -C native java-test`: baut Akeno mit `JAVA=1` nach `build/host-java`, übersetzt
  `tests/java/src/` mit `javac --release 17`, legt Profile in einem temporären Datenordner an und
  startet `akeno --play=<id>`: Ausgabe in `java.log` und im Akeno-Protokoll, Argumente, Class-Path der
  Manifest-Datei, `user.home` = Spielstände, Warten auf Nicht-Daemon-Threads, `System.exit(7)` über den
  Hook, Ausnahme → Code 1, fehlende JAR → klare Fehlermeldung und Rückkehr in den Hub.
  **Ergebnis 29.11.2026: 15 von 15 Prüfungen bestanden** (OpenJDK 21.0.13 des Hosts, im Akeno-Prozess).
- PS5: `java.cpp` und `components.cpp` sind Teil jedes PS5-Builds (kompiliert). `java_backend.cpp`
  kompiliert mit `ps5-c++ -DAKENO_WITH_JAVA -DAKENO_JAVA_EMBEDDED`; einzig `JNI_CreateJavaVM` bleibt
  offen. **PS5 ungetestet.**

## 4. Was fehlt (Blocker) und Aufwand

1. **HotSpot für Akenos eboot bauen** (`native/tools/java.sh`, noch nicht vorhanden): OpenJDK-Stand
   aus `java25/upstream.json`, 154 Patches, Boot-JDK 25, LLVM/LLD 22. Die Werkzeuge des Ports sind auf
   macOS festgelegt (`/opt/homebrew/opt/llvm`, `brew --prefix lld`, `gmake`), müssen also für Linux
   umgeschrieben werden. Danach `embedded-jvm.o`, die eingebauten Natives und die `--wrap`-Liste in
   `ps5/tools/ps5-link` übernehmen. Aufwand: 3-6 Arbeitstage plus Konsolentests.
2. **Java-Home konfigurierbar machen:** ein zusätzlicher Akeno-Patch auf 0010/0016/0033/0027, der den
   festen `/app0/assets/java25`-Pfad durch einen vor `JNI_CreateJavaVM` gesetzten Pfad ersetzt
   (Komponente unter `/data/akeno/runtimes/jvm/<version>`), und `user.dir` = Arbeitsordner. Klein (1 Tag),
   aber nur mit Konsole prüfbar.
3. **Grafik/Eingabe für Spiele:** Arc-Natives (Mindustry) bzw. LWJGL-OpenGL-Natives gegen ps5-opengl;
   DualSense über SDL2 kommt mit Arc/SDL. 1-2 Wochen je Engine-Familie.
4. **AWT/Swing (Stendhal):** ein Desktop-Toolkit für die PS5 ist ein eigenes Großprojekt; nicht geplant.
5. Download-Verdrahtung der Profile im Bibliotheks-Installer (Größe/Archivlayout prüfen): 0,5 Tage.

## 5. Test auf der Konsole (sobald 1 und 2 erledigt sind)

1. Akeno mit `AKENO_WITH_JAVA=1 AKENO_JAVA_EMBEDDED=1` und HotSpot bauen (`ps5/build.sh`), installieren.
2. In Akeno ein Java-Spiel öffnen: die Komponente „Java-Klassenbibliothek“ lädt einmalig (≈ 129 MB)
   und liegt danach unter `/data/akeno/runtimes/jvm/<version>/` mit `notices/licenses/`.
3. Einen Test-JAR (z. B. `tests/java/src` mit `--release 17` gebaut) nach `/data/akeno/import` kopieren,
   in die Bibliothek übernehmen und starten.
4. Prüfen: `/data/akeno/library/<id>/saves/java.log` enthält die Ausgaben, das Akeno-Protokoll
   `[java]`-Zeilen; nach Spielende kehrt Akeno in den Hub zurück; `hs_err_*.log` im Spielstandsordner
   bei einem VM-Absturz.

## 6. 01.006.000: die PS5-JVM unter Linux bauen (`native/tools/java.sh`)

```
native/tools/java.sh fetch       # Port + OpenJDK gepinnt, 154 Port-Patches + Akeno-Patch
native/tools/java.sh configure   # x86_64-sie-ps5, Konfiguration ps5-akeno
BUILD_JOBS=2 native/tools/java.sh build    # make hotspot java.base-java java.base-libs (Stunden)
native/tools/java.sh archive     # native/build/java/ps5/lib/*.a, include/jni.h, Lizenzen, SOURCES
AKENO_JAVA=1 bash ps5/build.sh   # eboot mit eingebetteter JVM (ruft java.sh all, falls nötig)
```

### 6.1 Quellen (gepinnt)

| Quelle | Stand | Lizenz |
| --- | --- | --- |
| `github.com/mateo-cogeanu/ps5-java25-homebrew` | `95fb41d8a11b7f0b66450b75ac6e17d095a1189f` (Patches `Development/java25/patches/`) | GPL-2.0 + Classpath Exception |
| `github.com/freebsd/openjdk` | `b219cdec88ca2e165711f63b8158ab78303facc8` = `jdk-25.0.4+7-freebsd-1` (gleich `upstream.json` des Ports; wird geprüft) | GPL-2.0 + Classpath Exception |
| Boot-JDK | Ubuntu `openjdk-25-jdk-headless` 25.0.5.1 (`JAVA25_BOOT_JDK`) | – |
| Compiler | clang 18 / Payload-SDK v0.42 (`ps5/tools/fetch-toolchain.sh`), dasselbe SDK wie der Port | – |

Lizenz: der eboot mit `AKENO_JAVA=1` enthält OpenJDK-Code (GPL-2.0 + CPE). `ps5/build.sh` legt
`licenses/openjdk/` (LICENSE, ASSEMBLY_EXCEPTION, ADDITIONAL_LICENSE_INFO, EMBEDDED-RUNTIME-NOTICES.md
und `SOURCES` mit beiden Commits) in den Titel. Der entsprechende Quelltext ist vollständig durch die
Pins, die Port-Patches und `native/tools/java-patches/` bestimmt; vor einer Veröffentlichung muss ein
Quellarchiv (oder ein schriftliches Angebot) mitgegeben werden.

### 6.2 Was sich gegenüber den macOS-Werkzeugen des Ports ändert

- Configure mit denselben Optionen wie `java25_source.py --bootstrap`, aber `BUILD_CC=clang-18`
  (Ubuntu-`cc` ist GCC, OpenJDK verlangt clang) und `llvm-*-18` statt Homebrew;
  `JAVA_TOOL_OPTIONS`/`_JAVA_OPTIONS` werden geleert (das Boot-JDK bricht sonst ab).
- **clang 18 statt 22:** der SDK-Treiber `prospero-clang` hängt bei clang < 20 `crt1.o` an jeden
  Aufruf ohne `-c`, auch an `-E`. OpenJDK erzeugt `SocketOptionRegistry.java` und
  `UnixConstants.java` mit `cc -E -x c`; dann landet `crt1.o` als „C-Quelle“ in der Ausgabe (javac:
  „unmappable character“). Der Wrapper `native/build/java/bin/ps5-cc` setzt bei `-E` `-nostartfiles`.
- `archive` (statt `java25_embedded_hotspot.py`/`java25_builtin_runtime.py`): je Bibliothek ein
  `ld.lld -r`-Objekt; statische Konstruktoren → `.data.rel.ro.jvm_init_array.*`; `JNI_OnLoad` je
  Bibliothek umbenannt; **die gebündelte zlib von libzip wird privat** (Akenos eboot hat zlib schon
  aus EasyRPG); `dlopen/dlsym/dlclose/dlerror/dladdr` werden **nur in den JVM-Objekten** auf
  `akeno_jvm_*` umbenannt. `native/tools/java-lookup.py` erzeugt die Tabelle der 949 eingebauten
  Funktionen aus den echten Zielobjekten. Der Port ersetzt dafür prozessweit `__dlopen`; in Akeno
  behalten Hub, Wine- und Linux-Runtime den normalen Lader.
- POSIX-Funktionen, die Akenos Titel-Runtime nicht hat (getaddrinfo/getnameinfo, getpw*_r,
  getgr*_r, pipe2, umask, times, getloadavg, closefrom, fchmodat …): nur die acht passenden Glieder
  der SDK-`libc.a` (`libakeno-jvm-libc.a`); wo `libps5runtime.a` eine eigene Fassung hat (fork,
  openat, readlink, unlinkat, pathconf, getpwuid), werden die SDK-Fassungen schwach, Akenos gewinnt.
- `ps5/tools/ps5-link` mit `PS5_LINK_JVM=1`: Bereich `__jvm_init_array_start/_end` im Layout (wie
  `package_java_lts_probe.py`), `--defsym …=0` für die zwei schwachen optionalen Hooks
  (`collector_func_load`, `JVM_PS5ScopedBuiltinHandle`; beim Port `absent_callbacks`).
- `java_backend.cpp` (eingebettet): führt die gestuften Konstruktoren **einmal beim ersten
  Java-Start** aus (nie beim Hub-Start), setzt `AKENO_JVM_HOME`/`AKENO_JVM_USER_DIR`, dann
  `JNI_CreateJavaVM`. `System.exit` meldet dem Guard ein sauberes Ende (`guard::mark_clean_exit`).

**Ergebnis 29.11.2026:** `java.sh build` und `archive` ok (`libakeno-jvm.a` 58 MB, `libakeno-jdk.a`
1 MB, `libakeno-jvm-libc.a`); `AKENO_JAVA=1 bash ps5/build.sh` linkt, konvertiert, signiert
(`integrity: valid`, `check-module.py` ok); `JNI_CreateJavaVM` und `akeno_jvm_dlopen` liegen im eboot
(31,5 MB). JVM-Merkmale wie beim Port (`server`; gestartet wird mit `-Xint` und SerialGC aus
`console_options`). **Stufe: Für PS5 kompiliert.** Auf einer Konsole lief nichts.

### 6.3 java.home konfigurierbar (Akeno-Patch 0001)

`native/tools/java-patches/0001-akeno-configurable-java-home.patch` auf die Port-Patches 0010, 0016,
0027 und 0033: `os::init_system_properties_values`, `os::jvm_path`, die jimage-Identitätsprüfung in
`classLoader.cpp` und die JAR-Ausnahme in `URLClassPath.java` nehmen `AKENO_JVM_HOME` (absolut) statt
`/app0/assets/java25`; `user.dir` nimmt `AKENO_JVM_USER_DIR` statt `/app0`. Ohne die Variablen gilt
das Port-Layout. Akeno setzt sie auf `/data/akeno/runtimes/jvm/<version>/` bzw. den Arbeitsordner.

### 6.4 Java-Version und Klassenbibliothek

- Die Version kommt aus der JAR: höchste Class-File-Major-Version (`inspect_jar`, ohne
  `META-INF/versions/`), Java = Major − 44. Die PS5-Runtime ist Java 25 (Major 69): alles bis Java 25
  läuft auf ihr; Neueres meldet „Das Spiel braucht Java N, die Runtime hat Java 25“. Weitere VMs
  (17/21 aus `java25/lts` des Ports) sind nicht gebaut, eine Auswahl ist daher nicht nötig.
- **Offen (Risiko):** die Komponente `jvm` stammt aus ProsperoCraft (Port-Stand `db3ac845…` laut
  `client/runtime.json`), Akenos VM aus `95fb41d`. VM und `lib/modules` müssen zusammenpassen.
  Nächster Schritt: das Klassenabbild selbst bauen (jlink mit der Modulliste aus Abschnitt 1.6) und
  als eigene Akeno-Komponente mit Quellangebot veröffentlichen, oder die Pins angleichen.

### 6.5 Spiele auf dem Host über Akenos JVM-Pfad (`native/tests/java/games.sh`)

`bash tests/java/games.sh build/host-java/akeno <Ordner mit den JARs>` legt Profile an und startet
`akeno --play=<id>` unter Xvfb (Mesa llvmpipe), JDK 21 im Akeno-Prozess. Die JARs sind die
offiziellen Release-Dateien der Entwickler (nicht im Repo, nicht weitergegeben).

| Spiel | Quelle | Ergebnis Linux (29.11.2026) | Was die PS5 braucht |
| --- | --- | --- | --- |
| Mindustry 160.8 (Arc, SDL2) | `Anuken/Mindustry` Release `Mindustry.jar` (SHA-256 `6dd6da92…`), GPL-3.0 | startet: GL 4.5 llvmpipe, „Total time to load 7579ms“, Serverliste geladen; Audio-Ausnahme ohne Soundkarte | `sdl-arc` (SDL2 + GL über ps5-opengl), `arc` (SoLoud → SDL-Audio), `arc-freetype`; Arcs `SharedLibraryLoader` auf eingebaute Gruppen; Steam-Natives (`frogworks`, `sdkencryptedappticket`) weglassen |
| Shattered Pixel Dungeon 4.0.3 (libGDX, LWJGL 3) | `00-Evan/shattered-pixel-dungeon` Release `ShatteredPD-v4.0.3-Java.jar` (SHA-256 `0976b886…`), GPL-3.0 | startet: GLFW-Fenster, OpenAL Soft geladen, gdx-controllers aktiv | `lwjgl`, `glfw` (→ SDL), `opengl`, `openal`, `stb`, `jemalloc` (oder System-Allocator), `gdx64`; LWJGL-Plattform-JAR mit eingebauten Gruppen |

„Startet“ heißt: die Engine kam im Akeno-Prozess hoch; Spielbarkeit wurde nicht geprüft.

## 7. Plan: Spiel-Natives auf der PS5 (LWJGL 3, libGDX, Arc)

Grundsatz: eine JAR kann keine `.so` nachladen. Jede Native-Bibliothek eines Spiels wird für
`x86_64-sie-ps5` gebaut und als Gruppe in die Lookup-Tabelle aufgenommen (`java-lookup.py` nimmt
weitere `NAME=OBJEKT`-Gruppen); `System.loadLibrary("lwjgl")` findet dann `liblwjgl.so` dort.

1. **JNI** (vorhanden): `JNI_OnLoad_<name>` je Gruppe, `dlsym` über die Tabelle. Die Lader der Engines
   (LWJGL `Library.loadSystem`, gdx/Arc `SharedLibraryLoader`) entpacken und prüfen Dateien; dafür
   braucht es eine kleine Plattform-JAR wie ProsperoCraft's `lwjgl-…-ps5-platform.jar`.
2. **GLFW → SDL:** kein eigenes Fenstersystem, sondern eine GLFW-API-Schicht über
   `native/src/play/host/akeno_host.h` (`akeno_host_window_open` mit GL, `akeno_host_gl_proc` =
   `SDL_GL_GetProcAddress`, `akeno_host_present_gl`, `akeno_host_poll`). GL-Kontext über SDLs Treiber
   `ps5gl` (OpenGL-Agent, `AKENO_GL=1`); kein eigenes GL.
3. **OpenGL:** LWJGL `GL.createCapabilities` holt Funktionszeiger über `glfwGetProcAddress` →
   `akeno_host_gl_proc`.
4. **OpenAL Soft** mit SDL2-Backend, Ausgabe über `akeno_host_audio_*`; Arc: SoLoud mit SDL-Backend.
5. **Controller:** SDL GameController über `akeno_host_controller()`; `glfwGetGamepadState` aus
   SDL-Zuständen; gdx-controllers mit SDL-Backend.
6. **Netz:** `libnet`/`libnio` sind eingebaut (die Port-Tests meldeten Netz/LAN/DNS auf der Konsole
   als bestanden); `getaddrinfo` kommt aus der SDK-libc (6.2).

Aufwand: LWJGL-Kern + GLFW-Schicht + OpenAL ≈ 1–2 Wochen; Arc (sdl-arc, arc, freetype) ≈ 1 Woche;
sinnvoll erst, wenn die JVM auf der Konsole startet.

## 8. Konsolentest für 01.006.000 (nur mit Zustimmung des Nutzers)

1. `AKENO_JAVA=1 bash ps5/build.sh` (baut bei Bedarf `native/tools/java.sh all`), installieren.
2. Der Hub muss normal starten, auch ohne Komponente (die JVM wird erst im Spielmodus berührt).
3. Komponente „Java-Klassenbibliothek“ laden lassen; danach muss
   `/data/akeno/runtimes/jvm/<version>/lib/modules` existieren.
4. Test-JAR aus `tests/java/src` (`javac --release 17`) importieren und starten.
5. Prüfen: Akeno-Protokoll `[java] N JVM constructors run`, `[java] VM embedded`, `[jvm]`-Zeilen;
   `saves/java.log` mit „hello from“; Rückkehr in den Hub; bei Absturz `hs_err_*.log` im Spielstand.
   „Unable to resolve the boot image path“ oder ein jimage-Fehler deutet auf den Versionsunterschied
   VM ↔ Klassenbibliothek (6.4).
