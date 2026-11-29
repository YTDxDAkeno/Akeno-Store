// Akeno Gaming Hub - Windows runtime: per-game settings, installers, dependencies.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/wine_setup.hpp"

#include "core/fs.hpp"
#include "core/hash.hpp"
#include "net/http.hpp"
#include "platform/platform.hpp"
#include "core/json.hpp"
#include "core/util.hpp"
#include "play/library.hpp"
#include "play/wine_prefix.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <thread>

namespace akeno::wine
{

namespace
{

bool valid_overrides(const std::string &text)
{
    // the characters Prospero Win's profile parser accepts (pw_app_profile.c valid_dll_overrides)
    return text.size() < 256 && std::all_of(text.begin(), text.end(), [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ',' ||
                      c == '=' || c == ';' || c == '.' || c == '_' || c == '-' || c == '*';
           });
}

} // namespace

bool parse_game_settings(const std::string &text, GameSettings &out, std::string &error)
{
    const json::Document doc = json::Document::parse(text, 64 * 1024);
    const json::Value root = doc.root();
    if (!root.is_object() || root["schema"].integer() != 1)
    {
        error = "wine.json: kein Objekt mit \"schema\": 1";
        return false;
    }
    GameSettings s;
    const std::string prefix = root.str("prefix", "shared");
    if (prefix != "shared" && prefix != "own")
    {
        error = "wine.json: \"prefix\" ist \"shared\" oder \"own\"";
        return false;
    }
    s.own_prefix = prefix == "own";
    s.windows_version = root.str("windows_version");
    if (!s.windows_version.empty() && !valid_windows_version(s.windows_version))
    {
        error = "wine.json: unbekannte Windows-Version " + s.windows_version;
        return false;
    }
    s.dll_overrides = root.str("dll_overrides");
    if (!valid_overrides(s.dll_overrides))
    {
        error = "wine.json: \"dll_overrides\" enthält unerlaubte Zeichen";
        return false;
    }
    if (const std::string res = root.str("resolution"); !res.empty())
    {
        unsigned w = 0, h = 0;
        char tail = 0;
        if (std::sscanf(res.c_str(), "%ux%u%c", &w, &h, &tail) != 2 || w < 320 || h < 200 || w > 3840 || h > 2160)
        {
            error = "wine.json: \"resolution\" wie 1920x1080 (320x200 bis 3840x2160)";
            return false;
        }
        s.width = w;
        s.height = h;
    }
    s.arguments = root.str("arguments");
    if (s.arguments.size() > 512 || s.arguments.find_first_of("\r\n") != std::string::npos)
    {
        error = "wine.json: \"arguments\" höchstens 512 Zeichen, eine Zeile";
        return false;
    }
    s.graphics = root.str("graphics");
    if (!s.graphics.empty() && s.graphics != "auto" && s.graphics != "dxvk" && s.graphics != "opengl" && s.graphics != "gdi")
    {
        error = "wine.json: \"graphics\" ist auto, dxvk, opengl oder gdi";
        return false;
    }
    if (s.graphics == "auto")
        s.graphics.clear();
    s.view = root.str("view");
    if (!s.view.empty() && s.view != "window" && s.view != "desktop")
    {
        error = "wine.json: \"view\" ist window oder desktop";
        return false;
    }
    s.input = root.str("input");
    if (!s.input.empty() && s.input != "xinput" && s.input != "keyboard")
    {
        error = "wine.json: \"input\" ist xinput oder keyboard";
        return false;
    }
    s.input_preset = root.str("input_preset");
    if (s.input_preset.size() > 40 || !std::all_of(s.input_preset.begin(), s.input_preset.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        }))
    {
        error = "wine.json: \"input_preset\" nur a-z, 0-9, - und _";
        return false;
    }
    bool deps_ok = true;
    root["dependencies"].each([&](const json::Value &v) {
        const std::string id = v.str();
        if (!dependency(id))
            deps_ok = false;
        else if (std::find(s.dependencies.begin(), s.dependencies.end(), id) == s.dependencies.end())
            s.dependencies.push_back(id);
    });
    if (!deps_ok)
    {
        error = "wine.json: unbekannte Abhängigkeit (erlaubt: mono, gecko-x86, gecko-x86_64)";
        return false;
    }
    out = std::move(s);
    return true;
}

std::string game_settings_json(const GameSettings &s)
{
    std::string deps;
    for (const std::string &d : s.dependencies)
        deps += (deps.empty() ? "" : ", ") + json::quote(d);
    return "{\n  \"schema\": 1,\n  \"prefix\": \"" + std::string(s.own_prefix ? "own" : "shared") +
           "\",\n  \"windows_version\": " + json::quote(s.windows_version) +
           ",\n  \"dll_overrides\": " + json::quote(s.dll_overrides) + ",\n  \"resolution\": " +
           json::quote(s.width ? std::to_string(s.width) + "x" + std::to_string(s.height) : "") +
           ",\n  \"arguments\": " + json::quote(s.arguments) + ",\n  \"graphics\": " + json::quote(s.graphics) +
           ",\n  \"view\": " + json::quote(s.view) + ",\n  \"input\": " + json::quote(s.input) +
           ",\n  \"input_preset\": " + json::quote(s.input_preset) + ",\n  \"dependencies\": [" + deps + "]\n}\n";
}

bool read_game_settings(const std::string &id, GameSettings &out, std::string &error)
{
    const std::string path = fs::join(library_dir(id), "wine.json");
    if (!fs::is_file(path))
    {
        out = GameSettings{};
        return true;
    }
    const auto text = fs::read_file(path, 64 * 1024);
    return text && parse_game_settings(*text, out, error);
}

bool write_game_settings(const std::string &id, const GameSettings &settings)
{
    return fs::write_atomic(fs::join(library_dir(id), "wine.json"), game_settings_json(settings));
}

// ---------------------------------------------------------------------------------------

bool looks_like_setup_name(const std::string &file_name)
{
    const std::string n = lower(fs::leaf(file_name));
    if (!ends_with(n, ".exe") && !ends_with(n, ".msi"))
        return false;
    return ends_with(n, ".msi") || n.find("setup") != std::string::npos || n.find("install") != std::string::npos;
}

SetupInfo detect_setup(const std::string &path, const std::string &target, const std::string &dos_file)
{
    SetupInfo info;
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return info;
    std::string head(16u * 1024 * 1024, '\0');
    head.resize(std::fread(head.data(), 1, head.size(), f));
    std::fclose(f);
    if (head.compare(0, 8, std::string("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8)) == 0 && ends_with(lower(path), ".msi"))
    {
        info.kind = SetupKind::Msi;
        info.name = "MSI";
        info.arguments = "/i \"" + (dos_file.empty() ? path : dos_file) + "\" /qn TARGETDIR=\"" + target + "\"";
        info.runs_in_process = true; // msiexec runs the package in-process; custom actions do not
        info.note = "Windows-Installer-Paket: msiexec installiert es im Präfix. Pakete mit eigenen Aktionen "
                    "(Custom Actions) brauchen einen zweiten Prozess und scheitern auf der PS5.";
        return info;
    }
    if (head.size() < 2 || head[0] != 'M' || head[1] != 'Z')
        return info;
    // NSIS: the first header's flags, 0xDEADBEEF and "NullsoftInst" (exehead/fileform.h).
    if (head.find(std::string("\xEF\xBE\xAD\xDE" "NullsoftInst", 16)) != std::string::npos)
    {
        info.kind = SetupKind::Nsis;
        info.name = "NSIS";
        // /D must be last and unquoted (NSIS documentation, "Installer usage")
        info.arguments = "/S /D=" + target;
        info.runs_in_process = true;
        info.note = "NSIS-Installer: läuft still (/S) in einem Prozess. Installer, die weitere Programme "
                    "(Laufzeitbibliotheken, Updater) starten, scheitern an dieser Stelle.";
        return info;
    }
    if (head.find("Inno Setup Setup Data (") != std::string::npos || head.find("Inno Setup") != std::string::npos)
    {
        info.kind = SetupKind::Inno;
        info.name = "Inno Setup";
        info.arguments = "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP- /DIR=\"" + target + "\"";
        info.runs_in_process = false;
        info.note = "Inno-Setup-Installer: setup.exe entpackt setup.tmp und startet es als zweiten Prozess. "
                    "Wine auf der PS5 kann keine Prozesse starten; bitte die ZIP-/Portable-Version des Spiels "
                    "wählen oder am PC installieren und den Ordner importieren.";
    }
    return info;
}

// ---------------------------------------------------------------------------------------

const std::vector<Dependency> &dependencies()
{
    // dlls/appwiz.cpl/addons.c at Wine 490f6d5 (the Wine of Prospero Win 0.3.0): versions and
    // SHA-256 of the packages Wine itself would download. Wine Mono: MIT and others (its
    // own LICENSE); Wine Gecko: MPL-2.0. Both are free to redistribute; Akeno only downloads.
    static const std::vector<Dependency> list = {
        {"mono", "Wine Mono 11.3.0 (.NET Framework für Wine)",
         "https://dl.winehq.org/wine/wine-mono/11.3.0/wine-mono-11.3.0-x86.msi",
         "df2dfc1665c2511882e7cabd56eafd0c0a3d94e5a7e86f969277f6c189d418d3", "wine-mono-11.3.0-x86.msi",
         "MIT u. a. (Wine Mono)"},
        {"gecko-x86", "Wine Gecko 2.47.4 (32 Bit, HTML in Programmen)",
         "https://dl.winehq.org/wine/wine-gecko/2.47.4/wine-gecko-2.47.4-x86.msi",
         "26cecc47706b091908f7f814bddb074c61beb8063318e9efc5a7f789857793d6", "wine-gecko-2.47.4-x86.msi", "MPL-2.0"},
        {"gecko-x86_64", "Wine Gecko 2.47.4 (64 Bit, HTML in Programmen)",
         "https://dl.winehq.org/wine/wine-gecko/2.47.4/wine-gecko-2.47.4-x86_64.msi",
         "e590b7d988a32d6aa4cf1d8aa3aa3d33766fdd4cf4c89c2dcc2095ecb28d066f", "wine-gecko-2.47.4-x86_64.msi", "MPL-2.0"},
    };
    return list;
}

const Dependency *dependency(const std::string &id)
{
    for (const Dependency &d : dependencies())
        if (id == d.id)
            return &d;
    return nullptr;
}

const char *dependency_mirror(const Dependency &d)
{
    // checked: these bytes have the SHA-256 Wine pins (2026-11-29)
    if (std::string(d.id) == "mono")
        return "https://github.com/madewokherd/wine-mono/releases/download/wine-mono-11.3.0/wine-mono-11.3.0-x86.msi";
    return nullptr;
}

namespace
{

std::string deps_dir() { return fs::join(fs::join(platform::data_dir(), "runtimes"), "wine-deps"); }

std::atomic<bool> downloading{false};
std::mutex error_mutex;
std::string download_error;

bool fetch(net::Client &http, const Dependency &d, const std::string &url, std::string &error)
{
    const std::string final_path = fs::join(deps_dir(), d.file), part = final_path + ".part";
    fs::make_dirs(deps_dir());
    std::FILE *out = std::fopen(part.c_str(), "wb");
    if (!out)
    {
        error = "Kein Schreibzugriff auf " + deps_dir();
        return false;
    }
    Sha256 hash;
    bool write_ok = true;
    const net::Response r = http.download(
        url,
        [&](std::string_view chunk, std::uint64_t, int status) {
            if (status != 200)
                return true;
            hash.update(chunk);
            write_ok = write_ok && std::fwrite(chunk.data(), 1, chunk.size(), out) == chunk.size();
            return write_ok;
        },
        nullptr, 512ull * 1024 * 1024);
    write_ok = std::fclose(out) == 0 && write_ok;
    if (!r.ok() || !write_ok)
    {
        error = std::string(d.name) + ": Download fehlgeschlagen (" + (r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error) + ")";
        fs::remove_tree(part);
        return false;
    }
    if (!digest_equal(hash.hex(), d.sha256))
    {
        error = std::string(d.name) + ": SHA-256 stimmt nicht mit Wines Prüfsumme überein; verworfen";
        fs::remove_tree(part);
        return false;
    }
    return fs::rename(part, final_path);
}

} // namespace

std::vector<const Dependency *> missing_dependencies(const std::string &id)
{
    std::vector<const Dependency *> out;
    GameSettings settings;
    std::string error;
    if (!read_game_settings(id, settings, error))
        return out;
    for (const std::string &dep : settings.dependencies)
        if (const Dependency *d = dependency(dep); d && !fs::is_file(fs::join(deps_dir(), d->file)))
            out.push_back(d);
    return out;
}

bool start_dependency_downloads(std::vector<const Dependency *> list)
{
    if (list.empty() || downloading.exchange(true))
        return false;
    std::thread([list] {
        net::Client http(net::make_platform_transport());
        std::string error;
        for (const Dependency *d : list)
        {
            std::string first;
            if (fetch(http, *d, d->url, first))
                continue;
            const char *mirror = dependency_mirror(*d);
            std::string second;
            if (!mirror || !fetch(http, *d, mirror, second))
                error = second.empty() ? first : second;
        }
        {
            std::lock_guard lock(error_mutex);
            download_error = error;
        }
        platform::log("[wine] dependency downloads done%s%s", error.empty() ? "" : ": ", error.c_str());
        downloading = false;
    }).detach();
    return true;
}

bool dependency_downloads_running() { return downloading.load(); }

std::string last_dependency_error()
{
    std::lock_guard lock(error_mutex);
    return download_error;
}

} // namespace akeno::wine
