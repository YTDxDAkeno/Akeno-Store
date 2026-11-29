// Akeno Gaming Hub - runtime switches and the play-mode crash/boot guard.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every integrated runtime has a build flag (AKENO_WITH_<X>) and, on top of it, a switch in
// <data>/runtimes.json that the user flips under Runtimes and that Akeno flips itself when a
// runtime keeps failing: before play mode starts a game, mark_play_start() writes a session
// marker (<data>/launch/play-session.json) and keeps its "alive" time fresh from a small
// thread; a clean return removes it. A marker that is still there at the next start means the
// last session ended without Akeno (a crash, a hang the user closed, the PS button's Close).
// Ends within the first minute of a session count as a failed start; after two failed starts
// in a row the runtime is switched off and the hub says so. Longer sessions that end this way
// are only recorded: closing a game from the home screen is a normal way to stop playing.
// A tile start while a game runs (the launch payload closes Akeno, launch/switch.txt) never
// counts. Nothing here starts or initialises a runtime; the hub only reads the switches.
//
// API for the other runtime agents:
//   guard::runtime_enabled(id)          user switch on and not switched off after crashes
//   guard::mark_play_start(id, game)     right before a runtime takes over (play::run does it)
//   guard::mark_clean_exit()             the runtime returned; also call it before a runtime
//                                        ends the process itself (exit/LoadExec)
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace akeno::guard
{

constexpr int kStartWindowSeconds = 60;   // an unclean end this early is a failed start
constexpr int kDisableAfter = 2;          // failed starts in a row before the switch goes off
constexpr int kHeartbeatSeconds = 5;

struct RuntimeSwitch
{
    bool user_enabled = true;   // the user's choice (Runtimes tab)
    bool auto_disabled = false; // switched off by the guard
    int failed_starts = 0;      // in a row; a clean session resets it
    int unclean_total = 0;      // every unclean end, for Diagnose
    std::string reason;         // why it was switched off
    std::string last_game;
    std::int64_t last_failure = 0;
    std::int64_t last_clean = 0;
};

struct State
{
    std::map<std::string, RuntimeSwitch> runtimes;
    std::string notice; // shown once by the hub, then cleared
    std::string version; // the Akeno version that last wrote the file
};

struct Session
{
    std::string runtime, game;
    std::int64_t started = 0, alive = 0;
};

// What the start-up check found.
struct Finding
{
    bool unclean = false;       // a session marker was left behind
    bool switched = false;      // ... by a controlled switch (payload closed Akeno for a tile)
    bool failed_start = false;  // ... within the start window
    bool disabled_now = false;  // the runtime was switched off because of it
    Session session;
    std::string text;           // German, for the hub (empty when nothing to say)
};

// Files (absolute, below platform::data_dir()).
std::string state_path();   // runtimes.json
std::string marker_path();  // launch/play-session.json
std::string switch_path();  // launch/switch.txt (written by the launch payload)

std::string state_json(const State &state);
bool parse_state(const std::string &text, State &out);
std::string session_json(const Session &session);
bool parse_session(const std::string &text, Session &out);
State load();
bool save(const State &state);

// Pure decision used by recover(): applies the leftover `session` to `state`.
// `switch_time` is the payload's switch.txt time (0 when none).
Finding evaluate(State &state, const Session &session, std::int64_t switch_time);

// The user's switch on and not switched off by the guard. Unknown runtimes are enabled.
// (Build flags are separate: play::runtime_built().)
bool runtime_enabled(const std::string &id);
// The user's switch. Turning a runtime on also clears an automatic switch-off and its count.
bool set_runtime_enabled(const std::string &id, bool enabled);

// Play mode: right before the runtime takes over / after it returned.
void mark_play_start(const std::string &runtime, const std::string &game);
void mark_clean_exit();
// The hub was restarted with --return=<id> by play mode: that session ended in a controlled way
// (runtimes that end the process themselves, such as Windows, restart into the hub this way).
void note_return(const std::string &game);

// --- safe start (stability agent) ---
// The last session of `runtime` ended unexpectedly within the start window while it ran `game`
// (a crash at start-up): its next start of that game should leave out optional parts (EasyRPG:
// audio), so the following console log shows whether they caused it.
bool safe_start_due(const State &state, const std::string &runtime, const std::string &game);
// --- end safe start ---

// At every process start, before play mode or the hub: looks for a leftover marker.
Finding recover();
// The hub's one-time notice ("Runtime X wurde ausgeschaltet ..."), cleared once taken.
std::string take_notice();

// Per-runtime lines for Diagnose ("RPG Maker 2000/2003: an, 0 Fehlstarts").
std::vector<std::string> diagnose_lines(const std::vector<std::pair<std::string, std::string>> &id_names);

} // namespace akeno::guard
