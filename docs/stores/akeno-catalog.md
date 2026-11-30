# Akeno-Katalog – Revision 2026113001

Stand: 2026-11-30 · Datei: `native/assets/catalog/akeno.json` · Parser: `native/src/stores/akeno.cpp` ·
Tests: `native/tests/catalog_tests.cpp` (`make -C native catalog-unit`, Teil von `make test`).

Der Katalog wuchs von 38 auf **108 Einträge**. 66 neue Einträge sind über itch.io installierbar,
dazu kommen GitHub-Releases (Java- und Windows-Spiele), ein fest geprüfter Download (Teeworlds) und
Pokémon Infinite Fusion als GitHub-Quellarchiv. Alle Quellen sind die eigenen Seiten der Entwickler
(itch.io-Seite, GitHub/GitLab-Repository, Projektseite) – keine Spiegel, keine Re-Uploads, keine ROMs.

## Stufen

| Teil | Stufe | Nachweis |
|---|---|---|
| Route `itch` (Katalog → offizielle itch.io-API) | **Implementiert, unter Linux getestet** (Parser, Ablehnung falscher Adressen) | `catalog-unit`; die Auflösung selbst ist `itch::resolve_install` aus dem itch.io-Store (dort getestet) |
| Route `github_archive` (Commit-geprüftes Quellarchiv) | **Implementiert, unter Linux getestet** (Parser, ZIP-Kommentar-Prüfung mit eigenen Test-ZIPs; `git archive` schreibt den Commit nachweislich als Kommentar) | `catalog-unit`; Download von codeload.github.com aus diesem Container gesperrt, daher kein Ende-zu-Ende-Test |
| Einzel-JAR-Downloads (`format: jar`, GitHub-Asset `*.jar`) | **Implementiert**, kompiliert | Installer legt die JAR unverändert in den Spielordner, statt sie zu entpacken |
| Katalogeinträge, Cover | **Unter Linux geprüft**: alle 97 Cover-Adressen antworten mit HTTP 200; jeder Eintrag hat eine gültige Route | `catalog-unit` (1086 Prüfungen) |
| Spiele selbst | **Nicht auf der PS5 getestet.** Kein Eintrag ist „verifiziert“. RPG-Maker-2000/2003-Spiele laufen laut Nutzer auf der Konsole (EasyRPG), die hier gelisteten einzelnen Spiele wurden aber nicht gestartet | – |

## Install-Routen (`route: "library"`, genau eine je Eintrag)

| Weg | Felder | Prüfung | Einträge |
|---|---|---|---|
| `download` | `download`, `sha256`, `size` | SHA-256 aus dem Katalog (beim Erstellen selbst heruntergeladen und gehasht) | 1 (Teeworlds 0.7.5 Win64) |
| `github` | `repo`, `asset` (Glob, `|` für Alternativen) | auf der Konsole über `api.github.com/…/releases/latest`; GitHubs SHA-256-Digest, für ältere Dateien ohne Digest nur die Größe | 7 (SRB2, Mindustry, Shattered Pixel Dungeon, Unciv, Luanti, OpenRA, Cataclysm: DDA) |
| `itch` | `page` (`https://<autor>.itch.io/<spiel>`), optional `id` | offizielle itch.io-API mit dem itch.io-Konto des Spielers (Einstellungen → itch.io-Konto). itch.io nennt keine Prüfsumme: Akeno prüft die Größe, nimmt nur ZIP/TAR an und erkennt die Engine an den Dateien; native Linux-Programme lehnt der Installer ohne SHA-256 ab | 66 (35 RPG Maker 2000/2003, 20 RPG Maker XP/VX/Ace + Pokémon Essentials, 11 Ren'Py) |
| `github_archive` | `repo`, `commit` (40 Hex-Zeichen), `tag` (Anzeige) | lädt `https://codeload.github.com/<repo>/zip/<commit>`; der Commit in der URL legt den Inhalt fest, und der ZIP-Archivkommentar (den `git archive` schreibt) muss genau diesen Commit nennen, sonst bricht die Installation ab. GitHub nennt für Archive weder Größe noch Hash – deshalb nur für interpretierende Runtimes gedacht | 1 (Pokémon Infinite Fusion 6.5, Commit `b016e42d3c1f7e22551067d3f92cdbccc71da0c2`) |

Alle Library-Einträge nennen `needs_runtime` (`easyrpg`, `mkxpz`, `renpy`, `java`, `windows`). Fehlt die
Runtime im Build, zeigt Akeno den Eintrag mit Projektseite und „Nicht kompatibel“, bietet aber keinen
Download an (unverändertes Verhalten).

`external` mit `platform` `mkxpz` (Pokémon Insurgence, Reborn, Rejuvenation, Xenoverse): Die Entwickler
hosten den Download selbst (rebornevo.com, p-insurgence.com, xenoverse.it) ohne feste Datei mit Größe oder
Prüfsumme. Akeno zeigt die Projektseite; den entpackten Spielordner kopiert der Spieler per FTP nach
`/data/akeno/games`, Akeno erkennt ihn unter „Eigene Spieldateien“. Die Store-Ansicht sagt dazu jetzt
„mkxp-z-Runtime ist in diesem Build enthalten“ statt „keine Runtime“ (`app.cpp`, Block `// --- catalog`).

## Zahlen (Datei)

| Laufzeit / Weg | Einträge | Installierbar im PS5-Vollbuild |
|---|---|---|
| RPG Maker 2000/2003 (EasyRPG), itch.io | 35 | ja (itch.io-Konto nötig) |
| RPG Maker XP/VX/Ace, Pokémon Essentials (mkxp-z), itch.io | 20 | ja (itch.io-Konto nötig) |
| Pokémon Infinite Fusion (mkxp-z), GitHub-Archiv | 1 | ja |
| Ren'Py (Ren'Py-7-Runtime), itch.io | 11 | ja; nur Ren'Py-6.99/7.x-Builds laufen |
| Java (GitHub-JAR) | 3 | ja |
| Windows (Wine): GitHub 4, fester Download 1 | 5 | ja |
| Pokémon-Fanspiele mit Download nur auf der Projektseite (mkxp-z) | 4 | nein – Ordner selbst kopieren |
| Externe Einträge (Windows/Steam/eigene Clients) | 16 | nein |
| Native PS5-Ports (ProsperoStore) | 9 | über den signierten ProsperoStore |
| Web-Spiele (HTML5-Runtime, online fehlt noch) | 4 | nein |
| **Summe** | **108** | **75 mit Download-Weg** |

Im Linux-Host-Testbuild (EasyRPG, Linux, HTML5) sind 35 Einträge installierbar.

## Quellen

- **itch.io**: Auswahl aus den öffentlichen RSS-Feeds `games/free/tag-rpg-maker-2003`, `tag-rpg-maker-2000`,
  `tag-rm2k3`, `tag-yume-nikki-fangame`, `tag-rpg-maker-xp`, `tag-rpg-maker-vx-ace`, `tag-rpg-maker-vx`,
  `tag-pokemon`, `tag-pokemon-essentials`, `made-with-renpy`, `tag-renpy` (beliebteste kostenlose Spiele);
  einzelne bekannte Titel (Space Funeral, Hello Charlotte, Pocket Mirror Classic, Butterfly Soup) über
  die itch.io-Suche nachgeschlagen (Handrecherche, rund 15 Anfragen; Akeno selbst nutzt `/search` nicht,
  das robots.txt sperrt). Cover: das Feed-Bild von `img.itch.zone`, also das Titelbild der Autorinnen und Autoren.
  Ausgelassen: Spiele nur mit HTML- oder externen Downloads, Spiele mit 18+-Hinweis, Spiele auf fremden Marken
  ohne Bezug zu den Wunsch-Laufzeiten.
- **GitHub**: Release-Assets per `github.com/<repo>/releases/expanded_assets/<tag>` gelesen (Namen, Größen,
  Digests); Tags per `git ls-remote`. Cover aus den Repositories selbst (`raw.githubusercontent.com`, auf einen
  Commit festgelegt): Mindustry, Shattered PD, Unciv, CDDA, Teeworlds, Warfork, Ring Racers, Ryzom,
  The Mana World (tmwa), PokéRogue (pokerogue-assets), Beyond All Reason, Infinite Fusion (`Graphics/Titles/pokelogo.png`).
- **GitLab**: Xonotic (`misc/logos/icons_png/xonotic_512.png`), Veloren (`assets/voxygen/element/v_logo.png`).

## Nicht geprüft / offen

- **Kein autorisiertes Cover (11, `no_cover` mit Begründung):** TETR.IO, OpenArena, Toontown Rewritten,
  Toontown Corporate Clash, Pokémon Revolution Online, Pokémon Blaze Online, Pokémon Insurgence, Reborn,
  Rejuvenation, Xenoverse, Uranium. Die Projektseiten (tetr.io, rebornevo.com …) sind aus dieser Umgebung
  nicht erreichbar. Native PS5-Ports bekommen ihr Bild aus dem signierten ProsperoStore-Eintrag.
- **Engine je itch.io-Spiel**: aus den Tags und Beschreibungen der Autoren; nicht jedes Spiel wurde
  heruntergeladen. Stimmt die Engine nicht, bricht die Installation mit „Erkannt: …“ ab und installiert nichts.
- **Ren'Py-Version**: nach Erscheinungsdatum geschätzt (vor Mitte 2022 meist 6.99/7.x). Spätere Updates
  können auf Ren'Py 8 gewechselt sein; dann lehnt die Ren'Py-7-Runtime das Spiel ab. ERROR143 und die beiden
  „Just Kiss … Already!“ sind deshalb „Noch nicht getestet“.
- **RTP**: Viele RPG-Maker-Spiele brauchen das RTP (eigene Kopie unter `/data/akeno/rtp`).
- **Infinite Fusion**: Größe des Archivs unbekannt (GitHub nennt keine; sehr groß, > 1 GB zu erwarten). Die
  Tags 6.7 existieren, das GitHub-Release „Latest“ ist 6.5 – der Katalog nimmt 6.5. Die Fusions-Sprites lädt
  das Spiel selbst nach.
- **Java- und Windows-Spiele** brauchen OpenGL (LWJGL3 bzw. SDL2/GL): auf der PS5 nur experimentell.
- **Teeworlds Linux-Build** wurde geprüft und verworfen: braucht libX11 und freetype, die Akenos
  Linux-Runtime nicht liefert; der Katalog nimmt den Win64-Build.
- **Online-Spiele** verbinden nur mit den offiziellen Servern und Konten; Akeno umgeht keine Anmeldung.

## Konsolentest (Vorschlag)

1. Einstellungen → itch.io-Konto verbinden. Akeno-Katalog → „Space Funeral“ → Installieren: Download über
   api.itch.io, Engine „RPG Maker 2000/2003“, Start im Spielmodus.
2. „Doki Doki Literature Club!“ (Ren'Py 6.99) installieren und starten – erster Ren'Py-7-Test mit echtem Spiel.
3. „Pocket Mirror Classic“ oder „Träumerei Chapter 1“ (mkxp-z; ggf. RTP nach `/data/akeno/rtp/xp|vxace`).
4. „Pokémon Infinite Fusion“: Download (groß), Commit-Prüfung (Fehlermeldung „Das Archiv stammt nicht vom
   Commit …“ darf nicht erscheinen), Start mit mkxp-z, Spielstand anlegen.
5. In akeno.log: `[install]`-Zeilen mit Größe/Commit, Fehlertexte bei falscher Engine.
