// Akeno Gaming Hub - the HTML5 runtime's game side: offline game server and the engine contract.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// An HTML5 game installed in Akeno's library (<data>/library/<id>/game) is served by Akeno itself
// over HTTP on the loopback interface (127.0.0.1, a port the system picks, a random path prefix
// per launch), never from the internet. A loopback origin, unlike file://, gives the game what
// web exports expect from a web server: fetch()/XHR of its own files, WebAssembly streaming
// compilation (application/wasm), byte ranges for audio and video, pre-compressed Unity files
// (Content-Encoding), and cross-origin isolation (COOP/COEP) for SharedArrayBuffer, which
// threaded Godot 4 and Emscripten exports need.
//
// The page itself is shown by a web engine without any browser interface (Html5Engine below).
// No engine is built into Akeno yet: both PS5 WebKit ports link WebKit statically into their
// own eboot and run its WebProcess/NetworkProcess as a payload ELF of the same build, started
// through the ELF loader on 127.0.0.1:9021. See docs/runtimes/html5.md.
#pragma once

#include "play/library.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace akeno::html5
{

// ---- what the game is --------------------------------------------------------------------------

struct WebGame
{
    std::string entry;      // page relative to the game folder ("index.html", "www/index.html")
    std::string engine;     // "rpgmakermv", "rpgmakermz", "godot", "unity", "construct", "phaser", "html5"
    std::string engine_name; // German/plain name for the UI
    bool threads = false;   // needs SharedArrayBuffer (cross-origin isolation)
    bool webgl = false;     // the engine draws with WebGL
};
// Reads only the folder layout and the first bytes of the entry page.
bool inspect_game(const std::string &folder, WebGame &out, std::string &error);

// ---- serving ---------------------------------------------------------------------------------------

const char *mime_type(const std::string &name);

// The file a request target names below `root`: "/<token>/a/b.js?x=1" -> "<root>/a/b.js".
// Percent-decoded; "" or a folder means its index.html. False (status 403 or 404) for another
// token, NUL bytes, backslashes, ".." above the root, hidden names (".git") or a missing file.
bool resolve_target(const std::string &root, const std::string &token, const std::string &target,
                    std::string &path, int &status);

// "bytes=a-b", "bytes=a-", "bytes=-n" of a file of `size` bytes. Ok: [first, last] inclusive.
enum class Range
{
    None,     // no Range header or not "bytes=" (serve the whole file)
    Ok,
    Invalid,  // 416 Range Not Satisfiable
};
Range parse_range(const std::string &header, std::uint64_t size, std::uint64_t &first, std::uint64_t &last);

// One response head for a file; `encoding` is "br"/"gzip" for pre-compressed files.
std::string response_head(int status, const std::string &type, const std::string &encoding, std::uint64_t length,
                          std::uint64_t first, std::uint64_t last, std::uint64_t size, bool keep_alive);

// The loopback server. One accept thread, one thread per connection (at most 32), keep-alive.
class Server
{
  public:
    Server() = default;
    ~Server();
    Server(const Server &) = delete;
    Server &operator=(const Server &) = delete;

    // Serves `root` on 127.0.0.1. False with `error` (German).
    bool start(const std::string &root, std::string &error);
    void stop();
    int port() const { return port_; }
    const std::string &token() const { return token_; }
    // http://127.0.0.1:<port>/<token>/<relative>
    std::string url(const std::string &relative) const;
    std::uint64_t requests() const { return requests_.load(); }

  private:
    void accept_loop();
    void serve(int client);

    std::string root_, token_;
    int listener_ = -1, port_ = 0;
    std::thread acceptor_;
    std::atomic<bool> running_{false};
    std::atomic<int> connections_{0};
    std::atomic<std::uint64_t> requests_{0};
};

// ---- what the engine must do -------------------------------------------------------------------------

// How the play mode shows one game. A backend implements Html5Engine for it.
struct Launch
{
    std::string url;            // the entry page on the loopback server
    std::string origin;         // http://127.0.0.1:<port>: the only origin the page may load from
    std::string data_dir;       // <saves>/webdata: localStorage, IndexedDB, cache of this game only
    int width = 1920, height = 1080;
    bool fullscreen = true;     // no browser interface: no address bar, tabs, menus, pointer
    bool gamepad = true;        // Gamepad API backed by the DualSense (standard mapping)
    bool autoplay = true;       // audio starts without a user gesture (games have no "click to start")
    bool offline = true;        // every request to another origin is refused (content rule)
    bool threads = false;       // cross-origin isolation is on (the server always sends COOP/COEP)
    bool webgl = false;
    std::string user_agent_suffix = "AkenoGamingHub/1";
};
bool plan_launch(const GameProfile &profile, const Server &server, const WebGame &game, Launch &out, std::string &error);

class Html5Engine
{
  public:
    virtual ~Html5Engine() = default;
    // Creates the view full screen and loads launch.url. False with `error` (German).
    virtual bool open(const Launch &launch, std::string &error) = 0;
    // Runs until the page calls window.close(), the player holds the PS button menu "Beenden",
    // or the engine's processes end. Returns 0, or -1 with `error`.
    virtual int run(std::string &error) = 0;
};

} // namespace akeno::html5
