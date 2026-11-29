// Akeno Gaming Hub - bounded disk cache for store artwork.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "net/image_cache.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace akeno::net
{

std::int64_t cache_lifetime(const std::string &cache_control, const ImageCacheOptions &options)
{
    const std::string cc = lower(cache_control);
    if (cc.find("no-store") != std::string::npos)
        return -1;
    std::int64_t ttl = options.default_ttl;
    if (cc.find("no-cache") != std::string::npos)
        ttl = 0;
    const std::size_t at = cc.find("max-age=");
    if (at != std::string::npos)
        ttl = std::strtoll(cc.c_str() + at + 8, nullptr, 10);
    // Artwork rarely changes: ask again after an hour at the earliest, a month at the latest.
    return std::clamp(ttl, options.min_ttl, options.max_ttl);
}

std::int64_t retry_delay(int failures)
{
    static const std::int64_t steps[] = {30, 120, 600, 3600};
    if (failures <= 0)
        return 0;
    return steps[std::min(failures, 4) - 1];
}

ImageCache::ImageCache(Client &http, std::string dir, ImageCacheOptions options)
    : http_(http), dir_(std::move(dir)), options_(options)
{
    fs::make_dirs(dir_);
    // Read what is on disk. Files of the earlier cache (16 hex digits, no metadata) are dropped.
    std::lock_guard lock(mutex_);
    for (const fs::Entry &file : fs::list(dir_))
    {
        if (file.directory)
            continue;
        const std::string path = fs::join(dir_, file.name);
        if (file.name.size() == 16 && file.name.find('.') == std::string::npos)
        {
            fs::remove_tree(path);
            continue;
        }
        if (!ends_with(file.name, ".meta") || file.name.size() != 21)
        {
            if (file.name.find(".tmp") != std::string::npos)
                fs::remove_tree(path); // a write that never finished
            continue;
        }
        const std::string k = file.name.substr(0, 16);
        const auto text = fs::read_file(path, 8 * 1024);
        const auto lines = text ? split(*text, '\n') : std::vector<std::string>{};
        const auto size = fs::file_size(data_path(k));
        if (lines.size() < 4 || !size || !is_https_url(lines[0]))
        {
            fs::remove_tree(path);
            fs::remove_tree(data_path(k));
            continue;
        }
        Entry e;
        e.url = lines[0];
        e.etag = lines[1];
        e.expires = std::strtoll(lines[2].c_str(), nullptr, 10);
        e.used = std::strtoll(lines[3].c_str(), nullptr, 10);
        e.size = *size;
        e.on_disk = true;
        entries_[k] = e;
        stats_.bytes += e.size;
    }
    // Pictures whose metadata is gone (no-store answers, interrupted writes) are not kept.
    for (const fs::Entry &file : fs::list(dir_))
        if (!file.directory && ends_with(file.name, ".img") &&
            entries_.find(file.name.substr(0, file.name.size() - 4)) == entries_.end())
            fs::remove_tree(fs::join(dir_, file.name));
    trim_locked();
}

std::string ImageCache::key(const std::string &url) const { return hex64(fnv1a(url)); }
std::string ImageCache::data_path(const std::string &k) const { return fs::join(dir_, k + ".img"); }
std::string ImageCache::meta_path(const std::string &k) const { return fs::join(dir_, k + ".meta"); }

void ImageCache::write_meta(const std::string &k, const Entry &e) const
{
    fs::write_atomic(meta_path(k), e.url + "\n" + e.etag + "\n" + std::to_string(e.expires) + "\n" +
                                       std::to_string(e.used) + "\n");
}

void ImageCache::fail(Entry &e, ImageFile &out, const std::string &reason, std::int64_t now)
{
    ++e.failures;
    ++stats_.failures;
    e.retry_at = now + retry_delay(e.failures);
    out.state = ImageFile::State::Failed;
    out.reason = reason;
    out.retry_at = e.retry_at;
    out.undecodable = e.undecodable;
}

ImageFile ImageCache::fetch(const std::string &url, Cancel *cancel)
{
    ImageFile out;
    if (!is_https_url(url))
    {
        out.reason = "keine HTTPS-Adresse";
        return out;
    }
    const std::string k = key(url);
    const std::int64_t now = platform::unix_time();
    std::string etag;
    bool have_file = false;
    {
        std::lock_guard lock(mutex_);
        Entry &e = entries_[k];
        if (e.url.empty())
            e.url = url;
        if (e.url != url) // a hash collision: the newer address takes the slot
        {
            fs::remove_tree(data_path(k));
            stats_.bytes -= std::min(stats_.bytes, e.size);
            e = Entry();
            e.url = url;
        }
        have_file = e.on_disk && fs::is_file(data_path(k));
        if (have_file && now < e.expires)
        {
            e.used = now;
            ++stats_.hits;
            out.state = ImageFile::State::Ready;
            out.path = data_path(k);
            return out;
        }
        if (now < e.retry_at)
        {
            if (have_file)
            {
                e.used = now;
                out.state = ImageFile::State::Ready;
                out.path = data_path(k);
                out.stale = true;
                return out;
            }
            out.reason = e.undecodable ? "Bild nicht lesbar" : "wird später erneut versucht";
            out.retry_at = e.retry_at;
            out.undecodable = e.undecodable;
            return out;
        }
        if (have_file)
            etag = e.etag;
    }
    std::vector<std::pair<std::string, std::string>> headers = {{"Accept", "image/png,image/jpeg,image/gif,*/*;q=0.5"}};
    if (!etag.empty())
        headers.emplace_back("If-None-Match", etag);
    const Response response = http_.get(url, options_.max_file, cancel, headers);
    std::lock_guard lock(mutex_);
    Entry &e = entries_[k];
    if (response.status == 304 && have_file && response.error.empty())
    {
        // Unchanged: keep the file, extend its life.
        const std::int64_t ttl = cache_lifetime(response.header("cache-control"), options_);
        e.expires = now + std::max<std::int64_t>(ttl, 0);
        e.used = now;
        e.failures = 0;
        e.retry_at = 0;
        ++stats_.revalidated;
        write_meta(k, e);
        out.state = ImageFile::State::Ready;
        out.path = data_path(k);
        return out;
    }
    if (!response.ok() || response.body.empty())
    {
        const std::string reason = !response.error.empty() ? response.error
                                   : response.ok()         ? std::string("leere Antwort")
                                                           : "HTTP " + std::to_string(response.status);
        fail(e, out, reason, now);
        if (have_file)
        {
            // Offline or the store hiccuped: the old picture is better than none.
            e.used = now;
            out.state = ImageFile::State::Ready;
            out.path = data_path(k);
            out.stale = true;
        }
        return out;
    }
    const std::int64_t ttl = cache_lifetime(response.header("cache-control"), options_);
    if (!fs::write_atomic(data_path(k), response.body))
    {
        fail(e, out, "Cache nicht beschreibbar", now);
        return out;
    }
    stats_.bytes -= std::min(stats_.bytes, e.on_disk ? e.size : 0);
    e.size = response.body.size();
    stats_.bytes += e.size;
    e.on_disk = true;
    e.etag = sanitize_text(response.header("etag"), 200);
    e.expires = now + std::max<std::int64_t>(ttl, 0);
    e.used = now;
    e.failures = 0;
    e.retry_at = 0;
    e.undecodable = false;
    ++stats_.downloads;
    if (ttl >= 0)
        write_meta(k, e);
    out.state = ImageFile::State::Ready;
    out.path = data_path(k);
    trim_locked();
    // no-store: the caller reads it now; it is not kept for the next start.
    if (ttl < 0)
        fs::remove_tree(meta_path(k));
    return out;
}

std::string ImageCache::cached_path(const std::string &url) const
{
    if (!is_https_url(url))
        return {};
    std::lock_guard lock(mutex_);
    const auto it = entries_.find(key(url));
    if (it == entries_.end() || !it->second.on_disk || it->second.url != url)
        return {};
    const std::string path = data_path(it->first);
    return fs::is_file(path) ? path : std::string();
}

void ImageCache::mark_undecodable(const std::string &url, const std::string &reason)
{
    std::lock_guard lock(mutex_);
    const std::string k = key(url);
    Entry &e = entries_[k];
    e.url = url;
    if (e.on_disk)
    {
        fs::remove_tree(data_path(k));
        fs::remove_tree(meta_path(k));
        stats_.bytes -= std::min(stats_.bytes, e.size);
        e.on_disk = false;
        e.size = 0;
    }
    e.undecodable = true;
    e.etag.clear();
    // A store may fix its file: ask again, but rarely.
    e.failures = std::max(e.failures, 3) + 1;
    e.retry_at = platform::unix_time() + retry_delay(e.failures);
    ++stats_.failures;
    platform::log("[images] %s: %s", host_of(url).c_str(), reason.c_str());
}

bool ImageCache::undecodable(const std::string &url) const
{
    std::lock_guard lock(mutex_);
    const auto it = entries_.find(key(url));
    return it != entries_.end() && it->second.undecodable;
}

void ImageCache::trim()
{
    std::lock_guard lock(mutex_);
    trim_locked();
}

void ImageCache::trim_locked()
{
    if (stats_.bytes <= options_.max_bytes)
        return;
    // Least recently used first, down to 90 % of the limit so trimming does not run every time.
    std::vector<std::pair<std::int64_t, std::string>> order;
    for (const auto &[k, e] : entries_)
        if (e.on_disk)
            order.emplace_back(e.used, k);
    std::sort(order.begin(), order.end());
    const std::uint64_t target = options_.max_bytes / 10 * 9;
    for (const auto &[used, k] : order)
    {
        if (stats_.bytes <= target)
            break;
        Entry &e = entries_[k];
        fs::remove_tree(data_path(k));
        fs::remove_tree(meta_path(k));
        stats_.bytes -= std::min(stats_.bytes, e.size);
        e.on_disk = false;
        e.size = 0;
        ++stats_.evicted;
    }
}

ImageCache::Stats ImageCache::stats() const
{
    std::lock_guard lock(mutex_);
    Stats s = stats_;
    s.files = 0;
    for (const auto &[k, e] : entries_)
        s.files += e.on_disk ? 1 : 0;
    return s;
}

} // namespace akeno::net
