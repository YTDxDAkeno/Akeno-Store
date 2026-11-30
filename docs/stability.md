# Stabilität: Runtime-Schalter, Absturzschutz, Kacheln, Bilder

Stand `01.006.000` (Agent 8). Alles hier ist **ohne Konsole** entstanden: unter Linux getestet und für die
PS5 kompiliert, auf der PS5 noch nicht gestartet.

## Stufen

| Funktion | Implementiert | Unter Linux getestet | Für PS5 kompiliert | Auf PS5 gestartet | Gameplay verifiziert |
|---|---|---|---|---|---|
| Runtime-Schalter (Runtimes → Runtime ein/aus, `<Daten>/runtimes.json`) | ✅ | ✅ (Unit-Tests) | ✅ | ⬜ | — |
| Absturz-/Startschutz (Sitzungsmarker, 2 Fehlstarts → Runtime aus, Hinweis im Hub) | ✅ | ✅ (Unit-Tests, simulierte Abstürze) | ✅ | ⬜ | ⬜ |
| Kachelwechsel während eines Spiels zählt nicht als Absturz (`launch/switch.txt` vom Payload) | ✅ | ✅ (Unit-Test) | ✅ (Payload) | ⬜ | ⬜ |
| Diagnose: Zustand jeder Runtime, Kachel-Entfernen-Protokoll, Bild-Cache | ✅ | ✅ (Host-Build) | ✅ | ⬜ | — |
| Kachel automatisch nach jeder Bibliotheksinstallation (Einstellungen) | ✅ | ✅ (Kachel-Suche/Unit-Tests) | ✅ | ⬜ | — |
| Kachel-Icon aus dem Store-Cover (Bibliothek, Cache, sonst Abruf) | ✅ | ✅ (Host-Build) | ✅ | ⬜ | — |
| Keine doppelte Kachel pro Spiel | ✅ | ✅ | ✅ | ⬜ | — |
| Deinstallation nimmt die Kacheln des Spiels mit | ✅ | ✅ (Unit-Test) | ✅ | ⬜ | — |
| Kachel/Titel sofort aus dem Hauptmenü (`akeno-unregister.elf`, `sceAppInstUtilAppUnInstall`) | ✅ | — (nur PS5) | ✅ | ⬜ | — |
| Gemeinsamer Bild-Cache: `ImageDiskCache` (LRU, 256 MiB) + `ImageFetcher` (ETag, Ablauf, Backoff, unlesbare Bilder) | ✅ | ✅ (Unit-Tests mit Skript-Transport) | ✅ | ⬜ | — |
| ZIP: Einträge, die über ihre angegebene Größe hinaus entpacken, werden abgelehnt | ✅ | ✅ (bestehende Tests grün) | ✅ | ⬜ | — |

Tests: `make -C native stability-unit` (130 Prüfungen), läuft mit `make -C native test`.

### Spielmodus-Prozess (01.006.004)

| Funktion | Implementiert | Unter Linux getestet | Für PS5 kompiliert | Auf PS5 gestartet |
|---|---|---|---|---|
| `lstat()`/`access()` im Titel: bei EPERM/EACCES Rückfall auf `stat()` (`ps5/runtime/sandbox.c`, `ps5-link --wrap`) | ✅ | ✅ (`make -C native sandbox-unit`, simulierte Verweigerung) | ✅ | ⬜ |
| Rechteprüfungen (etaHEN-Anfrage, Wine-Präfix) mit dem System-`lstat` (`__real_lstat`) | ✅ | — (nur PS5) | ✅ | ⬜ |
| EasyRPG: kein `HOME`-Absturz, `stat` statt `lstat`, kein `stdin` (`player-ps5-platform.patch`) | ✅ | ✅ (Host-Build, `easyrpg-check`) | ✅ | ⬜ |
| EasyRPG: sicherer Start ohne Ton nach einem Fehlstart / `config/akeno-ohne-ton.txt` (`guard::safe_start_due`) | ✅ | ✅ (Unit-Test) | ✅ | ⬜ |
| Stufenzeilen in `akeno.log` (EasyRPG, Wine-Rechte, HTML5, erstes SDL-Bild) | ✅ | ✅ (Host) | ✅ | ⬜ |
| HTML5: Ton optional (SDL-Audio-Fehler stoppt das Spiel nicht mehr) | ✅ | ✅ (Host-Build) | ✅ | ⬜ |
| Linux: Tonausgabe, die nichts mehr annimmt, hält das Spiel nicht an | ✅ | ✅ (Host-Build) | ✅ | ⬜ |
| Java: `abort()` der JVM kehrt auf der Konsole mit Meldung zum Hub zurück | ✅ | — (nur PS5) | ✅ (mit AKENO_JAVA=1) | ⬜ |

Was die nächste Konsolenprobe zeigen soll: siehe `docs/runtimes/easyrpg.md` („Spielmodus-Prozess“) und
`docs/runtimes/windows.md` (5.). Kurz: die letzte `[play] … stage:`-Zeile vor einem Absturz nennt die Stelle;
`[akeno] /data access: …` sagt, ob etaHEN die volle Freigabe gab.

### `/data`-Freigabe im Spielmodus (01.006.006)

Der Spielmodus (ein frischer Prozess nach `sceSystemServiceLoadExec`) darf `/data` öffnen und schreiben, aber
nicht immer auflisten (`lstat`/`opendir` → EPERM), bis ein Enabler den Prozess freigibt. `ensure_data_listable()`
(`native/src/platform/ps5_unlock.cpp`) fragt vor jedem Thread der Reihe nach an und meldet das Ergebnis als
`[akeno] /data access: …`. Nur der laufende Akeno-Prozess wird freigegeben, wie bei etaHENs Jailbreak-Befehl;
am System ändert sich nichts. Ein Absturzmarker in `/download0` überspringt die Anfrage einmal, falls der letzte
Versuch den Titel geschlossen hat.

| Route | Weg | Implementiert | Unter Linux getestet | Für PS5 kompiliert | Auf PS5 gestartet |
|---|---|---|---|---|---|
| 1. etaHEN Legacy-Command-Server | `HijackerCommand` auf `127.0.0.1:9028` | ✅ | — (nur PS5) | ✅ | ⬜ |
| 2. Jailbreak-Anfragedatei | `{"PID":…}` in `/download0/{etahen,onionhen}_jailbreak` (LegacyJB, OnionHEN) | ✅ | — (nur PS5) | ✅ | ⬜ |
| 3. Einmal-Lapy-Helfer über den ELF-Loader | `lapy.elf` an `127.0.0.1:9021`, dann Lapys request/prepare/prepared/response (`native/src/platform/elevation/`) | ✅ | Host-Stub (Build grün) | ✅ (`lapy.elf` für PPSA90410 gebaut und verifiziert) | ⬜ |

Der Lapy-Helfer ist das Upstream-`PS5-Lapy-JB-Daemon` (MIT); drakmors Boilerplate (470695e) liefert keinen.
`ps5/tools/build-lapy-helper.py` holt die gepinnte Quelle und ein getrenntes Payload-SDK v0.45, ruft Lapys eigenes
`owned-helper`-Ziel für PPSA90410 auf, prüft das Manifest (genau dieser Titel, eine Anfrage, `root_layout_probe_retry`,
passende ELF-/Protokoll-Hashes) und legt `lapy.elf`, `lapy-manifest.json` und die MIT-Lizenz ab. `bash ps5/build.sh`
baut und verpackt ihn (`assets/payload/lapy.elf`); `AKENO_LAPY=0` lässt ihn weg, und ein Fehlschlag (kein Netz/SDK)
warnt nur – der Spielmodus meldet dann „no helper ELF“ und die Routen 1–2 laufen weiter. Der Client fordert immer
`seteuid(geteuid())` selbst an, bevor der Helfer die Rechte ändert, und vertraut dem Ergebnis erst, wenn `/data`
wirklich auflistet (`opendir` + System-`lstat`). Konsolentest offen.

## Runtime-Schalter und Absturzschutz (`native/src/play/guard.{hpp,cpp}`)

* Jede eingebaute Runtime hat ihr Build-Flag (`AKENO_WITH_<X>`) **und** einen Schalter in
  `<Daten>/runtimes.json`. `play::run()` startet eine ausgeschaltete Runtime nicht und meldet das.
* Direkt bevor die Runtime übernimmt, schreibt `guard::mark_play_start()` den Sitzungsmarker
  `<Daten>/launch/play-session.json` und hält dessen `alive`-Zeit alle 5 s frisch. Endet `run()` (jede
  Rückkehr), entfernt `guard::mark_clean_exit()` ihn. Runtimes, die den Prozess selbst beenden (Windows),
  rufen `mark_clean_exit()` vorher auf; ein Neustart in den Hub mit `--return=<id>` gilt ebenfalls als sauber.
* Bei jedem Prozessstart (vor Spielmodus und Hub) prüft `guard::recover()` den Marker:
  * Endete die Sitzung innerhalb der ersten **60 Sekunden** unsauber, ist das ein Fehlstart. Nach
    **zwei Fehlstarts in Folge** schaltet Akeno die Runtime aus und sagt es beim nächsten Hub-Start.
  * Längere Sitzungen, die ohne Akeno enden, werden nur gezählt (Diagnose): Ein Spiel über die PS-Taste zu
    schließen ist ein normaler Weg aufzuhören und darf keine Runtime abschalten. Ein Hänger *mitten* im
    Spiel wird deshalb nicht automatisch erkannt – nur Abstürze und Hänger beim Start.
  * Schließt der Launch-Payload Akeno für einen Kachelstart, schreibt er vorher `launch/switch.txt`;
    diese Sitzung zählt nie.
* Der Hub initialisiert keine Runtime: Er liest nur Schalter und Profile. Die Runtimes laufen
  ausschließlich in `play::run()` für das eine Spiel.
* Wieder einschalten: Runtimes → Runtime wählen → „Runtime einschalten" (setzt auch den Zähler zurück).

API für die anderen Agenten: `guard::runtime_enabled(id)`, `guard::mark_play_start(id, game)`,
`guard::mark_clean_exit()`, `guard::set_runtime_enabled(id, on)`.

## Kacheln (`native/src/play/tiles.{hpp,cpp}`, `ps5/payload/unregister.c`)

* Eine Kachel ist ein Titelordner `PPSA90500`–`PPSA90599` mit `forward.txt`
  (`AKENO-LAUNCH 1 / PPSA90410 / --play=<id>`); Akeno findet die Kacheln eines Spiels darüber wieder.
* **Start, während Akeno läuft:** Der Payload wartet, bis die Kachel zu ist, schließt ein laufendes Akeno
  (Hub oder Spielmodus) mit `sceSystemServiceKillApp`, schreibt `next.txt` (≤ 60 s gültig, 5 s Uhr-Toleranz)
  und startet `PPSA90410 --play=<id>`. Liefert das System keine Argumente, nimmt Akeno die Datei.
  Ein im Hub laufender Download wird dabei abgebrochen (atomare Umbenennung: nichts Halbes bleibt liegen).
* **Entfernen aus dem Hauptmenü:** ProsperoStore (`src/platform/ps5/title_registry.cpp`, Datei-Worker
  `helper/main.cpp`, Commit `0e1f031`) ruft `sceAppInstUtilInitialize` + `sceAppInstUtilAppUnInstall`
  aus einem Loader-Payload auf, weil ein Titel `libSceAppInstUtil` auf 12.70 nicht laden darf (0x80020063).
  Dieselbe Bibliothek nutzt das `install_app`-Beispiel des öffentlichen PS5-Payload-SDK. Akeno macht es
  genauso mit `akeno-unregister.elf` (Anfrage `launch/unregister.txt`, Protokoll `launch/unregister.log`).
  Schutz: nur gültige Title-IDs, nie `PPSA90410`, und nur Titel, deren Ordner in keinem
  ShadowMountPlus-Ordner mehr existiert – Akeno nimmt also nie einen installierten Titel aus dem Menü.
  Risiko: Auf der Konsole ungeprüft; ProsperoStore meldet, dass Spielstände erhalten bleiben.

## Bilder (`native/src/net/image_cache.*` vom itch-Agenten, `native/src/net/image_fetch.*`)

* Nur Bildadressen aus dem eigenen Datensatz eines Stores (ProsperoStore-Icons, RecompStore-Medien,
  `img.itch.zone`, Game Jolt, GOG, Epic-Angebotsbilder). Akeno sucht nie im Web nach Covern.
* `ImageDiskCache` hält höchstens 256 MiB (LRU). `ImageFetcher` darüber: `Cache-Control` (1 h bis 30 Tage),
  Revalidierung per `If-None-Match`, offline das alte Bild, Backoff 30 s / 2 min / 10 min / 1 h, unlesbare
  Bilder (z. B. WebP) werden gemerkt und die Oberfläche zeigt ihren neutralen, beschrifteten Platzhalter.
* Dateien des alten, unbegrenzten Caches (`<16 Hex-Ziffern>` ohne Endung) löscht Akeno beim Start.

## Für den Konsolentest

1. Bibliotheksspiel starten, im Spiel Akeno per PS-Taste schließen, **innerhalb von 60 s**; wiederholen →
   beim nächsten Hub-Start Hinweis „Runtime … ausgeschaltet", Diagnose zeigt „automatisch aus".
   Wieder einschalten unter Runtimes.
2. Spiel > 1 min spielen, per PS-Taste schließen → keine Abschaltung, Diagnose „unsauber beendet 1".
3. Während ein Spiel läuft, eine andere Akeno-Kachel starten → neues Spiel startet, keine Fehlstart-Zählung
   (`launch/last.log`, Diagnose).
4. Einstellungen → „Hauptmenü-Kachel nach jeder Installation" an, ein Spiel installieren → Kachel mit Cover.
5. Spiel deinstallieren → Kachel verschwindet sofort; `launch/unregister.log` zeigt den Rückgabewert.
6. Diagnose → „Bild-Cache" zählt Dateien/Bytes; Flugmodus: Bilder bleiben (aus dem Cache).
