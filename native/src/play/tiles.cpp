// Akeno Gaming Hub - home-screen tiles for library games, and taking tiles off the home screen.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/tiles.hpp"

#include "core/fs.hpp"
#include "core/json.hpp"
#include "core/util.hpp"
#include "install/library.hpp"
#include "platform/platform.hpp"
#include "play/library.hpp"
#include "runtime/launch.hpp"

#include <cstdlib>

namespace akeno::tiles
{
namespace
{
std::string settings_path() { return fs::join(platform::data_dir(), "tiles.json"); }

std::string asset(const std::string &relative)
{
    if (platform::is_console())
        return "/app0/assets/" + relative;
    const char *forced = std::getenv("AKENO_ASSETS");
    return std::string(forced && *forced ? forced : AKENO_ASSET_DIR) + "/" + relative;
}

bool tile_id(const std::string &name)
{
    if (!is_title_id(name) || name.compare(0, 4, "PPSA") != 0)
        return false;
    const int number = std::atoi(name.c_str() + 4);
    return number >= kShortcutFirst && number <= kShortcutLast;
}
} // namespace

bool auto_tile()
{
    const auto text = fs::read_file(settings_path(), 16 * 1024);
    if (!text)
        return false;
    const json::Document doc = json::Document::parse(*text, 16 * 1024);
    return doc.root()["auto_tile"].boolean(false);
}

bool set_auto_tile(bool on)
{
    return fs::write_atomic(settings_path(), std::string("{\"schema\": 1, \"auto_tile\": ") + (on ? "true" : "false") +
                                                 "}\n");
}

std::string tile_game(const std::string &tile_folder)
{
    if (!tile_id(fs::leaf(tile_folder)))
        return {};
    const auto text = fs::read_file(fs::join(tile_folder, "forward.txt"), 8 * 1024);
    if (!text)
        return {};
    const auto lines = split(*text, '\n');
    if (lines.size() < 3 || trim(lines[0]) != "AKENO-LAUNCH 1" || trim(lines[1]) != kAkenoTitleId)
        return {};
    for (std::size_t i = 2; i < lines.size(); ++i)
    {
        const std::string arg = trim(lines[i]);
        if (starts_with(arg, "--play="))
        {
            const std::string id = arg.substr(7);
            return valid_library_id(id) ? id : std::string();
        }
    }
    return {};
}

std::vector<std::string> tiles_for_game(const std::vector<std::string> &roots, const std::string &id)
{
    std::vector<std::string> out;
    if (!valid_library_id(id))
        return out;
    for (const std::string &root : roots)
        for (const fs::Entry &entry : fs::list(root))
            if (entry.directory && tile_id(entry.name))
            {
                const std::string folder = fs::join(root, entry.name);
                if (tile_game(folder) == id)
                    out.push_back(folder);
            }
    return out;
}

std::string unregister_request(const std::vector<std::string> &title_ids)
{
    std::string text = "AKENO-UNREGISTER 1\n";
    for (const std::string &id : title_ids)
        if (is_title_id(id))
            text += id + "\n";
    return text;
}

bool unregister_allowed(const std::string &title_id, const std::vector<std::string> &roots)
{
    if (!is_title_id(title_id) || title_id == kAkenoTitleId)
        return false;
    for (const std::string &root : roots)
        if (fs::exists(fs::join(root, title_id)))
            return false; // still installed there: the home screen keeps it
    return true;
}

bool request_unregister(const std::vector<std::string> &title_ids, const std::vector<std::string> &roots,
                        std::string &error)
{
    std::vector<std::string> allowed;
    for (const std::string &id : title_ids)
        if (unregister_allowed(id, roots))
            allowed.push_back(id);
    if (allowed.empty())
    {
        error = "Kein Titel zum Entfernen aus dem Hauptmenü";
        return false;
    }
    if (!platform::is_console())
    {
        error = "Hauptmenü-Einträge gibt es nur auf der PS5 (Host-Build)";
        return false;
    }
    const std::string dir = fs::join(platform::data_dir(), "launch");
    const auto payload = fs::read_file(asset("payload/akeno-unregister.elf"), 4 * 1024 * 1024);
    if (!payload)
    {
        error = "Die Payload akeno-unregister.elf fehlt im Akeno-Paket";
        return false;
    }
    const std::string staged = fs::join(dir, "akeno-unregister.elf");
    if (!fs::make_dirs(dir) || !fs::write_atomic(fs::join(dir, "unregister.txt"), unregister_request(allowed)) ||
        !fs::write_atomic(staged, *payload))
    {
        error = "Die Anfrage kann nicht gespeichert werden (" + dir + ")";
        return false;
    }
    platform::log("[tiles] asking the console to drop %zu title(s) from the home screen", allowed.size());
    return platform::send_to_loader(staged, error);
}

int remove_tiles_for_game(const std::vector<std::string> &roots, const std::string &receipts_dir, const std::string &id)
{
    std::vector<std::string> removed;
    for (const std::string &folder : tiles_for_game(roots, id))
        if (fs::remove_tree(folder))
        {
            const std::string title = fs::leaf(folder);
            Library(receipts_dir).remove_receipt(title);
            removed.push_back(title);
        }
    if (!removed.empty())
    {
        std::string error;
        if (!request_unregister(removed, roots, error))
            platform::log("[tiles] %s: home screen keeps the tile until ShadowMountPlus scans (%s)", id.c_str(),
                          error.c_str());
    }
    return static_cast<int>(removed.size());
}

} // namespace akeno::tiles
