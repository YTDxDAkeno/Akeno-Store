// Akeno Gaming Hub - own ROMs/disc images for native ports and recompilations.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The user copies their own dump into an import folder. Akeno reads its header
// (runtime/runtimes.cpp: platform, game code, disc ID or serial), and for cartridge ROMs its
// SHA-1, and compares that with the import profile the port publishes in its store listing
// (RecompStore "setup": accepted endings, SHA-1 of the supported originals, target folder and
// file name, .n64/.v64 → .z64). When the port is installed (or once its install finished), Akeno
// copies the dump where the port expects it. Akeno never downloads or ships game files; it only
// moves the user's own file, and only into the port's title folder or its declared /data folder.
#pragma once

#include "runtime/runtimes.hpp"
#include "stores/game.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace akeno::recomp
{

class Sha1
{
  public:
    Sha1();
    void update(const void *data, std::size_t size);
    void update(std::string_view data) { update(data.data(), data.size()); }
    std::string hex();

  private:
    void block(const unsigned char *p);
    std::uint32_t h_[5];
    unsigned char buffer_[64];
    std::size_t used_ = 0;
    std::uint64_t length_ = 0;
};
std::string sha1_hex(std::string_view data);

// N64 byte orders by the first word: z64 (big-endian), v64 (byte-swapped), n64 (little-endian).
enum class N64Order
{
    None,
    Z64,
    V64,
    N64
};
N64Order n64_order(std::string_view head);
// Converts a whole N64 ROM to .z64 order in place. False when it is not an N64 ROM.
bool n64_to_z64(std::string &rom);

// SHA-1 of a dump as the port's profile states it (N64: of the .z64 form). Only cartridge-sized
// files (≤ 128 MiB) are hashed; disc images are identified by their header instead.
std::optional<std::string> dump_sha1(const std::string &path);

struct Match
{
    std::size_t game = 0;   // index into the games passed in
    int slot = -1;          // the profile slot the dump fills (-1: the port has no profile)
    int score = 0;
    bool hash_verified = false; // SHA-1 equals one the port publishes
    std::string reason;         // German, for the menu
};
// Ports for this dump, best first: a published SHA-1 match, the disc ID/serial named in the
// listing, or (weaker) platform + title words through match_ports().
std::vector<Match> find_ports(const Detection &dump, const std::string &path, const std::vector<Game> &games);

// Whether `path` fits `slot` (ending, and SHA-1 when the slot publishes some). `why` says why not.
bool slot_accepts(const Game::SetupSlot &slot, const std::string &path, const std::string &sha1, std::string &why);
// Where the file for `slot` goes once the port is installed in `title_folder`.
std::string slot_destination(const Game &port, const Game::SetupSlot &slot, const std::string &title_folder,
                             const std::string &source_path);
// Copies the dump there (converted to .z64 when the slot asks for it). Never overwrites a file that
// is not the same dump.
bool place_dump(const Game &port, int slot, const std::string &title_folder, const std::string &source_path,
                std::string &destination, std::string &error);

// Imports waiting for a port install (<data>/rom-imports.json): title ID → slot + dump path.
struct Pending
{
    std::string title_id, game_id, slot, path;
};
bool add_pending(const Pending &pending);
std::vector<Pending> take_pending(const std::string &title_id);

} // namespace akeno::recomp
