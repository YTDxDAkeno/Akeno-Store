// Akeno Gaming Hub - a Wine prefix made by Akeno itself, without wineboot.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Wine's PS5 side (Prospero Win 0.3.0) cannot run wineboot: a title is one process, and
// wineboot's work is done by rundll32/setupapi child processes (patch 0550 turns process
// creation off). Prospero Win therefore makes prefixes on a PC. Akeno does the same work in
// its own code, from files Wine itself ships and nothing else:
//
//   1. wine.inf (Wine's LGPL setup script, loader/wine.inf.in at Wine 490f6d5, shipped in
//      Akeno's assets): its AddReg/AddService sections for PreInstall, DefaultInstall
//      (64-bit view) and Wow64Install (32-bit view), with setupapi's flag rules;
//   2. the modules of the "wine" component (lib/wine/x86_64-windows and i386-windows):
//      copied into system32/syswow64 (or as Wine's own placeholder DLLs), their
//      WINE_REGISTRY scripts run as ATL's registrar runs them (COM classes: DirectSound,
//      DirectInput, MMDevAPI, XAudio2 ...) and their WINE_MANIFEST resources placed in
//      winsxs (comctl32 v6 and friends);
//   3. the keys wineboot writes in C (environment, profile list, computer name, CPU) and
//      the Windows folders of the user "prospero";
//   4. Prospero Win's console settings: WoW64's CPU is wowprospero.dll.
//
// The result is written in Wine's own registry format (server/registry.c). Nothing from
// Microsoft is involved. The parts are portable and host-tested; see docs/runtimes/windows.md.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace akeno::wine
{

// ---- Registry in Wine's text format -------------------------------------------------

enum : std::uint32_t
{
    REG_NONE_T = 0,
    REG_SZ_T = 1,
    REG_EXPAND_SZ_T = 2,
    REG_BINARY_T = 3,
    REG_DWORD_T = 4,
    REG_LINK_T = 6,
    REG_MULTI_SZ_T = 7,
};

struct RegValue
{
    std::string name;      // UTF-8, "" is the default value
    std::uint32_t type = REG_SZ_T;
    std::string data;      // raw bytes (UTF-16LE for strings)
    std::string raw;       // a loaded value's right-hand side, written back unchanged
};

struct RegKey
{
    std::string name;
    RegKey *parent = nullptr;
    std::vector<std::unique_ptr<RegKey>> children;
    std::vector<RegValue> values;
    std::vector<std::string> options; // loaded "#class=..." lines (not #time/#link)
    bool link = false;
    bool wowshare = false; // Software\Classes\Wow6432Node: misses fall back to the 64-bit parent
    std::uint32_t time = 0;

    RegKey *child(const std::string &name) const;
    RegValue *value(const std::string &name);
    std::string path() const; // below the root, '\'-separated
};

class Registry
{
public:
    Registry();
    RegKey *root() { return root_.get(); }
    // "Machine\Software\..." etc. Follows symbolic links and, with `wow32`, the WoW64
    // redirection of Wine's server (Wow6432Node children, Classes\Wow6432Node sharing).
    // `open_link` leaves a final link key itself (to set its target).
    RegKey *open(const std::string &path, bool create, bool wow32 = false, bool open_link = false);
    void set(RegKey *key, const std::string &name, std::uint32_t type, std::string data);
    void set_string(RegKey *key, const std::string &name, const std::string &utf8, std::uint32_t type = REG_SZ_T);
    void set_dword(RegKey *key, const std::string &name, std::uint32_t value);
    // A key that is a symbolic link to `target` ("\Registry\Machine\...").
    void make_link(const std::string &path, const std::string &target);

    // One hive: "Machine", "User\S-1-5-21-0-0-0-1000" or "User\.Default".
    std::string save(const std::string &hive) const;
    bool load(const std::string &hive, const std::string &text);

    std::uint32_t timestamp = 1764000000; // key times written (fixed: reproducible hives)

private:
    std::unique_ptr<RegKey> root_;
    RegKey *resolve_link(RegKey *key, int depth);
};

// String helpers for registry data.
std::string utf16le(const std::string &utf8, bool terminate = true);
std::string utf8_from_utf16le(const std::string &bytes);

// ---- INF files (setupapi's syntax) ------------------------------------------------------

struct InfLine
{
    std::string key;                 // before '=' (empty when the line has none)
    std::vector<std::string> fields; // raw: quotes resolved, %strings% not yet substituted
};

class Inf
{
public:
    bool parse(const std::string &text, std::string &error);
    bool has_section(const std::string &name) const;
    const std::vector<InfLine> *section(const std::string &name) const;
    // %name% from [Strings], %<dirid>% from `dirid`, %% -> %.
    std::string substitute(const std::string &field, const std::function<std::string(int)> &dirid) const;

private:
    std::map<std::string, std::vector<InfLine>> sections_; // lower-case names
    std::map<std::string, std::string> strings_;
};

// ---- PE modules -------------------------------------------------------------------------

struct PeResource
{
    std::string type; // "WINE_REGISTRY", or "#24" for RT_MANIFEST
    std::string name;
    std::string data;
};

struct PeInfo
{
    bool valid = false;
    bool pe64 = false;
    std::uint16_t machine = 0;
    std::vector<PeResource> resources; // only WINE_REGISTRY and RT_MANIFEST/WINE_MANIFEST*
};
PeInfo read_pe(const std::string &image);

// Wine's placeholder DLL (setupapi fakedll.c build_fake_dll): the loader recognises
// "Wine placeholder DLL" and loads the builtin module from the runtime instead.
std::string placeholder_dll(const std::string &file_name, bool pe64);

// ---- ATL registrar scripts (.rgs, WINE_REGISTRY resources) -------------------------------

// Runs one script into the registry; `replacements` are %NAME% values (case-insensitive).
bool run_rgs(Registry &registry, const std::string &script, const std::map<std::string, std::string> &replacements,
             bool wow32, std::string &error);

// ---- The prefix ---------------------------------------------------------------------------

struct PrefixOptions
{
    std::string runtime;  // the wine component (holds wine/lib/wine/{x86_64,i386}-windows)
    std::string inf;      // wine.inf
    std::string prefix;   // the prefix to make (must not exist yet, or be an unfinished one)
    std::string user = "prospero";
    std::string computer = "PS5";
    unsigned cpus = 8;
    // Placeholders instead of copies of Wine's modules: a few MB instead of ~300 MB. The
    // WoW64 CPU (wowprospero.dll, wow64native.dll) is always copied.
    bool placeholders = false;
};

struct PrefixReport
{
    std::size_t modules = 0, registered = 0, manifests = 0, keys = 0, registry_errors = 0;
    std::uint64_t bytes = 0;
    std::vector<std::string> notes; // registration problems (first few)
};

using PrefixProgress = std::function<bool(std::uint64_t done, std::uint64_t total)>;

// The marker Akeno writes into prefixes it made (akeno-prefix.json).
constexpr const char *kPrefixMarker = "akeno-prefix.json";

// Makes the prefix in a staging folder and moves it into place at the end. False with a
// German explanation in `error`; nothing is left behind then.
bool build_prefix(const PrefixOptions &options, const PrefixProgress &progress, std::string &error,
                  PrefixReport *report = nullptr);

// Per-program setting written before a start: HKCU\Software\Wine\AppDefaults\<exe>\Version
// ("win10", "win7", "winxp" ... ; empty removes it). Edits user.reg in place.
bool set_app_windows_version(const std::string &prefix, const std::string &exe_name, const std::string &version,
                             std::string &error);
bool valid_windows_version(const std::string &version);

} // namespace akeno::wine
