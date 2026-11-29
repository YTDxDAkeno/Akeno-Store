// Akeno Gaming Hub - runtime switches and the play-mode crash/boot guard.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/guard.hpp"

#include "core/fs.hpp"
#include "core/json.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <thread>

namespace akeno::guard
{
namespace
{

std::mutex state_mutex; // runtimes.json: one reader/writer at a time within this process

struct Heartbeat
{
    std::mutex mutex;
    std::condition_variable wake;
    std::thread thread;
    bool stop = false;
    Session session;
} heartbeat;

bool valid_runtime_id(const std::string &id)
{
    if (id.empty() || id.size() > 32)
        return false;
    for (char c : id)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
            return false;
    return true;
}

void write_session(const Session &session)
{
    fs::make_dirs(fs::parent(marker_path()));
    fs::write_atomic(marker_path(), session_json(session));
}

void stop_heartbeat()
{
    {
        std::lock_guard lock(heartbeat.mutex);
        heartbeat.stop = true;
    }
    heartbeat.wake.notify_all();
    if (heartbeat.thread.joinable())
        heartbeat.thread.join();
}

// Marks the end of a session of `runtime` that Akeno saw finish.
void record_clean(const std::string &runtime)
{
    std::lock_guard lock(state_mutex);
    State state = load();
    if (valid_runtime_id(runtime))
    {
        RuntimeSwitch &s = state.runtimes[runtime];
        s.failed_starts = 0;
        s.last_clean = platform::unix_time();
    }
    save(state);
}

} // namespace

std::string state_path() { return fs::join(platform::data_dir(), "runtimes.json"); }
std::string marker_path() { return fs::join(platform::data_dir(), "launch/play-session.json"); }
std::string switch_path() { return fs::join(platform::data_dir(), "launch/switch.txt"); }

std::string state_json(const State &state)
{
    std::string out = "{\n  \"schema\": 1,\n  \"version\": " + json::quote(AKENO_VERSION) + ",\n  \"notice\": " +
                      json::quote(state.notice) + ",\n  \"runtimes\": {";
    bool first = true;
    for (const auto &[id, s] : state.runtimes)
    {
        out += std::string(first ? "\n" : ",\n") + "    " + json::quote(id) + ": {\"enabled\": " +
               (s.user_enabled ? "true" : "false") + ", \"auto_disabled\": " + (s.auto_disabled ? "true" : "false") +
               ", \"failed_starts\": " + std::to_string(s.failed_starts) +
               ", \"unclean_total\": " + std::to_string(s.unclean_total) + ", \"reason\": " + json::quote(s.reason) +
               ", \"last_game\": " + json::quote(s.last_game) + ", \"last_failure\": " + std::to_string(s.last_failure) +
               ", \"last_clean\": " + std::to_string(s.last_clean) + "}";
        first = false;
    }
    out += first ? "}\n}\n" : "\n  }\n}\n";
    return out;
}

bool parse_state(const std::string &text, State &out)
{
    const json::Document doc = json::Document::parse(text, 256 * 1024);
    const json::Value root = doc.root();
    if (!root.is_object() || root["schema"].integer() != 1)
        return false;
    State state;
    state.notice = sanitize_text(root.str("notice"), 400);
    state.version = sanitize_text(root.str("version"), 20);
    root["runtimes"].each_member([&](std::string_view key, json::Value v) {
        const std::string id(key);
        if (!valid_runtime_id(id) || !v.is_object() || state.runtimes.size() >= 64)
            return;
        RuntimeSwitch s;
        s.user_enabled = v["enabled"].boolean(true);
        s.auto_disabled = v["auto_disabled"].boolean(false);
        s.failed_starts = static_cast<int>(std::clamp<std::int64_t>(v["failed_starts"].integer(), 0, 1000));
        s.unclean_total = static_cast<int>(std::clamp<std::int64_t>(v["unclean_total"].integer(), 0, 1000000));
        s.reason = sanitize_text(v.str("reason"), 300);
        s.last_game = sanitize_text(v.str("last_game"), 64);
        s.last_failure = v["last_failure"].integer();
        s.last_clean = v["last_clean"].integer();
        state.runtimes[id] = s;
    });
    out = std::move(state);
    return true;
}

std::string session_json(const Session &s)
{
    return "{\"schema\": 1, \"runtime\": " + json::quote(s.runtime) + ", \"game\": " + json::quote(s.game) +
           ", \"started\": " + std::to_string(s.started) + ", \"alive\": " + std::to_string(s.alive) + "}\n";
}

bool parse_session(const std::string &text, Session &out)
{
    const json::Document doc = json::Document::parse(text, 16 * 1024);
    const json::Value root = doc.root();
    if (!root.is_object() || root["schema"].integer() != 1)
        return false;
    Session s;
    s.runtime = root.str("runtime");
    s.game = sanitize_text(root.str("game"), 64);
    s.started = root["started"].integer();
    s.alive = root["alive"].integer();
    if (!valid_runtime_id(s.runtime) || s.started <= 0)
        return false;
    if (s.alive < s.started)
        s.alive = s.started;
    out = std::move(s);
    return true;
}

State load()
{
    State state;
    if (const auto text = fs::read_file(state_path(), 256 * 1024))
        if (!parse_state(*text, state))
            platform::log("[guard] %s is unreadable; all runtimes on", state_path().c_str());
    return state;
}

bool save(const State &state) { return fs::write_atomic(state_path(), state_json(state)); }

Finding evaluate(State &state, const Session &session, std::int64_t switch_time)
{
    Finding f;
    f.unclean = true;
    f.session = session;
    // The launch payload writes switch.txt right before it closes Akeno for a tile start.
    if (switch_time > 0 && switch_time + 5 >= session.started)
    {
        f.switched = true;
        return f;
    }
    RuntimeSwitch &s = state.runtimes[session.runtime];
    ++s.unclean_total;
    s.last_game = session.game;
    s.last_failure = session.alive;
    f.failed_start = session.alive - session.started <= kStartWindowSeconds;
    if (!f.failed_start)
    {
        // A longer session closed from the home screen (or a crash later on): recorded only.
        s.failed_starts = 0;
        return f;
    }
    ++s.failed_starts;
    if (s.failed_starts >= kDisableAfter && !s.auto_disabled)
    {
        s.auto_disabled = true;
        f.disabled_now = true;
        s.reason = std::to_string(s.failed_starts) + "-mal hintereinander beim Start abgestürzt oder hängen geblieben (" +
                   session.game + ")";
        f.text = "Die Runtime „" + session.runtime + "“ wurde ausgeschaltet: " + s.reason +
                 ". Unter Runtimes kannst du sie wieder einschalten.";
    }
    else if (!s.auto_disabled)
        f.text = "Das letzte Spiel (" + session.game + ", Runtime „" + session.runtime +
                 "“) wurde beim Start unerwartet beendet. Passiert es noch einmal, schaltet Akeno die Runtime aus.";
    return f;
}

// --- safe start (stability agent) ---
bool safe_start_due(const State &state, const std::string &runtime, const std::string &game)
{
    const auto it = state.runtimes.find(runtime);
    return it != state.runtimes.end() && it->second.failed_starts > 0 && !game.empty() &&
           it->second.last_game == game;
}
// --- end safe start ---

bool runtime_enabled(const std::string &id)
{
    std::lock_guard lock(state_mutex);
    const State state = load();
    const auto it = state.runtimes.find(id);
    return it == state.runtimes.end() || (it->second.user_enabled && !it->second.auto_disabled);
}

bool set_runtime_enabled(const std::string &id, bool enabled)
{
    if (!valid_runtime_id(id))
        return false;
    std::lock_guard lock(state_mutex);
    State state = load();
    RuntimeSwitch &s = state.runtimes[id];
    s.user_enabled = enabled;
    if (enabled)
    {
        s.auto_disabled = false;
        s.failed_starts = 0;
        s.reason.clear();
    }
    return save(state);
}

void mark_play_start(const std::string &runtime, const std::string &game)
{
    stop_heartbeat();
    Session session;
    session.runtime = valid_runtime_id(runtime) ? runtime : "unbekannt";
    session.game = game;
    session.started = session.alive = platform::unix_time();
    write_session(session);
    // switch.txt from an earlier tile start must not excuse this session.
    fs::remove_tree(switch_path());
    std::lock_guard lock(heartbeat.mutex);
    heartbeat.stop = false;
    heartbeat.session = session;
    heartbeat.thread = std::thread([] {
        std::unique_lock lock(heartbeat.mutex);
        while (!heartbeat.wake.wait_for(lock, std::chrono::seconds(kHeartbeatSeconds), [] { return heartbeat.stop; }))
        {
            heartbeat.session.alive = platform::unix_time();
            write_session(heartbeat.session);
        }
    });
}

void mark_clean_exit()
{
    stop_heartbeat();
    std::string runtime;
    if (const auto text = fs::read_file(marker_path(), 16 * 1024))
    {
        Session session;
        if (parse_session(*text, session))
            runtime = session.runtime;
    }
    fs::remove_tree(marker_path());
    if (!runtime.empty())
        record_clean(runtime);
}

void note_return(const std::string &game)
{
    const auto text = fs::read_file(marker_path(), 16 * 1024);
    Session session;
    if (text && parse_session(*text, session) && session.game == game)
        mark_clean_exit();
}

// After an update a runtime Akeno switched off after crashes gets a new chance: the update may
// have fixed the cause (01.006.000: games ran under the boot splash). The user's own switch stays.
void reenable_after_update()
{
    std::lock_guard lock(state_mutex);
    if (!fs::exists(state_path()))
        return;
    State state = load();
    if (state.version == AKENO_VERSION)
        return;
    std::string names;
    for (auto &[id, s] : state.runtimes)
        if (s.auto_disabled)
        {
            s.auto_disabled = false;
            s.failed_starts = 0;
            s.reason.clear();
            names += (names.empty() ? "" : ", ") + id;
        }
    if (!names.empty())
    {
        state.notice = std::string("Nach dem Update auf ") + AKENO_VERSION + " ist wieder eingeschaltet, was Akeno nach "
                       "Abstürzen abgeschaltet hatte: " + names + ".";
        platform::log("[guard] update to %s: switched back on: %s", AKENO_VERSION, names.c_str());
    }
    save(state); // records the version either way
}

Finding recover()
{
    reenable_after_update();
    Finding f;
    const auto text = fs::read_file(marker_path(), 16 * 1024);
    if (!text)
        return f;
    Session session;
    const bool readable = parse_session(*text, session);
    fs::remove_tree(marker_path());
    if (!readable)
        return f;
    std::int64_t switch_time = 0;
    if (const auto sw = fs::read_file(switch_path(), 1024))
    {
        const auto lines = split(*sw, '\n');
        if (lines.size() >= 2)
            switch_time = std::strtoll(lines[1].c_str(), nullptr, 10);
    }
    fs::remove_tree(switch_path());
    std::lock_guard lock(state_mutex);
    State state = load();
    f = evaluate(state, session, switch_time);
    if (!f.text.empty())
        state.notice = f.text;
    save(state);
    platform::log("[guard] last session %s/%s ended unclean (%s%s)", session.runtime.c_str(), session.game.c_str(),
                  f.switched ? "tile switch" : (f.failed_start ? "failed start" : "after the start window"),
                  f.disabled_now ? ", runtime switched off" : "");
    return f;
}

std::string take_notice()
{
    std::lock_guard lock(state_mutex);
    State state = load();
    if (state.notice.empty())
        return {};
    std::string notice = state.notice;
    state.notice.clear();
    save(state);
    return notice;
}

std::vector<std::string> diagnose_lines(const std::vector<std::pair<std::string, std::string>> &id_names)
{
    std::lock_guard lock(state_mutex);
    const State state = load();
    std::vector<std::string> lines;
    for (const auto &[id, name] : id_names)
    {
        const auto it = state.runtimes.find(id);
        const RuntimeSwitch s = it == state.runtimes.end() ? RuntimeSwitch{} : it->second;
        std::string line = name + ": ";
        if (s.auto_disabled)
            line += "automatisch aus (" + s.reason + ")";
        else if (!s.user_enabled)
            line += "ausgeschaltet";
        else
            line += "an";
        line += ", Fehlstarts in Folge " + std::to_string(s.failed_starts) + "/" + std::to_string(kDisableAfter) +
                ", unsauber beendet " + std::to_string(s.unclean_total);
        lines.push_back(line);
    }
    if (fs::exists(marker_path()))
        lines.push_back("Spielsitzung läuft (Marker " + marker_path() + ")");
    return lines;
}

} // namespace akeno::guard
