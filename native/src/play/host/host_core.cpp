// Akeno Gaming Hub - host layer: the parts without SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/host/host_core.hpp"
#include "play/host/akeno_host.h"

#include "core/fs.hpp"
#include "platform/platform.hpp"

#include <algorithm>

namespace akeno::host
{

std::set<std::string> parse_disabled(const std::string &text)
{
    std::set<std::string> out;
    std::size_t start = 0;
    while (start <= text.size())
    {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(start, end - start);
        if (const auto hash = line.find('#'); hash != std::string::npos)
            line.resize(hash);
        const auto first = line.find_first_not_of(" \t\r");
        const auto last = line.find_last_not_of(" \t\r");
        if (first != std::string::npos)
        {
            std::string id = line.substr(first, last - first + 1);
            std::transform(id.begin(), id.end(), id.begin(), [](unsigned char c) { return char(c | 0x20); });
            out.insert(id);
        }
        start = end + 1;
    }
    return out;
}

std::string disabled_path() { return fs::join(platform::data_dir(), "runtimes/disabled.txt"); }

bool runtime_disabled(const std::string &runtime)
{
    const auto text = fs::read_file(disabled_path(), 64 * 1024);
    return text && parse_disabled(*text).count(runtime) > 0;
}

bool valid_rtp_kind(const std::string &kind)
{
    return kind == "2000" || kind == "2003" || kind == "xp" || kind == "vx" || kind == "vxace";
}

const char *pad_mapping()
{
    return "0300d0424c050000e60c000011810000,Akeno DualSense,a:b0,b:b1,x:b2,y:b3,touchpad:b4,start:b6,"
           "leftstick:b7,rightstick:b8,leftshoulder:b9,rightshoulder:b10,dpup:b11,dpdown:b12,dpleft:b13,"
           "dpright:b14,leftx:a0,lefty:a1,rightx:a2,righty:a3,lefttrigger:a4,righttrigger:a5,";
}

bool ReturnCombo::update(std::uint32_t buttons, std::uint64_t now_ms)
{
    const std::uint32_t combo = AKENO_PAD_TOUCHPAD | AKENO_PAD_OPTIONS;
    if ((buttons & combo) != combo)
    {
        held = false;
        return false;
    }
    if (!held)
    {
        held = true;
        since = now_ms;
    }
    return now_ms - since >= kHoldMs;
}

Rect letterbox(int w, int h, int sw, int sh)
{
    Rect r;
    if (w <= 0 || h <= 0 || sw <= 0 || sh <= 0)
        return r;
    const int scale = std::min(sw / w, sh / h);
    if (scale >= 1)
        r.w = w * scale, r.h = h * scale;
    else if (static_cast<long long>(sw) * h <= static_cast<long long>(sh) * w)
        r.w = sw, r.h = static_cast<int>(static_cast<long long>(sw) * h / w);
    else
        r.h = sh, r.w = static_cast<int>(static_cast<long long>(sh) * w / h);
    r.x = (sw - r.w) / 2;
    r.y = (sh - r.h) / 2;
    return r;
}

} // namespace akeno::host
