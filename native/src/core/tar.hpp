// Akeno Gaming Hub - validated .tar / .tar.gz (.tgz) inspection and extraction.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Akeno's own reader (POSIX ustar, pax path records, GNU long names); gzip is inflated with
// miniz (MIT), which Akeno already ships. The same entry-name policy as ZIP applies: links,
// devices and paths that leave the destination are refused. .tar.xz, .7z and .rar are not
// read (no decoder in the build; see docs/stores/itch.md).
#pragma once

#include "core/zip.hpp"

#include <string>

namespace akeno::tar
{

enum class Format
{
    None,
    Tar,
    TarGz,
};
// By file name: "x.tar", "x.tar.gz", "x.tgz" (case does not matter).
Format format_of(const std::string &filename);
// By content: the gzip magic, or a ustar header.
Format sniff(const std::string &path);

// Inflates a .tar.gz into `tar_path` (written fresh). Limits bound the inflated size.
bool gunzip(const std::string &gz_path, const std::string &tar_path, std::string &error,
            const zip::Limits &limits = {});

// The contents of a plain .tar, checked like zip::inspect (one top folder becomes `prefix`).
std::optional<zip::Contents> inspect(const std::string &tar_path, std::string &error, const zip::Limits &limits = {});
// Extracts the entries under `prefix` into `destination`.
bool extract(const std::string &tar_path, const std::string &prefix, const std::string &destination,
             const zip::Progress &progress, std::string &error, const zip::Limits &limits = {});

} // namespace akeno::tar
