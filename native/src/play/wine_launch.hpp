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

// Everything for the start, or false with a German explanation in `error`. `console`: Wine's
// PS5 side from the "wine" component, in a prefix made beforehand; otherwise the host's own
// Wine, which makes its prefix itself.
bool prepare_wine_launch(const GameProfile &profile, WineLaunch &out, std::string &error, bool console = true);

} // namespace akeno::play
