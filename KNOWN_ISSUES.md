# Bekannte Einschränkungen

- **Schwarzes Bild im Spielmodus (`01.006.000`):** behoben in `01.006.001` (Startbildschirm wurde nicht
  ausgeblendet); auf der Konsole noch nicht bestätigt. Bleibt es schwarz, zeigen die
  `[play] heartbeat`- und `[easyrpg]`-Zeilen in `akeno.log`, ob das Spiel Bilder liefert.
- **RPG Maker stürzt nach der Pfadprüfung ab (`01.006.003`):** wahrscheinliche Ursache gefunden – der
  Player las auf der PS5 `getenv("HOME")` ohne Prüfung (ein Titel hat kein `HOME`). Behoben mit
  `player-ps5-platform.patch` und `HOME` im Spielmodus; auf der Konsole noch nicht bestätigt. Stürzt es
  weiter ab, nennt die letzte `[play] easyrpg stage:`-Zeile in `akeno.log` die Stelle, und der nächste
  Start läuft einmal ohne Ton ([docs/runtimes/easyrpg.md](docs/runtimes/easyrpg.md)).
- **Konsolentest:** Der `01.005.000`-Build ohne Windows-Runtime startet auf der PS5 und lädt alle
  Kataloge (29. November 2026). Alles Neue in `01.006.000` und der Standard-Build mit Windows-Runtime
  sind auf der Konsole ungeprüft.
- **Optionale Runtimes sind im Standard-Build aus:** Linux/PokeMMO, OpenGL, HTML5 und Java kommen nur
  mit `AKENO_LINUX=1`, `AKENO_GL=1`, `AKENO_HTML5=1`, `AKENO_JAVA=1` in den Build (Test-ZIP). Spielmodus, Kacheln, alle Runtimes und der itch.io-Store sind auf der Konsole
  unbestätigt ([Testplan](INSTALLATION.md#erster-test-auf-der-ps5)).
- **Windows-Runtime:** Das eboot liegt mit eingebautem Wine oberhalb von 4 GiB; ob der Hub so startet,
  ist ungeprüft (Ausweichbuild: `AKENO_WINE=0 bash ps5/build.sh`). Den Wine-Präfix legt Akeno jetzt
  selbst an (ohne wineboot/PC; unter Linux getestet, auf der Konsole ungeprüft). Prospero Wins
  Rechte-Helfer fehlt; bei `lstat`-EPERM auf `/data` legt Akeno das Präfix nach `/download0`, die
  Spieldateien bleiben aber unter `/data`. Inno-Setup-Installer, MSI-Custom-Actions, DirectInput-Pads,
  DXVK und 7z/RAR fehlen ([docs/runtimes/windows.md](docs/runtimes/windows.md)).
- **Spielbar sind nur** native PS5-Titel, RPG Maker 2000/2003 und – sobald auf der Konsole bestätigt –
  Windows- und Linux-Programme ohne OpenGL. Java, HTML5, RPG Maker XP/VX/Ace, Godot, Unity, Ren'Py und
  .NET sind „Geplant" (siehe [STATUS.md](STATUS.md)).
- **RPG Maker XP/VX/Ace (mkxp-z):** nur in Builds mit `AKENO_GL=1 AKENO_MKXPZ=1`, auf der Konsole
  noch nie gestartet. Kein Win32API (Platzhalter aus `rgss_compat.rb`), MIDI stumm (kein FluidSynth),
  HTTP aus Spielen schlägt fehl, nur eine Auswahl der Ruby-Standardbibliothek
  ([docs/runtimes/mkxp-z.md](docs/runtimes/mkxp-z.md)).
- **RPG-Maker-Runtime:** Die Zeichensatz-Erkennung ist heuristisch (`[EasyRPG] Encoding=932` in
  `RPG_RT.ini` erzwingt sie); die RTP muss selbst nach `/data/akeno/rtp/2000` bzw. `/2003` kopiert werden.
- **itch.io-Store:** Keine offizielle Schnittstelle liefert den kompletten Katalog; Akeno blättert die
  Feeds seitenweise. Ohne Konto keine echte Suche (Tag-Feeds als Ersatz). Bewertungen, Screenshots und
  lange Beschreibungen liefert die API nicht. Größen/Versionen nur mit Konto. Preise ohne Währung. Nur
  ZIP-Dateien installierbar. Die QR-Anmeldung (OAuth) braucht eine bei itch.io registrierte und
  freigegebene Akeno-App und ist bis dahin aus; die Kopplung per Handy funktioniert ohne.
- **itch.io:** Downloads brauchen den eigenen API-Schlüssel; mit einem echten Schlüssel ist der Ablauf
  noch nicht getestet. itch.io veröffentlicht keine SHA-256-Werte; geprüft wird die von itch.io genannte
  Größe.
- **Große Installationen sind langsam.** Die Konsole drosselt Schreibzugriffe eines Titels nach einigen
  hundert MB auf rund 2 MB/s. ProsperoStore lagert das Entpacken in einen Loader-Worker aus; Akeno
  entpackt noch im eigenen Prozess.
- **Kachel sofort aus dem Hauptmenü entfernen** (Deinstallation): Akeno ruft jetzt wie ProsperoStore
  `sceAppInstUtilAppUnInstall` aus einem eigenen Loader-Payload auf (`akeno-unregister.elf`, nur für Titel,
  deren Ordner schon weg ist, nie für Akeno selbst) und nimmt die Kacheln eines deinstallierten
  Bibliotheksspiels mit. Auf der Konsole ungeprüft; schlägt der Aufruf fehl, verschwindet die Kachel wie
  bisher erst beim nächsten ShadowMountPlus-Scan (`launch/unregister.log`). Siehe [docs/stability.md](docs/stability.md).
- **Start aus einer Kachel, während Akeno läuft:** Der Payload beendet Akeno (Hub oder Spielmodus) zuerst,
  übergibt die Spiel-ID per Datei und meldet den Wechsel dem Absturzschutz (`launch/switch.txt`); auf der
  Konsole nicht geprüft. Ein laufender Download im Hub wird dabei abgebrochen.
- **Absturzschutz:** Zwei Fehlstarts in Folge (unsauberes Ende innerhalb der ersten 60 s) schalten eine
  Runtime ab. Hänger *später* im Spiel erkennt er nicht, weil Schließen per PS-Taste normal ist.
- **Eigene Originale für Ports:** Xbox-/Xbox-360-Images (`iso`/`stfs`-Slots im RecompStore-Profil) kann
  Akeno noch nicht entpacken; ROMs und GameCube-Images legt es selbst ab ([docs/recomp.md](docs/recomp.md)).
- **GOG, Epic** sind Entdecken-Einträge: ihre Spiele brauchen Akenos Windows-Runtime und ein Konto.
- **Downloads** laufen nacheinander; Pausieren gibt es nicht (Abbrechen und erneut starten setzt nicht
  fort, nur ein unterbrochener Versuch innerhalb desselben Auftrags).
- **GitHub-API-Limit.** RecompStore- und GitHub-Installationen lösen Assets über die öffentliche
  GitHub-API auf (60 Anfragen pro Stunde und IP).
- **Datei-Images.** `.ffpkg`/`.ffpfsc`-Listungen werden angezeigt, aber nicht installiert.
- **Sprache.** Die Oberfläche ist Deutsch; Katalogtexte erscheinen in der Sprache der Entwickler.
- **Bildschirmtastatur** ist Akenos eigene; das System-IME wird nicht verwendet.
- **LÖVE / Ren'Py** laufen nur auf dem Linux-Host (`LOVE=1`, `RENPY=1`); im PS5-Build fehlen sie noch.
  LÖVE-Spiele für 0.10 und älter sowie Ren'Py 6/7 (Python 2.7) werden erkannt, aber als nicht spielbar
  gemeldet. Ren'Pys Testfall `good_end` überschreitet auf dem Host (Software-GL) die 2-s-Grenze von
  `testcases.rpy`; `bad_end` läuft durch.
- **Godot**: Version wird aus dem PCK-Kopf gelesen, eine eigene PS5-Vorlage gibt es noch nicht.
