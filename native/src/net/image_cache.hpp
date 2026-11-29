// Akeno Gaming Hub - bounded disk cache for downloaded pictures (covers, screenshots).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Files live in <dir>/<hash>.img; the cache keeps their total size under a byte limit and
// drops the least recently used first. Failed downloads are remembered for a while (a
// placeholder is drawn meanwhile) so a broken address is not asked for again every frame.
// Thread-safe. The texture cache (ui/images.cpp) can use it for its disk layer.
#pragma once

#include <cstdint>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace akeno::net
{

class ImageDiskCache
{
  public:
    struct Options
    {
        std::uint64_t max_bytes = 256ull * 1024 * 1024; // 256 MiB of pictures
        std::uint64_t max_file = 8ull * 1024 * 1024;    // a single picture larger than this is not kept
        std::uint64_t retry_ms = 10 * 60 * 1000;        // a failed address is tried again after this
        int max_attempts = 3;                           // ... at most this often per run
    };
    ImageDiskCache(std::string dir, Options options);
    explicit ImageDiskCache(std::string dir) : ImageDiskCache(std::move(dir), Options()) {}

    // The cached file for `url` (marked as used), or nullopt.
    std::optional<std::string> path(const std::string &url);
    // Stores a downloaded picture and evicts old ones beyond the limit. False when not kept.
    bool put(const std::string &url, std::string_view bytes);
    // A download failed / whether to skip `url` for now (draw the placeholder instead).
    void failed(const std::string &url, std::uint64_t now_ms);
    bool skip(const std::string &url, std::uint64_t now_ms) const;
    std::uint64_t bytes() const;
    std::size_t files() const;
    void clear();

  private:
    struct Item
    {
        std::string file;
        std::uint64_t size = 0;
    };
    std::string file_for(const std::string &url) const;
    void trim(); // with mutex_ held

    std::string dir_;
    Options options_;
    mutable std::mutex mutex_;
    std::list<Item> lru_; // front: most recently used
    std::map<std::string, std::list<Item>::iterator> index_;
    std::uint64_t bytes_ = 0;
    struct Failure
    {
        std::uint64_t at = 0;
        int attempts = 0;
    };
    std::map<std::string, Failure> failures_;
};

} // namespace akeno::net
