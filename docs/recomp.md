# Recompilations und Decomp-Ports: eigene Originale einrichten

Stand `01.006.000` (Agent 8). Akeno lädt oder liefert **nie** Spieldateien, ROMs, ISOs oder BIOS. Es liest
nur die Dateien, die du selbst in einen Importordner kopierst, erkennt sie und legt sie dorthin, wo der
installierte Port sie erwartet.

## Ablauf

1. Eigenen Dump in einen Importordner kopieren (auf der PS5 `/data/akeno/games` oder
   `/mnt/usbN/akeno/games`); er erscheint in der Bibliothek.
2. Akeno liest den Kopf (`runtime/runtimes.cpp`: N64-Titel und -Code, GBA/NDS-Code, GameCube/Wii-Disc-ID,
   PS1/PS2-Seriennummer) und bei Modulen bis 128 MiB die **SHA-1** (N64 in `.z64`-Reihenfolge).
3. `recomp::find_ports()` (`native/src/runtime/rom_import.*`) vergleicht mit den Katalogeinträgen:
   * **1000** – SHA-1 gleich einer Prüfsumme, die der Port in seinem Import-Profil veröffentlicht,
   * **900** – Disc-ID genau die, die das Profil verlangt (GameCube: `GZLE01`, `GZ2E01`, `GMSE01` …),
   * **500/400** – die Store-Seite nennt genau diese Disc-ID/Seriennummer (`SLUS-21590`, `SCUS-97133`),
   * sonst Plattform + Titelwörter (`match_ports()`), ohne Prüfsumme und so angezeigt.
   Ein Profil mit veröffentlichten Prüfsummen nimmt **nur** diese Fassungen (andere Region → abgelehnt).
4. Menüpunkt „<Port> installieren und Original einrichten": Akeno installiert den Port (GitHub-Asset nur
   mit veröffentlichtem SHA-256) und merkt sich den Import (`<Daten>/rom-imports.json`); ist die
   Installation fertig, kopiert Akeno den Dump an die Stelle aus dem Profil – `.n64`/`.v64` werden zu
   `.z64`, der Dateiname wird der erwartete (`baserom.us.z64`, `pd.ntsc-final.z64` …). Ist der Port schon
   installiert: „Original in <Port> einrichten". Vorhandene andere Dateien werden nie überschrieben.
5. Den ersten Start (z. B. ROM → `sm64.o2r`, `oot.o2r`) macht der Port selbst.

## Import-Profile aus dem RecompStore

Der RecompStore-Katalog (`https://www.recompstore.com/catalog.json`) beschreibt in `newerStoreApps` pro
Port ein `setup` mit Slots (`key`, `kind`, `to`, `ext`, `sha1`, `name`, `n64`, `discId`, `made`) und
optional `dataDir`. Akeno las diese Liste bisher gar nicht; jetzt zuerst (sie gewinnt gegen ältere Kopien).
Live geprüft am 29.11.2026: **237** Einträge statt 162 (75 nur in `newerStoreApps`), **58** mit Import-Profil, **9** Slots mit
veröffentlichter SHA-1, **4** mit Disc-ID. Sicherheitsregeln beim Lesen: `dataDir` nur unter `/data/`
ohne `..`, `to` nur relativ ohne `..`, Dateinamen ohne `/`; sonst fällt der Slot weg.

| `kind` | Bedeutung | Akeno |
|---|---|---|
| `file` | Datei kopieren (ROM, `.pk3`, `.mpq`, `.esm`, `.o2r` …) | ✅ kopiert, prüft Endung und SHA-1 |
| `image` | Disc-Image unverändert kopieren (GameCube) | ✅ kopiert in Stücken (GB-große Dateien) |
| `iso`, `stfs`, `arcade` | Xbox-/Xbox-360-Image oder Paket **entpacken** | ⬜ erkannt und angezeigt; Entpacken kann Akeno noch nicht (Hinweis im Menü) |

## Projekte: Stand und Rechtslage (ehrlich)

| Projekt | Auf der PS5 | Original | Akeno |
|---|---|---|---|
| Super Mario 64 – Ghostship (HarbourMasters), PS5-Port griches/PS5_Ghostship | RecompStore `PPSA99310` | eigenes ROM US/JP, SHA-1 vom Port veröffentlicht (`9bef1128…`, `8a20a5c8…`) | ✅ Erkennung per SHA-1, Kopie als `baserom.us.z64` |
| Ship of Harkinian (OoT), damiantw/PS5_Shipwright | `PPSA99320` | eigenes ROM; SoH prüft die Fassung selbst | ✅ Kopie nach `/data/soh` (ohne Prüfsumme im Profil) |
| 2 Ship 2 Harkinian (MM), mshivam019/tmm64-ps5 | `PPSA99621` | `mm.o2r`, am PC erzeugt | ✅ `.o2r`-Datei nach `assets/` |
| Zelda64Recomp (N64Recomp, MM) | offizielle Releases nur für PC/Linux/macOS; kein PS5-Port im Katalog | – | nicht gelistet |
| Perfect Dark / GoldenEye (Decomp-Port, Dab's Mod) | `PPSA64007`, `PPSA64008` | eigene ROMs (USA, Rev 1) | ✅ Kopie als `data/pd.ntsc-final.z64`, `added-content/goldeneye.z64` (ohne Prüfsumme) |
| Conker, DK64, Rush 2, Wave Race 64 (Recomps) | RecompStore | eigene ROMs, teils mit SHA-1 | ✅ |
| Mario Kart 64 (SpaghettiKart) | nur PC; „Kart PS5" im Katalog ist Mario Kart Wii | – | nicht gelistet |
| Sonic | Sonic Robo Blast 2 / Ring Racers sind eigenständige, freie Spiele (Akeno-Katalog, extern); RSDK-Decomps (Mania/CD) haben keinen PS5-Port im Katalog | – | nichts Neues |
| Pokémon-Decomps (pret) | erzeugen ROMs, keine offiziell veröffentlichten nativen Ports | – | nicht gelistet; PokeMMO (eigenes NDS-ROM) bleibt |
| GTA re3 / reVC | 2021 per DMCA von Take-Two entfernt, Klage anhängig gewesen | – | **nicht gelistet, keine Quellen** |
| GTA IV / VCS Reloaded (RecompStore) | Fremdeinträge im RecompStore, eigenes Original nötig | eigene Disc | wie gelistet; verschwinden aus Akeno, sobald der RecompStore sie entfernt |

Akeno kuratiert die RecompStore-Einträge nicht neu; es zeigt sie mit ihrem Hinweis auf das benötigte
Original und installiert nur Assets mit GitHub-SHA-256.

## Stufen

| Funktion | Implementiert | Unter Linux getestet | Für PS5 kompiliert | Auf PS5 gestartet | Gameplay verifiziert |
|---|---|---|---|---|---|
| `newerStoreApps` + Import-Profile lesen | ✅ | ✅ (Unit-Test, Live-Katalog geparst) | ✅ | ⬜ | — |
| SHA-1 / Byte-Reihenfolge / Disc-ID-Abgleich | ✅ | ✅ (FIPS-Testvektoren, simulierte Dumps) | ✅ | ⬜ | — |
| Port installieren und Original einrichten (wartender Import) | ✅ | ✅ (Kopie/Umwandlung im Test; UI-Ablauf nur im Host-Build) | ✅ | ⬜ | ⬜ |
| Xbox-ISO/STFS entpacken | ⬜ Geplant | — | — | — | — |

## Für den Konsolentest

* Eigenes SM64-ROM (`.v64`) nach `/data/akeno/games`, in der Bibliothek öffnen → „SHA-1 stimmt …", „Super Mario 64
  installieren und Original einrichten" → nach der Installation liegt `baserom.us.z64` im Titelordner,
  der Port startet und erzeugt `sm64.o2r`.
* Falsche Region → „Nicht die Fassung, die der Port unterstützt".
