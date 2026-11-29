// Akeno Gaming Hub - PokeMMO as a game of Akeno's own library, run by the Linux runtime.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// PokeMMO's official, unmodified Linux client (a GraalVM native image) is downloaded from PokeMMO itself, the way PokeMMO
// Prospero's updater does it (loader/src/updater.c, aa3ff9c): the zip's central directory and revision.txt are read with
// HTTP range requests, and only what a Linux x86-64 system runs is fetched (the binary and the data; no Windows/macOS/ARM
// binaries, launchers, logs or ROMs), every file checked against its CRC-32. PokeMMO publishes no checksum, so Akeno trusts
// the fixed official HTTPS address (certificate checked), the zip's CRCs and the ELF check of the binary. Nothing of
// PokeMMO's is part of Akeno.
//
// The player brings their own ROMs (Pokémon Black or White required; FireRed, Emerald, Platinum, HeartGold/SoulSilver
// optional); Akeno identifies them by the game code in their header (PokeMMO Prospero's loader/src/roms.c) and copies them
// into PokeMMO's ROM folder. Akeno neither provides nor points to ROMs.
//
// This does not depend on PokeMMO Prospero's PS5 title (PPSA98001): Akeno keeps its own copy of the client.
#pragma once

#include "net/http.hpp"
#include "play/library.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace akeno::pokemmo
{

constexpr const char *kLibraryId = "pokemmo";
constexpr const char *kClientUrl = "https://dl.pokemmo.com/download/PokeMMO-Client.zip"; // never taken from a catalog
constexpr const char *kProgram = "bin/linux/x64/PokeMMO";
constexpr const char *kFormat = "pokemmo-client"; // Game::format of the catalog entry (route "pokemmo")

// PokeMMO's terms (the Flathub listing of the official client links them; they could not be read from this build machine).
constexpr const char *kTermsUrl = "https://pokemmo.com/tos";
constexpr const char *kDownloadsUrl = "https://pokemmo.com/downloads/";

// ---- consent --------------------------------------------------------------------------------------------------------
// Akeno fetches the client only after the player has agreed in the hub to download it from PokeMMO and to accept
// PokeMMO's terms (they are accepted again in the client at login). Recorded in <library>/pokemmo/consent.txt.
bool consent_given();
bool record_consent(std::string &error);
void withdraw_consent(); // the next download asks again; an installed client stays
std::string consent_text(); // German, for the hub's question

std::string game_dir();   // <library>/pokemmo/game: the client
std::string roms_dir();   // <library>/pokemmo/roms: the player's ROMs (the client's /game/roms)
std::string config_dir(); // <library>/pokemmo/saves: the client's /game/config (settings, remembered login)
// The client's JVM options on a console (PokeMMO-NX and PokeMMO Prospero use the same).
std::vector<std::string> client_options();

// ---- ROMs ---------------------------------------------------------------------------------------------------------------
enum Game
{
    BlackWhite,
    FireRed,
    Emerald,
    Platinum,
    HeartGoldSoulSilver,
    kGames
};
const char *game_name(int game); // German
bool game_required(int game);

struct Rom
{
    std::string path;
    std::string code;     // the header's game code ("IRBO"), empty when none
    unsigned version = 0;
    int game = -1;        // Game, or -1: not one PokeMMO uses
    std::string note;     // German: what it is, or why it is not used
};
// Reads only the header (0xC0 bytes): GBA game code at 0xAC (fixed 0x96 at 0xB2), NDS game code at 0x0C.
Rom identify_rom(const std::string &path);

struct RomScan
{
    std::vector<Rom> files;  // every .nds/.gba (and compressed ones, with a note)
    int found[kGames];       // index into files, -1 when missing
    RomScan();
    bool ready() const { return found[BlackWhite] >= 0; }
    int count() const;
};
RomScan scan_roms(const std::vector<std::string> &folders);

struct ImportResult
{
    int copied = 0, present = 0, failed = 0;
    std::vector<std::string> lines; // German, one per game
};
// Copies (or hard-links, when the file system allows) one usable ROM per game from `sources` into `target`, unless that game
// is there already. The user's files are never changed.
ImportResult import_roms(const std::vector<std::string> &sources, const std::string &target);

// Why the profile cannot start now (German), or "" when it can: client, ELF check, Black/White, OpenGL.
std::string play_blocker(const GameProfile &profile, bool gl_available);

// ---- client download --------------------------------------------------------------------------------------------------------
// Byte ranges of the published zip. read() delivers [start, end] (inclusive) in chunks; it may stop early (connection lost),
// which the fetch notices from the byte count and resumes.
class RangeSource
{
  public:
    virtual ~RangeSource() = default;
    virtual bool probe(std::uint64_t &length, std::string &etag, std::string &error) = 0;
    virtual bool read(std::uint64_t start, std::uint64_t end, const std::function<bool(std::string_view)> &sink,
                      std::string &error) = 0;
};

struct Entry
{
    std::string name;
    std::uint32_t crc = 0, compressed = 0, size = 0, offset = 0;
    std::uint16_t method = 0, name_length = 0, extra_length = 0;
    bool executable = false;
};
// What a Linux x86-64 system runs: not other systems' binaries, launchers, logs or ROMs (updater.c's selection).
bool wanted_entry(const std::string &name);

struct Remote
{
    std::string etag, revision;
    std::uint64_t length = 0, download_bytes = 0;
    std::vector<Entry> entries; // wanted ones, in zip order
};
// Reads the zip's index and revision.txt. False with `error` (German).
bool check_client(RangeSource &source, Remote &remote, std::string &error);

using Progress = std::function<bool(std::uint64_t done, std::uint64_t total)>; // false cancels
// Downloads and unpacks every wanted entry into `folder` (empty), checking CRC-32 and size; resumes dropped transfers.
bool download_client(RangeSource &source, const Remote &remote, const std::string &folder, const Progress &progress,
                     std::string &error);

// The start profile for a client in game_dir().
GameProfile make_profile(const std::string &revision, const std::string &source_id);

// Ranges of `url` through Akeno's HTTP client (HTTPS, certificates checked by the platform).
std::unique_ptr<RangeSource> http_source(net::Client &http, const std::string &url, net::Cancel *cancel);

// The player's own copy of the official zip (downloaded from kDownloadsUrl themselves): ranges of a local file.
constexpr const char *kOfficialSource = "pokemmo-official"; // source_id: Akeno downloaded it (needs consent_given())
constexpr const char *kImportSource = "pokemmo-import";     // source_id: the player's own zip
std::unique_ptr<RangeSource> file_source(const std::string &zip);
// "PokeMMO-Client.zip" in the first of `folders` that has it, or "".
std::string find_client_zip(const std::vector<std::string> &folders);

// Installs or updates the client (refused for kOfficialSource without consent_given()): check, download into <library>/pokemmo/game.new, ELF check of the binary, swap with the
// previous client (kept until the new one is in place), record the ETag, write the profile. `note` reports the steps (German).
// Returns false with `error` (German); `revision` is the installed revision. An unchanged ETag with a client present skips
// the download.
bool install_client(RangeSource &source, const std::string &source_id, const std::function<void(const std::string &)> &note,
                    const Progress &progress, std::string &revision, std::string &error);

} // namespace akeno::pokemmo
