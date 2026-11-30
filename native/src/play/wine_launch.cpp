// Akeno Gaming Hub - the start of a Windows program in Wine (portable part).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/wine_launch.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"
#include "play/components.hpp"
#include "runtime/runtimes.hpp"
#include "core/hash.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <sys/stat.h>
#include <thread>

namespace akeno::play
{

namespace
{

// Prospero Win's limits (src/pw_app_profile.h and src/pw_wine_launch.h at v0.3.0).
constexpr std::size_t kPathMax = 259;      // PW_APP_PATH_CAPACITY - 1
constexpr std::size_t kNameMax = 96;       // PW_APP_NAME_CAPACITY - 1
constexpr std::size_t kArgumentsMax = 512; // PW_APP_ARGUMENTS_CAPACITY - 1
constexpr std::size_t kWordsMax = 32;      // PW_WINE_LAUNCH_WORDS
constexpr std::size_t kProfileMax = 8192;  // PW_APP_PROFILE_MAX_BYTES

// A value for one "key = value" line: no control characters, no leading comment or
// section mark, at most `limit` bytes cut at a UTF-8 boundary.
std::string ini_value(const std::string &text, std::size_t limit)
{
    std::string out;
    for (char c : text)
        out += static_cast<unsigned char>(c) < 0x20 || c == 0x7f ? ' ' : c;
    out = trim(out);
    while (!out.empty() && (out.front() == ';' || out.front() == '#' || out.front() == '['))
        out = trim(out.substr(1));
    if (out.size() > limit)
    {
        std::size_t cut = limit;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80)
            --cut;
        out.resize(cut);
    }
    return out.empty() ? "Windows-Spiel" : out;
}

} // namespace

std::string wine_dos_path(const std::string &host_path)
{
    if (host_path.empty() || host_path.front() != '/')
        return {};
    std::string out = "Z:";
    for (const std::string &part : split(host_path, '/'))
    {
        if (part.empty())
            continue;
        if (part == "." || part == "..")
            return {};
        for (char c : part)
            if (static_cast<unsigned char>(c) < 0x20 || c == ':' || c == '\\')
                return {};
        out += '\\' + part;
    }
    if (out == "Z:")
        out += '\\';
    return out.size() <= kPathMax ? out : std::string();
}

bool split_wine_arguments(const std::string &text, std::vector<std::string> &words)
{
    words.clear();
    if (text.size() > kArgumentsMax || text.find('\n') != std::string::npos || text.find('\r') != std::string::npos)
        return false;
    std::string word;
    bool in_word = false, quoted = false;
    for (char c : text)
    {
        if (c == '"')
        {
            quoted = !quoted;
            in_word = true;
        }
        else if ((c == ' ' || c == '\t') && !quoted)
        {
            if (in_word)
                words.push_back(word);
            word.clear();
            in_word = false;
        }
        else
        {
            word += c;
            in_word = true;
        }
    }
    if (quoted)
        return false;
    if (in_word)
        words.push_back(word);
    return words.size() <= kWordsMax;
}

std::string shared_wine_prefix() { return fs::join(components_root(), "wine-prefix/default"); }

std::string game_wine_prefix(const std::string &id) { return fs::join(library_dir(id), "prefix"); }

bool wine_prefix_ready(const std::string &prefix)
{
    return fs::is_file(fs::join(prefix, "system.reg")) && fs::is_dir(fs::join(prefix, "drive_c/windows/system32"));
}

std::string wine_profile_text(const GameProfile &profile, const std::string &program, const std::string &workdir,
                              bool x64)
{
    return wine_profile_text(profile, program, workdir, x64, wine::GameSettings{}, trim(profile.arguments));
}

std::string wine_profile_text(const GameProfile &profile, const std::string &program, const std::string &workdir,
                              bool x64, const wine::GameSettings &settings, const std::string &arguments)
{
    // Prospero Win's [application] needs exactly these keys (unknown or missing ones are
    // refused). Graphics stay Wine's choice (auto) unless wine.json picks one.
    std::string text = "; Akeno: " + ini_value(profile.title, kNameMax) + "\n[application]\nid = " + profile.id +
                       "\nname = " + ini_value(profile.title, kNameMax) + "\nexecutable = " + program +
                       "\nworking_directory = " + workdir + "\n";
    if (!trim(arguments).empty())
        text += "arguments = " + trim(arguments) + "\n";
    text += "prefix = default\nruntime = wine-wow64\narchitecture = " + std::string(x64 ? "pe64" : "pe32") +
            "\ngraphics = " + (settings.graphics.empty() ? std::string("auto") : settings.graphics) + "\n";
    if (!settings.dll_overrides.empty())
        text += "dll_overrides = " + settings.dll_overrides + "\n";
    const std::string desktop = settings.width ? std::to_string(settings.width) + "x" + std::to_string(settings.height)
                                               : std::string("1920x1080");
    text += "\n[display]\ndesktop = " + desktop + "\n";
    if (!settings.view.empty())
        text += "view = " + settings.view + "\n";
    text += "scaling = fit\nshow_fps = false\n\n[input]\nmode = " +
            (settings.input.empty() ? std::string("xinput") : settings.input) + "\n";
    if (!settings.input_preset.empty())
        text += "preset = " + settings.input_preset + "\n";
    return text;
}

std::string wine_inf_path()
{
#ifdef AKENO_HOST
    if (const char *forced = std::getenv("AKENO_ASSETS"); forced && *forced)
        return fs::join(forced, "wine/wine.inf");
#endif
#ifdef AKENO_ASSET_DIR
    return fs::join(AKENO_ASSET_DIR, "wine/wine.inf");
#else
    return "/app0/assets/wine/wine.inf";
#endif
}

std::string sandbox_wine_prefix() { return "/download0/akeno/wine-prefix"; }

#ifdef __PROSPERO__
// The system's own lstat: the title's lstat() falls back to stat() (ps5/runtime/sandbox.c), but
// Wine's ntdll.prx is a module of its own and gets the system's answer, so that one counts here.
extern "C" int __real_lstat(const char *path, struct stat *st);
#define AKENO_SYSTEM_LSTAT __real_lstat
#else
#define AKENO_SYSTEM_LSTAT ::lstat
#endif

bool lstat_refused(const std::string &path)
{
    struct stat st;
    return AKENO_SYSTEM_LSTAT(path.c_str(), &st) != 0 && errno == EPERM;
}

bool ensure_wine_prefix(const std::string &prefix, const std::string &runtime, bool placeholders,
                        const wine::PrefixProgress &progress, std::string &error)
{
    if (wine_prefix_ready(prefix))
        return true;
    wine::PrefixOptions options;
    options.runtime = runtime;
    options.inf = wine_inf_path();
    options.prefix = prefix;
    options.placeholders = placeholders;
    options.cpus = std::max(1u, std::min(13u, std::thread::hardware_concurrency()));
    wine::PrefixReport report;
    platform::log("[wine] making prefix %s (%s)", prefix.c_str(), placeholders ? "placeholders" : "copies");
    if (!wine::build_prefix(options, progress, error, &report))
    {
        platform::log("[wine] prefix failed: %s", error.c_str());
        return false;
    }
    platform::log("[wine] prefix ready: %zu modules, %zu registered, %zu manifests, %zu keys, %llu bytes, %zu notes",
                  report.modules, report.registered, report.manifests, report.keys,
                  static_cast<unsigned long long>(report.bytes), report.notes.size());
    for (const std::string &note : report.notes)
        platform::log("[wine]   %s", note.c_str());
    return true;
}

std::string wine_dependency_file(const wine::Dependency &dependency)
{
    return fs::join(fs::join(components_root(), "wine-deps"), dependency.file);
}

std::string find_windows_setup(const std::string &folder)
{
    std::string best;
    std::uint64_t best_size = 0;
    for (const fs::Entry &entry : fs::list(folder))
    {
        if (entry.directory || !wine::looks_like_setup_name(entry.name))
            continue;
        const std::string path = fs::join(folder, entry.name);
        const std::uint64_t size = fs::file_size(path).value_or(0);
        if (wine::detect_setup(path).kind != wine::SetupKind::None && size > best_size)
        {
            best = path;
            best_size = size;
        }
    }
    return best;
}

namespace
{

constexpr const char *kInstalledDir = "_installed"; // where a silent installer puts the game

// <prefix>/akeno-deps/<id>: a dependency's installer has been started in this prefix.
std::string dependency_marker(const std::string &prefix, const std::string &id)
{
    return fs::join(fs::join(prefix, "akeno-deps"), id);
}

} // namespace

bool prepare_wine_launch(const GameProfile &profile_in, WineLaunch &out, std::string &error, bool console)
{
    GameProfile profile = profile_in;
    WineLaunch launch;
    // The console runs Wine's PS5 side from the shared component.
    const auto component = console ? installed_component("wine") : std::nullopt;
    if (console && !component)
    {
        error = "Die Windows-Runtime (Komponente „wine“, Prospero Win) ist noch nicht installiert. Akeno lädt sie "
                "aus dem signierten ProsperoStore-Katalog, sobald die Bibliothek geöffnet ist.";
        return false;
    }
    if (component)
    {
        launch.runtime = component->path;
        launch.ntdll = fs::join(component->path, "wine/lib/wine/x86_64-unix/ntdll.prx");
        if (!fs::is_file(launch.ntdll))
        {
            error = "Die Windows-Runtime ist unvollständig (ntdll.prx fehlt in " + component->path + ")";
            return false;
        }
    }
    wine::GameSettings settings;
    if (!wine::read_game_settings(profile.id, settings, error))
        return false;
    // The program: the profile's, else the folder's main program (profiles from older builds),
    // else what a silent installer put into <game>/_installed.
    std::string program = profile.program;
    const std::string installed = fs::join(profile.folder, kInstalledDir);
    if (program.empty())
        for (const std::string &where : {profile.folder, installed})
            if (const WindowsProgram found = find_windows_program(where); !found.path.empty())
            {
                program = found.path.substr(profile.folder.size() + 1);
                if (starts_with(found.path, installed + "/"))
                {
                    // remember it, so the installer is not offered again
                    profile.program = program;
                    write_profile(profile);
                    platform::log("[wine] %s: installed program %s", profile.id.c_str(), program.c_str());
                }
                break;
            }
    std::string setup_path;
    if (program.empty())
        setup_path = find_windows_setup(profile.folder);
    launch.program_host = !program.empty() ? fs::join(profile.folder, program) : setup_path;
    const Detection detection = launch.program_host.empty() ? Detection{} : detect_game(launch.program_host);
    if (detection.runtime != "windows" && setup_path.empty())
    {
        error = "Im Spielordner wurde kein Windows-Programm gefunden: " + profile.folder;
        return false;
    }
    // Prospero Win's profile parser takes only .exe programs (pw_app_profile.c at v0.3.0).
    if (setup_path.empty() && !ends_with(lower(launch.program_host), ".exe"))
    {
        error = "Nur .exe-Programme lassen sich starten: " + fs::leaf(launch.program_host);
        return false;
    }
    launch.x64 = detection.engine == "windows-x64";
    launch.workdir = profile.workdir.empty() || !setup_path.empty() ? fs::parent(launch.program_host)
                                                                    : fs::join(profile.folder, profile.workdir);
    launch.program = wine_dos_path(launch.program_host);
    std::string workdir = wine_dos_path(launch.workdir);
    if (launch.program.empty() || workdir.empty())
    {
        error = "Der Pfad des Programms ist für Windows zu lang oder enthält ungültige Zeichen: " + launch.program_host;
        return false;
    }
    std::string arguments = trim(profile.arguments);
    if (!trim(settings.arguments).empty())
        arguments += (arguments.empty() ? "" : " ") + trim(settings.arguments);

    // The prefix: wine.json "own" -> the game's (placeholders: a few MB), else an existing own
    // prefix (made on a PC), else the shared one. Akeno makes a missing one itself.
    launch.prefix = game_wine_prefix(profile.id);
    bool own = settings.own_prefix || wine_prefix_ready(launch.prefix);
    if (!own)
        launch.prefix = shared_wine_prefix();
    if (console)
    {
        bool placeholders = own;
        // --- stability: one line with the rights Wine will meet, and which of the two cases applies.
        // After main() asked the enabler to let this process list /data (native/src/platform/ps5_unlock.cpp),
        // the system lstat below tells elevation apart from a still-sandboxed start. (console tests) ---
        const bool data_listable = !lstat_refused(platform::data_dir());
        const bool game_listable = !lstat_refused(profile.folder);
        const bool prefix_refused = lstat_refused(components_root()) || lstat_refused(fs::parent(launch.prefix));
        platform::log("[wine] stage: rights (system lstat) data=%s runtimes=%s prefix-folder=%s game=%s",
                      data_listable ? "ok" : "refused", lstat_refused(components_root()) ? "refused" : "ok",
                      prefix_refused ? "refused" : "ok", game_listable ? "ok" : "refused");
        // --- end stability ---
        if (data_listable && game_listable)
        {
            // Case A: elevated (or the console allows listing) — Wine uses the prefix on /data as a desktop
            // does. This is the path that works once an enabler answered the /data request.
            platform::log("[wine] stage: /data readable — prefix stays on /data (%s)", launch.prefix.c_str());
        }
        else if (game_listable && prefix_refused)
        {
            // Case B: the game folder is readable but the prefix location is not — keep the prefix (and with
            // it wineserver's socket folder) in the title's own /download0, which a title may always list.
            // 512 MiB there: placeholders only. Game files stay on /data and open there.
            launch.prefix = own ? sandbox_wine_prefix() + "-" + profile.id : sandbox_wine_prefix();
            launch.sandbox_prefix = true;
            placeholders = true;
            platform::log("[wine] lstat on the prefix folder refused (EPERM): prefix in %s", launch.prefix.c_str());
        }
        else
        {
            // Case C: not elevated and the game folder under /data cannot be listed. Wine's ntdll (a module
            // of its own, so ps5/runtime/sandbox.c's stat() fallback does not reach it) blocks in wineserver
            // start-up — the console test saw ~20 s of nothing. Fail fast with a clear message so the hub
            // shows it at once instead of a black screen, rather than launching Wine into that hang.
            error = "Windows-Spiele brauchen erweiterte Rechte: Akenos Spielmodus darf /data gerade nicht "
                    "auflisten (etaHEN, LegacyJB oder OnionHEN haben die Freigabe nicht beantwortet). Bitte den "
                    "Homebrew-Enabler starten und das Spiel erneut öffnen.";
            platform::log("[wine] stage: /data not listable and no elevation — failing fast (no 20 s hang): %s",
                          error.c_str());
            return false;
        }
        if (!ensure_wine_prefix(launch.prefix, launch.runtime, placeholders, {}, error))
        {
            error = "Das Wine-Präfix konnte nicht angelegt werden: " + error;
            return false;
        }
    }
    // Per-program Windows version (HKCU\Software\Wine\AppDefaults\<exe>).
    if (wine_prefix_ready(launch.prefix) && setup_path.empty())
    {
        std::string version_error;
        if (!wine::set_app_windows_version(launch.prefix, fs::leaf(launch.program_host), settings.windows_version,
                                           version_error))
            platform::log("[wine] windows version not set: %s", version_error.c_str());
    }

    // A dependency from wine.json whose package is downloaded but not installed in this
    // prefix runs first (msiexec in-process); the game starts on the next start.
    if (setup_path.empty() && wine_prefix_ready(launch.prefix))
        for (const std::string &id : settings.dependencies)
        {
            const wine::Dependency *dep = wine::dependency(id);
            if (!dep || fs::exists(dependency_marker(launch.prefix, id)))
                continue;
            const std::string file = wine_dependency_file(*dep);
            if (!fs::is_file(file))
            {
                platform::log("[wine] dependency %s not downloaded yet (%s)", id.c_str(), file.c_str());
                continue;
            }
            const auto data = fs::read_file(file, 512u * 1024 * 1024);
            if (!data || sha256_hex(*data) != dep->sha256)
            {
                error = std::string(dep->name) + ": Die Datei stimmt nicht mit der Prüfsumme von Wine überein";
                fs::remove_tree(file);
                return false;
            }
            fs::make_dirs(fs::join(launch.prefix, "akeno-deps"));
            fs::write_atomic(dependency_marker(launch.prefix, id), std::string(dep->sha256) + "\n");
            launch.setup = true;
            launch.setup_note = std::string(dep->name) + " wird im Präfix installiert; danach startet das Spiel.";
            launch.x64 = true;
            launch.program = "C:\\windows\\system32\\msiexec.exe";
            workdir = "C:\\windows\\system32";
            arguments = "/i \"" + wine_dos_path(file) + "\" /qn";
            break;
        }
    if (!setup_path.empty())
    {
        const std::string target = wine_dos_path(installed);
        const wine::SetupInfo info = wine::detect_setup(setup_path, target, launch.program);
        if (!info.runs_in_process)
        {
            error = fs::leaf(setup_path) + ": " + info.note;
            return false;
        }
        fs::make_dirs(installed);
        launch.setup = true;
        launch.setup_note = info.name + "-Installer wird still ausgeführt (" + fs::leaf(setup_path) +
                            "); danach startet das Spiel beim nächsten Mal direkt.";
        arguments = info.arguments;
        if (info.kind == wine::SetupKind::Msi)
        {
            launch.x64 = true;
            launch.program = "C:\\windows\\system32\\msiexec.exe";
        }
    }
    if (!split_wine_arguments(arguments, launch.arguments))
    {
        error = "Die Startparameter des Spiels sind ungültig (Anführungszeichen, höchstens 32 Wörter und 512 Zeichen)";
        return false;
    }
    // A Prospero Win profile beside the game replaces the generated one (prospero-win-profiles).
    const std::string custom = fs::join(library_dir(profile.id), "wine.profile");
    if (const auto text = !launch.setup && fs::is_file(custom) ? fs::read_file(custom, kProfileMax) : std::nullopt)
    {
        launch.profile_text = *text;
        launch.custom_profile = true;
    }
    else
        launch.profile_text = wine_profile_text(profile, launch.program, workdir, launch.x64,
                                                launch.setup ? wine::GameSettings{} : settings, arguments);
    launch.logs = fs::join(library_dir(profile.id), "logs");
    launch.cache = fs::join(components_root(), "wine-cache");
    out = std::move(launch);
    return true;
}

} // namespace akeno::play
