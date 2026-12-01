#pragma once

#include "LedLayout.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace WallpaperEngine::Led {
/** What wallpaper64.exe 2.8.42 does for the LED plugin while a video plays (timers 0x66 and 0x67, sub_140101C50):
 * every 750 ms the current frame is cut to an 80 x 10 grid (nearest), every 100 ms the grid crossfades to the newest
 * in steps of 2/15; the plugin gets the blend each time and the raw grid once per capture */
class VideoFeed {
public:
    using Clock = std::chrono::steady_clock;
    using FrameSource = std::function<bool (std::vector<uint8_t>& rgba, int& width, int& height)>;
    using Sink = std::function<void (std::span<const uint8_t> rgb)>;

    static std::vector<int> sampledRows (int width, int height);

    /** frame rgba (row 0 is the bottom of the picture) to the grid rows from the top, sub_140101C50 case 'f' */
    static void sample (std::span<const uint8_t> rgba, int width, int height, std::span<uint8_t> out);

    const std::vector<int>& rows (int width, int height);

    void tick (Clock::time_point now, const FrameSource& source, const Sink& sink);

private:
    using Grid = std::array<uint8_t, kFrameBytes>;

    bool m_started = false;
    Clock::time_point m_nextCapture;
    Clock::time_point m_nextBlend;
    Grid m_newest {};
    Grid m_previous {};
    Grid m_blended {};
    float m_fade = 0.0f;
    std::vector<uint8_t> m_frame;
    std::vector<int> m_rows;
    int m_rowsWidth = 0;
    int m_rowsHeight = 0;
};
}
