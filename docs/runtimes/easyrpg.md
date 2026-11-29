# RPG Maker 2000/2003 in Akeno (EasyRPG Player)

Akeno spielt RPG-Maker-2000/2003-Spiele mit dem eingebauten **EasyRPG Player 0.8.1.1**
(GPL-3.0). Der Player ist in Akenos eigene `eboot.bin` gelinkt und läuft im Spielmodus
(`--play=<id>`): Bild, DualSense und Ton gehören dem Spiel, danach startet Akeno wieder in den
Hub. Gebaut wird alles aus festgeschriebenen Quellen von `native/tools/easyrpg.sh`.

## Stand

Stufen wie in den übrigen Dokumenten: **kompiliert** (baut für Host und PS5), **Host getestet**
(auf dem Linux-Host ausgeführt und geprüft), **PS5 ungetestet** (auf keiner Konsole ausgeführt).

| Bereich | Stand |
| --- | --- |
| OGG-Vorbis- und MP3-Musik, Resampler | kompiliert · Host getestet · PS5 ungetestet |
| Zeichensätze ohne ICU (Japanisch, Koreanisch, Chinesisch, Kyrillisch …) | kompiliert · Host getestet · PS5 ungetestet |
| RTP-Erkennung und -Pfad | kompiliert · Host getestet · PS5 ungetestet |
| DualSense-Belegung | kompiliert · Belegungstabelle Host getestet (ohne echten Controller) · PS5 ungetestet |
| Spielstände: Liste, Sicherung, Löschen | kompiliert · Host getestet (auch in der Oberfläche) · PS5 ungetestet |
| Ganzzahlige Skalierung, kein Mauszeiger auf der Konsole | kompiliert · PS5 ungetestet (auf dem Host nicht aktiv) |

Nichts davon lief bisher auf einer PS5.

## Was sich geändert hat

- **Musik:** libogg 1.3.5 + libvorbis 1.3.7 (OGG Vorbis), libmpg123 1.32.10 (MP3, generischer
  Gleitkomma-Decoder) und der SpeexDSP-1.2.1-Resampler. Vorher spielte der Player nur WAV und
  MIDI; OGG/MP3-Musik blieb stumm. Ohne Resampler liefen Dateien mit 22,05 oder 48 kHz zudem
  falsch schnell, und das Tempo/die Tonhöhe der Spielmusik (50–150 %) wirkte nicht.
- **Zeichensätze:** Die PS5-libc hat weder ICU noch iconv. `akeno_codepage.cpp` wandelt in
  beide Richtungen nach dem WHATWG Encoding Standard; `liblcf-codepage.patch` hängt liblcfs
  Encoder und die Zeichensatz-Erkennung daran (Ansatz nach plutobox' `liblcf-iconv.patch` des
  PS5-EasyRPG-Ports). Vorher lief nur Windows-1252; japanische Spiele zeigten Zeichensalat und
  fanden ihre Dateien mit japanischen Namen nicht.
- **RTP:** Akeno liest `RPG_RT.ini` (FullPackageFlag), die Engine (2000/2003) und die vom Spiel
  genannten Dateien aus `RPG_RT.ldb`, prüft `/data/akeno/rtp/2000` bzw. `/2003` und das Protokoll
  des letzten Starts. Der gefundene RTP-Ordner geht als `--rtp-path` an den Player (vorher wurde
  `/data/akeno/rtp` selbst übergeben, das der Player nicht als RTP erkennt).
- **Controller:** eigene Standardbelegung für den DualSense (`akeno_input_buttons.cpp`, ersetzt
  die Desktop-Belegung des Players). Vorher lagen Kreis und Quadrat beide auf „Abbrechen“, L1/R1
  auf Debug- und FPS-Funktionen.
- **Spielstände:** Liste mit Slot, Datum und Größe im Profilmenü, Sicherung und Löschen mit
  Rückfrage.
- **Konsole:** kein Software-Mauszeiger über dem Spiel; beim ersten Start ganzzahlige Skalierung.
- **Protokoll:** pro Spiel in `/data/akeno/library/<id>/config/EasyRPG-Player.log`.

## Steuerung (DualSense)

Über SDLs Game-Controller-Schnittstelle, die auch Akenos Hub nutzt.

| Taste | Funktion im Spiel |
| --- | --- |
| Kreuz | Bestätigen |
| Kreis | Abbrechen |
| Dreieck | Menü öffnen (RPG Maker öffnet es mit „Abbrechen“) |
| Quadrat | Shift (in Spielen, die es nutzen, z. B. Rennen) |
| L1 / R1 | Seite zurück / vor |
| Steuerkreuz, linker Stick | Bewegen |
| Rechter Stick, L3, R3 | Zifferntasten 1–9, 0 und 5 (für Spiele mit Tastenabfrage) |
| R2 | Schneller Vorlauf (halb/ganz gedrückt) |
| L2 | nicht belegt |
| Options | EasyRPG-Einstellungen (Ton, Bild, Tasten; „&lt;Exit Game&gt;“ beendet das Spiel und kehrt zu Akeno zurück) |
| Create, Touchpad drücken | Zurück zum Titelbild – nur gehalten: der Player zählt drei Sekunden herunter („Restarting in …“), Loslassen bricht ab |

Debug-Funktionen und die FPS-Anzeige liegen nicht auf dem Controller. Die Belegung lässt sich in
den EasyRPG-Einstellungen (Options) ändern; der Player speichert sie in
`/data/akeno/library/<id>/config/config.ini`. Tastatur und Maus bleiben auf dem Host wie bei
EasyRPG üblich.

## RTP (Runtime Package)

Viele RPG-Maker-Spiele nutzen Grafiken und Klänge aus dem RTP, die sie selbst nicht mitbringen.
Akeno liefert das RTP nicht mit: Das Original-RTP darf nur von autorisierten Händlern verbreitet
werden.

Im Profilmenü (Bibliothek → Spiel → Quadrat) zeigt **„RTP: …“** den Zustand:

- **nicht nötig** – `RPG_RT.ini` setzt `FullPackageFlag=1` und nichts fehlt.
- **gefunden** – das RTP der passenden Engine liegt bereit und wird an den Player übergeben.
- **fehlt – so geht's** – das Spiel nennt Dateien, die es nicht hat (z. B. `System/System`,
  `Sound/Cursor1`), oder der Player meldete beim letzten Start fehlende RTP-Dateien. Das Menü
  zeigt, was fehlt und wohin das RTP gehört.
- **prüfen** – kein FullPackageFlag, aber auch keine fehlende Datei erkannt (Dateinamen in
  japanischer Schrift kann Akeno vor dem Start nicht vergleichen; der Player meldet sie dann im
  Protokoll, und Akeno zeigt sie danach an).

So kommt das RTP auf die Konsole:

1. Das kostenlose offizielle RTP von **rpgmakerweb.com** laden (Downloads → „RPG Maker 2000
   RTP“ bzw. „RPG Maker 2003 RTP“). Für japanische Spiele das japanische RTP von Kadokawa.
2. Am PC installieren oder entpacken.
3. Den Inhalt (Ordner `CharSet`, `ChipSet`, `System`, `Sound`, `Music` …) per FTP kopieren nach
   - `/data/akeno/rtp/2000` für RPG-Maker-2000-Spiele,
   - `/data/akeno/rtp/2003` für RPG-Maker-2003-Spiele.
   Ein zusätzlicher Unterordner (z. B. `/data/akeno/rtp/2003/RTP/...`) ist erlaubt; Akeno sucht
   bis zu zwei Ebenen tief.
4. Im RTP-Menü „Erneut prüfen“.

Freie Alternative: **EasyRPG RTP** (https://easyrpg.org/rtp-replacement/, Quellen
github.com/EasyRPG/RTP). Lizenz geprüft: Creative Commons Attribution 4.0 – frei weitergebbar
mit Namensnennung (AUTHORS.md des Pakets). Es ersetzt die Originaldateien durch eigene
Grafiken und Klänge, Spiele sehen damit anders aus. Akeno bündelt oder lädt es nicht
automatisch; wer es nutzen will, entpackt es wie oben in den RTP-Ordner.

## Musik und Ton

| Format | Decoder |
| --- | --- |
| MIDI | FmMidi (eingebaut, wie bisher) |
| WAV | dr_wav (wie bisher) |
| OGG Vorbis | libogg + libvorbis |
| MP3 | libmpg123 |
| Andere Abtastraten, Tempo/Tonhöhe | SpeexDSP-Resampler auf die Ausgaberate |

Nicht enthalten: Opus, FLAC, WMA (der Player meldet WMA als nicht unterstützt), Tracker-Module,
SoundFont-MIDI (FluidSynth/WildMIDI).

## Zeichensätze

Der Player liest den Zeichensatz aus `RPG_RT.ini` (`[EasyRPG] Encoding=`) oder erkennt ihn aus
der Datenbank; Akeno übergibt keinen festen Wert.

| Code-Page | Sprache | Hinweis |
| --- | --- | --- |
| 932 | Japanisch | Shift_JIS als Windows-31J: NEC-Sonderzeichen (①), IBM-Erweiterungen (髙), „～“ als U+FF5E; 0x5C bleibt Backslash (Escape-Zeichen der Nachrichten) |
| 949 | Koreanisch | EUC-KR mit Unified Hangul Code |
| 936 | Chinesisch (vereinfacht) | GBK; vierbytige GB18030-Folgen nicht (nutzt kein RPG-Maker-Spiel) |
| 950 | Chinesisch (traditionell) | Big5 (beim Lesen auch HKSCS) |
| 1250–1258, 874 | Mittel-/Osteuropa, Kyrillisch, Griechisch, Türkisch, Hebräisch, Arabisch, Baltisch, Vietnamesisch, Thai | Windows-Code-Pages |

Erkennung ohne ICU: Akeno dekodiert die Datenbanktexte probeweise und bewertet, wie plausibel
das Ergebnis ist (Kana für Japanisch, KS-X-1001-Hangul für Koreanisch, häufige vereinfachte bzw.
traditionelle Schriftzeichen für Chinesisch, Wörter aus Nicht-ASCII-Buchstaben für Kyrillisch).
Die Kandidaten gehen geordnet an den Player, der zusätzlich prüft, ob Titelbild, Systemgrafik,
Cursor-Ton und Titelmusik unter dem jeweiligen Namen existieren. Windows-1252 bleibt immer der
letzte Kandidat. Nicht darstellbare Zeichen werden beim Schreiben von Spielständen zu „?“.

Tabellen: Index-Dateien des WHATWG Encoding Standard (github.com/whatwg/encoding, Commit
`7d2e3e0`), beim Bauen in C-Arrays umgesetzt; in Quellcode übernommene Teile stehen unter
BSD-3-Clause.

## Spielstände

Im Profilmenü **„Spielstände (n)“**:

- Liste der Slots (`Save01.lsd` … `Save99.lsd` im Spielstand-Ordner des Profils) mit Datum und
  Größe; die ersten acht stehen im Menü, gesichert werden alle.
- **Alle sichern** kopiert jede Datei des Spielstand-Ordners nach
  `/data/akeno/backups/<id>/<JJJJMMTT-hhmmss>/`; eine neue Sicherung überschreibt nie eine alte.
- **Slot wählen → „Endgültig löschen“** löscht einen Slot; die Rückfrage steht auf „Abbrechen“.
- Deinstallieren und „Aus der Bibliothek entfernen“ lassen Spielstände immer stehen.

## Bild

Auf der Konsole öffnet der Player sein Fenster mit `SDL_WINDOW_FULLSCREEN_DESKTOP` und dem
Software-Renderer (die PS5-SDL hat nur diesen). Beim ersten Start schreibt Akeno
`[Video] ScalingMode=integer` in die noch fehlende `config.ini`: 320×240 wird 4-fach auf
1280×960 skaliert und mittig auf 1920×1080 gesetzt, mit gleich großen Pixeln (die Vorgabe
„Nearest“ skaliert 4,5-fach mit ungleichmäßigen Pixeln). Eine spätere Wahl in den
EasyRPG-Einstellungen bleibt erhalten. Nach `Player::Init` blendet Akeno auf der Konsole den
Mauszeiger aus (`SDL_ShowCursor(SDL_DISABLE)`): Der Player zeigt ihn auf Desktop-Systemen an, und
Akenos PS5-SDL würde ihn als Software-Zeiger über das Spiel zeichnen. Pausiert der Player bei
Fokusverlust (PS-Taste), zeigt er den Zeiger bis zur Rückkehr kurz wieder an.

## Auf dem Host geprüft

- `make -C native test`: 848 Prüfungen, darunter RTP-Erkennung mit erzeugter `RPG_RT.ldb`
  (Engine, fehlende Dateien, RTP eine Ebene tiefer, FullPackageFlag, Protokollauswertung),
  Spielstand-Liste, Sicherung und Löschen.
- `make -C native easyrpg-check` (`native/tests/easyrpg_check.cpp`, gegen das Host-Archiv):
  46 Prüfungen – ein 22,05-kHz-OGG und ein 48-kHz-MP3 (440-Hz-Ton, `tests/fixtures/audio`)
  durch den `AudioDecoder` des Players auf 44,1 kHz dekodiert, Länge und Tonhöhe gemessen;
  Shift_JIS/CP932, CP949, GBK, Big5, 1251 und 1252 durch liblcfs Encoder hin und zurück;
  Erkennung japanischer, koreanischer, vereinfacht/traditionell chinesischer, russischer und
  deutscher Texte; die DualSense-Belegungstabelle.
- `RPG_RT.ldb` der EasyRPG-TestGames: Engine 2000 bzw. 2003 und die genannten Dateien richtig
  gelesen.
- TestGame-Maniac im Spielmodus (Xvfb), Profilmenü, RTP-Menü, Spielstände sichern und löschen
  über die Oberfläche.

Nicht auf dem Host prüfbar: echter DualSense (kein Gerät), Tonausgabe (kein Audiogerät; mit
`SDL_AUDIODRIVER=dummy` lief das Spiel ohne Decoderfehler), Konsolenpfad (Vollbild, Zeiger).

## Spielmodus-Prozess auf der PS5 (Stabilität, 01.006.004)

Der Spielmodus ist ein frischer Prozess nach `sceSystemServiceLoadExec` mit weniger Rechten als der
Hub. Gefundene Ursachen und Abhilfen (alle: Implementiert · Unter Linux getestet, soweit möglich ·
Für PS5 kompiliert; **nicht auf der PS5 gestartet**):

| Fund | Abhilfe |
| --- | --- |
| **Absturz direkt nach der Pfadprüfung:** Der Player nahm auf der PS5 den Desktop-Zweig von `system.h` (`USE_XDG_RTP`). `FileFinder_RTP` baut dort `std::string(getenv("HOME"))` – ein PS5-Titel hat kein `HOME`, `strlen(NULL)` beendet den Titel. Das passt genau zu „kommt an der Pfadprüfung vorbei, dann Absturz“. | `player-ps5-platform.patch`: eigener `__PROSPERO__`-Zweig ohne XDG-RTP, Wine-Registry, Dateibrowser und Desktop-Protokollordner; `HOME`-Abfrage null-sicher. Akeno setzt im Spielmodus zusätzlich für jede Runtime `HOME` auf den Spielstandordner, wenn es fehlt (`play.cpp`). |
| `lstat()` → EPERM: `IsFile()`, `IsDirectory(false)` und `MakeDirectory()` scheiterten für vorhandene Dateien unter `/data`. | Patch: `GetType()` nutzt auf der PS5 `stat()`. Außerdem fängt der Titel selbst jedes `lstat()`/`access()` ab (`ps5/runtime/sandbox.c`, siehe unten). |
| Fehler vor dem Fenster: „Press any key…“ wartete auf `stdin`. | Patch: auf der PS5 5 s warten statt `std::cin.get()`; Akenos Log-Rückruf kehrt vorher schon mit der Meldung zum Hub zurück. |
| Absturz ohne Protokoll | Je Stufe eine Zeile in `akeno.log`: `[play] easyrpg stage: hand-over …`, `Player::Init …`, `Player::Init done, SDL video ps5, audio ps5`, `Player::Run …`, `[play] first SDL frame WxH`. Die letzte Zeile vor dem Ende zeigt die Stelle. |
| Ton als Ursache nicht ausgeschlossen | **Sicherer Start:** Endete der letzte Start desselben Spiels unerwartet in der ersten Minute (Absturzschutz), startet Akeno es einmal **ohne Ton** (`SDL_AUDIODRIVER=none`; im Log `sicherer Start ohne Ton`). Dauerhaft ohne Ton: leere Datei `/data/akeno/library/<id>/config/akeno-ohne-ton.txt`. |

Geprüft und unauffällig: Thread-Stacks (jeder Thread bekommt mindestens 2 MiB, `ps5/runtime/thread.c`;
SDLs Audio-Thread ist damit groß genug für die Decoder), SDLs PS5-Tontreiber (`sceAudioOut`, 48 kHz,
S16 Stereo, blockierende Ausgabe – derselbe Weg wie ps5-Towelkets eigener `Ps5Audio`; ein eigener
sceAudioOut-Treiber brächte daher nichts Neues und wurde nicht gebaut), FmMidi (reiner Software-Synth,
kein FluidSynth/WildMidi im Build), Fenster/Vollbildwechsel auf dem Software-VideoOut-Treiber (wie
im Hub), Heartbeat (prüft jetzt leere Bilder, bevor er Pixel liest).

## Test auf der Konsole

1. `bash ps5/build.sh`, `ps5/dist/PPSA90410.zip` installieren.
2. Ein RPG-Maker-2000-Spiel mit OGG- oder MP3-Musik nach `/data/akeno/games/<Ordner>` kopieren
   (z. B. TestGame-Maniac aus github.com/EasyRPG/TestGame, GPL-3.0), in Akeno unter Bibliothek →
   Eigene Spieldateien übernehmen.
3. Starten: Bild füllt die Höhe nicht ganz (1280×960, schwarze Ränder), **kein Mauszeiger**.
4. Musik der Karte hören (OGG), Lautstärke in Options → Audio ändern.
5. Tasten nach der Tabelle oben prüfen: Kreuz, Kreis, Dreieck (Menü), L1/R1 in Listen,
   Options (Einstellungen), Create halten (Countdown, loslassen bricht ab), „&lt;Exit Game&gt;“
   kehrt zu Akeno zurück.
6. Speichern, zurück in Akeno: Profilmenü → „Spielstände (1)“ → „Alle sichern“; per FTP
   `/data/akeno/backups/<id>/` prüfen. Slot löschen (Rückfrage).
7. Ein japanisches Spiel (Shift_JIS) starten: Texte lesbar, Musik/Grafiken mit japanischen
   Dateinamen werden gefunden. Protokoll: `/data/akeno/library/<id>/config/EasyRPG-Player.log`.
8. Ein Spiel ohne FullPackageFlag und ohne RTP: Profilmenü zeigt „RTP fehlt“; RTP nach
   `/data/akeno/rtp/2000` kopieren, „Erneut prüfen“ → „gefunden“, Spiel zeigt die Grafiken.

## Grenzen

- Nichts davon ist auf einer PS5 gelaufen.
- Zeichensatz-Erkennung ist eine Heuristik; bei Fehlgriffen hilft `[EasyRPG] Encoding=932` (bzw.
  949, 936, 950, 1251 …) in der `RPG_RT.ini` des Spiels.
- Die RTP-Prüfung vor dem Start vergleicht nur Dateinamen in ASCII und nur die vier Dateien, die
  der Player selbst zur Erkennung nutzt; vollständig ist erst das Protokoll nach einem Start.
- Das Profilmenü zeigt höchstens acht Slots (das Menü scrollt nicht).
- Der Reset mit Create/Touchpad hat die Bestätigung des Players (Halten mit Countdown), keine
  eigene Rückfrage.
- libmpg123 steht unter LGPL-2.1-or-later und ist statisch gelinkt; Akeno ist GPL-3.0 mit
  vollständigem Quellcode, damit sind die LGPL-Bedingungen (Neu-Linken) erfüllt.

## Quellen

| Komponente | Version | Herkunft | Lizenz |
| --- | --- | --- | --- |
| EasyRPG Player | 0.8.1.1 (`78328fa`) | git-Tag, Commit geprüft | GPL-3.0-or-later |
| liblcf | 0.8.1 (`92c4450`) + `liblcf-codepage.patch` | git-Tag | MIT |
| libogg | 1.3.5 | Ubuntu-orig-Archiv, SHA-256 aus der .dsc | BSD-3-Clause |
| libvorbis | 1.3.7 | Ubuntu-orig-Archiv, SHA-256 aus der .dsc | BSD-3-Clause |
| libmpg123 | 1.32.10 | Ubuntu-orig-Archiv, SHA-256 aus der .dsc | LGPL-2.1-or-later |
| SpeexDSP | 1.2.1 | Ubuntu-orig-Archiv, SHA-256 aus der .dsc | BSD-3-Clause |
| WHATWG-Encoding-Tabellen | `7d2e3e0` | git-Commit | BSD-3-Clause (im Quellcode), CC BY 4.0 |
| pixman, libpng, zlib, fmt, inih | wie bisher | | MIT, libpng, zlib, MIT, BSD-3-Clause |

`akeno_input_buttons.cpp` ist eine geänderte Fassung von EasyRPGs `input_buttons_desktop.cpp`
(GPL-3.0). Die Lizenztexte liegen im Titel unter `licenses/`, die Übersicht in
`THIRD_PARTY_LICENSES.md`.
