// Akeno Gaming Hub - host layer: the parts without SDL (unit-tested in tests/host_tests.cpp).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <set>
#include <string>

namespace akeno::host
{

// <data>/runtimes/disabled.txt: one runtime id per line, '#' starts a comment, blanks ignored.
std::set<std::string> parse_disabled(const std::string &text);
std::string disabled_path(); // <data>/runtimes/disabled.txt
bool runtime_disabled(const std::string &runtime);

// RTP kinds the player may copy to <data>/rtp/<kind>.
bool valid_rtp_kind(const std::string &kind);

// Akeno's SDL game controller mapping for the PS5 fork's DualSense joystick (GUID of
// ps5/.deps SDL src/joystick/ps5), same button order as that driver's built-in mapping.
const char *pad_mapping();

// Touchpad + Options held for kHoldMs returns to the hub.
struct ReturnCombo
{
    static constexpr std::uint64_t kHoldMs = 2000;
    std::uint64_t since = 0;
    bool held = false;
    // buttons: AkenoHostButton bits. True once the combination has been held long enough.
    bool update(std::uint32_t buttons, std::uint64_t now_ms);
};

// Letterbox a w x h picture into a screen of sw x sh (integer scale when it fits, else aspect fit).
struct Rect
{
    int x = 0, y = 0, w = 0, h = 0;
};
Rect letterbox(int w, int h, int sw, int sh);

// The PS5 GL driver (ps5-opengl's SDL driver) takes exactly one fixed 1920x1080 window.
constexpr int kConsoleWidth = 1920, kConsoleHeight = 1080;
constexpr const char *kGlVideoDriver = "ps5gl";

} // namespace akeno::host
