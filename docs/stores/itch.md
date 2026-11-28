# itch.io in Akeno – dynamischer Store

Stand: 2026-11-28 · Status: **in Arbeit** (Recherche abgeschlossen, Implementierung folgt in
diesem Dokument). Nichts davon ist auf einer PS5 getestet.

Dieses Dokument hält fest, über welche **offiziellen** Schnittstellen Akeno itch.io als
vollständigen, dynamischen Store einbindet, was diese Schnittstellen liefern – und vor allem,
was sie **nicht** liefern. Akeno nutzt ausschließlich die öffentlichen RSS-Feeds, die
offizielle API unter `api.itch.io` und die öffentliche `data.json` einer Spielseite. Es gibt
kein Auslesen von HTML-Seiten und keine Nachahmung des Download-Ablaufs im Browser.

## 1. Quellen der Recherche

| Quelle | Was daraus stammt |
|---|---|
| https://itch.io/docs/api/oauth (offizielle Doku, abgerufen 2026-11-28) | OAuth-Abläufe, Scopes, QR-Code-Login (Device Grant), Out-of-band-Code |
| https://itch.io/docs/api/serverside (offizielle Doku) | Authentifizierung, `/profile/owned-keys`, Antwortformat (snake_case), unscoped API-Schlüssel |
| github.com/itchio/go-itchio (offizieller Go-Client, Stand 2026-11-16) | v2-Endpunkte `/games/:id`, `/games/:id/uploads`, `/uploads/:id/download`, `/search/games`, Header `Accept: application/vnd.itch.v2`, Ratenlimit 8 Anfragen/s (Burst 15) |
| github.com/itchio/itch (Desktop-App) | OAuth mit PKCE, eigene Client-ID der App (nicht wiederverwendbar), Scope `itch` |
| github.com/itchio/butler (`manager/uploads.go`) | Auswahl der passenden Datei: Typ `default` bevorzugt, Demos abgewertet, ZIP bevorzugt, `.rpm/.deb/.pkg` ausgeschlossen |
| github.com/DragoonAethis/itch-dl | Bestätigung: `owned_keys`/`per_page`, `download_key_id`, `storage: "external"` ist nicht ladbar; `data.json` liefert verlässlich nur `id` |
| Eigene Messungen gegen https://itch.io (dieser Container) | Feed-Seiten, Filterpfade, Weiterleitungen, HTTP 429 |

Aus diesem Container nicht erreichbar: `*.itch.io` (also `data.json`), `img.itch.zone`
(Cover) und `api.itch.io` mit einem echten Schlüssel. Alles, was davon abhängt, ist nach
Quellcode und Doku implementiert und **nur mit Testdaten geprüft**.

## 2. RSS-Feeds (ohne Konto)

Jede Browse-Seite von itch.io hat einen Feed: `https://itch.io/games/<filter…>.xml`.

Gemessen:

- **36 Einträge pro Seite**, Blättern mit `?page=N` (auch tief, z. B. `?page=40`).
- Sortierungen: `games.xml` (beliebt), `newest`, `top-rated`, `top-sellers`, `new-and-popular`.
- Preis: `free`, `on-sale`, `store` (= kostenpflichtig; `price-paid` leitet mit 301 auf `store` um).
- Plattform: `platform-windows`, `platform-linux`, `platform-osx`, `platform-android`, `platform-web`.
- Engine: `made-with-<engine>` (z. B. `made-with-unity`, `made-with-rpg-maker`).
- Genre: `genre-adventure`, `genre-rpg`, `genre-simulation`, `genre-visual-novel` …
  (`genre-role-playing` → 404, `genre-horror` → 404).
- Tags: `tag-horror`, `tag-multiplayer`, `tag-singleplayer`, `tag-fangame`, `tag-dating-sim`,
  `tag-rpg-maker-2003` …
- Kombinierbar, aber in fester Reihenfolge: Sortierung, dann Plattform/Engine, dann Preis.
  Falsche Reihenfolge kostet eine 301-Weiterleitung (`newest/store/platform-windows` →
  `newest/platform-windows/store`).
- **Keine Suche**: `search.xml` → 404, `games.xml?q=…` ignoriert den Suchbegriff.
- Schnelle Folgeanfragen beantwortet itch.io mit **HTTP 429**.

Felder eines Eintrags: `title` (mit Klammer-Kürzeln wie `[Free] [Role Playing] [Windows]`),
`plainTitle`, `imageurl` (Cover 315×250), `price`, `currency`, `discountpercent`, `fullPrice`,
`saleends`, `link`, `description` (Kurztext), `pubDate`, `createDate`, `updateDate`,
`platforms` (`windows`, `osx`, `linux`, `android`, `html`).

**Nicht** im Feed: Entwicklername (nur die Subdomain), Bewertungen, Dateigrößen, Engine
(nur über den Filter `made-with-…` ableitbar), Tags (nur das Genre im Titel), Screenshots,
Altersfreigabe/NSFW-Kennzeichen. Inhalte, die itch.io als „adult“ markiert, erscheinen in den
anonymen Feeds nach unserem Kenntnisstand nicht; Akeno filtert zusätzlich nach Stichwörtern
und zeigt die Rubrik „Ab 18“ nur mit der Einstellung „Inhalte für Erwachsene“.

## 3. Offizielle API `api.itch.io` (mit Konto)

Authentifizierung: `Authorization: Bearer <Schlüssel>`, Akeno sendet zusätzlich
`Accept: application/vnd.itch.v2`. Antworten sind JSON in **snake_case**; Fehler stehen in
`errors` (Liste von Texten). Selbst erzeugte API-Schlüssel (Einstellungen → API keys) sind
**ohne Scope-Beschränkung**; per OAuth erhaltene Schlüssel haben nur die angefragten Scopes.

| Endpunkt | Zweck in Akeno | dokumentiert |
|---|---|---|
| `GET /profile` | Schlüssel prüfen, Benutzername anzeigen | ja (`profile:me`) |
| `GET /profile/owned-keys?page=N&per_page=…` | gekaufte/erhaltene Spiele → `download_key_id` | ja (`profile:owned`) |
| `GET /games/:id` | Preis (`min_price`, Cent), `can_be_bought`, Plattformen (`traits`), Entwickler, Rabatt | go-itchio |
| `GET /games/:id/uploads[?download_key_id=…]` | Dateien: Name, Größe, Typ, Plattformen, Demo, Build-Version | ja (`game:view:uploads`) |
| `GET /uploads/:id/download[?download_key_id=…]` | Weiterleitung auf die signierte Speicheradresse | ja (`game:view:uploads`) |
| `GET /search/games?query=…&page=N` | globale Suche | **nur** go-itchio/Desktop-App, nicht in der öffentlichen Doku |
| `POST /oauth/device`, `/oauth/device/poll`, `/oauth/token` | QR-Code-Login | ja (nur freigeschaltete Clients) |

Plattform-Kennzeichen kommen als `traits` (`p_windows`, `p_linux`, `p_osx`, `demo`,
`preorder`, beim Spiel `can_be_bought`, `has_demo`) oder in älteren Antworten als
`p_windows: true`. Upload-Typen: `default`, `html`, `java`, `flash`, `unity`, `soundtrack`,
`book`, `video`, `documentation`, `mod`, `audio_assets`, `graphical_assets`, `sourcecode`,
`other`. `storage: "external"` verweist auf fremde Seiten und ist nicht ladbar.

**Kaufprüfung:** Bei `min_price > 0` bietet Akeno einen Download nur an, wenn
`/profile/owned-keys` einen Schlüssel für die Spiel-ID enthält; dessen `id` geht als
`download_key_id` an `/uploads` und `/download`. Ohne Schlüssel ruft Akeno für ein
kostenpflichtiges Spiel nie `/download` auf und zeigt stattdessen „Kauf erforderlich“ mit
einem QR-Code zur Store-Seite (Kauf auf dem Handy).

**Ratenlimit:** Der offizielle Client begrenzt sich auf 8 Anfragen/s mit Burst 15 und
wiederholt nach 1, 2, 4, 8, 16 s. Akeno bleibt deutlich darunter (siehe Abschnitt 6).

### Was die API nicht liefert

- Keinen vollständigen Katalog-Endpunkt: Listen gibt es nur über die Feeds (Seite für Seite)
  und über die Suche.
- Keine Bewertungen und keine Bewertungsanzahl.
- Keine langen Beschreibungen, keine Screenshots, keine Tags/Genres.
- Dateigrößen nur über `/uploads`, also nur mit Konto.

## 4. `data.json` einer Spielseite

`https://<autor>.itch.io/<spiel>/data.json` ist öffentlich und liefert verlässlich die
numerische Spiel-ID (`id`). Weitere Felder (`title`, `cover_image`, `price`, `authors`,
`tags`, `rating`, `screenshots` …) sind nirgends dokumentiert; Akeno liest sie nur, **wenn**
sie vorhanden sind, und erfindet nichts. Aus diesem Container nicht prüfbar.

## 5. Anmeldung ohne manuell erzeugten API-Schlüssel

itch.io bietet für Drittanwendungen OAuth 2.0 mit PKCE (ohne Client-Secret):

1. **QR-Code-Login (Device Authorization Grant, RFC 8628)** – genau für Konsolen gedacht:
   `POST /oauth/device` → QR-Code mit `verification_uri_complete` und `user_code` anzeigen →
   alle `interval` Sekunden `POST /oauth/device/poll` → `POST /oauth/token` mit
   `redirect_uri=urn:itchio:poll`. **Nur für von itch.io freigeschaltete Clients.**
2. **Autorisierungscode mit Out-of-band-Rückgabe** (`redirect_uri=urn:ietf:wg:oauth:2.0:oob`):
   itch.io zeigt nach der Zustimmung einen Code an, den man in Akeno einfügt; ohne den
   `code_verifier` der Konsole ist er wertlos. Braucht nur eine registrierte OAuth-App.
3. Implicit Flow (`response_type=token`) – veraltet; eine Weiterleitung auf die LAN-Adresse
   der Konsole scheitert, weil die Redirect-URI exakt registriert sein muss und sich die
   IP-Adresse der Konsole ändert (Ausnahme gilt nur für Loopback-Adressen).

Die Client-ID der itch-Desktop-App ist deren eigene und wird von Akeno **nicht** verwendet.

Benötigte Scopes: `profile:me profile:owned game:view:uploads`. Die Suche
(`/search/games`) ist keinem OAuth-Scope zugeordnet; ob ein OAuth-Schlüssel sie nutzen darf,
ist offen – Akeno fällt dann auf die Feeds zurück und sagt das.

### Was der Projektinhaber registrieren muss

Siehe Abschnitt „Einrichtung durch den Projektinhaber“ (folgt mit der Implementierung).

## 6. Implementierung

Folgt.
