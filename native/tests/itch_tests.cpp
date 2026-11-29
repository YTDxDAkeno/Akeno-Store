// Akeno Gaming Hub - host tests for the itch.io store additions of 01.006.000: catalog walk,
// currencies, tar/tar.gz reader, picture disk cache, age confirmation.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/fs.hpp"
#include "core/tar.hpp"
#include "core/util.hpp"
#include "net/image_cache.hpp"
#include "stores/age_gate.hpp"
#include "stores/itch_store.hpp"
#include "miniz.h"

#include <cstdio>
#include <cstring>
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

static const std::string kBase = "/tmp/akeno-itch-tests-" + std::to_string(::getpid());

static std::string make_dir(const std::string &name)
{
    const std::string dir = fs::join(kBase, name);
    fs::remove_tree(dir);
    fs::make_dirs(dir);
    return dir;
}

// ---- tar writer for fixtures
static void tar_header(std::string &out, const std::string &name, std::size_t size, char type,
                       const char *magic = "ustar")
{
    char h[512] = {};
    std::snprintf(h, 100, "%s", name.c_str());
    std::snprintf(h + 100, 8, "%07o", 0755);
    std::snprintf(h + 108, 8, "%07o", 0);
    std::snprintf(h + 116, 8, "%07o", 0);
    std::snprintf(h + 124, 12, "%011llo", static_cast<unsigned long long>(size));
    std::snprintf(h + 136, 12, "%011o", 0);
    h[156] = type;
    std::memcpy(h + 257, magic, std::strlen(magic));
    std::memset(h + 148, ' ', 8);
    unsigned sum = 0;
    for (unsigned char c : h)
        sum += c;
    std::snprintf(h + 148, 8, "%06o", sum);
    out.append(h, 512);
}
static void tar_file(std::string &out, const std::string &name, const std::string &data)
{
    tar_header(out, name, data.size(), '0');
    out += data;
    out.append((512 - data.size() % 512) % 512, '\0');
}
static std::string gzip(const std::string &data)
{
    mz_ulong bound = mz_compressBound(static_cast<mz_ulong>(data.size())) + 32;
    std::string z(bound, '\0');
    // zlib stream -> strip the 2-byte header and 4-byte adler trailer to get raw deflate
    mz_compress2(reinterpret_cast<unsigned char *>(z.data()), &bound,
                 reinterpret_cast<const unsigned char *>(data.data()), static_cast<mz_ulong>(data.size()), 6);
    const std::string raw = z.substr(2, bound - 6);
    std::string gz = std::string("\x1f\x8b\x08\x08\0\0\0\0\0\x03", 10) + "x.tar" + std::string(1, '\0') + raw;
    const mz_ulong crc = mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const unsigned char *>(data.data()), data.size());
    for (int i = 0; i < 4; ++i)
        gz += static_cast<char>((crc >> (8 * i)) & 0xff);
    for (int i = 0; i < 4; ++i)
        gz += static_cast<char>((data.size() >> (8 * i)) & 0xff);
    return gz;
}

static void test_tar()
{
    const std::string dir = make_dir("tar");
    std::string t;
    tar_header(t, "./Game-1.0/", 0, '5');
    tar_file(t, "./Game-1.0/RPG_RT.ini", "[RPG_RT]\n");
    tar_file(t, "./Game-1.0/data/map.lmu", std::string(2000, 'x'));
    t.append(1024, '\0');
    const std::string tar_path = fs::join(dir, "g.tar");
    CHECK(fs::write_atomic(tar_path, t));
    CHECK(tar::format_of("Game.TAR.GZ") == tar::Format::TarGz);
    CHECK(tar::format_of("game.tgz") == tar::Format::TarGz);
    CHECK(tar::format_of("game.tar") == tar::Format::Tar);
    CHECK(tar::format_of("game.tar.xz") == tar::Format::None);
    CHECK(tar::sniff(tar_path) == tar::Format::Tar);
    std::string error;
    auto contents = tar::inspect(tar_path, error);
    CHECK(contents && contents->prefix == "Game-1.0/" && contents->files == 2 && contents->bytes == 2009);
    const std::string out = fs::join(dir, "out");
    CHECK(tar::extract(tar_path, contents ? contents->prefix : "", out, {}, error));
    CHECK(fs::read_file(fs::join(out, "RPG_RT.ini")).value_or("") == "[RPG_RT]\n");
    CHECK(fs::file_size(fs::join(out, "data/map.lmu")).value_or(0) == 2000);

    // gzip round trip
    const std::string gz_path = fs::join(dir, "g.tar.gz");
    CHECK(fs::write_atomic(gz_path, gzip(t)));
    CHECK(tar::sniff(gz_path) == tar::Format::TarGz);
    const std::string un = fs::join(dir, "un.tar");
    CHECK(tar::gunzip(gz_path, un, error));
    CHECK(fs::read_file(un).value_or("") == t);
    // damaged gzip: CRC
    std::string bad = gzip(t);
    bad[bad.size() - 6] ^= 0x55;
    CHECK(fs::write_atomic(gz_path, bad));
    CHECK(!tar::gunzip(gz_path, un, error));

    // refused: traversal, links, damaged header
    for (int kind = 0; kind < 3; ++kind)
    {
        std::string evil;
        if (kind == 0)
            tar_file(evil, "../escape.txt", "x");
        else if (kind == 1)
            tar_header(evil, "link", 0, '2');
        else
        {
            tar_file(evil, "a.txt", "x");
            evil[150] ^= 1;
        }
        evil.append(1024, '\0');
        CHECK(fs::write_atomic(tar_path, evil));
        error.clear();
        CHECK(!tar::inspect(tar_path, error));
        CHECK(!error.empty());
    }
}

static std::string feed(int items, const std::string &prefix)
{
    std::string rss = "<?xml version=\"1.0\"?><rss version=\"2.0\"><channel>";
    for (int i = 0; i < items; ++i)
    {
        const std::string link = "https://dev" + std::to_string(i % 7) + ".itch.io/" + prefix + std::to_string(i);
        rss += "<item><title>G [$4.99] [Visual Novel] [Windows]</title><plainTitle>G" + std::to_string(i) +
               "</plainTitle><price>$4.99</price><currency>USD</currency><link>" + link +
               "</link><description>d</description><platforms><windows>yes</windows></platforms></item>";
    }
    return rss + "</channel></rss>";
}

static void test_feed_currency()
{
    itch::FeedPage page;
    std::string error;
    CHECK(itch::parse_feed(feed(2, "a"), false, "", page, error));
    CHECK(page.entries.size() == 2);
    CHECK(!page.entries.empty() && page.entries[0].game.price == "$4.99 USD" && !page.entries[0].game.free);
    CHECK(itch::price_with_currency("14,99 €", "EUR") == "14,99 € EUR");
    CHECK(itch::price_with_currency("$1", "usd") == "$1");
    CHECK(itch::price_with_currency("$1 USD", "USD") == "$1 USD");
    const std::string sale = "<rss><channel><item><title>S [50% Off] [$2.49]</title><plainTitle>S</plainTitle>"
                             "<price>$2.49</price><currency>USD</currency><discountpercent>50</discountpercent>"
                             "<fullPrice>$4.99</fullPrice><link>https://a.itch.io/s</link></item></channel></rss>";
    itch::FeedPage sp;
    CHECK(itch::parse_feed(sale, false, "", sp, error));
    CHECK(!sp.entries.empty() && sp.entries[0].game.price == "$2.49 USD (−50 %, statt $4.99)");
}

static void test_sitemap_and_walk()
{
    const std::string xml = "<urlset><url><loc>https://itch.io/games/genre-rpg</loc></url>"
                            "<url><loc>https://itch.io/games/tag-horror</loc></url>"
                            "<url><loc>https://itch.io/games/tag-adult</loc></url>"
                            "<url><loc>https://itch.io/games/platform-linux</loc></url>"
                            "<url><loc>https://itch.io/game-assets/tag-x</loc></url>"
                            "<url><loc>https://itch.io/games/genre-visual-novel</loc></url>"
                            "<url><loc>https://itch.io/games/tag-bad/../x</loc></url></urlset>";
    auto shards = itch::parse_browse_sitemap(xml, false);
    CHECK(shards.size() == 4);
    CHECK(shards.size() == 4 && shards[0] == "games" && shards[1] == "games/genre-rpg" &&
          shards[2] == "games/genre-visual-novel" && shards[3] == "games/tag-horror");
    CHECK(itch::parse_browse_sitemap(xml, true).size() == 5);
    CHECK(itch::default_shards().size() > 10);
    CHECK(itch::shard_url("games", 0) == "https://itch.io/games/newest.xml");
    CHECK(itch::shard_url("games/tag-horror", 3) == "https://itch.io/games/newest/tag-horror.xml?page=4");

    itch::CatalogWalk walk;
    walk.set_shards({"games", "games/genre-rpg", "games/tag-horror"});
    int s = -1, l = -1;
    CHECK(!walk.locate(1, s, l)); // sequential
    CHECK(walk.locate(0, s, l) && s == 0 && l == 0);
    CHECK(walk.locate(1, s, l) && s == 0 && l == 1);
    // shard 0 has no page 2 (404): page 2 reads shard 1, page 0
    CHECK(walk.locate(2, s, l) && s == 0 && l == 2);
    CHECK(walk.advance(2));
    CHECK(walk.locate(2, s, l) && s == 1 && l == 0);
    walk.ended_after(2); // short page
    CHECK(walk.locate(3, s, l) && s == 2 && l == 0);
    CHECK(!walk.advance(3)); // no shard left
    CHECK(!walk.locate(3, s, l));

    // dedupe: stable for reloads
    itch::FeedPage a, b;
    std::string error;
    CHECK(itch::parse_feed(feed(5, "x"), false, "", a, error));
    CHECK(itch::parse_feed(feed(8, "x"), false, "", b, error)); // the first 5 repeat
    auto pa = a.entries, pb = b.entries;
    walk.dedupe(0, pa);
    walk.dedupe(1, pb);
    CHECK(pa.size() == 5 && pb.size() == 3);
    auto again = a.entries;
    walk.dedupe(0, again);
    CHECK(again.size() == 5);
    CHECK(walk.seen() == 8);
}

static void test_image_cache()
{
    const std::string dir = make_dir("images");
    net::ImageDiskCache::Options o;
    o.max_bytes = 1000;
    o.retry_ms = 100;
    o.max_attempts = 2;
    {
        net::ImageDiskCache cache(dir, o);
        CHECK(cache.put("https://img.itch.zone/a", std::string(400, 'a')));
        CHECK(cache.put("https://img.itch.zone/b", std::string(400, 'b')));
        CHECK(cache.path("https://img.itch.zone/a").has_value()); // a is now the most recent
        CHECK(cache.put("https://img.itch.zone/c", std::string(400, 'c')));
        CHECK(cache.bytes() == 800 && cache.files() == 2);
        CHECK(!cache.path("https://img.itch.zone/b"));
        CHECK(cache.path("https://img.itch.zone/a"));
        CHECK(!cache.put("https://img.itch.zone/huge", std::string(2000, 'h')));
        cache.failed("https://img.itch.zone/x", 1000);
        CHECK(cache.skip("https://img.itch.zone/x", 1050));
        CHECK(!cache.skip("https://img.itch.zone/x", 1200));
        cache.failed("https://img.itch.zone/x", 1200);
        CHECK(cache.skip("https://img.itch.zone/x", 999999)); // attempts used up
    }
    net::ImageDiskCache reopened(dir, o);
    CHECK(reopened.files() == 2 && reopened.bytes() == 800);
    auto p = reopened.path("https://img.itch.zone/c");
    CHECK(p && fs::read_file(*p).value_or("") == std::string(400, 'c'));
}

static void test_age_gate()
{
    AgeGate gate;
    CHECK(gate.press(false, 1000) == AgeGate::Step::Confirm);
    CHECK(gate.press(false, 1100) == AgeGate::Step::Confirm); // too quick: a held button does not confirm
    CHECK(gate.press(false, 2000) == AgeGate::Step::On);
    CHECK(gate.press(true, 3000) == AgeGate::Step::Off);
    CHECK(gate.press(false, 4000) == AgeGate::Step::Confirm);
    CHECK(gate.press(false, 4000 + AgeGate::kWindowMs + 1) == AgeGate::Step::Confirm); // window passed
}

static void test_upload_formats()
{
    itch::Upload u;
    u.filename = "game-linux.tar.gz";
    CHECK(u.zip());
    u.filename = "game.7z";
    CHECK(!u.zip());
    u.filename = "game.ZIP";
    CHECK(u.zip());
}

int main()
{
    fs::make_dirs(kBase);
    test_tar();
    test_feed_currency();
    test_sitemap_and_walk();
    test_image_cache();
    test_age_gate();
    test_upload_formats();
    fs::remove_tree(kBase);
    std::printf("itch tests: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
