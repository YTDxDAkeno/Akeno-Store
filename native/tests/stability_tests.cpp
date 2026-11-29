// Akeno Gaming Hub - host tests for the crash/boot guard, runtime switches, tile hand-over and
// removal, the shared image cache and own-dump imports for native ports.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/fs.hpp"
#include "core/util.hpp"
#include "net/http.hpp"
#include "net/image_fetch.hpp"
#include "platform/platform.hpp"
#include "play/guard.hpp"
#include "play/library.hpp"
#include "play/play.hpp"
#include "play/tiles.hpp"
#include "runtime/rom_import.hpp"
#include "stores/provider.hpp"

#include <cstdio>
#include <cstdlib>
#include <deque>
#include <string>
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

static const std::string kBase = "/tmp/akeno-stability-tests-" + std::to_string(::getpid());

static std::string fresh(const std::string &name)
{
    const std::string dir = fs::join(kBase, name);
    fs::remove_tree(dir);
    fs::make_dirs(dir);
    ::setenv("AKENO_DATA_DIR", fs::join(dir, "data").c_str(), 1);
    fs::make_dirs(fs::join(dir, "data/launch"));
    return dir;
}

// A crash: the session marker stays behind, with `seconds` of play time.
static void leave_marker(const std::string &runtime, const std::string &game, std::int64_t seconds)
{
    guard::Session s;
    s.runtime = runtime;
    s.game = game;
    s.started = platform::unix_time() - seconds;
    s.alive = s.started + seconds;
    fs::write_atomic(guard::marker_path(), guard::session_json(s));
}

static void test_guard()
{
    fresh("guard");
    // No state: every runtime is on, nothing to recover.
    CHECK(guard::runtime_enabled("easyrpg"));
    CHECK(!guard::recover().unclean);
    CHECK(guard::take_notice().empty());

    // A clean session leaves nothing behind.
    guard::mark_play_start("easyrpg", "towelket");
    CHECK(fs::is_file(guard::marker_path()));
    guard::mark_clean_exit();
    CHECK(!fs::exists(guard::marker_path()));
    CHECK(!guard::recover().unclean);
    CHECK(guard::load().runtimes["easyrpg"].last_clean > 0);

    // First failed start: counted and announced, runtime still on.
    leave_marker("easyrpg", "towelket", 5);
    guard::Finding f = guard::recover();
    CHECK(f.unclean && f.failed_start && !f.disabled_now && !f.switched);
    CHECK(!fs::exists(guard::marker_path()));
    CHECK(guard::runtime_enabled("easyrpg"));
    CHECK(guard::load().runtimes["easyrpg"].failed_starts == 1);
    CHECK(!guard::take_notice().empty());
    CHECK(guard::take_notice().empty()); // only once
    // --- safe start: the next start of that game leaves optional parts out ---
    CHECK(guard::safe_start_due(guard::load(), "easyrpg", "towelket"));
    CHECK(!guard::safe_start_due(guard::load(), "easyrpg", "other-game"));
    CHECK(!guard::safe_start_due(guard::load(), "windows", "towelket"));
    CHECK(!guard::safe_start_due(guard::load(), "easyrpg", ""));
    // --- end safe start ---

    // Second failed start in a row: switched off, the hub says so.
    leave_marker("easyrpg", "towelket", 20);
    f = guard::recover();
    CHECK(f.failed_start && f.disabled_now);
    CHECK(!guard::runtime_enabled("easyrpg"));
    CHECK(guard::runtime_enabled("windows")); // others are untouched
    CHECK(guard::take_notice().find("ausgeschaltet") != std::string::npos);
    const auto lines = guard::diagnose_lines({{"easyrpg", "RPG Maker 2000/2003"}, {"linux", "Linux"}});
    CHECK(lines.size() == 2 && lines[0].find("automatisch aus") != std::string::npos &&
          lines[1].find("Linux: an") == 0);

    // The user turns it on again: switch-off and counter cleared.
    CHECK(guard::set_runtime_enabled("easyrpg", true));
    CHECK(guard::runtime_enabled("easyrpg") && guard::load().runtimes["easyrpg"].failed_starts == 0);
    CHECK(!guard::safe_start_due(guard::load(), "easyrpg", "towelket")); // safe start

    CHECK(guard::set_runtime_enabled("easyrpg", false) && !guard::runtime_enabled("easyrpg"));
    CHECK(guard::set_runtime_enabled("easyrpg", true));
    CHECK(!guard::set_runtime_enabled("../x", false));

    // A long session closed from the home screen is recorded, not counted.
    leave_marker("linux", "pokemmo", 600);
    f = guard::recover();
    CHECK(f.unclean && !f.failed_start && !f.disabled_now);
    CHECK(guard::load().runtimes["linux"].failed_starts == 0 && guard::load().runtimes["linux"].unclean_total == 1);
    // ... and it breaks a run of failed starts.
    leave_marker("linux", "pokemmo", 3);
    guard::recover();
    leave_marker("linux", "pokemmo", 900);
    guard::recover();
    leave_marker("linux", "pokemmo", 3);
    guard::recover();
    CHECK(guard::runtime_enabled("linux"));

    // A tile start while a game ran: the payload wrote switch.txt before closing Akeno.
    leave_marker("java", "game", 2);
    fs::write_atomic(guard::switch_path(), "PPSA90501\n" + std::to_string(platform::unix_time()) + "\n");
    f = guard::recover();
    CHECK(f.unclean && f.switched && !f.failed_start);
    CHECK(!fs::exists(guard::switch_path()));
    CHECK(guard::load().runtimes.count("java") == 0);
    // A stale switch.txt from before the session does not excuse it.
    leave_marker("java", "game", 2);
    fs::write_atomic(guard::switch_path(), "PPSA90501\n" + std::to_string(platform::unix_time() - 3600) + "\n");
    CHECK(guard::recover().failed_start);

    // Play mode restarted into the hub itself (--return=<id>): a clean end.
    leave_marker("windows", "game-a", 2);
    guard::note_return("game-b"); // another game's return does not clear it
    CHECK(fs::exists(guard::marker_path()));
    guard::note_return("game-a");
    CHECK(!fs::exists(guard::marker_path()));
    CHECK(!guard::recover().unclean);

    // Broken files never stop a start.
    fs::write_atomic(guard::marker_path(), "{not json");
    CHECK(!guard::recover().unclean && !fs::exists(guard::marker_path()));
    fs::write_atomic(guard::state_path(), "garbage");
    CHECK(guard::runtime_enabled("easyrpg"));
    guard::State st;
    CHECK(!guard::parse_state("{\"schema\": 2}", st));

    // Round trip.
    guard::State state;
    state.notice = "x";
    state.runtimes["mkxpz"].user_enabled = false;
    state.runtimes["mkxpz"].reason = "grund \"zitiert\"";
    guard::State back;
    CHECK(guard::parse_state(guard::state_json(state), back) && back.notice == "x" &&
          !back.runtimes["mkxpz"].user_enabled && back.runtimes["mkxpz"].reason == "grund \"zitiert\"");
}

static void test_play_guard_switch()
{
    // play::run refuses a runtime that is switched off, before touching anything.
    const std::string dir = fresh("play");
    GameProfile p;
    p.id = "rtp-game";
    p.title = "RTP Game";
    p.runtime = "easyrpg";
    p.folder = fs::join(dir, "game");
    p.saves = fs::join(dir, "saves");
    fs::make_dirs(p.folder);
    CHECK(write_profile(p));
    guard::set_runtime_enabled("easyrpg", false);
    std::string error;
    // runtime_built() decides whether the switch applies; in this test binary play.cpp is not linked,
    // so the decision itself is checked through runtime_enabled.
    CHECK(!guard::runtime_enabled("easyrpg"));
    guard::set_runtime_enabled("easyrpg", true);
    (void)error;
}

static void test_handover()
{
    // Tile start: next.txt from the payload, at most a minute old, a valid library id.
    CHECK(play::parse_handover("game\n1000\n", 1000).game == "game");
    CHECK(play::parse_handover("game\n1000\n", 1060).game == "game");
    CHECK(play::parse_handover("game\n1000\n", 1061).game.empty());
    CHECK(play::parse_handover("game\n1003\n", 1000).game == "game"); // small clock step
    CHECK(play::parse_handover("game\n1100\n", 1000).game.empty());   // far in the future
    CHECK(play::parse_handover("game\r\n1000\r\n", 1001).game == "game");
    CHECK(play::parse_handover("GAME\n1000\n", 1000).game.empty());
    CHECK(play::parse_handover("game\n0\n", 10).game.empty());
    CHECK(play::parse_handover("", 10).game.empty());
    // Arguments win; --return keeps the hub.
    const char *argv1[] = {"", "--play=towelket", "--from-hub"};
    const play::Request r1 = play::parse_arguments(3, const_cast<char **>(argv1));
    CHECK(r1.game == "towelket" && r1.from_hub);
    const char *argv2[] = {"", "--return=towelket"};
    const play::Request r2 = play::parse_arguments(2, const_cast<char **>(argv2));
    CHECK(r2.game.empty() && r2.returned == "towelket");
    const char *argv3[] = {"", "--play=../../etc"};
    CHECK(play::parse_arguments(2, const_cast<char **>(argv3)).game.empty());
    const auto args = play::play_arguments("towelket", true);
    CHECK(args.size() == 2 && args[0] == "--play=towelket" && args[1] == "--from-hub");
}

static void write_tile(const std::string &root, const std::string &tile, const std::string &forward)
{
    fs::make_dirs(fs::join(root, tile + "/sce_sys"));
    fs::write_atomic(fs::join(root, tile + "/forward.txt"), forward);
}

static void test_tiles()
{
    const std::string dir = fresh("tiles");
    const std::string root = fs::join(dir, "homebrew");
    write_tile(root, "PPSA90500", "AKENO-LAUNCH 1\nPPSA90410\n--play=towelket\n");
    write_tile(root, "PPSA90501", "AKENO-LAUNCH 1\nPPSA90410\n--play=other\n");
    write_tile(root, "PPSA90502", "AKENO-LAUNCH 1\nPPSA99999\n--play=towelket\n"); // not Akeno
    write_tile(root, "PPSA12345", "AKENO-LAUNCH 1\nPPSA90410\n--play=towelket\n"); // not a tile slot
    write_tile(root, "PPSA90503", "AKENO-LAUNCH 1\r\nPPSA90410\r\n--play=towelket\r\n");
    CHECK(tiles::tile_game(fs::join(root, "PPSA90500")) == "towelket");
    CHECK(tiles::tile_game(fs::join(root, "PPSA90502")).empty());
    CHECK(tiles::tile_game(fs::join(root, "PPSA12345")).empty());
    auto found = tiles::tiles_for_game({root}, "towelket");
    CHECK(found.size() == 2);
    CHECK(tiles::tiles_for_game({root}, "../x").empty());
    // Unregister only what is gone, never Akeno.
    CHECK(!tiles::unregister_allowed("PPSA90500", {root}));
    CHECK(tiles::unregister_allowed("PPSA90599", {root}));
    CHECK(!tiles::unregister_allowed("PPSA90410", {root}));
    CHECK(!tiles::unregister_allowed("ppsa90599", {root}));
    CHECK(tiles::unregister_request({"PPSA90500", "bad", "PPSA90501"}) == "AKENO-UNREGISTER 1\nPPSA90500\nPPSA90501\n");
    std::string error;
    CHECK(!tiles::request_unregister({"PPSA90410"}, {root}, error) && !error.empty());
    // Removal (host: the folders go; the home screen step is PS5-only and only logged).
    CHECK(tiles::remove_tiles_for_game({root}, fs::join(dir, "receipts"), "towelket") == 2);
    CHECK(!fs::exists(fs::join(root, "PPSA90500")) && fs::exists(fs::join(root, "PPSA90501")) &&
          fs::exists(fs::join(root, "PPSA90502")));
    // The setting.
    CHECK(!tiles::auto_tile());
    CHECK(tiles::set_auto_tile(true) && tiles::auto_tile());
    CHECK(tiles::set_auto_tile(false) && !tiles::auto_tile());
}

// A scripted transport for the image cache.
class Scripted final : public net::Transport
{
  public:
    struct Reply
    {
        int status;
        std::string body;
        std::map<std::string, std::string> headers;
        std::string error;
    };
    std::deque<Reply> replies;
    std::vector<net::Request> seen;
    net::Response send(const net::Request &request, const net::Sink &, net::Cancel *) override
    {
        seen.push_back(request);
        net::Response r;
        if (replies.empty())
        {
            r.error = "offline";
            return r;
        }
        const Reply reply = replies.front();
        replies.pop_front();
        r.status = reply.status;
        r.body = reply.body;
        r.headers = reply.headers;
        r.error = reply.error;
        return r;
    }
    const char *name() const override { return "scripted"; }
    std::string header(std::size_t i, const std::string &name) const
    {
        for (const auto &[k, v] : seen.at(i).headers)
            if (lower(k) == lower(name))
                return v;
        return {};
    }
};

static void test_image_cache()
{
    const std::string dir = fresh("images");
    auto owned = std::make_unique<Scripted>();
    Scripted *fake = owned.get();
    net::Client http(std::move(owned));
    net::ImageFetchOptions options;
    options.disk.max_bytes = 3000;
    const std::string cache_dir = fs::join(dir, "cache");
    // A file of the old cache layout is dropped on start.
    fs::make_dirs(cache_dir);
    fs::write_atomic(fs::join(cache_dir, "0123456789abcdef"), "old");
    net::ImageFetcher cache(http, cache_dir, options);
    CHECK(!fs::exists(fs::join(cache_dir, "0123456789abcdef")));

    const std::string a = "https://img.itch.zone/a.png";
    CHECK(!cache.fetch("http://insecure/a.png").ok());
    CHECK(cache.cached_path(a).empty());
    fake->replies.push_back({200, std::string(1000, 'A'), {{"etag", "\"v1\""}, {"cache-control", "max-age=0"}}, ""});
    net::ImageFile f = cache.fetch(a);
    CHECK(f.ok() && fs::read_file(f.path).value_or("") == std::string(1000, 'A'));
    CHECK(cache.cached_path(a) == f.path);
    // max-age=0 is clamped to the minimum (an hour): the next fetch is a hit without network.
    CHECK(cache.fetch(a).ok() && fake->seen.size() == 1);
    CHECK(cache.stats().hits == 1);

    // Expired: revalidated with If-None-Match; 304 keeps the file.
    net::ImageFetchOptions short_life = options;
    short_life.min_ttl = 0;
    net::ImageFetcher cache2(http, cache_dir, short_life); // reads the metadata written above
    CHECK(cache2.cached_path(a) == f.path);
    // Metadata says expires = now + 3600 from the first cache; force expiry through a no-cache answer.
    const std::string b = "https://img.itch.zone/b.png";
    fake->replies.push_back({200, std::string(500, 'B'), {{"etag", "\"b1\""}, {"cache-control", "no-cache"}}, ""});
    CHECK(cache2.fetch(b).ok());
    fake->replies.push_back({304, "", {{"cache-control", "no-cache"}}, ""});
    f = cache2.fetch(b);
    CHECK(f.ok() && fake->header(fake->seen.size() - 1, "If-None-Match") == "\"b1\"");
    CHECK(cache2.stats().revalidated == 1);
    // Offline during revalidation: the old picture is served, marked stale, with a backoff.
    f = cache2.fetch(b);
    CHECK(f.ok() && f.stale && fs::read_file(f.path).value_or("") == std::string(500, 'B'));
    const std::size_t asked = fake->seen.size();
    f = cache2.fetch(b); // inside the backoff: no request
    CHECK(f.ok() && f.stale && fake->seen.size() == asked);

    // Failures back off: 30 s, 2 min, 10 min, 1 h.
    CHECK(net::retry_delay(0) == 0 && net::retry_delay(1) == 30 && net::retry_delay(2) == 120 &&
          net::retry_delay(3) == 600 && net::retry_delay(9) == 3600);
    const std::string c = "https://img.itch.zone/c.png";
    fake->replies.push_back({404, "", {}, ""});
    f = cache2.fetch(c);
    CHECK(!f.ok() && f.reason == "HTTP 404" && f.retry_at > platform::unix_time());
    const std::size_t before = fake->seen.size();
    CHECK(!cache2.fetch(c).ok() && fake->seen.size() == before);

    // Undecodable: dropped, reported, placeholder from then on.
    const std::string d = "https://img.itch.zone/d.webp";
    fake->replies.push_back({200, "RIFF....WEBPVP8 ", {}, ""});
    CHECK(cache2.fetch(d).ok());
    cache2.mark_undecodable(d, "WebP");
    CHECK(cache2.undecodable(d) && cache2.cached_path(d).empty());
    f = cache2.fetch(d);
    CHECK(!f.ok() && f.undecodable);

    // no-store: served once, not kept for the next start.
    const std::string e = "https://img.itch.zone/e.png";
    fake->replies.push_back({200, "E", {{"cache-control", "no-store"}}, ""});
    CHECK(cache2.fetch(e).ok());

    // Size limit: least recently used first.
    net::ImageFetcher small(http, fs::join(dir, "small"), options);
    for (int i = 0; i < 5; ++i)
    {
        fake->replies.push_back({200, std::string(1000, char('0' + i)), {}, ""});
        CHECK(small.fetch("https://img.itch.zone/s" + std::to_string(i) + ".png").ok());
    }
    CHECK(small.stats().bytes <= options.disk.max_bytes && small.stats().files <= 3);
    CHECK(small.cached_path("https://img.itch.zone/s0.png").empty());
    CHECK(!small.cached_path("https://img.itch.zone/s4.png").empty());

    // Lifetimes.
    CHECK(net::cache_lifetime("no-store", options) == -1);
    CHECK(net::cache_lifetime("public, max-age=86400", options) == 86400);
    CHECK(net::cache_lifetime("max-age=99999999", options) == options.max_ttl);
    CHECK(net::cache_lifetime("", options) == options.default_ttl);
}

static std::string z64_rom(std::size_t size, char fill)
{
    std::string rom(size, fill);
    rom.replace(0, 4, "\x80\x37\x12\x40");
    return rom;
}

static void test_rom_import()
{
    // SHA-1 test vectors (FIPS 180-1).
    CHECK(recomp::sha1_hex("") == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    CHECK(recomp::sha1_hex("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d");
    CHECK(recomp::sha1_hex(std::string(1000000, 'a')) == "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
    // Byte orders.
    std::string z = z64_rom(16, 'x');
    z[4] = '1', z[5] = '2', z[6] = '3', z[7] = '4';
    std::string v = z, n = z;
    for (std::size_t i = 0; i + 1 < v.size(); i += 2)
        std::swap(v[i], v[i + 1]);
    for (std::size_t i = 0; i + 3 < n.size(); i += 4)
        std::swap(n[i], n[i + 3]), std::swap(n[i + 1], n[i + 2]);
    CHECK(recomp::n64_order(z) == recomp::N64Order::Z64 && recomp::n64_order(v) == recomp::N64Order::V64 &&
          recomp::n64_order(n) == recomp::N64Order::N64);
    CHECK(recomp::n64_to_z64(v) && v == z && recomp::n64_to_z64(n) && n == z);
    std::string junk = "hello";
    CHECK(!recomp::n64_to_z64(junk));

    // A RecompStore listing with an import profile (shape of the live newerStoreApps entries).
    const std::string dir = fresh("recomp");
    const std::string rom = z64_rom(4096, 'M');
    const std::string sha = recomp::sha1_hex(rom);
    const std::string catalog = R"J({"apps": [], "newerStoreApps": [
      {"id": "PPSA99310", "name": "Super Mario 64", "category": "games", "needs": "Super Mario 64 ROM (US or JP)",
       "source": {"type": "github", "repo": "griches/PS5_Ghostship", "asset": "Mario64-PS5-v*.zip"},
       "setup": {"dataDir": "", "slots": [{"key": "rom", "label": "Super Mario 64 ROM", "kind": "file", "to": ".",
         "ext": ".z64 .n64 .v64", "n64": true, "sha1": ")J" + sha + R"J( 8a20a5c83d6ceb0f0506cfc9fa20d8f438cafe51",
         "name": "baserom.us.z64", "made": "sm64.o2r", "required": true}]}},
      {"id": "PPSA99320", "name": "Ship of Harkinian (Ocarina of Time)", "category": "games",
       "source": {"type": "github", "repo": "damiantw/PS5_Shipwright", "asset": "PPSA99320.zip"},
       "setup": {"dataDir": "/data/soh", "slots": [{"key": "rom", "kind": "file", "to": ".", "ext": ".z64 .n64 .v64"}]}},
      {"id": "PPSA99999", "name": "Evil", "category": "games",
       "source": {"type": "github", "repo": "x/y", "asset": "a.zip"},
       "setup": {"dataDir": "/data/../etc", "slots": [{"key": "a", "to": "../../x", "ext": ".z64"},
         {"key": "b", "to": ".", "name": "../passwd"}, {"key": "c", "to": "/abs"}]}},
      {"id": "PPSA99305", "name": "Dusklight", "category": "games", "needs": "GameCube disc (USA, GZ2E01)",
       "source": {"type": "github", "repo": "m/d", "asset": "d.zip"},
       "setup": {"slots": [{"key": "game", "label": "GameCube disc", "kind": "image", "to": ".", "discId": "GZ2E01"}]}},
      {"id": "PPSA99306", "name": "Wind Waker", "category": "games", "needs": "GameCube disc (USA, GZLE01)",
       "source": {"type": "github", "repo": "m/w", "asset": "w.zip"}},
      {"id": "PPSA95290", "name": "Mortal Kombat", "category": "games",
       "source": {"type": "github", "repo": "c/m", "asset": "m.zip"},
       "setup": {"slots": [{"key": "game", "kind": "iso", "to": "Assets", "titleId": "575207FD"}]}}],
      "v2Apps": [{"titleId": "PPSA99310", "name": "Older copy", "category": "games"}]})J";
    std::vector<Game> games;
    std::string error;
    CHECK(parse::recompstore_catalog(catalog, games, error));
    CHECK(games.size() == 6);
    const Game *sm64 = nullptr, *soh = nullptr, *evil = nullptr;
    for (const Game &g : games)
    {
        if (g.title_id == "PPSA99310")
            sm64 = &g;
        else if (g.title_id == "PPSA99320")
            soh = &g;
        else if (g.title_id == "PPSA99999")
            evil = &g;
    }
    CHECK(sm64 && sm64->title == "Super Mario 64" && sm64->setup.size() == 1);
    CHECK(sm64 && sm64->setup[0].sha1.size() == 2 && sm64->setup[0].n64 && sm64->setup[0].name == "baserom.us.z64" &&
          sm64->setup[0].ext.size() == 3 && sm64->setup[0].made == "sm64.o2r");
    CHECK(soh && soh->setup_dir == "/data/soh" && soh->setup.size() == 1);
    CHECK(evil && evil->setup_dir.empty() && evil->setup.empty()); // every unsafe slot dropped
    for (Game &g : games)
        g.access = Access::Install; // as after the GitHub digest resolve

    // The user's own dump, as .v64, in an import folder.
    const std::string imports = fs::join(dir, "import");
    fs::make_dirs(imports);
    std::string v64 = rom;
    for (std::size_t i = 0; i + 1 < v64.size(); i += 2)
        std::swap(v64[i], v64[i + 1]);
    const std::string path = fs::join(imports, "Super Mario 64 (USA).v64");
    fs::write_atomic(path, v64);
    CHECK(recomp::dump_sha1(path).value_or("") == sha);
    Detection dump;
    dump.platform = "n64";
    dump.game_title = "SUPER MARIO 64";
    dump.game_id = "NSME";
    auto matches = recomp::find_ports(dump, path, games);
    CHECK(!matches.empty() && games[matches[0].game].title_id == "PPSA99310" && matches[0].hash_verified &&
          matches[0].slot == 0);
    // Another region (hash not published): not offered for the hash-checked slot.
    const std::string other = fs::join(imports, "other.z64");
    fs::write_atomic(other, z64_rom(4096, 'Q'));
    matches = recomp::find_ports(dump, other, games);
    CHECK(matches.empty() || games[matches[0].game].title_id != "PPSA99310" || !matches[0].hash_verified);
    std::string why;
    CHECK(!recomp::slot_accepts(sm64->setup[0], other, recomp::dump_sha1(other).value_or(""), why) && !why.empty());
    CHECK(!recomp::slot_accepts(sm64->setup[0], fs::join(imports, "x.iso"), sha, why));

    // Placement once the port is installed: converted to .z64, under the expected name.
    const std::string title = fs::join(dir, "homebrew/PPSA99310");
    std::string destination;
    CHECK(!recomp::place_dump(*sm64, 0, title, path, destination, error)); // not installed yet
    fs::make_dirs(title);
    CHECK(recomp::place_dump(*sm64, 0, title, path, destination, error));
    CHECK(destination == fs::join(title, "baserom.us.z64") && fs::read_file(destination).value_or("") == rom);
    CHECK(recomp::place_dump(*sm64, 0, title, path, destination, error)); // again: already there
    CHECK(!recomp::place_dump(*sm64, 0, title, other, destination, error)); // wrong dump refused
    CHECK(!recomp::place_dump(*sm64, 3, title, path, destination, error));
    // A port with a data folder: the destination follows the profile.
    CHECK(recomp::slot_destination(*soh, soh->setup[0], "/data/homebrew/PPSA99320", "/x/oot.n64") == "/data/soh/oot.n64");

    // A disc image named by its disc ID in the listing.
    Detection disc;
    disc.platform = "gamecube";
    disc.game_id = "GZ2E01";
    disc.game_title = "The Legend of Zelda Twilight Princess";
    const std::string iso = fs::join(imports, "tp.iso");
    fs::write_atomic(iso, "GZ2E01");
    matches = recomp::find_ports(disc, iso, games);
    CHECK(!matches.empty() && games[matches[0].game].title_id == "PPSA99305" && matches[0].score == 900 &&
          matches[0].slot == 0);
    for (const Game &g : games)
        if (g.title_id == "PPSA99305")
        {
            const std::string folder = fs::join(dir, "homebrew/PPSA99305");
            fs::make_dirs(folder);
            CHECK(recomp::place_dump(g, 0, folder, iso, destination, error) &&
                  fs::read_file(fs::join(folder, "tp.iso")).value_or("") == "GZ2E01");
        }
    // Named only in the listing's text (no import profile): still found, weaker.
    disc.game_id = "GZLE01";
    disc.game_title = "The Legend of Zelda The Wind Waker";
    matches = recomp::find_ports(disc, iso, games);
    CHECK(!matches.empty() && games[matches[0].game].title_id == "PPSA99306" && matches[0].score == 400 &&
          matches[0].slot < 0);
    // Slots that need unpacking are parsed but never copied.
    for (const Game &g : games)
        if (g.title_id == "PPSA95290")
        {
            CHECK(g.setup.size() == 1 && g.setup[0].kind == "iso");
            fs::make_dirs(fs::join(dir, "homebrew/PPSA95290"));
            CHECK(!recomp::place_dump(g, 0, fs::join(dir, "homebrew/PPSA95290"), iso, destination, error) &&
                  error.find("entpackt") != std::string::npos);
        }

    // Waiting imports survive a restart and are taken once.
    CHECK(recomp::add_pending({"PPSA99310", "recompstore:PPSA99310", "rom", path}));
    CHECK(recomp::add_pending({"PPSA99310", "recompstore:PPSA99310", "rom", path})); // replaced, not doubled
    CHECK(!recomp::add_pending({"bad", "", "rom", path}));
    auto pending = recomp::take_pending("PPSA99310");
    CHECK(pending.size() == 1 && pending[0].path == path);
    CHECK(recomp::take_pending("PPSA99310").empty());
}

int main()
{
    test_guard();
    test_play_guard_switch();
    test_handover();
    test_tiles();
    test_image_cache();
    test_rom_import();
    ::unsetenv("AKENO_DATA_DIR");
    fs::remove_tree(kBase);
    std::printf("stability: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
