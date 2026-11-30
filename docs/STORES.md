# Store-Anbindungen

Alle Endpunkte wurden am 27. November 2026 live abgefragt (`make -C native probe`).

| Store | Endpunkt | Vertrauen | Akeno-Funktion | Live |
| --- | --- | --- | --- | --- |
| ProsperoStore | `https://prosperostore.net/api/v1/` (`manifest.json`, `manifest.sig`, `index.json`, `apps/<id>.json`) | Ed25519-Signatur (Schlüssel `da351006acb6e3c3`, `eef399ea3007720a`), Sequenz nie rückwärts, SHA-256 jeder Datei, SHA-256 jedes Downloads | Installieren, Aktualisieren, Entfernen; Detailseite lädt den geprüften App-Datensatz | 243 Einträge |
| RecompStore | `https://www.recompstore.com/catalog.json` (`v2Apps`, `apps`, `comingSoon*`) | Katalog unsigniert, meist ohne SHA-256 → Download nur, wenn GitHub einen SHA-256-Digest für das Asset veröffentlicht (und er mit einem Katalogwert übereinstimmt) | Installieren über das neueste GitHub-Release; „Benötigt" zeigt das eigene Original | 162 Einträge |
| itch.io | Feeds `tag-rpg-maker-2003.xml`, `tag-rpg-maker-2000.xml`, `free.xml`, `platform-web.xml`; Downloads über `https://<autor>.itch.io/<spiel>/data.json` → `https://api.itch.io/games/<id>/uploads` → `/uploads/<id>/download` | öffentliche Feeds, Erwachsenen-Filter; Downloads nur mit dem eigenen API-Schlüssel, der nur an `api.itch.io` geht; itch.io nennt keinen SHA-256, geprüft wird die Größe | RPG Maker 2000/2003 → installieren und in Akeno spielen; übrige → Entdecken | 132 |
| Game Jolt | `https://gamejolt.com/site-api/web/discover/games?section=hot` | öffentlich, `has_adult_content` gefiltert | Browserspiele → Web-Runtime; übrige → Store-Seite | 36 |
| GOG | `https://catalog.gog.com/v1/catalog?price=between:0,0…` | öffentlich | Entdecken kostenloser Spiele, Windows-Runtime-Hinweis | 48 |
| Epic Games | `https://store-site-backend-static.ak.epicgames.com/freeGamesPromotions` | öffentlich | Aktuelle Gratis-Aktionen (Prozentsatz 0, laufender Zeitraum) | 2 |
| GitHub | `https://api.github.com/repos/<owner>/<repo>/releases/latest` | Asset-Digest von GitHub | Eigene Repositories (Einstellungen), Windows-Builds des Akeno-Katalogs | — |
| Akeno-Katalog | im Titel: `assets/catalog/akeno.json`; neuere Revision von `raw.githubusercontent.com/YTDxDAkeno/Akeno-Store/main/native/assets/catalog/akeno.json` | Katalog enthält keine Downloads; Windows-Builds nur mit GitHub-SHA-256, native Ports über den signierten ProsperoStore | Kuratierte Spiele aus Abschnitt 9 mit Weg und Kompatibilitätsstatus; itch.io-Einträge über die offizielle API, ein GitHub-Quellarchiv per Commit geprüft (docs/stores/akeno-catalog.md) | 108 |

## Was bewusst nicht gemacht wird

- **Keine Downloads ohne Prüfsumme.** Ein RecompStore-Eintrag, dessen GitHub-Asset keinen Digest hat,
  wird nicht installiert.
- **Keine Konto-Integrationen ohne offizielle Autorisierung.** GOG- und Epic-Bibliotheken setzen deren
  OAuth-Clients voraus; Akeno zeigt dort nur, was öffentlich ist, und verlinkt die Store-Seite (QR).
  Gekaufte Windows-Spiele können nach dem Download am PC als eigene Dateien in `/data/akeno/games`
  gelegt und über die Windows-Runtime gestartet werden.
- **itch.io-Downloads** laufen ausschließlich über die offizielle itch.io-API mit dem Schlüssel des
  Nutzers; Akeno ahmt keinen Browser-Download nach und liest keine Seiten aus.
- **Kein Umgehen von Kaufprüfungen oder Serverautorisierungen.**

## Akeno-Katalog (`native/assets/catalog/akeno.json`)

Schema 1. Jeder Eintrag hat `id` (Kleinbuchstaben, Ziffern, `-`), `title`, `route` und Fakten:

| `route` | Pflichtfelder | Was Akeno anbietet |
| --- | --- | --- |
| `ps5` | `title_id` | ergänzt den signierten ProsperoStore-Eintrag derselben Title-ID (Installation dort) |
| `web` | `url` (HTTPS) | Online-Browserspiel; wartet auf Akenos HTML5-Runtime |
| `library` | `needs_runtime`, `engine` und genau ein Weg: `download` (HTTPS) mit `sha256` oder `size` · `github` (`repo`, `asset`) · `itch` (`page`, optional `id`) · `github_archive` (`repo`, `commit`) | originale Spieldateien: Akeno lädt sie, erkennt die Engine und spielt sie mit einer eingebauten Runtime (Einzelheiten: `docs/stores/akeno-catalog.md`) |
| `external` | `platform`, `compat.note` | nur Information mit Begründung (welche Akeno-Runtime fehlt); `platform` `mkxpz`/`easyrpg`/`renpy` heißt: Runtime da, Download nur auf der Projektseite, Spielordner selbst nach `/data/akeno/games` kopieren |

Optionale Felder: `developer`, `description`, `genres`, `tags` (`online`, `mmo`, `multiplayer`,
`singleplayer`, `fan`, `indie`, `open-source`, `pokemon` …), `license`, `needs`, `online`,
`crossplay`, `controller`, `age`, `adult`, `price`, `free`, `page`, `icon`, `hero`, `screenshots`,
`no_cover` (Begründung, warum kein autorisiertes Bild existiert), `format` (`jar`: Datei nicht entpacken), `version`, `compat` (`status`: `untested`, `boots`, `experimental`, `limited`, `verified`, `incompatible`;
`note`). Ein höherer `revision`-Wert im Repository ersetzt die mitgelieferte Fassung.

## Neuen Provider hinzufügen

`native/src/stores/provider.hpp`: `refresh()` liefert `Game`-Einträge mit ehrlicher `Access`-Art;
`resolve()` füllt `artifact_url` und `sha256` erst bei Bedarf. Parser gehören in den Namensraum
`parse` und bekommen Tests in `native/tests/core_tests.cpp`.
