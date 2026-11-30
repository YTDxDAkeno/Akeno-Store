// Akeno Gaming Hub - tests for the bundled Akeno catalog and its install routes
// (stores/akeno.cpp, stores/source_archive.cpp). Run with `make -C native catalog-unit` (part of `make test`).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/fs.hpp"
#include "core/json.hpp"
#include "core/util.hpp"
#include "play/library.hpp"
#include "runtime/runtimes.hpp"
#include "stores/provider.hpp"
#include "stores/source_archive.hpp"

#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <unistd.h>
#include <vector>

using namespace akeno;

static int failures = 0, checks = 0;
#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        ++checks;                                                                                                      \
        if (!(cond))                                                                                                   \
        {                                                                                                              \
            ++failures;                                                                                                \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                       \
        }                                                                                                              \
    } while (0)

static bool image_ok(const std::string &url)
{
    // An https address of a picture, never a page.
    return is_https_url(url) && url.find(' ') == std::string::npos;
}

static void test_bundled_catalog()
{
    const auto text = fs::read_file(std::string(AKENO_ASSET_DIR) + "/catalog/akeno.json", 4 * 1024 * 1024);
    CHECK(text.has_value());
    std::vector<Game> games;
    std::string error;
    std::int64_t revision = 0;
    CHECK(parse::akeno_catalog(text.value_or(""), games, error, &revision));
    if (!error.empty())
        std::fprintf(stderr, "catalog: %s\n", error.c_str());
    CHECK(revision >= 2026113001);

    // Every entry of the file must survive parsing (a dropped entry means a broken route), and every
    // library entry names exactly one install route.
    const json::Document doc = json::Document::parse(text.value_or(""), 4 * 1024 * 1024);
    std::size_t listed = 0;
    std::set<std::string> without_cover; // entries that say why no authorised picture exists
    std::map<std::string, int> raw_routes;
    doc.root()["games"].each([&](json::Value entry) {
        ++listed;
        if (!entry.str("no_cover").empty())
            without_cover.insert("akeno:" + entry.str("id"));
        if (entry.str("route") != "library")
            return;
        const int kinds = entry["github"].is_object() + entry["itch"].is_object() + entry["github_archive"].is_object() +
                          !entry.str("download").empty();
        CHECK(kinds == 1);
        CHECK(!entry.str("needs_runtime").empty()); // the runtime the files need
        const std::string kind = entry["github"].is_object()           ? "github"
                                 : entry["itch"].is_object()           ? "itch"
                                 : entry["github_archive"].is_object() ? "github_archive"
                                                                       : "download";
        ++raw_routes[kind + "/" + entry.str("needs_runtime")];
        ++raw_routes[kind];
    });
    CHECK(games.size() == listed);
    CHECK(games.size() >= 100);
    CHECK(without_cover.size() <= 12);
    CHECK(raw_routes["itch"] >= 50 && raw_routes["github"] >= 5 && raw_routes["github_archive"] >= 1 &&
          raw_routes["download"] >= 1);
    std::fprintf(stderr, "catalog routes in the file:");
    for (const auto &[route, count] : raw_routes)
        std::fprintf(stderr, " %s=%d", route.c_str(), count);
    std::fprintf(stderr, "\n");

    std::set<std::string> ids;
    std::map<std::string, int> routes;
    int installable = 0;
    for (const Game &g : games)
    {
        CHECK(ids.insert(g.id).second);
        CHECK(!g.title.empty() && !g.description.empty());
        // A cover: the project's own picture over https. PS5 ports get theirs from the signed ProsperoStore
        // listing they are merged with; the few without an authorised picture say why (no_cover).
        const bool cover_ok = image_ok(g.icon_url) || !g.title_id.empty() || without_cover.count(g.id);
        if (!cover_ok)
            std::fprintf(stderr, "entry without an https cover: %s\n", g.id.c_str());
        CHECK(cover_ok);
        CHECK(!(image_ok(g.icon_url) && without_cover.count(g.id)));
        if (g.compat_note.empty())
            std::fprintf(stderr, "entry without a German note: %s\n", g.id.c_str());
        CHECK(!g.compat_note.empty());
        CHECK(g.compat != Compat::Verified); // only a console test verifies a game
        CHECK(g.page_url.empty() || is_https_url(g.page_url));
        if (g.access == Access::Install)
        {
            ++installable;
            CHECK(g.runtime == "akeno" && valid_library_id(g.profile));
            if (!g.source_repo.empty())
                ++routes["github"];
            else if (!g.archive_commit.empty())
            {
                ++routes["github_archive"];
                CHECK(source_archive::is_commit_id(g.archive_commit));
                CHECK(starts_with(g.artifact_url, "https://codeload.github.com/"));
            }
            else if (!g.target_runtime.empty() && g.page_url.find(".itch.io/") != std::string::npos)
            {
                ++routes["itch"];
                CHECK(!g.resolved);
            }
            else
            {
                ++routes["download"];
                CHECK(is_https_url(g.artifact_url) && (g.sha256.size() == 64 || g.size > 0));
            }
        }
        else if (g.access == Access::Runtime)
        {
            ++routes["web"];
            CHECK(is_https_url(g.launch_url));
        }
        else if (!g.title_id.empty())
        {
            ++routes["ps5"];
            CHECK(is_title_id(g.title_id));
        }
        else
        {
            ++routes["external"];
            CHECK(!g.compat_note.empty()); // says where the game comes from or why it cannot be offered
        }
    }
    std::fprintf(stderr, "catalog revision %lld: %zu entries, %d installable in this build (", static_cast<long long>(revision),
                 games.size(), installable);
    for (const auto &[route, count] : routes)
        std::fprintf(stderr, " %s=%d", route.c_str(), count);
    std::fprintf(stderr, " )\n");
    // This host build has EasyRPG (all RPG Maker 2000/2003 entries are itch.io routes); the PS5 full build also has
    // mkxp-z, Ren'Py 7, Java and Windows.
    CHECK(runtime_integrated("easyrpg") ? routes["itch"] >= 30 && installable >= 30 : installable >= 0);
}

static void test_routes()
{
    std::vector<Game> games;
    std::string error;
    CHECK(parse::akeno_catalog(
        R"({"schema":1,"revision":1,"games":[
            {"id":"itch-ok","route":"library","title":"I","needs_runtime":"easyrpg","engine":"rpgmaker2k",
             "itch":{"page":"https://maker.itch.io/some-game","id":4242}},
            {"id":"itch-no-runtime","route":"library","title":"I","itch":{"page":"https://maker.itch.io/g"}},
            {"id":"itch-bad-host","route":"library","title":"I","needs_runtime":"easyrpg",
             "itch":{"page":"https://example.com/maker.itch.io/g"}},
            {"id":"itch-http","route":"library","title":"I","needs_runtime":"easyrpg","itch":{"page":"http://a.itch.io/g"}},
            {"id":"itch-nested","route":"library","title":"I","needs_runtime":"easyrpg","itch":{"page":"https://a.b.itch.io/g"}},
            {"id":"itch-path","route":"library","title":"I","needs_runtime":"easyrpg","itch":{"page":"https://a.itch.io/g/../x"}},
            {"id":"two-routes","route":"library","title":"T","needs_runtime":"easyrpg",
             "itch":{"page":"https://maker.itch.io/g"},"github":{"repo":"o/r","asset":"*.zip"}},
            {"id":"archive-ok","route":"library","title":"A","needs_runtime":"easyrpg",
             "github_archive":{"repo":"owner/game","commit":"E11E62272C852C92A7EA8D85B270227C52C6EA69"}},
            {"id":"archive-short","route":"library","title":"A","needs_runtime":"easyrpg",
             "github_archive":{"repo":"owner/game","commit":"e11e622"}},
            {"id":"archive-repo","route":"library","title":"A","needs_runtime":"easyrpg",
             "github_archive":{"repo":"owner/game/extra","commit":"e11e62272c852c92a7ea8d85b270227c52c6ea69"}},
            {"id":"archive-no-runtime","route":"library","title":"A",
             "github_archive":{"repo":"owner/game","commit":"e11e62272c852c92a7ea8d85b270227c52c6ea69"}},
            {"id":"archive-planned","route":"library","title":"A","needs_runtime":"godot",
             "github_archive":{"repo":"owner/game","commit":"e11e62272c852c92a7ea8d85b270227c52c6ea69"}}]})",
        games, error, nullptr));
    CHECK(games.size() == 3);
    if (games.size() != 3)
        return;
    const Game &itch = games[0];
    CHECK(itch.id == "akeno:itch-ok" && itch.access == Access::Install && itch.runtime == "akeno" && !itch.resolved);
    CHECK(itch.page_url == "https://maker.itch.io/some-game" && itch.itch_game_id == "4242" &&
          itch.target_runtime == "easyrpg" && itch.engine_hint == "rpgmaker2k" && itch.has_tag("itch"));
    CHECK(itch.profile == "akeno-itch-ok" && itch.artifact_url.empty());
    const Game &archive = games[1];
    CHECK(archive.access == Access::Install && archive.resolved && archive.format == "zip" && archive.sha256.empty());
    CHECK(archive.archive_commit == "e11e62272c852c92a7ea8d85b270227c52c6ea69");
    CHECK(archive.artifact_url == "https://codeload.github.com/owner/game/zip/e11e62272c852c92a7ea8d85b270227c52c6ea69");
    CHECK(archive.page_url == "https://github.com/owner/game");
    // A runtime this build lacks: listed with its project page, not offered for download.
    CHECK(games[2].access == Access::External && games[2].compat == Compat::Incompatible && games[2].runtime == "godot");
}

static std::string zip_with_comment(const std::string &comment, bool trailing_garbage = false)
{
    // An empty ZIP: just the end-of-central-directory record and its comment.
    std::string data = std::string("PK\x05\x06", 4) + std::string(16, '\0');
    data += static_cast<char>(comment.size() & 0xff);
    data += static_cast<char>(comment.size() >> 8);
    data += comment;
    if (trailing_garbage)
        data += "xx";
    return data;
}

static void test_source_archive()
{
    using namespace source_archive;
    CHECK(is_commit_id("e11e62272c852c92a7ea8d85b270227c52c6ea69"));
    CHECK(!is_commit_id("e11e62272c852c92a7ea8d85b270227c52c6ea6"));
    CHECK(!is_commit_id("g11e62272c852c92a7ea8d85b270227c52c6ea69"));
    CHECK(github_zip_url("a/b", "E11E62272C852C92A7EA8D85B270227C52C6EA69") ==
          "https://codeload.github.com/a/b/zip/e11e62272c852c92a7ea8d85b270227c52c6ea69");
    CHECK(github_zip_url("a/../b", "e11e62272c852c92a7ea8d85b270227c52c6ea69").empty());
    CHECK(github_zip_url("../b", "e11e62272c852c92a7ea8d85b270227c52c6ea69").empty());
    CHECK(github_zip_url("a/b", "main").empty());

    char dir[] = "/tmp/akeno-catalog-tests-XXXXXX";
    CHECK(::mkdtemp(dir) != nullptr);
    const std::string commit = "e11e62272c852c92a7ea8d85b270227c52c6ea69";
    const std::string good = fs::join(dir, "good.zip"), other = fs::join(dir, "other.zip"),
                      broken = fs::join(dir, "broken.zip"), none = fs::join(dir, "none.zip");
    CHECK(fs::write_atomic(good, zip_with_comment(commit)));
    CHECK(fs::write_atomic(other, zip_with_comment("0000000000000000000000000000000000000000")));
    CHECK(fs::write_atomic(broken, zip_with_comment(commit, true)));
    CHECK(fs::write_atomic(none, "not a zip at all, just text"));
    std::string error;
    CHECK(zip_comment(good).value_or("") == commit);
    CHECK(matches_commit(good, commit, error));
    CHECK(matches_commit(good, "E11E62272C852C92A7EA8D85B270227C52C6EA69", error));
    CHECK(!matches_commit(other, commit, error) && !error.empty());
    CHECK(!matches_commit(broken, commit, error));
    CHECK(!zip_comment(none).has_value() && !matches_commit(none, commit, error));
    CHECK(!matches_commit(good, "abc", error));
    fs::remove_tree(dir);
}

int main()
{
    test_bundled_catalog();
    test_routes();
    test_source_archive();
    std::printf("catalog tests: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
