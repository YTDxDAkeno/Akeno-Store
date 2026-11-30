// Akeno Gaming Hub - GitHub source archives pinned to one commit (see source_archive.hpp).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "stores/source_archive.hpp"

#include "core/util.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <vector>

namespace akeno::source_archive
{

bool is_commit_id(const std::string &text)
{
    return text.size() == 40 &&
           std::all_of(text.begin(), text.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
}

static bool repository_ok(const std::string &repository)
{
    const auto slash = repository.find('/');
    if (repository.empty() || repository.size() > 140 || slash == std::string::npos || slash == 0 ||
        slash + 1 >= repository.size() || repository.find('/', slash + 1) != std::string::npos)
        return false;
    for (char c : repository)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.' || c == '/'))
            return false;
    const std::string owner = repository.substr(0, slash), name = repository.substr(slash + 1);
    return owner != "." && owner != ".." && name != "." && name != "..";
}

std::string github_zip_url(const std::string &repository, const std::string &commit)
{
    if (!repository_ok(repository) || !is_commit_id(commit))
        return {};
    return "https://codeload.github.com/" + repository + "/zip/" + lower(commit);
}

std::optional<std::string> zip_comment(const std::string &path)
{
    std::FILE *file = std::fopen(path.c_str(), "rb");
    if (!file)
        return std::nullopt;
    // The end-of-central-directory record (22 bytes) sits within the last 22 + 65535 bytes.
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    if (size < 22)
    {
        std::fclose(file);
        return std::nullopt;
    }
    const long window = std::min<long>(size, 22 + 65535);
    std::vector<unsigned char> tail(static_cast<std::size_t>(window));
    std::fseek(file, size - window, SEEK_SET);
    const bool read = std::fread(tail.data(), 1, tail.size(), file) == tail.size();
    std::fclose(file);
    if (!read)
        return std::nullopt;
    for (long at = window - 22; at >= 0; --at)
    {
        const unsigned char *p = tail.data() + at;
        if (p[0] != 0x50 || p[1] != 0x4b || p[2] != 0x05 || p[3] != 0x06)
            continue;
        const std::size_t length = static_cast<std::size_t>(p[20]) | static_cast<std::size_t>(p[21]) << 8;
        // A real record ends exactly at the end of the file with its comment.
        if (static_cast<long>(at + 22 + length) != window)
            continue;
        return std::string(reinterpret_cast<const char *>(p + 22), length);
    }
    return std::nullopt;
}

bool matches_commit(const std::string &path, const std::string &commit, std::string &error)
{
    if (!is_commit_id(commit))
    {
        error = "Der Katalog nennt keinen gültigen Commit";
        return false;
    }
    const auto comment = zip_comment(path);
    if (!comment)
    {
        error = "Der Download ist kein ZIP-Archiv";
        return false;
    }
    if (lower(trim(*comment)) != lower(commit))
    {
        error = "Das Archiv stammt nicht vom Commit " + lower(commit).substr(0, 12) +
                " aus dem Katalog. Nichts wurde installiert.";
        return false;
    }
    return true;
}

} // namespace akeno::source_archive
