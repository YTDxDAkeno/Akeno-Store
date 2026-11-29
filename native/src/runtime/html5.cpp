// Akeno Gaming Hub - the HTML5 runtime's game side (see html5.hpp).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime/html5.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"

#include <algorithm>
#include <arpa/inet.h>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <random>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace akeno::html5
{

// ---------------------------------------------------------------------------------------------
// What the game is

namespace
{

std::string read_head(const std::string &path, std::size_t count)
{
    std::string data;
    const int file = ::open(path.c_str(), O_RDONLY);
    if (file < 0)
        return data;
    data.resize(count);
    const ssize_t got = ::read(file, data.data(), count);
    ::close(file);
    data.resize(got > 0 ? static_cast<std::size_t>(got) : 0);
    return data;
}

} // namespace

bool inspect_game(const std::string &folder, WebGame &out, std::string &error)
{
    WebGame game;
    // RPG Maker MV/MZ: index.html beside js/rpg_core.js (rmmz_core.js), deployed builds in www/.
    for (const char *base : {"", "www/"})
    {
        const std::string b = base;
        if (fs::is_file(fs::join(folder, b + "index.html")) &&
            (fs::is_file(fs::join(folder, b + "js/rpg_core.js")) || fs::is_file(fs::join(folder, b + "js/rmmz_core.js"))))
        {
            const bool mz = fs::is_file(fs::join(folder, b + "js/rmmz_core.js"));
            game.entry = b + "index.html";
            game.engine = mz ? "rpgmakermz" : "rpgmakermv";
            game.engine_name = mz ? "RPG Maker MZ" : "RPG Maker MV";
            game.webgl = true; // PIXI.js, WebGL with a canvas fallback
            out = game;
            return true;
        }
    }
    // index.html at the top, else in the only sub-folder that has one (download ZIPs).
    std::string entry = fs::is_file(fs::join(folder, "index.html")) ? "index.html" : "";
    if (entry.empty())
    {
        std::vector<std::string> found;
        for (const fs::Entry &e : fs::list(folder))
            if (e.directory && e.name[0] != '.' && e.name != "__MACOSX" && fs::is_file(fs::join(folder, e.name + "/index.html")))
                found.push_back(e.name + "/index.html");
        if (found.size() == 1)
            entry = found.front();
    }
    if (entry.empty())
    {
        std::vector<std::string> pages;
        for (const fs::Entry &e : fs::list(folder))
            if (!e.directory && (ends_with(lower(e.name), ".html") || ends_with(lower(e.name), ".htm")))
                pages.push_back(e.name);
        if (pages.size() == 1)
            entry = pages.front();
    }
    if (entry.empty())
    {
        error = "Im Spielordner liegt keine Startseite (index.html)";
        return false;
    }
    game.entry = entry;
    const std::string base = fs::parent(fs::join(folder, entry));
    const std::string head = read_head(fs::join(folder, entry), 64 * 1024);
    game.engine = "html5";
    game.engine_name = "HTML5";
    if (contains_folded(head, "godot") || contains_folded(head, "engine.startgame"))
    {
        game.engine = "godot";
        game.engine_name = "Godot (Web-Export)";
        game.webgl = true;
        // Godot 4 exports with threads check crossOriginIsolated and SharedArrayBuffer.
        game.threads = contains_folded(head, "crossoriginisolated") || contains_folded(head, "sharedarraybuffer") ||
                       contains_folded(head, "\"threads\":true") || contains_folded(head, "godot_threads_enabled");
    }
    else if (contains_folded(head, "createunityinstance") || contains_folded(head, "unityloader"))
    {
        game.engine = "unity";
        game.engine_name = "Unity (WebGL)";
        game.webgl = true;
    }
    else if (fs::is_file(fs::join(base, "c3runtime.js")) || fs::is_file(fs::join(base, "scripts/c3runtime.js")) ||
             contains_folded(head, "c3_runtimeinterface") || contains_folded(head, "construct"))
    {
        game.engine = "construct";
        game.engine_name = "Construct";
        game.webgl = true;
    }
    else if (contains_folded(head, "phaser"))
    {
        game.engine = "phaser";
        game.engine_name = "Phaser";
        game.webgl = true;
    }
    if (contains_folded(head, "sharedarraybuffer"))
        game.threads = true;
    out = game;
    return true;
}

// ---------------------------------------------------------------------------------------------
// Serving

const char *mime_type(const std::string &name)
{
    struct Type
    {
        const char *ext, *type;
    };
    static const Type types[] = {
        {".html", "text/html; charset=utf-8"},
        {".htm", "text/html; charset=utf-8"},
        {".js", "text/javascript; charset=utf-8"},
        {".mjs", "text/javascript; charset=utf-8"},
        {".css", "text/css; charset=utf-8"},
        {".json", "application/json"},
        {".wasm", "application/wasm"},
        {".png", "image/png"},
        {".jpg", "image/jpeg"},
        {".jpeg", "image/jpeg"},
        {".gif", "image/gif"},
        {".webp", "image/webp"},
        {".svg", "image/svg+xml"},
        {".ico", "image/x-icon"},
        {".ogg", "audio/ogg"},
        {".oga", "audio/ogg"},
        {".opus", "audio/ogg"},
        {".mp3", "audio/mpeg"},
        {".m4a", "audio/mp4"},
        {".wav", "audio/wav"},
        {".mp4", "video/mp4"},
        {".webm", "video/webm"},
        {".ogv", "video/ogg"},
        {".ttf", "font/ttf"},
        {".otf", "font/otf"},
        {".woff", "font/woff"},
        {".woff2", "font/woff2"},
        {".txt", "text/plain; charset=utf-8"},
        {".xml", "application/xml"},
        {".pck", "application/octet-stream"},
        {".data", "application/octet-stream"},
    };
    const std::string folded = lower(name);
    for (const Type &t : types)
        if (ends_with(folded, t.ext))
            return t.type;
    return "application/octet-stream";
}

namespace
{

bool percent_decode(const std::string &text, std::string &out)
{
    out.clear();
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] != '%')
        {
            out += text[i];
            continue;
        }
        if (i + 2 >= text.size() || !std::isxdigit(static_cast<unsigned char>(text[i + 1])) ||
            !std::isxdigit(static_cast<unsigned char>(text[i + 2])))
            return false;
        out += static_cast<char>(std::stoi(text.substr(i + 1, 2), nullptr, 16));
        i += 2;
    }
    return true;
}

} // namespace

bool resolve_target(const std::string &root, const std::string &token, const std::string &target,
                    std::string &path, int &status)
{
    status = 404;
    std::string raw = target.substr(0, target.find_first_of("?#"));
    const std::string prefix = "/" + token + "/";
    if (raw == "/" + token)
        raw = prefix;
    if (!starts_with(raw, prefix))
        return false;
    std::string decoded;
    if (!percent_decode(raw.substr(prefix.size()), decoded))
        return false;
    status = 403;
    if (decoded.find('\0') != std::string::npos || decoded.find('\\') != std::string::npos)
        return false;
    std::vector<std::string> parts;
    for (const std::string &part : split(decoded, '/'))
    {
        if (part.empty() || part == ".")
            continue;
        if (part == ".." || part[0] == '.')
            return false; // nothing above the game, no hidden files
        parts.push_back(part);
    }
    std::string file = root;
    for (const std::string &part : parts)
        file = fs::join(file, part);
    if (fs::is_dir(file))
        file = fs::join(file, "index.html");
    status = 404;
    if (!fs::is_file(file))
        return false;
    path = file;
    status = 200;
    return true;
}

Range parse_range(const std::string &header, std::uint64_t size, std::uint64_t &first, std::uint64_t &last)
{
    const std::string value = trim(header);
    if (!starts_with(value, "bytes="))
        return Range::None;
    const std::string spec = trim(value.substr(6));
    if (spec.find(',') != std::string::npos)
        return Range::None; // several ranges: the whole file (allowed by RFC 9110)
    const std::size_t dash = spec.find('-');
    if (dash == std::string::npos || size == 0)
        return Range::Invalid;
    const std::string a = spec.substr(0, dash), b = spec.substr(dash + 1);
    const auto number = [](const std::string &s, std::uint64_t &v) {
        if (s.empty() || s.size() > 19)
            return false;
        v = 0;
        for (char c : s)
        {
            if (!std::isdigit(static_cast<unsigned char>(c)))
                return false;
            v = v * 10 + static_cast<std::uint64_t>(c - '0');
        }
        return true;
    };
    std::uint64_t x = 0, y = 0;
    if (a.empty())
    {
        if (!number(b, y) || y == 0)
            return Range::Invalid;
        first = y >= size ? 0 : size - y;
        last = size - 1;
        return Range::Ok;
    }
    if (!number(a, x) || x >= size)
        return Range::Invalid;
    if (b.empty())
        y = size - 1;
    else if (!number(b, y) || y < x)
        return Range::Invalid;
    first = x;
    last = std::min(y, size - 1);
    return Range::Ok;
}

std::string response_head(int status, const std::string &type, const std::string &encoding, std::uint64_t length,
                          std::uint64_t first, std::uint64_t last, std::uint64_t size, bool keep_alive)
{
    const char *reason = status == 200 ? "OK" : status == 206 ? "Partial Content" : status == 403 ? "Forbidden"
                         : status == 404 ? "Not Found" : status == 405 ? "Method Not Allowed"
                         : status == 416 ? "Range Not Satisfiable" : "Bad Request";
    std::string head = "HTTP/1.1 " + std::to_string(status) + " " + reason + "\r\n";
    head += "Content-Type: " + type + "\r\n";
    head += "Content-Length: " + std::to_string(length) + "\r\n";
    if (!encoding.empty())
        head += "Content-Encoding: " + encoding + "\r\n";
    if (status == 206)
        head += "Content-Range: bytes " + std::to_string(first) + "-" + std::to_string(last) + "/" + std::to_string(size) + "\r\n";
    if (status == 416)
        head += "Content-Range: bytes */" + std::to_string(size) + "\r\n";
    // Same-origin only and cross-origin isolated (SharedArrayBuffer for threaded exports).
    head += "Accept-Ranges: bytes\r\n"
            "Cache-Control: no-cache\r\n"
            "Cross-Origin-Opener-Policy: same-origin\r\n"
            "Cross-Origin-Embedder-Policy: require-corp\r\n"
            "Cross-Origin-Resource-Policy: same-origin\r\n"
            "X-Content-Type-Options: nosniff\r\n";
    head += keep_alive ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
    return head + "\r\n";
}

Server::~Server() { stop(); }

bool Server::start(const std::string &root, std::string &error)
{
    stop();
    if (!fs::is_dir(root))
    {
        error = "Der Spielordner fehlt: " + root;
        return false;
    }
    root_ = root;
    std::random_device random;
    static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    token_.clear();
    for (int i = 0; i < 20; ++i)
        token_ += digits[random() % 36];
    listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listener_ < 0)
    {
        error = "Der lokale Spieleserver kann keinen Socket öffnen";
        return false;
    }
    int yes = 1;
    ::setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK); // loopback only: nothing on the network sees the game
    address.sin_port = 0;
    socklen_t length = sizeof address;
    if (::bind(listener_, reinterpret_cast<sockaddr *>(&address), sizeof address) != 0 || ::listen(listener_, 32) != 0 ||
        ::getsockname(listener_, reinterpret_cast<sockaddr *>(&address), &length) != 0)
    {
        error = std::string("Der lokale Spieleserver startet nicht: ") + std::strerror(errno);
        ::close(listener_);
        listener_ = -1;
        return false;
    }
    port_ = ntohs(address.sin_port);
    running_ = true;
    acceptor_ = std::thread([this] { accept_loop(); });
    platform::log("[html5] serving %s on 127.0.0.1:%d", root_.c_str(), port_);
    return true;
}

void Server::stop()
{
    if (!running_.exchange(false))
        return;
    ::shutdown(listener_, SHUT_RDWR);
    ::close(listener_);
    listener_ = -1;
    if (acceptor_.joinable())
        acceptor_.join();
    // Connection threads end on their receive timeout (2 s) at the latest.
    for (int i = 0; i < 300 && connections_.load() > 0; ++i)
        ::usleep(10000);
}

std::string Server::url(const std::string &relative) const
{
    return "http://127.0.0.1:" + std::to_string(port_) + "/" + token_ + "/" + relative;
}

void Server::accept_loop()
{
    while (running_)
    {
        const int client = ::accept(listener_, nullptr, nullptr);
        if (client < 0)
        {
            if (!running_)
                break;
            continue;
        }
        if (connections_.load() >= 32)
        {
            ::close(client);
            continue;
        }
        timeval timeout{2, 0};
        ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
        ++connections_;
        std::thread([this, client] {
            serve(client);
            ::close(client);
            --connections_;
        }).detach();
    }
}

namespace
{

bool send_all(int socket, const char *data, std::size_t size)
{
    while (size > 0)
    {
#ifdef MSG_NOSIGNAL
        const ssize_t sent = ::send(socket, data, size, MSG_NOSIGNAL);
#else
        const ssize_t sent = ::send(socket, data, size, 0);
#endif
        if (sent <= 0)
            return false;
        data += sent;
        size -= static_cast<std::size_t>(sent);
    }
    return true;
}

std::string header_value(const std::string &head, const char *name)
{
    const std::string folded = lower(head);
    const std::string key = std::string("\r\n") + name + ":";
    const std::size_t at = folded.find(key);
    if (at == std::string::npos)
        return {};
    const std::size_t start = at + key.size(), end = head.find("\r\n", start);
    return trim(head.substr(start, end == std::string::npos ? std::string::npos : end - start));
}

} // namespace

void Server::serve(int client)
{
    std::string buffer;
    char chunk[8192];
    while (running_)
    {
        std::size_t end;
        while ((end = buffer.find("\r\n\r\n")) == std::string::npos)
        {
            if (buffer.size() > 16 * 1024)
                return;
            const ssize_t got = ::recv(client, chunk, sizeof chunk, 0);
            if (got <= 0)
                return;
            buffer.append(chunk, static_cast<std::size_t>(got));
        }
        const std::string head = buffer.substr(0, end + 2);
        buffer.erase(0, end + 4);
        ++requests_;
        const std::size_t line_end = head.find("\r\n");
        const std::vector<std::string> words = split(head.substr(0, line_end), ' ');
        const bool http11 = words.size() == 3 && words[2] == "HTTP/1.1";
        const bool keep = http11 && lower(header_value(head, "connection")) != "close";
        if (words.size() != 3 || !starts_with(words[2], "HTTP/1."))
        {
            const std::string response = response_head(400, "text/plain", "", 0, 0, 0, 0, false);
            send_all(client, response.data(), response.size());
            return;
        }
        if (words[0] != "GET" && words[0] != "HEAD")
        {
            const std::string response = response_head(405, "text/plain", "", 0, 0, 0, 0, false);
            send_all(client, response.data(), response.size());
            return; // the page uploads nothing to Akeno
        }
        std::string path;
        int status = 404;
        if (!resolve_target(root_, token_, words[1], path, status))
        {
            const std::string response = response_head(status, "text/plain", "", 0, 0, 0, 0, keep);
            if (!send_all(client, response.data(), response.size()) || !keep)
                return;
            continue;
        }
        // Pre-compressed exports (Unity's .br/.gz): the inner type, Content-Encoding.
        std::string name = fs::leaf(path), encoding;
        if (ends_with(lower(name), ".br"))
        {
            encoding = "br";
            name.resize(name.size() - 3);
        }
        else if (ends_with(lower(name), ".gz"))
        {
            encoding = "gzip";
            name.resize(name.size() - 3);
        }
        const std::string type = mime_type(name);
        const std::uint64_t size = fs::file_size(path).value_or(0);
        std::uint64_t first = 0, last = size ? size - 1 : 0;
        const Range range = parse_range(header_value(head, "range"), size, first, last);
        if (range == Range::Invalid)
        {
            const std::string response = response_head(416, type, encoding, 0, 0, 0, size, keep);
            if (!send_all(client, response.data(), response.size()) || !keep)
                return;
            continue;
        }
        const bool partial = range == Range::Ok;
        const std::uint64_t length = size ? last - first + 1 : 0;
        const std::string response = response_head(partial ? 206 : 200, type, encoding, length, first, last, size, keep);
        if (!send_all(client, response.data(), response.size()))
            return;
        if (words[0] == "GET" && length > 0)
        {
            const int file = ::open(path.c_str(), O_RDONLY);
            if (file < 0)
                return;
            std::uint64_t offset = first, left = length;
            char data[64 * 1024];
            bool ok = true;
            while (left > 0 && ok)
            {
                const ssize_t got = ::pread(file, data, static_cast<std::size_t>(std::min<std::uint64_t>(left, sizeof data)),
                                            static_cast<off_t>(offset));
                if (got <= 0)
                    break;
                ok = send_all(client, data, static_cast<std::size_t>(got));
                offset += static_cast<std::uint64_t>(got);
                left -= static_cast<std::uint64_t>(got);
            }
            ::close(file);
            if (!ok || left > 0)
                return;
        }
        if (!keep)
            return;
    }
}

// ---------------------------------------------------------------------------------------------
// Engine contract

bool plan_launch(const GameProfile &profile, const Server &server, const WebGame &game, Launch &out, std::string &error)
{
    if (server.port() <= 0)
    {
        error = "Der lokale Spieleserver läuft nicht";
        return false;
    }
    if (game.entry.empty())
    {
        error = "Das Spiel hat keine Startseite";
        return false;
    }
    Launch launch;
    launch.url = server.url(game.entry);
    launch.origin = "http://127.0.0.1:" + std::to_string(server.port());
    launch.data_dir = fs::join(profile.saves, "webdata");
    launch.threads = game.threads;
    launch.webgl = game.webgl;
    out = std::move(launch);
    return true;
}

} // namespace akeno::html5
