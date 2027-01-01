#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Application/ApplicationContext.h"
#include "WallpaperEngine/Application/DayNight.h"

using namespace WallpaperEngine::Application;

TEST_CASE ("Day night minutes are cut to whole minutes and wrapped into one day") {
    CHECK (dayNightMinutes (420.9) == 420);
    CHECK (dayNightMinutes (1440.0) == 0);
    CHECK (dayNightMinutes (1500.0) == 60);
    CHECK (dayNightMinutes (-60.0) == 1380);
    CHECK (dayNightMinutes (std::nullopt) == 0);
}

TEST_CASE ("Day of year counts the leap day only after February") {
    CHECK (dayOfYear (2026, 1, 1) == 1);
    CHECK (dayOfYear (2026, 3, 1) == 60);
    CHECK (dayOfYear (2024, 2, 29) == 60);
    CHECK (dayOfYear (2024, 3, 1) == 61);
    CHECK (dayOfYear (2100, 3, 1) == 60);
    CHECK (dayOfYear (2000, 3, 1) == 61);
    CHECK (dayOfYear (2026, 12, 31) == 365);
}

TEST_CASE ("Sun times follow WE's solar formula") {
    const GeoLocation berlin { 52.52, 13.405 };

    CHECK (sunTimes (berlin, 2026, 6, 21, 120) == std::make_pair (283, 1293));
    CHECK (sunTimes (berlin, 2026, 12, 21, 60) == std::make_pair (495, 954));
    CHECK (sunTimes ({ -33.87, 151.21 }, 2026, 1, 15, 660) == std::make_pair (359, 1209));
    CHECK (sunTimes ({ 40.71, -74.0 }, 2026, 3, 20, -240) == std::make_pair (421, 1147));
}

TEST_CASE ("Polar days and nights have no sun times") {
    const GeoLocation svalbard { 78.22, 15.65 };

    CHECK_FALSE (sunTimes (svalbard, 2026, 12, 21, 60).has_value ());
    CHECK (polarNight (svalbard, 2026, 12, 21));
    CHECK_FALSE (sunTimes (svalbard, 2026, 6, 21, 120).has_value ());
    CHECK_FALSE (polarNight (svalbard, 2026, 6, 21));
}

TEST_CASE ("Night lies between sunset and sunrise and wraps past midnight") {
    CHECK (nightBetween (360, 1200, 1200));
    CHECK (nightBetween (360, 1200, 100));
    CHECK_FALSE (nightBetween (360, 1200, 360));
    CHECK_FALSE (nightBetween (360, 1200, 700));
    CHECK (nightBetween (1200, 360, 360));
    CHECK (nightBetween (1200, 360, 1199));
    CHECK_FALSE (nightBetween (1200, 360, 1200));
    CHECK_FALSE (nightBetween (600, 600, 0));
}

TEST_CASE ("Each day night source decides on its own input") {
    DayNightSettings settings;

    settings.sunrise = 360;
    settings.sunset = 1200;
    CHECK (isNight (settings, 2026, 6, 21, 1300, 0, std::nullopt, false));
    CHECK_FALSE (isNight (settings, 2026, 6, 21, 700, 0, std::nullopt, true));

    settings.source = DayNightSettings::Source::Theme;
    CHECK (isNight (settings, 2026, 6, 21, 700, 0, std::nullopt, true));
    CHECK_FALSE (isNight (settings, 2026, 6, 21, 1300, 0, std::nullopt, false));

    settings.source = DayNightSettings::Source::Location;
    CHECK_FALSE (isNight (settings, 2026, 6, 21, 1400, 120, std::nullopt, true));
    CHECK (isNight (settings, 2026, 6, 21, 1300, 120, GeoLocation { 52.52, 13.405 }, false));
    CHECK_FALSE (isNight (settings, 2026, 6, 21, 1292, 120, GeoLocation { 52.52, 13.405 }, false));
    CHECK (isNight (settings, 2026, 12, 21, 720, 60, GeoLocation { 78.22, 15.65 }, false));
}

TEST_CASE ("A day night playlist shows the items of one list and keeps both") {
    ApplicationContext::PlaylistDefinition definition;

    definition.addItem ("/a", { .night = false });
    definition.addItem ("/b", { .night = true });
    definition.addItem ("/c", { .night = false });

    REQUIRE (definition.selectDayNight (true));
    CHECK (definition.items == std::vector<std::filesystem::path> { "/b" });
    CHECK (definition.showingNight == true);

    REQUIRE (definition.selectDayNight (false));
    CHECK (definition.items == std::vector<std::filesystem::path> { "/a", "/c" });
    CHECK (definition.presets.size () == 2);
    CHECK (definition.allItems.size () == 3);

    ApplicationContext::PlaylistDefinition dayOnly;

    dayOnly.addItem ("/a", {});
    CHECK_FALSE (dayOnly.selectDayNight (true));
    CHECK (dayOnly.items.size () == 1);
}
