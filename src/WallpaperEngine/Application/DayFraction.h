#pragma once

#include <chrono>
#include <ctime>

namespace WallpaperEngine::Application {
/**
 * The engine's g_Daytime as wallpaper64's frame step fills it (sub_140110630): local time as a fraction of the day,
 * hour / 24 + minute / 1440 + second / 86400 + millisecond / 86400000. engine.timeOfDay and the g_Daytime uniform
 * move continuously, live WE gives Math.round (engine.timeOfDay * 86400) = the seconds of the day
 */
inline float localDayFraction (const std::chrono::system_clock::time_point when = std::chrono::system_clock::now ()) {
    const std::time_t seconds = std::chrono::system_clock::to_time_t (when);
    const auto milliseconds
	= std::chrono::duration_cast<std::chrono::milliseconds> (when.time_since_epoch ()).count () % 1000;
    std::tm local {};
    localtime_r (&seconds, &local);

    const double fraction = local.tm_min * (1.0 / 1440.0) + local.tm_hour * (1.0 / 24.0)
	+ local.tm_sec * (1.0 / 86400.0) + static_cast<double> (milliseconds) * (1.0 / 86400000.0);
    return static_cast<float> (fraction);
}
}
