// Akeno Gaming Hub - LÖVE, Ren'Py, Godot and .NET games: format and engine-version detection.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reads only file headers, archive directories and small text files (never executes anything).
// runtime/runtimes.cpp asks these probes; the play-mode backends live in src/play/*_backend.cpp.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace akeno::engines
{

// ---- LÖVE (Lua) ------------------------------------------------------------------------------
// `t.version = "11.4"` from a conf.lua (comments are skipped). Empty when the game does not say.
std::string love_conf_version(std::string_view conf_lua);
// Major line of a LÖVE version: "11.5" -> 11, "0.10.2" -> 10, "0.9.1" -> 9, "" -> 0.
int love_major(const std::string &version);

struct LoveGame
{
    enum class Kind
    {
        Folder, // main.lua in a folder
        Archive, // a .love file (ZIP with main.lua at its top)
        Fused,   // love.exe with the game's ZIP appended (Windows "fused" build)
    } kind = Kind::Folder;
    std::string root;    // the folder that holds main.lua, the .love or the fused program
    std::string program; // .love or fused .exe (absolute), empty for a folder
    std::string version; // from conf.lua, empty when not stated
};
// A folder with main.lua (also one or two single-folder levels down), a .love beside nothing
// else that looks like a game, or a fused Windows build (love.dll + lua51.dll + an .exe that
// carries a ZIP with main.lua).
std::optional<LoveGame> probe_love(const std::string &path);

// ---- Ren'Py ----------------------------------------------------------------------------------
struct RenpyVersion
{
    int major = 0, minor = 0, patch = 0; // 0 when only the line is known
    bool python3 = false;                // Ren'Py 8 (Python 3) vs 6/7 (Python 2.7)
    std::string evidence;                // which file told
};
// From the game's own renpy/ folder (vc_version.py, __init__.py), its lib/ folder names
// (py3-linux-x86_64 vs linux-x86_64 / py2-*) or game/script_version.txt.
std::optional<RenpyVersion> renpy_version(const std::string &folder);
// "renpy8" (Python 3), "renpy7" (Python 2.7) or "renpy6": the runtime line a game needs.
std::string renpy_line(const RenpyVersion &version);
// The engine Akeno plays the game with: "renpy8" (Ren'Py 8.5 on CPython 3.12) for Ren'Py 8, "renpy7" (Ren'Py 7.8 on
// CPython 2.7) for Ren'Py 6 and 7 (Ren'Py 7 keeps 6.99 scripts working through config.script_version).
std::string renpy_engine(const RenpyVersion &version);

// ---- Godot -----------------------------------------------------------------------------------
struct GodotPack
{
    std::uint32_t format = 0;                     // PCK format: 1 = Godot 3, 2 = Godot 4.0-4.3, 3 = Godot 4.4+
    std::uint32_t major = 0, minor = 0, patch = 0; // engine version that wrote the pack
    bool embedded = false;                        // inside the exported program (trailer "GDPC")
    std::uint64_t offset = 0;                     // where the pack starts in the file
};
// A standalone .pck (GDPC at offset 0) or a pack embedded at the end of an exported program.
std::optional<GodotPack> godot_pack(const std::string &file);
std::string godot_version_text(const GodotPack &pack); // "3.6.0"

// ---- .NET game frameworks --------------------------------------------------------------------
// "FNA", "MonoGame", "XNA" (Microsoft.Xna.Framework.dll) or "" for a game folder.
std::string dotnet_framework(const std::string &folder);

} // namespace akeno::engines
