// Akeno Gaming Hub - cooperative one-shot PS5-Lapy-JB-Daemon elevation client.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Adapted from BlackBearReloaded's ps5-native-app-boilerplate elevation client (src/platform/elevation/elevation.cpp,
// GPL-3.0-or-later) and SwanStationPS5's copy of it: no resident phase, the helper is streamed to the ELF loader on
// 127.0.0.1:9021 straight after a /data probe, then Lapy's request/prepare/prepared/response handshake runs on that
// connection. The helper ELF is upstream Lapy (MIT), built for PPSA90410 by ps5/tools/build-lapy-helper.py.
#include "platform/elevation/elevation.hpp"

namespace akeno::elevation
{

const char *describe(Status status) noexcept
{
    switch (status)
    {
    case Status::ok: return "granted";
    case Status::invalid_request: return "invalid request";
    case Status::unsupported_version: return "unsupported protocol version";
    case Status::unsupported_capability: return "unsupported capability";
    case Status::target_mismatch: return "helper built for another title";
    case Status::unavailable: return "no helper ELF or no ELF loader on 9021";
    case Status::prepare_failed: return "could not own the process credential";
    case Status::apply_failed: return "helper ran but /data stayed closed";
    case Status::rollback_failed: return "rollback failed";
    case Status::transport_error: return "ELF loader transport error";
    case Status::protocol_error: return "unexpected helper reply";
    case Status::timeout: return "helper did not finish in time";
    }
    return "?";
}

} // namespace akeno::elevation

#if defined(__PROSPERO__)
#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>

extern "C" int sceKernelUsleep(unsigned microseconds);
// The system's lstat (ps5/runtime/sandbox.c wraps the title's lstat to fall back to stat; that fallback would hide
// exactly what is checked here, so the real one is used).
extern "C" int __real_lstat(const char *path, struct stat *st);

namespace akeno::elevation
{
namespace
{
const char *g_route = "none";

constexpr unsigned kGracePolls = 90;    // ~1.5 s at 60 Hz for the helper to act and /data to open
constexpr unsigned kPollIntervalUs = 16667;

// Full access as the hub has it: /data lists AND lstat() answers. The same check ps5_unlock.cpp uses.
bool data_listable() noexcept
{
    DIR *d = opendir("/data");
    if (!d)
        return false;
    closedir(d);
    struct stat st;
    return __real_lstat("/data", &st) == 0 && __real_lstat("/data/akeno", &st) == 0;
}

bool write_all(int fd, const void *data, std::size_t length) noexcept
{
    auto *bytes = static_cast<const char *>(data);
    while (length != 0)
    {
        const ssize_t n = send(fd, bytes, length, 0);
        if (n <= 0)
        {
            if (n < 0 && errno == EINTR)
                continue;
            return false;
        }
        bytes += n;
        length -= static_cast<std::size_t>(n);
    }
    return true;
}

bool read_exact(int fd, void *data, std::size_t length) noexcept
{
    auto *bytes = static_cast<char *>(data);
    while (length != 0)
    {
        const ssize_t n = recv(fd, bytes, length, 0);
        if (n <= 0)
        {
            if (n < 0 && errno == EINTR)
                continue;
            return false;
        }
        bytes += n;
        length -= static_cast<std::size_t>(n);
    }
    return true;
}

// Lapy's exchange: send the request, then (on the helper's prepare) own our credential and send "prepared".
Status exchange(int fd, const wire::Message &request) noexcept
{
    if (!write_all(fd, &request, sizeof request))
        return Status::transport_error;
    wire::Message reply{};
    if (!read_exact(fd, &reply, sizeof reply))
        return Status::transport_error;
    if (wire::matches(reply, request, wire::Kind::response) && reply.status != Status::ok)
        return reply.status;
    if (!wire::matches(reply, request, wire::Kind::prepare) || reply.status != Status::ok)
        return Status::protocol_error;

    wire::Message prepared = request;
    prepared.kind = wire::Kind::prepared;
    if (seteuid(geteuid()) != 0)
        prepared.status = Status::prepare_failed;
    if (!write_all(fd, &prepared, sizeof prepared) || !read_exact(fd, &reply, sizeof reply))
        return Status::transport_error;
    if (!wire::matches(reply, request, wire::Kind::response))
        return Status::protocol_error;
    if (prepared.status != Status::ok)
        return Status::prepare_failed;
    return reply.status;
}

// Stream the helper ELF to the local ELF loader and run the handshake on the same socket.
Status run_helper(const char *path, const wire::Message &request) noexcept
{
    if (!path)
        return Status::invalid_request;
    const int elf = open(path, O_RDONLY);
    if (elf < 0)
        return Status::unavailable; // no helper shipped in this build
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0)
    {
        close(elf);
        return Status::transport_error;
    }
    timeval tv{wire::io_timeout_us / 1000000, wire::io_timeout_us % 1000000};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    sockaddr_in addr{};
    addr.sin_len = sizeof addr;
    addr.sin_family = AF_INET;
    addr.sin_port = htons(9021);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Status status = Status::transport_error;
    if (connect(s, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == 0)
    {
        char buffer[4096];
        bool streamed = true;
        for (;;)
        {
            const ssize_t n = read(elf, buffer, sizeof buffer);
            if (n == 0)
                break;
            if (n < 0)
            {
                if (errno == EINTR)
                    continue;
                streamed = false;
                break;
            }
            if (!write_all(s, buffer, static_cast<std::size_t>(n)))
            {
                streamed = false;
                break;
            }
        }
        if (streamed)
            status = exchange(s, request);
    }
    else
        status = Status::unavailable; // no ELF loader listening on 9021
    close(s);
    close(elf);
    return status;
}

} // namespace

Status request(Capability capability, const char *helper_path) noexcept
{
    g_route = "none";
    if (capability != Capability::filesystem)
        return Status::unsupported_capability;
    if (data_listable())
    {
        g_route = "existing";
        return Status::ok;
    }
    wire::Message message{};
    message.pid = static_cast<std::uint32_t>(getpid());
    message.capability = capability;
    if (wire::validate(message) != Status::ok)
        return Status::invalid_request;

    g_route = "helper";
    const Status helper = run_helper(helper_path, message);
    if (helper != Status::ok)
        return helper;
    // The helper reported success; wait for /data to actually open before trusting it.
    for (unsigned poll = 0; poll < kGracePolls; ++poll)
    {
        if (data_listable())
            return Status::ok;
        sceKernelUsleep(kPollIntervalUs);
    }
    return data_listable() ? Status::ok : Status::apply_failed;
}

const char *route() noexcept { return g_route; }

} // namespace akeno::elevation

#else // host

namespace akeno::elevation
{
Status request(Capability, const char *) noexcept { return Status::unavailable; }
const char *route() noexcept { return "host"; }
} // namespace akeno::elevation

#endif
