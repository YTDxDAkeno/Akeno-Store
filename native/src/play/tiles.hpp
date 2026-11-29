// Akeno Gaming Hub - home-screen tiles for library games, and taking tiles off the home screen.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A library game's tile is a small title folder PPSA90500-PPSA90599 (runtime/launch.hpp)
// whose forward.txt starts Akeno with --play=<id>. Akeno can make one automatically after
// every successful library install (<data>/tiles.json, Settings), finds a game's tiles again,
// and removes them with the game.
//
// Removing a folder does not take its tile off the home screen until ShadowMountPlus scans
// again. ProsperoStore asks the console's app-install service (sceAppInstUtilAppUnInstall,
// libSceAppInstUtil, used the same way by the public PS5 payload SDK's install_app sample)
// from a loader payload, because a title may not load that library on newer firmware. Akeno
// does the same with its own payload (ps5/payload/unregister.c, akeno-unregister.elf), and
// only for titles whose folder Akeno has already removed, never for PPSA90410 itself.
#pragma once

#include <string>
#include <vector>

namespace akeno::tiles
{

// Settings → "Hauptmenü-Kachel nach jeder Installation".
bool auto_tile();
bool set_auto_tile(bool on);

// The library id a tile folder starts (--play=<id> in forward.txt), or "".
std::string tile_game(const std::string &tile_folder);
// Tile folders below `roots` (one level) that start library game `id`.
std::vector<std::string> tiles_for_game(const std::vector<std::string> &roots, const std::string &id);

// The request file the unregister payload reads: "AKENO-UNREGISTER 1\n<title>\n...".
std::string unregister_request(const std::vector<std::string> &title_ids);
// Which titles may be taken off the home screen: a valid title ID other than Akeno's own, whose
// folder is gone from every root.
bool unregister_allowed(const std::string &title_id, const std::vector<std::string> &roots);
// Writes <data>/launch/unregister.txt and sends akeno-unregister.elf to the loader (PS5 only).
// The payload logs to <data>/launch/unregister.log.
bool request_unregister(const std::vector<std::string> &title_ids, const std::vector<std::string> &roots,
                        std::string &error);

// Removes the tiles of library game `id` (folders and receipts) and asks the console to take
// them off the home screen. Returns how many tiles were removed.
int remove_tiles_for_game(const std::vector<std::string> &roots, const std::string &receipts_dir,
                          const std::string &id);

} // namespace akeno::tiles
