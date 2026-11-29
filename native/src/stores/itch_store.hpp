// Akeno Gaming Hub - itch.io as a full, dynamic store: paged feeds, the official API, caches.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Only authorized interfaces are used (docs/stores/itch.md):
//  - the public RSS feeds of itch.io's browse pages (36 games per page, ?page=N),
//  - the public data.json of a game page (its numeric id and whatever else it states),
//  - the official API at api.itch.io with the player's own key: owned keys, a game's uploads,
//    their download address, and search.
// Nothing scrapes HTML and nothing imitates the browser's download flow. Lists are loaded a
// page at a time as the player scrolls; only a few pages around the focus stay in memory and
// every answer is cached on disk with an expiry. All network work runs on one worker thread
// that spaces requests and backs off when itch.io answers HTTP 429.
#pragma once

#include "net/http.hpp"
#include "stores/game.hpp"
#include "stores/provider.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace akeno::itch
{

// ---------------------------------------------------------------------------------------
// Compatibility with Akeno (what the store shows on every tile and detail page)

enum class Fit
{
    Direct,       // Direkt installierbar: an integrated runtime plays the files
    NeedsRuntime, // Kompatible Runtime erforderlich: the runtime is planned, not integrated yet
    Experimental, // Experimentell: an integrated runtime probably fits, the files decide
    Untested,     // Noch nicht getestet: engine unknown, analysed after the download
    Incompatible, // Derzeit nicht kompatibel: nothing Akeno could run
};
const char *fit_label(Fit fit);
const char *fit_key(Fit fit); // direct, runtime, experimental, untested, incompatible
bool fit_installable(Fit fit);

struct Platforms
{
    bool windows = false, linux = false, osx = false, android = false, html = false;
    bool any() const { return windows || linux || osx || android || html; }
};

struct Upload
{
    std::int64_t id = 0;
    std::string filename, display_name;
    std::string type = "default"; // default, html, java, flash, unity, soundtrack, book, ...
    std::string storage;          // hosted, build, external
    std::string version;          // the build's user version (butler channels), when stated
    std::string channel;
    std::string updated;
    std::uint64_t size = 0;
    bool demo = false, preorder = false;
    Platforms platforms; // windows/linux/osx from traits; html for "html" uploads
    bool zip() const;    // an archive the installer unpacks
    bool windows_exe() const; // --- Windows runtime: a Windows program/installer as one .exe
};

struct Verdict
{
    Fit fit = Fit::Untested;
    std::string runtime; // Akeno runtime id the files need (easyrpg, html5, windows ...), empty when unknown
    std::string reason;  // German, shown beside the state
};

// `engine` is a "made with" id (see engines()); empty when unknown. With `uploads` (the API's
// file list) the verdict also checks that a file of the right kind exists. `integrated`
// answers whether an Akeno runtime is built in (runtime_integrated by default), so a game
// unlocks by itself once its runtime is integrated.
using IntegratedFn = bool (*)(const std::string &runtime);
Verdict derive_fit(const Platforms &platforms, const std::string &engine, const std::vector<Upload> *uploads = nullptr,
                   IntegratedFn integrated = nullptr);

struct Engine
{
    const char *id;    // rpgmaker2k, rpgmaker, rpgmakermv, unity, godot, renpy, gamemaker, ...
    const char *name;  // shown in the filter
    const char *slug;  // feed filter: made-with-<slug> or tag-<slug> (see `tag`)
    bool tag = false;  // the feed filter is a tag, not "made with"
};
const std::vector<Engine> &engines();
const Engine *engine_by_id(const std::string &id);

// ---------------------------------------------------------------------------------------
// Feeds

struct Query
{
    std::string sort;     // "" (popular), newest, top-rated, top-sellers, new-and-popular
    std::string platform; // "", windows, linux, osx, android, web
    std::string genre;    // "" or a genre slug (rpg, adventure, simulation, visual-novel ...)
    std::string engine;   // "" or an Engine id
    std::string tag;      // "" or a tag slug (horror, multiplayer, dating-sim, fangame ...)
    std::string price;    // "", free, paid, on-sale
    bool operator==(const Query &other) const = default;
};
// https://itch.io/games/<sort>/<platform>/<genre>/<made-with>/<tag>/<price>.xml[?page=N]
// in the order itch.io answers without a redirect; `page` counts from 0.
std::string feed_url(const Query &query, int page);
std::string query_key(const Query &query); // stable text for caches and lists

struct Entry
{
    Game game;
    Platforms platforms;
    std::string engine; // from the list's "made with" filter or the API
    Verdict verdict;
};

struct FeedPage
{
    std::vector<Entry> entries;
    std::size_t items = 0;   // <item>s in the document, before filtering (36 on a full page)
    std::size_t hidden = 0;  // left out as adult content
};
// One feed document. `engine` is the list's "made with" filter (every entry was made with it).
bool parse_feed(std::string_view rss, bool allow_adult, const std::string &engine, FeedPage &out, std::string &error,
                IntegratedFn integrated = nullptr);

// "itch:<author>.itch.io/<game>", "itch-<author>-<game>" (library profile), as the classic
// itch.io provider names them, so installs and reports match across both.
std::string game_id_for(const std::string &page_url);
// A tag slug for a search text ("Dating Sim" -> "dating-sim"), the feeds' closest match to a search.
std::string tag_slug(std::string_view text);
// "$3.39" + "USD" -> "$3.39 USD" (the feeds name the currency; the API does not).
std::string price_with_currency(const std::string &price, const std::string &currency);
std::string profile_for(const std::string &page_url);
// Fills runtime/access/compat/profile of `entry.game` from its verdict.
void apply_verdict(Entry &entry);

// ---------------------------------------------------------------------------------------
// data.json and the official API

struct PageData
{
    std::int64_t id = 0;
    std::string title, cover, price, original_price;
    std::vector<std::string> authors, tags, screenshots;
    double rating = -1; // only when data.json states it
    std::int64_t rating_count = -1;
};
bool parse_data_json(std::string_view json, PageData &out, std::string &error);

struct ApiGame
{
    std::int64_t id = 0;
    std::string title, url, cover, short_text, developer, classification, type, published;
    std::int64_t min_price = -1; // cents; -1 when not stated
    bool can_be_bought = false, has_demo = false;
    Platforms platforms;
    double sale_rate = 0; // percent off while a sale runs
    std::string sale_end;
};
bool parse_api_game(std::string_view json, ApiGame &out, std::string &error); // GET /games/:id
bool parse_search(std::string_view json, std::vector<ApiGame> &out, std::int64_t *per_page, std::string &error);
Entry entry_from_api(const ApiGame &game, bool allow_adult, IntegratedFn integrated = nullptr);

bool parse_uploads(std::string_view json, std::vector<Upload> &out, std::string &error);
// The file that fits `runtime` best (butler's rules: launchable "default" files first, demos
// last, ZIP only, external links never); nullptr with a German reason when none fits.
// `allow_paid` false: only demos (a paid game the player does not own).
const Upload *pick_upload(const std::vector<Upload> &uploads, const std::string &runtime, std::string &reason,
                          bool allow_paid = true);

struct OwnedKey
{
    std::int64_t id = 0, game_id = 0;
    std::string title, url, cover;
    std::int64_t min_price = -1;
    Platforms platforms;
};
Entry entry_from_owned(const OwnedKey &key, IntegratedFn integrated = nullptr);
// GET /profile/owned-keys: one page. An empty page ends the list (pages can be short).
bool parse_owned_keys(std::string_view json, std::vector<OwnedKey> &out, std::string &error);

// The installer's resolve step for itch.io entries (official API, the player's key):
// game id → purchase check (owned key) → uploads → the file for the target runtime →
// /uploads/<id>/download → the signed address. Never asks for a paid file without a key.
bool resolve_install(ProviderContext &context, Game &game, std::string &error);

// ---------------------------------------------------------------------------------------
// Paging: a bounded window over an unbounded list

class PagedList
{
  public:
    explicit PagedList(std::size_t page_size = 36, std::size_t window = 6);

    // Entries the grid may show: every known page plus one page of placeholders while more may follow.
    std::size_t count() const;
    bool end_reached() const { return end_ >= 0; }
    // The entry at `index`, or nullptr while its page is not loaded (or was evicted).
    const Entry *at(std::size_t index) const;
    int page_of(std::size_t index) const;
    // The page the list needs next for a grid focused at `index` (-1: nothing): the focus's
    // own page, then the following page once the focus is within `ahead` entries of its end.
    int wanted(std::size_t index, std::size_t ahead) const;
    void loading(int page);
    bool is_loading(int page) const;
    bool any_loading() const;
    // A loaded page; `items` < page size (before filtering) marks the end of the list.
    void put(int page, std::vector<Entry> entries, std::size_t items);
    void fail(int page, const std::string &error);
    void reset(int page); // back to "not loaded" (tried again, e.g. after HTTP 429)
    // Pages further than the window from the focus give their entries back.
    void evict(std::size_t focus);
    std::size_t resident() const; // pages holding entries
    std::size_t resident_entries() const;
    const std::string &error() const { return error_; }
    void clear();

  private:
    struct Slot;
    std::size_t slot_size(const Slot &slot) const;
    std::size_t start_of(int page) const;
    bool needs(int page) const;
    struct Slot
    {
        enum class State
        {
            Unknown,
            Loading,
            Loaded,
            Evicted,
            Failed
        } state = State::Unknown;
        std::vector<Entry> entries;
        std::size_t size = 0; // last known number of entries
    };
    std::size_t page_size_, window_;
    std::vector<Slot> pages_;
    int end_ = -1; // last page, once known
    std::string error_;
};

// ---------------------------------------------------------------------------------------
// The catalog walk: itch.io ends every feed after 200 pages (7200 games, measured
// 2026-11-29: ?page=200 answers 200, ?page=201 answers 404). To reach beyond that, the
// "Gesamtkatalog" list walks one feed ("shard") after the other: newest overall, then every
// genre and tag that itch.io's own browse sitemap (robots.txt: Sitemap) lists. A global page
// number maps to (shard, page) as the walk goes; games seen on an earlier page are dropped
// so the walk shows each game once. Reloading an evicted page gives the same entries.

// The feed paths of https://itch.io/sitemaps/browse.xml that are game lists
// ("games/genre-rpg", "games/tag-horror" ...), adult ones only with `allow_adult`.
std::vector<std::string> parse_browse_sitemap(std::string_view xml, bool allow_adult);
// The built-in shards when the sitemap cannot be loaded: newest overall and every genre.
std::vector<std::string> default_shards();
// "games/tag-horror" -> https://itch.io/games/newest/tag-horror.xml?page=N (page from 0).
std::string shard_url(const std::string &path, int page);
bool adult_facet(std::string_view path);

class CatalogWalk
{
  public:
    void set_shards(std::vector<std::string> shards);
    const std::vector<std::string> &shards() const { return shards_; }
    bool ready() const { return !shards_.empty(); }
    // Where global page `page` reads from; false while the page before it is not mapped yet.
    bool locate(int page, int &shard, int &local);
    // The shard behind `page` has nothing at its local page: `page` moves to the next shard's
    // first page. False when no shard is left (the walk is complete).
    bool advance(int page);
    // A short page: the walk continues with the next shard after `page`.
    void ended_after(int page);
    // Drops games already shown on another page; stable for reloads of the same page.
    void dedupe(int page, std::vector<Entry> &entries);
    std::size_t seen() const { return first_page_.size(); }
    int shard_count() const { return static_cast<int>(shards_.size()); }

  private:
    std::vector<std::string> shards_;
    std::vector<std::pair<int, int>> map_; // global page -> (shard, local page)
    std::vector<bool> ends_after_;          // global page was the last of its shard
    std::unordered_map<std::uint64_t, int> first_page_;
};

// ---------------------------------------------------------------------------------------
// Rate limits

class RateGate
{
  public:
    explicit RateGate(std::uint64_t spacing_ms) : spacing_(spacing_ms) {}
    // Milliseconds to wait before the next request may go out.
    std::uint64_t wait(std::uint64_t now_ms) const;
    void sent(std::uint64_t now_ms) { last_ = now_ms; }
    // HTTP 429/503: back off (Retry-After when given, else doubling from 8 s up to 5 min);
    // any other answer resets the backoff.
    void answered(int status, std::uint64_t now_ms, std::string_view retry_after = {});
    std::uint64_t backoff() const { return backoff_; }
    std::uint64_t blocked_until() const { return strikes_ ? until_ : 0; }
    int strikes() const { return strikes_; }

  private:
    std::uint64_t spacing_, last_ = 0, until_ = 0, backoff_ = 0;
    int strikes_ = 0;
};

// ---------------------------------------------------------------------------------------
// Disk cache: <dir>/<hash>.cache, each file names its key and when it was stored.

class DiskCache
{
  public:
    explicit DiskCache(std::string dir) : dir_(std::move(dir)) {}
    // The body when stored less than `max_age` seconds ago; an older body only with `stale` set,
    // which is then marked true (offline fallback).
    std::optional<std::string> get(const std::string &key, std::int64_t now, std::int64_t max_age,
                                   bool *stale = nullptr) const;
    bool put(const std::string &key, std::string_view body, std::int64_t now) const;
    void remove(const std::string &key) const;
    // Drops entries older than `max_age` and the oldest beyond `max_files`.
    std::size_t prune(std::int64_t now, std::int64_t max_age, std::size_t max_files) const;
    const std::string &dir() const { return dir_; }

  private:
    std::string path(const std::string &key) const;
    std::string dir_;
};

// ---------------------------------------------------------------------------------------
// The store engine: lists, details, the player's purchases. Thread-safe; the UI only reads
// snapshots and never waits for the network.

struct ListSpec
{
    enum class Kind
    {
        Feed,   // a feed with filters
        Search, // global search: the API with a key, else the closest tag feed
        Owned,  // the player's purchases and claims (API)
        Catalog, // the whole reachable catalog: one feed after the other (CatalogWalk)
    } kind = Kind::Feed;
    Query query;
    std::string text; // search text
    std::string fit;  // only entries in this compatibility state (fit_key), filtered as pages arrive
    bool operator==(const ListSpec &other) const = default;
};
std::string list_key(const ListSpec &spec);

struct ListView
{
    std::size_t count = 0;
    bool end = false, loading = false, offline = false;
    bool stalled = false; // a filter found nothing in several pages; more() continues
    std::string error, note; // note: what this list can and cannot show (e.g. search without a key)
    std::size_t first = 0;
    std::vector<std::optional<Entry>> entries; // [first, first + entries.size())
};

struct Details
{
    Entry entry; // refined with what the details said (developer, platforms, files)
    bool loading = true;
    std::string error;
    PageData page;            // data.json
    bool page_loaded = false;
    ApiGame api;              // GET /games/:id (with a key)
    bool api_loaded = false;
    std::vector<Upload> uploads; // with a key
    bool uploads_loaded = false;
    std::string uploads_error;
    std::int64_t key_id = 0; // the player's download key for this game, 0 when none
    bool paid = false;       // a price above zero, and no key
};

class Store
{
  public:
    struct Options
    {
        std::uint64_t feed_spacing_ms = 1600; // itch.io answers 429 to quick feed requests
        std::uint64_t api_spacing_ms = 300;   // the official client allows 8/s; Akeno stays well below
        std::size_t page_window = 6;          // pages kept around the focus (6 x 36 entries)
        std::size_t max_lists = 5;            // lists kept in memory
        std::size_t max_details = 40;
        std::int64_t feed_ttl = 15 * 60, newest_ttl = 5 * 60, page_ttl = 24 * 3600, api_ttl = 6 * 3600,
                     uploads_ttl = 3600, owned_ttl = 30 * 60;
    };
    Store(net::Client &http, std::string cache_dir, Options options);
    Store(net::Client &http, std::string cache_dir) : Store(http, std::move(cache_dir), Options()) {}
    ~Store();

    void set_key(const std::string &key);
    bool has_key() const;
    void set_allow_adult(bool allow);
    bool allow_adult() const;

    // Opens (or reuses) a list and returns its key; `focus` is the grid index the player is on.
    std::string open(const ListSpec &spec);
    void focus(const std::string &list, std::size_t index, std::size_t ahead);
    void refresh(const std::string &list); // drops the cache of its loaded pages
    void more(const std::string &list);    // continue a filtered list that stopped finding entries
    ListView view(const std::string &list, std::size_t first, std::size_t count) const;

    // Details of one game (data.json, the API's game and uploads), fetched in the background.
    void want_details(const Entry &entry);
    std::optional<Details> details(const std::string &game_id) const;
    // The player's download key for a game id, when the owned keys are loaded.
    std::int64_t owned_key(std::int64_t game_id) const;
    std::size_t owned_count() const;
    bool owned_loaded() const;

    std::uint64_t generation() const { return generation_.load(); }
    std::string status() const; // one line for the diagnostics screen

  private:
    struct List
    {
        ListSpec spec;
        PagedList pages;
        std::size_t focus = 0, ahead = 0;
        std::uint64_t used = 0;
        bool offline = false;
        std::string note;
        std::int64_t loaded_at = 0; // first page from the network or the cache (unix time)
        int empty_run = 0;          // filtered pages in a row without a match
        CatalogWalk walk;           // Kind::Catalog only
        List(ListSpec s, std::size_t window) : spec(std::move(s)), pages(36, window) {}
    };
    struct Detail
    {
        Entry entry;
        Details details;
        std::uint64_t used = 0;
        bool done = false;
    };
    struct Job
    {
        enum class Kind
        {
            None,
            Page,
            Details,
            Owned
        } kind = Kind::None;
        std::string target; // list key or game id
        int page = 0;
        bool force = false;
    };
    void run();
    bool next_job(Job &job); // with mutex_ held; marks the job as running
    void load_page(const Job &job);
    void load_details(const std::string &game_id);
    void load_owned();
    // GET through the disk cache and the rate gates; `ttl` 0 skips the cache. On a failed
    // request an expired cached body is returned with `stale` set.
    net::Response fetch(const std::string &url, const std::string &cache_key, std::int64_t ttl, bool api, bool *stale,
                        bool force = false);
    void wait_gate(RateGate &gate);
    std::string api_key() const;
    void publish() { generation_.fetch_add(1); }

    net::Client &http_;
    DiskCache cache_;
    Options options_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::map<std::string, std::unique_ptr<List>> lists_;
    std::map<std::string, Detail> details_;
    std::deque<std::string> detail_queue_;
    std::map<std::int64_t, std::int64_t> owned_; // game id -> download key id
    bool owned_loaded_ = false, owned_wanted_ = false;
    std::string key_;
    bool allow_adult_ = false;
    std::string current_;      // the list the player looks at
    std::string force_list_;   // refresh requested
    std::uint64_t clock_ = 0;
    std::uint64_t backoff_until_ = 0; // ms; shown while itch.io asks Akeno to slow down
    RateGate feed_gate_, api_gate_;
    std::atomic<std::uint64_t> generation_{0};
    std::string last_error_;
    std::size_t requests_ = 0, cache_hits_ = 0;
    bool stopping_ = false;
    std::thread worker_;
};

} // namespace akeno::itch
