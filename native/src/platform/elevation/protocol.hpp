// Akeno Gaming Hub - the one-shot PS5-Lapy-JB-Daemon elevation wire protocol.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The 24-byte little-endian message that the PS5-Lapy-JB-Daemon "owned" helper and its client exchange over the ELF
// loader's socket (127.0.0.1:9021). Copied from the shared upstream protocol used by both BlackBearReloaded's
// ps5-native-app-boilerplate elevation client (src/platform/elevation/protocol.hpp, GPL-3.0-or-later) and Prospero
// Win's pw client (native/lapy_elevation_protocol.h, LGPL-2.1-or-later); the layout is identical. The helper ELF
// itself is upstream Lapy (ArkSama / mpereiraesaa / blackbearreloaded, MIT) and is not reimplemented here.
#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>

namespace akeno::elevation
{

enum class Capability : std::uint32_t
{
    filesystem = 1,
};

enum class Status : std::uint32_t
{
    ok = 0,
    invalid_request = 1,
    unsupported_version = 2,
    unsupported_capability = 3,
    target_mismatch = 4,
    unavailable = 5,
    prepare_failed = 6,
    apply_failed = 7,
    rollback_failed = 8,
    transport_error = 9,
    protocol_error = 10,
    timeout = 11,
};

namespace wire
{
inline constexpr int io_timeout_us = 5'000'000;

enum class Kind : std::uint32_t
{
    request = 1,
    prepare = 2,
    prepared = 3,
    response = 4,
};

struct Message
{
    std::uint32_t magic = 0x31564c45; // "ELV1"
    std::uint16_t version = 1;
    std::uint16_t size = 24;
    Kind kind = Kind::request;
    Capability capability = Capability::filesystem;
    std::uint32_t pid = 0;
    Status status = Status::ok;
};
static_assert(sizeof(Message) == 24);
static_assert(std::endian::native == std::endian::little);

constexpr Status validate(const Message &message) noexcept
{
    if (message.magic != Message{}.magic || message.size != sizeof(Message))
        return Status::invalid_request;
    if (message.version != Message{}.version)
        return Status::unsupported_version;
    if (message.kind < Kind::request || message.kind > Kind::response || message.pid <= 1 ||
        message.pid > INT32_MAX || message.status > Status::protocol_error)
        return Status::invalid_request;
    if (message.capability != Capability::filesystem)
        return Status::unsupported_capability;
    return Status::ok;
}

constexpr bool matches(const Message &message, const Message &request, Kind kind) noexcept
{
    return validate(message) == Status::ok && message.kind == kind && message.pid == request.pid &&
           message.capability == request.capability;
}

} // namespace wire
} // namespace akeno::elevation
