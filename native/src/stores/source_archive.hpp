// Akeno Gaming Hub - GitHub source archives pinned to one commit (Akeno catalog route "github_archive").
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Some games are published as the contents of their own Git repository (Pokémon Infinite Fusion:
// the game folder is the repository, its releases carry no assets). GitHub serves a ZIP of any
// commit from codeload.github.com, but states neither a size nor a hash for it, so the catalog
// cannot pin a SHA-256. What it can pin is the commit: the URL names the commit (immutable content),
// and `git archive`, which GitHub uses, writes the commit ID as the ZIP's archive comment. After the
// download Akeno compares that comment with the commit in the catalog and refuses any other file.
// Such downloads are only accepted for runtimes that interpret game data (never for native code:
// the installer still demands a SHA-256 for Linux programs).
#pragma once

#include <optional>
#include <string>

namespace akeno::source_archive
{

// 40 lowercase or uppercase hex digits (a full Git SHA-1 commit ID).
bool is_commit_id(const std::string &text);

// https://codeload.github.com/<owner>/<repo>/zip/<commit>; empty for an invalid repository or commit.
std::string github_zip_url(const std::string &repository, const std::string &commit);

// The archive comment of a ZIP file (end-of-central-directory record), or nullopt when the file is no ZIP.
std::optional<std::string> zip_comment(const std::string &path);

// True when the ZIP at `path` names `commit` as its archive comment (what git archive writes).
bool matches_commit(const std::string &path, const std::string &commit, std::string &error);

} // namespace akeno::source_archive
