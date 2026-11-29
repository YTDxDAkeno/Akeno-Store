// Akeno Gaming Hub - play-mode heartbeat: what a running game shows, for the console log.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// While a runtime runs, a small thread writes "[play] heartbeat" lines to akeno.log after 2, 5, 10,
// 20, 40 and 60 seconds: how many frames reached the screen through SDL's window framebuffer
// (the PS5 SDL's frame callback; GL runtimes do not pass there) and how bright the last frame was.
// A black screen on the console then tells apart "no frame at all" (hang before drawing) from
// "frames, but black" (the game draws black, or something covers it).
#pragma once

#include <atomic>
#include <string>
#include <thread>

namespace akeno::play
{

class Heartbeat
{
  public:
    explicit Heartbeat(std::string runtime);
    ~Heartbeat();
    Heartbeat(const Heartbeat &) = delete;
    Heartbeat &operator=(const Heartbeat &) = delete;

  private:
    std::string runtime_;
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

} // namespace akeno::play
