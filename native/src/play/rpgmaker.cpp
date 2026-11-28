// Akeno Gaming Hub - RPG Maker 2000/2003 games in the library: RTP state and saves.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/rpgmaker.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <optional>

namespace akeno::rpgmaker
{
namespace
{

// RPG Maker's LCF files: BER-compressed integers, chunks of (id, size, data).
struct Reader
{
    const std::string &data;
    std::size_t pos, end;
    bool ok = true;

    std::uint32_t ber()
    {
        std::uint32_t value = 0;
        for (int i = 0; i < 5; ++i)
        {
            if (pos >= end)
            {
                ok = false;
                return 0;
            }
            const auto b = static_cast<unsigned char>(data[pos++]);
            value = value << 7 | (b & 0x7F);
            if (!(b & 0x80))
                return value;
        }
        ok = false;
        return 0;
    }
};

// Calls visit(id, begin, size) for each chunk of a struct in [pos, end).
template <typename Visit> void chunks(const std::string &data, std::size_t pos, std::size_t end, Visit &&visit)
{
    Reader r{data, pos, end};
    while (r.ok && r.pos < r.end)
    {
        const std::uint32_t id = r.ber();
        if (!r.ok || id == 0) // a struct ends with a zero id
            return;
        const std::uint32_t size = r.ber();
        if (!r.ok || size > r.end - r.pos)
            return;
        visit(id, r.pos, static_cast<std::size_t>(size));
        r.pos += size;
    }
}

// The name (chunk 0x01) of a Sound or Music struct.
std::string sound_name(const std::string &data, std::size_t pos, std::size_t size)
{
    std::string name;
    chunks(data, pos, pos + size, [&](std::uint32_t id, std::size_t at, std::size_t length) {
        if (id == 0x01)
            name = data.substr(at, length);
    });
    return name;
}

bool ascii(const std::string &text)
{
    return std::all_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

// A child of `dir` whose name matches case-insensitively (RPG Maker games come from Windows).
std::optional<std::string> child(const std::string &dir, const std::string &name, bool directory)
{
    for (const fs::Entry &entry : fs::list(dir))
        if (entry.directory == directory && lower(entry.name) == lower(name))
            return fs::join(dir, entry.name);
    return std::nullopt;
}

// Whether the game ships `folder/name` with one of the extensions the player tries.
bool has_asset(const std::string &game, const std::string &folder, const std::string &name)
{
    const auto dir = child(game, folder, true);
    if (!dir)
        return false;
    static const char *const extensions[] = {"", ".png", ".bmp", ".xyz", ".wav", ".mp3", ".ogg", ".mid", ".midi", ".wma",
                                             ".opus", ".flac"};
    for (const fs::Entry &entry : fs::list(*dir))
        if (!entry.directory)
            for (const char *ext : extensions)
                if (lower(entry.name) == lower(name + ext))
                    return true;
    return false;
}

std::string local_time(std::int64_t when, const char *format)
{
    const std::time_t t = static_cast<std::time_t>(when);
    std::tm local{};
    localtime_r(&t, &local);
    char text[64];
    std::strftime(text, sizeof text, format, &local);
    return text;
}

bool full_package_flag(const std::string &game)
{
    const auto ini = child(game, "RPG_RT.ini", false);
    if (!ini)
        return false;
    const auto text = fs::read_file(*ini, 256 * 1024);
    if (!text)
        return false;
    bool section = false;
    for (const std::string &raw : split(*text, '\n'))
    {
        const std::string line = trim(raw);
        if (!line.empty() && line.front() == '[')
            section = lower(line) == "[rpg_rt]";
        else if (section && starts_with(lower(line), "fullpackageflag"))
        {
            const auto eq = line.find('=');
            return eq != std::string::npos && trim(line.substr(eq + 1)) == "1";
        }
    }
    return false;
}

} // namespace

DatabaseInfo read_database(const std::string &game_folder)
{
    DatabaseInfo info;
    const auto path = child(game_folder, "RPG_RT.ldb", false);
    if (!path)
        return info;
    const auto data = fs::read_file(*path, 64 * 1024 * 1024);
    if (!data)
        return info;
    Reader r{*data, 0, data->size()};
    const std::uint32_t header = r.ber();
    if (!r.ok || header > 32 || r.pos + header > data->size() || data->compare(r.pos, header, "LcfDataBase") != 0)
        return info;
    chunks(*data, r.pos + header, data->size(), [&](std::uint32_t id, std::size_t at, std::size_t size) {
        if (id != 0x16) // Database.system
            return;
        info.valid = true;
        chunks(*data, at, at + size, [&](std::uint32_t field, std::size_t pos, std::size_t length) {
            switch (field)
            {
            case 0x0A: { // ldb_id: 2003 for RPG Maker 2003 databases
                Reader value{*data, pos, pos + length};
                if (value.ber() == 2003 && value.ok)
                    info.engine = 2003;
                break;
            }
            case 0x11: info.title_name = data->substr(pos, length); break;
            case 0x13: info.system_name = data->substr(pos, length); break;
            case 0x1F: info.title_music = sound_name(*data, pos, length); break;
            case 0x29: info.cursor_se = sound_name(*data, pos, length); break;
            default: break;
            }
        });
    });
    return info;
}

std::string rtp_folder(int engine)
{
    return fs::join(fs::join(platform::data_dir(), "rtp"), engine == 2003 ? "2003" : "2000");
}

std::string find_rtp_root(const std::string &dir)
{
    const auto looks_like_rtp = [](const std::string &folder) {
        int hits = 0;
        for (const char *name : {"CharSet", "ChipSet", "System", "Sound", "Music", "FaceSet", "Battle", "Title"})
            hits += child(folder, name, true).has_value();
        return hits >= 4;
    };
    if (!fs::is_dir(dir))
        return {};
    if (looks_like_rtp(dir))
        return dir;
    for (const fs::Entry &a : fs::list(dir))
        if (a.directory)
        {
            const std::string first = fs::join(dir, a.name);
            if (looks_like_rtp(first))
                return first;
            for (const fs::Entry &b : fs::list(first))
                if (b.directory && looks_like_rtp(fs::join(first, b.name)))
                    return fs::join(first, b.name);
        }
    return {};
}

RtpStatus rtp_status(const GameProfile &profile)
{
    RtpStatus status;
    const DatabaseInfo db = read_database(profile.folder);
    status.engine = db.engine;
    status.full_package = full_package_flag(profile.folder);
    status.folder = rtp_folder(status.engine);
    status.root = find_rtp_root(status.folder);
    const auto add = [&status](const std::string &asset) {
        if (std::find(status.missing.begin(), status.missing.end(), asset) == status.missing.end() &&
            status.missing.size() < 8)
            status.missing.push_back(asset);
    };
    // Assets the database names that the game does not ship. Names in the game's code page
    // (non-ASCII) cannot be compared with the file names here and are left to the player.
    const struct
    {
        const char *folder;
        const std::string &name;
    } assets[] = {{"System", db.system_name}, {"Title", db.title_name}, {"Sound", db.cursor_se}, {"Music", db.title_music}};
    for (const auto &asset : assets)
        if (!asset.name.empty() && asset.name != "(OFF)" && ascii(asset.name) &&
            !has_asset(profile.folder, asset.folder, asset.name))
            add(std::string(asset.folder) + "/" + asset.name);
    // The player's log of the last start names the RTP files it could not find.
    const std::string log = fs::join(fs::join(library_dir(profile.id), "config"), "EasyRPG-Player.log");
    if (const auto text = fs::read_file(log, 2 * 1024 * 1024))
        for (const std::string &line : split(*text, '\n'))
        {
            const auto at = line.find("Cannot find: ");
            if (at == std::string::npos || line.find("RTP") == std::string::npos)
                continue;
            const std::string rest = line.substr(at + 13);
            add(rest.substr(0, rest.find(". ")));
        }
    const std::string version = status.engine == 2003 ? "RPG Maker 2003" : "RPG Maker 2000";
    if (status.full_package && status.missing.empty())
    {
        status.state = Rtp::NotNeeded;
        status.summary = "RTP: nicht nötig (das Spiel bringt alle Dateien mit)";
    }
    else if (!status.missing.empty())
    {
        status.state = status.root.empty() ? Rtp::Missing : Rtp::Installed;
        status.summary = status.root.empty()
                             ? "RTP: fehlt – " + version + "-RTP nach " + status.folder + " kopieren"
                             : "RTP: " + version + "-RTP gefunden (" + status.root + ")";
    }
    else if (!status.root.empty())
    {
        status.state = Rtp::Installed;
        status.summary = "RTP: " + version + "-RTP gefunden, wird bei Bedarf genutzt";
    }
    else
    {
        status.state = Rtp::Unknown;
        status.summary = "RTP: vermutlich nicht nötig (kein FullPackageFlag, keine fehlenden Dateien erkannt)";
    }
    return status;
}

std::string rtp_advice(const RtpStatus &status)
{
    const bool v2003 = status.engine == 2003;
    std::string text = std::string("Das Spiel braucht das ") + (v2003 ? "RPG Maker 2003" : "RPG Maker 2000") +
                       " Runtime Package (RTP).\n";
    if (!status.missing.empty())
    {
        text += "Fehlt im Spiel: ";
        for (std::size_t i = 0; i < status.missing.size() && i < 3; ++i)
            text += (i ? ", " : "") + status.missing[i];
        text += "\n";
    }
    text += std::string("Das kostenlose offizielle RTP gibt es bei rpgmakerweb.com (Downloads → RPG Maker ") +
            (v2003 ? "2003" : "2000") +
            " RTP). Am PC installieren oder entpacken und den Inhalt (Ordner CharSet, ChipSet, System …) nach " +
            status.folder + " kopieren, z. B. per FTP.\nFreie Alternative: EasyRPG RTP (CC BY 4.0, easyrpg.org/rtp-replacement)"
            " – ersetzt die Originaldateien durch eigene Grafiken und Klänge.";
    return text;
}

std::string rtp_path_for(const GameProfile &profile)
{
    const DatabaseInfo db = read_database(profile.folder);
    return find_rtp_root(rtp_folder(db.engine));
}

std::vector<SaveSlot> list_saves(const std::string &saves_folder)
{
    std::vector<SaveSlot> out;
    for (const fs::Entry &entry : fs::list(saves_folder))
    {
        const std::string name = lower(entry.name);
        // Save01.lsd .. Save99.lsd (RPG Maker uses 15 slots, EasyRPG may show more)
        if (entry.directory || name.size() != 10 || !starts_with(name, "save") || !ends_with(name, ".lsd") ||
            !std::isdigit(static_cast<unsigned char>(name[4])) || !std::isdigit(static_cast<unsigned char>(name[5])))
            continue;
        SaveSlot slot;
        slot.slot = (name[4] - '0') * 10 + (name[5] - '0');
        slot.path = fs::join(saves_folder, entry.name);
        struct stat info{};
        if (slot.slot == 0 || ::stat(slot.path.c_str(), &info) != 0)
            continue;
        slot.size = static_cast<std::uint64_t>(info.st_size);
        slot.modified = static_cast<std::int64_t>(info.st_mtime);
        out.push_back(slot);
    }
    std::sort(out.begin(), out.end(), [](const SaveSlot &a, const SaveSlot &b) { return a.slot < b.slot; });
    return out;
}

std::string format_save(const SaveSlot &save)
{
    return "Slot " + std::to_string(save.slot) + " · " + local_time(save.modified, "%d.%m.%Y %H:%M") + " · " +
           format_bytes(save.size);
}

std::string backup_root(const std::string &id) { return fs::join(fs::join(platform::data_dir(), "backups"), id); }

std::string backup_saves(const GameProfile &profile, std::string &error)
{
    const auto saves = list_saves(profile.saves);
    if (saves.empty())
    {
        error = "Keine Spielstände vorhanden";
        return {};
    }
    const std::string base = fs::join(backup_root(profile.id), local_time(platform::unix_time(), "%Y%m%d-%H%M%S"));
    std::string target = base;
    for (int n = 2; fs::exists(target) && n < 100; ++n)
        target = base + "-" + std::to_string(n);
    if (!fs::make_dirs(target))
    {
        error = target + " ist nicht beschreibbar";
        return {};
    }
    // Every file of the save folder: the slots and whatever else the player keeps there.
    for (const fs::Entry &entry : fs::list(profile.saves))
    {
        if (entry.directory)
            continue;
        const auto data = fs::read_file(fs::join(profile.saves, entry.name), 64 * 1024 * 1024);
        if (!data || !fs::write_atomic(fs::join(target, entry.name), *data))
        {
            error = "Kopieren fehlgeschlagen: " + entry.name;
            return {};
        }
    }
    return target;
}

bool delete_save(const GameProfile &profile, int slot, std::string &error)
{
    for (const SaveSlot &save : list_saves(profile.saves))
        if (save.slot == slot)
        {
            if (std::remove(save.path.c_str()) == 0)
                return true;
            error = "Löschen fehlgeschlagen: " + save.path;
            return false;
        }
    error = "Slot " + std::to_string(slot) + " gibt es nicht";
    return false;
}

} // namespace akeno::rpgmaker
