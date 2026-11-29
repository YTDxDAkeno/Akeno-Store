// Akeno Gaming Hub - what the Windows runtime needs to start one program in Wine.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The play mode runs a Windows game with Wine's PS5 side from Prospero Win (component
// "wine", <data>/runtimes/wine/<version>/) inside Akeno's own process: one program per
// process, as Prospero Win does. This part is portable and host-tested: it finds the
// program, the Wine prefix and the paths Wine sees, and writes the launch as a profile in
// Prospero Win's own format (src/pw_game_profile.h at v0.3.0), which the console side
// (src/play/windows/akeno_wine.c) reads with Prospero Win's parser.
#pragma once

#include "play/library.hpp"
#include "play/wine_prefix.hpp"
#include "play/wine_setup.hpp"

#include <string>
#include <vector>

namespace akeno::play
{

struct WineLaunch
{
    std::string runtime;      // the wine component's folder (empty for the host's own Wine)
    std::string ntdll;        // <runtime>/wine/lib/wine/x86_64-unix/ntdll.prx
    std::string prefix;       // WINEPREFIX (host path)
    std::string program_host; // the program on the host side
    std::string program;      // what Wine runs: Z:\...
    std::string workdir;      // host directory the program starts in
    std::vector<std::string> arguments;
    std::string profile_text; // Prospero Win profile (generated, or <library>/<id>/wine.profile)
    bool custom_profile = false;
    std::string logs;         // <library>/<id>/logs
    std::string cache;        // <data>/runtimes/wine-cache (shader cache)
    bool x64 = false;
    // A Windows installer run silently instead of a game (NSIS /S, MSI); afterwards the next
    // start takes the installed program (<game>/_installed). Or a dependency's MSI (Wine Mono).
    bool setup = false;
    std::string setup_note;
    bool sandbox_prefix = false; // the prefix lives in the title's /download0 (see 2. in windows.md)
};

// A host path as Wine's Z: drive names it ("/data/a b/x.exe" -> "Z:\data\a b\x.exe");
// empty when it is not absolute, climbs, holds a ':' or control character, or does not fit
// Windows' 259 characters.
std::string wine_dos_path(const std::string &host_path);

// A command line as words, as Prospero Win splits a profile's arguments (spaces and tabs
// separate, double quotes group). False for an unclosed quote, a newline, more than 32
// words or more than 512 bytes.
bool split_wine_arguments(const std::string &text, std::vector<std::string> &words);

std::string shared_wine_prefix();                  // <data>/runtimes/wine-prefix/default
std::string game_wine_prefix(const std::string &id); // <data>/library/<id>/prefix
// A prefix made by Wine (on a PC with Prospero Win's tools): its registry and system32.
bool wine_prefix_ready(const std::string &prefix);

// The profile Prospero Win's parser reads for this launch ([application], [display], [input]).
std::string wine_profile_text(const GameProfile &profile, const std::string &program, const std::string &workdir,
                              bool x64);
// The same with the game's wine.json settings and the final argument line.
std::string wine_profile_text(const GameProfile &profile, const std::string &program, const std::string &workdir,
                              bool x64, const wine::GameSettings &settings, const std::string &arguments);

// Akeno's own copy of Wine's setup script (assets/wine/wine.inf, Wine 490f6d5, LGPL-2.1+).
std::string wine_inf_path();
// The title's own storage, used for the prefix when lstat() on /data is refused.
std::string sandbox_wine_prefix();
// True when lstat() on `path` fails with EPERM: /data shown by ShadowMountPlus without the
// rights Prospero Win's Lapy helper grants. Wine then stops in server_init_process.
bool lstat_refused(const std::string &path);
// Makes `prefix` with Akeno's builder when it is missing (no-op when it is ready).
bool ensure_wine_prefix(const std::string &prefix, const std::string &runtime, bool placeholders,
                        const wine::PrefixProgress &progress, std::string &error);
// <data>/runtimes/wine-deps/<file>: downloaded Wine Mono / Gecko packages.
std::string wine_dependency_file(const wine::Dependency &dependency);
// The installer of a folder that holds no game program yet (largest setup-like file).
std::string find_windows_setup(const std::string &folder);

// Everything for the start, or false with a German explanation in `error`. `console`: Wine's
// PS5 side from the "wine" component, in a prefix made beforehand; otherwise the host's own
// Wine, which makes its prefix itself.
bool prepare_wine_launch(const GameProfile &profile, WineLaunch &out, std::string &error, bool console = true);

} // namespace akeno::play
