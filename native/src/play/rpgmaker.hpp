// Akeno Gaming Hub - RPG Maker 2000/2003 games in the library: RTP state and saves.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Works on the game's files only (no liblcf in Akeno's core): RPG_RT.ini, a minimal
// reader of RPG_RT.ldb's System chunk, the save folder, and the EasyRPG log of the
// last start (<data>/library/<id>/config/EasyRPG-Player.log).
#pragma once

#include "play/library.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace akeno::rpgmaker
{

// What RPG_RT.ldb says about the game (zero/empty when the file cannot be read).
struct DatabaseInfo
{
    bool valid = false;
    int engine = 2000;          // 2000 or 2003 (System.ldb_id)
    std::string system_name;    // System/<name>: window skin (raw bytes, game code page)
    std::string title_name;     // Title/<name>
    std::string cursor_se;      // Sound/<name>
    std::string title_music;    // Music/<name>
};
DatabaseInfo read_database(const std::string &game_folder);

enum class Rtp
{
    NotNeeded,   // RPG_RT.ini FullPackageFlag=1, or every referenced asset is in the game
    Installed,   // the game needs the RTP and Akeno found it
    Missing,     // the game uses RTP files and no RTP was found (or the log names missing files)
    Unknown,     // no FullPackageFlag and no clear evidence either way
};

struct RtpStatus
{
    Rtp state = Rtp::Unknown;
    int engine = 2000;
    bool full_package = false;
    std::string folder;               // <data>/rtp/2000 or /2003, where the user puts it
    std::string root;                 // the folder in there that holds CharSet/, System/ ... (empty: none)
    std::vector<std::string> missing; // assets the game references and does not ship ("System/xyz")
    std::string summary;              // one German line for the profile menu
};
std::string rtp_folder(int engine); // <data>/rtp/2000|2003
// The folder inside `dir` (itself or up to two levels below) that holds an RTP's asset folders.
std::string find_rtp_root(const std::string &dir);
RtpStatus rtp_status(const GameProfile &profile);
// German instructions: what to download from where and where to put it.
std::string rtp_advice(const RtpStatus &status);
// The --rtp-path for the player: the found RTP root of the game's engine, or "".
std::string rtp_path_for(const GameProfile &profile);

struct SaveSlot
{
    int slot = 0;              // Save01.lsd -> 1
    std::string path;
    std::uint64_t size = 0;
    std::int64_t modified = 0; // unix time
};
std::vector<SaveSlot> list_saves(const std::string &saves_folder);
std::string format_save(const SaveSlot &save); // "Slot 3 · 28.11.2026 14:05 · 12 KB"
std::string backup_root(const std::string &id); // <data>/backups/<id>
// Copies every save into <data>/backups/<id>/<YYYYMMDD-HHMMSS>/; returns that folder.
std::string backup_saves(const GameProfile &profile, std::string &error);
bool delete_save(const GameProfile &profile, int slot, std::string &error);

} // namespace akeno::rpgmaker
