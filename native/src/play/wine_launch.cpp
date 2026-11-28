// Akeno Gaming Hub - the start of a Windows program in Wine (portable part).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/wine_launch.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"
#include "play/components.hpp"
#include "runtime/runtimes.hpp"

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
    // Prospero Win's [application] needs exactly these keys (unknown or missing ones are
    // refused). Graphics stay Wine's choice (auto): DXVK or Zink come from the prefix.
    std::string text = "; Akeno: " + ini_value(profile.title, kNameMax) + "\n[application]\nid = " + profile.id +
                       "\nname = " + ini_value(profile.title, kNameMax) + "\nexecutable = " + program +
                       "\nworking_directory = " + workdir + "\n";
    if (!trim(profile.arguments).empty())
        text += "arguments = " + trim(profile.arguments) + "\n";
    text += "prefix = default\nruntime = wine-wow64\narchitecture = " + std::string(x64 ? "pe64" : "pe32") +
            "\ngraphics = auto\n\n[display]\ndesktop = 1920x1080\nscaling = fit\nshow_fps = false\n\n"
            "[input]\nmode = xinput\n";
    return text;
}

bool prepare_wine_launch(const GameProfile &profile, WineLaunch &out, std::string &error, bool console)
{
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
    // The program: the profile's, else the folder's main program (profiles from older builds).
    std::string program = profile.program;
    if (program.empty())
        if (const WindowsProgram found = find_windows_program(profile.folder); !found.path.empty())
            program = found.path.substr(profile.folder.size() + 1);
    launch.program_host = program.empty() ? std::string() : fs::join(profile.folder, program);
    const Detection detection = launch.program_host.empty() ? Detection{} : detect_game(launch.program_host);
    if (detection.runtime != "windows")
    {
        error = "Im Spielordner wurde kein Windows-Programm gefunden: " + profile.folder;
        return false;
    }
    // Prospero Win's profile parser takes only .exe programs (pw_app_profile.c at v0.3.0).
    if (!ends_with(lower(launch.program_host), ".exe"))
    {
        error = "Nur .exe-Programme lassen sich starten: " + fs::leaf(launch.program_host);
        return false;
    }
    launch.x64 = detection.engine == "windows-x64";
    launch.workdir = profile.workdir.empty() ? fs::parent(launch.program_host) : fs::join(profile.folder, profile.workdir);
    launch.program = wine_dos_path(launch.program_host);
    const std::string workdir = wine_dos_path(launch.workdir);
    if (launch.program.empty() || workdir.empty())
    {
        error = "Der Pfad des Programms ist für Windows zu lang oder enthält ungültige Zeichen: " + launch.program_host;
        return false;
    }
    if (!split_wine_arguments(profile.arguments, launch.arguments))
    {
        error = "Die Startparameter des Spiels sind ungültig (Anführungszeichen, höchstens 32 Wörter und 512 Zeichen)";
        return false;
    }
    // The prefix: the game's own, else the shared one. Wine on the console cannot make one.
    launch.prefix = game_wine_prefix(profile.id);
    if (!wine_prefix_ready(launch.prefix))
        launch.prefix = shared_wine_prefix();
    if (console && !wine_prefix_ready(launch.prefix))
    {
        error = "Es gibt noch kein Wine-Präfix. Auf der PS5 kann Wine keines anlegen (wineboot läuft dort nicht). "
                "Lege es auf dem PC mit den Werkzeugen von Prospero Win 0.3.0 an (tools/pw_install.py) und kopiere "
                "es nach " + shared_wine_prefix() + " (oder ein vorhandenes /data/prospero-win/prefix dorthin).";
        return false;
    }
    // A Prospero Win profile beside the game replaces the generated one (prospero-win-profiles).
    const std::string custom = fs::join(library_dir(profile.id), "wine.profile");
    if (const auto text = fs::is_file(custom) ? fs::read_file(custom, kProfileMax) : std::nullopt)
    {
        launch.profile_text = *text;
        launch.custom_profile = true;
    }
    else
        launch.profile_text = wine_profile_text(profile, launch.program, workdir, launch.x64);
    launch.logs = fs::join(library_dir(profile.id), "logs");
    launch.cache = fs::join(components_root(), "wine-cache");
    out = std::move(launch);
    return true;
}

} // namespace akeno::play
