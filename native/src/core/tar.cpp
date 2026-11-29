// Akeno Gaming Hub - validated .tar / .tar.gz reader (see tar.hpp).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/tar.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "miniz.h"

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <set>
#include <unistd.h>
#include <vector>

namespace akeno::tar
{
namespace
{

struct File
{
    std::FILE *f = nullptr;
    explicit File(const std::string &path, const char *mode) : f(std::fopen(path.c_str(), mode)) {}
    ~File()
    {
        if (f)
            std::fclose(f);
    }
    File(const File &) = delete;
    File &operator=(const File &) = delete;
};

std::uint64_t octal(const char *field, std::size_t size)
{
    // Base-256 (GNU) for big files: high bit of the first byte set.
    if (static_cast<unsigned char>(field[0]) & 0x80)
    {
        std::uint64_t v = static_cast<unsigned char>(field[0]) & 0x7f;
        for (std::size_t i = 1; i < size; ++i)
            v = (v << 8) | static_cast<unsigned char>(field[i]);
        return v;
    }
    std::uint64_t v = 0;
    for (std::size_t i = 0; i < size && field[i]; ++i)
    {
        if (field[i] == ' ')
            continue;
        if (field[i] < '0' || field[i] > '7')
            break;
        v = v * 8 + static_cast<std::uint64_t>(field[i] - '0');
    }
    return v;
}

std::string field_text(const char *field, std::size_t size)
{
    std::size_t n = 0;
    while (n < size && field[n])
        ++n;
    return std::string(field, n);
}

bool checksum_ok(const unsigned char *h)
{
    std::uint64_t sum = 0;
    for (int i = 0; i < 512; ++i)
        sum += (i >= 148 && i < 156) ? ' ' : h[i];
    return sum == octal(reinterpret_cast<const char *>(h) + 148, 8);
}

// "./game/x" -> "game/x"; "dir/" -> "dir".
std::string clean_name(std::string name)
{
    while (starts_with(name, "./"))
        name.erase(0, 2);
    while (!name.empty() && name.back() == '/')
        name.pop_back();
    return name;
}

struct Item
{
    std::string name;
    std::uint64_t size = 0, offset = 0; // offset of the data in the file
    bool directory = false;
    unsigned mode = 0644;
};

// The pax "path" record, if any ("<len> path=<value>\n" ...).
std::string pax_path(const std::string &data)
{
    std::size_t at = 0;
    while (at < data.size())
    {
        const std::size_t space = data.find(' ', at);
        if (space == std::string::npos)
            break;
        const std::size_t len = static_cast<std::size_t>(std::strtoull(data.c_str() + at, nullptr, 10));
        if (len == 0 || at + len > data.size())
            break;
        const std::string record = data.substr(space + 1, at + len - space - 2);
        if (starts_with(record, "path="))
            return record.substr(5);
        at += len;
    }
    return {};
}

bool collect(const std::string &path, std::vector<Item> &items, std::string &error, const zip::Limits &limits)
{
    File file(path, "rb");
    if (!file.f)
    {
        error = "The archive cannot be opened";
        return false;
    }
    unsigned char h[512];
    std::uint64_t at = 0, total = 0;
    std::string long_name;
    std::set<std::string> names;
    int zero_blocks = 0;
    for (;;)
    {
        if (std::fread(h, 1, 512, file.f) != 512)
        {
            if (zero_blocks > 0 || !items.empty())
                break; // some writers omit the second end block
            error = "The archive is truncated";
            return false;
        }
        at += 512;
        bool zero = true;
        for (unsigned char c : h)
            zero &= c == 0;
        if (zero)
        {
            if (++zero_blocks >= 2)
                break;
            continue;
        }
        zero_blocks = 0;
        if (!checksum_ok(h))
        {
            error = "The archive is damaged (header checksum)";
            return false;
        }
        const char *c = reinterpret_cast<const char *>(h);
        const char type = c[156];
        const std::uint64_t size = octal(c + 124, 12);
        const std::uint64_t padded = (size + 511) / 512 * 512;
        if (type == 'L' || type == 'x')
        {
            if (size > 64 * 1024)
            {
                error = "The archive has an oversized header record";
                return false;
            }
            std::string data(static_cast<std::size_t>(size), '\0');
            if (std::fread(data.data(), 1, data.size(), file.f) != data.size() ||
                std::fseek(file.f, static_cast<long>(padded - size), SEEK_CUR) != 0)
            {
                error = "The archive is truncated";
                return false;
            }
            at += padded;
            long_name = type == 'L' ? field_text(data.data(), data.size()) : pax_path(data);
            continue;
        }
        if (type == 'g')
        {
            if (std::fseek(file.f, static_cast<long>(padded), SEEK_CUR) != 0)
                return error = "The archive is truncated", false;
            at += padded;
            continue;
        }
        std::string name = long_name;
        long_name.clear();
        if (name.empty())
        {
            name = field_text(c, 100);
            const std::string prefix = field_text(c + 345, 155);
            if (std::memcmp(c + 257, "ustar", 5) == 0 && !prefix.empty())
                name = prefix + "/" + name;
        }
        name = clean_name(name);
        Item item;
        item.directory = type == '5';
        if (type != '0' && type != '\0' && type != '7' && !item.directory)
        {
            error = "The archive contains links or special files";
            return false;
        }
        if (name.empty() && item.directory)
            continue; // "./"
        if (!zip::safe_entry_name(name))
        {
            error = "The archive contains an unsafe path: " + sanitize_text(name, 120);
            return false;
        }
        if (!item.directory && !names.insert(name).second)
        {
            error = "The archive names a file twice: " + sanitize_text(name, 120);
            return false;
        }
        if (size > limits.max_file_bytes)
        {
            error = "An archive entry exceeds the file size limit";
            return false;
        }
        total += item.directory ? 0 : size;
        if (total > limits.max_total_bytes)
        {
            error = "The archive exceeds the unpacked size limit";
            return false;
        }
        if (items.size() >= limits.max_entries)
        {
            error = "The archive has too many entries";
            return false;
        }
        item.name = name;
        item.size = item.directory ? 0 : size;
        item.offset = at;
        item.mode = static_cast<unsigned>(octal(c + 100, 8)) & 0777;
        items.push_back(item);
        if (std::fseek(file.f, static_cast<long>(padded), SEEK_CUR) != 0)
        {
            error = "The archive is truncated";
            return false;
        }
        at += padded;
    }
    return true;
}

} // namespace

Format format_of(const std::string &filename)
{
    const std::string name = lower(filename);
    if (ends_with(name, ".tar.gz") || ends_with(name, ".tgz"))
        return Format::TarGz;
    if (ends_with(name, ".tar"))
        return Format::Tar;
    return Format::None;
}

Format sniff(const std::string &path)
{
    File file(path, "rb");
    unsigned char h[512] = {};
    if (!file.f)
        return Format::None;
    const std::size_t n = std::fread(h, 1, sizeof h, file.f);
    if (n >= 2 && h[0] == 0x1f && h[1] == 0x8b)
        return Format::TarGz;
    if (n == 512 && std::memcmp(h + 257, "ustar", 5) == 0)
        return Format::Tar;
    return Format::None;
}

bool gunzip(const std::string &gz_path, const std::string &tar_path, std::string &error, const zip::Limits &limits)
{
    File in(gz_path, "rb");
    if (!in.f)
        return error = "The archive cannot be opened", false;
    unsigned char head[10];
    if (std::fread(head, 1, 10, in.f) != 10 || head[0] != 0x1f || head[1] != 0x8b || head[2] != 8)
        return error = "The archive is not a gzip file", false;
    const unsigned flags = head[3];
    if (flags & 4) // FEXTRA
    {
        unsigned char len[2];
        if (std::fread(len, 1, 2, in.f) != 2 || std::fseek(in.f, len[0] | (len[1] << 8), SEEK_CUR) != 0)
            return error = "The archive is truncated", false;
    }
    for (unsigned bit : {8u, 16u}) // FNAME, FCOMMENT: zero-terminated
        if (flags & bit)
        {
            int ch;
            while ((ch = std::fgetc(in.f)) > 0)
            {
            }
            if (ch < 0)
                return error = "The archive is truncated", false;
        }
    if ((flags & 2) && std::fseek(in.f, 2, SEEK_CUR) != 0) // FHCRC
        return error = "The archive is truncated", false;

    File out(tar_path, "wb");
    if (!out.f)
        return error = "The unpacked archive cannot be written", false;
    auto inflator = std::make_unique<tinfl_decompressor>();
    tinfl_init(inflator.get());
    std::vector<unsigned char> dict(TINFL_LZ_DICT_SIZE), input(64 * 1024);
    std::size_t dict_at = 0, in_at = 0, in_size = 0;
    std::uint64_t written = 0;
    bool eof = false;
    mz_uint32 crc = MZ_CRC32_INIT;
    for (;;)
    {
        if (in_at == in_size && !eof)
        {
            in_size = std::fread(input.data(), 1, input.size(), in.f);
            in_at = 0;
            eof = in_size < input.size();
        }
        std::size_t in_bytes = in_size - in_at, out_bytes = dict.size() - dict_at;
        const tinfl_status status =
            tinfl_decompress(inflator.get(), input.data() + in_at, &in_bytes, dict.data(), dict.data() + dict_at,
                             &out_bytes, eof ? 0 : TINFL_FLAG_HAS_MORE_INPUT);
        in_at += in_bytes;
        if (out_bytes)
        {
            if (std::fwrite(dict.data() + dict_at, 1, out_bytes, out.f) != out_bytes)
                return error = "The unpacked archive cannot be written", false;
            crc = static_cast<mz_uint32>(mz_crc32(crc, dict.data() + dict_at, out_bytes));
            written += out_bytes;
            if (written > limits.max_total_bytes + 64 * 1024 * 1024)
                return error = "The archive exceeds the unpacked size limit", false;
            dict_at = (dict_at + out_bytes) & (dict.size() - 1);
        }
        if (status == TINFL_STATUS_DONE)
            break;
        if (status < 0 || (status == TINFL_STATUS_NEEDS_MORE_INPUT && eof && in_at == in_size))
            return error = "The archive is damaged (deflate)", false;
    }
    // Trailer: CRC-32 and size modulo 2^32 of the first member.
    unsigned char trailer[8];
    const std::size_t left = in_size - in_at;
    std::size_t have = std::min<std::size_t>(left, 8);
    std::memcpy(trailer, input.data() + in_at, have);
    if (have < 8)
        have += std::fread(trailer + have, 1, 8 - have, in.f);
    if (have == 8)
    {
        const mz_uint32 want_crc = trailer[0] | (trailer[1] << 8) | (trailer[2] << 16) |
                                   (static_cast<mz_uint32>(trailer[3]) << 24);
        if (want_crc != crc)
            return error = "The archive is damaged (CRC)", false;
    }
    return std::fflush(out.f) == 0;
}

std::optional<zip::Contents> inspect(const std::string &tar_path, std::string &error, const zip::Limits &limits)
{
    std::vector<Item> items;
    if (!collect(tar_path, items, error, limits))
        return std::nullopt;
    zip::Contents contents;
    std::string top;
    bool shared = true;
    for (const Item &item : items)
    {
        const std::size_t slash = item.name.find('/');
        const std::string first = slash == std::string::npos ? item.name : item.name.substr(0, slash);
        if ((slash == std::string::npos && !item.directory) || (!top.empty() && first != top))
            shared = false;
        if (top.empty())
            top = first;
        if (!item.directory)
        {
            contents.bytes += item.size;
            ++contents.files;
        }
    }
    if (contents.files == 0)
    {
        error = "The archive holds no files";
        return std::nullopt;
    }
    if (shared && !top.empty())
        contents.prefix = top + "/";
    return contents;
}

bool extract(const std::string &tar_path, const std::string &prefix, const std::string &destination,
             const zip::Progress &progress, std::string &error, const zip::Limits &limits)
{
    std::vector<Item> items;
    if (!collect(tar_path, items, error, limits))
        return false;
    std::uint64_t total = 0, done = 0;
    for (const Item &item : items)
        if (starts_with(item.name + "/", prefix))
            total += item.size;
    if (auto space = fs::free_space(fs::parent(destination)); space && *space < total + 16 * 1024 * 1024)
        return error = "Not enough free space to unpack (" + format_bytes(total) + " needed)", false;
    if (!fs::make_dirs(destination))
        return error = "The destination folder cannot be created", false;
    File in(tar_path, "rb");
    if (!in.f)
        return error = "The archive cannot be opened", false;
    std::vector<char> buffer(256 * 1024);
    for (const Item &item : items)
    {
        if (!starts_with(item.name, prefix) || item.name.size() <= prefix.size())
            continue;
        const std::string relative = item.name.substr(prefix.size());
        const std::string target = fs::join(destination, relative);
        if (item.directory)
        {
            if (!fs::make_dirs(target))
                return error = "A folder cannot be created: " + sanitize_text(relative, 120), false;
            continue;
        }
        if (!fs::make_dirs(fs::parent(target)))
            return error = "A folder cannot be created for " + sanitize_text(relative, 120), false;
        const int fd = ::open(target.c_str(), O_WRONLY | O_CREAT | O_EXCL, (item.mode & 0111) ? 0777 : 0666);
        if (fd < 0)
            return error = "A file cannot be created: " + sanitize_text(relative, 120), false;
        bool ok = std::fseek(in.f, static_cast<long>(item.offset), SEEK_SET) == 0;
        std::uint64_t left = item.size;
        while (ok && left)
        {
            const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(left, buffer.size()));
            ok = std::fread(buffer.data(), 1, n, in.f) == n && ::write(fd, buffer.data(), n) == static_cast<ssize_t>(n);
            left -= ok ? n : 0;
            done += ok ? n : 0;
            if (ok && progress && !progress(done, total))
            {
                ::close(fd);
                return error = "Cancelled", false;
            }
        }
        ::close(fd);
        if (!ok)
            return error = "A file could not be unpacked: " + sanitize_text(relative, 120), false;
    }
    return true;
}

} // namespace akeno::tar
