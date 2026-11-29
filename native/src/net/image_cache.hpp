// Akeno Gaming Hub - bounded disk cache for store artwork (covers, icons, logos, backgrounds).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared by the UI's texture loader (ui/images.cpp) and any store that wants a picture on disk
// (itch.io, home-screen tile icons). Only HTTPS addresses that a store's own record names are
// fetched; Akeno never searches the web for artwork. The cache:
//   * keeps at most `max_bytes` on disk and evicts the least recently used pictures first,
//   * honours Cache-Control max-age / no-store (clamped) and revalidates expired pictures with
//     If-None-Match (ETag) instead of downloading them again,
//   * keeps serving an expired picture when revalidation fails (offline),
//   * backs off after failures (30 s, 2 min, 10 min, 1 h) instead of asking on every frame,
//   * forgets a picture that cannot be decoded (mark_undecodable) and reports it, so the UI
//     draws its neutral labelled placeholder rather than broken art.
// Thread safe; fetch() blocks (call it from a worker thread).
#pragma once

#include "net/http.hpp"

#include <cstdint>
#include <map>
#include <mutex>
#include <string>

namespace akeno::net
{

struct ImageCacheOptions
{
    std::uint64_t max_bytes = 192ull * 1024 * 1024; // whole cache on disk
    std::uint64_t max_file = 16ull * 1024 * 1024;   // one picture
    std::int64_t default_ttl = 7 * 86400;           // when the server says nothing
    std::int64_t min_ttl = 3600, max_ttl = 30 * 86400;
};

struct ImageFile
{
    enum class State
    {
        Ready,   // `path` holds the picture
        Failed,  // nothing usable; `reason` says why, `retry_at` when it is asked again
    };
    State state = State::Failed;
    std::string path;
    std::string reason;
    std::int64_t retry_at = 0; // unix time
    bool stale = false;        // expired and revalidation failed: the old picture is served
    bool undecodable = false;  // the store's file is not a picture Akeno can read
    bool ok() const { return state == State::Ready; }
};

class ImageCache
{
  public:
    ImageCache(Client &http, std::string dir, ImageCacheOptions options = {});

    // The picture for an HTTPS `url` on disk: cached, revalidated after expiry, or downloaded.
    ImageFile fetch(const std::string &url, Cancel *cancel = nullptr);
    // The cached file for `url` without any network access ("" when there is none).
    std::string cached_path(const std::string &url) const;
    // The caller could not decode the file: drop it and back off (the UI shows its placeholder).
    void mark_undecodable(const std::string &url, const std::string &reason);
    bool undecodable(const std::string &url) const;
    // Evicts least recently used pictures until the cache is below its limit.
    void trim();

    struct Stats
    {
        std::uint64_t bytes = 0;
        std::size_t files = 0, hits = 0, downloads = 0, revalidated = 0, failures = 0, evicted = 0;
    };
    Stats stats() const;
    const std::string &dir() const { return dir_; }

  private:
    struct Entry
    {
        std::string url, etag;
        std::int64_t expires = 0, used = 0, retry_at = 0;
        std::uint64_t size = 0;
        int failures = 0;
        bool undecodable = false;
        bool on_disk = false;
    };
    std::string key(const std::string &url) const;
    std::string data_path(const std::string &key) const;
    std::string meta_path(const std::string &key) const;
    void write_meta(const std::string &key, const Entry &entry) const;
    void fail(Entry &entry, ImageFile &out, const std::string &reason, std::int64_t now);
    void trim_locked();

    Client &http_;
    std::string dir_;
    ImageCacheOptions options_;
    mutable std::mutex mutex_;
    std::map<std::string, Entry> entries_; // by key
    Stats stats_;
};

// Seconds a response may be used without asking again; -1 for "no-store" (not cached).
std::int64_t cache_lifetime(const std::string &cache_control, const ImageCacheOptions &options);
// The pause after `failures` failed attempts (1, 2, 3, 4+): 30 s, 2 min, 10 min, 1 h.
std::int64_t retry_delay(int failures);

} // namespace akeno::net
