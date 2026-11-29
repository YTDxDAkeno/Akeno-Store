// Akeno Gaming Hub - bounded disk cache for pictures (see image_cache.hpp).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "net/image_cache.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"

#include <algorithm>
#include <sys/stat.h>
#include <vector>

namespace akeno::net
{

ImageDiskCache::ImageDiskCache(std::string dir, Options options) : dir_(std::move(dir)), options_(options)
{
    fs::make_dirs(dir_);
    // Existing files, oldest use (mtime) last.
    struct Found
    {
        std::string file;
        std::uint64_t size;
        std::int64_t mtime;
    };
    std::vector<Found> found;
    for (const fs::Entry &e : fs::list(dir_))
    {
        if (e.directory || !ends_with(e.name, ".img"))
            continue;
        struct stat st{};
        const std::string file = fs::join(dir_, e.name);
        if (::stat(file.c_str(), &st) == 0)
            found.push_back({e.name, static_cast<std::uint64_t>(st.st_size), static_cast<std::int64_t>(st.st_mtime)});
    }
    std::sort(found.begin(), found.end(), [](const Found &a, const Found &b) { return a.mtime > b.mtime; });
    for (const Found &f : found)
    {
        lru_.push_back({f.file, f.size});
        index_[f.file] = std::prev(lru_.end());
        bytes_ += f.size;
    }
    std::lock_guard lock(mutex_);
    trim();
}

std::string ImageDiskCache::file_for(const std::string &url) const { return hex64(fnv1a(url)) + ".img"; }

std::optional<std::string> ImageDiskCache::path(const std::string &url)
{
    std::lock_guard lock(mutex_);
    const auto it = index_.find(file_for(url));
    if (it == index_.end())
        return std::nullopt;
    lru_.splice(lru_.begin(), lru_, it->second);
    const std::string file = fs::join(dir_, it->first);
    return file;
}

bool ImageDiskCache::put(const std::string &url, std::string_view bytes)
{
    if (bytes.empty() || bytes.size() > options_.max_file || bytes.size() > options_.max_bytes)
        return false;
    const std::string name = file_for(url);
    if (!fs::write_atomic(fs::join(dir_, name), bytes))
        return false;
    std::lock_guard lock(mutex_);
    failures_.erase(url);
    if (const auto it = index_.find(name); it != index_.end())
    {
        bytes_ -= it->second->size;
        lru_.erase(it->second);
        index_.erase(it);
    }
    lru_.push_front({name, bytes.size()});
    index_[name] = lru_.begin();
    bytes_ += bytes.size();
    trim();
    return true;
}

void ImageDiskCache::trim()
{
    while (bytes_ > options_.max_bytes && !lru_.empty())
    {
        const Item &last = lru_.back();
        fs::remove_tree(fs::join(dir_, last.file));
        bytes_ -= last.size;
        index_.erase(last.file);
        lru_.pop_back();
    }
}

void ImageDiskCache::failed(const std::string &url, std::uint64_t now_ms)
{
    std::lock_guard lock(mutex_);
    Failure &f = failures_[url];
    f.at = now_ms;
    ++f.attempts;
    if (failures_.size() > 4096)
        failures_.erase(failures_.begin());
}

bool ImageDiskCache::skip(const std::string &url, std::uint64_t now_ms) const
{
    std::lock_guard lock(mutex_);
    const auto it = failures_.find(url);
    if (it == failures_.end())
        return false;
    return it->second.attempts >= options_.max_attempts || now_ms - it->second.at < options_.retry_ms;
}

std::uint64_t ImageDiskCache::bytes() const
{
    std::lock_guard lock(mutex_);
    return bytes_;
}

std::size_t ImageDiskCache::files() const
{
    std::lock_guard lock(mutex_);
    return lru_.size();
}

void ImageDiskCache::clear()
{
    std::lock_guard lock(mutex_);
    for (const Item &item : lru_)
        fs::remove_tree(fs::join(dir_, item.file));
    lru_.clear();
    index_.clear();
    bytes_ = 0;
    failures_.clear();
}

} // namespace akeno::net
