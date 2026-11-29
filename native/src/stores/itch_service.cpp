// Akeno Gaming Hub - itch.io store engine: one worker thread, cached, rate limited.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"
#include "stores/itch_store.hpp"

#include <algorithm>
#include <chrono>

namespace akeno::itch
{

std::string list_key(const ListSpec &spec)
{
    const std::string fit = spec.fit.empty() ? "" : "|fit=" + spec.fit;
    switch (spec.kind)
    {
    case ListSpec::Kind::Feed:
        return "feed:" + query_key(spec.query) + fit;
    case ListSpec::Kind::Search:
        return "search:" + lower(trim(spec.text)) + fit;
    case ListSpec::Kind::Owned:
        return "owned" + fit;
    case ListSpec::Kind::Catalog:
        return "catalog" + fit;
    }
    return {};
}

Store::Store(net::Client &http, std::string cache_dir, Options options)
    : http_(http), cache_(fs::join(cache_dir, "itch")), options_(options), feed_gate_(options.feed_spacing_ms),
      api_gate_(options.api_spacing_ms)
{
    worker_ = std::thread([this] { run(); });
}

Store::~Store()
{
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (worker_.joinable())
        worker_.join();
}

void Store::set_key(const std::string &key)
{
    std::lock_guard lock(mutex_);
    if (key == key_)
        return;
    key_ = key;
    owned_.clear();
    owned_loaded_ = false;
    owned_wanted_ = !key.empty();
    // What a list or a detail page shows depends on the account (search, purchases, files).
    for (auto it = lists_.begin(); it != lists_.end();)
        if (it->second->spec.kind != ListSpec::Kind::Feed)
            it = lists_.erase(it);
        else
            ++it;
    details_.clear();
    detail_queue_.clear();
    publish();
    wake_.notify_all();
}

bool Store::has_key() const
{
    std::lock_guard lock(mutex_);
    return !key_.empty();
}

std::string Store::api_key() const
{
    std::lock_guard lock(mutex_);
    return key_;
}

void Store::set_allow_adult(bool allow)
{
    std::lock_guard lock(mutex_);
    if (allow == allow_adult_)
        return;
    allow_adult_ = allow;
    lists_.clear(); // every feed page is filtered again
    current_.clear();
    publish();
}

bool Store::allow_adult() const
{
    std::lock_guard lock(mutex_);
    return allow_adult_;
}

std::string Store::open(const ListSpec &spec)
{
    const std::string key = list_key(spec);
    std::lock_guard lock(mutex_);
    auto it = lists_.find(key);
    const std::int64_t now = platform::unix_time();
    if (it == lists_.end())
    {
        auto list = std::make_unique<List>(spec, options_.page_window);
        if (spec.kind == ListSpec::Kind::Search && key_.empty())
            list->note = "Ohne itch.io-Konto gibt es keine Volltextsuche: Akeno zeigt den passenden Tag „" +
                         tag_slug(spec.text) + "“ aus den öffentlichen Feeds.";
        else if (spec.kind == ListSpec::Kind::Catalog)
            list->note = "Gesamtkatalog: Akeno geht die öffentlichen Feeds nacheinander durch (neueste zuerst, dann "
                         "jedes Genre und jeder Tag aus itch.io's Sitemap). Jedes Spiel erscheint einmal.";
        else if (spec.kind == ListSpec::Kind::Owned && key_.empty())
            list->note = "Verbinde dein itch.io-Konto, um deine gekauften und erhaltenen Spiele zu sehen.";
        it = lists_.emplace(key, std::move(list)).first;
    }
    else
    {
        // Back to a list after its expiry: start over so new releases appear.
        List &list = *it->second;
        const std::int64_t ttl = spec.query.sort == "newest" ? options_.newest_ttl : options_.feed_ttl;
        if (list.loaded_at && now - list.loaded_at > ttl)
        {
            list.pages.clear();
            list.loaded_at = 0;
            list.focus = 0;
        }
    }
    it->second->used = ++clock_;
    current_ = key;
    // Bounded memory: the least recently used lists go first.
    while (lists_.size() > options_.max_lists)
    {
        auto oldest = lists_.end();
        for (auto l = lists_.begin(); l != lists_.end(); ++l)
            if (l->first != current_ && (oldest == lists_.end() || l->second->used < oldest->second->used))
                oldest = l;
        if (oldest == lists_.end())
            break;
        lists_.erase(oldest);
    }
    publish();
    wake_.notify_all();
    return key;
}

void Store::focus(const std::string &list, std::size_t index, std::size_t ahead)
{
    std::lock_guard lock(mutex_);
    const auto it = lists_.find(list);
    if (it == lists_.end())
        return;
    List &l = *it->second;
    if (l.focus != index || l.ahead != ahead)
    {
        l.focus = index;
        l.ahead = ahead;
        const std::size_t before = l.pages.resident();
        l.pages.evict(index);
        if (l.pages.resident() != before)
            publish();
    }
    current_ = list;
    wake_.notify_all();
}

void Store::more(const std::string &list)
{
    std::lock_guard lock(mutex_);
    const auto it = lists_.find(list);
    if (it == lists_.end())
        return;
    it->second->empty_run = 0;
    wake_.notify_all();
}

void Store::refresh(const std::string &list)
{
    std::lock_guard lock(mutex_);
    const auto it = lists_.find(list);
    if (it == lists_.end())
        return;
    it->second->pages.clear();
    it->second->loaded_at = 0;
    it->second->empty_run = 0;
    force_list_ = list;
    current_ = list;
    publish();
    wake_.notify_all();
}

ListView Store::view(const std::string &list, std::size_t first, std::size_t count) const
{
    ListView view;
    std::lock_guard lock(mutex_);
    const auto it = lists_.find(list);
    if (it == lists_.end())
        return view;
    const List &l = *it->second;
    view.count = l.pages.count();
    view.end = l.pages.end_reached();
    view.error = l.pages.error();
    view.note = l.note;
    view.offline = l.offline;
    view.stalled = l.empty_run >= 5 && !l.pages.end_reached();
    view.first = first;
    const std::uint64_t now = platform::monotonic_ms();
    if (backoff_until_ > now && view.error.empty())
        view.error = "itch.io bremst die Anfragen (HTTP 429) – nächster Versuch in " +
                     std::to_string((backoff_until_ - now + 999) / 1000) + " s";
    for (std::size_t i = first; i < first + count && i < view.count; ++i)
    {
        const Entry *entry = l.pages.at(i);
        view.entries.push_back(entry ? std::optional<Entry>(*entry) : std::nullopt);
        view.loading |= !entry && l.pages.is_loading(l.pages.page_of(i));
    }
    view.loading |= l.pages.any_loading();
    return view;
}

void Store::want_details(const Entry &entry)
{
    std::lock_guard lock(mutex_);
    const std::string &id = entry.game.id;
    auto it = details_.find(id);
    if (it == details_.end())
    {
        Detail detail;
        detail.entry = entry;
        detail.details.entry = entry;
        it = details_.emplace(id, std::move(detail)).first;
    }
    it->second.used = ++clock_;
    if (!it->second.done)
    {
        detail_queue_.erase(std::remove(detail_queue_.begin(), detail_queue_.end(), id), detail_queue_.end());
        detail_queue_.push_front(id);
    }
    while (details_.size() > options_.max_details)
    {
        auto oldest = details_.end();
        for (auto d = details_.begin(); d != details_.end(); ++d)
            if (d->first != id && (oldest == details_.end() || d->second.used < oldest->second.used))
                oldest = d;
        if (oldest == details_.end())
            break;
        detail_queue_.erase(std::remove(detail_queue_.begin(), detail_queue_.end(), oldest->first), detail_queue_.end());
        details_.erase(oldest);
    }
    wake_.notify_all();
}

std::optional<Details> Store::details(const std::string &game_id) const
{
    std::lock_guard lock(mutex_);
    const auto it = details_.find(game_id);
    if (it == details_.end())
        return std::nullopt;
    return it->second.details;
}

std::int64_t Store::owned_key(std::int64_t game_id) const
{
    std::lock_guard lock(mutex_);
    const auto it = owned_.find(game_id);
    return it == owned_.end() ? 0 : it->second;
}

std::size_t Store::owned_count() const
{
    std::lock_guard lock(mutex_);
    return owned_.size();
}

bool Store::owned_loaded() const
{
    std::lock_guard lock(mutex_);
    return owned_loaded_;
}

std::string Store::status() const
{
    std::lock_guard lock(mutex_);
    std::string text = std::to_string(requests_) + " Anfragen, " + std::to_string(cache_hits_) + " aus dem Cache, " +
                       std::to_string(lists_.size()) + " Listen im Speicher";
    std::size_t entries = 0;
    for (const auto &[key, list] : lists_)
        entries += list->pages.resident_entries();
    text += " (" + std::to_string(entries) + " Einträge)";
    if (!key_.empty())
        text += owned_loaded_ ? " · " + std::to_string(owned_.size()) + " eigene Spiele" : " · Käufe werden geladen";
    const std::uint64_t now = platform::monotonic_ms();
    if (backoff_until_ > now)
        text += " · gebremst (HTTP 429), noch " + std::to_string((backoff_until_ - now) / 1000) + " s";
    if (!last_error_.empty())
        text += " · zuletzt: " + last_error_;
    return text;
}

// ---------------------------------------------------------------------------------------
// Worker

bool Store::next_job(Job &job)
{
    // 1. The detail page the player has open (most recent request first).
    while (!detail_queue_.empty())
    {
        const std::string id = detail_queue_.front();
        detail_queue_.pop_front();
        const auto it = details_.find(id);
        if (it != details_.end() && !it->second.done)
        {
            job = {Job::Kind::Details, id, 0, false};
            return true;
        }
    }
    // 2. The list on screen: the page its focus needs.
    if (const auto it = lists_.find(current_); it != lists_.end())
    {
        List &list = *it->second;
        const bool needs_key = list.spec.kind == ListSpec::Kind::Owned;
        const bool stalled = list.empty_run >= 5; // a filter matched nothing in five pages: wait for more()
        const int page = (needs_key && key_.empty()) || stalled ? -1 : list.pages.wanted(list.focus, list.ahead);
        if (page >= 0)
        {
            list.pages.loading(page);
            job = {Job::Kind::Page, current_, page, force_list_ == current_};
            force_list_.clear();
            publish();
            return true;
        }
    }
    // 3. The player's purchases, for prices and "Meine Spiele".
    if (owned_wanted_ && !key_.empty())
    {
        owned_wanted_ = false;
        job = {Job::Kind::Owned, "", 0, false};
        return true;
    }
    return false;
}

void Store::run()
{
    // Old cache files go first (a week; at most 3000 files).
    cache_.prune(platform::unix_time(), 7 * 24 * 3600, 3000);
    for (;;)
    {
        Job job;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [&] { return stopping_ || next_job(job); });
            if (stopping_)
                return;
        }
        switch (job.kind)
        {
        case Job::Kind::Page:
            load_page(job);
            break;
        case Job::Kind::Details:
            load_details(job.target);
            break;
        case Job::Kind::Owned:
            load_owned();
            break;
        case Job::Kind::None:
            break;
        }
        publish();
    }
}

void Store::wait_gate(RateGate &gate)
{
    std::unique_lock lock(mutex_);
    for (;;)
    {
        const std::uint64_t now = platform::monotonic_ms();
        const std::uint64_t wait = gate.wait(now);
        if (stopping_ || wait == 0)
            return;
        wake_.wait_for(lock, std::chrono::milliseconds(std::min<std::uint64_t>(wait, 1000)));
    }
}

net::Response Store::fetch(const std::string &url, const std::string &cache_key, std::int64_t ttl, bool api,
                           bool *stale, bool force)
{
    if (stale)
        *stale = false;
    const std::int64_t now = platform::unix_time();
    if (ttl > 0 && !force)
        if (auto body = cache_.get(cache_key, now, ttl))
        {
            std::lock_guard lock(mutex_);
            ++cache_hits_;
            net::Response cached;
            cached.status = 200;
            cached.body = std::move(*body);
            return cached;
        }
    RateGate &gate = api ? api_gate_ : feed_gate_;
    wait_gate(gate);
    std::vector<std::pair<std::string, std::string>> headers;
    if (api)
    {
        headers.emplace_back("Authorization", "Bearer " + api_key());
        headers.emplace_back("Accept", "application/vnd.itch.v2");
    }
    net::Response response = http_.get(url, 8 * 1024 * 1024, nullptr, headers);
    const std::uint64_t done = platform::monotonic_ms();
    gate.sent(done);
    gate.answered(response.error.empty() ? response.status : 0, done, response.header("retry-after"));
    {
        std::lock_guard lock(mutex_);
        ++requests_;
        backoff_until_ = std::max(feed_gate_.blocked_until(), api_gate_.blocked_until());
        if (!response.ok())
            last_error_ = sanitize_text(host_of(url) + ": " +
                                            (response.error.empty() ? "HTTP " + std::to_string(response.status)
                                                                    : response.error),
                                        160);
    }
    if (response.status == 429 || response.status == 503)
        platform::log("[itch] %s: HTTP %d, backing off %llu ms", host_of(url).c_str(), response.status,
                      static_cast<unsigned long long>(gate.backoff()));
    if (response.ok() && ttl > 0)
        cache_.put(cache_key, response.body, now);
    else if (!response.ok() && ttl > 0 && response.status != 404)
    {
        bool expired = false;
        if (auto body = cache_.get(cache_key, now, ttl, &expired))
        {
            // Offline or refused: what was loaded before, marked as such.
            net::Response cached;
            cached.status = 200;
            cached.body = std::move(*body);
            if (stale)
                *stale = true;
            return cached;
        }
    }
    return response;
}

void Store::load_page(const Job &job)
{
    ListSpec spec;
    bool allow_adult = false, has_key = false;
    {
        std::lock_guard lock(mutex_);
        const auto it = lists_.find(job.target);
        if (it == lists_.end())
            return;
        spec = it->second->spec;
        allow_adult = allow_adult_;
        has_key = !key_.empty();
    }
    std::vector<Entry> entries;
    std::size_t items = 0;
    std::string error, note;
    bool stale = false, end = false, retry = false;
    const auto http_error = [&](const net::Response &r) {
        return !r.error.empty() ? r.error : "itch.io antwortete mit HTTP " + std::to_string(r.status);
    };
    const auto feed = [&](const Query &query, const std::string &engine) {
        const std::string url = feed_url(query, job.page);
        const net::Response r =
            fetch(url, url, query.sort == "newest" ? options_.newest_ttl : options_.feed_ttl, false, &stale, job.force);
        if (r.status == 404)
        {
            end = true; // no such page (or no such tag)
            return;
        }
        if (r.status == 429 || r.status == 503)
        {
            retry = true;
            return;
        }
        FeedPage page;
        if (!r.ok())
            error = http_error(r);
        else if (parse_feed(r.body, allow_adult, engine, page, error))
        {
            items = page.items;
            entries = std::move(page.entries);
        }
    };
    if (spec.kind == ListSpec::Kind::Feed)
        feed(spec.query, spec.query.engine);
    else if (spec.kind == ListSpec::Kind::Search)
    {
        bool searched = false;
        if (has_key)
        {
            // The official client's search (not part of itch.io's public API documentation).
            const std::string url = "https://api.itch.io/search/games?query=" + url_encode(trim(spec.text)) +
                                    "&page=" + std::to_string(job.page + 1);
            const net::Response r = fetch(url, url, options_.feed_ttl, true, &stale, job.force);
            std::vector<ApiGame> games;
            std::int64_t per_page = 0;
            if (r.status == 429 || r.status == 503)
            {
                retry = true;
                searched = true;
            }
            else if (r.ok() && parse_search(r.body, games, &per_page, error))
            {
                searched = true;
                for (const ApiGame &game : games)
                    if (game.classification == "game" || game.classification.empty())
                        entries.push_back(entry_from_api(game, allow_adult));
                // Full page: more may follow. The API's page size is its own (per_page).
                items = !games.empty() && (per_page <= 0 || static_cast<std::int64_t>(games.size()) >= per_page) ? 36 : 0;
            }
            else if (r.status == 401 || r.status == 403)
            {
                error.clear();
                note = "Dein itch.io-Schlüssel darf die Suche nicht nutzen; Akeno zeigt den passenden Tag aus den "
                       "öffentlichen Feeds.";
            }
            else
            {
                searched = true;
                if (error.empty())
                    error = http_error(r);
            }
        }
        if (!searched)
        {
            Query query;
            query.tag = tag_slug(spec.text);
            if (query.tag.empty())
                end = true;
            else
                feed(query, "");
        }
    }
    else if (spec.kind == ListSpec::Kind::Catalog)
    {
        // --- catalog walk: one feed after the other, beyond each feed's 200-page end ---
        bool ready = false;
        {
            std::lock_guard lock(mutex_);
            const auto it = lists_.find(job.target);
            if (it == lists_.end())
                return;
            ready = it->second->walk.ready();
        }
        if (!ready)
        {
            // itch.io's own browse sitemap (named in robots.txt) lists every genre and tag.
            const std::string url = "https://itch.io/sitemaps/browse.xml";
            bool ignored = false;
            const net::Response r = fetch(url, url, 7 * 24 * 3600, false, &ignored, false);
            std::vector<std::string> shards;
            if (r.ok())
                shards = parse_browse_sitemap(r.body, allow_adult);
            if (shards.size() < 2)
                shards = default_shards();
            std::lock_guard lock(mutex_);
            const auto it = lists_.find(job.target);
            if (it == lists_.end())
                return;
            if (!it->second->walk.ready())
                it->second->walk.set_shards(std::move(shards));
        }
        for (int hop = 0; hop < 4 && !retry && error.empty(); ++hop)
        {
            int shard = -1, local = 0;
            std::string path;
            {
                std::lock_guard lock(mutex_);
                const auto it = lists_.find(job.target);
                if (it == lists_.end())
                    return;
                CatalogWalk &walk = it->second->walk;
                if (!walk.locate(job.page, shard, local))
                {
                    if (shard >= walk.shard_count())
                        end = true; // every shard walked
                    else
                        retry = true; // the page before is not mapped yet
                    break;
                }
                path = walk.shards()[static_cast<std::size_t>(shard)];
            }
            const std::string url = shard_url(path, local);
            const net::Response r = fetch(url, url, local == 0 ? options_.newest_ttl : options_.feed_ttl, false,
                                          &stale, job.force);
            if (r.status == 429 || r.status == 503)
            {
                retry = true;
                break;
            }
            FeedPage page;
            const bool parsed = r.ok() && parse_feed(r.body, allow_adult, "", page, error);
            std::lock_guard lock(mutex_);
            const auto it = lists_.find(job.target);
            if (it == lists_.end())
                return;
            CatalogWalk &walk = it->second->walk;
            if (r.status == 404 || (parsed && page.items == 0))
            {
                error.clear();
                if (!walk.advance(job.page))
                {
                    end = true;
                    break;
                }
                continue; // this shard is done: the same global page reads the next one
            }
            if (!parsed)
            {
                if (error.empty())
                    error = http_error(r);
                break;
            }
            if (page.items < 36)
                walk.ended_after(job.page);
            walk.dedupe(job.page, page.entries);
            entries = std::move(page.entries);
            items = 36; // the walk goes on with the next shard; only the last shard ends it
            break;
        }
        if (!retry && !end && error.empty() && items == 0)
            retry = true; // four empty shards in a row: continue with the next job
    }
    else if (spec.kind == ListSpec::Kind::Owned)
    {
        const std::string url =
            "https://api.itch.io/profile/owned-keys?page=" + std::to_string(job.page + 1) + "&per_page=50";
        const net::Response r = fetch(url, url + "#" + hex64(fnv1a(api_key())), options_.owned_ttl, true, &stale,
                                      job.force);
        std::vector<OwnedKey> keys;
        if (r.status == 429 || r.status == 503)
            retry = true;
        else if (r.ok() && parse_owned_keys(r.body, keys, error))
        {
            for (const OwnedKey &key : keys)
                entries.push_back(entry_from_owned(key));
            items = keys.empty() ? 0 : 36; // short pages can be followed by more; an empty one ends the list
        }
        else if (error.empty())
            error = http_error(r);
    }

    std::lock_guard lock(mutex_);
    const auto it = lists_.find(job.target);
    if (it == lists_.end())
        return;
    List &list = *it->second;
    if (!note.empty())
        list.note = note;
    if (retry)
        list.pages.reset(job.page);
    else if (end)
        list.pages.put(job.page, {}, 0);
    else if (!error.empty() && entries.empty() && items == 0)
        list.pages.fail(job.page, error);
    else
    {
        if (!spec.fit.empty())
        {
            // The compatibility filter works on what arrives, so the window holds matches only.
            const std::size_t before = entries.size();
            entries.erase(std::remove_if(entries.begin(), entries.end(),
                                         [&](const Entry &e) { return spec.fit != fit_key(e.verdict.fit); }),
                          entries.end());
            list.empty_run = before && entries.empty() ? list.empty_run + 1 : entries.empty() ? list.empty_run : 0;
        }
        list.pages.put(job.page, std::move(entries), items);
        list.offline = stale;
        if (job.page == 0 || !list.loaded_at)
            list.loaded_at = platform::unix_time();
    }
    list.pages.evict(list.focus);
}

void Store::load_details(const std::string &game_id)
{
    Entry entry;
    std::string key;
    {
        std::lock_guard lock(mutex_);
        const auto it = details_.find(game_id);
        if (it == details_.end())
            return;
        entry = it->second.entry;
        key = key_;
    }
    Details d;
    d.loading = false;
    Game &g = entry.game;
    // data.json: the numeric id, and whatever else the page states.
    {
        const std::string url = g.page_url + "/data.json";
        bool stale = false;
        const net::Response r = fetch(url, url, options_.page_ttl, false, &stale);
        std::string error;
        if (r.ok() && parse_data_json(r.body, d.page, error))
        {
            d.page_loaded = true;
            g.itch_game_id = std::to_string(d.page.id);
            if (!d.page.authors.empty())
                g.developer = d.page.authors.front();
            if (g.cover_url.empty() && !d.page.cover.empty())
                g.cover_url = g.icon_url = d.page.cover;
            for (const std::string &shot : d.page.screenshots)
                g.screenshots.push_back(shot);
        }
        else if (g.itch_game_id.empty())
            d.error = "Die Spielseite (data.json) ist nicht erreichbar: " +
                      (!error.empty() ? error : !r.error.empty() ? r.error : "HTTP " + std::to_string(r.status));
    }
    if (!key.empty() && !g.itch_game_id.empty())
    {
        const std::string id = g.itch_game_id;
        std::string error;
        bool stale = false;
        const std::string game_url = "https://api.itch.io/games/" + id;
        const net::Response info = fetch(game_url, game_url, options_.api_ttl, true, &stale);
        if (info.ok() && parse_api_game(info.body, d.api, error))
        {
            d.api_loaded = true;
            if (!d.api.developer.empty())
                g.developer = d.api.developer;
            entry.platforms.windows |= d.api.platforms.windows;
            entry.platforms.linux |= d.api.platforms.linux;
            entry.platforms.osx |= d.api.platforms.osx;
            if (d.api.min_price >= 0)
                g.free = d.api.min_price == 0;
        }
        // The player's key for this game (purchase or claim): the owned list, else one documented query.
        std::int64_t key_id = 0;
        {
            std::lock_guard lock(mutex_);
            if (const auto it = owned_.find(std::strtoll(id.c_str(), nullptr, 10)); it != owned_.end())
                key_id = it->second;
        }
        if (!key_id && !g.free && !owned_loaded())
        {
            const std::string url = "https://api.itch.io/profile/owned-keys?game_ids=" + id;
            const net::Response r = fetch(url, url + "#" + hex64(fnv1a(key)), options_.owned_ttl, true, &stale);
            std::vector<OwnedKey> keys;
            if (r.ok() && parse_owned_keys(r.body, keys, error))
                for (const OwnedKey &k : keys)
                    if (std::to_string(k.game_id) == id)
                        key_id = k.id;
        }
        d.key_id = key_id;
        if (key_id)
            g.itch_key_id = std::to_string(key_id);
        d.paid = !g.free && !key_id;
        const std::string credentials = key_id ? "?download_key_id=" + std::to_string(key_id) : "";
        const std::string uploads_url = "https://api.itch.io/games/" + id + "/uploads" + credentials;
        const net::Response up = fetch(uploads_url, uploads_url + "#" + hex64(fnv1a(key)), options_.uploads_ttl, true,
                                       &stale);
        error.clear();
        if (up.ok() && parse_uploads(up.body, d.uploads, error))
        {
            d.uploads_loaded = true;
            // The files decide: a verdict that knows which archives really exist.
            entry.verdict = derive_fit(entry.platforms, entry.engine, &d.uploads);
            apply_verdict(entry);
        }
        else
            d.uploads_error = !error.empty() ? error
                              : up.status == 401 || up.status == 403
                                  ? "Dein itch.io-Schlüssel darf die Dateiliste nicht lesen (HTTP " +
                                        std::to_string(up.status) + ")"
                              : !up.error.empty() ? up.error
                                                  : "Dateiliste: HTTP " + std::to_string(up.status);
    }
    else
    {
        entry.verdict = derive_fit(entry.platforms, entry.engine);
        apply_verdict(entry);
    }
    d.entry = entry;
    std::lock_guard lock(mutex_);
    const auto it = details_.find(game_id);
    if (it == details_.end())
        return;
    it->second.details = std::move(d);
    it->second.entry = entry;
    it->second.done = true;
}

void Store::load_owned()
{
    const std::string key = api_key();
    std::map<std::int64_t, std::int64_t> owned;
    bool ok = true;
    // "Keep requesting pages until one comes back empty" (itch.io's documentation).
    for (int page = 1; page <= 400; ++page)
    {
        const std::string url = "https://api.itch.io/profile/owned-keys?page=" + std::to_string(page) + "&per_page=500";
        bool stale = false;
        const net::Response r = fetch(url, url + "#" + hex64(fnv1a(key)), options_.owned_ttl, true, &stale);
        std::vector<OwnedKey> keys;
        std::string error;
        if (!r.ok() || !parse_owned_keys(r.body, keys, error))
        {
            ok = false;
            break;
        }
        if (keys.empty())
            break;
        for (const OwnedKey &k : keys)
            owned.emplace(k.game_id, k.id);
        std::lock_guard lock(mutex_);
        if (stopping_ || key_ != key)
            return;
    }
    std::lock_guard lock(mutex_);
    if (key_ != key)
        return;
    owned_ = std::move(owned);
    owned_loaded_ = ok;
    if (!ok)
        last_error_ = "Käufe (owned-keys) konnten nicht geladen werden";
}

} // namespace akeno::itch
