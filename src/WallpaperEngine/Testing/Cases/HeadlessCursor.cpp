#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Render/Drivers/HeadlessCursor.h"

using namespace WallpaperEngine::Render::Drivers;

TEST_CASE ("a headless pointer line gives fractions and the button", "[headless]") {
    const auto plain = parseHeadlessCursor ("0.25,0.75");

    REQUIRE (plain);
    CHECK (plain->x == 0.25);
    CHECK (plain->y == 0.75);
    CHECK_FALSE (plain->down);

    const auto held = parseHeadlessCursor ("0.5,0.5,d\n");

    REQUIRE (held);
    CHECK (held->down);

    CHECK_FALSE (parseHeadlessCursor ("0.5,0.5,u")->down);
    CHECK (parseHeadlessCursor ("-0.5,1.5")->x == -0.5);
    CHECK_FALSE (parseHeadlessCursor ("hello"));
    CHECK_FALSE (parseHeadlessCursor ("0.5"));
    CHECK_FALSE (parseHeadlessCursor (""));
}
