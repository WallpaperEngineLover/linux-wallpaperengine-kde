#pragma once

#include <future>
#include <optional>
#include <utility>

namespace WallpaperEngine::Application {
/**
 * WE 2.9's day / night playlists: one playlist with a day and a night list (items tagged "night"), the list shown
 * follows fixed times, the sun at a stored place or the desktop's light / dark theme
 */
struct DayNightSettings {
    enum class Source { Times, Theme, Location };

    Source source = Source::Times;
    /** minutes into the local day */
    int sunrise = 0;
    int sunset = 0;
};

struct GeoLocation {
    double latitude = 0.0;
    double longitude = 0.0;
};

/** WE's minute value: the number cut to an int, wrapped into one day, 0 for anything that is not a number */
[[nodiscard]] int dayNightMinutes (std::optional<double> value);

/** 1 to 366 like WE counts it: the month is clamped to 1..12, leap years per the Gregorian rule */
[[nodiscard]] int dayOfYear (int year, int month, int day);

/**
 * sunrise and sunset in local minutes for a date at a place (NOAA's general solar position, zenith 90.833 degrees),
 * utcOffsetMinutes is local time minus UTC at noon of that day. Nothing when the sun stays up or down all day
 */
[[nodiscard]] std::optional<std::pair<int, int>>
sunTimes (const GeoLocation& place, int year, int month, int day, int utcOffsetMinutes);

/** for the days sunTimes has nothing: true when the sun stays down */
[[nodiscard]] bool polarNight (const GeoLocation& place, int year, int month, int day);

/** night between sunset and sunrise, never when both are the same minute */
[[nodiscard]] bool nightBetween (int sunrise, int sunset, int minuteOfDay);

/** the decision for a moment: darkTheme only counts for the theme source, place only for the location source */
[[nodiscard]] bool isNight (
    const DayNightSettings& settings, int year, int month, int day, int minuteOfDay, int utcOffsetMinutes,
    const std::optional<GeoLocation>& place, bool darkTheme
);

/** the desktop prefers a dark style (xdg-desktop-portal org.freedesktop.appearance color-scheme 1), nothing when it
 * does not say. Waits for the bus and the portal */
[[nodiscard]] std::optional<bool> desktopPrefersDark ();

/** desktopPrefersDark on a thread of its own, not valid when there is none to be had */
[[nodiscard]] std::shared_future<std::optional<bool>> askPrefersDark ();

[[nodiscard]] bool
isNightNow (const DayNightSettings& settings, const std::optional<GeoLocation>& place, bool darkTheme);

[[nodiscard]] long localMinuteStamp ();
}
