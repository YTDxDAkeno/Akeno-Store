// Akeno Gaming Hub - a Wine prefix made by Akeno itself, without wineboot.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rules followed here are Wine's own, at the Wine commit of Prospero Win 0.3.0
// (490f6d5dcbb2a5047345b8af88d114bbcaad69a8): server/registry.c (text format, links,
// WoW64 redirection), dlls/setupapi/install.c (AddReg flags), dlls/setupapi/fakedll.c
// (placeholders, registration, winsxs manifests), dlls/atl/registrar.c (.rgs scripts) and
// programs/wineboot/wineboot.c (keys written in C). This is a reimplementation from that
// behaviour, not a copy of Wine's code.
#include "play/wine_prefix.hpp"

#include "core/fs.hpp"
#include "core/hash.hpp"
#include "core/util.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

namespace akeno::wine
{

namespace
{

constexpr const char *kUserSid = "S-1-5-21-0-0-0-1000"; // Wine's local user (server/token.c)
constexpr const char *kMachine = "Machine";

bool iequal(std::string_view a, std::string_view b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z')
            x = static_cast<char>(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z')
            y = static_cast<char>(y - 'A' + 'a');
        if (x != y)
            return false;
    }
    return true;
}

// Wine keeps subkeys and values sorted case-insensitively (memicmp_strW on UTF-16).
bool iless(const std::string &a, const std::string &b)
{
    const std::string la = lower(a), lb = lower(b);
    const std::size_t n = std::min(la.size(), lb.size());
    const int c = std::memcmp(la.data(), lb.data(), n);
    return c ? c < 0 : la.size() < lb.size();
}

std::vector<std::string> path_parts(const std::string &path)
{
    std::vector<std::string> out;
    for (const std::string &part : split(path, '\\'))
        if (!part.empty())
            out.push_back(part);
    return out;
}

std::u16string to_u16(const std::string &utf8)
{
    std::u16string out;
    std::size_t i = 0;
    while (i < utf8.size())
    {
        std::uint32_t cp = next_codepoint(utf8, i);
        if (cp >= 0x10000)
        {
            cp -= 0x10000;
            out += static_cast<char16_t>(0xD800 + (cp >> 10));
            out += static_cast<char16_t>(0xDC00 + (cp & 0x3FF));
        }
        else
            out += static_cast<char16_t>(cp);
    }
    return out;
}

void append_utf8(std::string &out, std::uint32_t cp)
{
    if (cp < 0x80)
        out += static_cast<char>(cp);
    else if (cp < 0x800)
    {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
    else if (cp < 0x10000)
    {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
    else
    {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

std::string from_u16(const std::u16string &text)
{
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        std::uint32_t cp = text[i];
        if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000)
            cp = 0x10000 + ((cp - 0xD800) << 10) + (text[++i] - 0xDC00);
        append_utf8(out, cp);
    }
    return out;
}

bool is_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

// server/unicode.c dump_strW: the escapes Wine writes.
std::string escape(const std::u16string &text, const char escapes_[2])
{
    static const char escapes[33] = ".......abtnvfr.............e....";
    std::string out;
    char buffer[16];
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const char16_t c = text[i];
        const bool next_exists = i + 1 < text.size();
        if (c > 127)
        {
            if (next_exists && text[i + 1] < 128 && is_hex(static_cast<char>(text[i + 1])))
                std::snprintf(buffer, sizeof(buffer), "\\x%04x", static_cast<unsigned>(c));
            else
                std::snprintf(buffer, sizeof(buffer), "\\x%x", static_cast<unsigned>(c));
            out += buffer;
            continue;
        }
        if (c < 32)
        {
            if (escapes[c] != '.')
                std::snprintf(buffer, sizeof(buffer), "\\%c", escapes[c]);
            else if (next_exists && text[i + 1] >= '0' && text[i + 1] <= '7')
                std::snprintf(buffer, sizeof(buffer), "\\%03o", static_cast<unsigned>(c));
            else
                std::snprintf(buffer, sizeof(buffer), "\\%o", static_cast<unsigned>(c));
            out += buffer;
            continue;
        }
        if (c == '\\' || c == escapes_[0] || c == escapes_[1])
            out += '\\';
        out += static_cast<char>(c);
    }
    return out;
}

// The reverse (server/registry.c parse_strW), up to an unescaped `end`.
std::u16string unescape(const std::string &text, std::size_t &pos, char end)
{
    std::u16string out;
    while (pos < text.size() && text[pos] != end)
    {
        char c = text[pos++];
        if (c != '\\' || pos >= text.size())
        {
            if (static_cast<unsigned char>(c) >= 0x80)
            {
                --pos;
                const std::uint32_t cp = next_codepoint(text, pos);
                out += to_u16(std::string(text, pos - 1, 0)); // keeps the API simple below
                std::string tmp;
                append_utf8(tmp, cp);
                out += to_u16(tmp);
                continue;
            }
            out += static_cast<char16_t>(c);
            continue;
        }
        c = text[pos++];
        switch (c)
        {
        case 'a': out += u'\a'; break;
        case 'b': out += u'\b'; break;
        case 'e': out += char16_t(27); break;
        case 'f': out += u'\f'; break;
        case 'n': out += u'\n'; break;
        case 'r': out += u'\r'; break;
        case 't': out += u'\t'; break;
        case 'v': out += u'\v'; break;
        case 'x':
        {
            unsigned value = 0, digits = 0;
            while (digits < 4 && pos < text.size() && is_hex(text[pos]))
            {
                const char h = text[pos++];
                value = value * 16 + static_cast<unsigned>(h <= '9' ? h - '0' : (h | 0x20) - 'a' + 10);
                ++digits;
            }
            out += static_cast<char16_t>(value);
            break;
        }
        default:
            if (c >= '0' && c <= '7')
            {
                unsigned value = static_cast<unsigned>(c - '0'), digits = 1;
                while (digits < 3 && pos < text.size() && text[pos] >= '0' && text[pos] <= '7')
                {
                    value = value * 8 + static_cast<unsigned>(text[pos++] - '0');
                    ++digits;
                }
                out += static_cast<char16_t>(value);
            }
            else
                out += static_cast<char16_t>(static_cast<unsigned char>(c));
        }
    }
    return out;
}

std::uint64_t filetime(std::uint32_t unix_seconds)
{
    return (static_cast<std::uint64_t>(unix_seconds) + 11644473600ull) * 10000000ull;
}

std::string hive_root_name(const std::string &hive)
{
    // ";; All keys relative to \\Machine" (dump_path with escaped separators)
    std::string out;
    for (const std::string &part : path_parts(hive))
        out += "\\\\" + part;
    return out;
}

} // namespace

// ---------------------------------------------------------------------------------------
// Registry

std::string utf16le(const std::string &utf8, bool terminate)
{
    std::u16string text = to_u16(utf8);
    if (terminate)
        text += u'\0';
    std::string out;
    out.reserve(text.size() * 2);
    for (char16_t c : text)
    {
        out += static_cast<char>(c & 0xFF);
        out += static_cast<char>(c >> 8);
    }
    return out;
}

std::string utf8_from_utf16le(const std::string &bytes)
{
    std::u16string text;
    for (std::size_t i = 0; i + 1 < bytes.size(); i += 2)
        text += static_cast<char16_t>(static_cast<unsigned char>(bytes[i]) |
                                      (static_cast<unsigned char>(bytes[i + 1]) << 8));
    while (!text.empty() && text.back() == 0)
        text.pop_back();
    return from_u16(text);
}

RegKey *RegKey::child(const std::string &child_name) const
{
    for (const auto &c : children)
        if (iequal(c->name, child_name))
            return c.get();
    return nullptr;
}

RegValue *RegKey::value(const std::string &value_name)
{
    for (RegValue &v : values)
        if (iequal(v.name, value_name))
            return &v;
    return nullptr;
}

std::string RegKey::path() const
{
    if (!parent)
        return {};
    const std::string up = parent->path();
    return up.empty() ? name : up + "\\" + name;
}

Registry::Registry()
{
    root_ = std::make_unique<RegKey>();
    open(kMachine, true);
    open(std::string("User\\") + kUserSid, true);
    open("User\\.Default", true);
}

RegKey *Registry::resolve_link(RegKey *key, int depth)
{
    const RegValue *target = key->value("SymbolicLinkValue");
    if (!target || depth > 16)
        return nullptr;
    std::string path = utf8_from_utf16le(target->data);
    if (target->type != REG_LINK_T)
        return nullptr;
    const std::string prefix = "\\Registry\\";
    if (path.size() <= prefix.size() || !iequal(path.substr(0, prefix.size()), prefix))
        return nullptr;
    path = path.substr(prefix.size());
    // The destination may be created when missing (server/registry.c open_key_prefix).
    RegKey *cur = root_.get();
    for (const std::string &part : path_parts(path))
    {
        RegKey *next = cur->child(part);
        if (!next)
        {
            auto made = std::make_unique<RegKey>();
            made->name = part;
            made->parent = cur;
            made->time = timestamp;
            next = made.get();
            auto at = std::lower_bound(cur->children.begin(), cur->children.end(), part,
                                       [](const std::unique_ptr<RegKey> &k, const std::string &n) { return iless(k->name, n); });
            cur->children.insert(at, std::move(made));
        }
        if (next->link)
            next = resolve_link(next, depth + 1);
        if (!next)
            return nullptr;
        cur = next;
    }
    return cur;
}

RegKey *Registry::open(const std::string &path, bool create, bool wow32, bool open_link)
{
    const std::vector<std::string> parts = path_parts(path);
    RegKey *cur = root_.get();
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const bool last = i + 1 == parts.size();
        RegKey *found = cur->child(parts[i]);
        if (!found && wow32 && cur->wowshare && cur->parent)
        {
            // Software\Classes\Wow6432Node: a miss is looked up (and made) in the 64-bit parent.
            RegKey *up = cur->parent;
            found = up->child(parts[i]);
            if (!found)
                cur = up;
        }
        if (!found)
        {
            if (!create)
                return nullptr;
            auto made = std::make_unique<RegKey>();
            made->name = parts[i];
            made->parent = cur;
            made->time = timestamp;
            found = made.get();
            auto at = std::lower_bound(cur->children.begin(), cur->children.end(), parts[i],
                                       [](const std::unique_ptr<RegKey> &k, const std::string &n) { return iless(k->name, n); });
            cur->children.insert(at, std::move(made));
        }
        if (found->link && !(last && open_link))
        {
            found = resolve_link(found, 0);
            if (!found)
                return nullptr;
        }
        if (!last && wow32 && !iequal(parts[i + 1], "Wow6432Node"))
            if (RegKey *node = found->child("Wow6432Node"))
            {
                RegKey *target = node->link ? resolve_link(node, 0) : node;
                if (target)
                    found = target;
            }
        cur = found;
    }
    return cur;
}

void Registry::set(RegKey *key, const std::string &name, std::uint32_t type, std::string data)
{
    if (!key)
        return;
    if (RegValue *existing = key->value(name))
    {
        existing->type = type;
        existing->data = std::move(data);
        existing->raw.clear();
        return;
    }
    RegValue value;
    value.name = name;
    value.type = type;
    value.data = std::move(data);
    auto at = std::lower_bound(key->values.begin(), key->values.end(), name,
                               [](const RegValue &v, const std::string &n) { return iless(v.name, n); });
    key->values.insert(at, std::move(value));
}

void Registry::set_string(RegKey *key, const std::string &name, const std::string &utf8, std::uint32_t type)
{
    set(key, name, type, utf16le(utf8, type != REG_LINK_T));
}

void Registry::set_dword(RegKey *key, const std::string &name, std::uint32_t value)
{
    std::string data(4, '\0');
    for (int i = 0; i < 4; ++i)
        data[static_cast<std::size_t>(i)] = static_cast<char>((value >> (8 * i)) & 0xFF);
    set(key, name, REG_DWORD_T, std::move(data));
}

void Registry::make_link(const std::string &path, const std::string &target)
{
    RegKey *key = open(path, true, false, true);
    if (!key)
        return;
    key->link = true;
    set_string(key, "SymbolicLinkValue", target, REG_LINK_T);
}

namespace
{

void dump_value(const RegValue &v, std::string &out)
{
    std::size_t count;
    const std::size_t start = out.size();
    if (!v.name.empty())
        out += '"' + escape(to_u16(v.name), "\"\"") + "\"=";
    else
        out += "@=";
    count = out.size() - start;
    if (!v.raw.empty())
    {
        out += v.raw;
        out += '\n';
        return;
    }
    const bool string_type = v.type == REG_SZ_T || v.type == REG_EXPAND_SZ_T || v.type == REG_MULTI_SZ_T;
    if (string_type && v.data.size() >= 2 && v.data.size() % 2 == 0 && v.data[v.data.size() - 1] == 0 &&
        v.data[v.data.size() - 2] == 0)
    {
        std::u16string text;
        for (std::size_t i = 0; i + 2 < v.data.size(); i += 2)
            text += static_cast<char16_t>(static_cast<unsigned char>(v.data[i]) |
                                          (static_cast<unsigned char>(v.data[i + 1]) << 8));
        if (v.type != REG_SZ_T)
        {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "str(%x):", v.type);
            out += buf;
        }
        out += '"' + escape(text, "\"\"") + "\"\n";
        return;
    }
    if (v.type == REG_DWORD_T && v.data.size() == 4)
    {
        std::uint32_t dw = 0;
        for (int i = 3; i >= 0; --i)
            dw = (dw << 8) | static_cast<unsigned char>(v.data[static_cast<std::size_t>(i)]);
        char buf[24];
        std::snprintf(buf, sizeof(buf), "dword:%08x\n", dw);
        out += buf;
        return;
    }
    char buf[16];
    if (v.type == REG_BINARY_T)
        std::snprintf(buf, sizeof(buf), "hex:");
    else
        std::snprintf(buf, sizeof(buf), "hex(%x):", v.type);
    out += buf;
    count += std::strlen(buf);
    for (std::size_t i = 0; i < v.data.size(); ++i)
    {
        std::snprintf(buf, sizeof(buf), "%02x", static_cast<unsigned char>(v.data[i]));
        out += buf;
        count += 2;
        if (i + 1 < v.data.size())
        {
            out += ',';
            if (++count > 76)
            {
                out += "\\\n  ";
                count = 2;
            }
        }
    }
    out += '\n';
}

void dump_path(const RegKey *key, const RegKey *base, std::string &out)
{
    if (key->parent && key->parent != base)
    {
        dump_path(key->parent, base, out);
        out += "\\\\";
    }
    out += escape(to_u16(key->name), "[]");
}

void save_subkeys(const RegKey *key, const RegKey *base, std::string &out)
{
    if (!key->values.empty() || key->children.empty() || key->link || !key->options.empty())
    {
        out += "\n[";
        if (key != base)
            dump_path(key, base, out);
        char buf[64];
        const std::uint64_t ft = filetime(key->time);
        std::snprintf(buf, sizeof(buf), "] %u\n#time=%x%08x\n", key->time, static_cast<unsigned>(ft >> 32),
                      static_cast<unsigned>(ft & 0xFFFFFFFFu));
        out += buf;
        for (const std::string &option : key->options)
            out += option + "\n";
        if (key->link)
            out += "#link\n";
        for (const RegValue &v : key->values)
            dump_value(v, out);
    }
    for (const auto &child : key->children)
        save_subkeys(child.get(), base, out);
}

std::size_t count_keys(const RegKey *key)
{
    std::size_t n = 1;
    for (const auto &c : key->children)
        n += count_keys(c.get());
    return n;
}

} // namespace

std::string Registry::save(const std::string &hive) const
{
    RegKey *base = const_cast<Registry *>(this)->open(hive, true);
    std::string out = "WINE REGISTRY Version 2\n;; All keys relative to " + hive_root_name(hive) + "\n\n#arch=win64\n";
    save_subkeys(base, base, out);
    return out;
}

bool Registry::load(const std::string &hive, const std::string &text)
{
    RegKey *base = open(hive, true);
    RegKey *key = nullptr;
    std::size_t pos = 0;
    bool header = false;
    while (pos < text.size())
    {
        std::size_t end = text.find('\n', pos);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        // continuation lines of hex data
        while (!line.empty() && line.back() == '\\' && pos < text.size())
        {
            std::size_t next = text.find('\n', pos);
            if (next == std::string::npos)
                next = text.size();
            line += '\n' + text.substr(pos, next - pos);
            pos = next + 1;
        }
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (!header)
        {
            if (!starts_with(line, "WINE REGISTRY Version 2"))
                return false;
            header = true;
            continue;
        }
        if (line.empty() || line[0] == ';')
            continue;
        if (line[0] == '[')
        {
            std::size_t at = 1;
            const std::u16string name = unescape(line, at, ']');
            if (at >= line.size())
                return false;
            const std::string path = from_u16(name);
            key = path.empty() ? base : open(hive + "\\" + path, true, false, true);
            if (!key)
                return false;
            key->time = static_cast<std::uint32_t>(std::strtoul(line.c_str() + at + 1, nullptr, 10));
            continue;
        }
        if (line[0] == '#')
        {
            if (!key)
                continue; // #arch=...
            if (starts_with(line, "#link"))
                key->link = true;
            else if (!starts_with(line, "#time="))
                key->options.push_back(line);
            continue;
        }
        if (!key)
            continue;
        std::string name;
        std::size_t at = 0;
        if (line[0] == '@')
            at = 1;
        else if (line[0] == '"')
        {
            at = 1;
            name = from_u16(unescape(line, at, '"'));
            if (at >= line.size())
                return false;
            ++at;
        }
        else
            continue;
        if (at >= line.size() || line[at] != '=')
            return false;
        RegValue value;
        value.name = name;
        value.raw = line.substr(at + 1);
        // Decode the simple forms, so links and strings keep working for lookups.
        const std::string &rhs = value.raw;
        if (!rhs.empty() && rhs[0] == '"')
        {
            std::size_t p = 1;
            value.type = REG_SZ_T;
            value.data = utf16le(from_u16(unescape(rhs, p, '"')));
        }
        else if (starts_with(rhs, "dword:"))
        {
            value.type = REG_DWORD_T;
            const std::uint32_t dw = static_cast<std::uint32_t>(std::strtoul(rhs.c_str() + 6, nullptr, 16));
            value.data.assign(4, '\0');
            for (int i = 0; i < 4; ++i)
                value.data[static_cast<std::size_t>(i)] = static_cast<char>((dw >> (8 * i)) & 0xFF);
        }
        else if (starts_with(rhs, "hex"))
        {
            std::size_t p = 3;
            value.type = REG_BINARY_T;
            if (p < rhs.size() && rhs[p] == '(')
            {
                value.type = static_cast<std::uint32_t>(std::strtoul(rhs.c_str() + p + 1, nullptr, 16));
                p = rhs.find(')', p);
                p = p == std::string::npos ? rhs.size() : p + 1;
            }
            if (p < rhs.size() && rhs[p] == ':')
                ++p;
            unsigned digits = 0, byte = 0;
            for (; p < rhs.size(); ++p)
                if (is_hex(rhs[p]))
                {
                    byte = byte * 16 + static_cast<unsigned>(rhs[p] <= '9' ? rhs[p] - '0' : (rhs[p] | 0x20) - 'a' + 10);
                    if (++digits == 2)
                    {
                        value.data += static_cast<char>(byte);
                        digits = byte = 0;
                    }
                }
        }
        else if (starts_with(rhs, "str("))
        {
            value.type = static_cast<std::uint32_t>(std::strtoul(rhs.c_str() + 4, nullptr, 16));
            std::size_t p = rhs.find(":\"");
            if (p != std::string::npos)
            {
                p += 2;
                value.data = utf16le(from_u16(unescape(rhs, p, '"')));
            }
        }
        if (RegValue *existing = key->value(name))
            *existing = std::move(value);
        else
        {
            auto pos_v = std::lower_bound(key->values.begin(), key->values.end(), name,
                                          [](const RegValue &v, const std::string &n) { return iless(v.name, n); });
            key->values.insert(pos_v, std::move(value));
        }
    }
    return header;
}

// ---------------------------------------------------------------------------------------
// INF files

bool Inf::parse(const std::string &text, std::string &error)
{
    sections_.clear();
    strings_.clear();
    std::vector<InfLine> *current = nullptr;
    std::string logical;
    std::size_t pos = 0, line_number = 0;
    std::string body = text;
    if (starts_with(body, "\xEF\xBB\xBF"))
        body = body.substr(3);
    while (pos <= body.size())
    {
        std::size_t end = body.find('\n', pos);
        if (end == std::string::npos)
            end = body.size();
        std::string line = body.substr(pos, end - pos);
        pos = end + 1;
        ++line_number;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        // Strip the comment (outside quotes) and look for a continuation backslash.
        bool quoted = false;
        std::size_t cut = line.size();
        for (std::size_t i = 0; i < line.size(); ++i)
        {
            if (line[i] == '"')
                quoted = !quoted;
            else if (line[i] == ';' && !quoted)
            {
                cut = i;
                break;
            }
        }
        line = line.substr(0, cut);
        std::string stripped = trim(line);
        if (!stripped.empty() && stripped.back() == '\\' && !quoted)
        {
            logical += stripped.substr(0, stripped.size() - 1);
            if (pos <= body.size())
                continue;
        }
        else
            logical += line;
        std::string whole = trim(logical);
        logical.clear();
        if (whole.empty())
        {
            if (pos > body.size())
                break;
            continue;
        }
        if (whole[0] == '[')
        {
            const std::size_t close = whole.find(']');
            if (close == std::string::npos)
            {
                error = "wine.inf: Abschnitt ohne ']' in Zeile " + std::to_string(line_number);
                return false;
            }
            current = &sections_[lower(trim(whole.substr(1, close - 1)))];
            continue;
        }
        if (!current)
            continue;
        // key = fields: the key exists when '=' comes before any ',' (outside quotes).
        InfLine out;
        std::string field;
        bool in_quotes = false, have_key = false, any_quote = false;
        auto finish_field = [&](bool last) {
            std::string value = any_quote ? field : trim(field);
            if (any_quote)
            {
                // trim the unquoted whitespace around quoted text only
                value = field;
                const std::size_t a = value.find_first_not_of(" \t");
                const std::size_t b = value.find_last_not_of(" \t");
                value = a == std::string::npos ? std::string() : value.substr(a, b - a + 1);
            }
            out.fields.push_back(value);
            field.clear();
            any_quote = false;
            (void)last;
        };
        std::string raw_field; // unquoted-aware accumulation
        for (std::size_t i = 0; i < whole.size(); ++i)
        {
            const char c = whole[i];
            if (c == '"')
            {
                if (in_quotes && i + 1 < whole.size() && whole[i + 1] == '"')
                {
                    field += '"';
                    ++i;
                    continue;
                }
                in_quotes = !in_quotes;
                any_quote = true;
                continue;
            }
            if (!in_quotes && c == '=' && !have_key && out.fields.empty())
            {
                out.key = trim(field);
                field.clear();
                any_quote = false;
                have_key = true;
                continue;
            }
            if (!in_quotes && c == ',')
            {
                finish_field(false);
                continue;
            }
            field += c;
        }
        finish_field(true);
        if (current == &sections_["strings"] && !out.key.empty())
            strings_[lower(out.key)] = out.fields.empty() ? std::string() : out.fields[0];
        current->push_back(std::move(out));
    }
    return true;
}

bool Inf::has_section(const std::string &name) const { return sections_.count(lower(name)) != 0; }

const std::vector<InfLine> *Inf::section(const std::string &name) const
{
    const auto it = sections_.find(lower(name));
    return it == sections_.end() ? nullptr : &it->second;
}

std::string Inf::substitute(const std::string &field, const std::function<std::string(int)> &dirid) const
{
    std::string out;
    for (std::size_t i = 0; i < field.size(); ++i)
    {
        if (field[i] != '%')
        {
            out += field[i];
            continue;
        }
        const std::size_t close = field.find('%', i + 1);
        if (close == std::string::npos)
        {
            out += field.substr(i);
            break;
        }
        const std::string name = field.substr(i + 1, close - i - 1);
        if (name.empty())
            out += '%';
        else if (std::all_of(name.begin(), name.end(), [](char c) { return c >= '0' && c <= '9'; }))
            out += dirid(std::atoi(name.c_str()));
        else if (const auto it = strings_.find(lower(name)); it != strings_.end())
            out += it->second;
        else
            out += field.substr(i, close - i + 1); // unknown: kept, as setupapi does
        i = close;
    }
    return out;
}

// ---------------------------------------------------------------------------------------
// PE images

namespace
{

std::uint32_t u16_at(const std::string &d, std::size_t o)
{
    return o + 2 <= d.size() ? static_cast<std::uint32_t>(static_cast<unsigned char>(d[o]) |
                                                          (static_cast<unsigned char>(d[o + 1]) << 8))
                             : 0;
}
std::uint32_t u32_at(const std::string &d, std::size_t o) { return u16_at(d, o) | (u16_at(d, o + 2) << 16); }

struct Section
{
    std::uint32_t rva, size, raw, raw_size;
};

} // namespace

PeInfo read_pe(const std::string &d)
{
    PeInfo info;
    if (d.size() < 0x40 || d[0] != 'M' || d[1] != 'Z')
        return info;
    const std::uint32_t pe = u32_at(d, 0x3C);
    if (pe > d.size() || d.size() - pe < 24 + 2 || d.compare(pe, 4, std::string("PE\0\0", 4)) != 0)
        return info;
    info.machine = static_cast<std::uint16_t>(u16_at(d, pe + 4));
    const std::uint32_t sections = u16_at(d, pe + 6), opt_size = u16_at(d, pe + 20);
    const std::size_t opt = pe + 24;
    const std::uint32_t magic = u16_at(d, opt);
    if (magic != 0x10b && magic != 0x20b)
        return info;
    info.pe64 = magic == 0x20b;
    info.valid = true;
    const std::size_t dirs = opt + (info.pe64 ? 112 : 96);
    const std::uint32_t dir_count = u32_at(d, dirs - 4);
    if (dir_count < 3 || dirs + 3 * 8 > opt + opt_size)
        return info;
    const std::uint32_t res_rva = u32_at(d, dirs + 16), res_size = u32_at(d, dirs + 20);
    if (!res_rva || !res_size || sections > 96)
        return info;
    std::vector<Section> table;
    const std::size_t sec = opt + opt_size;
    for (std::uint32_t i = 0; i < sections; ++i)
    {
        const std::size_t s = sec + i * 40;
        if (s + 40 > d.size())
            return info;
        table.push_back({u32_at(d, s + 12), u32_at(d, s + 8), u32_at(d, s + 20), u32_at(d, s + 16)});
    }
    auto offset_of = [&](std::uint32_t rva, std::uint32_t length) -> std::size_t {
        for (const Section &s : table)
        {
            const std::uint32_t span = std::max(s.size, s.raw_size);
            if (rva >= s.rva && rva - s.rva < span && rva - s.rva < s.raw_size && length <= s.raw_size - (rva - s.rva))
                return static_cast<std::size_t>(s.raw) + (rva - s.rva);
        }
        return std::string::npos;
    };
    const std::size_t base = offset_of(res_rva, 16);
    if (base == std::string::npos || base + 16 > d.size())
        return info;
    auto dir_name = [&](std::uint32_t entry_name) -> std::string {
        if (!(entry_name & 0x80000000u))
            return "#" + std::to_string(entry_name);
        const std::size_t at = base + (entry_name & 0x7FFFFFFFu);
        const std::uint32_t length = u16_at(d, at);
        if (at + 2 + length * 2 > d.size())
            return {};
        std::u16string name;
        for (std::uint32_t i = 0; i < length; ++i)
            name += static_cast<char16_t>(u16_at(d, at + 2 + i * 2));
        return from_u16(name);
    };
    auto entries = [&](std::size_t dir, std::vector<std::pair<std::uint32_t, std::uint32_t>> &out) {
        out.clear();
        if (dir + 16 > d.size())
            return;
        const std::uint32_t count = u16_at(d, dir + 12) + u16_at(d, dir + 14);
        for (std::uint32_t i = 0; i < count && i < 4096; ++i)
        {
            const std::size_t e = dir + 16 + i * 8;
            if (e + 8 > d.size())
                return;
            out.emplace_back(u32_at(d, e), u32_at(d, e + 4));
        }
    };
    std::vector<std::pair<std::uint32_t, std::uint32_t>> types, names, langs;
    entries(base, types);
    for (const auto &[type_name, type_off] : types)
    {
        const std::string type = dir_name(type_name);
        if (type != "WINE_REGISTRY" && type != "#24")
            continue;
        if (!(type_off & 0x80000000u))
            continue;
        entries(base + (type_off & 0x7FFFFFFFu), names);
        for (const auto &[res_name, name_off] : names)
        {
            const std::string name = dir_name(res_name);
            if (type == "#24" && !starts_with(name, "WINE_MANIFEST"))
                continue;
            if (!(name_off & 0x80000000u))
                continue;
            entries(base + (name_off & 0x7FFFFFFFu), langs);
            if (langs.empty() || (langs[0].second & 0x80000000u))
                continue;
            const std::size_t data_entry = base + langs[0].second;
            const std::uint32_t rva = u32_at(d, data_entry), size = u32_at(d, data_entry + 4);
            const std::size_t at = offset_of(rva, size);
            if (at == std::string::npos || at + size > d.size() || size > 4u * 1024 * 1024)
                continue;
            info.resources.push_back({type, name, d.substr(at, size)});
        }
    }
    return info;
}

std::string placeholder_dll(const std::string &file_name, bool pe64)
{
    // setupapi/fakedll.c build_fake_dll: DOS header + signature, NT headers, .text with a
    // stub returning 0 (DLL) or 1 (EXE), an empty .reloc.
    static const char signature[] = "Wine placeholder DLL"; // with its NUL: 21 bytes
    const std::uint32_t lfanew = (0x40 + sizeof(signature) + 15) & ~15u;
    const std::uint32_t opt_size = pe64 ? 240 : 224;
    const std::uint32_t headers = lfanew + 24 + opt_size;
    const std::uint32_t file_align = 512, sect_align = 4096;
    auto align = [](std::uint32_t v, std::uint32_t a) { return (v + a - 1) & ~(a - 1); };
    const bool dll = !ends_with(lower(file_name), ".exe");
    const std::string code = dll ? std::string("\x31\xc0\xc2\x0c\x00", 5) : std::string("\xb8\x01\x00\x00\x00\xc2\x04\x00", 8);
    const std::uint32_t text_raw = align(headers + 2 * 40, file_align), text_rva = align(headers + 2 * 40, sect_align);
    const std::uint32_t reloc_raw = text_raw + align(static_cast<std::uint32_t>(code.size()), file_align);
    const std::uint32_t reloc_rva = text_rva + align(static_cast<std::uint32_t>(code.size()), sect_align);
    const std::uint32_t reloc_size = 8;
    std::string out(reloc_raw + align(reloc_size, file_align), '\0');
    auto put16 = [&](std::size_t o, std::uint32_t v) {
        out[o] = static_cast<char>(v & 0xFF);
        out[o + 1] = static_cast<char>((v >> 8) & 0xFF);
    };
    auto put32 = [&](std::size_t o, std::uint32_t v) {
        put16(o, v & 0xFFFF);
        put16(o + 2, v >> 16);
    };
    // the header in fakedll.c is built with the section table in place, so its "real"
    // header size counts the two sections
    put16(0, 0x5A4D);
    put16(2, 0x40);           // e_cblp = sizeof(dos)
    put16(4, 1);              // e_cp
    put16(8, lfanew / 16);    // e_cparhdr
    put16(12, 0xFFFF);        // e_maxalloc
    put16(16, 0xB8);          // e_sp
    put16(24, lfanew);        // e_lfarlc
    put32(0x3C, lfanew);      // e_lfanew
    std::memcpy(&out[0x40], signature, sizeof(signature));
    const std::size_t nt = lfanew;
    put32(nt, 0x00004550);
    put16(nt + 4, pe64 ? 0x8664 : 0x14C);
    put16(nt + 6, 2);
    put16(nt + 20, opt_size);
    put16(nt + 22, dll ? 0x2000 : 0);
    const std::size_t o = nt + 24;
    put16(o, pe64 ? 0x20B : 0x10B);
    out[o + 2] = 1; // linker 1.0
    put32(o + 4, static_cast<std::uint32_t>(code.size())); // SizeOfCode
    put32(o + 16, text_rva);                               // AddressOfEntryPoint
    put32(o + 20, text_rva);                               // BaseOfCode
    std::size_t field = o + (pe64 ? 24 : 28);
    if (pe64)
    {
        put32(field, 0x10000000); // ImageBase (64-bit)
        put32(field + 4, 0);
    }
    else
        put32(field, 0x10000000);
    put32(o + 32, sect_align);
    put32(o + 36, file_align);
    put16(o + 40, 1); // OS 1.0
    put16(o + 44, 1); // image 1.0
    put16(o + 48, 4); // subsystem 4.0
    put32(o + 56, reloc_rva + align(reloc_size, sect_align)); // SizeOfImage
    put32(o + 60, align(headers + 2 * 40, file_align));       // SizeOfHeaders
    put16(o + 68, 2);                                         // IMAGE_SUBSYSTEM_WINDOWS_GUI
    const std::size_t counts = o + (pe64 ? 108 : 92);
    put32(counts, 16); // NumberOfRvaAndSizes
    const std::size_t dirs = counts + 4;
    put32(dirs + 5 * 8, reloc_rva); // IMAGE_DIRECTORY_ENTRY_BASERELOC
    put32(dirs + 5 * 8 + 4, reloc_size);
    const std::size_t sect = o + opt_size;
    std::memcpy(&out[sect], ".text", 5);
    put32(sect + 8, align(static_cast<std::uint32_t>(code.size()), sect_align));
    put32(sect + 12, text_rva);
    put32(sect + 16, static_cast<std::uint32_t>(code.size()));
    put32(sect + 20, text_raw);
    put32(sect + 36, 0x60000020); // code | execute | read
    std::memcpy(&out[sect + 40], ".reloc", 6);
    put32(sect + 48, align(reloc_size, sect_align));
    put32(sect + 52, reloc_rva);
    put32(sect + 56, reloc_size);
    put32(sect + 60, reloc_raw);
    put32(sect + 76, 0x42000040); // initialized data | discardable | read
    std::memcpy(&out[text_raw], code.data(), code.size());
    return out;
}

// ---------------------------------------------------------------------------------------
// ATL registrar scripts

namespace
{

struct RgsReader
{
    const std::string &s;
    std::size_t pos = 0;
    bool failed = false;

    static bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f'; }

    // registrar.c get_word: '}' or '=' alone, a quoted word ('' is a quote), or text up to
    // whitespace.
    std::string word()
    {
        while (pos < s.size() && space(s[pos]))
            ++pos;
        std::string out;
        if (pos >= s.size())
            return out;
        if (s[pos] == '}' || s[pos] == '=')
            out = s[pos++];
        else if (s[pos] == '\'')
        {
            ++pos;
            for (;;)
            {
                const std::size_t q = s.find('\'', pos);
                if (q == std::string::npos)
                {
                    failed = true;
                    pos = s.size();
                    return out;
                }
                out += s.substr(pos, q - pos);
                pos = q + 1;
                if (pos < s.size() && s[pos] == '\'')
                {
                    out += '\'';
                    ++pos;
                    continue;
                }
                break;
            }
        }
        else
        {
            const std::size_t start = pos;
            while (pos < s.size() && !space(s[pos]))
                ++pos;
            out = s.substr(start, pos - start);
        }
        while (pos < s.size() && space(s[pos]))
            ++pos;
        return out;
    }
    char peek() const { return pos < s.size() ? s[pos] : '\0'; }
    char peek2() const { return pos + 1 < s.size() ? s[pos + 1] : '\0'; }
};

bool rgs_key(Registry &reg, RgsReader &in, RegKey *parent, bool wow32, std::string &error)
{
    std::string w = in.word();
    while (!in.failed && !(w == "}"))
    {
        if (w.empty())
        {
            error = "unerwartetes Ende";
            return false;
        }
        enum { NORMAL, NO_REMOVE, IS_VAL, FORCE_REMOVE, DO_DELETE } type = NORMAL;
        if (iequal(w, "NoRemove"))
            type = NO_REMOVE;
        else if (iequal(w, "ForceRemove"))
            type = FORCE_REMOVE;
        else if (iequal(w, "val"))
            type = IS_VAL;
        else if (iequal(w, "Delete"))
            type = DO_DELETE;
        if (type != NORMAL)
            w = in.word();
        RegKey *key = nullptr;
        std::string value_name;
        if (type == IS_VAL)
        {
            key = parent;
            value_name = w;
        }
        else if (type == DO_DELETE)
        {
            // nothing exists yet that a fresh prefix would delete
        }
        else
        {
            key = reg.open(parent->path() + "\\" + w, true, wow32);
            if (!key)
            {
                error = "Schlüssel " + w + " nicht anlegbar";
                return false;
            }
        }
        if (type != DO_DELETE && in.peek() == '=')
        {
            in.word(); // '='
            const std::string kind = in.word();
            if (kind.size() != 1)
            {
                error = "falscher Werttyp " + kind;
                return false;
            }
            const std::string data = in.word();
            switch (kind[0])
            {
            case 's':
                reg.set_string(key, value_name, data);
                break;
            case 'd':
                reg.set_dword(key, value_name, static_cast<std::uint32_t>(std::strtoul(data.c_str(), nullptr, 10)));
                break;
            case 'b':
            {
                std::string bytes;
                for (std::size_t i = 0; i + 1 < data.size() + 1 && i < data.size(); i += 2)
                {
                    if (!is_hex(data[i]) || i + 1 >= data.size() || !is_hex(data[i + 1]))
                    {
                        error = "falsche Binärdaten";
                        return false;
                    }
                    bytes += static_cast<char>(std::strtoul(data.substr(i, 2).c_str(), nullptr, 16));
                }
                reg.set(key, value_name, REG_BINARY_T, bytes);
                break;
            }
            default:
                error = "falscher Werttyp " + kind;
                return false;
            }
        }
        else if (type == IS_VAL)
        {
            error = "Wert ohne Daten";
            return false;
        }
        if (type != IS_VAL && type != DO_DELETE && in.peek() == '{' && RgsReader::space(in.peek2()))
        {
            in.word(); // '{'
            if (!rgs_key(reg, in, key, wow32, error))
                return false;
        }
        w = in.word();
    }
    if (in.failed)
    {
        error = "unvollständige Zeichenkette";
        return false;
    }
    return true;
}

} // namespace

bool run_rgs(Registry &reg, const std::string &script, const std::map<std::string, std::string> &replacements,
             bool wow32, std::string &error)
{
    // do_preprocess: %NAME% from the replacements, %% is '%'.
    std::string text;
    for (std::size_t i = 0; i < script.size(); ++i)
    {
        if (script[i] != '%')
        {
            text += script[i];
            continue;
        }
        const std::size_t close = script.find('%', i + 1);
        if (close == std::string::npos)
        {
            error = "offenes %";
            return false;
        }
        const std::string name = script.substr(i + 1, close - i - 1);
        if (name.empty())
            text += '%';
        else
        {
            bool found = false;
            for (const auto &[key, item] : replacements)
                if (iequal(key, name))
                {
                    text += item;
                    found = true;
                    break;
                }
            if (!found)
            {
                error = "unbekannte Ersetzung %" + name + "%";
                return false;
            }
        }
        i = close;
    }
    static const std::pair<const char *, const char *> roots[] = {
        {"HKEY_CLASSES_ROOT", "Machine\\Software\\Classes"}, {"HKCR", "Machine\\Software\\Classes"},
        {"HKEY_CURRENT_USER", "User\\S-1-5-21-0-0-0-1000"},   {"HKCU", "User\\S-1-5-21-0-0-0-1000"},
        {"HKEY_LOCAL_MACHINE", "Machine"},                     {"HKLM", "Machine"},
        {"HKEY_USERS", "User"},                                {"HKU", "User"},
        {"HKEY_CURRENT_CONFIG", "Machine\\System\\CurrentControlSet\\Hardware Profiles\\Current"},
        {"HKCC", "Machine\\System\\CurrentControlSet\\Hardware Profiles\\Current"},
    };
    RgsReader in{text};
    std::string w = in.word();
    while (!w.empty())
    {
        const char *root = nullptr;
        for (const auto &[name, path] : roots)
            if (iequal(w, name))
                root = path;
        if (!root)
        {
            error = "unbekannter Wurzelschlüssel " + w;
            return false;
        }
        if (in.word() != "{")
        {
            error = "'{' erwartet";
            return false;
        }
        RegKey *base = reg.open(root, true, wow32);
        if (!base || !rgs_key(reg, in, base, wow32, error))
            return false;
        w = in.word();
    }
    return !in.failed;
}

// ---------------------------------------------------------------------------------------
// The prefix

namespace
{

struct Context
{
    Registry &reg;
    const Inf &inf;
    const PrefixOptions &opt;
    PrefixReport &report;
    bool wow32 = false;
    std::set<std::string> done;

    std::string dirid(int id) const
    {
        const std::string sys = wow32 ? "C:\\windows\\syswow64" : "C:\\windows\\system32";
        const std::string pf = wow32 ? "C:\\Program Files (x86)" : "C:\\Program Files";
        switch (id)
        {
        case 10: case 25: return "C:\\windows";
        case 11: return sys;
        case 12: return sys + "\\drivers";
        case 17: return "C:\\windows\\inf";
        case 18: return "C:\\windows\\help";
        case 20: return "C:\\windows\\Fonts";
        case 23: return sys + "\\spool\\drivers\\color";
        case 24: case 30: case 54: return "C:\\";
        case 50: return "C:\\windows\\system";
        case 51: return sys + "\\spool";
        case 52: return sys + "\\spool\\drivers";
        case 53: return "C:\\users\\" + opt.user;
        case 55: return sys + "\\spool\\prtprocs\\" + (wow32 ? "w32x86" : "x64");
        case 16422: return pf;
        case 16426: return "C:\\Program Files (x86)";
        case 16427: return pf + "\\Common Files";
        case 16428: return "C:\\Program Files (x86)\\Common Files";
        default: return {};
        }
    }

    std::string field(const InfLine &line, std::size_t index) const
    {
        if (index >= line.fields.size())
            return {};
        return inf.substitute(line.fields[index], [this](int id) { return dirid(id); });
    }

    void note(const std::string &text)
    {
        ++report.registry_errors;
        if (report.notes.size() < 12)
            report.notes.push_back(text);
    }

    // AddReg lines (setupapi install.c registry_callback + do_reg_operation).
    void add_reg(const std::string &section, const std::string &hkr = {})
    {
        const auto *lines = inf.section(section);
        if (!lines)
        {
            note("AddReg-Abschnitt fehlt: " + section);
            return;
        }
        for (const InfLine &line : *lines)
        {
            if (!line.key.empty() || line.fields.empty())
                continue;
            const std::string root = lower(field(line, 0));
            std::string base;
            if (root == "hkcr")
                base = "Machine\\Software\\Classes";
            else if (root == "hkcu")
                base = std::string("User\\") + kUserSid;
            else if (root == "hklm")
                base = kMachine;
            else if (root == "hku")
                base = "User";
            else if (root == "hkr" && !hkr.empty())
                base = hkr;
            else
            {
                note("Wurzel " + root + " in " + section);
                continue;
            }
            const std::string subkey = field(line, 1);
            const std::string name = field(line, 2);
            const std::string flag_text = trim(field(line, 3));
            const std::uint32_t flags = flag_text.empty() ? 0 : static_cast<std::uint32_t>(std::strtoul(flag_text.c_str(), nullptr, 0));
            bool view32 = wow32;
            if (flags & 0x1000)
                view32 = false; // FLG_ADDREG_64BITKEY
            if (flags & 0x4000)
                view32 = true;  // FLG_ADDREG_32BITKEY
            if (flags & 0x8004)
                continue;       // DelReg / DELVAL: nothing to delete in a new prefix
            std::uint32_t type;
            switch (flags & 0xFFFF0001u)
            {
            case 0x00000000: type = REG_SZ_T; break;
            case 0x00010000: type = REG_MULTI_SZ_T; break;
            case 0x00020000: type = REG_EXPAND_SZ_T; break;
            case 0x00000001: type = REG_BINARY_T; break;
            case 0x00010001: type = REG_DWORD_T; break;
            case 0x00020001: type = REG_NONE_T; break;
            default: type = flags >> 16; break;
            }
            RegKey *key = reg.open(base + (subkey.empty() ? "" : "\\" + subkey), true, view32, type == REG_LINK_T);
            if (!key)
            {
                note("Schlüssel nicht anlegbar: " + subkey);
                continue;
            }
            if (type == REG_LINK_T)
                key->link = true;
            if (flags & 0x2010)
                continue; // FLG_ADDREG_KEYONLY(_COMMON)
            const bool exists = key->value(name) != nullptr;
            if ((flags & 0x2) && exists)
                continue; // NOCLOBBER
            if ((flags & 0x20) && !exists)
                continue; // OVERWRITEONLY
            const std::size_t count = line.fields.size();
            if (!(flags & 1) || (type == REG_DWORD_T && count == 5))
            {
                if (type == REG_MULTI_SZ_T)
                {
                    std::vector<std::string> items;
                    for (std::size_t i = 4; i < count; ++i)
                        items.push_back(field(line, i));
                    if (flags & 0x8)
                    {
                        // FLG_ADDREG_APPEND: add the strings not present yet
                        std::vector<std::string> present;
                        if (RegValue *old = key->value(name))
                        {
                            std::string text = utf8_from_utf16le(old->data);
                            (void)text;
                            std::u16string all;
                            for (std::size_t i = 0; i + 1 < old->data.size(); i += 2)
                                all += static_cast<char16_t>(static_cast<unsigned char>(old->data[i]) |
                                                             (static_cast<unsigned char>(old->data[i + 1]) << 8));
                            std::u16string current;
                            for (char16_t c : all)
                            {
                                if (c)
                                    current += c;
                                else if (!current.empty())
                                {
                                    present.push_back(from_u16(current));
                                    current.clear();
                                }
                            }
                        }
                        for (const std::string &item : items)
                            if (std::none_of(present.begin(), present.end(), [&](const std::string &p) { return iequal(p, item); }))
                                present.push_back(item);
                        items = present;
                    }
                    std::string data;
                    for (const std::string &item : items)
                        data += utf16le(item);
                    data += std::string(2, '\0');
                    if (items.empty())
                        data = std::string(2, '\0');
                    reg.set(key, name, type, data);
                }
                else if (type == REG_DWORD_T)
                    reg.set_dword(key, name,
                                  count > 4 ? static_cast<std::uint32_t>(std::strtoul(field(line, 4).c_str(), nullptr, 0)) : 0);
                else if (count > 4)
                    reg.set_string(key, name, field(line, 4), type);
                else
                    reg.set(key, name, type, std::string(2, '\0'));
            }
            else
            {
                std::string data;
                for (std::size_t i = 4; i < count; ++i)
                {
                    const std::string byte = trim(field(line, i));
                    if (!byte.empty())
                        data += static_cast<char>(std::strtoul(byte.c_str(), nullptr, 16));
                }
                reg.set(key, name, type, data);
            }
        }
    }

    // AddService (setupapi install.c add_service): the service's key under Services.
    void add_services(const std::string &section)
    {
        const auto *lines = inf.section(section);
        if (!lines)
            return;
        for (const InfLine &line : *lines)
        {
            if (!iequal(line.key, "AddService") || line.fields.size() < 3)
                continue;
            const std::string name = field(line, 0), install = field(line, 2);
            const auto *body = inf.section(install);
            if (name.empty() || !body)
            {
                note("Dienst ohne Abschnitt: " + name);
                continue;
            }
            const std::string path = std::string(kMachine) + "\\System\\CurrentControlSet\\Services\\" + name;
            RegKey *key = reg.open(path, true, false);
            std::uint32_t service_type = 0;
            for (const InfLine &entry : *body)
            {
                const std::string value = field(entry, 0);
                const std::uint32_t number = static_cast<std::uint32_t>(std::strtoul(value.c_str(), nullptr, 0));
                if (iequal(entry.key, "DisplayName"))
                    reg.set_string(key, "DisplayName", value);
                else if (iequal(entry.key, "Description"))
                    reg.set_string(key, "Description", value);
                else if (iequal(entry.key, "ServiceBinary"))
                    reg.set_string(key, "ImagePath", value, REG_EXPAND_SZ_T);
                else if (iequal(entry.key, "ServiceType"))
                {
                    service_type = number;
                    reg.set_dword(key, "Type", number);
                }
                else if (iequal(entry.key, "StartType"))
                    reg.set_dword(key, "Start", number);
                else if (iequal(entry.key, "ErrorControl"))
                    reg.set_dword(key, "ErrorControl", number);
                else if (iequal(entry.key, "LoadOrderGroup"))
                    reg.set_string(key, "Group", value);
                else if (iequal(entry.key, "AddReg"))
                    for (std::size_t i = 0; i < entry.fields.size(); ++i)
                        add_reg(trim(field(entry, i)), key->path());
            }
            if (service_type & 0x30)
                reg.set_string(key, "ObjectName", "LocalSystem");
        }
    }

    void run_section(const std::string &section)
    {
        if (!done.insert(lower(section) + (wow32 ? "/32" : "/64")).second)
            return;
        const auto *lines = inf.section(section);
        if (!lines)
            return;
        for (const InfLine &line : *lines)
            if (iequal(line.key, "Needs"))
                for (std::size_t i = 0; i < line.fields.size(); ++i)
                    run_section(trim(field(line, i)));
        for (const InfLine &line : *lines)
            if (iequal(line.key, "AddReg"))
                for (std::size_t i = 0; i < line.fields.size(); ++i)
                    if (const std::string name = trim(field(line, i)); !name.empty())
                        add_reg(name);
    }

    // InstallHinfSection <name>: the platform-decorated section when there is one.
    void install(const std::string &name)
    {
        const std::string decorated = name + (wow32 ? ".ntx86" : ".ntamd64");
        const std::string actual = inf.has_section(decorated) ? decorated : name;
        run_section(actual);
        add_services(actual + ".Services");
    }
};

// The winsxs folder name (fakedll.c append_manifest_filename / append_string).
std::string sxs_part(const std::string &text, std::size_t max)
{
    static const std::string valid = "-.0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    std::string out;
    for (char c : text)
        if (valid.find(c) != std::string::npos)
            out += c;
    if (out.empty() && text.empty())
        return {};
    if (out.size() > max)
    {
        const std::size_t half = max / 2;
        out = out.substr(0, half - 1) + ".." + out.substr(out.size() - half + 1);
    }
    return lower(out) + "_";
}

std::string xml_attr(const std::string &element, const std::string &name)
{
    std::size_t pos = 0;
    while ((pos = element.find(name, pos)) != std::string::npos)
    {
        const bool start_ok = pos > 0 && (element[pos - 1] == ' ' || element[pos - 1] == '\t' || element[pos - 1] == '\n' ||
                                          element[pos - 1] == '\r');
        std::size_t at = pos + name.size();
        while (at < element.size() && (element[at] == ' ' || element[at] == '\t'))
            ++at;
        if (start_ok && at < element.size() && element[at] == '=')
        {
            ++at;
            while (at < element.size() && (element[at] == ' ' || element[at] == '\t'))
                ++at;
            if (at < element.size() && (element[at] == '"' || element[at] == '\''))
            {
                const char quote = element[at];
                const std::size_t end = element.find(quote, at + 1);
                if (end != std::string::npos)
                    return element.substr(at + 1, end - at - 1);
            }
        }
        pos += name.size();
    }
    return {};
}

struct Manifest
{
    std::string folder; // winsxs/<folder>
    std::string text;   // with the architecture filled in
    std::vector<std::string> files;
};

bool parse_manifest(const std::string &manifest, const std::string &arch_default, Manifest &out)
{
    const std::size_t at = manifest.find("<assemblyIdentity");
    if (at == std::string::npos)
        return false;
    const std::size_t end = manifest.find('>', at);
    if (end == std::string::npos)
        return false;
    const std::string element = manifest.substr(at, end - at);
    const std::string name = xml_attr(element, "name"), version = xml_attr(element, "version"),
                      key = xml_attr(element, "publicKeyToken");
    std::string arch = xml_attr(element, "processorArchitecture"), lang = xml_attr(element, "language");
    if (name.empty() || version.empty() || key.empty() || element.find("processorArchitecture") == std::string::npos)
        return false;
    out.text = manifest;
    if (arch.empty())
    {
        // fix up an empty processorArchitecture="" with the module's own
        const std::size_t p = manifest.find("processorArchitecture", at);
        const std::size_t q = p == std::string::npos ? p : manifest.find_first_of("\"'", p);
        if (q != std::string::npos && q < end)
            out.text = manifest.substr(0, q + 1) + arch_default + manifest.substr(q + 1);
        arch = arch_default;
    }
    if (lang.empty())
        lang = "none";
    out.folder = sxs_part(arch, 16) + sxs_part(name, 40) + key + "_" + version + "_" + sxs_part(lang, 8) + "deadbeef";
    std::size_t pos = end;
    while ((pos = manifest.find("<file", pos)) != std::string::npos)
    {
        const std::size_t close = manifest.find('>', pos);
        if (close == std::string::npos)
            break;
        const std::string file = xml_attr(manifest.substr(pos, close - pos), "name");
        if (!file.empty() && file.find('/') == std::string::npos && file.find('\\') == std::string::npos &&
            file.find("..") == std::string::npos)
            out.files.push_back(file);
        pos = close;
    }
    return true;
}

bool write_file(const std::string &path, std::string_view data)
{
    std::FILE *f = std::fopen(path.c_str(), "wb");
    if (!f)
        return false;
    const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    return std::fclose(f) == 0 && ok;
}

bool always_copied(const std::string &name)
{
    // WoW64 loads its CPU straight from the prefix's system32 (Prospero Win pw_prefix.py).
    return name == "wowprospero.dll" || name == "wow64native.dll" || name == "wow64cpu.dll";
}

} // namespace

bool valid_windows_version(const std::string &v)
{
    static const char *const known[] = {"win11", "win10", "win81", "win8", "win7", "win2008", "vista", "win2003",
                                        "winxp64", "winxp", "win2k", "winme", "win98", "win95"};
    return std::any_of(std::begin(known), std::end(known), [&](const char *k) { return v == k; });
}

bool build_prefix(const PrefixOptions &opt, const PrefixProgress &progress, std::string &error, PrefixReport *report_out)
{
    PrefixReport report;
    const std::string lib = fs::join(opt.runtime, "wine/lib/wine");
    const std::string pe64_dir = fs::join(lib, "x86_64-windows"), pe32_dir = fs::join(lib, "i386-windows");
    if (!fs::is_dir(pe64_dir) || !fs::is_dir(pe32_dir))
    {
        error = "Die Windows-Runtime ist unvollständig (lib/wine/x86_64-windows oder i386-windows fehlt in " +
                opt.runtime + ")";
        return false;
    }
    const auto inf_text = fs::read_file(opt.inf, 4 * 1024 * 1024);
    Inf inf;
    if (!inf_text || !inf.parse(*inf_text, error))
    {
        if (error.empty())
            error = "wine.inf fehlt: " + opt.inf;
        return false;
    }
    if (opt.prefix.empty() || opt.prefix.front() != '/')
    {
        error = "Ungültiger Präfix-Ordner";
        return false;
    }
    if (fs::exists(opt.prefix))
    {
        if (fs::is_file(fs::join(opt.prefix, "system.reg")))
        {
            error = "Im Präfix-Ordner liegt schon ein Präfix: " + opt.prefix;
            return false;
        }
        if (!fs::list(opt.prefix).empty())
        {
            error = "Der Präfix-Ordner ist nicht leer: " + opt.prefix;
            return false;
        }
    }
    const std::string stage = opt.prefix + ".akeno-new";
    fs::remove_tree(stage);
    auto fail = [&](const std::string &message) {
        error = message;
        fs::remove_tree(stage);
        return false;
    };
    const std::string c = fs::join(stage, "drive_c");
    const std::string user_dir = "users/" + opt.user;
    const char *const folders[] = {
        "windows/system32/drivers", "windows/syswow64/drivers", "windows/system32/spool/drivers/color",
        "windows/system32/catroot", "windows/system32/mui", "windows/system32/tasks", "windows/syswow64/mui",
        "windows/Fonts", "windows/temp", "windows/command", "windows/inf", "windows/help", "windows/logs",
        "windows/system", "windows/tasks", "windows/security", "windows/winsxs/manifests", "windows/mono",
        "windows/resources/themes/aero", "Program Files/Common Files", "Program Files (x86)/Common Files",
        "ProgramData/Microsoft/Windows/Start Menu/Programs", "ProgramData/Microsoft/Windows/Templates",
        "users/Public/Desktop", "users/Public/Documents", "users/Public/Downloads", "users/Public/Music",
        "users/Public/Pictures", "users/Public/Videos",
    };
    for (const char *folder : folders)
        if (!fs::make_dirs(fs::join(c, folder)))
            return fail("Der Präfix kann nicht angelegt werden (Ordner " + std::string(folder) + ")");
    for (const char *folder : {"AppData/Roaming", "AppData/Local/Temp", "AppData/LocalLow", "Desktop", "Documents",
                               "Downloads", "Music", "Pictures", "Videos", "Saved Games", "Favorites", "Links",
                               "Contacts", "Searches", "Templates", "AppData/Roaming/Microsoft/Windows/Start Menu/Programs"})
        if (!fs::make_dirs(fs::join(fs::join(c, user_dir), folder)))
            return fail("Der Präfix kann nicht angelegt werden (Benutzerordner)");

    Registry reg;
    // As server/registry.c does for a new system.reg.
    reg.make_link("Machine\\System\\CurrentControlSet", "\\Registry\\Machine\\System\\ControlSet001");
    Context ctx{reg, inf, opt, report};
    // wineboot update_wineprefix: PreInstall, DefaultInstall (64-bit), Wow64Install (32-bit).
    ctx.install("PreInstall");
    if (RegKey *classes32 = reg.open("Machine\\Software\\Classes\\Wow6432Node", true))
        classes32->wowshare = true; // server/registry.c init_registry
    ctx.install("DefaultInstall");
    ctx.wow32 = true;
    ctx.install("Wow64Install");
    ctx.wow32 = false;

    // Wine's modules: copies (or placeholders), COM registration, winsxs manifests.
    struct Module
    {
        std::string source, name;
        bool pe64;
        std::uint64_t size;
    };
    std::vector<Module> modules;
    std::uint64_t total = 0;
    for (const auto &[dir, is64] : {std::pair{pe64_dir, true}, std::pair{pe32_dir, false}})
        for (const fs::Entry &entry : fs::list(dir))
        {
            if (entry.directory)
                continue;
            const std::string name = lower(entry.name);
            if (ends_with(name, "16") || name.find('/') != std::string::npos)
                continue; // 16-bit modules: Wine's WoW64 has no 16-bit support
            const std::string source = fs::join(dir, entry.name);
            const std::uint64_t size = fs::file_size(source).value_or(0);
            modules.push_back({source, entry.name, is64, size});
            total += size;
        }
    std::sort(modules.begin(), modules.end(), [](const Module &a, const Module &b) {
        return a.pe64 != b.pe64 ? a.pe64 : lower(a.name) < lower(b.name);
    });
    std::uint64_t done = 0;
    for (const Module &m : modules)
    {
        if (progress && !progress(done, total))
            return fail("Abgebrochen");
        const auto image = fs::read_file(m.source, 512u * 1024 * 1024);
        if (!image)
            return fail("Wine-Modul nicht lesbar: " + m.source);
        const std::string lname = lower(m.name);
        const PeInfo pe = read_pe(*image);
        const std::string sysdir = m.pe64 ? "windows/system32" : "windows/syswow64";
        const std::string subdir = ends_with(lname, ".sys") ? sysdir + "/drivers" : sysdir;
        const bool copy = !opt.placeholders || always_copied(lname) || !pe.valid;
        const std::string bytes = copy ? *image : placeholder_dll(m.name, pe.pe64);
        if (!write_file(fs::join(fs::join(c, subdir), m.name), bytes))
            return fail("Kein Platz für den Präfix (Schreiben von " + m.name + " fehlgeschlagen)");
        report.bytes += bytes.size();
        // A few programs also live in C:\windows itself (wine.inf [FakeDlls]).
        if (m.pe64 && (lname == "explorer.exe" || lname == "notepad.exe" || lname == "regedit.exe" || lname == "hh.exe"))
            write_file(fs::join(fs::join(c, "windows"), m.name), bytes);
        ++report.modules;
        const std::string dos_dir = m.pe64 ? "C:\\windows\\system32" : "C:\\windows\\syswow64";
        const std::string dos_path = dos_dir + (ends_with(lname, ".sys") ? "\\drivers\\" : "\\") + m.name;
        for (const PeResource &res : pe.resources)
        {
            if (res.type == "WINE_REGISTRY")
            {
                std::string rgs_error;
                if (run_rgs(reg, res.data, {{"MODULE", dos_path}, {"SystemRoot", "C:\\windows"}}, !m.pe64, rgs_error))
                    ++report.registered;
                else
                    ctx.note(m.name + ": " + rgs_error);
            }
            else
            {
                Manifest manifest;
                if (!parse_manifest(res.data, m.pe64 ? "amd64" : "x86", manifest))
                    continue;
                const std::string folder = fs::join(c, "windows/winsxs/" + manifest.folder);
                fs::make_dirs(folder);
                write_file(fs::join(c, "windows/winsxs/manifests/" + manifest.folder + ".manifest"), manifest.text);
                for (std::size_t i = 0; i < manifest.files.size(); ++i)
                {
                    const std::string source = i == 0 ? m.source : fs::join(fs::parent(m.source), manifest.files[i]);
                    if (const auto file = i == 0 ? image : fs::read_file(source, 512u * 1024 * 1024))
                    {
                        const PeInfo file_pe = i == 0 ? pe : read_pe(*file);
                        write_file(fs::join(folder, manifest.files[i]),
                                   opt.placeholders && file_pe.valid ? placeholder_dll(manifest.files[i], file_pe.pe64)
                                                                     : *file);
                    }
                }
                ++report.manifests;
            }
        }
        done += m.size;
    }
    if (progress)
        progress(total, total);

    // What wineboot writes in C, and Prospero Win's console settings.
    const std::string control = "Machine\\System\\CurrentControlSet\\Control";
    RegKey *env = reg.open(control + "\\Session Manager\\Environment", true);
    const std::string cpus = std::to_string(opt.cpus ? opt.cpus : 1);
    reg.set_string(env, "NUMBER_OF_PROCESSORS", cpus);
    reg.set_string(env, "OS", "Windows_NT");
    reg.set_string(env, "PROCESSOR_ARCHITECTURE", "AMD64");
    reg.set_string(env, "PROCESSOR_IDENTIFIER", "AMD64 Family 23 Model 71 Stepping 0, AuthenticAMD");
    reg.set_string(env, "PROCESSOR_LEVEL", "23");
    reg.set_string(env, "PROCESSOR_REVISION", "4700");
    for (const char *sub : {"ComputerName", "ActiveComputerName"})
        reg.set_string(reg.open(control + "\\ComputerName\\" + sub, true), "ComputerName", opt.computer);
    for (unsigned i = 0; i < (opt.cpus ? opt.cpus : 1); ++i)
    {
        RegKey *cpu = reg.open("Machine\\Hardware\\Description\\System\\CentralProcessor\\" + std::to_string(i), true);
        reg.set_dword(cpu, "~MHz", 3500);
        reg.set_string(cpu, "Identifier", "AMD64 Family 23 Model 71 Stepping 0");
        reg.set_string(cpu, "ProcessorNameString", "AMD Ryzen Zen 2 (PlayStation 5)");
        reg.set_string(cpu, "VendorIdentifier", "AuthenticAMD");
        reg.open("Machine\\Hardware\\Description\\System\\FloatingPointProcessor\\" + std::to_string(i), true);
    }
    RegKey *profiles = reg.open("Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList", true);
    reg.set_string(profiles, "ProfilesDirectory", "%SystemDrive%\\users", REG_EXPAND_SZ_T);
    reg.set_string(profiles, "ProgramData", "C:\\ProgramData");
    reg.set_string(profiles, "Public", "C:\\users\\Public");
    reg.set_string(profiles, "Default", "C:\\users\\Default");
    RegKey *profile = reg.open(profiles->path() + "\\" + kUserSid, true);
    const std::string home = "C:\\users\\" + opt.user;
    reg.set_string(profile, "ProfileImagePath", home);
    reg.set_dword(profile, "Flags", 0);
    // The console's WoW64 CPU (Prospero Win: pw_prefix.py CONSOLE_CPU).
    reg.set_string(reg.open("Machine\\Software\\Microsoft\\Wow64\\x86", true), "", "wowprospero.dll");

    const std::string hkcu = std::string("User\\") + kUserSid;
    RegKey *user_env = reg.open(hkcu + "\\Environment", true);
    reg.set_string(user_env, "TEMP", "%USERPROFILE%\\AppData\\Local\\Temp", REG_EXPAND_SZ_T);
    reg.set_string(user_env, "TMP", "%USERPROFILE%\\AppData\\Local\\Temp", REG_EXPAND_SZ_T);
    // wineboot makes this key volatile at every boot; wineboot does not run on the console,
    // so Akeno keeps it in user.reg (ntdll reads it for USERPROFILE, APPDATA, ...).
    RegKey *volatile_env = reg.open(hkcu + "\\Volatile Environment", true);
    reg.set_string(volatile_env, "APPDATA", home + "\\AppData\\Roaming");
    reg.set_string(volatile_env, "CLIENTNAME", "Console");
    reg.set_string(volatile_env, "HOMEDRIVE", "C:");
    reg.set_string(volatile_env, "HOMEPATH", "\\users\\" + opt.user);
    reg.set_string(volatile_env, "HOMESHARE", "");
    reg.set_string(volatile_env, "LOCALAPPDATA", home + "\\AppData\\Local");
    reg.set_string(volatile_env, "LOGONSERVER", "\\\\" + opt.computer);
    reg.set_string(volatile_env, "SESSIONNAME", "Console");
    reg.set_string(volatile_env, "USERDOMAIN", opt.computer);
    reg.set_string(volatile_env, "USERNAME", opt.user);
    reg.set_string(volatile_env, "USERPROFILE", home);
    const std::pair<const char *, const char *> shell_folders[] = {
        {"AppData", "AppData\\Roaming"},     {"Local AppData", "AppData\\Local"}, {"Desktop", "Desktop"},
        {"Personal", "Documents"},           {"My Music", "Music"},              {"My Pictures", "Pictures"},
        {"My Video", "Videos"},              {"Favorites", "Favorites"},
        {"{374DE290-123F-4565-9164-39C4925E467B}", "Downloads"},
        {"{4C5C32FF-BB9D-43B0-B5B4-2D72E54EAAA4}", "Saved Games"},
        {"Templates", "Templates"},
    };
    RegKey *user_shell = reg.open(hkcu + "\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders", true);
    RegKey *shell = reg.open(hkcu + "\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders", true);
    for (const auto &[name, folder] : shell_folders)
    {
        reg.set_string(user_shell, name, std::string("%USERPROFILE%\\") + folder, REG_EXPAND_SZ_T);
        reg.set_string(shell, name, home + "\\" + folder);
    }
    report.keys = count_keys(reg.root());

    const std::string inf_sha = sha256_hex(*inf_text);
    if (!fs::write_atomic(fs::join(stage, "system.reg"), reg.save(kMachine)) ||
        !fs::write_atomic(fs::join(stage, "user.reg"), reg.save(hkcu)) ||
        !fs::write_atomic(fs::join(stage, "userdef.reg"), reg.save("User\\.Default")) ||
        // wineboot --update would run whenever wine.inf changes; it cannot run on the console.
        !fs::write_atomic(fs::join(stage, ".update-timestamp"), "disable\n") ||
        !fs::write_atomic(fs::join(stage, kPrefixMarker),
                          "{\n  \"schema\": 1,\n  \"made_by\": \"Akeno " AKENO_VERSION "\",\n  \"wine_inf_sha256\": \"" +
                              inf_sha + "\",\n  \"runtime\": \"" + opt.runtime + "\",\n  \"placeholders\": " +
                              (opt.placeholders ? "true" : "false") + ",\n  \"modules\": " +
                              std::to_string(report.modules) + ",\n  \"registered\": " +
                              std::to_string(report.registered) + ",\n  \"manifests\": " +
                              std::to_string(report.manifests) + "\n}\n"))
        return fail("Die Registrierung des Präfixes kann nicht geschrieben werden");
    if (fs::exists(opt.prefix))
        fs::remove_tree(opt.prefix); // the empty folder checked above
    fs::make_dirs(fs::parent(opt.prefix));
    if (!fs::rename(stage, opt.prefix))
        return fail("Der Präfix kann nicht nach " + opt.prefix + " verschoben werden");
    if (report_out)
        *report_out = std::move(report);
    return true;
}

bool set_app_windows_version(const std::string &prefix, const std::string &exe_name, const std::string &version,
                             std::string &error)
{
    if (!version.empty() && !valid_windows_version(version))
    {
        error = "Unbekannte Windows-Version: " + version;
        return false;
    }
    if (exe_name.empty() || exe_name.find_first_of("\\/") != std::string::npos)
    {
        error = "Ungültiger Programmname";
        return false;
    }
    const std::string path = fs::join(prefix, "user.reg");
    const auto text = fs::read_file(path, 256u * 1024 * 1024);
    if (!text)
    {
        error = "user.reg fehlt im Präfix";
        return false;
    }
    Registry reg;
    const std::string hkcu = std::string("User\\") + kUserSid;
    if (!reg.load(hkcu, *text))
    {
        error = "user.reg ist keine Wine-Registrierung";
        return false;
    }
    const std::string key_path = hkcu + "\\Software\\Wine\\AppDefaults\\" + exe_name;
    RegKey *key = reg.open(key_path, !version.empty());
    if (!key)
        return true; // nothing to remove
    const RegValue *old = key->value("Version");
    if (version.empty())
    {
        if (!old)
            return true;
        key->values.erase(std::remove_if(key->values.begin(), key->values.end(),
                                         [](const RegValue &v) { return iequal(v.name, "Version"); }),
                          key->values.end());
    }
    else
    {
        if (old && old->type == REG_SZ_T && utf8_from_utf16le(old->data) == version)
            return true;
        reg.set_string(key, "Version", version);
    }
    if (!fs::write_atomic(path, reg.save(hkcu)))
    {
        error = "user.reg kann nicht geschrieben werden";
        return false;
    }
    return true;
}

} // namespace akeno::wine
