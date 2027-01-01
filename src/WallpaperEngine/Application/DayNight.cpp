#include "DayNight.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <string>
#include <system_error>
#include <thread>

#include "WallpaperEngine/Desktop/SessionBus.h"

namespace WallpaperEngine::Application {
namespace {
    constexpr double PI = 3.141592653589793;
    constexpr double ZENITH = 1.5853349194640092;
    constexpr int DAY_MINUTES = 1440;

    int wrapDay (const int minutes) {
	const int wrapped = minutes % DAY_MINUTES;
	return wrapped < 0 ? wrapped + DAY_MINUTES : wrapped;
    }

    struct SolarDay {
	double declination;
	double equationOfTime;
    };

    SolarDay solarDay (const int year, const int month, const int day) {
	const double gamma = static_cast<double> (dayOfYear (year, month, day) - 1) * 0.01721420632103996;
	const double gamma2 = gamma + gamma;
	const double gamma3 = gamma * 3.0;

	SolarDay result {};

	result.equationOfTime = (std::cos (gamma) * 0.001868 + 0.000075 - std::sin (gamma) * 0.032077
				 - std::cos (gamma2) * 0.014615 - std::sin (gamma2) * 0.040849)
	    * 229.18;
	result.declination = 0.006918 - std::cos (gamma) * 0.399912 + std::sin (gamma) * 0.070257
	    - std::cos (gamma2) * 0.006758 + std::sin (gamma2) * 0.000907 - std::cos (gamma3) * 0.002697
	    + std::sin (gamma3) * 0.00148;
	return result;
    }

    double hourAngleCosine (const double latitude, const double declination) {
	const double lat = latitude * PI / 180.0;

	return std::cos (ZENITH) / (std::cos (lat) * std::cos (declination)) - std::tan (lat) * std::tan (declination);
    }

    int utcOffsetAtNoon (const int year, const int month, const int day) {
	std::tm noon {};

	noon.tm_year = year - 1900;
	noon.tm_mon = month - 1;
	noon.tm_mday = day;
	noon.tm_hour = 12;
	noon.tm_isdst = -1;

	if (std::mktime (&noon) == static_cast<std::time_t> (-1)) {
	    return 0;
	}

	return static_cast<int> (noon.tm_gmtoff / 60);
    }
}

int dayNightMinutes (const std::optional<double> value) {
    if (!value.has_value () || !std::isfinite (*value)) {
	return 0;
    }

    return wrapDay (static_cast<int> (static_cast<float> (*value)));
}

int dayOfYear (const int year, const int month, const int day) {
    static constexpr int before[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    const int days = day + before[std::clamp (month - 1, 0, 11)];

    return leap && month > 2 ? days + 1 : days;
}

std::optional<std::pair<int, int>>
sunTimes (const GeoLocation& place, const int year, const int month, const int day, const int utcOffsetMinutes) {
    const SolarDay sun = solarDay (year, month, day);
    const double cosine = hourAngleCosine (place.latitude, sun.declination);

    if (cosine > 1.0 || cosine < -1.0) {
	return std::nullopt;
    }

    const double halfDay = std::acos (cosine) * 180.0 / PI * 4.0;
    const double noon = 720.0 - place.longitude * 4.0 - sun.equationOfTime + static_cast<double> (utcOffsetMinutes);

    return std::make_pair (
	wrapDay (static_cast<int> (std::floor (noon - halfDay + 0.5))),
	wrapDay (static_cast<int> (std::floor (halfDay + noon + 0.5)))
    );
}

bool polarNight (const GeoLocation& place, const int year, const int month, const int day) {
    return hourAngleCosine (place.latitude, solarDay (year, month, day).declination) >= -1.0;
}

bool nightBetween (const int sunrise, const int sunset, const int minuteOfDay) {
    if (sunrise == sunset) {
	return false;
    }

    if (sunset >= sunrise) {
	return minuteOfDay >= sunset || minuteOfDay < sunrise;
    }

    return minuteOfDay >= sunset && minuteOfDay < sunrise;
}

bool isNight (
    const DayNightSettings& settings, const int year, const int month, const int day, const int minuteOfDay,
    const int utcOffsetMinutes, const std::optional<GeoLocation>& place, const bool darkTheme
) {
    switch (settings.source) {
	case DayNightSettings::Source::Theme:
	    return darkTheme;
	case DayNightSettings::Source::Location:
	    {
		if (!place.has_value ()) {
		    return false;
		}

		const auto times = sunTimes (*place, year, month, day, utcOffsetMinutes);

		if (!times.has_value ()) {
		    return polarNight (*place, year, month, day);
		}

		return nightBetween (times->first, times->second, minuteOfDay);
	    }
	case DayNightSettings::Source::Times:
	default:
	    return nightBetween (settings.sunrise, settings.sunset, minuteOfDay);
    }
}

std::optional<bool> desktopPrefersDark () {
    DBusConnection* bus = Desktop::privateBus (DBUS_BUS_SESSION);

    if (bus == nullptr) {
	return std::nullopt;
    }

    // ReadOne came with portal 1.17.1, Debian 12 and Ubuntu 22.04 have older ones
    DBusMessage* call = dbus_message_new_method_call (
	"org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Settings", "Read"
    );
    const char* group = "org.freedesktop.appearance";
    const char* key = "color-scheme";
    std::optional<bool> dark;

    if (call != nullptr
	&& dbus_message_append_args (call, DBUS_TYPE_STRING, &group, DBUS_TYPE_STRING, &key, DBUS_TYPE_INVALID)) {
	std::string error;

	if (DBusMessage* reply = Desktop::callBlocking (bus, call, error)) {
	    DBusMessageIter value;
	    dbus_message_iter_init (reply, &value);

	    // the value has two variants around it
	    while (dbus_message_iter_get_arg_type (&value) == DBUS_TYPE_VARIANT) {
		DBusMessageIter inner;

		dbus_message_iter_recurse (&value, &inner);
		value = inner;
	    }

	    if (dbus_message_iter_get_arg_type (&value) == DBUS_TYPE_UINT32) {
		dbus_uint32_t scheme = 0;

		dbus_message_iter_get_basic (&value, &scheme);
		dark = scheme == 1;
	    }

	    dbus_message_unref (reply);
	}
    } else if (call != nullptr) {
	dbus_message_unref (call);
    }

    Desktop::closeBus (bus);
    return dark;
}

std::shared_future<std::optional<bool>> askPrefersDark () {
    std::packaged_task<std::optional<bool> ()> question (desktopPrefersDark);
    std::shared_future<std::optional<bool>> answer = question.get_future ().share ();

    try {
	std::thread (std::move (question)).detach ();
    } catch (const std::system_error&) {
	return {};
    }

    return answer;
}

bool isNightNow (const DayNightSettings& settings, const std::optional<GeoLocation>& place, const bool darkTheme) {
    const std::time_t now = std::time (nullptr);
    std::tm local {};

    localtime_r (&now, &local);

    const int year = local.tm_year + 1900;
    const int month = local.tm_mon + 1;

    return isNight (
	settings, year, month, local.tm_mday, local.tm_min + 60 * local.tm_hour,
	settings.source == DayNightSettings::Source::Location ? utcOffsetAtNoon (year, month, local.tm_mday) : 0, place,
	darkTheme
    );
}

long localMinuteStamp () {
    const std::time_t now = std::time (nullptr);
    std::tm local {};

    localtime_r (&now, &local);
    return local.tm_min + 60L * (local.tm_hour + 24L * local.tm_mday);
}
}
