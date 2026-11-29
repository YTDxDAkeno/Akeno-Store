// Akeno Gaming Hub - own ROMs/disc images for native ports and recompilations.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime/rom_import.hpp"

#include "core/fs.hpp"
#include "core/json.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace akeno::recomp
{

// ---------------------------------------------------------------------------------------
// SHA-1 (FIPS 180-4), for comparing dumps with the hashes ports publish.

namespace
{
std::uint32_t rol(std::uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }
} // namespace

Sha1::Sha1() : h_{0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u}, buffer_{} {}

void Sha1::block(const unsigned char *p)
{
    std::uint32_t w[80];
    for (int i = 0; i < 16; ++i)
        w[i] = std::uint32_t(p[4 * i]) << 24 | std::uint32_t(p[4 * i + 1]) << 16 | std::uint32_t(p[4 * i + 2]) << 8 |
               p[4 * i + 3];
    for (int i = 16; i < 80; ++i)
        w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    std::uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4];
    for (int i = 0; i < 80; ++i)
    {
        std::uint32_t f, k;
        if (i < 20)
            f = (b & c) | (~b & d), k = 0x5A827999u;
        else if (i < 40)
            f = b ^ c ^ d, k = 0x6ED9EBA1u;
        else if (i < 60)
            f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDCu;
        else
            f = b ^ c ^ d, k = 0xCA62C1D6u;
        const std::uint32_t t = rol(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rol(b, 30);
        b = a;
        a = t;
    }
    h_[0] += a, h_[1] += b, h_[2] += c, h_[3] += d, h_[4] += e;
}

void Sha1::update(const void *data, std::size_t size)
{
    const auto *p = static_cast<const unsigned char *>(data);
    length_ += size;
    while (size > 0)
    {
        const std::size_t take = std::min(size, sizeof buffer_ - used_);
        std::memcpy(buffer_ + used_, p, take);
        used_ += take, p += take, size -= take;
        if (used_ == sizeof buffer_)
        {
            block(buffer_);
            used_ = 0;
        }
    }
}

std::string Sha1::hex()
{
    const std::uint64_t bits = length_ * 8;
    const unsigned char pad = 0x80;
    update(&pad, 1);
    const unsigned char zero = 0;
    while (used_ != 56)
        update(&zero, 1);
    unsigned char tail[8];
    for (int i = 0; i < 8; ++i)
        tail[i] = static_cast<unsigned char>(bits >> (56 - 8 * i));
    update(tail, 8);
    char out[41];
    for (int i = 0; i < 5; ++i)
        std::snprintf(out + 8 * i, 9, "%08x", h_[i]);
    return std::string(out, 40);
}

std::string sha1_hex(std::string_view data)
{
    Sha1 sha;
    sha.update(data);
    return sha.hex();
}

// ---------------------------------------------------------------------------------------
// N64 byte order

N64Order n64_order(std::string_view h)
{
    if (h.size() < 4)
        return N64Order::None;
    if (h.compare(0, 4, "\x80\x37\x12\x40") == 0)
        return N64Order::Z64;
    if (h.compare(0, 4, "\x37\x80\x40\x12") == 0)
        return N64Order::V64;
    if (h.compare(0, 4, "\x40\x12\x37\x80") == 0)
        return N64Order::N64;
    return N64Order::None;
}

bool n64_to_z64(std::string &rom)
{
    const N64Order order = n64_order(rom);
    if (order == N64Order::None || rom.size() % 4 != 0)
        return false;
    if (order == N64Order::V64)
        for (std::size_t i = 0; i + 1 < rom.size(); i += 2)
            std::swap(rom[i], rom[i + 1]);
    else if (order == N64Order::N64)
        for (std::size_t i = 0; i + 3 < rom.size(); i += 4)
        {
            std::swap(rom[i], rom[i + 3]);
            std::swap(rom[i + 1], rom[i + 2]);
        }
    return true;
}

std::optional<std::string> dump_sha1(const std::string &path)
{
    constexpr std::uint64_t kLimit = 128ull * 1024 * 1024;
    const auto size = fs::file_size(path);
    if (!size || *size == 0 || *size > kLimit)
        return std::nullopt;
    auto data = fs::read_file(path, kLimit);
    if (!data)
        return std::nullopt;
    if (n64_order(*data) != N64Order::None)
        n64_to_z64(*data);
    return sha1_hex(*data);
}

// ---------------------------------------------------------------------------------------
// Matching dumps with ports

namespace
{
std::string extension(const std::string &path)
{
    const std::string name = lower(fs::leaf(path));
    const std::size_t dot = name.rfind('.');
    return dot == std::string::npos ? std::string() : name.substr(dot);
}

bool ext_fits(const Game::SetupSlot &slot, const std::string &path)
{
    if (slot.ext.empty())
        return true;
    const std::string ext = extension(path);
    return std::find(slot.ext.begin(), slot.ext.end(), ext) != slot.ext.end();
}

// The disc ID or serial of the dump named in the listing ("GZLE01", "SLUS-21590", "SLUS21590").
bool names_dump(const Game &g, const Detection &dump)
{
    std::string id = lower(dump.game_id);
    if (id.size() < 6)
        return false; // N64/GBA game codes (4 letters) are too short to search for in prose
    const std::string text = lower(g.title + " " + g.needs + " " + g.description);
    std::string compact = id;
    compact.erase(std::remove(compact.begin(), compact.end(), '-'), compact.end());
    return text.find(id) != std::string::npos || text.find(compact) != std::string::npos;
}
} // namespace

bool slot_accepts(const Game::SetupSlot &slot, const std::string &path, const std::string &sha1, std::string &why)
{
    if (!ext_fits(slot, path))
    {
        why = "Dateiendung passt nicht (erwartet: " + [&] {
            std::string list;
            for (const auto &e : slot.ext)
                list += (list.empty() ? "" : ", ") + e;
            return list;
        }() + ")";
        return false;
    }
    if (!slot.sha1.empty())
    {
        if (sha1.empty())
        {
            why = "SHA-1 konnte nicht berechnet werden";
            return false;
        }
        if (std::find(slot.sha1.begin(), slot.sha1.end(), lower(sha1)) == slot.sha1.end())
        {
            why = "Nicht die Fassung, die der Port unterstützt (SHA-1 " + sha1.substr(0, 12) + "…)";
            return false;
        }
    }
    return true;
}

std::vector<Match> find_ports(const Detection &dump, const std::string &path, const std::vector<Game> &games)
{
    std::vector<Match> out;
    if (dump.platform.empty())
        return out;
    const std::string sha1 = dump_sha1(path).value_or("");
    std::vector<std::size_t> candidates;
    std::vector<std::string> texts;
    for (std::size_t i = 0; i < games.size(); ++i)
    {
        const Game &g = games[i];
        if (g.access != Access::Install || g.runtime != "native")
            continue;
        candidates.push_back(i);
        texts.push_back(lower(g.title + " " + g.needs + " " + g.description));
    }
    std::vector<int> text_score(games.size(), 0);
    for (const PortCandidate &c : match_ports(dump, texts))
        text_score[candidates[c.index]] = c.score;
    for (const std::size_t i : candidates)
    {
        const Game &g = games[i];
        Match best;
        best.game = i;
        for (std::size_t s = 0; s < g.setup.size(); ++s)
        {
            const Game::SetupSlot &slot = g.setup[s];
            std::string why;
            if (!slot.disc_id.empty())
            {
                // The port declares the exact disc it takes.
                if (lower(slot.disc_id) == lower(dump.game_id) && ext_fits(slot, path))
                {
                    best.slot = static_cast<int>(s);
                    best.score = 900;
                    best.reason = "Disc-ID " + dump.game_id + " ist genau die, die der Port verlangt";
                    break;
                }
                continue;
            }
            if (!slot.sha1.empty())
            {
                if (slot_accepts(slot, path, sha1, why))
                {
                    best.slot = static_cast<int>(s);
                    best.score = 1000;
                    best.hash_verified = true;
                    best.reason = "SHA-1 stimmt mit der vom Port veröffentlichten Fassung überein";
                    break;
                }
                continue; // a slot with published hashes takes nothing else
            }
            if (!ext_fits(slot, path))
                continue;
            int score = 0;
            if (names_dump(g, dump))
                score = 500, best.reason = "Die Store-Seite nennt genau dieses Original (" + dump.game_id + ")";
            else if (text_score[i] >= 15)
                score = 100 + text_score[i], best.reason = "Plattform und Titel passen (ohne Prüfsumme)";
            if (score > best.score)
            {
                best.score = score;
                best.slot = static_cast<int>(s);
            }
        }
        if (best.score == 0 && g.setup.empty())
        {
            if (names_dump(g, dump))
                best.score = 400, best.reason = "Die Store-Seite nennt genau dieses Original (" + dump.game_id + ")";
            else if (text_score[i] >= 15)
                best.score = text_score[i], best.reason = "Plattform und Titel passen; Einrichtung laut Store-Seite";
        }
        if (best.score > 0)
            out.push_back(best);
    }
    std::sort(out.begin(), out.end(), [](const Match &a, const Match &b) { return a.score > b.score; });
    return out;
}

std::string slot_destination(const Game &port, const Game::SetupSlot &slot, const std::string &title_folder,
                             const std::string &source_path)
{
    const std::string base = port.setup_dir.empty() ? title_folder : port.setup_dir;
    const std::string folder = slot.to.empty() || slot.to == "." ? base : fs::join(base, slot.to);
    std::string name = slot.name.empty() ? fs::leaf(source_path) : slot.name;
    // A .n64/.v64 dump converted for the port is a .z64 file.
    if (slot.name.empty() && slot.n64)
    {
        const std::size_t dot = name.rfind('.');
        name = (dot == std::string::npos ? name : name.substr(0, dot)) + ".z64";
    }
    return fs::join(folder, name);
}

bool place_dump(const Game &port, int slot_index, const std::string &title_folder, const std::string &source_path,
                std::string &destination, std::string &error)
{
    if (slot_index < 0 || slot_index >= static_cast<int>(port.setup.size()))
    {
        error = "Der Port hat kein Import-Profil; die Store-Seite beschreibt, wohin das Original gehört";
        return false;
    }
    const Game::SetupSlot &slot = port.setup[static_cast<std::size_t>(slot_index)];
    if (slot.kind != "file" && slot.kind != "image")
    {
        error = "Dieses Original muss entpackt werden (" + slot.kind +
                "); das kann Akeno noch nicht – die Store-Seite des Ports beschreibt den Weg";
        return false;
    }
    if (!fs::is_dir(title_folder))
    {
        error = "Der Port ist nicht installiert (" + title_folder + ")";
        return false;
    }
    const std::string sha1 = dump_sha1(source_path).value_or("");
    std::string why;
    if (!slot_accepts(slot, source_path, sha1, why))
    {
        error = why;
        return false;
    }
    destination = slot_destination(port, slot, title_folder, source_path);
    // Data folders a port declares live below /data; title folders are where the port is installed.
    const std::string base = port.setup_dir.empty() ? title_folder : port.setup_dir;
    if (!starts_with(destination, base + "/") || destination.find("/../") != std::string::npos)
    {
        error = "Ungültiges Ziel im Import-Profil";
        return false;
    }
    const auto source_size = fs::file_size(source_path);
    if (!source_size)
    {
        error = "Das Original kann nicht gelesen werden";
        return false;
    }
    if (fs::is_file(destination))
    {
        // Same size: the dump is already there (an N64 ROM keeps its size when its byte order changes).
        if (fs::file_size(destination) == source_size)
            return true;
        error = destination + " gibt es schon (eine andere Datei); Akeno überschreibt sie nicht";
        return false;
    }
    if (!fs::make_dirs(fs::parent(destination)))
    {
        error = fs::parent(destination) + " ist nicht beschreibbar";
        return false;
    }
    std::optional<std::string> cartridge;
    if (slot.n64 && *source_size <= 128ull * 1024 * 1024)
        cartridge = fs::read_file(source_path, 128 * 1024 * 1024);
    if (cartridge && n64_order(*cartridge) != N64Order::None)
    {
        // Cartridges are small: convert in memory.
        if (!n64_to_z64(*cartridge) || !fs::write_atomic(destination, *cartridge))
        {
            error = "Das ROM kann nicht umgewandelt oder geschrieben werden";
            return false;
        }
    }
    else
    {
        // Disc images can be gigabytes: copy in pieces to a temporary name, then rename.
        const std::string temporary = destination + ".akeno-part";
        FILE *in = std::fopen(source_path.c_str(), "rb");
        FILE *out = in ? std::fopen(temporary.c_str(), "wb") : nullptr;
        bool ok = in && out;
        static char piece[1 << 20];
        while (ok)
        {
            const std::size_t n = std::fread(piece, 1, sizeof piece, in);
            if (n == 0)
            {
                ok = !std::ferror(in);
                break;
            }
            ok = std::fwrite(piece, 1, n, out) == n;
        }
        if (out && std::fclose(out) != 0)
            ok = false;
        if (in)
            std::fclose(in);
        if (!ok || !fs::rename(temporary, destination))
        {
            fs::remove_tree(temporary);
            error = "Kopieren nach " + destination + " fehlgeschlagen (Platz? Schreibrechte?)";
            return false;
        }
    }
    fs::chmod_tree(destination, 0777);
    platform::log("[recomp] %s: %s -> %s", port.title.c_str(), source_path.c_str(), destination.c_str());
    return true;
}

// ---------------------------------------------------------------------------------------
// Imports waiting for an install

namespace
{
std::string pending_path() { return fs::join(platform::data_dir(), "rom-imports.json"); }

std::vector<Pending> read_pending()
{
    std::vector<Pending> out;
    const auto text = fs::read_file(pending_path(), 256 * 1024);
    if (!text)
        return out;
    const json::Document doc = json::Document::parse(*text, 256 * 1024);
    doc.root()["pending"].each([&](json::Value v) {
        Pending p{v.str("title_id"), v.str("game_id"), v.str("slot"), v.str("path")};
        if (is_title_id(p.title_id) && !p.path.empty() && p.path.front() == '/' && out.size() < 64)
            out.push_back(std::move(p));
    });
    return out;
}

bool write_pending(const std::vector<Pending> &list)
{
    std::string text = "{\"schema\": 1, \"pending\": [";
    for (std::size_t i = 0; i < list.size(); ++i)
        text += std::string(i ? ",\n  " : "\n  ") + "{\"title_id\": " + json::quote(list[i].title_id) +
                ", \"game_id\": " + json::quote(list[i].game_id) + ", \"slot\": " + json::quote(list[i].slot) +
                ", \"path\": " + json::quote(list[i].path) + "}";
    text += list.empty() ? "]}\n" : "\n]}\n";
    return fs::write_atomic(pending_path(), text);
}
} // namespace

bool add_pending(const Pending &pending)
{
    if (!is_title_id(pending.title_id))
        return false;
    auto list = read_pending();
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const Pending &p) { return p.title_id == pending.title_id && p.slot == pending.slot; }),
               list.end());
    list.push_back(pending);
    return write_pending(list);
}

std::vector<Pending> take_pending(const std::string &title_id)
{
    auto list = read_pending();
    std::vector<Pending> taken, kept;
    for (auto &p : list)
        (p.title_id == title_id ? taken : kept).push_back(std::move(p));
    if (!taken.empty())
        write_pending(kept);
    return taken;
}

} // namespace akeno::recomp
