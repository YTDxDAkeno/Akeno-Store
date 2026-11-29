// Akeno Gaming Hub - Windows runtime: per-game settings, installers and redistributable
// dependencies.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Per-game settings live beside the profile in <library>/<id>/wine.json, so the shared
// profile format (play/library.hpp) stays as it is:
//
//   { "schema": 1, "prefix": "shared" | "own", "windows_version": "win10",
//     "dll_overrides": "d3d9=n,b", "resolution": "1920x1080", "arguments": "-windowed",
//     "graphics": "auto" | "dxvk" | "opengl" | "gdi", "view": "window" | "desktop",
//     "dependencies": ["mono"] }
//
// Dependencies come only from Wine's own projects (Wine Mono, Wine Gecko), pinned by the
// SHA-256 Wine itself checks (dlls/appwiz.cpl/addons.c at Wine 490f6d5). Microsoft
// redistributables are not offered.
#pragma once

#include <string>
#include <vector>

namespace akeno::wine
{

struct GameSettings
{
    bool own_prefix = false;        // <library>/<id>/prefix instead of the shared one
    std::string windows_version;    // "" = Wine's default (Windows 10)
    std::string dll_overrides;      // WINEDLLOVERRIDES syntax, Prospero Win's character set
    unsigned width = 0, height = 0; // virtual desktop / output size, 0 = 1920x1080
    std::string arguments;          // extra command line, after the profile's own arguments
    std::string graphics;           // "" = auto
    std::string view;               // "" = window
    // "xinput" (default: DualSense as XInput controller 0) or "keyboard" (buttons as keys, for
    // DirectInput-only games: Wine's dinput sees no pad on the console), with an optional
    // preset from <data>/runtimes/wine-input/<preset>.input.
    std::string input;
    std::string input_preset;
    std::vector<std::string> dependencies;
};

bool parse_game_settings(const std::string &text, GameSettings &out, std::string &error);
std::string game_settings_json(const GameSettings &settings);
// <library>/<id>/wine.json, defaults when missing; false (with `error`) when it is invalid.
bool read_game_settings(const std::string &id, GameSettings &out, std::string &error);
bool write_game_settings(const std::string &id, const GameSettings &settings);

// ---- installers ---------------------------------------------------------------------------

enum class SetupKind
{
    None,
    Nsis, // Nullsoft: one process, /S runs it silently
    Inno, // Inno Setup: setup.exe starts setup.tmp as a second process
    Msi,  // Windows Installer package: msiexec /i ... /qn
};

struct SetupInfo
{
    SetupKind kind = SetupKind::None;
    std::string name;      // "NSIS", "Inno Setup", "MSI"
    std::string arguments; // silent installation into C:\Games\<folder>
    // Whether it can run under Prospero Win's Wine, which cannot start a second process.
    bool runs_in_process = false;
    std::string note;      // German, for the user
};

// Reads the file's head. `target` is the DOS folder to install into, `dos_file` the
// package as Wine sees it (MSI only: msiexec's /i argument).
SetupInfo detect_setup(const std::string &path, const std::string &target = "C:\\Games\\Game",
                       const std::string &dos_file = {});
bool looks_like_setup_name(const std::string &file_name);

// ---- dependencies -------------------------------------------------------------------------

struct Dependency
{
    const char *id;      // "mono", "gecko-x86", "gecko-x86_64"
    const char *name;
    const char *url;     // WineHQ's own download
    const char *sha256;  // as Wine's appwiz.cpl checks it
    const char *file;
    const char *license;
};
const std::vector<Dependency> &dependencies();
const Dependency *dependency(const std::string &id);
// The same bytes from the maintainer's GitHub releases (Wine Mono only), when WineHQ is
// unreachable; the SHA-256 decides, not the address.
const char *dependency_mirror(const Dependency &dependency);

// The packages of `id`'s wine.json that are not downloaded yet.
std::vector<const Dependency *> missing_dependencies(const std::string &id);
// Downloads them in the background (one run at a time) into <data>/runtimes/wine-deps/,
// each checked against Wine's SHA-256 before it is kept. False when a run is active already.
bool start_dependency_downloads(std::vector<const Dependency *> list);
bool dependency_downloads_running();
std::string last_dependency_error();

} // namespace akeno::wine
