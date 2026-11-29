# Java-Runtime (JAR-Spiele im Akeno-Titel)

Stand: 29.11.2026. Stufen in diesem Dokument: **kompiliert** (baut fehlerfrei), **Host getestet**
(läuft auf dem Linux-PC mit echten Daten), **PS5 ungetestet** (nichts davon lief auf einer Konsole).

| Teil | Stand |
| --- | --- |
| Spielseite `native/src/runtime/java.{hpp,cpp}`: Manifest, JAR-Prüfung, Startplan, Mindustry/Stendhal-Profile | kompiliert (Host + PS5), Host getestet (`make test`, 118 Prüfungen) |
| Backend `native/src/play/java_backend.cpp` hinter `AKENO_WITH_JAVA` | Host: kompiliert und Host getestet mit der JVM des installierten JDK 21 (`make java-test`); PS5: kompiliert mit `AKENO_JAVA_EMBEDDED`, **nicht gelinkt** (HotSpot fehlt) |
| Komponente `jvm` (Klassenbibliothek aus ProsperoCraft `PPSA99874`) | eingetragen, Layout aus den Paketierskripten abgeleitet, Download auf der Konsole ungetestet |
| Runtime-Status `java` | bleibt **Geplant** in jedem Standard-Build; nur `make JAVA=1` (Host-Testpfad) meldet „Eingebaut“ |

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
