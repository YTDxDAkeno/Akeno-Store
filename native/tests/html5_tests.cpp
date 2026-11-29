// Akeno Gaming Hub - host tests for the HTML5 runtime's offline game server (runtime/html5.cpp):
// real HTTP requests over the loopback interface.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"
#include "runtime/html5.hpp"
#include "runtime/runtimes.hpp"

#include <arpa/inet.h>
#include <cstdio>
#include <cstdlib>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

using namespace akeno;

static int failures = 0, checks = 0;
#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        ++checks;                                                                                                      \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            ++failures;                                                                                                \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                  \
        }                                                                                                              \
    } while (0)

static const std::string kBase = "/tmp/akeno-html5-tests-" + std::to_string(::getpid());

static std::string make_dir(const std::string &name)
{
    const std::string dir = fs::join(kBase, name);
    fs::remove_tree(dir);
    fs::make_dirs(dir);
    return dir;
}

static int connect_to(int port)
{
    const int s = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(static_cast<std::uint16_t>(port));
    timeval timeout{5, 0};
    ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    if (::connect(s, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0)
    {
        ::close(s);
        return -1;
    }
    return s;
}

struct Reply
{
    int status = 0;
    std::string head, body;
};

// Reads one response (Content-Length framed) from `s`.
// `carry` holds bytes already received past the previous reply on the same connection
// (a keep-alive server may deliver two replies in one recv).
static Reply read_reply(int s, std::string &carry, bool head_only = false)
{
    Reply r;
    std::string data = std::move(carry);
    carry.clear();
    char chunk[8192];
    std::size_t end;
    while ((end = data.find("\r\n\r\n")) == std::string::npos)
    {
        const ssize_t got = ::recv(s, chunk, sizeof chunk, 0);
        if (got <= 0)
            return r;
        data.append(chunk, static_cast<std::size_t>(got));
    }
    r.head = data.substr(0, end + 2);
    data.erase(0, end + 4);
    r.status = std::atoi(r.head.c_str() + 9);
    std::size_t length = 0;
    const std::string folded = lower(r.head);
    if (const std::size_t at = folded.find("content-length:"); at != std::string::npos)
        length = std::strtoull(r.head.c_str() + at + 15, nullptr, 10);
    if (head_only)
        length = 0;
    while (data.size() < length)
    {
        const ssize_t got = ::recv(s, chunk, sizeof chunk, 0);
        if (got <= 0)
            break;
        data.append(chunk, static_cast<std::size_t>(got));
    }
    r.body = data.substr(0, length);
    if (data.size() > length)
        carry = data.substr(length);
    return r;
}

static Reply read_reply(int s, bool head_only = false)
{
    std::string carry;
    return read_reply(s, carry, head_only);
}

static Reply request(int port, const std::string &text, bool head_only = false)
{
    const int s = connect_to(port);
    if (s < 0)
        return {};
    ::send(s, text.data(), text.size(), 0);
    Reply r = read_reply(s, head_only);
    ::close(s);
    return r;
}

static Reply get(const html5::Server &server, const std::string &path, const std::string &extra = "")
{
    return request(server.port(), "GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n" + extra + "\r\n");
}

static bool has_header(const Reply &r, const std::string &line) { return contains_folded(r.head, line); }

static void test_pure()
{
    CHECK(std::string(html5::mime_type("game.WASM")) == "application/wasm");
    CHECK(starts_with(html5::mime_type("a/index.html"), "text/html"));
    CHECK(starts_with(html5::mime_type("rpg_core.js"), "text/javascript"));
    CHECK(std::string(html5::mime_type("bgm.ogg")) == "audio/ogg");
    CHECK(std::string(html5::mime_type("x.unknown")) == "application/octet-stream");

    std::uint64_t a = 0, b = 0;
    CHECK(html5::parse_range("", 100, a, b) == html5::Range::None);
    CHECK(html5::parse_range("bytes=0-9", 100, a, b) == html5::Range::Ok && a == 0 && b == 9);
    CHECK(html5::parse_range("bytes=90-", 100, a, b) == html5::Range::Ok && a == 90 && b == 99);
    CHECK(html5::parse_range("bytes=-10", 100, a, b) == html5::Range::Ok && a == 90 && b == 99);
    CHECK(html5::parse_range("bytes=-500", 100, a, b) == html5::Range::Ok && a == 0 && b == 99);
    CHECK(html5::parse_range("bytes=50-5000", 100, a, b) == html5::Range::Ok && a == 50 && b == 99);
    CHECK(html5::parse_range("bytes=100-", 100, a, b) == html5::Range::Invalid);
    CHECK(html5::parse_range("bytes=9-3", 100, a, b) == html5::Range::Invalid);
    CHECK(html5::parse_range("bytes=x-3", 100, a, b) == html5::Range::Invalid);
    CHECK(html5::parse_range("bytes=0-1,5-6", 100, a, b) == html5::Range::None);
    CHECK(html5::parse_range("items=0-1", 100, a, b) == html5::Range::None);

    const std::string root = make_dir("resolve");
    fs::make_dirs(fs::join(root, "js"));
    fs::make_dirs(fs::join(root, ".git"));
    fs::write_atomic(fs::join(root, "index.html"), "<html>");
    fs::write_atomic(fs::join(root, "js/a b.js"), "x");
    fs::write_atomic(fs::join(root, ".git/config"), "secret");
    fs::write_atomic(fs::join(kBase, "outside.txt"), "outside");
    std::string path;
    int status = 0;
    CHECK(html5::resolve_target(root, "tok", "/tok/", path, status) && path == fs::join(root, "index.html"));
    CHECK(html5::resolve_target(root, "tok", "/tok", path, status) && status == 200);
    CHECK(html5::resolve_target(root, "tok", "/tok/js/a%20b.js?v=3#x", path, status) && path == fs::join(root, "js/a b.js"));
    CHECK(!html5::resolve_target(root, "tok", "/other/index.html", path, status) && status == 404);
    CHECK(!html5::resolve_target(root, "tok", "/tok/../outside.txt", path, status) && status == 403);
    CHECK(!html5::resolve_target(root, "tok", "/tok/js/%2e%2e/%2e%2e/outside.txt", path, status) && status == 403);
    CHECK(!html5::resolve_target(root, "tok", "/tok/.git/config", path, status) && status == 403);
    CHECK(!html5::resolve_target(root, "tok", "/tok/a%00.html", path, status) && status == 403);
    CHECK(!html5::resolve_target(root, "tok", "/tok/js%5c..%5c..%5coutside.txt", path, status) && status == 403);
    CHECK(!html5::resolve_target(root, "tok", "/tok/missing.js", path, status) && status == 404);
    CHECK(!html5::resolve_target(root, "tok", "/tok/%zz", path, status) && status == 404);
}

static void test_inspect()
{
    html5::WebGame g;
    std::string error;
    const std::string mv = make_dir("mv");
    fs::make_dirs(fs::join(mv, "www/js"));
    fs::write_atomic(fs::join(mv, "www/index.html"), "<html>");
    fs::write_atomic(fs::join(mv, "www/js/rpg_core.js"), "//");
    CHECK(html5::inspect_game(mv, g, error) && g.entry == "www/index.html" && g.engine == "rpgmakermv");
    // The runtime detection agrees: an RPG Maker MV folder goes to the html5 runtime.
    CHECK(detect_game(mv).runtime == "html5");

    const std::string godot = make_dir("godot");
    fs::write_atomic(fs::join(godot, "index.html"),
                     "<html><script src=\"game.js\"></script><script>const GODOT_CONFIG = {\"threads\":true};"
                     "if (!window.crossOriginIsolated) {} const engine = new Engine(GODOT_CONFIG); engine.startGame();</script>");
    CHECK(html5::inspect_game(godot, g, error) && g.engine == "godot" && g.threads && g.webgl);

    const std::string unity = make_dir("unity");
    fs::make_dirs(fs::join(unity, "Game"));
    fs::write_atomic(fs::join(unity, "Game/index.html"), "<html><script>createUnityInstance(canvas, config)</script>");
    CHECK(html5::inspect_game(unity, g, error) && g.entry == "Game/index.html" && g.engine == "unity");

    const std::string plain = make_dir("plain");
    fs::write_atomic(fs::join(plain, "spiel.html"), "<html><canvas></canvas>");
    CHECK(html5::inspect_game(plain, g, error) && g.entry == "spiel.html" && g.engine == "html5" && !g.threads);

    const std::string empty = make_dir("empty");
    CHECK(!html5::inspect_game(empty, g, error) && contains_folded(error, "index.html"));
}

static void test_server()
{
    const std::string root = make_dir("serve");
    fs::make_dirs(fs::join(root, "Build"));
    std::string big;
    for (int i = 0; i < 300000; ++i)
        big += static_cast<char>('a' + i % 26);
    fs::write_atomic(fs::join(root, "index.html"), "<html>start</html>");
    fs::write_atomic(fs::join(root, "audio.ogg"), big);
    fs::write_atomic(fs::join(root, "Build/game.wasm.br"), "BROTLI");
    fs::write_atomic(fs::join(root, "Build/game.wasm"), "\0asm");

    html5::Server server;
    std::string error;
    CHECK(server.start(root, error));
    CHECK(server.port() > 0 && server.token().size() == 20);
    CHECK(starts_with(server.url("index.html"), "http://127.0.0.1:"));
    const std::string t = "/" + server.token() + "/";

    Reply r = get(server, t);
    CHECK(r.status == 200 && r.body == "<html>start</html>");
    CHECK(has_header(r, "content-type: text/html"));
    CHECK(has_header(r, "cross-origin-opener-policy: same-origin"));
    CHECK(has_header(r, "cross-origin-embedder-policy: require-corp"));
    CHECK(has_header(r, "accept-ranges: bytes"));

    r = get(server, t + "audio.ogg");
    CHECK(r.status == 200 && r.body.size() == big.size() && r.body == big);
    r = get(server, t + "audio.ogg", "Range: bytes=100-199\r\n");
    CHECK(r.status == 206 && r.body == big.substr(100, 100));
    CHECK(has_header(r, "content-range: bytes 100-199/300000"));
    r = get(server, t + "audio.ogg", "Range: bytes=999999-\r\n");
    CHECK(r.status == 416 && has_header(r, "content-range: bytes */300000"));

    r = get(server, t + "Build/game.wasm.br");
    CHECK(r.status == 200 && r.body == "BROTLI");
    CHECK(has_header(r, "content-encoding: br") && has_header(r, "content-type: application/wasm"));

    CHECK(get(server, "/wrongtoken/index.html").status == 404);
    CHECK(get(server, t + "../../etc/passwd").status == 403);
    CHECK(get(server, t + "nothing.js").status == 404);
    CHECK(request(server.port(), "POST " + t + " HTTP/1.1\r\nContent-Length: 0\r\n\r\n").status == 405);
    CHECK(request(server.port(), "garbage\r\n\r\n").status == 400);
    r = request(server.port(), "HEAD " + t + "audio.ogg HTTP/1.1\r\nConnection: close\r\n\r\n", true);
    CHECK(r.status == 200 && has_header(r, "content-length: 300000"));

    // Keep-alive: two requests on one connection.
    const int s = connect_to(server.port());
    const std::string two = "GET " + t + "index.html HTTP/1.1\r\nHost: x\r\n\r\nGET " + t +
                            "audio.ogg HTTP/1.1\r\nRange: bytes=0-4\r\nConnection: close\r\n\r\n";
    ::send(s, two.data(), two.size(), 0);
    std::string carry;
    const Reply first = read_reply(s, carry);
    const Reply second = read_reply(s, carry);
    ::close(s);
    CHECK(first.status == 200 && first.body == "<html>start</html>" && has_header(first, "connection: keep-alive"));
    CHECK(second.status == 206 && second.body == "abcde");
    CHECK(server.requests() >= 12);

    // The engine contract.
    GameProfile p;
    p.id = "webspiel";
    p.title = "Web";
    p.runtime = "html5";
    p.folder = root;
    p.saves = fs::join(kBase, "saves");
    html5::WebGame game;
    CHECK(html5::inspect_game(root, game, error));
    html5::Launch launch;
    CHECK(html5::plan_launch(p, server, game, launch, error));
    CHECK(launch.url == server.url("index.html") && launch.fullscreen && launch.offline && launch.gamepad);
    CHECK(launch.data_dir == fs::join(p.saves, "webdata"));
    CHECK(launch.origin == "http://127.0.0.1:" + std::to_string(server.port()));

    const int port = server.port();
    server.stop();
    CHECK(connect_to(port) < 0);
    CHECK(!server.start(fs::join(kBase, "missing"), error));

    // html5 is Integrated exactly when the page runtime is built in (HTML5=1 / AKENO_HTML5=1).
    const RuntimeInfo *info = runtime_by_id("html5");
#ifdef AKENO_WITH_HTML5
    CHECK(info && info->state == RuntimeState::Integrated);
#else
    CHECK(info && info->state == RuntimeState::Planned);
#endif
}

int main()
{
    setenv("AKENO_DATA_DIR", (kBase + "/data").c_str(), 1);
    platform::init();
    test_pure();
    test_inspect();
    test_server();
    fs::remove_tree(kBase);
    std::printf("html5: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
