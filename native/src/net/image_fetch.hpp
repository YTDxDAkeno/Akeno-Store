// Akeno Gaming Hub - fetching store artwork (covers, icons, logos, backgrounds) into the shared
// bounded disk cache (net/image_cache.hpp, ImageDiskCache: LRU, size limit).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Used by the UI's texture loader (ui/images.cpp) and the home-screen tile icons. Only HTTPS
// addresses that a store's own record names are fetched; Akeno never searches the web for
// artwork. On top of the disk cache this layer:
//   * honours Cache-Control max-age / no-store (clamped to 1 h ... 30 days) and revalidates
//     expired pictures with If-None-Match (ETag) instead of downloading them again,
//   * keeps serving an expired picture when revalidation fails (offline),
//   * backs off after failures (30 s, 2 min, 10 min, 1 h) instead of asking on every frame,
//   * forgets a picture that cannot be decoded (mark_undecodable) and reports it, so the UI
//     draws its neutral labelled placeholder rather than broken art.
// ETag and expiry live beside each picture in <dir>/<hash>.meta. Thread safe; fetch() blocks.
#pragma once

#include "net/http.hpp"
#include "net/image_cache.hpp"

#include <cstdint>
#include <map>
#include <mutex>
#include <string>

namespace akeno::net
{

struct ImageFetchOptions
{
    ImageDiskCache::Options disk;                   // size limit and largest picture
    std::int64_t default_ttl = 7 * 86400;           // when the server says nothing
    std::int64_t min_ttl = 3600, max_ttl = 30 * 86400;
};

struct ImageFile
{
    std::string path;          // the picture on disk ("" when there is none)
    std::string reason;        // why there is none
    std::int64_t retry_at = 0; // unix time of the next attempt
    bool stale = false;        // expired and revalidation failed: the old picture is served
    bool undecodable = false;  // the store's file is not a picture Akeno can read
    bool ok() const { return !path.empty(); }
};

class ImageFetcher
{
  public:
    ImageFetcher(Client &http, std::string dir, ImageFetchOptions options = {});

    // The picture for an HTTPS `url` on disk: cached, revalidated after expiry, or downloaded.
    ImageFile fetch(const std::string &url, Cancel *cancel = nullptr);
    // The cached file for `url` without any network access ("" when there is none).
    std::string cached_path(const std::string &url);
    // The caller could not decode the file: drop it and back off (the UI shows its placeholder).
    void mark_undecodable(const std::string &url, const std::string &reason);
    bool undecodable(const std::string &url) const;
    ImageDiskCache &disk() { return disk_; }

    struct Stats
    {
        std::uint64_t bytes = 0;
        std::size_t files = 0, hits = 0, downloads = 0, revalidated = 0, failures = 0;
    };
    Stats stats() const;

  private:
    struct Meta
    {
        std::string etag;
        std::int64_t expires = 0, retry_at = 0;
        int failures = 0;
        bool undecodable = false;
        bool loaded = false;
    };
    Meta &meta(const std::string &url); // with mutex_ held; reads <hash>.meta once
    std::string meta_path(const std::string &url) const;
    void fail(Meta &m, ImageFile &out, const std::string &reason, std::int64_t now);

    Client &http_;
    std::string dir_;
    ImageFetchOptions options_;
    ImageDiskCache disk_;
    mutable std::mutex mutex_;
    std::map<std::string, Meta> meta_; // by URL
    Stats stats_;
};

// Seconds a response may be used without asking again; -1 for "no-store" (not cached).
std::int64_t cache_lifetime(const std::string &cache_control, const ImageFetchOptions &options);
// The pause after `failures` failed attempts (1, 2, 3, 4+): 30 s, 2 min, 10 min, 1 h.
std::int64_t retry_delay(int failures);

} // namespace akeno::net
