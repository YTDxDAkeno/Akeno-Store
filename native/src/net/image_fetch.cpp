// Akeno Gaming Hub - fetching store artwork into the shared bounded disk cache.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "net/image_fetch.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace akeno::net
{

std::int64_t cache_lifetime(const std::string &cache_control, const ImageFetchOptions &options)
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

ImageFetcher::ImageFetcher(Client &http, std::string dir, ImageFetchOptions options)
    : http_(http), dir_(dir), options_(options), disk_(dir, options.disk)
{
    // Files of the earlier, unbounded cache (16 hex digits, no ending) and metadata whose
    // picture the disk cache evicted are dropped.
    for (const fs::Entry &file : fs::list(dir_))
    {
        if (file.directory)
            continue;
        const std::string path = fs::join(dir_, file.name);
        if (file.name.size() == 16 && file.name.find('.') == std::string::npos)
            fs::remove_tree(path);
        else if (ends_with(file.name, ".meta") && !fs::is_file(path.substr(0, path.size() - 5) + ".img"))
            fs::remove_tree(path);
    }
}

std::string ImageFetcher::meta_path(const std::string &url) const
{
    return fs::join(dir_, hex64(fnv1a(url)) + ".meta");
}

ImageFetcher::Meta &ImageFetcher::meta(const std::string &url)
{
    Meta &m = meta_[url];
    if (!m.loaded)
    {
        m.loaded = true;
        if (const auto text = fs::read_file(meta_path(url), 8 * 1024))
        {
            const auto lines = split(*text, '\n');
            if (lines.size() >= 3 && lines[0] == url) // the hash could collide: the URL decides
            {
                m.etag = lines[1];
                m.expires = std::strtoll(lines[2].c_str(), nullptr, 10);
            }
        }
    }
    return m;
}

void ImageFetcher::fail(Meta &m, ImageFile &out, const std::string &reason, std::int64_t now)
{
    ++m.failures;
    ++stats_.failures;
    m.retry_at = now + retry_delay(m.failures);
    out.reason = reason;
    out.retry_at = m.retry_at;
    out.undecodable = m.undecodable;
}

ImageFile ImageFetcher::fetch(const std::string &url, Cancel *cancel)
{
    ImageFile out;
    if (!is_https_url(url))
    {
        out.reason = "keine HTTPS-Adresse";
        return out;
    }
    const std::int64_t now = platform::unix_time();
    std::string etag, file;
    {
        std::lock_guard lock(mutex_);
        Meta &m = meta(url);
        file = disk_.path(url).value_or("");
        if (!file.empty() && !fs::is_file(file))
            file.clear();
        if (!file.empty() && now < m.expires)
        {
            ++stats_.hits;
            out.path = file;
            return out;
        }
        if (m.undecodable)
            file.clear(); // never hand out a picture that could not be decoded
        if (now < m.retry_at)
        {
            out.path = file;
            out.stale = !file.empty();
            out.reason = m.undecodable ? "Bild nicht lesbar" : "wird später erneut versucht";
            out.retry_at = m.retry_at;
            out.undecodable = m.undecodable;
            return out;
        }
        if (!file.empty())
            etag = m.etag;
    }
    std::vector<std::pair<std::string, std::string>> headers = {{"Accept", "image/png,image/jpeg,image/gif,*/*;q=0.5"}};
    if (!etag.empty())
        headers.emplace_back("If-None-Match", etag);
    const Response response = http_.get(url, options_.disk.max_file, cancel, headers);
    std::lock_guard lock(mutex_);
    Meta &m = meta(url);
    const auto remember = [&](std::int64_t ttl) {
        m.expires = now + std::max<std::int64_t>(ttl, 0);
        m.failures = 0;
        m.retry_at = 0;
        if (ttl >= 0)
            fs::write_atomic(meta_path(url), url + "\n" + m.etag + "\n" + std::to_string(m.expires) + "\n");
        else
            fs::remove_tree(meta_path(url));
    };
    if (response.status == 304 && !file.empty() && response.error.empty())
    {
        remember(cache_lifetime(response.header("cache-control"), options_)); // unchanged: keep it
        ++stats_.revalidated;
        out.path = file;
        return out;
    }
    if (!response.ok() || response.body.empty())
    {
        fail(m, out, !response.error.empty() ? response.error
                     : response.ok()         ? std::string("leere Antwort")
                                             : "HTTP " + std::to_string(response.status),
             now);
        disk_.failed(url, platform::monotonic_ms());
        // Offline or the store hiccuped: the old picture is better than none.
        out.path = file;
        out.stale = !file.empty();
        return out;
    }
    if (!disk_.put(url, response.body))
    {
        fail(m, out, response.body.size() > options_.disk.max_file ? "Bild zu groß" : "Cache nicht beschreibbar", now);
        return out;
    }
    m.etag = sanitize_text(response.header("etag"), 200);
    m.undecodable = false;
    remember(cache_lifetime(response.header("cache-control"), options_));
    ++stats_.downloads;
    out.path = disk_.path(url).value_or("");
    return out;
}

std::string ImageFetcher::cached_path(const std::string &url)
{
    if (!is_https_url(url))
        return {};
    if (undecodable(url))
        return {};
    const std::string path = disk_.path(url).value_or("");
    return fs::is_file(path) ? path : std::string();
}

void ImageFetcher::mark_undecodable(const std::string &url, const std::string &reason)
{
    {
        std::lock_guard lock(mutex_);
        Meta &m = meta(url);
        m.undecodable = true;
        m.etag.clear();
        m.expires = 0;
        // A store may fix its file: ask again, but rarely.
        m.failures = std::max(m.failures, 3) + 1;
        m.retry_at = platform::unix_time() + retry_delay(m.failures);
        ++stats_.failures;
        fs::remove_tree(meta_path(url));
    }
    // The picture itself stays until the disk cache evicts it; it is never served again
    // while the address counts as undecodable, and put() replaces it on a later download.
    disk_.failed(url, platform::monotonic_ms());
    platform::log("[images] %s: %s", host_of(url).c_str(), reason.c_str());
}

bool ImageFetcher::undecodable(const std::string &url) const
{
    std::lock_guard lock(mutex_);
    const auto it = meta_.find(url);
    return it != meta_.end() && it->second.undecodable;
}

ImageFetcher::Stats ImageFetcher::stats() const
{
    std::lock_guard lock(mutex_);
    Stats s = stats_;
    s.bytes = disk_.bytes();
    s.files = disk_.files();
    return s;
}

} // namespace akeno::net
