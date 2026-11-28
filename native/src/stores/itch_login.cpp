// Akeno Gaming Hub - itch.io account connection: OAuth (device grant, PKCE) and the pairing page.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pairing server follows the pattern of PokeMMO Prospero's ROM upload page (GPL-3.0):
// plain BSD sockets, a poll() loop so stopping never hangs, short timeouts and strict
// limits on what a request may contain. It listens only while Akeno's connect screen is
// open, answers only GET /, GET /status and POST /pair, and takes a submission only with the
// one-time PIN shown on the TV (five wrong PINs lock it).
#include "stores/itch_login.hpp"

#include "core/fs.hpp"
#include "core/hash.hpp"
#include "core/json.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"

#include <algorithm>
#include <arpa/inet.h>
#include <cctype>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace akeno::itch
{

// ---------------------------------------------------------------------------------------
// OAuth configuration and helpers

bool valid_client_id(std::string_view id)
{
    if (id.size() < 8 || id.size() > 128)
        return false;
    for (unsigned char c : id)
        if (!std::isalnum(c) && c != '-' && c != '_')
            return false;
    return true;
}

OAuthConfig load_oauth_config(const std::string &path)
{
    OAuthConfig config;
#ifdef AKENO_ITCH_CLIENT_ID
    config.client_id = AKENO_ITCH_CLIENT_ID;
#endif
#ifdef AKENO_ITCH_DEVICE_GRANT
    config.device_grant = true;
#endif
    if (const auto text = fs::read_file(path, 16 * 1024))
    {
        const json::Document doc = json::Document::parse(*text);
        const json::Value root = doc.root();
        if (root.is_object())
        {
            if (!root.str("client_id").empty())
                config.client_id = root.str("client_id");
            config.device_grant = root["device_grant"].boolean(config.device_grant);
            const std::string scope = root.str("scope");
            if (!scope.empty() && scope.size() < 200)
                config.scope = scope;
        }
    }
    if (!valid_client_id(config.client_id))
        config.client_id.clear();
    return config;
}

void random_bytes(std::uint8_t *out, std::size_t size)
{
    std::size_t got = 0;
    const int file = ::open("/dev/urandom", O_RDONLY);
    if (file >= 0)
    {
        while (got < size)
        {
            const ssize_t n = ::read(file, out + got, size - got);
            if (n <= 0)
                break;
            got += static_cast<std::size_t>(n);
        }
        ::close(file);
    }
    if (got == size)
        return;
    // No /dev/urandom in this sandbox: hash what varies (clock, counter, addresses). Weaker,
    // so the pairing page also limits attempts and lives only for minutes.
    static std::atomic<std::uint64_t> counter{0};
    platform::log("[itch] /dev/urandom unavailable, using a time-based seed");
    while (got < size)
    {
        int stack = 0;
        const std::string seed = std::to_string(platform::monotonic_ms()) + ":" + std::to_string(platform::unix_time()) +
                                 ":" + std::to_string(++counter) + ":" +
                                 std::to_string(reinterpret_cast<std::uintptr_t>(&stack)) + ":" +
                                 std::to_string(reinterpret_cast<std::uintptr_t>(out));
        std::uint8_t digest[32];
        from_hex(sha256_hex(seed), digest, 32);
        const std::size_t take = std::min<std::size_t>(32, size - got);
        std::memcpy(out + got, digest, take);
        got += take;
    }
}

std::string base64url(const std::uint8_t *data, std::size_t size)
{
    static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    std::size_t i = 0;
    for (; i + 2 < size; i += 3)
    {
        const unsigned v = data[i] << 16 | data[i + 1] << 8 | data[i + 2];
        out += table[v >> 18 & 63];
        out += table[v >> 12 & 63];
        out += table[v >> 6 & 63];
        out += table[v & 63];
    }
    if (size - i == 1)
    {
        const unsigned v = data[i] << 16;
        out += table[v >> 18 & 63];
        out += table[v >> 12 & 63];
    }
    else if (size - i == 2)
    {
        const unsigned v = data[i] << 16 | data[i + 1] << 8;
        out += table[v >> 18 & 63];
        out += table[v >> 12 & 63];
        out += table[v >> 6 & 63];
    }
    return out;
}

std::string pkce_verifier()
{
    std::uint8_t bytes[32];
    random_bytes(bytes, sizeof bytes);
    return base64url(bytes, sizeof bytes);
}

std::string pkce_challenge(const std::string &verifier)
{
    std::uint8_t digest[32];
    from_hex(sha256_hex(verifier), digest, 32);
    return base64url(digest, 32);
}

std::string one_time_pin()
{
    std::uint8_t bytes[4];
    random_bytes(bytes, sizeof bytes);
    const std::uint32_t value =
        (static_cast<std::uint32_t>(bytes[0]) << 24 | bytes[1] << 16 | bytes[2] << 8 | bytes[3]) % 1000000u;
    char text[8];
    std::snprintf(text, sizeof text, "%06u", static_cast<unsigned>(value));
    return text;
}

std::string form_encode(const std::map<std::string, std::string> &fields)
{
    std::string out;
    for (const auto &[key, value] : fields)
        out += (out.empty() ? "" : "&") + url_encode(key) + "=" + url_encode(value);
    return out;
}

std::string authorize_url(const OAuthConfig &config, const std::string &challenge, const std::string &state)
{
    return "https://itch.io/user/oauth?client_id=" + url_encode(config.client_id) + "&scope=" + url_encode(config.scope) +
           "&redirect_uri=" + url_encode(kOobRedirect) + "&response_type=code&code_challenge=" + url_encode(challenge) +
           "&code_challenge_method=S256&state=" + url_encode(state);
}

namespace
{
std::string oauth_error(const json::Document &doc, const std::string &fallback)
{
    const json::Value root = doc.root();
    std::string text = sanitize_text(root.str("error_description", root.str("error")), 200);
    if (text.empty())
        text = sanitize_text(root["errors"].at(0).str(), 200);
    return text.empty() ? fallback : "itch.io: " + text;
}

bool itch_https(const std::string &url) { return is_https_url(url) && (host_of(url) == "itch.io" || ends_with(host_of(url), ".itch.io")); }
} // namespace

bool parse_device_start(std::string_view text, DeviceStart &out, std::string &error)
{
    const json::Document doc = json::Document::parse(text, 64 * 1024);
    const json::Value root = doc.root();
    out.device_code = root.str("device_code");
    out.user_code = sanitize_text(root.str("user_code"), 32);
    out.verification_uri = root.str("verification_uri");
    out.verification_uri_complete = root.str("verification_uri_complete");
    out.expires_in = static_cast<int>(root["expires_in"].integer(600));
    out.interval = static_cast<int>(std::clamp<std::int64_t>(root["interval"].integer(5), 1, 60));
    if (out.device_code.empty() || out.user_code.empty() || !itch_https(out.verification_uri_complete))
    {
        error = oauth_error(doc, "itch.io lieferte keinen Anmeldecode");
        return false;
    }
    return true;
}

bool parse_device_poll(std::string_view text, DevicePoll &out, std::string &error)
{
    const json::Document doc = json::Document::parse(text, 64 * 1024);
    const json::Value root = doc.root();
    out.status = root.str("status");
    out.code = root.str("code");
    out.interval = static_cast<int>(root["interval"].integer(0));
    static const char *known[] = {"pending", "approved", "denied", "expired", "slow_down"};
    for (const char *k : known)
        if (out.status == k)
            return out.status != "approved" || !out.code.empty();
    error = oauth_error(doc, "itch.io antwortete unerwartet");
    return false;
}

bool parse_token(std::string_view text, std::string &token, std::string &error)
{
    const json::Document doc = json::Document::parse(text, 64 * 1024);
    const json::Value root = doc.root();
    token = root.str("access_token", root["key"].str("key"));
    if (!plausible_key(token))
    {
        token.clear();
        error = oauth_error(doc, "itch.io gab keinen Schlüssel heraus");
        return false;
    }
    return true;
}

bool parse_profile(std::string_view text, std::string &user, std::string &error)
{
    const json::Document doc = json::Document::parse(text, 256 * 1024);
    const json::Value u = doc.root()["user"];
    user = sanitize_text(u.str("display_name", u.str("username")), 80);
    if (user.empty())
        user = sanitize_text(u.str("username"), 80);
    if (!u.is_object() || u["id"].integer(0) <= 0)
    {
        error = oauth_error(doc, "itch.io nannte kein Konto zu diesem Schlüssel");
        return false;
    }
    return true;
}

bool plausible_key(std::string_view key)
{
    if (key.size() < 20 || key.size() > 128)
        return false;
    for (unsigned char c : key)
        if (!std::isalnum(c) && c != '-' && c != '_' && c != '.')
            return false;
    return true;
}

// ---------------------------------------------------------------------------------------
// Pairing requests

std::map<std::string, std::string> parse_form(std::string_view body, std::size_t max_fields)
{
    std::map<std::string, std::string> out;
    const auto decode = [](std::string_view text) {
        std::string value;
        for (std::size_t i = 0; i < text.size(); ++i)
        {
            const char c = text[i];
            if (c == '+')
                value += ' ';
            else if (c == '%' && i + 2 < text.size() && std::isxdigit(static_cast<unsigned char>(text[i + 1])) &&
                     std::isxdigit(static_cast<unsigned char>(text[i + 2])))
            {
                value += static_cast<char>(std::strtol(std::string(text.substr(i + 1, 2)).c_str(), nullptr, 16));
                i += 2;
            }
            else
                value += c;
        }
        return value;
    };
    for (const std::string &pair : split(body, '&'))
    {
        if (out.size() >= max_fields)
            break;
        const std::size_t eq = pair.find('=');
        const std::string key = decode(std::string_view(pair).substr(0, eq));
        const std::string value = eq == std::string::npos ? "" : decode(std::string_view(pair).substr(eq + 1));
        if (!key.empty() && key.size() <= 32 && value.size() <= 512)
            out[key] = value;
    }
    return out;
}

bool parse_http_request(std::string_view raw, HttpRequest &out, bool *complete)
{
    if (complete)
        *complete = false;
    const std::size_t end = raw.find("\r\n\r\n");
    if (end == std::string_view::npos)
        return raw.size() <= 8192; // keep reading while the head may still fit
    if (end > 8192)
        return false;
    const std::string head(raw.substr(0, end));
    const std::size_t line_end = head.find("\r\n");
    const std::string first = head.substr(0, line_end);
    const std::size_t space1 = first.find(' '), space2 = first.find(' ', space1 + 1);
    if (space1 == std::string::npos || space2 == std::string::npos || first.compare(space2 + 1, 5, "HTTP/") != 0)
        return false;
    out.method = first.substr(0, space1);
    out.path = first.substr(space1 + 1, space2 - space1 - 1);
    if ((out.method != "GET" && out.method != "POST" && out.method != "HEAD") || out.path.empty() || out.path[0] != '/' ||
        out.path.size() > 512)
        return false;
    out.content_length = 0;
    std::size_t at = line_end == std::string::npos ? head.size() : line_end + 2;
    while (at < head.size())
    {
        std::size_t next = head.find("\r\n", at);
        if (next == std::string::npos)
            next = head.size();
        const std::string line = head.substr(at, next - at);
        at = next + 2;
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos)
            continue;
        const std::string name = lower(trim(line.substr(0, colon)));
        const std::string value = trim(line.substr(colon + 1));
        if (name == "content-length")
        {
            if (value.empty() || value.size() > 6 || value.find_first_not_of("0123456789") != std::string::npos)
                return false;
            out.content_length = std::strtoul(value.c_str(), nullptr, 10);
            if (out.content_length > 4096)
                return false;
        }
        else if (name == "transfer-encoding")
            return false; // chunked bodies are not accepted
    }
    out.body = std::string(raw.substr(end + 4));
    if (out.body.size() > out.content_length)
        out.body.resize(out.content_length);
    if (complete)
        *complete = out.body.size() >= out.content_length;
    return true;
}

PairingCheck check_pairing(std::string_view body, const std::string &pin, int &failures, PairingSubmission &out,
                           std::string &message)
{
    if (failures >= kPairingAttempts)
    {
        message = "Zu viele falsche PINs. Öffne den Verbindungsbildschirm in Akeno neu.";
        return PairingCheck::Locked;
    }
    if (body.size() > 4096)
    {
        message = "Die Anfrage ist zu groß.";
        return PairingCheck::Invalid;
    }
    const auto form = parse_form(body);
    const auto field = [&](const char *name) {
        const auto it = form.find(name);
        return it == form.end() ? std::string() : trim(it->second);
    };
    // Constant-time PIN comparison.
    const std::string given = field("pin");
    unsigned diff = given.size() != pin.size() || pin.empty();
    for (std::size_t i = 0; i < pin.size(); ++i)
        diff |= static_cast<unsigned char>(i < given.size() ? given[i] : 0) ^ static_cast<unsigned char>(pin[i]);
    if (diff)
    {
        ++failures;
        if (failures >= kPairingAttempts)
        {
            message = "Zu viele falsche PINs. Öffne den Verbindungsbildschirm in Akeno neu.";
            return PairingCheck::Locked;
        }
        message = "Falsche PIN – sie steht auf dem Fernseher (noch " + std::to_string(kPairingAttempts - failures) +
                  " Versuche).";
        return PairingCheck::WrongPin;
    }
    out.kind = field("kind");
    out.value = field("value");
    if (out.kind == "key")
    {
        if (!plausible_key(out.value))
        {
            message = "Das sieht nicht wie ein itch.io-API-Schlüssel aus.";
            return PairingCheck::Invalid;
        }
    }
    else if (out.kind == "code")
    {
        bool ok = out.value.size() >= 8 && out.value.size() <= 256;
        for (unsigned char c : out.value)
            ok &= std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~';
        if (!ok)
        {
            message = "Das sieht nicht wie ein Code von itch.io aus.";
            return PairingCheck::Invalid;
        }
    }
    else
    {
        message = "Unbekannte Anfrage.";
        return PairingCheck::Invalid;
    }
    message = "Angekommen – Akeno prüft das jetzt bei itch.io …";
    return PairingCheck::Accepted;
}

std::string local_ipv4()
{
    // A UDP socket "connected" to a public address reveals the outgoing interface's address;
    // no packet is sent (the same way PokeMMO Prospero finds its upload address).
    const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return {};
    sockaddr_in remote{}, local{};
    remote.sin_family = AF_INET;
    remote.sin_port = htons(53);
    remote.sin_addr.s_addr = htonl(0x01010101u);
    socklen_t length = sizeof local;
    const bool ok = ::connect(fd, reinterpret_cast<sockaddr *>(&remote), sizeof remote) == 0 &&
                    ::getsockname(fd, reinterpret_cast<sockaddr *>(&local), &length) == 0 && local.sin_addr.s_addr;
    ::close(fd);
    if (!ok)
        return {};
    const std::uint32_t a = ntohl(local.sin_addr.s_addr);
    if ((a >> 24) == 127)
        return {};
    char text[20];
    std::snprintf(text, sizeof text, "%u.%u.%u.%u", a >> 24, (a >> 16) & 255, (a >> 8) & 255, a & 255);
    return text;
}

// ---------------------------------------------------------------------------------------
// Pairing server

namespace
{
bool send_all(int fd, std::string_view data)
{
    while (!data.empty())
    {
#ifdef MSG_NOSIGNAL
        const ssize_t sent = ::send(fd, data.data(), data.size(), MSG_NOSIGNAL);
#else
        const ssize_t sent = ::send(fd, data.data(), data.size(), 0);
#endif
        if (sent <= 0)
            return false;
        data.remove_prefix(static_cast<std::size_t>(sent));
    }
    return true;
}

void respond(int fd, int status, const char *reason, const char *type, const std::string &body)
{
    std::string head = "HTTP/1.1 " + std::to_string(status) + " " + reason + "\r\nContent-Type: " + type +
                       "\r\nContent-Length: " + std::to_string(body.size()) +
                       "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\n"
                       "Referrer-Policy: no-referrer\r\nContent-Security-Policy: default-src 'none'; "
                       "style-src 'unsafe-inline'; script-src 'unsafe-inline'; connect-src 'self'; img-src 'none'; "
                       "base-uri 'none'; form-action 'none'\r\nConnection: close\r\n\r\n";
    if (send_all(fd, head))
        send_all(fd, body);
}
} // namespace

bool PairingServer::start(const std::string &page_html, std::string &error)
{
    stop();
    page_ = page_html;
    pin_ = one_time_pin();
    failures_ = 0;
    pending_.reset();
    done_ = false;
    status_ = "Wartet auf deine Eingabe.";
    for (int port = 8090; port < 8100; ++port)
    {
        const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0)
        {
            error = "socket() fehlgeschlagen";
            return false;
        }
        int one = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(static_cast<std::uint16_t>(port));
        address.sin_addr.s_addr = htonl(INADDR_ANY);
        if (::bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0 && ::listen(fd, 4) == 0)
        {
            listener_ = fd;
            port_ = port;
            stopping_ = false;
            thread_ = std::thread([this] { serve(); });
            platform::log("[itch] pairing page listening on port %d", port);
            return true;
        }
        ::close(fd);
    }
    error = "Die Ports 8090 bis 8099 sind belegt";
    return false;
}

void PairingServer::stop()
{
    stopping_ = true;
    if (thread_.joinable())
        thread_.join();
    if (listener_ >= 0)
    {
        ::close(listener_);
        platform::log("[itch] pairing page closed");
    }
    listener_ = -1;
}

std::optional<PairingSubmission> PairingServer::take()
{
    std::lock_guard lock(mutex_);
    auto out = pending_;
    pending_.reset();
    return out;
}

void PairingServer::set_status(const std::string &status, bool done)
{
    std::lock_guard lock(mutex_);
    status_ = status;
    done_ = done;
}

void PairingServer::serve()
{
    while (!stopping_)
    {
        pollfd entry{listener_, POLLIN, 0};
        if (::poll(&entry, 1, 250) <= 0)
            continue;
        const int client = ::accept(listener_, nullptr, nullptr);
        if (client < 0)
            continue;
        handle(client);
        ::close(client);
    }
}

void PairingServer::handle(int client)
{
    timeval timeout{5, 0};
    ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    ::setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
#ifdef SO_NOSIGPIPE
    int one = 1;
    ::setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    std::string raw;
    HttpRequest request;
    bool complete = false;
    char buffer[2048];
    while (!complete && raw.size() < 8192 + 4096 + 4)
    {
        const ssize_t got = ::recv(client, buffer, sizeof buffer, 0);
        if (got <= 0)
            return;
        raw.append(buffer, static_cast<std::size_t>(got));
        if (!parse_http_request(raw, request, &complete))
        {
            respond(client, 400, "Bad Request", "text/plain; charset=utf-8", "bad request");
            return;
        }
    }
    if (!complete)
        return;
    const std::string path = request.path.substr(0, request.path.find('?'));
    if (request.method == "GET" && (path == "/" || path == "/index.html"))
        return respond(client, 200, "OK", "text/html; charset=utf-8", page_);
    if (request.method == "GET" && path == "/status")
    {
        std::lock_guard lock(mutex_);
        return respond(client, 200, "OK", "application/json",
                       "{\"status\":" + json::quote(status_) + ",\"done\":" + (done_ ? "true" : "false") +
                           ",\"locked\":" + (failures_ >= kPairingAttempts ? "true" : "false") + "}");
    }
    if (request.method == "POST" && path == "/pair")
    {
        PairingSubmission submission;
        std::string message;
        PairingCheck check;
        {
            std::lock_guard lock(mutex_);
            check = done_ ? PairingCheck::Invalid : check_pairing(request.body, pin_, failures_, submission, message);
            if (done_)
                message = "Schon verbunden.";
            if (check == PairingCheck::Accepted)
            {
                pending_ = submission;
                status_ = message;
            }
        }
        const int status = check == PairingCheck::Accepted   ? 200
                           : check == PairingCheck::WrongPin ? 403
                           : check == PairingCheck::Locked   ? 429
                                                             : 400;
        platform::log("[itch] pairing submission: HTTP %d", status);
        return respond(client, status, status == 200 ? "OK" : "Refused", "application/json",
                       "{\"ok\":" + std::string(status == 200 ? "true" : "false") + ",\"message\":" + json::quote(message) +
                           "}");
    }
    respond(client, 404, "Not Found", "text/plain; charset=utf-8", "not found");
}

// ---------------------------------------------------------------------------------------
// Connect

namespace
{
std::string html_escape(std::string_view text)
{
    std::string out;
    for (char c : text)
        switch (c)
        {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        default:
            out += c;
        }
    return out;
}

std::string pairing_page(const std::string &authorize)
{
    std::string page =
        "<!doctype html><html lang=de><head><meta charset=utf-8><meta name=viewport "
        "content=\"width=device-width,initial-scale=1\"><title>Akeno · itch.io verbinden</title><style>"
        "body{font-family:system-ui,sans-serif;background:#070a1a;color:#f2f4ff;margin:0;padding:20px}"
        "main{max-width:640px;margin:auto}h1{font-size:24px}h2{font-size:18px;margin:26px 0 0}"
        ".box{background:#111534;border-radius:14px;padding:16px 18px;margin-top:12px}"
        "input{width:100%;box-sizing:border-box;font-size:17px;padding:12px;border-radius:10px;border:1px solid #2a3370;"
        "background:#0b0f28;color:#fff;margin:8px 0}button,a.btn{display:inline-block;background:#8b5cf6;color:#fff;"
        "border:0;border-radius:10px;padding:12px 18px;font-size:16px;text-decoration:none}a{color:#a99bff}"
        "p,label{color:#acb2de;line-height:1.45}#s{margin-top:18px;padding:12px;border-radius:10px;background:#1e2454}"
        "</style></head><body><main><h1>Akeno: itch.io-Konto verbinden</h1>"
        "<p>Diese Seite kommt direkt von deiner PS5 und ist nur erreichbar, solange der Verbindungsbildschirm in "
        "Akeno offen ist. Was du hier eingibst, geht nur an die Konsole; sie prüft es bei itch.io.</p>"
        "<label>PIN vom Fernseher<input id=pin inputmode=numeric maxlength=6 autocomplete=off></label>";
    if (!authorize.empty())
        page += "<h2>Mit itch.io anmelden (ohne Schlüssel)</h2><div class=box><p>1. <a class=btn href=\"" +
                html_escape(authorize) +
                "\" target=_blank rel=\"noopener noreferrer\">Bei itch.io anmelden</a></p><p>2. Nach deiner Zustimmung "
                "zeigt itch.io einen Code. Kopiere ihn hierher – ohne die Konsole ist er wertlos.</p>"
                "<input id=code autocomplete=off autocapitalize=off spellcheck=false placeholder=\"Code von itch.io\">"
                "<button onclick=\"send('code','code')\">Code senden</button></div>";
    page += "<h2>API-Schlüssel einfügen</h2><div class=box><p>1. Öffne <a href=\"https://itch.io/user/settings/api-keys\" "
            "target=_blank rel=\"noopener noreferrer\">itch.io → Einstellungen → API keys</a> und erzeuge einen "
            "Schlüssel (&bdquo;Generate new API key&ldquo;).<br>2. Kopiere ihn hierher.</p>"
            "<input id=key autocomplete=off autocapitalize=off spellcheck=false placeholder=\"API-Schlüssel\">"
            "<button onclick=\"send('key','key')\">Schlüssel senden</button></div><div id=s>Wartet auf deine "
            "Eingabe.</div><script>"
            "const $=i=>document.getElementById(i);const h=new URLSearchParams(location.hash.slice(1));"
            "if(h.get('pin'))$('pin').value=h.get('pin');"
            "async function send(k,f){const b=new URLSearchParams({pin:$('pin').value.trim(),kind:k,value:$(f).value.trim()});"
            "try{const r=await fetch('/pair',{method:'POST',body:b});const j=await r.json();$('s').textContent=j.message;"
            "if(r.ok)poll();}catch(e){$('s').textContent='Die Konsole antwortet nicht – ist der Bildschirm noch offen?';}}"
            "async function poll(){for(let i=0;i<120;i++){await new Promise(r=>setTimeout(r,1500));"
            "try{const j=await(await fetch('/status')).json();$('s').textContent=j.status;if(j.done)return;}"
            "catch(e){return;}}}</script></main></body></html>";
    return page;
}
} // namespace

void Connect::start(Mode mode)
{
    stop();
    {
        std::lock_guard lock(mutex_);
        stopping_ = false;
        key_.reset();
        state_ = State();
        state_.mode = mode;
        state_.phase = Phase::Starting;
        state_.message = "Wird vorbereitet …";
    }
    thread_ = std::thread([this, mode] { mode == Mode::Pairing ? run_pairing() : run_device(); });
}

void Connect::stop()
{
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable())
        thread_.join();
    server_.stop();
}

Connect::State Connect::state() const
{
    std::lock_guard lock(mutex_);
    State s = state_;
    const std::uint64_t now = platform::monotonic_ms();
    s.seconds_left = deadline_ > now ? static_cast<int>((deadline_ - now) / 1000) : 0;
    return s;
}

std::optional<std::string> Connect::take_key()
{
    std::lock_guard lock(mutex_);
    auto key = key_;
    key_.reset();
    return key;
}

void Connect::set(Phase phase, const std::string &message)
{
    std::lock_guard lock(mutex_);
    state_.phase = phase;
    state_.message = message;
}

bool Connect::wait(int ms)
{
    std::unique_lock lock(mutex_);
    wake_.wait_for(lock, std::chrono::milliseconds(ms), [&] { return stopping_; });
    return !stopping_;
}

bool Connect::verify(const std::string &key)
{
    const net::Response r = http_.get("https://api.itch.io/profile", 256 * 1024, nullptr,
                                      {{"Authorization", "Bearer " + key}, {"Accept", "application/vnd.itch.v2"}});
    std::string user, error;
    if (r.ok() && parse_profile(r.body, user, error))
    {
        std::lock_guard lock(mutex_);
        key_ = key;
        state_.user = user;
        return true;
    }
    set(Phase::Waiting, r.status == 401 || r.status == 403 ? "itch.io lehnt diesen Schlüssel ab."
                        : !r.error.empty()                ? "itch.io ist nicht erreichbar: " + r.error
                        : !error.empty()                  ? error
                                                          : "itch.io antwortete mit HTTP " + std::to_string(r.status));
    return false;
}

bool Connect::exchange(const std::string &code, const std::string &redirect, std::string &token)
{
    const std::string form = form_encode({{"grant_type", "authorization_code"},
                                          {"code", code},
                                          {"code_verifier", verifier_},
                                          {"redirect_uri", redirect},
                                          {"client_id", config_.client_id},
                                          {"device_info", std::string("Akeno Gaming Hub ") + platform::name()}});
    const net::Response r = http_.post("https://api.itch.io/oauth/token", form);
    std::string error;
    if (r.ok() && parse_token(r.body, token, error))
        return true;
    if (error.empty())
        error = !r.error.empty() ? r.error : json::Document::parse(r.body).root().str("error") == "invalid_grant"
                                                 ? "Der Code ist abgelaufen oder schon benutzt"
                                                 : "itch.io antwortete mit HTTP " + std::to_string(r.status);
    set(Phase::Waiting, "Anmeldung nicht abgeschlossen: " + error);
    return false;
}

void Connect::run_pairing()
{
    verifier_ = pkce_verifier();
    std::uint8_t state_bytes[12];
    random_bytes(state_bytes, sizeof state_bytes);
    const std::string authorize =
        config_.configured() ? authorize_url(config_, pkce_challenge(verifier_), base64url(state_bytes, 12)) : "";
    std::string error;
    const std::string ip = local_ipv4();
    if (ip.empty())
        return set(Phase::Failed, "Die Konsole hat keine Adresse im lokalen Netz. Ist sie per WLAN oder LAN verbunden?");
    if (!server_.start(pairing_page(authorize), error))
        return set(Phase::Failed, "Die Verbindungsseite konnte nicht starten: " + error);
    {
        std::lock_guard lock(mutex_);
        state_.qr = "http://" + ip + ":" + std::to_string(server_.port()) + "/#pin=" + server_.pin();
        state_.pin = server_.pin();
        state_.phase = Phase::Waiting;
        state_.message = config_.configured()
                             ? "Scanne den QR-Code mit dem Handy (im selben Netz). Dort meldest du dich bei itch.io an "
                               "oder fügst einen API-Schlüssel ein."
                             : "Scanne den QR-Code mit dem Handy (im selben Netz) und füge dort deinen itch.io-API-"
                               "Schlüssel ein.";
        deadline_ = platform::monotonic_ms() + 10 * 60 * 1000;
    }
    while (wait(250))
    {
        if (platform::monotonic_ms() > deadline_)
            return set(Phase::Failed, "Zeit abgelaufen – die Verbindungsseite ist geschlossen.");
        if (server_.locked())
            return set(Phase::Failed, "Zu viele falsche PINs – die Verbindungsseite ist gesperrt.");
        const auto submission = server_.take();
        if (!submission)
            continue;
        set(Phase::Checking, "Wird bei itch.io geprüft …");
        std::string key = submission->value;
        bool ok = true;
        if (submission->kind == "code")
            ok = config_.configured() && exchange(submission->value, kOobRedirect, key);
        if (ok && verify(key))
        {
            std::string user;
            {
                std::lock_guard lock(mutex_);
                user = state_.user;
            }
            server_.set_status("Verbunden als " + user + ". Du kannst diese Seite schließen.", true);
            set(Phase::Done, "Verbunden als " + user + ".");
            wait(4000); // the page asks for the result once more
            server_.stop();
            return;
        }
        server_.set_status(state().message, false);
    }
}

void Connect::run_device()
{
    if (!config_.configured() || !config_.device_grant)
        return set(Phase::Failed, "Der QR-Code-Login von itch.io braucht eine OAuth-App, die itch.io dafür freigeschaltet "
                                  "hat (siehe docs/stores/itch.md). Bis dahin: „Mit dem Handy verbinden“.");
    verifier_ = pkce_verifier();
    const net::Response r = http_.post("https://api.itch.io/oauth/device",
                                       form_encode({{"client_id", config_.client_id},
                                                    {"scope", config_.scope},
                                                    {"code_challenge", pkce_challenge(verifier_)},
                                                    {"code_challenge_method", "S256"}}));
    DeviceStart start;
    std::string error;
    if (r.status == 404)
        return set(Phase::Failed, "itch.io kennt diese Client-ID nicht oder hat sie nicht für den QR-Code-Login "
                                  "freigeschaltet.");
    if (r.status == 429)
        return set(Phase::Failed, "Zu viele Anmeldeversuche – bitte in einigen Minuten erneut.");
    if (!r.ok() || !parse_device_start(r.body, start, error))
        return set(Phase::Failed, !r.error.empty() ? r.error : error.empty() ? "HTTP " + std::to_string(r.status) : error);
    {
        std::lock_guard lock(mutex_);
        state_.qr = start.verification_uri_complete;
        state_.user_code = start.user_code;
        state_.phase = Phase::Waiting;
        state_.message = "Scanne den QR-Code mit dem Handy und bestätige auf itch.io den Code " + start.user_code + ".";
        deadline_ = platform::monotonic_ms() + static_cast<std::uint64_t>(std::max(60, start.expires_in)) * 1000;
    }
    int interval = start.interval;
    while (wait(interval * 1000))
    {
        if (platform::monotonic_ms() > deadline_)
            return set(Phase::Failed, "Der Anmeldecode ist abgelaufen – bitte neu starten.");
        const net::Response p = http_.post(
            "https://api.itch.io/oauth/device/poll",
            form_encode({{"client_id", config_.client_id}, {"device_code", start.device_code}}));
        DevicePoll poll;
        if (p.status == 429)
        {
            interval = std::min(interval * 2, 60); // itch.io: wait longer, e.g. double the interval
            continue;
        }
        if (!p.ok() || !parse_device_poll(p.body, poll, error))
            continue; // a network hiccup: ask again after the interval
        if (poll.interval > 0)
            interval = std::clamp(poll.interval, 1, 60);
        if (poll.status == "slow_down")
            interval = std::min(interval * 2, 60);
        else if (poll.status == "denied")
            return set(Phase::Failed, "Die Anmeldung wurde auf itch.io abgelehnt.");
        else if (poll.status == "expired")
            return set(Phase::Failed, "Der Anmeldecode ist abgelaufen – bitte neu starten.");
        else if (poll.status == "approved")
        {
            set(Phase::Checking, "Bestätigt – Akeno holt den Schlüssel …");
            std::string token;
            if (exchange(poll.code, kPollRedirect, token) && verify(token))
            {
                std::lock_guard lock(mutex_);
                state_.phase = Phase::Done;
                state_.message = "Verbunden als " + state_.user + ".";
                return;
            }
            std::lock_guard lock(mutex_);
            state_.phase = Phase::Failed;
            return;
        }
    }
}

} // namespace akeno::itch
