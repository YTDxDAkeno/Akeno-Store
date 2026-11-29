# Bekannte Einschränkungen

- **Konsolentest von `01.005.000` läuft.** Der Build ohne Windows-Runtime startet auf der PS5 und lädt
  alle Kataloge (29. November 2026). Der Standard-Build mit Windows-Runtime ist auf der Konsole ungeprüft. Spielmodus, Kacheln, alle Runtimes und der itch.io-Store sind auf der Konsole
  unbestätigt ([Testplan](INSTALLATION.md#erster-test-auf-der-ps5)).
- **Windows-Runtime:** Das eboot liegt mit eingebautem Wine oberhalb von 4 GiB; ob der Hub so startet,
  ist ungeprüft (Ausweichbuild: `AKENO_WINE=0 bash ps5/build.sh`). Der Wine-Prefix muss am PC erzeugt
  werden (`wineboot` läuft nicht auf der Konsole). Prospero Wins Rechte-Helfer fehlt; Wine kann an den
  Rechten unter `/data` scheitern.
- **Spielbar sind nur** native PS5-Titel, RPG Maker 2000/2003 und – sobald auf der Konsole bestätigt –
  Windows- und Linux-Programme ohne OpenGL. Java, HTML5, RPG Maker XP/VX/Ace, Godot, Unity, Ren'Py und
  .NET sind „Geplant" (siehe [STATUS.md](STATUS.md)).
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
- **Deinstallation entfernt die Hauptmenü-Kachel nicht sofort.** ProsperoStore ruft dafür
  `sceAppInstUtilAppUnInstall` aus einem Loader-Worker auf; Akeno entfernt nur den Ordner. Die Kachel
  verschwindet, wenn ShadowMountPlus neu scannt.

- **Start aus einer Kachel, während Akeno läuft:** Der Payload beendet Akeno jetzt zuerst und übergibt
  die Spiel-ID per Datei; auf der Konsole nicht geprüft.
- **GOG, Epic** sind Entdecken-Einträge: ihre Spiele brauchen Akenos Windows-Runtime und ein Konto.
- **Downloads** laufen nacheinander; Pausieren gibt es nicht (Abbrechen und erneut starten setzt nicht
  fort, nur ein unterbrochener Versuch innerhalb desselben Auftrags).
- **GitHub-API-Limit.** RecompStore- und GitHub-Installationen lösen Assets über die öffentliche
  GitHub-API auf (60 Anfragen pro Stunde und IP).
- **Datei-Images.** `.ffpkg`/`.ffpfsc`-Listungen werden angezeigt, aber nicht installiert.
- **Sprache.** Die Oberfläche ist Deutsch; Katalogtexte erscheinen in der Sprache der Entwickler.
- **Bildschirmtastatur** ist Akenos eigene; das System-IME wird nicht verwendet.
