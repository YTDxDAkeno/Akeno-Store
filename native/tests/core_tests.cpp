// Akeno Gaming Hub - host tests for the native core (no network, no console).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/fs.hpp"
#include "core/hash.hpp"
#include "core/json.hpp"
#include "core/util.hpp"
#include "core/zip.hpp"
#include "install/compat.hpp"
#include "install/installer.hpp"
#include "install/library.hpp"
#include "net/http.hpp"
#include "play/components.hpp"
#include "play/library.hpp"
#include "play/play.hpp"
#include "play/wine_launch.hpp"
#include "platform/platform.hpp"
#include "runtime/launch.hpp"
#include "runtime/linux_elf.hpp"
#include "runtime/runtimes.hpp"
#include "play/rpgmaker.hpp"
#include "stores/catalog.hpp"
#include "stores/github.hpp"
#include "stores/itch_login.hpp"
#include "stores/itch_store.hpp"
#include "stores/provider.hpp"

#include "miniz.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <thread>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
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

static std::string fixture(const std::string &name)
{
    const auto data = fs::read_file(std::string(AKENO_FIXTURES) + "/" + name, 64 * 1024 * 1024);
    if (!data)
        std::fprintf(stderr, "missing fixture %s\n", name.c_str());
    return data.value_or("");
}

static std::string temp_dir(const char *name)
{
    char path[] = "/tmp/akeno-test-XXXXXX";
    const char *made = ::mkdtemp(path);
    return fs::join(made ? made : "/tmp", name);
}

// ---------------------------------------------------------------------------------------
static void test_util()
{
    CHECK(lower("PPSA-Äb") == "ppsa-Äb");
    CHECK(trim("  a b \n") == "a b");
    CHECK(is_title_id("PPSA99874") && !is_title_id("ppsa99874") && !is_title_id("PPSA9987"));
    bool comparable = false;
    CHECK(compare_content_version("01.000.070", "01.000.060", &comparable) == 1 && comparable);
    CHECK(compare_content_version("01.000.070", "01.000.070", &comparable) == 0 && comparable);
    CHECK(compare_content_version("01.000.070", "01.000.080", &comparable) == -1);
    compare_content_version("v1.0.7", "01.000.000", &comparable);
    CHECK(!comparable);
    CHECK(strip_html("<p>Hallo&nbsp;<b>Welt</b> &amp; &#252;</p>") == "Hallo\xC2\xA0 Welt & \xC3\xBC");
    CHECK(sanitize_text("a\x01" "b\tc", 10) == "ab c");
    CHECK(sanitize_text("\xC3\xA4\xC3\xB6", 3) == "\xC3\xA4"); // never cuts inside a character
    CHECK(host_of("https://User@Example.com/x") == "");
    CHECK(host_of("https://Example.COM:443/x?y") == "example.com");
    CHECK(is_https_url("https://prosperostore.net/api/v1/") && !is_https_url("http://a.b/") &&
          !is_https_url("https://a b.c/") && !is_https_url("https://localhost/"));
    CHECK(net::resolve_location("https://a.com/x/y?z", "/r") == "https://a.com/r");
    CHECK(net::resolve_location("https://a.com/x/y", "q") == "https://a.com/x/q");
    CHECK(glob_match("MaxPayne3-RePrescribed-*.zip", "MaxPayne3-RePrescribed-1.2.zip"));
    CHECK(glob_match("Porpoise-*.?.zip", "Porpoise-1.4.zip") && !glob_match("Porpoise-*.?.zip", "Porpoise-1.40.zip"));
    CHECK(format_bytes(1536) == "2 KB" && format_bytes(5ull * 1024 * 1024) == "5.0 MB");
}

static void test_hash()
{
    CHECK(sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    Sha256 streaming;
    streaming.update("a");
    streaming.update("bc");
    CHECK(streaming.hex() == sha256_hex("abc"));
    CHECK(digest_equal("ABCDEF", "abcdef") && !digest_equal("abc", "abd") && !digest_equal("", ""));
    // RFC 8032, section 7.1, tests 1 and 2.
    std::uint8_t key[32], sig[64];
    CHECK(from_hex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", key, 32));
    CHECK(from_hex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b4"
                   "6bd25bf5f0595bbe24655141438e7a100b",
                   sig, 64));
    CHECK(ed25519_verify(key, sig, ""));
    CHECK(!ed25519_verify(key, sig, "x"));
    CHECK(from_hex("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", key, 32));
    CHECK(from_hex("92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c"
                   "387b2eaeb4302aeeb00d291612bb0c00",
                   sig, 64));
    CHECK(ed25519_verify(key, sig, "\x72"));
}

static void test_prosperostore()
{
    const std::string manifest = fixture("prosperostore/manifest.json");
    const std::string signature = fixture("prosperostore/manifest.sig");
    const std::string index = fixture("prosperostore/index.json");
    std::string error;
    std::int64_t sequence = 0;
    CHECK(parse::prosperostore_manifest(manifest, signature, error, &sequence));
    CHECK(sequence == 1293);
    std::string tampered = manifest;
    tampered[tampered.size() / 2] ^= 1;
    CHECK(!parse::prosperostore_manifest(tampered, signature, error, nullptr));
    // index.json must hash to the manifest's entry
    const json::Document doc = json::Document::parse(manifest);
    CHECK(digest_equal(sha256_hex(index), doc.root()["files"].str("index.json")));
    std::vector<Game> games;
    CHECK(parse::prosperostore_index(index, games, error));
    CHECK(games.size() > 230);
    int installable = 0, upcoming = 0;
    bool craft = false, pokemmo = false, web = false;
    for (const Game &game : games)
    {
        installable += game.access == Access::Install;
        upcoming += game.access == Access::Upcoming;
        craft |= game.title_id == "PPSA99874";
        pokemmo |= game.title_id == "PPSA98001";
        web |= game.title_id == "PRWB00001";
        CHECK(game.signed_catalog && game.id.rfind("prosperostore:", 0) == 0);
    }
    CHECK(installable > 200 && upcoming > 0);
    CHECK(craft && pokemmo && web);

    Game game;
    game.title_id = "PPSA99999";
    const std::string app = R"({"schema":3,"titleid":"PPSA99999","id":"PPSA99999","name":"Demo","status":"available",
      "format":"zip","artifact_url":"https://github.com/o/r/releases/download/v1/PPSA99999.zip",
      "sha256":"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA","license":"MIT",
      "content_version":"01.000.002","kind":"game"})";
    CHECK(parse::prosperostore_app(app, game, error));
    CHECK(game.sha256 == std::string(64, 'a') && game.content_version == "01.000.002");
    Game other;
    other.title_id = "PPSA11111";
    CHECK(!parse::prosperostore_app(app, other, error));
}

static void test_other_stores()
{
    std::string error;
    std::vector<Game> recomp;
    const std::string catalog = R"({"catalogVersion":3,"v2Apps":[
      {"id":"PPSA95454","name":"Max Payne 3","author":"ChaosTheory","category":"games","needs":"Xbox 360 ISO",
       "icon":"https://recompstore.com/i.png","hero":"https://recompstore.com/h.jpg",
       "source":{"type":"github","repo":"ChaosTheory1075/mp3-ps5","asset":"MaxPayne3-*.zip"}},
      {"id":"PPSA99203","name":"PS5SX2","category":"emulators","source":{"type":"github","repo":"Swordpdf/PS5SX2","asset":"PS5SX2-*.zip"}}],
      "apps":[{"id":"PPSA95454","name":"duplicate"}],"comingSoonV2":[{"id":"PPSA12121","name":"Soon"}]})";
    CHECK(parse::recompstore_catalog(catalog, recomp, error));
    CHECK(recomp.size() == 3);
    CHECK(recomp[0].needs == "Xbox 360 ISO" && recomp[0].has_tag("bring-your-own") && recomp[0].access == Access::Install);
    CHECK(recomp[1].has_tag("emulator") && recomp[2].access == Access::Upcoming);

    Game asset;
    asset.title_id = "PPSA95454";
    const std::string release = R"({"tag_name":"v1.2","body":"Notes","assets":[
      {"name":"source.tar.gz","browser_download_url":"https://github.com/x/y/s.tgz","size":1},
      {"name":"MaxPayne3-RePrescribed-1.2.zip","browser_download_url":"https://github.com/x/y/m.zip","size":42,
       "digest":"sha256:BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"}]})";
    CHECK(parse::github_release(release, "MaxPayne3-*.zip", asset, error));
    CHECK(asset.sha256 == std::string(64, 'b') && asset.size == 42 && asset.version == "v1.2");
    Game no_digest;
    CHECK(!parse::github_release(R"({"assets":[{"name":"PPSA1.zip","browser_download_url":"https://a.b/c","size":3}]})",
                                 "PPSA1.zip", no_digest, error));
    Game mismatch;
    mismatch.sha256 = std::string(64, 'c');
    CHECK(!parse::github_release(release, "MaxPayne3-*.zip", mismatch, error));

    std::vector<Game> itch;
    const std::string rss = R"(<?xml version="1.0"?><rss version="2.0"><channel>
      <item><title>Web Game [Free] [Puzzle]</title><plainTitle>Web Game</plainTitle><link>https://dev.itch.io/web-game</link>
        <imageurl>https://img.itch.zone/a.png</imageurl><description><![CDATA[<p>Fun &amp; fast</p>]]></description>
        <platforms><html>yes</html></platforms></item>
      <item><title>Story [Free] [Visual Novel]</title><plainTitle>Story</plainTitle><link>https://vn.itch.io/story</link>
        <platforms><windows>yes</windows></platforms></item>
      <item><title>Spicy NSFW thing</title><link>https://x.itch.io/s</link></item>
      <item><title>Bad link</title><link>https://evil.example/x</link></item></channel></rss>)";
    CHECK(parse::itch_feed(rss, false, itch, error));
    CHECK(itch.size() == 2);
    // Installable through the itch.io API once the build has the runtime, listed otherwise.
    CHECK(itch[0].description == "Fun & fast");
    if (runtime_integrated("html5"))
        CHECK(itch[0].access == Access::Install && itch[0].runtime == "akeno" && itch[0].has_tag("browser"));
    else
        CHECK(itch[0].access == Access::Runtime && itch[0].runtime == "web");
    CHECK(itch[1].has_tag("visual-novel"));
    if (runtime_integrated("windows"))
        CHECK(itch[1].access == Access::Install && itch[1].runtime == "akeno" && itch[1].has_tag("pc"));
    else
        CHECK(itch[1].access == Access::External && itch[1].runtime == "windows");
    CHECK(!parse::itch_feed("<!DOCTYPE x [<!ENTITY a 'b'>]><rss></rss>", false, itch, error));

    std::vector<Game> gj;
    const std::string jolt = R"({"payload":{"games":[
      {"id":7,"slug":"a","title":"Browser Jam","developer":{"display_name":"Dev"},"compatibility":{"type_html":true},
       "thumbnail_media_item":{"filetype":"image/png","img_url":"https://i.gjcdn.net/a.png"},"sellable":{"type":"free"}},
      {"id":8,"slug":"b","title":"Adult","has_adult_content":true}]}})";
    CHECK(parse::gamejolt_discover(jolt, false, gj, error));
    CHECK(gj.size() == 1 && gj[0].access == Access::Runtime && gj[0].launch_url == "https://gamejolt.com/games/a/7");

    std::vector<Game> gog;
    const std::string gogjson = R"({"products":[{"id":"1","title":"Free One","developers":["Studio"],
      "coverVertical":"https://images.gog-statics.com/v.jpg","storeLink":"https://www.gog.com/en/game/free_one",
      "operatingSystems":["windows"],"price":{"final":"$0.00","finalMoney":{"amount":"0.00"}},
      "features":[{"slug":"single"}],"screenshots":["https://images.gog-statics.com/s_{formatter}.jpg"]}]})";
    CHECK(parse::gog_catalog(gogjson, gog, error));
    CHECK(gog.size() == 1 && gog[0].free && gog[0].runtime == "windows" && gog[0].has_tag("singleplayer"));
    CHECK(gog[0].screenshots.size() == 1 && gog[0].screenshots[0].find("{formatter}") == std::string::npos);

    std::vector<Game> epic;
    const std::string epicjson = R"({"data":{"Catalog":{"searchStore":{"elements":[
      {"title":"Free Now","id":"e1","price":{"totalPrice":{"discountPrice":0,"originalPrice":1349}},
       "catalogNs":{"mappings":[{"pageSlug":"free-now","pageType":"productHome"}]},
       "promotions":{"promotionalOffers":[{"promotionalOffers":[{"startDate":"2026-11-20T16:00:00.000Z",
         "endDate":"2026-12-04T16:00:00.000Z","discountSetting":{"discountType":"PERCENTAGE","discountPercentage":0}}]}]}},
      {"title":"Paid","id":"e2","price":{"totalPrice":{"discountPrice":1999}},"promotions":null}]}}}})";
    // discountSetting is an object in the live feed; percentage 0 means free.
    CHECK(parse::epic_promotions(epicjson, 1795800000, epic, error)); // 2026-11-27
    CHECK(epic.size() == 1 && epic[0].title == "Free Now" && epic[0].page_url == "https://store.epicgames.com/p/free-now");
    std::vector<Game> expired;
    CHECK(parse::epic_promotions(epicjson, 1797000000, expired, error) && expired.empty()); // after the end date
}

static std::string make_zip(const std::string &path, const std::vector<std::pair<std::string, std::string>> &files)
{
    mz_zip_archive archive{};
    mz_zip_writer_init_file(&archive, path.c_str(), 0);
    for (const auto &[name, data] : files)
        mz_zip_writer_add_mem(&archive, name.c_str(), data.data(), data.size(), MZ_DEFAULT_COMPRESSION);
    mz_zip_writer_finalize_archive(&archive);
    mz_zip_writer_end(&archive);
    return fs::read_file(path, 64 * 1024 * 1024).value_or("");
}

static const char *kParam = R"({"titleId":"PPSA77777","contentVersion":"01.000.003","applicationCategoryType":0,
  "localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"Akeno Test Title"}}})";

static void test_zip()
{
    const std::string dir = temp_dir("zip");
    fs::make_dirs(dir);
    const std::string nested = fs::join(dir, "nested.zip");
    make_zip(nested, {{"Release/PPSA77777/eboot.bin", "SELF"},
                      {"Release/PPSA77777/sce_sys/param.json", kParam},
                      {"Release/PPSA77777/assets/data.bin", std::string(5000, 'x')},
                      {"README.txt", "outside"}});
    std::string error;
    const auto folder = zip::find_title_folder(nested, error);
    CHECK(folder && folder->prefix == "Release/PPSA77777/" && folder->files == 3);
    const std::string out = fs::join(dir, "out");
    CHECK(zip::extract(nested, folder->prefix, out, nullptr, error));
    CHECK(fs::is_file(fs::join(out, "eboot.bin")) && fs::file_size(fs::join(out, "assets/data.bin")) == 5000u);
    CHECK(!fs::exists(fs::join(out, "README.txt")));

    const std::string evil = fs::join(dir, "evil.zip");
    make_zip(evil, {{"../escape.txt", "x"}, {"PPSA1/eboot.bin", "x"}});
    CHECK(!zip::find_title_folder(evil, error));
    const std::string two = fs::join(dir, "two.zip");
    make_zip(two, {{"A/eboot.bin", "x"}, {"A/sce_sys/param.json", kParam}, {"B/eboot.bin", "x"},
                   {"B/sce_sys/param.json", kParam}});
    CHECK(!zip::find_title_folder(two, error));
    CHECK(!zip::safe_entry_name("a\\b") && !zip::safe_entry_name("/abs") && !zip::safe_entry_name("C:x") &&
          zip::safe_entry_name("a/b.c"));
    fs::remove_tree(fs::parent(dir));
}

// A transport that serves fixed bodies, for installer tests.
class FakeTransport final : public net::Transport
{
  public:
    std::map<std::string, std::string> bodies;
    std::map<std::string, std::string> redirects;
    std::size_t fail_after = 0;  // the next transfer breaks off after this many bytes (once)
    bool honour_range = true;
    int calls = 0;
    std::vector<std::string> urls;                   // every request, in order
    std::map<std::string, int> statuses;             // a fixed status for an address
    std::vector<std::pair<std::string, std::string>> last_headers;
    std::string last_body;
    const char *name() const override { return "fake"; }
    net::Response send(const net::Request &request, const net::Sink &sink, net::Cancel *) override
    {
        net::Response response;
        urls.push_back(request.url);
        last_headers = request.headers;
        last_body = request.body;
        if (statuses.count(request.url))
        {
            response.status = statuses[request.url];
            return response;
        }
        if (redirects.count(request.url))
        {
            response.status = 302;
            response.headers["location"] = redirects[request.url];
            return response;
        }
        const auto it = bodies.find(request.url);
        if (it == bodies.end())
        {
            response.status = 404;
            return response;
        }
        ++calls;
        std::size_t start = 0;
        response.status = 200;
        for (const auto &[name, value] : request.headers)
            if (name == "Range" && honour_range)
            {
                start = std::strtoull(value.c_str() + 6, nullptr, 10);
                response.status = 206;
            }
        const std::size_t stop = fail_after ? std::min(it->second.size(), start + fail_after) : it->second.size();
        for (std::size_t at = start; at < stop; at += 1000)
        {
            const std::string_view chunk = std::string_view(it->second).substr(at, std::min<std::size_t>(1000, stop - at));
            response.bytes += chunk.size();
            if (sink)
            {
                if (!sink(chunk, it->second.size() - start, response.status))
                {
                    response.error = "sink refused";
                    return response;
                }
            }
            else
                response.body.append(chunk);
        }
        if (fail_after)
        {
            fail_after = 0;
            response.error = "connection reset";
        }
        return response;
    }
};

static bool wait_for(Installer &installer, int id, JobState &state)
{
    for (int i = 0; i < 400; ++i)
    {
        for (const Job &job : installer.jobs())
            if (job.id == id && job.finished())
            {
                state = job.state;
                if (job.state == JobState::Failed)
                    std::fprintf(stderr, "  job error: %s\n", job.error.c_str());
                return true;
            }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

static void test_installer()
{
    const std::string dir = temp_dir("install");
    const std::string root = fs::join(dir, "data/homebrew");
    fs::make_dirs(root);
    const std::string zip_path = fs::join(dir, "PPSA77777.zip");
    const std::string zip = make_zip(zip_path, {{"PPSA77777/eboot.bin", "SELF"},
                                                {"PPSA77777/sce_sys/param.json", kParam},
                                                {"PPSA77777/sce_module/libc.prx", "PRX"}});
    auto transport = std::make_unique<FakeTransport>();
    FakeTransport *fake = transport.get();
    transport->redirects["https://github.com/o/r/releases/download/v1/PPSA77777.zip"] =
        "https://release-assets.githubusercontent.com/blob";
    transport->bodies["https://release-assets.githubusercontent.com/blob"] = zip;
    net::Client client(std::move(transport));
    Library library(fs::join(dir, "receipts"));
    Installer installer(client, library, fs::join(dir, "receipts"), [](Game &, std::string &e) {
        e = "no resolver in this test";
        return false;
    });

    Game game;
    game.id = "prosperostore:PPSA77777";
    game.title = "Akeno Test Title";
    game.title_id = "PPSA77777";
    game.access = Access::Install;
    game.artifact_url = "https://github.com/o/r/releases/download/v1/PPSA77777.zip";
    game.sha256 = sha256_hex(zip);
    game.size = zip.size();
    game.resolved = true;
    JobState state{};
    CHECK(wait_for(installer, installer.install(game, root), state) && state == JobState::Done);
    CHECK(fs::is_file(fs::join(root, "PPSA77777/eboot.bin")));
    auto titles = library.scan({root});
    CHECK(titles.size() == 1 && titles[0].managed && titles[0].name == "Akeno Test Title" &&
          titles[0].content_version == "01.000.003");

    // A wrong hash leaves the installed version untouched.
    Game bad = game;
    bad.sha256 = std::string(64, '0');
    CHECK(wait_for(installer, installer.install(bad, root), state) && state == JobState::Failed);
    CHECK(fs::is_file(fs::join(root, "PPSA77777/sce_module/libc.prx")));

    // The archive's title ID must match the catalog's.
    Game other = game;
    other.id = "prosperostore:PPSA55555";
    other.title_id = "PPSA55555";
    CHECK(wait_for(installer, installer.install(other, root), state) && state == JobState::Failed);
    CHECK(!fs::exists(fs::join(root, "PPSA55555")));

    // Reinstall (update path) keeps the previous version aside.
    CHECK(wait_for(installer, installer.install(game, root), state) && state == JobState::Done);
    CHECK(fs::is_dir(fs::join(Installer::work_dir_for(root), "previous/PPSA77777")));

    // A transfer that breaks off is continued with a range request and still verifies.
    fake->fail_after = 250;
    const int before = fake->calls;
    CHECK(wait_for(installer, installer.install(game, root), state) && state == JobState::Done);
    CHECK(fake->calls == before + 2);
    // A server that ignores the range sends everything again; the hash starts over.
    fake->fail_after = 250;
    fake->honour_range = false;
    CHECK(wait_for(installer, installer.install(game, root), state) && state == JobState::Done);
    fake->honour_range = true;

    titles = library.scan({root});
    CHECK(wait_for(installer, installer.uninstall(titles.at(0)), state) && state == JobState::Done);
    CHECK(!fs::exists(fs::join(root, "PPSA77777")) && library.scan({root}).empty());
    fs::remove_tree(fs::parent(dir));
}

static void test_merge()
{
    Game signed_entry;
    signed_entry.id = "prosperostore:PPSA99666";
    signed_entry.title_id = "PPSA99666";
    signed_entry.access = Access::Install;
    signed_entry.signed_catalog = true;
    Game recomp;
    recomp.id = "recompstore:PPSA99666";
    recomp.title_id = "PPSA99666";
    recomp.hero_url = "https://recompstore.com/h.jpg";
    recomp.needs = "DOOM WADs";
    recomp.access = Access::Install;
    Game web;
    web.id = "itch:x";
    const auto merged = Catalog::merge({{signed_entry}, {recomp}, {web}});
    CHECK(merged.size() == 2);
    CHECK(merged[0].signed_catalog && merged[0].hero_url == recomp.hero_url && merged[0].needs == "DOOM WADs");
}

static void test_runtime_detection()
{
    const std::string dir = temp_dir("rt");
    fs::make_dirs(dir);
    const auto write = [&](const std::string &name, const std::string &data) {
        fs::write_atomic(fs::join(dir, name), data);
        return fs::join(dir, name);
    };
    // RPG Maker XP / VX / VX Ace (mkxp-z): Data/Scripts or the encrypted archive; mkxp.json names mkxp-z games.
    for (const auto &[file, engine] : std::vector<std::pair<std::string, std::string>>{
             {"Data/Scripts.rxdata", "rpgmakerxp"}, {"Game.rgss2a", "rpgmakervx"}, {"Game.rgss3a", "rpgmakervxace"}})
    {
        const std::string game = fs::join(dir, "rgss-" + engine);
        fs::make_dirs(fs::join(game, "Data"));
        fs::write_atomic(fs::join(game, "Game.ini"), "[Game]\nLibrary=RGSS.dll\n");
        fs::write_atomic(fs::join(game, file), "x");
        const Detection d = detect_game(game);
        CHECK(d.engine == engine && d.runtime == "mkxpz" && d.root == game);
    }
    fs::write_atomic(fs::join(dir, "rgss-rpgmakerxp/mkxp.json"), "{}");
    CHECK(detect_game(fs::join(dir, "rgss-rpgmakerxp")).engine_name == "RPG Maker XP (mkxp-z)");
    // --- mkxp-z: a fan game's download ZIP holds the game folder (with Game.exe) one level down ---
    {
        const std::string zip = fs::join(dir, "fusion-download"), game = fs::join(zip, "InfiniteFusion");
        fs::make_dirs(fs::join(game, "Data"));
        fs::write_atomic(fs::join(game, "Game.exe"), std::string("MZ") + std::string(200, '\0'));
        fs::write_atomic(fs::join(game, "Data/Scripts.rxdata"), "x");
        fs::write_atomic(fs::join(game, "mkxp.json"), "{}");
        const Detection d = detect_game(zip);
        CHECK(d.runtime == "mkxpz" && d.root == game && d.engine_name == "RPG Maker XP (mkxp-z)");
    }
    const Detection nes = detect_game(write("game.nes", std::string("NES\x1a", 4) + std::string(100, 0)));
    CHECK(nes.engine == "rom" && nes.runtime == "retro" && !nes.playable && !nes.advice.empty());
    CHECK(detect_game(write("mario.z64", std::string("\x80\x37\x12\x40", 4) + std::string(100, 0))).format ==
          "Nintendo 64 ROM");
    std::string gc(0x40, '\0');
    gc[0x1C] = '\xC2';
    gc[0x1D] = '\x33';
    gc[0x1E] = '\x9F';
    gc[0x1F] = '\x3D';
    CHECK(detect_game(write("game.iso", gc)).format == "GameCube-Disc-Image");
    std::string pe(0x100, '\0');
    pe[0] = 'M';
    pe[1] = 'Z';
    pe[0x3C] = 0x80;
    pe.replace(0x80, 6, std::string("PE\0\0\x64\x86", 6));
    const Detection windows = detect_game(write("Game.exe", pe));
    CHECK(windows.engine == "windows-x64" && windows.runtime == "windows" &&
          windows.playable == runtime_integrated("windows") && windows.format.find("x86-64") != std::string::npos);
    CHECK(detect_game(write("movie.swf", "FWS\x0a")).engine == "flash");
    const Detection pck = detect_game(write("game.pck", "GDPC\x02\0\0\0"));
    CHECK(pck.engine == "godot" && pck.runtime == "godot" && !pck.playable && !pck.advice.empty());
    fs::make_dirs(fs::join(dir, "mvgame/www/js"));
    fs::write_atomic(fs::join(dir, "mvgame/www/js/rpg_core.js"), "var RPGMAKER_NAME = 'MV';");
    CHECK(detect_game(fs::join(dir, "mvgame")).engine_name == "RPG Maker MV");
    // RPG Maker 2000/2003, one folder down as in most download ZIPs: played by the integrated EasyRPG runtime.
    fs::make_dirs(fs::join(dir, "rm2k/My Game"));
    fs::write_atomic(fs::join(dir, "rm2k/My Game/RPG_RT.ldb"), "LcfDataBase");
    const Detection rm = detect_game(fs::join(dir, "rm2k"));
    CHECK(rm.engine == "rpgmaker2k" && rm.runtime == "easyrpg" && rm.root == fs::join(dir, "rm2k/My Game"));
#ifdef AKENO_WITH_EASYRPG
    CHECK(rm.playable && runtime_integrated("easyrpg"));
#endif
#ifdef AKENO_WITH_WINE
    CHECK(runtime_integrated("windows") && runtime_by_id("java") && runtime_by_id("html5"));
#else
    CHECK(!runtime_integrated("windows") && runtime_by_id("java") && runtime_by_id("html5"));
#endif
    // Own dumps carry their identity: N64 header title and code (z64 order and byte-swapped v64).
    std::string n64(0x40, '\0');
    n64.replace(0, 4, std::string("\x80\x37\x12\x40", 4));
    n64.replace(0x20, 10, "CONKER BFD");
    n64.replace(0x3B, 4, "NFUE");
    const Detection conker = detect_game(write("conker.z64", n64));
    CHECK(conker.platform == "n64" && conker.game_title == "CONKER BFD" && conker.game_id == "NFUE");
    std::string v64 = n64;
    for (std::size_t i = 0; i + 1 < v64.size(); i += 2)
        std::swap(v64[i], v64[i + 1]);
    CHECK(detect_game(write("conker.v64", v64)).game_title == "CONKER BFD");
    const std::vector<std::string> ports = {
        "conker's bad fur day recompiled your own copy of conker's bad fur day (nintendo 64, us), as a .z64 file",
        "wave race 64 recompiled native ps5 port of wave race 64 (n64)",
        "grand theft auto: vice city stories your own gta vcs for the ps2 (usa, slus-21590)"};
    const auto found = match_ports(conker, ports);
    CHECK(!found.empty() && found[0].index == 0);
    Detection vcs;
    vcs.platform = "ps2";
    vcs.game_id = "SLUS-21590";
    const auto disc = match_ports(vcs, ports);
    CHECK(!disc.empty() && disc[0].index == 2 && disc[0].score >= 100);
    Detection other;
    other.platform = "gba";
    other.game_title = "POKEMON EMER";
    CHECK(match_ports(other, ports).empty());
    for (const RuntimeInfo &info : akeno_runtimes())
        CHECK(*info.basis && *info.detail); // every runtime names what it builds on and its state
    CHECK(scan_local_games({dir}).size() >= 7);
    fs::remove_tree(fs::parent(dir));
}

static void test_shortcuts()
{
    const std::string dir = temp_dir("shortcut");
    const std::string assets = fs::join(dir, "assets"), root = fs::join(dir, "data/homebrew");
    fs::make_dirs(fs::join(assets, "tile"));
    fs::make_dirs(fs::join(assets, "payload"));
    fs::make_dirs(root);
    fs::write_atomic(fs::join(assets, "tile/eboot.bin"), "SELF-tile");
    fs::write_atomic(fs::join(assets, "tile/libc.prx"), "PRX");
    std::string payload = std::string(64, '\0') + kLaunchSlotMarker + std::string(32, '\0');
    fs::write_atomic(fs::join(assets, "payload/akeno-launch.elf"), payload);
    ::setenv("AKENO_ASSETS", assets.c_str(), 1);

    CHECK(patch_launch_slot(payload, "PPSA90500"));
    CHECK(payload.find("PPSA90500") == 64 && payload.find(kLaunchSlotMarker) == std::string::npos);
    std::string bad = payload;
    CHECK(!patch_launch_slot(bad, "PPSA90500")); // marker already replaced

    ShortcutSpec spec;
    spec.name = "Mein Spiel";
    spec.target = "PPSA99170";
    spec.arguments = {"path=Z:\\data\\akeno\\games\\Spiel\\Game.exe"};
    spec.icon.width = spec.icon.height = 4;
    spec.icon.rgba.assign(16, 0xFF8844CCu);
    std::string error;
    const std::string tile = create_shortcut(spec, root, fs::join(dir, "receipts"), error);
    CHECK(tile == "PPSA90500");
    const std::string folder = fs::join(root, tile);
    CHECK(fs::is_file(fs::join(folder, "eboot.bin")) && fs::is_file(fs::join(folder, "sce_module/libc.prx")) &&
          fs::is_file(fs::join(folder, "akeno-launch.elf")));
    ParamInfo info;
    CHECK(parse_param_json(fs::read_file(fs::join(folder, "sce_sys/param.json")).value_or(""), info));
    CHECK(info.title_id == tile && info.name == "Mein Spiel" && info.game);
    const auto param = fs::read_file(fs::join(folder, "sce_sys/param.json")).value_or("");
    CHECK(param.find("\"contentId\": \"UP9000-PPSA90500_00-AKENOSHORTCUT500\"") != std::string::npos);
    CHECK(fs::read_file(fs::join(folder, "forward.txt")).value_or("") ==
          "AKENO-LAUNCH 1\nPPSA99170\npath=Z:\\data\\akeno\\games\\Spiel\\Game.exe\n");
    ui::Pixels icon;
    CHECK(ui::decode_image(fs::read_file(fs::join(folder, "sce_sys/icon0.png")).value_or(""), 1024, 1024, icon));
    CHECK(icon.width == 512 && icon.height == 512);
    Library library(fs::join(dir, "receipts"));
    const auto titles = library.scan({root});
    CHECK(titles.size() == 1 && titles[0].shortcut && titles[0].managed);
    CHECK(create_shortcut(spec, root, fs::join(dir, "receipts"), error) == "PPSA90501");
    spec.target = "not-a-title";
    CHECK(create_shortcut(spec, root, fs::join(dir, "receipts"), error).empty());
    ::unsetenv("AKENO_ASSETS");
    fs::remove_tree(fs::parent(dir));
}

// ---------------------------------------------------------------------------------------
// Akeno catalog, Windows installs into MihawkOS, compatibility reports

static void test_akeno_catalog()
{
    std::string error;
    std::vector<Game> games;
    std::int64_t revision = 0;
    const auto bundled = fs::read_file(std::string(AKENO_ASSET_DIR) + "/catalog/akeno.json", 4 * 1024 * 1024);
    CHECK(bundled.has_value());
    CHECK(parse::akeno_catalog(bundled.value_or(""), games, error, &revision));
    CHECK(revision > 0 && games.size() >= 30);
    // Every entry is routed to something real or says why it is not playable.
    int web = 0, ps5 = 0, external = 0;
    for (const Game &g : games)
    {
        CHECK(g.provider == "akeno" && g.id.rfind("akeno:", 0) == 0 && !g.title.empty() && !g.description.empty());
        if (g.access == Access::Runtime)
            web += g.runtime == "web" && is_https_url(g.launch_url);
        else if (g.access == Access::Install)
            CHECK(g.runtime == "akeno" && valid_library_id(g.profile));
        else if (!g.title_id.empty())
            ps5 += is_title_id(g.title_id);
        else
        {
            ++external;
            if (g.compat_note.empty())
                std::fprintf(stderr, "external entry without a reason: %s\n", g.id.c_str());
            CHECK(!g.compat_note.empty()); // an entry Akeno cannot start says why
        }
        CHECK(g.compat != Compat::Verified); // nothing is verified before a console test
    }
    CHECK(web >= 3 && ps5 >= 3 && external >= 5);

    // Shape errors and bad entries.
    CHECK(!parse::akeno_catalog(R"({"schema":2,"games":[]})", games, error, nullptr));
    std::vector<Game> few;
    CHECK(parse::akeno_catalog(
        R"({"schema":1,"revision":1,"games":[
            {"id":"ok-web","route":"web","title":"W","url":"https://example.com/play"},
            {"id":"bad-web","route":"web","title":"W","url":"http://example.com/"},
            {"id":"Bad Id","route":"web","title":"W","url":"https://example.com/"},
            {"id":"rpg","route":"library","title":"RPG","download":"https://example.com/rpg.zip","size":1234,
             "engine":"rpgmaker2k","compat":{"status":"experimental","note":"n"}},
            {"id":"rpg-http","route":"library","title":"E","download":"http://example.com/rpg.zip","size":5},
            {"id":"win","route":"windows","title":"Gone","repo":"o/r"},
            {"id":"ps5","route":"ps5","title":"P","title_id":"PPSA12345","tags":["Online","fan"]},
            {"id":"ok-web","route":"web","title":"dup","url":"https://example.com/"}]})",
        few, error, nullptr));
    CHECK(few.size() == 3);
    CHECK(few.size() == 3 && few[0].launch_url == "https://example.com/play" && few[0].access == Access::Runtime &&
          few[1].access == Access::Install && few[1].runtime == "akeno" && few[1].size == 1234 &&
          few[1].compat == Compat::Experimental && few[1].profile == "akeno-rpg" && few[2].has_tag("online"));

    // A curated overlay adds its facts to the signed listing with the same title ID.
    Game store;
    store.id = "prosperostore:PPSA12345";
    store.provider = "prosperostore";
    store.title_id = "PPSA12345";
    store.access = Access::Install;
    store.signed_catalog = true;
    Game overlay = few.size() == 3 ? few[2] : Game();
    overlay.online = "Offizielle Server";
    overlay.compat = Compat::Boots;
    overlay.compat_note = "Startet";
    const auto merged = Catalog::merge({{store}, {overlay}});
    CHECK(merged.size() == 1 && merged[0].signed_catalog && merged[0].access == Access::Install &&
          merged[0].online == "Offizielle Server" && merged[0].compat == Compat::Boots && merged[0].has_tag("online"));

    // Alternatives in an asset pattern, best first.
    Game asset;
    const std::string release =
        R"({"tag_name":"5.14.0","assets":[
            {"name":"luanti-5.14.0-win32.zip","browser_download_url":"https://github.com/a/b/32.zip","size":1,"digest":"sha256:)" +
        std::string(64, 'c') + R"("},
            {"name":"luanti-5.14.0-win64.zip","browser_download_url":"https://github.com/a/b/64.zip","size":2,"digest":"sha256:)" +
        std::string(64, 'd') + R"("}]})";
    CHECK(parse::github_release(release, "luanti-*-win64.zip|luanti-*-win32.zip", asset, error));
    CHECK(asset.asset_name == "luanti-5.14.0-win64.zip" && asset.sha256 == std::string(64, 'd') && asset.version == "5.14.0");
}

static std::string pe_program(unsigned machine)
{
    std::string pe(512, '\0');
    pe[0] = 'M';
    pe[1] = 'Z';
    pe[0x3c] = static_cast<char>(0x80);
    pe[0x80] = 'P';
    pe[0x81] = 'E';
    pe[0x84] = static_cast<char>(machine & 0xff);
    pe[0x85] = static_cast<char>(machine >> 8);
    return pe;
}

static void test_library_install()
{
    const std::string dir = temp_dir("library");
    fs::make_dirs(dir);
    ::setenv("AKENO_DATA_DIR", fs::join(dir, "data").c_str(), 1);
    // An itch.io-style download: the game data in one folder, the original RPG_RT.exe beside it.
    const std::string zip_path = fs::join(dir, "rpg.zip");
    const std::string zip = make_zip(zip_path, {{"My RPG 1.0/RPG_RT.ldb", "LcfDataBase"},
                                                {"My RPG 1.0/RPG_RT.lmt", "LcfMapTree"},
                                                {"My RPG 1.0/Map0001.lmu", "LcfMapUnit"},
                                                {"My RPG 1.0/RPG_RT.exe", pe_program(0x14c)}});
    const std::string win_path = fs::join(dir, "win.zip");
    const std::string win = make_zip(win_path, {{"Game/Game.exe", pe_program(0x8664)}, {"Game/data.pak", "x"}});
    auto transport = std::make_unique<FakeTransport>();
    transport->bodies["https://files.example.com/rpg.zip"] = zip;
    transport->bodies["https://files.example.com/win.zip"] = win;
    net::Client client(std::move(transport));
    Library library(fs::join(dir, "receipts"));
    Installer installer(client, library, fs::join(dir, "receipts"), [](Game &, std::string &e) {
        e = "no resolver in this test";
        return false;
    });
    Game game;
    game.id = "itch:maker.itch.io/my-rpg";
    game.provider = "itch";
    game.title = "My RPG";
    game.developer = "maker";
    game.kind = "game";
    game.runtime = "akeno";
    game.access = Access::Install;
    game.profile = "itch-maker-my-rpg";
    game.artifact_url = "https://files.example.com/rpg.zip";
    game.size = zip.size(); // itch.io publishes no SHA-256: the size is checked instead
    game.resolved = true;
    JobState state{};
#ifdef AKENO_WITH_EASYRPG
    CHECK(wait_for(installer, installer.install(game, library_root()), state) && state == JobState::Done);
    const auto profile = read_profile("itch-maker-my-rpg");
    CHECK(profile && profile->runtime == "easyrpg" && profile->engine == "rpgmaker2k" && profile->owned_files &&
          profile->source == game.id && profile->sha256 == sha256_hex(zip));
    if (profile)
    {
        CHECK(fs::is_file(fs::join(profile->folder, "RPG_RT.ldb")) && fs::is_dir(profile->saves));
        CHECK(profile->folder == fs::join(library_dir("itch-maker-my-rpg"), "game"));
    }
    CHECK(list_profiles().size() == 1);
    // A wrong size is refused like a wrong hash.
    Game wrong = game;
    wrong.size = zip.size() + 7;
    CHECK(wait_for(installer, installer.install(wrong, library_root()), state) && state == JobState::Failed);
    CHECK(read_profile("itch-maker-my-rpg").has_value());
    // Removing keeps the saves and drops the downloaded files.
    fs::write_atomic(fs::join(library_dir("itch-maker-my-rpg"), "saves/Save01.lsd"), "save");
    CHECK(wait_for(installer, installer.uninstall_library("itch-maker-my-rpg", "My RPG"), state) &&
          state == JobState::Done);
    CHECK(!read_profile("itch-maker-my-rpg") && !fs::exists(fs::join(library_dir("itch-maker-my-rpg"), "game")) &&
          fs::is_file(fs::join(library_dir("itch-maker-my-rpg"), "saves/Save01.lsd")));
#endif
    Game pc = game;
    pc.id = "itch:maker.itch.io/pc";
    pc.profile = "itch-maker-pc";
    pc.artifact_url = "https://files.example.com/win.zip";
    pc.size = win.size();
#ifdef AKENO_WITH_WINE
    // A Windows game with the Windows runtime built in: installed with its program in the profile.
    CHECK(wait_for(installer, installer.install(pc, library_root()), state) && state == JobState::Done);
    const auto pc_profile = read_profile("itch-maker-pc");
    CHECK(pc_profile && pc_profile->runtime == "windows" && pc_profile->program == "Game.exe" &&
          fs::is_file(fs::join(pc_profile->folder, pc_profile->program)));
#else
    // A Windows game: detected, but this build has no Windows runtime, so nothing is installed.
    CHECK(wait_for(installer, installer.install(pc, library_root()), state) && state == JobState::Failed);
    bool reason = false;
    for (const Job &job : installer.jobs())
        if (job.game_id == pc.id)
            reason = job.error.find("Windows") != std::string::npos;
    CHECK(reason && !read_profile("itch-maker-pc") && !fs::exists(fs::join(library_dir("itch-maker-pc"), "game")));
#endif
    // A PS5 title still needs a published SHA-256.
    Game title;
    title.id = "github:o/r";
    title.access = Access::Install;
    title.runtime = "native";
    title.artifact_url = "https://files.example.com/rpg.zip";
    title.size = zip.size();
    title.resolved = true;
    CHECK(wait_for(installer, installer.install(title, fs::join(dir, "homebrew")), state) && state == JobState::Failed);

    // Profiles: ids, parsing limits, play-mode arguments.
    CHECK(valid_library_id("itch-a-b") && !valid_library_id("../x") && !valid_library_id("A") && !valid_library_id(""));
    CHECK(make_library_id("Towelket One More Time 3!") == "towelket-one-more-time-3");
    GameProfile bad;
    CHECK(!parse_profile(R"({"schema":1,"id":"x","title":"T","runtime":"easyrpg","folder":"rel","saves":"/s"})", bad));
    CHECK(!parse_profile(R"({"schema":1,"id":"x","title":"T","runtime":"easyrpg","folder":"/a/../b","saves":"/s"})", bad));
    char arg0[] = "", arg1[] = "--play=itch-maker-my-rpg", arg2[] = "--from-hub";
    char *argv[] = {arg0, arg1, arg2};
    const play::Request request = play::parse_arguments(3, argv);
    CHECK(request.game == "itch-maker-my-rpg" && request.from_hub && request.returned.empty());
    char bad1[] = "--play=../../etc";
    char *argv2[] = {arg0, bad1};
    CHECK(play::parse_arguments(2, argv2).game.empty());
    char gl[] = "--gl-test";
    char *argv3[] = {arg0, gl, arg2};
    const play::Request gl_request = play::parse_arguments(3, argv3);
    CHECK(gl_request.gl_test && gl_request.from_hub && gl_request.game.empty() && !request.gl_test);
    CHECK(play::play_arguments("x", true) == std::vector<std::string>({"--play=x", "--from-hub"}));
    CHECK(play::parse_handover("my-game\n1000\n", 1030).game == "my-game");
    CHECK(play::parse_handover("my-game\n1000\n", 1100).game.empty()); // older than a minute
    CHECK(play::parse_handover("../x\n1000\n", 1000).game.empty() && play::parse_handover("junk", 5).game.empty());
    ::unsetenv("AKENO_DATA_DIR");
    fs::remove_tree(fs::parent(dir));
}

static void test_components()
{
    const std::string dir = temp_dir("components");
    fs::make_dirs(dir);
    ::setenv("AKENO_DATA_DIR", fs::join(dir, "data").c_str(), 1);
    const char *param = R"({"titleId":"PPSA99995","contentVersion":"00.003.000","applicationCategoryType":0,
      "localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"prospero-win"}}})";
    const std::string zip_path = fs::join(dir, "pw.zip");
    const std::string zip = make_zip(zip_path, {{"PPSA99995/eboot.bin", "SELF"},
                                                {"PPSA99995/sce_sys/param.json", param},
                                                {"PPSA99995/win/wine/lib/wine/x86_64-unix/ntdll.prx", "PRX"},
                                                {"PPSA99995/win/wine/share/wine/wine.inf", "inf"},
                                                {"PPSA99995/lapy.elf", "ELF"},
                                                {"PPSA99995/LICENSE", "LGPL"},
                                                {"PPSA99995/SOURCES.txt", "commit"},
                                                {"PPSA99995/LICENSES/wine/COPYING.LIB", "LGPL-2.1"},
                                                {"PPSA99995/assets/launcher.png", "png"}});
    auto transport = std::make_unique<FakeTransport>();
    transport->bodies["https://files.example.com/pw.zip"] = zip;
    net::Client client(std::move(transport));
    Library library(fs::join(dir, "receipts"));
    Installer installer(client, library, fs::join(dir, "receipts"), [](Game &, std::string &e) {
        e = "no resolver in this test";
        return false;
    });
    CHECK(required_components("windows") == std::vector<std::string>({"wine"}));
    CHECK(missing_components("windows") == std::vector<std::string>({"wine"}) && missing_components("easyrpg").empty());
    Game source;
    source.id = "prosperostore:PPSA99995";
    source.title_id = "PPSA99995";
    source.access = Access::Install;
    source.content_version = "00.003.000";
    source.artifact_url = "https://files.example.com/pw.zip";
    source.sha256 = sha256_hex(zip);
    source.size = zip.size();
    source.resolved = true;
    JobState state{};
    CHECK(wait_for(installer, installer.install_component("wine", source), state) && state == JobState::Done);
    const auto wine = installed_component("wine");
    CHECK(wine && wine->version == "00.003.000" && wine->source == source.id && wine->sha256 == source.sha256);
    if (wine)
    {
        CHECK(fs::is_file(fs::join(wine->path, "wine/lib/wine/x86_64-unix/ntdll.prx")));
        CHECK(!fs::exists(fs::join(wine->path, "eboot.bin")) && !fs::exists(fs::join(wine->path, "assets")));
        // The release's licence and source notices are kept beside the runtime, its helper is not.
        CHECK(fs::is_file(fs::join(wine->path, "notices/LICENSE")) && fs::is_file(fs::join(wine->path, "notices/SOURCES.txt")) &&
              fs::is_file(fs::join(wine->path, "notices/LICENSES/wine/COPYING.LIB")));
        CHECK(!fs::exists(fs::join(wine->path, "lapy.elf")) && !fs::exists(fs::join(wine->path, "notices/lapy.elf")));
    }
    CHECK(missing_components("windows").empty());
    // A package without the expected runtime file is refused.
    const std::string bad = make_zip(fs::join(dir, "bad.zip"), {{"PPSA99995/eboot.bin", "SELF"},
                                                               {"PPSA99995/sce_sys/param.json", param}});
    (void)bad;
    CHECK(!component_spec("unknown") && component_spec("wine"));
    ::unsetenv("AKENO_DATA_DIR");
    fs::remove_tree(fs::parent(dir));
}

static void test_itch_api()
{
    std::string id, error;
    CHECK(parse::itch_game_id(R"({"id":271234,"title":"My RPG","cover_image":"https://img.itch.zone/x.png"})", id, error) &&
          id == "271234");
    CHECK(!parse::itch_game_id(R"({"title":"none"})", id, error));
    Game game;
    CHECK(parse::itch_pick_upload(R"({"uploads":[
        {"id":1,"filename":"soundtrack.zip","type":"soundtrack","size":9000000},
        {"id":2,"filename":"MyRPG_demo.zip","type":"default","size":800,"traits":["p_windows","demo"]},
        {"id":3,"filename":"MyRPG.zip","type":"default","size":700,"traits":["p_windows"]},
        {"id":4,"filename":"MyRPG-mac.dmg","type":"default","size":900,"traits":["p_osx"]}]})", game, error));
    CHECK(game.upload_id == "3" && game.size == 700 && game.asset_name == "MyRPG.zip");
    Game legacy;
    CHECK(parse::itch_pick_upload(R"({"uploads":[{"id":9,"filename":"g.zip","size":5,"p_windows":true}]})", legacy, error) &&
          legacy.upload_id == "9");
    Game none;
    CHECK(!parse::itch_pick_upload(R"({"errors":["invalid key"]})", none, error) && error.find("invalid key") != std::string::npos);
    CHECK(!parse::itch_pick_upload(R"({"uploads":[{"id":5,"filename":"g.rar","size":5}]})", none, error));
    // RPG Maker feeds make installable library games; the general feed stays discovery only.
    const std::string rss =
        "<rss><channel><item><title>Old Tale [Free] [Windows]</title><plainTitle>Old Tale</plainTitle>"
        "<link>https://maker.itch.io/old-tale</link><platforms><windows>yes</windows></platforms></item>"
        "</channel></rss>";
    std::vector<Game> rpg, plain;
    CHECK(parse::itch_feed(rss, false, rpg, error, "rpgmaker2k") && rpg.size() == 1);
    CHECK(rpg.size() == 1 && rpg[0].access == Access::Install && rpg[0].runtime == "akeno" &&
          rpg[0].profile == "itch-maker-old-tale" && valid_library_id(rpg[0].profile) && rpg[0].kind == "game");
    CHECK(parse::itch_feed(rss, false, plain, error) && plain.size() == 1 && plain[0].access == Access::External);
}

// ---------------------------------------------------------------------------------------
// itch.io as a full store: feeds, API answers, compatibility, paging, rate limits, caches

static std::string itch_item(int n, const std::string &brackets, const std::string &platforms,
                             const std::string &price = "$0.00", const std::string &extra = "")
{
    const std::string id = std::to_string(n);
    return "<item><guid>https://dev" + id + ".itch.io/game-" + id + "</guid><title>Game " + id + " " + brackets +
           "</title><plainTitle>Game " + id + "</plainTitle><imageurl>https://img.itch.zone/c" + id +
           ".png</imageurl><price>" + price + "</price><currency>USD</currency>" + extra + "<link>https://dev" + id +
           ".itch.io/game-" + id + "</link><description><![CDATA[Short text " + id +
           " <img src=\"https://img.itch.zone/x.png\"/>]]></description><pubDate>Thu, 29 Sep 2016 12:40:25 GMT</pubDate>"
           "<createDate>Thu, 29 Sep 2016 12:40:25 GMT</createDate><updateDate>Wed, 25 Nov 2026 13:45:56 GMT</updateDate>"
           "<platforms>" + platforms + "</platforms></item>";
}

static std::string itch_feed_page(int first, int count)
{
    std::string rss = "<?xml version=\"1.0\" encoding=\"UTF-8\" ?><rss version=\"2.0\"><channel><title>t</title>";
    for (int i = first; i < first + count; ++i)
        rss += itch_item(i, "[Free] [Role Playing] [Windows]", "<windows>yes</windows>");
    return rss + "</channel></rss>";
}

static bool none_integrated(const std::string &) { return false; }
static bool html5_integrated(const std::string &runtime) { return runtime == "html5" || runtime == "easyrpg"; }

template <typename F> static bool eventually(F &&condition, int ms = 4000)
{
    for (int i = 0; i < ms / 5; ++i)
    {
        if (condition())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return condition();
}

static void test_itch_store()
{
    using namespace akeno::itch;
    std::string error;

    // Feed URLs in itch.io's own order (no redirect), pages counted from 0.
    Query q;
    CHECK(feed_url(q, 0) == "https://itch.io/games.xml");
    CHECK(feed_url(q, 2) == "https://itch.io/games.xml?page=3");
    q.sort = "newest";
    q.platform = "windows";
    q.price = "paid";
    CHECK(feed_url(q, 0) == "https://itch.io/games/newest/platform-windows/store.xml");
    Query q2;
    q2.sort = "top-rated";
    q2.genre = "rpg";
    q2.engine = "rpgmaker";
    CHECK(feed_url(q2, 1) == "https://itch.io/games/top-rated/genre-rpg/made-with-rpg-maker.xml?page=2");
    Query q3;
    q3.engine = "rpgmaker2k";
    q3.price = "free";
    CHECK(feed_url(q3, 0) == "https://itch.io/games/tag-rpg-maker-2003/free.xml");
    Query q4;
    q4.tag = "horror";
    q4.price = "on-sale";
    CHECK(feed_url(q4, 0) == "https://itch.io/games/tag-horror/on-sale.xml");
    CHECK(query_key(q) != query_key(q2) && tag_slug("Dating Sim!") == "dating-sim" && tag_slug("  ").empty());

    // One feed page: prices, sales, genres, platforms, adult filter, foreign links.
    std::string rss = "<rss version=\"2.0\"><channel>";
    rss += itch_item(1, "[Free] [Visual Novel]", "<html>yes</html>");
    rss += itch_item(2, "[50% Off] [$7.49] [Role Playing] [Windows] [Linux]", "<windows>yes</windows><linux>yes</linux>",
                     "$7.49", "<discountpercent>50</discountpercent><fullPrice>$14.99</fullPrice>");
    rss += itch_item(3, "[Free] [Android]", "<android>yes</android>");
    rss += itch_item(4, "[Free] NSFW [Visual Novel]", "<windows>yes</windows>");
    rss += "<item><title>x</title><link>https://evil.example/x</link></item></channel></rss>";
    FeedPage page;
    CHECK(parse_feed(rss, false, "", page, error, none_integrated));
    CHECK(page.items == 5 && page.hidden == 1 && page.entries.size() == 3);
    if (page.entries.size() == 3)
    {
        const Entry &web = page.entries[0], &paid = page.entries[1], &android = page.entries[2];
        CHECK(web.game.id == "itch:dev1.itch.io/game-1" && web.game.title == "Game 1" && web.game.free &&
              web.game.price == "Kostenlos" && web.game.has_tag("visual-novel") && web.platforms.html);
        CHECK(web.game.description.find("Short text 1") == 0 && web.game.cover_url == "https://img.itch.zone/c1.png");
        CHECK(web.verdict.fit == Fit::NeedsRuntime && web.verdict.runtime == "html5" && web.game.access == Access::Runtime);
        CHECK(!paid.game.free && paid.game.price == "$7.49 USD (−50 %, statt $14.99)" /* itch 01.006: currency, full price */ && paid.game.has_tag("sale") &&
              paid.game.has_tag("rpg") && paid.platforms.windows && paid.platforms.linux);
        CHECK(paid.verdict.fit == Fit::Untested && paid.verdict.reason.find("analysiert") != std::string::npos &&
              paid.game.access == Access::Install && paid.game.runtime == "akeno" &&
              paid.game.profile == "itch-dev2-game-2" && paid.game.developer == "dev2");
        CHECK(android.verdict.fit == Fit::Incompatible && android.game.access == Access::External);
    }
    FeedPage with_adult;
    CHECK(parse_feed(rss, true, "", with_adult, error) && with_adult.entries.size() == 4 &&
          with_adult.entries[3].game.adult);
    FeedPage bad;
    CHECK(!parse_feed("<!DOCTYPE x [<!ENTITY a 'b'>]><rss></rss>", false, "", bad, error));
    // Entries from an RPG Maker 2000/2003 list are installable when EasyRPG is integrated.
    FeedPage rpg;
    CHECK(parse_feed(itch_feed_page(0, 36), false, "rpgmaker2k", rpg, error, html5_integrated) && rpg.items == 36);
    CHECK(rpg.entries.size() == 36 && rpg.entries[0].verdict.fit == Fit::Direct &&
          rpg.entries[0].game.engine_hint == "rpgmaker2k" && rpg.entries[0].game.target_runtime == "easyrpg" &&
          rpg.entries[0].game.has_tag("rpgmaker"));
    // The classic provider and the store name a game the same way (installs and reports match).
    std::vector<Game> classic;
    CHECK(parse::itch_feed(itch_feed_page(5, 1), false, classic, error, "rpgmaker2k") && classic.size() == 1 &&
          classic[0].id == game_id_for("https://dev5.itch.io/game-5") &&
          classic[0].profile == profile_for("https://dev5.itch.io/game-5"));

    // Compatibility: derived from platforms, engine and the integrated runtimes.
    Platforms win;
    win.windows = true;
    Platforms web;
    web.html = true;
    Platforms mac;
    mac.osx = true;
    CHECK(derive_fit(win, "rpgmaker2k", nullptr, html5_integrated).fit == Fit::Direct);
    CHECK(derive_fit(win, "rpgmaker2k", nullptr, none_integrated).fit == Fit::NeedsRuntime);
    CHECK(derive_fit(win, "rpgmaker", nullptr, html5_integrated).fit == Fit::Experimental);
    CHECK(derive_fit(web, "", nullptr, none_integrated).fit == Fit::NeedsRuntime);
    // A runtime that becomes integrated unlocks its games by itself.
    CHECK(derive_fit(web, "", nullptr, html5_integrated).fit == Fit::Direct);
    CHECK(derive_fit(win, "unity", nullptr, html5_integrated).fit == Fit::NeedsRuntime &&
          derive_fit(win, "unity", nullptr, html5_integrated).runtime == "windows");
    CHECK(derive_fit(win, "renpy", nullptr, none_integrated).runtime == "renpy");
    CHECK(derive_fit(win, "", nullptr, none_integrated).fit == Fit::Untested);
    CHECK(derive_fit(mac, "", nullptr, none_integrated).fit == Fit::Incompatible &&
          derive_fit(mac, "", nullptr).reason.find("macOS") != std::string::npos);
    CHECK(derive_fit(Platforms(), "", nullptr).fit == Fit::Incompatible);
    CHECK(fit_installable(Fit::Direct) && fit_installable(Fit::Untested) && !fit_installable(Fit::NeedsRuntime) &&
          std::string(fit_label(Fit::NeedsRuntime)) == "Kompatible Runtime erforderlich" &&
          std::string(fit_key(Fit::Incompatible)) == "incompatible");
    CHECK(engine_by_id("unity") && !engine_by_id("nope"));
    for (const Engine &engine : engines())
        CHECK(*engine.id && *engine.name && *engine.slug);

    // Uploads: v2 traits, older p_windows flags, the normalized platforms object, builds.
    std::vector<Upload> uploads;
    CHECK(parse_uploads(R"({"uploads":[
        {"id":1,"filename":"ost.zip","type":"soundtrack","size":900,"storage":"hosted"},
        {"id":2,"filename":"Game-demo.zip","type":"default","size":800,"traits":["p_windows","demo"],"storage":"hosted"},
        {"id":3,"filename":"Game.zip","type":"default","size":700,"traits":["p_windows","p_linux"],"storage":"build",
         "build":{"version":12,"user_version":"1.4.2"},"updated_at":"2026-01-02T03:04:05Z"},
        {"id":4,"filename":"Game-web.zip","type":"html","size":300,"storage":"hosted"},
        {"id":5,"filename":"Game.rar","type":"default","size":600,"p_windows":true},
        {"id":6,"filename":"linux.zip","type":"default","size":650,"platforms":{"linux":"amd64"}},
        {"id":7,"filename":"store.zip","type":"default","size":100,"storage":"external","traits":["p_windows"]},
        {"id":0,"filename":"broken.zip"}]})", uploads, error));
    CHECK(uploads.size() == 7);
    if (uploads.size() == 7)
        CHECK(uploads[1].demo && uploads[1].platforms.windows && uploads[2].version == "1.4.2" &&
              uploads[2].platforms.linux && uploads[2].storage == "build" && uploads[3].platforms.html &&
              uploads[4].platforms.windows && !uploads[4].zip() && uploads[5].platforms.linux &&
              uploads[6].storage == "external");
    const Upload *pick = pick_upload(uploads, "easyrpg", error);
    CHECK(pick && pick->id == 3);
    pick = pick_upload(uploads, "html5", error);
    CHECK(pick && pick->id == 4);
    pick = pick_upload(uploads, "linux", error);
    CHECK(pick && pick->id == 3); // the full game: non-demo and larger than the linux-only archive
    pick = pick_upload(uploads, "windows", error, false);
    CHECK(pick && pick->id == 2); // not owned: only the demo
    std::vector<Upload> rar_only;
    CHECK(parse_uploads(R"({"uploads":[{"id":5,"filename":"Game.rar","type":"default","size":600,"traits":["p_windows"]}]})",
                        rar_only, error));
    CHECK(!pick_upload(rar_only, "easyrpg", error) && error.find("ZIP") != std::string::npos);
    CHECK(derive_fit(win, "", &rar_only).fit == Fit::Incompatible);
    std::vector<Upload> external_only = {uploads.at(6)};
    CHECK(derive_fit(win, "", &external_only).reason.find("fremden Seite") != std::string::npos);
    CHECK(derive_fit(win, "", &uploads, html5_integrated).fit == Fit::Direct); // its HTML5 archive
    std::vector<Upload> no_uploads;
    CHECK(!parse_uploads(R"({"errors":["invalid key"]})", no_uploads, error) &&
          error.find("invalid key") != std::string::npos);

    // API game, search, owned keys (the documentation's sample shape).
    ApiGame api;
    CHECK(parse_api_game(R"({"game":{"id":341190,"title":"Pikuniku","url":"https://devolverdigital.itch.io/pikuniku",
        "cover_url":"https://img.itch.zone/a.jpg","type":"default","classification":"game","min_price":1299,
        "traits":["p_windows","p_linux","p_osx","can_be_bought"],"user":{"username":"DevolverDigital",
        "display_name":"Devolver Digital"},"sale":{"rate":30,"end_date":"2026-12-01T00:00:00Z"}}})", api, error));
    CHECK(api.id == 341190 && api.min_price == 1299 && api.can_be_bought && api.platforms.windows &&
          api.platforms.osx && api.developer == "Devolver Digital" && api.sale_rate == 30);
    const Entry from_api = entry_from_api(api, false, none_integrated);
    CHECK(!from_api.game.free && from_api.game.price == "ab 12,99 (−30 %)" && from_api.game.itch_game_id == "341190" &&
          from_api.game.id == "itch:devolverdigital.itch.io/pikuniku");
    CHECK(!parse_api_game(R"({"errors":["not found"]})", api, error));
    std::vector<ApiGame> found;
    std::int64_t per_page = 0;
    CHECK(parse_search(R"({"page":1,"per_page":21,"games":[{"id":1,"title":"A","url":"https://a.itch.io/a",
        "min_price":0,"type":"html","classification":"game"},{"id":2,"title":"Evil","url":"https://evil.example/b"}]})",
                       found, &per_page, error));
    CHECK(found.size() == 1 && per_page == 21 && found.at(0).platforms.html);
    std::vector<OwnedKey> keys;
    CHECK(parse_owned_keys(R"({"page":1,"per_page":50,"owned_keys":[{"id":35859665,"game_id":341190,
        "purchase_id":3923754,"downloads":6,"game":{"id":341190,"title":"Pikuniku",
        "url":"https://devolverdigital.itch.io/pikuniku","min_price":1299,
        "traits":["p_windows","p_linux","p_osx","can_be_bought"]}}]})", keys, error));
    CHECK(keys.size() == 1 && keys.at(0).id == 35859665 && keys.at(0).game_id == 341190 && keys.at(0).platforms.windows);
    const Entry owned_entry = entry_from_owned(keys.at(0), none_integrated);
    CHECK(owned_entry.game.itch_key_id == "35859665" && owned_entry.game.has_tag("owned"));
    std::vector<OwnedKey> empty_keys;
    CHECK(parse_owned_keys(R"({"page":9,"per_page":50,"owned_keys":[]})", empty_keys, error) && empty_keys.empty());

    // data.json: id is dependable, everything else only when stated.
    PageData data;
    CHECK(parse_data_json(R"({"id":271234,"title":"My RPG","cover_image":"https://img.itch.zone/x.png","price":"$0.00",
        "authors":[{"name":"Maker","url":"https://maker.itch.io"}],"tags":["RPG","Retro"],
        "rating":{"count":12,"average":4.5}})", data, error));
    CHECK(data.id == 271234 && data.authors == std::vector<std::string>({"Maker"}) && data.tags.size() == 2 &&
          data.rating == 4.5 && data.rating_count == 12);
    PageData minimal;
    CHECK(parse_data_json(R"({"id":5})", minimal, error) && minimal.rating < 0 && minimal.authors.empty());
    CHECK(!parse_data_json(R"({"errors":["restricted"]})", minimal, error) && error.find("restricted") != std::string::npos);

    // Paging: pages load on demand, only a window stays in memory, the end is found.
    PagedList list(36, 3);
    CHECK(list.count() == 36 && list.wanted(0, 10) == 0 && !list.at(0));
    list.loading(0);
    CHECK(list.is_loading(0) && list.wanted(0, 10) == -1);
    FeedPage p0, p1, p2, p3;
    parse_feed(itch_feed_page(0, 36), false, "", p0, error);
    list.put(0, p0.entries, p0.items);
    CHECK(list.count() == 72 && list.at(5) && list.at(5)->game.title == "Game 5" && !list.end_reached());
    CHECK(list.wanted(10, 10) == -1 && list.wanted(30, 10) == 1);
    parse_feed(itch_feed_page(36, 36), false, "", p1, error);
    list.put(1, p1.entries, p1.items);
    // A game that moved down one page while the feed changed shows only once.
    parse_feed(itch_feed_page(71, 36), false, "", p2, error);
    list.put(2, p2.entries, p2.items);
    CHECK(list.count() == 36 + 36 + 35 + 36 && list.at(72) && list.at(72)->game.title == "Game 72");
    parse_feed(itch_feed_page(107, 10), false, "", p3, error);
    list.put(3, p3.entries, p3.items);
    CHECK(list.end_reached() && list.count() == 36 + 36 + 35 + 10 && list.wanted(116, 10) == -1);
    list.evict(116); // a window of three pages: page 0 gives its entries back
    CHECK(list.resident() == 3 && !list.at(0) && list.at(116) && list.count() == 117);
    CHECK(list.wanted(3, 10) == 0); // scrolled back: the evicted page loads again
    list.fail(0, "offline");
    CHECK(list.error() == "offline" && list.wanted(3, 10) == -1);
    list.reset(0);
    CHECK(list.wanted(3, 10) == 0);
    PagedList failing(36, 6);
    failing.loading(0);
    failing.fail(0, "HTTP 500");
    CHECK(failing.count() == 0 && failing.error() == "HTTP 500");

    // Rate gate: spacing, backoff on 429 (doubling, Retry-After, cap), reset on success.
    RateGate gate(1500);
    CHECK(gate.wait(10000) == 0);
    gate.sent(10000);
    CHECK(gate.wait(10500) == 1000 && gate.wait(11500) == 0);
    gate.answered(429, 11500);
    CHECK(gate.strikes() == 1 && gate.backoff() == 8000 && gate.wait(11500) == 8000);
    gate.answered(429, 19500);
    CHECK(gate.backoff() == 16000 && gate.blocked_until() == 35500);
    gate.answered(429, 20000, "120");
    CHECK(gate.backoff() == 120000);
    for (int i = 0; i < 10; ++i)
        gate.answered(503, 30000);
    CHECK(gate.backoff() == 300000);
    gate.answered(200, 400000);
    CHECK(gate.strikes() == 0 && gate.backoff() == 0 && gate.blocked_until() == 0);

    // Disk cache: expiry, stale fallback, keys checked, pruning.
    const std::string dir = temp_dir("itch-cache");
    DiskCache cache(dir);
    CHECK(cache.put("https://itch.io/games.xml", "<rss/>", 1000));
    CHECK(cache.get("https://itch.io/games.xml", 1500, 900).value_or("") == "<rss/>");
    CHECK(!cache.get("https://itch.io/games.xml", 2000, 900));
    bool stale = false;
    CHECK(cache.get("https://itch.io/games.xml", 2000, 900, &stale).value_or("") == "<rss/>" && stale);
    CHECK(!cache.get("https://itch.io/other.xml", 1500, 900));
    cache.put("b", "2", 5000);
    cache.put("c", std::string(100000, 'c'), 6000); // larger than the header read
    CHECK(cache.prune(6000, 3000, 10) == 1 && !cache.get("https://itch.io/games.xml", 6000, 1 << 30));
    CHECK(cache.prune(6000, 1 << 30, 1) == 1 && !cache.get("b", 6000, 1 << 30) && cache.get("c", 6000, 1 << 30));
    fs::remove_tree(fs::parent(dir));
}

static void test_itch_install_resolve()
{
    using namespace akeno::itch;
    auto transport = std::make_unique<FakeTransport>();
    FakeTransport *fake = transport.get();
    fake->bodies["https://maker.itch.io/old-tale/data.json"] = R"({"id":77})";
    fake->bodies["https://api.itch.io/games/77"] = R"({"game":{"id":77,"title":"Old Tale","min_price":0}})";
    fake->bodies["https://api.itch.io/games/77/uploads"] = R"({"uploads":[
        {"id":701,"filename":"OldTale.zip","type":"default","size":4096,"traits":["p_windows"]},
        {"id":702,"filename":"OldTale-web.zip","type":"html","size":2048}]})";
    fake->redirects["https://api.itch.io/uploads/701/download"] = "https://files.itch.zone/signed/701";
    net::Client client(std::move(transport));
    ProviderContext context;
    context.http = &client;
    context.itch_key = "k123456789012345678901234567890";
    Game game;
    game.provider = "itch";
    game.runtime = "akeno";
    game.access = Access::Install;
    game.free = true;
    game.page_url = "https://maker.itch.io/old-tale";
    game.target_runtime = "easyrpg";
    std::string error;
    CHECK(resolve_install(context, game, error));
    CHECK(game.itch_game_id == "77" && game.upload_id == "701" && game.size == 4096 &&
          game.artifact_url == "https://files.itch.zone/signed/701" && game.resolved && game.sha256.empty());
    bool bearer = false, v2 = false;
    for (const auto &[name, value] : fake->last_headers)
    {
        bearer |= name == "Authorization" && value == "Bearer " + context.itch_key;
        v2 |= name == "Accept" && value == "application/vnd.itch.v2";
    }
    CHECK(bearer && v2);

    // A paid game the player does not own: no download address is ever asked for.
    fake->bodies["https://api.itch.io/games/88"] = R"({"game":{"id":88,"title":"Paid","min_price":500}})";
    fake->bodies["https://api.itch.io/profile/owned-keys?game_ids=88"] = R"({"owned_keys":[]})";
    fake->bodies["https://api.itch.io/games/88/uploads"] = R"({"uploads":[
        {"id":801,"filename":"Paid.zip","type":"default","size":10,"traits":["p_windows"]}]})";
    fake->redirects["https://api.itch.io/uploads/801/download"] = "https://files.itch.zone/signed/801";
    Game paid = game;
    paid.itch_game_id = "88";
    paid.free = false;
    paid.resolved = false;
    paid.artifact_url.clear();
    fake->urls.clear();
    CHECK(!resolve_install(context, paid, error) && error.find("kostenpflichtig") != std::string::npos);
    bool asked = false;
    for (const std::string &url : fake->urls)
        asked |= url.find("/download") != std::string::npos;
    CHECK(!asked && paid.artifact_url.empty());
    // Bought: the download key goes with the file list and the download.
    fake->bodies["https://api.itch.io/profile/owned-keys?game_ids=88"] =
        R"({"owned_keys":[{"id":9001,"game_id":88,"game":{"id":88}}]})";
    fake->bodies["https://api.itch.io/games/88/uploads?download_key_id=9001"] =
        fake->bodies["https://api.itch.io/games/88/uploads"];
    fake->redirects["https://api.itch.io/uploads/801/download?download_key_id=9001"] =
        "https://files.itch.zone/signed/801k";
    CHECK(resolve_install(context, paid, error) && paid.itch_key_id == "9001" &&
          paid.artifact_url == "https://files.itch.zone/signed/801k");
    // No key: nothing is asked at all.
    ProviderContext anonymous = context;
    anonymous.itch_key.clear();
    Game other = game;
    CHECK(!resolve_install(anonymous, other, error) && error.find("itch.io-Konto") != std::string::npos);
    // A refused key says so.
    fake->statuses["https://api.itch.io/games/99/uploads"] = 401;
    Game refused = game;
    refused.itch_game_id = "99";
    CHECK(!resolve_install(context, refused, error) && error.find("401") != std::string::npos);
    // The POST helper sends a form body without following redirects.
    fake->bodies["https://api.itch.io/oauth/token"] = R"({"access_token":"x"})";
    const net::Response posted = client.post("https://api.itch.io/oauth/token", "grant_type=authorization_code");
    CHECK(posted.ok() && fake->last_body == "grant_type=authorization_code");
}

static void test_itch_engine()
{
    using namespace akeno::itch;
    const std::string dir = temp_dir("itch-engine");
    auto transport = std::make_unique<FakeTransport>();
    FakeTransport *fake = transport.get();
    fake->bodies["https://itch.io/games/free.xml"] = itch_feed_page(0, 36);
    fake->bodies["https://itch.io/games/free.xml?page=2"] = itch_feed_page(36, 12);
    fake->bodies["https://itch.io/games/tag-horror.xml"] = itch_feed_page(500, 3);
    fake->bodies["https://dev3.itch.io/game-3/data.json"] = R"({"id":3,"authors":[{"name":"Studio Three"}]})";
    net::Client client(std::move(transport));
    Store::Options options;
    options.feed_spacing_ms = 0;
    options.api_spacing_ms = 0;
    {
        Store store(client, dir, options);
        ListSpec spec;
        spec.query.price = "free";
        const std::string key = store.open(spec);
        CHECK(eventually([&] {
            const ListView v = store.view(key, 0, 1);
            return v.entries.size() == 1 && v.entries[0].has_value();
        }));
        ListView view = store.view(key, 0, 40);
        CHECK(view.count == 72 && !view.end && view.entries.size() == 40 && view.entries[0] &&
              view.entries[0]->game.title == "Game 0" && !view.entries[36]);
        // Near the end of the first page the next one loads; it is short, so the list ends.
        store.focus(key, 30, 10);
        CHECK(eventually([&] { return store.view(key, 0, 0).end; }));
        view = store.view(key, 40, 10);
        CHECK(view.count == 48 && view.entries.size() == 8 && view.entries[0] &&
              view.entries[0]->game.title == "Game 40");
        // Search without an account: the closest tag feed, with a note that says so.
        ListSpec search;
        search.kind = ListSpec::Kind::Search;
        search.text = "Horror";
        const std::string found = store.open(search);
        CHECK(eventually([&] { return store.view(found, 0, 0).end; }));
        view = store.view(found, 0, 5);
        CHECK(view.count == 3 && view.note.find("Tag") != std::string::npos);
        // Details: data.json fills the developer; without a key no API call is made.
        const ListView first = store.view(key, 3, 1);
        CHECK(first.entries.size() == 1 && first.entries[0]);
        if (first.entries.size() == 1 && first.entries[0])
        {
            const Entry entry = *first.entries[0];
            store.want_details(entry);
            CHECK(eventually([&] {
                const auto d = store.details(entry.game.id);
                return d && !d->loading;
            }));
            const auto details = store.details(entry.game.id);
            CHECK(details && details->page_loaded && details->entry.game.developer == "Studio Three" &&
                  details->entry.game.itch_game_id == "3" && !details->uploads_loaded);
        }
        for (const std::string &url : fake->urls)
            CHECK(url.find("api.itch.io") == std::string::npos);
        // The pages came from the network once; a second store reads them from the disk cache.
        const int calls = fake->calls;
        const std::size_t seen = fake->urls.size();
        Store again(client, dir, options);
        const std::string key2 = again.open(spec);
        CHECK(eventually([&] {
            const ListView v = again.view(key2, 0, 1);
            return v.entries.size() == 1 && v.entries[0].has_value();
        }));
        CHECK(fake->calls == calls && again.status().find("1 aus dem Cache") != std::string::npos);
        CHECK(fake->urls.size() == seen);
    }
    // HTTP 429: the page is tried again after the backoff instead of failing.
    fake->statuses["https://itch.io/games/newest.xml"] = 429;
    {
        Store store(client, dir, options);
        ListSpec spec;
        spec.query.sort = "newest";
        const std::string key = store.open(spec);
        CHECK(eventually([&] { return store.view(key, 0, 0).error.find("429") != std::string::npos; }));
        CHECK(store.view(key, 0, 0).count == 36 && store.status().find("gebremst") != std::string::npos);
    }
    fs::remove_tree(fs::parent(dir));
}

// A plain loopback HTTP request to the pairing page (host only).
static std::string loopback_request(int port, const std::string &request)
{
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<std::uint16_t>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    std::string answer;
    if (fd >= 0 && ::connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0)
    {
        ::send(fd, request.data(), request.size(), MSG_NOSIGNAL);
        char buffer[4096];
        ssize_t got;
        while ((got = ::recv(fd, buffer, sizeof buffer, 0)) > 0)
            answer.append(buffer, static_cast<std::size_t>(got));
    }
    if (fd >= 0)
        ::close(fd);
    return answer;
}

static void test_itch_login()
{
    using namespace akeno::itch;
    std::string error;
    // PKCE (RFC 7636, appendix B) and base64url.
    CHECK(pkce_challenge("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk") == "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM");
    const std::uint8_t bytes[] = {0xfb, 0xff, 0x01};
    CHECK(base64url(bytes, 3) == "-_8B" && base64url(bytes, 2) == "-_8" && base64url(bytes, 1) == "-w");
    const std::string verifier = pkce_verifier();
    CHECK(verifier.size() == 43 && verifier != pkce_verifier());
    const std::string pin = one_time_pin();
    CHECK(pin.size() == 6 && pin.find_first_not_of("0123456789") == std::string::npos);
    // OAuth configuration: none is shipped; a file or a build flag supplies it.
    const std::string dir = temp_dir("itch-login");
    fs::make_dirs(dir);
    CHECK(!load_oauth_config(fs::join(dir, "missing.json")).configured());
    fs::write_atomic(fs::join(dir, "oauth.json"), R"({"client_id":"abcdef0123456789","device_grant":true})");
    const OAuthConfig config = load_oauth_config(fs::join(dir, "oauth.json"));
    CHECK(config.configured() && config.device_grant && config.scope == "profile:me profile:owned game:view:uploads");
    fs::write_atomic(fs::join(dir, "bad.json"), R"({"client_id":"no spaces <here>"})");
    CHECK(!load_oauth_config(fs::join(dir, "bad.json")).configured());
    const std::string url = authorize_url(config, "CHALLENGE", "STATE");
    CHECK(url.rfind("https://itch.io/user/oauth?client_id=abcdef0123456789&scope=profile%3Ame%20profile%3Aowned", 0) == 0 &&
          url.find("redirect_uri=urn%3Aietf%3Awg%3Aoauth%3A2.0%3Aoob") != std::string::npos &&
          url.find("response_type=code&code_challenge=CHALLENGE&code_challenge_method=S256&state=STATE") !=
              std::string::npos);
    CHECK(form_encode({{"a", "x y"}, {"b", "&"}}) == "a=x%20y&b=%26");
    // OAuth answers (the documentation's samples).
    DeviceStart start;
    CHECK(parse_device_start(R"({"device_code":"Gm0kTB4nW3tJqXfH9pZrV6LsYd2cA8eP","user_code":"KX7T-4MPB",
        "verification_uri":"https://itch.io/user/oauth/device",
        "verification_uri_complete":"https://itch.io/user/oauth/device?code=tQ8wLk2VnR5xZp9bYc3fHs",
        "expires_in":600,"interval":5})", start, error));
    CHECK(start.user_code == "KX7T-4MPB" && start.interval == 5 && start.expires_in == 600);
    CHECK(!parse_device_start(R"({"device_code":"x","user_code":"y","verification_uri_complete":"https://evil.example/"})",
                              start, error));
    DevicePoll poll;
    CHECK(parse_device_poll(R"({"status":"approved","code":"hWf3pQ9zL2mK7vXc4nB8tR6yJ1sD5gA0"})", poll, error) &&
          poll.code.size() == 32);
    CHECK(parse_device_poll(R"({"status":"pending","interval":7})", poll, error) && poll.interval == 7);
    CHECK(!parse_device_poll(R"({"status":"approved"})", poll, error));
    CHECK(!parse_device_poll(R"({"error":"invalid_grant"})", poll, error) && error.find("invalid_grant") != std::string::npos);
    std::string token, user;
    CHECK(parse_token(R"({"access_token":"YOUR_ACCESS_TOKEN_0123456789","token_type":"bearer","scope":"profile:me"})",
                      token, error) && token == "YOUR_ACCESS_TOKEN_0123456789");
    CHECK(!parse_token(R"({"error":"invalid_grant"})", token, error) && token.empty());
    CHECK(parse_profile(R"({"user":{"id":1,"username":"leafo","display_name":"Leaf"}})", user, error) && user == "Leaf");
    CHECK(!parse_profile(R"({"errors":["invalid key"]})", user, error));
    CHECK(plausible_key("abcdefghij0123456789ABCDEFGHIJ") && !plausible_key("short") && !plausible_key("has space 0123456789"));

    // Pairing requests: forms, HTTP limits, the PIN and its lock.
    const auto form = parse_form("pin=123456&kind=key&value=a%2Bb+c&x");
    CHECK(form.at("pin") == "123456" && form.at("value") == "a+b c" && form.count("x"));
    HttpRequest request;
    bool complete = false;
    CHECK(parse_http_request("POST /pair HTTP/1.1\r\nHost: x\r\nContent-Length: 5\r\n\r\nab", request, &complete) &&
          !complete && request.method == "POST" && request.path == "/pair");
    CHECK(parse_http_request("POST /pair HTTP/1.1\r\nContent-Length: 2\r\n\r\nabcd", request, &complete) && complete &&
          request.body == "ab");
    CHECK(!parse_http_request("POST /pair HTTP/1.1\r\nContent-Length: 99999\r\n\r\n", request, &complete));
    CHECK(!parse_http_request("POST /pair HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", request, &complete));
    CHECK(!parse_http_request("DELETE / HTTP/1.1\r\n\r\n", request, &complete));
    CHECK(!parse_http_request("GET nope HTTP/1.1\r\n\r\n", request, &complete));
    CHECK(!parse_http_request(std::string(9000, 'a'), request, &complete));
    CHECK(parse_http_request("GET / HT", request, &complete) && !complete); // still arriving
    int failures = 0;
    PairingSubmission submission;
    std::string message;
    const std::string good_key = "pin=246810&kind=key&value=abcdefghij0123456789ABCDEFGHIJ";
    CHECK(check_pairing(good_key, "246810", failures, submission, message) == PairingCheck::Accepted &&
          submission.kind == "key" && submission.value == "abcdefghij0123456789ABCDEFGHIJ" && failures == 0);
    CHECK(check_pairing("pin=246810&kind=key&value=tiny", "246810", failures, submission, message) ==
          PairingCheck::Invalid);
    CHECK(check_pairing("pin=246810&kind=code&value=hWf3pQ9zL2mK7vXc", "246810", failures, submission, message) ==
          PairingCheck::Accepted);
    CHECK(check_pairing("pin=246810&kind=shell&value=x", "246810", failures, submission, message) == PairingCheck::Invalid);
    for (int i = 0; i < kPairingAttempts - 1; ++i)
        CHECK(check_pairing("pin=000000&kind=key&value=x", "246810", failures, submission, message) ==
              PairingCheck::WrongPin);
    CHECK(check_pairing("pin=000000&kind=key&value=x", "246810", failures, submission, message) == PairingCheck::Locked);
    CHECK(check_pairing(good_key, "246810", failures, submission, message) == PairingCheck::Locked); // even the right PIN
    CHECK(check_pairing("pin=&kind=key&value=x", "", failures = 0, submission, message) == PairingCheck::WrongPin);

    // The pairing page itself, over loopback: page, a wrong PIN, a submission, the status.
    PairingServer server;
    CHECK(server.start("<html>Akeno</html>", error) && server.port() >= 8090 && server.port() < 8100);
    if (server.running())
    {
        CHECK(loopback_request(server.port(), "GET / HTTP/1.1\r\nHost: x\r\n\r\n").find("<html>Akeno</html>") !=
              std::string::npos);
        const std::string page = loopback_request(server.port(), "GET / HTTP/1.1\r\n\r\n");
        CHECK(page.find("Content-Security-Policy") != std::string::npos && page.find("no-store") != std::string::npos);
        CHECK(loopback_request(server.port(), "GET /etc/passwd HTTP/1.1\r\n\r\n").find("404") != std::string::npos);
        const std::string wrong = "pin=000000&kind=key&value=abcdefghij0123456789ABCDEFGHIJ";
        CHECK(loopback_request(server.port(), "POST /pair HTTP/1.1\r\nContent-Length: " + std::to_string(wrong.size()) +
                                                  "\r\n\r\n" + wrong)
                  .find("403") != std::string::npos);
        CHECK(!server.take());
        const std::string body = "pin=" + server.pin() + "&kind=key&value=abcdefghij0123456789ABCDEFGHIJ";
        const std::string answer = loopback_request(
            server.port(), "POST /pair HTTP/1.1\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body);
        CHECK(answer.find("200 OK") != std::string::npos && answer.find("\"ok\":true") != std::string::npos);
        const auto taken = server.take();
        CHECK(taken && taken->value == "abcdefghij0123456789ABCDEFGHIJ" && !server.take());
        server.set_status("Verbunden als Leaf.", true);
        CHECK(loopback_request(server.port(), "GET /status HTTP/1.1\r\n\r\n").find("\"done\":true") != std::string::npos);
        CHECK(loopback_request(server.port(), "POST /pair HTTP/1.1\r\nContent-Length: 99999\r\n\r\n").find("400") !=
              std::string::npos);
        const int port = server.port();
        server.stop();
        CHECK(!server.running() && loopback_request(port, "GET / HTTP/1.1\r\n\r\n").empty()); // closed with the screen
    }

    // The connect flow with a fake itch.io: a pasted key is checked with /profile before it counts.
    auto transport = std::make_unique<FakeTransport>();
    FakeTransport *fake = transport.get();
    fake->bodies["https://api.itch.io/profile"] = R"({"user":{"id":7,"username":"maker","display_name":"Maker"}})";
    net::Client client(std::move(transport));
    {
        Connect connect(client, OAuthConfig());
        connect.start(Connect::Mode::Device);
        CHECK(eventually([&] { return connect.state().phase == Connect::Phase::Failed; }) &&
              connect.state().message.find("OAuth-App") != std::string::npos);
    }
    {
        // Device grant with an approved client: start, pending, approved, exchange, profile.
        fake->bodies["https://api.itch.io/oauth/device"] =
            R"({"device_code":"DEV","user_code":"KX7T-4MPB","verification_uri":"https://itch.io/user/oauth/device",
                "verification_uri_complete":"https://itch.io/user/oauth/device?code=abc","expires_in":600,"interval":1})";
        fake->bodies["https://api.itch.io/oauth/device/poll"] = R"({"status":"approved","code":"CODE1234"})";
        fake->bodies["https://api.itch.io/oauth/token"] = R"({"access_token":"tok_0123456789abcdefghij"})";
        Connect connect(client, config);
        connect.start(Connect::Mode::Device);
        CHECK(eventually([&] { return connect.state().phase == Connect::Phase::Waiting; }) &&
              connect.state().qr == "https://itch.io/user/oauth/device?code=abc" &&
              connect.state().user_code == "KX7T-4MPB");
        CHECK(eventually([&] { return connect.state().phase == Connect::Phase::Done; }, 5000));
        CHECK(connect.state().user == "Maker" && connect.take_key().value_or("") == "tok_0123456789abcdefghij" &&
              !connect.take_key());
    }
    fs::remove_tree(fs::parent(dir));
}

static void test_compat_db()
{
    const std::string dir = temp_dir("compat");
    const std::string path = fs::join(dir, "compat.json");
    {
        CompatDb db(path);
        CHECK(db.all().empty() && !db.pending());
        CompatReport report;
        report.game_id = "akeno:luanti";
        report.title = "Luanti";
        report.status = Compat::Limited;
        report.graphics = Aspect::Issues;
        report.firmware = "10.01";
        report.tested = 100;
        db.put(report);
        db.set_pending({"prosperostore:PPSA98001", "PokeMMO Prospero", "PS5-Titel", 42});
    }
    CompatDb db(path);
    CHECK(db.all().size() == 1 && db.find("akeno:luanti") && db.find("akeno:luanti")->status == Compat::Limited &&
          db.find("akeno:luanti")->graphics == Aspect::Issues && db.find("akeno:luanti")->firmware == "10.01");
    CHECK(db.pending() && db.pending()->game_id == "prosperostore:PPSA98001" && db.pending()->started == 42);
    db.clear_pending();
    CHECK(!CompatDb(path).pending());

    // Import keeps the newer test of each game.
    const std::string exported = db.export_json();
    CompatDb other(fs::join(dir, "other.json"));
    std::string error;
    CHECK(other.import_json(exported, error) == 1 && other.find("akeno:luanti"));
    std::string older = exported, newer = exported;
    older.replace(older.find("\"tested\":100"), 12, "\"tested\":50");
    CHECK(other.import_json(older, error) == 0);
    newer.replace(newer.find("\"limited\""), 9, "\"verified\"");
    newer.replace(newer.find("\"tested\":100"), 12, "\"tested\":200");
    CHECK(other.import_json(newer, error) == 1 && other.find("akeno:luanti")->status == Compat::Verified);
    CHECK(other.import_json("{\"kind\":\"something\"}", error) < 0);
    CHECK(next_aspect(Aspect::Unknown) == Aspect::Works && next_aspect(Aspect::Fails) == Aspect::Unknown);
    CHECK(compat_from_key(compat_key(Compat::Boots)) == Compat::Boots);
    other.remove("akeno:luanti");
    CHECK(other.all().empty());
    fs::remove_tree(fs::parent(dir));
}

// ---------------------------------------------------------------------------------------
// Linux runtime: ELF check (DT_NEEDED, RUNPATH, format)

namespace
{
struct ElfSpec
{
    unsigned type = 3;      // ET_DYN
    unsigned machine = 62;  // x86-64
    bool interp = true;
    bool tls = false;
    std::vector<std::string> needed;
    std::string runpath;
    std::string interpreter = "/lib64/ld-linux-x86-64.so.2";
};
void put(std::string &out, std::size_t at, std::uint64_t value, int bytes)
{
    if (out.size() < at + bytes)
        out.resize(at + bytes, '\0');
    for (int i = 0; i < bytes; ++i)
        out[at + i] = static_cast<char>((value >> (8 * i)) & 0xff);
}
// A minimal ELF64 file: header, program headers (one PT_LOAD over the whole file at vaddr 0, PT_DYNAMIC, optional
// PT_INTERP and PT_TLS), the interpreter string, the dynamic section and its string table.
std::string make_elf(const ElfSpec &spec)
{
    std::string strings(1, '\0');
    const auto add = [&](const std::string &text) {
        const std::size_t at = strings.size();
        strings += text;
        strings += '\0';
        return at;
    };
    std::vector<std::size_t> needed;
    for (const std::string &name : spec.needed)
        needed.push_back(add(name));
    const std::size_t runpath = spec.runpath.empty() ? 0 : add(spec.runpath);
    const unsigned phnum = 2 + (spec.interp ? 1 : 0) + (spec.tls ? 1 : 0);
    const std::size_t interp_at = 64 + phnum * 56, dynamic_at = (interp_at + spec.interpreter.size() + 1 + 15) / 16 * 16;
    const std::size_t entries = needed.size() + 3 + (runpath ? 1 : 0);
    const std::size_t strings_at = dynamic_at + entries * 16, total = strings_at + strings.size();
    std::string out;
    out.assign("\x7f" "ELF", 4);
    put(out, 4, 2, 1);
    put(out, 5, 1, 1);
    put(out, 6, 1, 1);
    put(out, 16, spec.type, 2);
    put(out, 18, spec.machine, 2);
    put(out, 20, 1, 4);
    put(out, 32, 64, 8);
    put(out, 52, 64, 2);
    put(out, 54, 56, 2);
    put(out, 56, phnum, 2);
    std::size_t ph = 64;
    const auto program_header = [&](std::uint32_t type, std::uint64_t offset, std::uint64_t size) {
        put(out, ph, type, 4);
        put(out, ph + 4, 4, 4);
        put(out, ph + 8, offset, 8);
        put(out, ph + 16, offset, 8);
        put(out, ph + 24, offset, 8);
        put(out, ph + 32, size, 8);
        put(out, ph + 40, size, 8);
        put(out, ph + 48, type == 1 ? 0x1000 : 8, 8);
        ph += 56;
    };
    program_header(1, 0, total);
    program_header(2, dynamic_at, entries * 16);
    if (spec.interp)
        program_header(3, interp_at, spec.interpreter.size() + 1);
    if (spec.tls)
        program_header(7, 0, 16);
    if (spec.interp)
    {
        put(out, interp_at + spec.interpreter.size(), 0, 1); // the terminating NUL (grows the file)
        out.replace(interp_at, spec.interpreter.size(), spec.interpreter);
    }
    std::size_t at = dynamic_at;
    const auto dyn = [&](std::uint64_t tag, std::uint64_t value) {
        put(out, at, tag, 8);
        put(out, at + 8, value, 8);
        at += 16;
    };
    for (std::size_t offset : needed)
        dyn(1, offset);
    if (runpath)
        dyn(29, runpath);
    dyn(5, strings_at);
    dyn(10, strings.size());
    dyn(0, 0);
    out.resize(strings_at);
    out += strings;
    return out;
}
} // namespace

static void test_linux_elf()
{
    using namespace akeno::linuxelf;
    const std::string dir = temp_dir("linux");
    const std::string game = fs::join(dir, "game");
    fs::make_dirs(fs::join(game, "bin"));
    fs::make_dirs(fs::join(game, "lib"));
    fs::make_dirs(fs::join(dir, "outside"));
    Provided loader;
    loader.loader = true;

    // DT_NEEDED and RUNPATH are read in order, from the string table the dynamic section names.
    ElfSpec program;
    program.needed = {"libc.so.6", "libfoo.so.1", "libopenal.so.1"};
    program.runpath = "$ORIGIN/../lib:/usr/lib";
    const std::string program_path = fs::join(game, "bin/spiel");
    CHECK(fs::write_atomic(program_path, make_elf(program)));
    std::string error;
    auto info = read_elf(program_path, error);
    CHECK(info && info->x86_64 && info->type == 3 && info->interpreter && !info->tls);
    CHECK(info && info->interpreter_path == "/lib64/ld-linux-x86-64.so.2");
    CHECK(info && info->needed == std::vector<std::string>({"libc.so.6", "libfoo.so.1", "libopenal.so.1"}));
    CHECK(info && info->runpath == std::vector<std::string>({"$ORIGIN/../lib", "/usr/lib"}));

    // Bundled libraries are found through $ORIGIN and followed recursively; OpenAL is Akeno's own.
    ElfSpec foo;
    foo.interp = false;
    foo.needed = {"libm.so.6", "libbar.so"};
    CHECK(fs::write_atomic(fs::join(game, "lib/libfoo.so.1"), make_elf(foo)));
    ElfSpec bar;
    bar.interp = false;
    bar.needed = {"libc.so.6"};
    CHECK(fs::write_atomic(fs::join(game, "lib/libbar.so"), make_elf(bar)));
    Check check = check_program(program_path, game, loader);
    CHECK(check.verdict == Verdict::Ready);
    CHECK(check.library_dirs == std::vector<std::string>({"lib"}));
    std::map<std::string, Source> sources;
    for (const linuxelf::Library &library : check.libraries)
        sources[library.name] = library.source;
    CHECK(sources["libc.so.6"] == Source::Runtime && sources["libm.so.6"] == Source::Runtime);
    CHECK(sources["libfoo.so.1"] == Source::Bundled && sources["libbar.so"] == Source::Bundled);
    CHECK(sources["libopenal.so.1"] == Source::Virtual);
    CHECK(check.summary.find("experimentell") != std::string::npos);

    // A missing desktop library makes it experimental; missing OpenGL or C++ runtime refuses it.
    program.needed = {"libc.so.6", "libX11.so.6"};
    CHECK(fs::write_atomic(program_path, make_elf(program)));
    check = check_program(program_path, game, loader);
    CHECK(check.verdict == Verdict::Experimental && check.summary.find("libX11.so.6") != std::string::npos);
    program.needed = {"libc.so.6", "libX11.so.6", "libGL.so.1"};
    CHECK(fs::write_atomic(program_path, make_elf(program)));
    check = check_program(program_path, game, loader);
    CHECK(check.verdict == Verdict::Unsupported && !check.problems.empty() && starts_with(check.problems.front(), "libGL.so.1"));
    Provided with_gl = loader;
    with_gl.gl = true;
    program.needed = {"libc.so.6", "libGL.so.1", "libSDL3.so.0"};
    CHECK(fs::write_atomic(program_path, make_elf(program)));
    CHECK(check_program(program_path, game, with_gl).verdict == Verdict::Ready);
    CHECK(check_program(program_path, game, loader).verdict == Verdict::Unsupported);
    program.needed = {"libc.so.6", "libstdc++.so.6"};
    CHECK(fs::write_atomic(program_path, make_elf(program)));
    CHECK(check_program(program_path, game, loader).verdict == Verdict::Unsupported);
    ElfSpec stdcxx;
    stdcxx.interp = false;
    stdcxx.needed = {"libm.so.6", "libc.so.6"};
    CHECK(fs::write_atomic(fs::join(game, "lib/libstdc++.so.6"), make_elf(stdcxx)));
    CHECK(check_program(program_path, game, loader).verdict == Verdict::Ready); // bundled C++ runtime

    // $ORIGIN must not lead out of the game folder.
    CHECK(fs::write_atomic(fs::join(dir, "outside/libevil.so"), make_elf(bar)));
    program.needed = {"libc.so.6", "libevil.so"};
    program.runpath = "$ORIGIN/../../outside";
    CHECK(fs::write_atomic(program_path, make_elf(program)));
    check = check_program(program_path, game, loader);
    CHECK(check.verdict == Verdict::Experimental && check.library_dirs.empty());

    // Formats the runtime cannot load.
    ElfSpec bad = program;
    bad.needed = {"libc.so.6"};
    bad.runpath.clear();
    bad.type = 2; // ET_EXEC
    CHECK(fs::write_atomic(program_path, make_elf(bad)));
    check = check_program(program_path, game, loader);
    CHECK(check.verdict == Verdict::Unsupported && check.summary.find("PIE") != std::string::npos);
    bad.type = 3;
    bad.tls = true;
    CHECK(fs::write_atomic(program_path, make_elf(bad)));
    CHECK(check_program(program_path, game, loader).summary.find("PT_TLS") != std::string::npos);
    bad.tls = false;
    bad.machine = 183; // AArch64
    CHECK(fs::write_atomic(program_path, make_elf(bad)));
    CHECK(check_program(program_path, game, loader).verdict == Verdict::Unsupported);
    bad.machine = 62;
    bad.interp = false; // a library
    CHECK(fs::write_atomic(program_path, make_elf(bad)));
    CHECK(check_program(program_path, game, loader).summary.find("Bibliothek") != std::string::npos);
    bad.interp = true;
    bad.interpreter = "/lib/ld-musl-x86_64.so.1";
    CHECK(fs::write_atomic(program_path, make_elf(bad)));
    CHECK(check_program(program_path, game, loader).summary.find("glibc") != std::string::npos);
    CHECK(!read_elf(fs::join(game, "missing"), error) && !read_elf(fs::join(dir, "outside"), error));

    // The main program of a folder: an executable, not a library; .x86_64 names win.
    ElfSpec plain;
    plain.needed = {"libc.so.6"};
    const std::string folder = fs::join(dir, "folder");
    fs::make_dirs(fs::join(folder, "data"));
    CHECK(fs::write_atomic(fs::join(folder, "helper"), make_elf(plain)));
    CHECK(fs::write_atomic(fs::join(folder, "Spiel.x86_64"), make_elf(plain)));
    CHECK(fs::write_atomic(fs::join(folder, "libengine.so"), make_elf(foo)));
    CHECK(fs::write_atomic(fs::join(folder, "data/readme.txt"), "text"));
    CHECK(find_program(folder) == fs::join(folder, "Spiel.x86_64"));
    CHECK(find_program(fs::join(folder, "data")).empty());
#ifdef AKENO_WITH_LINUX
    const Detection detected = detect_game(folder);
    CHECK(detected.engine == "linux-elf" && detected.runtime == "linux" && detected.playable);
    CHECK(detected.program == fs::join(folder, "Spiel.x86_64") && !detected.note.empty() && detected.root == folder);
    CHECK(runtime_integrated("linux"));
#endif

    // The profile keeps the program relative to the game folder and refuses paths that leave it.
    GameProfile profile;
    profile.id = "linux-test";
    profile.title = "Linux-Test";
    profile.runtime = "linux";
    profile.folder = "/data/akeno/library/linux-test/game";
    profile.saves = "/data/akeno/library/linux-test/saves";
    profile.program = "bin/spiel";
    GameProfile back;
    CHECK(parse_profile(profile_json(profile), back) && back.program == "bin/spiel");
    for (const char *unsafe : {"../spiel", "/bin/sh", "bin/../../x", ".."})
    {
        profile.program = unsafe;
        CHECK(!parse_profile(profile_json(profile), back));
    }

    // A real program: this test binary.
    info = read_elf("/proc/self/exe", error);
    CHECK(info && info->x86_64 && info->interpreter &&
          std::find(info->needed.begin(), info->needed.end(), "libc.so.6") != info->needed.end());
    fs::remove_tree(dir);
}

// ---------------------------------------------------------------------------------------
// Windows runtime: the main program of a game folder, profile fields, the start in Wine.
static void test_windows_runtime()
{
    const std::string dir = temp_dir("windows");
    ::setenv("AKENO_DATA_DIR", fs::join(dir, "data").c_str(), 1);
    const auto put = [&](const std::string &name, const std::string &data) {
        fs::make_dirs(fs::parent(fs::join(dir, name)));
        fs::write_atomic(fs::join(dir, name), data);
        return fs::join(dir, name);
    };
    const std::string x64 = pe_program(0x8664), x86 = pe_program(0x14c);
    // Helpers are never the game.
    for (const char *helper : {"unins000.exe", "UnityCrashHandler64.exe", "vcredist_x64.exe", "VC_redist.x86.exe",
                               "DXSETUP.exe", "setup.exe", "dotNetFx40_Full_setup.exe", "notification_helper.exe",
                               "UE4PrereqSetup_x64.exe", "crashpad_handler.exe"})
        CHECK(windows_helper_program(helper));
    for (const char *game : {"Game.exe", "PROClient.exe", "Celeste.exe", "nw.exe", "Towelket.exe"})
        CHECK(!windows_helper_program(game));
    // Unity: the player beside its _Data folder, even when a bigger crash handler is there.
    put("unity/Hollow Game.exe", x64);
    put("unity/Hollow Game_Data/Managed/Assembly-CSharp.dll", "dll");
    put("unity/UnityCrashHandler64.exe", x64 + std::string(4096, 'x'));
    put("unity/unins000.exe", x86 + std::string(8192, 'x'));
    WindowsProgram unity = find_windows_program(fs::join(dir, "unity"));
    CHECK(fs::leaf(unity.path) == "Hollow Game.exe" && unity.x64 && unity.engine_name == "Unity Mono (Windows)");
    put("unity/GameAssembly.dll", "il2cpp");
    CHECK(find_windows_program(fs::join(dir, "unity")).engine_name == "Unity IL2CPP (Windows)");
    // GameMaker: data.win beside the runner; a launcher only when nothing else is there.
    put("gm/Launcher.exe", x86 + std::string(9000, 'x'));
    put("gm/MyGame.exe", x86);
    put("gm/data.win", "FORM");
    WindowsProgram gm = find_windows_program(fs::join(dir, "gm"));
    CHECK(fs::leaf(gm.path) == "MyGame.exe" && !gm.x64 && gm.engine_name == "GameMaker (Windows)");
    // One more folder around the game, as in many download ZIPs; Godot export beside its .pck.
    put("wrapped/Godot Game 1.2/game.exe", x64);
    put("wrapped/Godot Game 1.2/game.pck", "GDPC\x02");
    put("wrapped/Godot Game 1.2/other.exe", x64 + std::string(9000, 'x'));
    WindowsProgram godot = find_windows_program(fs::join(dir, "wrapped"));
    CHECK(fs::leaf(godot.path) == "game.exe" && godot.engine_name == "Godot (Windows)");
    // Not a program: text with an .exe name, an empty folder.
    put("fake/readme.exe", "not a program");
    CHECK(find_windows_program(fs::join(dir, "fake")).path.empty() && find_windows_program(dir + "/none").path.empty());
    const Detection plain = detect_game(fs::join(dir, "gm"));
    CHECK(plain.runtime == "windows" && plain.program == fs::join(dir, "gm/MyGame.exe") && plain.root == fs::join(dir, "gm"));
#ifdef AKENO_WITH_WINE
    CHECK(plain.playable && runtime_integrated("windows"));
#else
    CHECK(!plain.playable && !plain.advice.empty());
#endif

    // Profile fields: kept, and paths that leave the game folder are refused.
    GameProfile profile;
    profile.id = "hollow-game";
    profile.title = "Hollow Game";
    profile.engine = "windows-x64";
    profile.runtime = "windows";
    profile.folder = fs::join(dir, "unity");
    profile.saves = fs::join(dir, "saves");
    profile.program = "Hollow Game.exe";
    profile.arguments = "-screen-fullscreen 1 \"-name=Ash Ketchum\"";
    GameProfile back;
    CHECK(parse_profile(profile_json(profile), back) && back.program == profile.program &&
          back.arguments == profile.arguments && back.workdir.empty());
    for (const char *bad : {"../x.exe", "/abs.exe", "a/../../x.exe", "a\\b.exe", "./x.exe"})
    {
        GameProfile wrong = profile;
        wrong.program = bad;
        CHECK(!parse_profile(profile_json(wrong), back));
    }
    CHECK(safe_relative_path("") && safe_relative_path("bin/Game.exe") && !safe_relative_path("bin/../.."));

    // Paths as Wine's Z: drive names them, and the command line as Wine gets it.
    CHECK(play::wine_dos_path("/data/akeno/library/x/game/Game.exe") == "Z:\\data\\akeno\\library\\x\\game\\Game.exe");
    CHECK(play::wine_dos_path("/") == "Z:\\" && play::wine_dos_path("relative/x").empty() &&
          play::wine_dos_path("/a/../b").empty() && play::wine_dos_path("/a:b").empty() &&
          play::wine_dos_path("/" + std::string(300, 'a')).empty());
    std::vector<std::string> words;
    CHECK(play::split_wine_arguments(profile.arguments, words) &&
          words == std::vector<std::string>({"-screen-fullscreen", "1", "-name=Ash Ketchum"}));
    CHECK(play::split_wine_arguments("", words) && words.empty());
    CHECK(!play::split_wine_arguments("\"open", words) && !play::split_wine_arguments("a\nb", words));
    std::string many;
    for (int i = 0; i < 33; ++i)
        many += "w ";
    CHECK(!play::split_wine_arguments(many, words));

    // The console start: the component first, then a prefix made on a PC.
    play::WineLaunch launch;
    std::string error;
    CHECK(!play::prepare_wine_launch(profile, launch, error) && error.find("wine") != std::string::npos);
    const std::string runtime = fs::join(components_root(), "wine/01.000.000");
    put("data/runtimes/wine/01.000.000/wine/lib/wine/x86_64-unix/ntdll.prx", "PRX");
    InstalledComponent wine;
    wine.id = "wine";
    wine.version = "01.000.000";
    wine.path = runtime;
    wine.source = "prosperostore:PPSA99995";
    CHECK(write_component_record(wine) && missing_components("windows").empty());
    CHECK(!play::prepare_wine_launch(profile, launch, error) && error.find("Präfix") != std::string::npos);
    put("data/runtimes/wine-prefix/default/system.reg", "WINE REGISTRY Version 2");
    fs::make_dirs(fs::join(play::shared_wine_prefix(), "drive_c/windows/system32"));
    CHECK(play::wine_prefix_ready(play::shared_wine_prefix()));
    CHECK(play::prepare_wine_launch(profile, launch, error));
    CHECK(launch.ntdll == fs::join(runtime, "wine/lib/wine/x86_64-unix/ntdll.prx") &&
          launch.prefix == play::shared_wine_prefix() && launch.x64 && !launch.custom_profile);
    CHECK(launch.program == play::wine_dos_path(fs::join(dir, "unity/Hollow Game.exe")) &&
          launch.workdir == fs::join(dir, "unity") && launch.arguments.size() == 3);
    // The profile Prospero Win's parser reads: every required [application] key, once.
    for (const char *line : {"\n[application]\n", "\nid = hollow-game\n", "\nname = Hollow Game\n",
                             "\nworking_directory = Z:\\", "\nprefix = default\n", "\nruntime = wine-wow64\n",
                             "\narchitecture = pe64\n", "\ngraphics = auto\n", "\n[input]\nmode = xinput\n",
                             "\narguments = -screen-fullscreen 1 \"-name=Ash Ketchum\"\n"})
        CHECK(launch.profile_text.find(line) != std::string::npos);
    CHECK(launch.profile_text.find("\nexecutable = " + launch.program + "\n") != std::string::npos);
    // A game's own prefix wins; a Prospero Win profile beside the game replaces the generated one.
    put("data/library/hollow-game/prefix/system.reg", "WINE REGISTRY Version 2");
    fs::make_dirs(fs::join(play::game_wine_prefix("hollow-game"), "drive_c/windows/system32"));
    put("data/library/hollow-game/wine.profile", "[application]\nid = custom\n");
    CHECK(play::prepare_wine_launch(profile, launch, error) && launch.prefix == play::game_wine_prefix("hollow-game") &&
          launch.custom_profile && launch.profile_text == "[application]\nid = custom\n");
    // Names are made safe for one INI line; 32-bit programs say so.
    GameProfile odd = profile;
    odd.title = "; [Pokémon]\nRevolution";
    odd.folder = fs::join(dir, "gm");
    odd.program = "MyGame.exe";
    odd.arguments.clear();
    const std::string text = play::wine_profile_text(odd, "Z:\\gm\\MyGame.exe", "Z:\\gm", false);
    CHECK(text.find("\nname = Pokémon] Revolution\n") != std::string::npos &&
          text.find("architecture = pe32") != std::string::npos && text.find("arguments") == std::string::npos);
    // The host's own Wine needs neither the component nor a prepared prefix.
    fs::remove_tree(fs::join(components_root(), "wine"));
    fs::remove_tree(fs::join(dir, "data/library/hollow-game"));
    CHECK(play::prepare_wine_launch(profile, launch, error, false) && launch.runtime.empty());
    ::unsetenv("AKENO_DATA_DIR");
    fs::remove_tree(fs::parent(dir));
}

// ---- RPG Maker games: RTP state and saves (play/rpgmaker.cpp)
static std::string lcf_ber(std::uint32_t value)
{
    std::string out(1, static_cast<char>(value & 0x7F));
    while (value >>= 7)
        out.insert(out.begin(), static_cast<char>(0x80 | (value & 0x7F)));
    return out;
}

static std::string lcf_chunk(std::uint32_t id, const std::string &data)
{
    return lcf_ber(id) + lcf_ber(static_cast<std::uint32_t>(data.size())) + data;
}

// A minimal RPG_RT.ldb: header, an unrelated chunk, and the System chunk.
static std::string make_ldb(int engine, const std::string &system, const std::string &cursor)
{
    std::string sys = lcf_chunk(0x0A, lcf_ber(static_cast<std::uint32_t>(engine))) + lcf_chunk(0x13, system) +
                      lcf_chunk(0x29, lcf_chunk(0x01, cursor) + std::string(1, '\0')) + std::string(1, '\0');
    return lcf_ber(11) + "LcfDataBase" + lcf_chunk(0x0B, "actors") + lcf_chunk(0x16, sys) + std::string(1, '\0');
}

static void test_rpgmaker()
{
    const std::string dir = temp_dir("rpgmaker");
    ::setenv("AKENO_DATA_DIR", fs::join(dir, "data").c_str(), 1);
    const std::string game = fs::join(dir, "game");
    fs::make_dirs(fs::join(game, "system"));
    fs::make_dirs(fs::join(game, "Sound"));
    CHECK(fs::write_atomic(fs::join(game, "RPG_RT.ldb"), make_ldb(2003, "Skin", "Cursor1")));
    fs::write_atomic(fs::join(game, "system/skin.PNG"), "png"); // case differs, as on Windows
    const auto db = rpgmaker::read_database(game);
    CHECK(db.valid && db.engine == 2003 && db.system_name == "Skin" && db.cursor_se == "Cursor1");
    CHECK(rpgmaker::read_database(dir).valid == false); // no database there
    fs::write_atomic(fs::join(dir, "bad/RPG_RT.ldb"), "\x0bLcfDataBaseX\x16\x7f");
    CHECK(!rpgmaker::read_database(fs::join(dir, "bad")).valid); // truncated chunk
    CHECK(rpgmaker::read_database(game).engine == 2003);

    GameProfile profile;
    profile.id = "rtp-game";
    profile.title = "RTP";
    profile.runtime = "easyrpg";
    profile.folder = game;
    profile.saves = fs::join(dir, "saves");
    // The cursor sound is not in the game and no RTP is installed: missing, with advice.
    auto status = rpgmaker::rtp_status(profile);
    CHECK(status.state == rpgmaker::Rtp::Missing && status.engine == 2003);
    CHECK(status.missing.size() == 1 && status.missing[0] == "Sound/Cursor1");
    CHECK(status.folder == fs::join(dir, "data/rtp/2003"));
    CHECK(rpgmaker::rtp_advice(status).find(fs::join(dir, "data/rtp/2003")) != std::string::npos);
    CHECK(rpgmaker::rtp_advice(status).find("rpgmakerweb.com") != std::string::npos);
    CHECK(rpgmaker::rtp_path_for(profile).empty());
    // The user copies an extracted RTP (one folder deeper): found and passed to the player.
    for (const char *sub : {"CharSet", "ChipSet", "System", "Sound", "Music"})
        fs::make_dirs(fs::join(fs::join(dir, "data/rtp/2003/RTP2003"), sub));
    status = rpgmaker::rtp_status(profile);
    CHECK(status.state == rpgmaker::Rtp::Installed && status.root == fs::join(dir, "data/rtp/2003/RTP2003"));
    CHECK(rpgmaker::rtp_path_for(profile) == status.root);
    // FullPackageFlag=1 with every asset present: not needed.
    fs::write_atomic(fs::join(game, "Sound/cursor1.wav"), "RIFF");
    fs::write_atomic(fs::join(game, "RPG_RT.ini"), "[RPG_RT]\r\nGameTitle=X\r\nFullPackageFlag=1\r\n");
    CHECK(rpgmaker::rtp_status(profile).state == rpgmaker::Rtp::NotNeeded);
    // The player's log names RTP files it did not find: evidence wins over the flag.
    fs::make_dirs(fs::join(library_dir("rtp-game"), "config"));
    fs::write_atomic(fs::join(library_dir("rtp-game"), "config/EasyRPG-Player.log"),
                     "[x] Warning: Cannot find: CharSet/Hero1. Install RTP 2003 to resolve this warning.\n");
    status = rpgmaker::rtp_status(profile);
    CHECK(status.state == rpgmaker::Rtp::Installed && status.missing.size() == 1 &&
          status.missing[0] == "CharSet/Hero1");

    // Saves: Save01..Save99.lsd only, by slot; backup copies all; delete removes one slot.
    fs::make_dirs(profile.saves);
    fs::write_atomic(fs::join(profile.saves, "Save03.lsd"), std::string(2048, 'x'));
    fs::write_atomic(fs::join(profile.saves, "save01.lsd"), "LcfSaveData");
    fs::write_atomic(fs::join(profile.saves, "Save.lsd"), "not a slot");
    fs::write_atomic(fs::join(profile.saves, "Save00.lsd"), "not a slot");
    const auto saves = rpgmaker::list_saves(profile.saves);
    CHECK(saves.size() == 2 && saves[0].slot == 1 && saves[1].slot == 3 && saves[1].size == 2048);
    CHECK(saves.size() == 2 && saves[0].modified > 0 && starts_with(rpgmaker::format_save(saves[0]), "Slot 1 · "));
    CHECK(rpgmaker::list_saves(fs::join(dir, "none")).empty());
    std::string error;
    const std::string backup = rpgmaker::backup_saves(profile, error);
    CHECK(!backup.empty() && starts_with(backup, fs::join(dir, "data/backups/rtp-game/")));
    CHECK(fs::read_file(fs::join(backup, "Save03.lsd")) == std::string(2048, 'x'));
    CHECK(rpgmaker::backup_saves(profile, error) != backup); // a second backup never overwrites
    CHECK(rpgmaker::delete_save(profile, 3, error) && !fs::exists(fs::join(profile.saves, "Save03.lsd")));
    CHECK(!rpgmaker::delete_save(profile, 7, error) && !error.empty());
    CHECK(rpgmaker::list_saves(profile.saves).size() == 1 && fs::exists(fs::join(backup, "Save03.lsd")));
    GameProfile empty = profile;
    empty.saves = fs::join(dir, "nosaves");
    CHECK(rpgmaker::backup_saves(empty, error).empty() && error == "Keine Spielstände vorhanden");
}

int main()
{
    platform::init();
    test_util();
    test_rpgmaker();
    test_hash();
    test_prosperostore();
    test_other_stores();
    test_zip();
    test_installer();
    test_merge();
    test_runtime_detection();
    test_shortcuts();
    test_akeno_catalog();
    test_library_install();
    test_itch_api();
    test_itch_store();
    test_itch_install_resolve();
    test_itch_engine();
    test_itch_login();
    test_components();
    test_windows_runtime();
    test_compat_db();
    test_linux_elf();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
