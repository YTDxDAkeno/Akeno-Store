// Akeno Gaming Hub - connecting an itch.io account without typing an API key on the console.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Two authorized ways, both from itch.io's OAuth documentation (docs/stores/itch.md):
//  1. QR-code login (OAuth 2.0 device authorization grant with PKCE): itch.io shows the
//     approval page on the phone, the console polls. Only for OAuth clients itch.io approved.
//  2. A pairing page on the local network: while the connect screen is open, Akeno serves a
//     small page at http://<console-ip>:<port>/ (QR code on screen, one-time PIN). There the
//     player pastes an API key, or - with a registered OAuth client - signs in on itch.io and
//     pastes the one-time code itch.io shows (authorization code with PKCE, out-of-band
//     redirect); only the console holds the code_verifier.
// Every key is checked with GET https://api.itch.io/profile before it is saved.
#pragma once

#include "net/http.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace akeno::itch
{

// The OAuth application Akeno uses. itch.io issues client ids to registered applications;
// Akeno ships none. The project owner (or a player) puts one into
// <data dir>/itch-oauth.json: {"client_id":"...","device_grant":true}, or builds with
// -DAKENO_ITCH_CLIENT_ID="...". device_grant only once itch.io approved the client for
// QR-code login (redirect URI urn:itchio:poll).
struct OAuthConfig
{
    std::string client_id;
    bool device_grant = false;
    std::string scope = "profile:me profile:owned game:view:uploads";
    bool configured() const { return !client_id.empty(); }
};
OAuthConfig load_oauth_config(const std::string &path);
bool valid_client_id(std::string_view id);

// Randomness for PINs, PKCE verifiers and OAuth state.
void random_bytes(std::uint8_t *out, std::size_t size);
std::string base64url(const std::uint8_t *data, std::size_t size);
std::string pkce_verifier();                               // 43 characters, RFC 7636
std::string pkce_challenge(const std::string &verifier);   // base64url(sha256(verifier))
std::string one_time_pin();                                // six digits

constexpr const char *kOobRedirect = "urn:ietf:wg:oauth:2.0:oob";
constexpr const char *kPollRedirect = "urn:itchio:poll";
std::string authorize_url(const OAuthConfig &config, const std::string &challenge, const std::string &state);
std::string form_encode(const std::map<std::string, std::string> &fields);

struct DeviceStart
{
    std::string device_code, user_code, verification_uri, verification_uri_complete;
    int expires_in = 0, interval = 5;
};
bool parse_device_start(std::string_view json, DeviceStart &out, std::string &error);
struct DevicePoll
{
    std::string status; // pending, approved, denied, expired, slow_down
    std::string code;
    int interval = 0;
};
bool parse_device_poll(std::string_view json, DevicePoll &out, std::string &error);
bool parse_token(std::string_view json, std::string &token, std::string &error);
bool parse_profile(std::string_view json, std::string &user, std::string &error);
// Shape check of an API key or access token before it goes anywhere.
bool plausible_key(std::string_view key);

// ---------------------------------------------------------------------------------------
// The pairing page

std::map<std::string, std::string> parse_form(std::string_view body, std::size_t max_fields = 8);

struct HttpRequest
{
    std::string method, path;
    std::size_t content_length = 0;
    std::string body;
};
// Parses a request head (and the body received so far). False for anything malformed or
// above the limits (8 KiB head, 4 KiB body).
bool parse_http_request(std::string_view raw, HttpRequest &out, bool *complete);

struct PairingSubmission
{
    std::string kind;  // key: an API key; code: an OAuth code from itch.io's page
    std::string value;
};
enum class PairingCheck
{
    Accepted,
    WrongPin,
    Locked, // too many wrong PINs: the page stops taking submissions
    Invalid,
};
constexpr int kPairingAttempts = 5;
// Validates one POST /pair body. `failures` counts wrong PINs and is raised here.
PairingCheck check_pairing(std::string_view body, const std::string &pin, int &failures, PairingSubmission &out,
                           std::string &message);

// The console's address on the local network (no packet is sent).
std::string local_ipv4();

class PairingServer
{
  public:
    PairingServer() = default;
    ~PairingServer() { stop(); }
    // Binds the first free port of 8090-8099 on all interfaces; serves until stop().
    bool start(const std::string &page_html, std::string &error);
    void stop();
    bool running() const { return listener_ >= 0; }
    int port() const { return port_; }
    const std::string &pin() const { return pin_; }
    // A submission that passed check_pairing, once.
    std::optional<PairingSubmission> take();
    // What the page shows when it asks for the state (after a submission).
    void set_status(const std::string &status, bool done);
    bool locked() const
    {
        std::lock_guard lock(mutex_);
        return failures_ >= kPairingAttempts;
    }

  private:
    void serve();
    void handle(int client);
    int listener_ = -1, port_ = 0;
    std::string page_, pin_;
    std::atomic<bool> stopping_{false};
    std::thread thread_;
    mutable std::mutex mutex_;
    std::optional<PairingSubmission> pending_;
    std::string status_ = "Wartet auf deine Eingabe.";
    bool done_ = false;
    int failures_ = 0;
};

// ---------------------------------------------------------------------------------------
// The connect screen's state machine (runs on its own thread)

class Connect
{
  public:
    enum class Mode
    {
        Pairing,
        Device,
    };
    enum class Phase
    {
        Idle,
        Starting,
        Waiting,  // QR code on screen
        Checking, // a key or code arrived and is being verified
        Done,
        Failed,
    };
    struct State
    {
        Mode mode = Mode::Pairing;
        Phase phase = Phase::Idle;
        std::string qr;        // address for the QR code
        std::string pin;       // pairing page
        std::string user_code; // QR-code login
        std::string message;   // German, for the screen
        std::string user;      // itch.io name once connected
        int seconds_left = 0;
    };
    Connect(net::Client &http, OAuthConfig config) : http_(http), config_(std::move(config)) {}
    ~Connect() { stop(); }
    void start(Mode mode);
    void stop();
    State state() const;
    std::optional<std::string> take_key(); // the verified key, once
    const OAuthConfig &config() const { return config_; }

  private:
    void run_pairing();
    void run_device();
    // Verifies a key with GET /profile; on success the key is ready for take_key().
    bool verify(const std::string &key);
    bool exchange(const std::string &code, const std::string &redirect, std::string &token);
    void set(Phase phase, const std::string &message);
    bool wait(int ms); // false when stopping

    net::Client &http_;
    OAuthConfig config_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    State state_;
    std::optional<std::string> key_;
    std::string verifier_;
    std::uint64_t deadline_ = 0;
    bool stopping_ = false;
    std::thread thread_;
    PairingServer server_;
};

} // namespace akeno::itch
