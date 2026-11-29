// Akeno Gaming Hub - play-mode heartbeat.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/heartbeat.hpp"

#include "platform/platform.hpp"

#include <chrono>
#include <cstdint>

#ifdef __PROSPERO__
// Akeno's PS5 SDL (ps5/patches/sdl/0003): called with every finished software frame.
extern "C" void (*PS5_FrameCallback)(const void *pixels, int width, int height, int pitch);
#endif

namespace akeno::play
{
namespace
{

std::atomic<std::uint64_t> frames{0};
std::atomic<int> brightness{-1}; // 0..255 average of a pixel grid of the latest sampled frame
std::atomic<int> frame_w{0}, frame_h{0};

#ifdef __PROSPERO__
void on_frame(const void *pixels, int width, int height, int pitch)
{
    const std::uint64_t n = frames.fetch_add(1) + 1;
    if (n == 1)
        platform::first_frame_shown(); // again, harmless: the splash must be gone once a game draws
    if (n != 1 && n % 30 != 0)
        return;
    if (!pixels || width <= 0 || height <= 0 || pitch < width * 4)
        return; // an empty or unexpected surface: (width - 1) would read before the pixels
    if (n == 1)
        platform::log("[play] first SDL frame %dx%d", width, height); // the runtime reached the screen
    // ABGR8888; sample a 16x9 grid.
    const auto *base = static_cast<const std::uint8_t *>(pixels);
    unsigned long sum = 0, count = 0;
    for (int gy = 0; gy < 9; ++gy)
        for (int gx = 0; gx < 16; ++gx)
        {
            const int x = (width - 1) * gx / 15, y = (height - 1) * gy / 8;
            const std::uint8_t *p = base + static_cast<std::ptrdiff_t>(y) * pitch + x * 4;
            sum += (p[0] + p[1] + p[2]) / 3;
            ++count;
        }
    brightness = count ? static_cast<int>(sum / count) : -1;
    frame_w = width;
    frame_h = height;
}
#endif

} // namespace

Heartbeat::Heartbeat(std::string runtime) : runtime_(std::move(runtime))
{
    frames = 0;
    brightness = -1;
#ifdef __PROSPERO__
    PS5_FrameCallback = on_frame;
#endif
    thread_ = std::thread([this] {
        const int marks[] = {2, 5, 10, 20, 40, 60};
        int elapsed_ms = 0;
        for (int mark : marks)
        {
            while (elapsed_ms < mark * 1000)
            {
                if (stop_)
                    return;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                elapsed_ms += 100;
            }
            platform::log("[play] heartbeat %s %ds: %llu SDL frames, last %dx%d, brightness %d", runtime_.c_str(), mark,
                          static_cast<unsigned long long>(frames.load()), frame_w.load(), frame_h.load(),
                          brightness.load());
        }
    });
}

Heartbeat::~Heartbeat()
{
    stop_ = true;
    if (thread_.joinable())
        thread_.join();
#ifdef __PROSPERO__
    PS5_FrameCallback = nullptr;
#endif
    platform::log("[play] %s ended after %llu SDL frames", runtime_.c_str(), static_cast<unsigned long long>(frames.load()));
}

} // namespace akeno::play
