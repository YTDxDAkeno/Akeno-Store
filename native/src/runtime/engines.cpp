// Akeno Gaming Hub - LÖVE, Ren'Py, Godot and .NET games: format and engine-version detection.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime/engines.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "miniz.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace akeno::engines
{
namespace
{

std::string read_at(const std::string &path, std::uint64_t offset, std::size_t count)
{
    std::string data;
    const int file = ::open(path.c_str(), O_RDONLY);
    if (file < 0)
        return data;
    data.resize(count);
    const ssize_t got = ::pread(file, data.data(), count, static_cast<off_t>(offset));
    ::close(file);
    data.resize(got > 0 ? static_cast<std::size_t>(got) : 0);
    return data;
}

std::uint64_t file_length(const std::string &path)
{
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) ? static_cast<std::uint64_t>(st.st_size) : 0;
}

std::uint32_t le32(const std::string &d, std::size_t at)
{
    if (at + 4 > d.size())
        return 0;
    std::uint32_t v = 0;
    for (int i = 3; i >= 0; --i)
        v = v << 8 | static_cast<unsigned char>(d[at + i]);
    return v;
}

std::uint64_t le64(const std::string &d, std::size_t at)
{
    return static_cast<std::uint64_t>(le32(d, at)) | static_cast<std::uint64_t>(le32(d, at + 4)) << 32;
}

bool has_file(const std::string &folder, const char *name) { return fs::is_file(fs::join(folder, name)); }

// A file in a game folder whose name matches case-insensitively (Windows games mix cases).
bool has_file_folded(const std::string &folder, const char *name)
{
    for (const fs::Entry &entry : fs::list(folder))
        if (!entry.directory && lower(entry.name) == name)
            return true;
    return false;
}

// ---- ZIP (.love, fused programs): miniz finds the central directory from the end, so data in
// front of the archive (love.exe in a fused build) is fine.
struct Zip
{
    mz_zip_archive archive{};
    bool open = false;
    // `start`: where the archive begins (fused programs: after love.exe), `size`: its length.
    Zip(const std::string &path, std::uint64_t start, std::uint64_t size)
    {
        open = mz_zip_reader_init_file_v2(&archive, path.c_str(), 0, start, size) != 0;
    }
    ~Zip()
    {
        if (open)
            mz_zip_reader_end(&archive);
    }
    Zip(const Zip &) = delete;
    Zip &operator=(const Zip &) = delete;
    bool has(const char *name)
    {
        return open && mz_zip_reader_locate_file(&archive, name, nullptr, 0) >= 0;
    }
    std::string read(const char *name, std::size_t limit)
    {
        if (!open)
            return {};
        const int index = mz_zip_reader_locate_file(&archive, name, nullptr, 0);
        mz_zip_archive_file_stat st{};
        if (index < 0 || !mz_zip_reader_file_stat(&archive, static_cast<mz_uint>(index), &st) ||
            st.m_uncomp_size > limit)
            return {};
        std::string out(static_cast<std::size_t>(st.m_uncomp_size), '\0');
        if (!mz_zip_reader_extract_to_mem(&archive, static_cast<mz_uint>(index), out.data(), out.size(), 0))
            return {};
        return out;
    }
};

// Where the ZIP at the end of a file starts: its end-of-central-directory record (in the last
// 64 KiB) gives the directory's size and its offset from the archive's own start, so a program
// in front of it (a fused love.exe) shows as the difference. No value when there is no ZIP.
std::optional<std::uint64_t> zip_start(const std::string &path)
{
    const std::uint64_t size = file_length(path);
    if (size < 22)
        return std::nullopt;
    const std::uint64_t span = size < 65557 ? size : 65557;
    const std::string tail = read_at(path, size - span, static_cast<std::size_t>(span));
    const std::size_t at = tail.rfind(std::string("PK\x05\x06", 4));
    if (at == std::string::npos || at + 22 > tail.size())
        return std::nullopt;
    const std::uint64_t eocd = size - span + at;
    const std::uint64_t dir_size = le32(tail, at + 12), dir_offset = le32(tail, at + 16);
    if (dir_offset == 0xFFFFFFFFu || dir_size + dir_offset > eocd)
        return std::nullopt; // ZIP64 or damaged
    return eocd - dir_size - dir_offset;
}

std::optional<LoveGame> love_in_folder(const std::string &folder, int depth)
{
    // main.lua alone is not enough (Solar2D and others use it too): LÖVE's conf.lua or love.* calls.
    const auto love_code = [&](const char *name) {
        const auto text = fs::read_file(fs::join(folder, name), 1024 * 1024);
        return text && text->find("love.") != std::string::npos;
    };
    if (has_file(folder, "main.lua") && (love_code("conf.lua") || love_code("main.lua")))
    {
        LoveGame game;
        game.kind = LoveGame::Kind::Folder;
        game.root = folder;
        if (const auto conf = fs::read_file(fs::join(folder, "conf.lua"), 256 * 1024))
            game.version = love_conf_version(*conf);
        return game;
    }
    std::vector<fs::Entry> entries = fs::list(folder);
    std::vector<std::string> folders, loves, exes;
    for (const fs::Entry &entry : entries)
    {
        if (entry.name.empty() || entry.name[0] == '.' || entry.name == "__MACOSX")
            continue;
        const std::string name = lower(entry.name);
        if (entry.directory)
            folders.push_back(fs::join(folder, entry.name));
        else if (ends_with(name, ".love"))
            loves.push_back(fs::join(folder, entry.name));
        else if (ends_with(name, ".exe"))
            exes.push_back(fs::join(folder, entry.name));
    }
    for (const std::string &file : loves)
        if (auto game = probe_love(file))
            return game;
    // Fused Windows build: LÖVE's own DLLs beside a program that carries the game's ZIP.
    if (has_file_folded(folder, "love.dll") && has_file_folded(folder, "lua51.dll"))
        for (const std::string &exe : exes)
            if (auto game = probe_love(exe))
                return game;
    if (folders.size() == 1 && depth < 2)
        return love_in_folder(folders.front(), depth + 1);
    return std::nullopt;
}

int parse_int(const std::string &text, std::size_t &at)
{
    int value = 0;
    bool any = false;
    while (at < text.size() && std::isdigit(static_cast<unsigned char>(text[at])))
    {
        value = value * 10 + (text[at++] - '0');
        any = true;
        if (value > 100000)
            break;
    }
    return any ? value : -1;
}

// "8.2.3.24061702" -> 8, 2, 3.
bool parse_dotted(const std::string &text, RenpyVersion &out)
{
    std::size_t at = 0;
    const int major = parse_int(text, at);
    if (major <= 0 || at >= text.size() || text[at] != '.')
        return false;
    ++at;
    const int minor = parse_int(text, at);
    if (minor < 0)
        return false;
    int patch = 0;
    if (at < text.size() && text[at] == '.')
    {
        ++at;
        patch = parse_int(text, at);
        if (patch < 0)
            patch = 0;
    }
    out.major = major;
    out.minor = minor;
    out.patch = patch;
    return true;
}

// The string value assigned to `key` in a Python file (key = "..."/'...').
std::string python_string(const std::string &text, const char *key)
{
    std::size_t at = 0;
    const std::size_t length = std::strlen(key);
    while ((at = text.find(key, at)) != std::string::npos)
    {
        const bool line_start = at == 0 || text[at - 1] == '\n';
        std::size_t p = at + length;
        at = p;
        if (!line_start)
            continue;
        while (p < text.size() && (text[p] == ' ' || text[p] == '\t'))
            ++p;
        if (p >= text.size() || text[p] != '=')
            continue;
        ++p;
        while (p < text.size() && (text[p] == ' ' || text[p] == '\t'))
            ++p;
        if (p >= text.size() || (text[p] != '"' && text[p] != '\''))
            continue;
        const char quote = text[p++];
        const std::size_t end = text.find(quote, p);
        if (end == std::string::npos || end - p > 64)
            continue;
        return text.substr(p, end - p);
    }
    return {};
}

// version_tuple = (7, 4, 11, vc_version) in renpy/__init__.py of Ren'Py 6 and 7.
bool python_tuple(const std::string &text, RenpyVersion &out)
{
    const std::size_t at = text.find("\nversion_tuple = (");
    if (at == std::string::npos)
        return false;
    std::size_t p = at + std::strlen("\nversion_tuple = (");
    int values[3] = {-1, 0, 0};
    for (int i = 0; i < 3; ++i)
    {
        while (p < text.size() && text[p] == ' ')
            ++p;
        const int v = parse_int(text, p);
        if (v < 0)
            break;
        values[i] = v;
        while (p < text.size() && (text[p] == ' ' || text[p] == ','))
            ++p;
    }
    if (values[0] <= 0)
        return false;
    out.major = values[0];
    out.minor = values[1];
    out.patch = values[2];
    return true;
}

} // namespace

// ---- LÖVE --------------------------------------------------------------------------------------

std::string love_conf_version(std::string_view conf)
{
    // Lua comments: "--" to the end of the line (long comments "--[[ ]]" are skipped as well).
    std::string code;
    code.reserve(conf.size());
    for (std::size_t i = 0; i < conf.size();)
    {
        if (conf.compare(i, 4, "--[[") == 0)
        {
            const std::size_t end = conf.find("]]", i + 4);
            i = end == std::string_view::npos ? conf.size() : end + 2;
            continue;
        }
        if (conf.compare(i, 2, "--") == 0)
        {
            const std::size_t end = conf.find('\n', i);
            i = end == std::string_view::npos ? conf.size() : end;
            continue;
        }
        code += conf[i++];
    }
    // <name>.version = "x.y[.z]" where <name> is the table conf() was given (usually t).
    std::size_t at = 0;
    while ((at = code.find(".version", at)) != std::string::npos)
    {
        std::size_t p = at + 8;
        at = p;
        if (p < code.size() && (std::isalnum(static_cast<unsigned char>(code[p])) || code[p] == '_'))
            continue;
        while (p < code.size() && std::isspace(static_cast<unsigned char>(code[p])))
            ++p;
        if (p >= code.size() || code[p] != '=' || (p + 1 < code.size() && code[p + 1] == '='))
            continue;
        ++p;
        while (p < code.size() && std::isspace(static_cast<unsigned char>(code[p])))
            ++p;
        if (p >= code.size() || (code[p] != '"' && code[p] != '\''))
            continue;
        const char quote = code[p++];
        const std::size_t end = code.find(quote, p);
        if (end == std::string::npos || end - p > 16)
            continue;
        std::string version = code.substr(p, end - p);
        bool valid = !version.empty();
        for (char c : version)
            valid = valid && (std::isdigit(static_cast<unsigned char>(c)) || c == '.');
        if (valid)
            return version;
    }
    return {};
}

int love_major(const std::string &version)
{
    if (version.empty())
        return 0;
    std::size_t at = 0;
    const int first = parse_int(version, at);
    if (first < 0)
        return 0;
    if (first > 0)
        return first; // 11.x, 12.x
    if (at >= version.size() || version[at] != '.')
        return 0;
    ++at;
    const int second = parse_int(version, at);
    return second > 0 ? second : 0; // 0.10.2 -> 10
}

std::optional<LoveGame> probe_love(const std::string &path)
{
    if (fs::is_dir(path))
        return love_in_folder(path, 0);
    const std::string name = lower(fs::leaf(path));
    const bool love_file = ends_with(name, ".love");
    const bool exe = ends_with(name, ".exe");
    if (!love_file && !exe)
        return std::nullopt;
    const std::string head = read_at(path, 0, 4);
    if (head.size() < 2 || head.compare(0, 2, love_file ? "PK" : "MZ") != 0)
        return std::nullopt;
    const std::optional<std::uint64_t> start = zip_start(path);
    if (!start || (love_file && *start != 0) || (exe && *start == 0))
        return std::nullopt;
    Zip zip(path, *start, file_length(path) - *start);
    if (!zip.has("main.lua"))
        return std::nullopt;
    LoveGame game;
    game.kind = love_file ? LoveGame::Kind::Archive : LoveGame::Kind::Fused;
    game.root = fs::parent(path);
    game.program = path;
    game.version = love_conf_version(zip.read("conf.lua", 256 * 1024));
    return game;
}

// ---- Ren'Py ------------------------------------------------------------------------------------

std::optional<RenpyVersion> renpy_version(const std::string &folder)
{
    RenpyVersion out;
    const std::string renpy = fs::join(folder, "renpy");
    // Ren'Py 7.4+ and 8: renpy/vc_version.py has version = "8.2.3.24061702".
    if (const auto text = fs::read_file(fs::join(renpy, "vc_version.py"), 64 * 1024))
        if (parse_dotted(python_string(*text, "version"), out))
            out.evidence = "renpy/vc_version.py";
    // Ren'Py 6 and up to 7.3: version_tuple in renpy/__init__.py.
    if (out.major == 0)
        if (const auto text = fs::read_file(fs::join(renpy, "__init__.py"), 512 * 1024))
            if (python_tuple("\n" + *text, out))
                out.evidence = "renpy/__init__.py";
    // The bundled interpreter tells Python 2 from 3 (lib/py3-linux-x86_64, lib/py2-..., lib/linux-x86_64).
    bool py3_lib = false, py2_lib = false;
    for (const fs::Entry &entry : fs::list(fs::join(folder, "lib")))
        if (entry.directory)
        {
            if (starts_with(entry.name, "py3-") || starts_with(entry.name, "python3"))
                py3_lib = true;
            else if (starts_with(entry.name, "py2-") || entry.name == "linux-x86_64" || entry.name == "windows-x86_64" ||
                     entry.name == "windows-i686" || entry.name == "darwin-x86_64" || starts_with(entry.name, "python2"))
                py2_lib = true;
        }
    if (out.major == 0)
    {
        if (!py3_lib && !py2_lib)
        {
            if (!fs::is_dir(fs::join(folder, "game")))
                return std::nullopt;
            // Only the game folder (a Ren'Py web or mobile copy): .rpyc says "RENPY RPC2" since 6.18;
            // the Python line cannot be read from it.
            return std::nullopt;
        }
        out.major = py3_lib ? 8 : 7;
        out.evidence = py3_lib ? "lib/py3-*" : "lib/<platform> (Python 2)";
    }
    out.python3 = out.major >= 8 || (py3_lib && !py2_lib);
    return out;
}

std::string renpy_line(const RenpyVersion &version)
{
    if (version.python3)
        return "renpy8";
    return version.major >= 7 ? "renpy7" : "renpy6";
}

std::string renpy_engine(const RenpyVersion &version)
{
    return renpy_line(version) == "renpy8" ? "renpy8" : "renpy7";
}

// ---- Godot -------------------------------------------------------------------------------------

std::optional<GodotPack> godot_pack(const std::string &file)
{
    GodotPack pack;
    std::string head = read_at(file, 0, 20);
    if (head.size() < 20 || head.compare(0, 4, "GDPC") != 0)
    {
        // Embedded in the exported program: ... <pack> <u64 pack size> "GDPC" at the very end.
        const std::uint64_t size = file_length(file);
        if (size < 32)
            return std::nullopt;
        const std::string tail = read_at(file, size - 12, 12);
        if (tail.size() != 12 || tail.compare(8, 4, "GDPC") != 0)
            return std::nullopt;
        const std::uint64_t pack_size = le64(tail, 0);
        if (pack_size < 20 || pack_size > size - 12)
            return std::nullopt;
        pack.embedded = true;
        pack.offset = size - 12 - pack_size;
        head = read_at(file, pack.offset, 20);
        if (head.size() < 20 || head.compare(0, 4, "GDPC") != 0)
            return std::nullopt;
    }
    pack.format = le32(head, 4);
    pack.major = le32(head, 8);
    pack.minor = le32(head, 12);
    pack.patch = le32(head, 16);
    if (pack.format == 0 || pack.format > 16 || pack.major == 0 || pack.major > 16 || pack.minor > 100 || pack.patch > 100)
        return std::nullopt;
    return pack;
}

std::string godot_version_text(const GodotPack &pack)
{
    return std::to_string(pack.major) + "." + std::to_string(pack.minor) + "." + std::to_string(pack.patch);
}

// ---- .NET --------------------------------------------------------------------------------------

std::string dotnet_framework(const std::string &folder)
{
    if (has_file_folded(folder, "fna.dll"))
        return "FNA";
    if (has_file_folded(folder, "monogame.framework.dll"))
        return "MonoGame";
    if (has_file_folded(folder, "microsoft.xna.framework.dll"))
        return "XNA";
    return {};
}

} // namespace akeno::engines
