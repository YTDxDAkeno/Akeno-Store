# itch.io in Akeno – dynamischer Store

Stand: 2026-11-28 · Status: **kompiliert** (Host und PS5), **Host getestet** (Tests und
Screenshot-Tour gegen die echten itch.io-Feeds), **PS5 ungetestet**.

Dieses Dokument hält fest, über welche **offiziellen** Schnittstellen Akeno itch.io als
vollständigen, dynamischen Store einbindet, was diese Schnittstellen liefern – und vor allem,
was sie **nicht** liefern. Akeno nutzt ausschließlich die öffentlichen RSS-Feeds, die
offizielle API unter `api.itch.io` und die öffentliche `data.json` einer Spielseite. Es gibt
kein Auslesen von HTML-Seiten und keine Nachahmung des Download-Ablaufs im Browser.

## 0. Nachmessung und Neuerungen 01.006.000 (2026-11-29)

### 0.1 Gemessene Anfragen (aus diesem Container, curl, je ≥ 1 s Abstand)

| Anfrage | Antwort |
|---|---|
| `GET https://itch.io/robots.txt` | 200, 249 B. `Disallow: /search`, `/embed/`, `/checkout/`, `/game/download/`, `/bundle/download/` …; `Sitemap: https://itch.io/sitemap.xml` |
| `GET /games.xml`, `?page=50`, `?page=100`, `?page=200` | 200, je ~28–29 KB, **36** `<item>` |
| `GET /games.xml?page=201` (und 206, 212, 225, 250, 278–300, 500) | **404**, 7989 B |
| `GET /games/newest.xml?page=200` / `?page=201` | 200 (36) / **404** |
| `GET /games/genre-visual-novel.xml?page=200` / `?page=201` | 200 (36) / **404** |
| `GET /games/tag-visual-novel.xml` | 301 → `genre-visual-novel` |
| `GET /games/newest/platform-linux/tag-dating-sim.xml?page=30` | 200, 36 |
| `GET /games/nsfw.xml`, `/games/tag-dating-sim.xml`, `/games/on-sale.xml` | 200, je 36 |
| `GET /games/on-sale.xml` (Inhalt) | `<price>$3.39</price><currency>USD</currency><discountpercent>15</discountpercent><fullPrice>$3.99</fullPrice><saleends>…` |
| `GET /sitemap.xml` | 200, 9855 B: Index mit `sitemaps/games*.xml` (49 Dateien), `browse.xml`, `jam_games*`, `users*` … |
| `GET /sitemaps/games_2.xml`, `games_48.xml` | 200, ~3,2–3,4 MB, je **50 000** `<loc>` (nur Adressen `https://<dev>.itch.io/<spiel>`, keine Metadaten) |
| `GET /sitemaps/browse.xml` | 200, 67 KB, 1165 Listen-Adressen, davon 1006 unter `games/` (10 `genre-*`, 672 `tag-*`, 8 `platform-*`, 186 `lang-*` …) |
| `GET /games/newest?page=2&format=json` | 200, 51 KB JSON `{"num_items":36,"page":2,"content":"<div class=\"game_cell …"}` – HTML-Schnipsel für das Endlos-Scrollen der Website |
| `GET https://api.itch.io/profile`, `/search/games?query=tux` ohne Schlüssel | **401** `{"errors":["authentication required"]}` |
| `GET https://img.itch.zone/…/315x250%23c/….png` | 200, `image/png`, 30 277 B, `cache-control: max-age=315360000` |
| `GET https://<dev>.itch.io/<spiel>/data.json` | vom Proxy dieses Containers gesperrt (403 connect_rejected) |
| `GET https://itch.io/docs/api/serverside` | 200, 68 KB; dokumentiert nur `/profile`, `/profile/games`, `/profile/owned-keys`, `/profile/collections`, `/credentials/info`, `/wharf/latest`, Download-Schlüssel-Prüfung |

**Ratenlimit-Header:** Weder Feeds noch API senden `X-RateLimit-*` oder `Retry-After` bei
normalen Antworten (Feeds: nur `cf-cache-status`, `x-cache-status`). Die Grenze zeigt sich nur
als HTTP 429; Akeno hält 1,6 s Abstand bei Feeds und 300 ms bei der API und wertet
`Retry-After` aus, falls er bei 429 kommt. go-itchio drosselt sich selbst auf 8 Anfragen/s
(Burst 15) – das ist die einzige veröffentlichte Zahl.

**go-itchio (Klon 2026-11-29), alle Pfade:** `/games/%d`, `/games/%d/uploads`,
`/games/%d/download-sessions`, `/uploads/%d`, `/uploads/%d/builds`, `/builds/%d`,
`/search/games`, `/search/users`, `/users/%d`, `/profile`, `/profile/owned-keys`,
`/profile/owned-bundles`, `/profile/collections`, `/collections/%d/collection-games`,
`/bundles/%d/bundle-games`, `/oauth/device`, `/oauth/token`, `/wharf/*`. **Kein** Endpunkt
liefert Screenshots, lange Beschreibungen, Bewertungen oder eine Währung (`min_price` in
Cent). Alle brauchen einen Schlüssel/OAuth-Token; mit dem eigenen Schlüssel des Spielers sind
sie nutzbar (die itch-App tut genau das), `/search/games` ist aber nicht Teil der
öffentlichen Doku.

### 0.2 Was daraus folgt

- **Jede Feed-Liste endet nach 200 Seiten = 7200 Spielen.** Das ist eine Grenze von itch.io,
  nicht von Akeno. Akeno lädt jede Rubrik ohne eigene Obergrenze bis zu diesem Ende (das
  Seitenfenster hält 6 Seiten im Speicher, ältere werden verworfen und beim Zurückscrollen
  neu geladen, aus dem Disk-Cache wenn möglich).
- **Gesamtkatalog:** Die neue Rubrik „Gesamtkatalog (alle Feeds)“ geht nacheinander
  `newest`, dann alle Genres, dann alle Tags aus `sitemaps/browse.xml` durch (je bis zu 7200),
  jedes Spiel erscheint nur einmal (`CatalogWalk`). Theoretisch bis zu 683 × 7200 ≈ 4,9 Mio.
  Plätze; tatsächlich erreichbar sind alle Spiele, die neu genug sind, um in mindestens einer
  Genre-/Tag-Liste unter den neuesten 7200 zu stehen. **Ältere Spiele in großen Tags ohne
  kleinen Tag sind über Feeds nicht erreichbar.** Das sind die rund 2,4 Mio. Projekte aus der
  Sitemap (inkl. Assets, Bücher, Tools) nicht alle.
- Die Spiele-Sitemap (2,4 Mio. Adressen) wird **nicht** genutzt: Sie enthält nur Adressen, und
  jede Metadaten-Abfrage ginge an die Subdomain (`data.json`) – 2,4 Mio. Anfragen wären
  Massen-Abruf gegen die Absicht der Sitemap (Suchmaschinen).
- `?format=json` und `/search` sind **Website-intern** (HTML-Schnipsel bzw. robots.txt
  `Disallow: /search`). Akeno nutzt beides nicht.
- **Suche:** mit Konto `api.itch.io/search/games` (Volltext, seitenweise). Ohne Konto ist die
  einzige erlaubte Näherung der Tag-Feed des Suchbegriffs (z. B. „Dating Sim“ →
  `tag-dating-sim`); die Liste trägt den Hinweis „Ohne itch.io-Konto gibt es keine
  Volltextsuche“.
- **Preise mit Währung:** Feeds nennen `<currency>` → Akeno zeigt z. B. „$3.39 USD (−15 %,
  statt $3.99)“. Die API nennt keine Währung → dort weiter „ab 4,99“.
- Screenshots, Bewertung, Autoren: nur aus `data.json` der Spielseite (auf der Konsole
  erreichbar, hier gesperrt, also **nur mit Testdaten geprüft**). Bilder kommen von
  `img.itch.zone` (jetzt hier erreichbar, gemessen).

### 0.3 Bild-Cache

Neues Modul `native/src/net/image_cache.{hpp,cpp}` (`ImageDiskCache`): LRU über die
Dateigröße (Standard 256 MiB, Einzelbild ≤ 8 MiB), überlebt Neustarts, merkt sich
fehlgeschlagene Adressen (neuer Versuch nach 10 min, höchstens 3 Versuche), damit die Kachel
den Platzhalter zeigt statt jede Sekunde neu zu laden. **Noch nicht in `ui/images.cpp`
eingebunden** – das gehört Agent 8 (Kacheln/Cover-Cache); die bisherige Disk-Ablage dort ist
unbegrenzt.

### 0.4 Jugendschutz (Deutschland, JMStV) – kurz

- Standard: **aus**. Erwachsenen-Inhalte (Stichwörter, Feeds `nsfw`, Tags wie `tag-adult`)
  werden ausgeblendet, auch im Gesamtkatalog und in den Sitemap-Tags.
- Einschalten verlangt jetzt eine **ausdrückliche Altersbestätigung**: erster Druck zeigt
  „Ich bin mindestens 18 Jahre alt …“, erst ein zweiter Druck innerhalb von 10 s (frühestens
  nach 0,3 s) schaltet ein. Ausschalten wirkt sofort (`stores/age_gate.hpp`).
- Rechtliche Einordnung (keine Rechtsberatung): Nach § 5 JMStV genügt für
  entwicklungsbeeinträchtigende Inhalte („ab 18“) ein technisches Mittel oder eine
  Alterskennzeichnung, die von Jugendschutzprogrammen bzw. der Gerätekontrolle ausgewertet
  wird. **Pornografische und schwer jugendgefährdende Inhalte** (§ 4 Abs. 2 JMStV) dürfen
  nur in geschlossenen Benutzergruppen mit Altersverifikation (persönliche Identifizierung)
  angeboten werden; eine Selbstbestätigung reicht dafür **nicht**. Akeno ist kein Anbieter
  dieser Inhalte (es zeigt itch.io-Feeds an), kann aber keine KJM-konforme
  Altersverifikation leisten. Deshalb: Standard aus, Bestätigung durch den Nutzer, Hinweis
  auf die PS5-Kindersicherung, und Akeno lädt solche Inhalte nie ohne diese Einstellung.
  itch.io selbst blendet als „adult“ markierte Projekte in anonymen Feeds weitgehend aus.

### 0.5 Formate

| Format | Status |
|---|---|
| `.zip` | wie bisher (miniz) |
| `.tar`, `.tar.gz`, `.tgz` | **neu**: eigener Leser `core/tar.{hpp,cpp}` (ustar, pax-`path`, GNU-Langnamen; gzip mit miniz `tinfl`, CRC-Prüfung). Links, Geräte, `..`, doppelte Namen werden abgelehnt. |
| `.tar.xz`, `.7z`, `.rar` | **nicht** installierbar: kein Decoder im Build. libarchive (BSD) könnte alle drei lesen, braucht aber für `.xz` liblzma und eine PS5-Portierung; das ist offen. unrar hat eine GPL-inkompatible Lizenz und kommt nicht in Frage. Solche Uploads zählen in der Upload-Auswahl als „nicht installierbar“. |

Upload-Auswahl und Kaufprüfung bleiben wie in Abschnitt 6: ein kostenpflichtiges Spiel wird nur
mit einem `download_key_id` aus `/profile/owned-keys` geladen, sonst höchstens eine Demo.

### 0.6 Andere Anbieter

| Anbieter | Schnittstelle | Befund |
|---|---|---|
| Game Jolt | `gamejolt.com/site-api/web/discover/games?section=hot` (200) | Das ist die **Website-interne** API; die dokumentierte `api.gamejolt.com/api/game/v1` ist nur für Trophäen/Punkte und hat keinen Katalog. Katalog und Kompatibilität sind getrennt (Browser-Spiele → HTML5-Runtime, Rest → extern). Nur eine Seite „hot“. Empfehlung: bei Game Jolt nachfragen, ob die site-api für Clients erlaubt ist, bevor sie tiefer genutzt wird. |
| GOG | `catalog.gog.com/v1/catalog` (200, keine Ratenlimit-Header) | Öffentlich, seitenweise: `limit=48&page=2` → `"pages":139,"productCount":6657`, enthält `screenshots`. Akeno lädt bisher nur Seite 1 der Gratisspiele (Provider-Schnittstelle ohne Seiten). Download nur über GOG-Konto → extern. Nicht geändert. |
| Epic | Gratis-Aktion (statisch) | nur Hinweise, kein Download. |

### 0.7 Stufen (01.006.000)

| Funktion | Stufe |
|---|---|
| Gesamtkatalog über alle Feeds, Dedupe, 200-Seiten-Ende | Implementiert · Unter Linux getestet (Tests mit Testdaten; Feed-Grenzen live gemessen) |
| Preise mit Währung und Vollpreis | Implementiert · Unter Linux getestet |
| `.tar`/`.tar.gz`-Installation | Implementiert · Unter Linux getestet (Leser), Installer-Pfad nur kompiliert |
| `ImageDiskCache` | Implementiert · Unter Linux getestet · nicht eingebunden |
| Altersbestätigung | Implementiert · Unter Linux getestet (Logik), UI kompiliert |
| PS5 | Für PS5 kompiliert (`bash ps5/build.sh`, BUILD_JOBS=2, eboot signiert, PPSA90410.zip) · nicht auf PS5 gestartet |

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

Aus diesem Container nicht erreichbar: `*.itch.io` (also `data.json`) und `api.itch.io` mit
einem echten Schlüssel (`img.itch.zone` und `static.itch.io` sind seit 2026-11-29 erreichbar). Alles, was davon abhängt, ist nach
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

### Was Akeno davon umsetzt

| Weg | Status | Voraussetzung |
|---|---|---|
| **Verbindungsseite im WLAN** (API-Schlüssel auf dem Handy einfügen) | umgesetzt, Host getestet | keine |
| Verbindungsseite + **itch.io-Anmeldung mit Code** (Autorisierungscode, PKCE, OOB) | umgesetzt, nur mit Testdaten geprüft | registrierte OAuth-App, Client-ID in Akeno |
| **QR-Code-Login** (Device Grant) | umgesetzt, nur mit Testdaten geprüft | OAuth-App **mit Freigabe durch itch.io** |
| Schlüssel eintippen / aus Datei lesen | wie bisher | keine |

Akeno liefert **keine** Client-ID aus und täuscht keinen Login vor: Ohne Konfiguration
erklärt der QR-Login-Bildschirm, was fehlt, und verweist auf die Verbindungsseite.

### Was der Projektinhaber registrieren muss

1. Auf itch.io unter *Einstellungen → OAuth applications* eine Anwendung „Akeno Gaming Hub“
   anlegen. Redirect-URI zunächst `urn:ietf:wg:oauth:2.0:oob` (für die Code-Anmeldung auf der
   Verbindungsseite).
2. Für den QR-Code-Login beim itch.io-Support eine Freigabe beantragen, Betreff laut Doku:
   **„OAuth application request: QR code login (device authorization grant)“**, mit Client-ID,
   Plattform (PS5-Homebrew, Akeno Gaming Hub) und Zweck (Spiele des Nutzers auflisten und
   herunterladen). Nach der Freigabe die Redirect-URI auf **`urn:itchio:poll`** ändern. (Ob eine
   App beide Redirect-URIs zugleich haben kann, sagt die Doku nicht; mit `urn:itchio:poll`
   funktioniert nur noch der QR-Login, die Verbindungsseite mit API-Schlüssel bleibt immer.)
3. Scopes: `profile:me profile:owned game:view:uploads`.
4. Die Client-ID in Akeno eintragen – eine der beiden Möglichkeiten:
   - Datei `<Datenordner>/itch-oauth.json` (auf der PS5 `/data/akeno/itch-oauth.json`):
     `{"client_id":"…","device_grant":true}` (`device_grant` nur nach der Freigabe);
   - oder beim Bauen `-DAKENO_ITCH_CLIENT_ID="…"` (und `-DAKENO_ITCH_DEVICE_GRANT=1`).
   Eine Client-ID ist kein Geheimnis (OAuth ohne Client-Secret, PKCE schützt den Ablauf).

### Die Verbindungsseite (LAN-Pairing)

Vorbild: die ROM-Upload-Seite von PokeMMO Prospero (GPL-3.0) – BSD-Sockets, `poll()`-Schleife,
kurze Zeitlimits.

- Läuft **nur**, solange der Bildschirm „itch.io verbinden“ offen ist (Ports 8090–8099), und
  schließt nach Erfolg, nach 10 Minuten oder mit dem Bildschirm.
- QR-Code: `http://<Konsolen-IP>:<Port>/#pin=<PIN>`. Die IP ermittelt Akeno wie PokeMMO Prospero
  über einen verbundenen UDP-Socket (es wird kein Paket gesendet). Die PIN steht im
  Fragment-Teil, den Browser nie an Server schicken, und zusätzlich groß auf dem Fernseher.
- Einmal-PIN (6 Ziffern), Vergleich in konstanter Zeit, nach **5 Fehlversuchen gesperrt**.
- Nur `GET /`, `GET /status`, `POST /pair`; Kopf ≤ 8 KiB, Inhalt ≤ 4 KiB, kein
  `Transfer-Encoding`, eine Verbindung zur Zeit mit 5 s Zeitlimit; Antworten mit
  `Cache-Control: no-store`, `X-Frame-Options: DENY`, strenger Content-Security-Policy.
- Eingaben werden geprüft (Schlüssel: 20–128 Zeichen `[A-Za-z0-9_.-]`), dann fragt Akeno
  `GET /profile` bei itch.io; erst ein gültiges Konto wird gespeichert
  (`<Datenordner>/secrets/itch-api-key`, wie bisher).
- Zufall: `/dev/urandom`; fehlt es in der Sandbox, ein zeitbasierter Hash (protokolliert) –
  deshalb zusätzlich Versuchslimit und kurze Laufzeit.

## 6. Implementierung

| Datei | Inhalt |
|---|---|
| `native/src/stores/itch_store.hpp/.cpp` | Parser (Feed, data.json, API-Spiel, Suche, Uploads, owned-keys), Feed-Adressen, Kompatibilität, Upload-Auswahl, Seitenfenster, Ratenbremse, Disk-Cache, `resolve_install` |
| `native/src/stores/itch_service.cpp` | `itch::Store`: ein Hintergrund-Thread für alle Anfragen, Listen, Details, Käufe |
| `native/src/stores/itch_login.hpp/.cpp` | PKCE, OAuth (Device Grant, Code), Schlüsselprüfung, Verbindungsseite |
| `native/src/ui/store_itch.cpp` | der itch.io-Modus des Store-Tabs, Detailseite, Verbindungsbildschirm |
| `native/src/stores/discovery.cpp` | der klassische itch.io-Anbieter installiert jetzt über `itch::resolve_install` |
| `native/src/net/*`, `platform/*_http.cpp` | Formular-POST (curl / sceHttp Methode 1) für OAuth |

Kleine, abgegrenzte Haken in `ui/app.cpp`/`app.hpp` (Konstruktor, `press`, Tastatur,
`update`, `draw`, Hinweise, Store-Filterliste, itch.io-Menü, Diagnose) und `main.cpp`
(L2/R2 als Einzeldruck, `[`/`]` am Host, drei Bilder in der Screenshot-Tour).

### Bedienung

Store-Tab → **„itch.io: ganzer Store“** → Kreuz/Rechts.

- Links die Rubriken: Beliebt, Neu & beliebt, Neuerscheinungen, Top bewertet, Bestseller,
  Kostenlos, Kostenpflichtig, Im Angebot, RPG Maker 2000/2003, Browser (HTML5), Multiplayer,
  Singleplayer, Horror, Abenteuer, Rollenspiele, Simulation, Dating-Sims, Visual Novels,
  Fanprojekte, Meine Spiele (Konto) und – nur mit „Inhalte für Erwachsene“ – Ab 18 (NSFW).
  L2/R2 wechselt die Rubrik von überall.
- Oben die Filterleiste: Sortierung, Plattform, Engine („made with“), Preis,
  Akeno-Kompatibilität. Kreuz = nächster Wert, Quadrat = voriger Wert.
- Dreieck: Suche über die Bildschirmtastatur. Mit Konto über die API, ohne Konto über den
  passenden Tag-Feed (die Feeds haben keine Suche; der Hinweis steht über dem Raster).
- Raster mit 5 Spalten; zwei Reihen vor dem Ende lädt die nächste Seite. Quadrat lädt die
  Rubrik neu (Cache umgehen).
- Detailseite: Cover, Preis, Plattformen, Engine, Genre, Daten, Bewertung (nur falls
  `data.json` sie nennt), Kompatibilitätsstatus mit Begründung, Dateien mit Größe, Plattform
  und Version (mit Konto) und die Datei, die installiert würde. Aktionen: Installieren /
  Spielen / Konto verbinden / Kauf erforderlich (QR zur Store-Seite) / Store-Seite (QR).

### Kompatibilitätsstatus

Abgeleitet aus Plattformen, Engine („made with“-Filter der Liste) und `runtime_integrated()`.
Weil der Status bei jeder Anzeige neu berechnet wird, werden Spiele **automatisch
installierbar**, sobald eine andere Runtime (HTML5, Windows, Linux, Java, Godot, Ren'Py …)
als eingebaut gemeldet wird.

| Status | Wann |
|---|---|
| Direkt installierbar | eine eingebaute Runtime passt sicher (heute: RPG Maker 2000/2003 mit Windows-Dateien → EasyRPG) |
| Experimentell | eine eingebaute Runtime passt wahrscheinlich (z. B. „made with RPG Maker“ ohne Version) |
| Noch nicht getestet | Engine unbekannt, Windows-Dateien vorhanden – **wird bei der Installation analysiert**; installiert wird nur, was `detect_game()` als spielbar erkennt |
| Kompatible Runtime erforderlich | die passende Runtime ist geplant, aber nicht eingebaut (HTML5, Windows, Linux, Ren'Py, Godot, Java …) |
| Derzeit nicht kompatibel | nur macOS/Android, keine Dateien, nur Formate außer ZIP, oder Dateien auf fremden Seiten |

Mit der Dateiliste (Konto) prüft Akeno zusätzlich, ob wirklich ein passendes ZIP existiert.
Auf der Konsole ist keiner dieser Fälle getestet.

### Installation

`resolve_install`: Spiel-ID (aus der Liste oder `data.json`) → `GET /games/:id` (Preis) →
bei Preis > 0 der Kaufnachweis über `/profile/owned-keys?game_ids=…` → `GET
/games/:id/uploads[?download_key_id=…]` → Auswahl nach Ziel-Runtime (HTML5: `html`-ZIP;
EasyRPG/Windows: Windows-ZIP; Linux: Linux-ZIP; Vollversion vor Demo, größeres Archiv vor
kleinerem; nie `external`, nie Vorbestellungen, nur ZIP) → `/uploads/:id/download` mit
derselben `download_key_id` → signierte Adresse. Ein kostenpflichtiges Spiel ohne Schlüssel
erreicht `/download` nie (Test `test_itch_install_resolve`). Danach wie bisher: Download mit
Größenprüfung, Entpacken, `detect_game()`, Bibliotheksprofil.

## 7. Speicher, Cache und Ratenlimits

- **Seitenfenster:** pro Liste höchstens 6 Seiten à 36 Einträge im Speicher (ein Drittel vor,
  der Rest nach dem Fokus; am Listenende zurückgeschoben). Weiter entfernte Seiten geben ihre
  Einträge frei und werden beim Zurückblättern neu (meist aus dem Disk-Cache) geladen.
  Höchstens 5 Listen und 40 Detailseiten im Speicher (LRU).
- **Duplikate:** verschiebt sich ein Feed zwischen zwei Seitenabrufen, zeigt Akeno ein Spiel
  der Nachbarseite nicht doppelt.
- **Disk-Cache** unter `<Cache>/itch/` mit Ablaufzeit: Feeds 15 min (Neuerscheinungen 5 min),
  `data.json` 24 h, API-Spiel 6 h, Dateilisten 1 h, Käufe 30 min. Beim Start werden Einträge
  älter als 7 Tage und alles über 3000 Dateien gelöscht. Schlägt eine Anfrage fehl, zeigt
  Akeno die abgelaufene Kopie mit dem Hinweis „offline (aus dem Cache)“.
- **Aktualisierung:** eine Rubrik, die älter als ihre Ablaufzeit ist, beginnt beim nächsten
  Öffnen von vorn – neue Spiele erscheinen so ohne Neustart.
- **Ratenbremse:** Feeds und Spielseiten höchstens alle 1,6 s, API alle 0,3 s (der offizielle
  Client erlaubt 8/s). HTTP 429/503: `Retry-After` oder 8 s, dann verdoppelt bis 5 min; die
  Seite wird danach erneut versucht, die Oberfläche zeigt die Wartezeit. Rubrikwechsel mit
  0,35 s Verzögerung, damit Durchblättern keine Anfragen auslöst. Ein Kompatibilitätsfilter,
  der in 5 Seiten nichts findet, pausiert (Quadrat sucht weiter).
- Alle Netzwerkarbeit läuft im Hintergrund-Thread; die Oberfläche liest nur Momentaufnahmen.

## 8. Ehrliche Grenzen

- **Kein vollständiger Katalog über eine Schnittstelle:** Die Feeds liefern Seite für Seite,
  was itch.io in der jeweiligen Rubrik zeigt; das ist der vollständige öffentliche Weg, aber
  keine Gesamtliste mit Anzahl.
- **Keine Suche ohne Konto** (kein Such-Feed). Die API-Suche ist nicht öffentlich dokumentiert;
  OAuth-Schlüssel dürfen sie eventuell nicht nutzen (Akeno fällt dann auf den Tag-Feed zurück).
- **Keine Bewertungen, keine Screenshots, keine langen Beschreibungen** über die offiziellen
  Schnittstellen; nur was `data.json` gegebenenfalls nennt. Der Entwicklername ist ohne
  `data.json`/API nur die Subdomain.
- **Dateigrößen und Versionen nur mit Konto.**
- **NSFW:** Die Feeds tragen kein Kennzeichen; Akeno filtert nach Stichwörtern und zeigt die
  Rubrik „Ab 18“ nur mit der Einstellung. Die API-Suche zeigt Erwachseneninhalte nur, wenn
  das Konto sie auf itch.io erlaubt.
- Preise aus der API stehen ohne Währung (die API nennt keine) als „ab 12,99“.
- Installierbar sind heute nur ZIP-Archive; RAR/7z/Installer/JAR werden als „nicht
  kompatibel“ ausgewiesen. Java-Spiele (`.jar`) brauchen eine Erweiterung, sobald die
  Java-Runtime da ist.
- Aus diesem Container nicht erreichbar und daher nur mit Testdaten geprüft: `*.itch.io`
  (data.json), `img.itch.zone` (Cover: die Kacheln bleiben neutral bzw. zeigen „Kein Cover vom
  Anbieter“), `api.itch.io` mit echtem Schlüssel, OAuth mit echter Client-ID.

## 9. Testergebnisse (2026-11-28)

| Prüfung | Ergebnis |
|---|---|
| `make -C native test` | **704 Prüfungen, 0 Fehler**. Neu: `test_itch_store` (Feed-Parser, Feed-Adressen, Kompatibilität inkl. automatischer Freischaltung, Uploads mit `traits`/`p_windows`/`platforms`, Upload-Auswahl, API-Spiel, Suche, owned-keys, data.json, Seitenfenster mit Eviction und Duplikaten, Ratenbremse, Disk-Cache), `test_itch_install_resolve` (Kaufprüfung, `download_key_id`, kein `/download` ohne Kauf, 401), `test_itch_engine` (Hintergrund-Thread, Nachladen, Suche ohne Konto, Details, Cache-Wiederverwendung, 429), `test_itch_login` (PKCE-Testvektor RFC 7636, Formular-/HTTP-Grenzen, PIN-Sperre, echte Loopback-Anfragen an die Verbindungsseite, kompletter Device-Grant-Ablauf mit Testdaten) |
| `make -C native app` | kompiliert ohne neue Warnungen |
| Screenshot-Tour (Host, offscreen) | 12 Bilder; `10-itch-store`: Rubrik „Beliebt“ mit 36 echten Spielen aus `https://itch.io/games.xml`, Status je Kachel, Preise; `11-itch-detail`: Detailseite (data.json hier nicht erreichbar, der Hinweis sagt das); `12-itch-verbinden`: Verbindungsseite lief auf Port 8090 und schloss mit dem Bildschirm |
| `bash ps5/build.sh` (BUILD_JOBS=2) | **kompiliert**, `eboot.bin` signiert, Modulprüfung bestanden, `PPSA90410.zip` erzeugt |
| PS5 | **ungetestet** – insbesondere: sceHttp-POST (Methode 1) für OAuth, Sockets/Port 8090 in der Titel-Sandbox, `/dev/urandom` im Titel, Cover von `img.itch.zone` |
