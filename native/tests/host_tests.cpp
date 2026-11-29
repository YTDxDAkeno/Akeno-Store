// Akeno Gaming Hub - unit tests for the shared host layer's SDL-free parts (src/play/host/host_core).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/host/akeno_host.h"
#include "play/host/host_core.hpp"

#include <cstdio>
#include <cstring>

using namespace akeno;

static int failures = 0, checks = 0;
#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        ++checks;                                                                                                      \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            ++failures;                                                                                                \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                  \
        }                                                                                                              \
    } while (0)

int main()
{
    // disabled.txt
    const auto off = host::parse_disabled("# comment\nmkxpz\n  Windows  \r\n\njava # broken here\n");
    CHECK(off.size() == 3);
    CHECK(off.count("mkxpz") && off.count("windows") && off.count("java"));
    CHECK(host::parse_disabled("").empty());
    CHECK(host::parse_disabled("#only\n   \n").empty());

    // RTP kinds
    CHECK(host::valid_rtp_kind("xp") && host::valid_rtp_kind("vx") && host::valid_rtp_kind("vxace"));
    CHECK(host::valid_rtp_kind("2000") && host::valid_rtp_kind("2003"));
    CHECK(!host::valid_rtp_kind("../xp") && !host::valid_rtp_kind("") && !host::valid_rtp_kind("mv"));

    // Return combination: Touchpad + Options for 2 s
    host::ReturnCombo combo;
    const std::uint32_t both = AKENO_PAD_TOUCHPAD | AKENO_PAD_OPTIONS;
    CHECK(!combo.update(AKENO_PAD_OPTIONS, 0));
    CHECK(!combo.update(both, 1000));
    CHECK(!combo.update(both, 2999));
    CHECK(combo.update(both | AKENO_PAD_CROSS, 3000));
    CHECK(!combo.update(AKENO_PAD_TOUCHPAD, 3100)); // released: starts over
    CHECK(!combo.update(both, 3200));
    CHECK(!combo.update(both, 5100));
    CHECK(combo.update(both, 5200));

    // Letterbox
    auto r = host::letterbox(640, 480, 1920, 1080); // integer x2
    CHECK(r.w == 1280 && r.h == 960 && r.x == 320 && r.y == 60);
    r = host::letterbox(544, 416, 1920, 1080); // VX Ace, x2
    CHECK(r.w == 1088 && r.h == 832);
    r = host::letterbox(2560, 1440, 1920, 1080); // larger: aspect fit
    CHECK(r.w == 1920 && r.h == 1080 && r.x == 0 && r.y == 0);
    r = host::letterbox(0, 10, 1920, 1080);
    CHECK(r.w == 0);

    // Mapping string names the PS5 fork's pad GUID and Akeno's face buttons
    CHECK(std::strncmp(host::pad_mapping(), "0300d0424c050000e60c000011810000,", 33) == 0);
    CHECK(std::strstr(host::pad_mapping(), "a:b0,b:b1,") != nullptr);
    CHECK(std::strcmp(host::kGlVideoDriver, "ps5gl") == 0);

    std::printf("host layer: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
