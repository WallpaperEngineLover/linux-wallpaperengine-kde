#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Data/Builders/ColorBuilder.h"
#include "WallpaperEngine/Data/JSON.h"

using WallpaperEngine::Data::JSON::JSON;

TEST_CASE ("Vector properties parse from the usual space-separated string") {
    const JSON data = { { "padding", "1.5 2.5" } };

    const auto value = data.optional<glm::vec2> ("padding", glm::vec2 (0.0f));

    CHECK (value.x == 1.5f);
    CHECK (value.y == 2.5f);
}

TEST_CASE ("Vector properties tolerate a bare number instead of a string") {
    const JSON data = { { "padding", 5 } };

    const auto value = data.optional<glm::vec2> ("padding", glm::vec2 (0.0f));

    CHECK (value.x == 5.0f);
    CHECK (value.y == 5.0f);
}

TEST_CASE ("Vector properties tolerate a JSON array instead of a string") {
    const JSON data = { { "padding", { 3, 4 } } };

    const auto value = data.optional<glm::vec2> ("padding", glm::vec2 (0.0f));

    CHECK (value.x == 3.0f);
    CHECK (value.y == 4.0f);
}

TEST_CASE ("Vector properties fall back to zero instead of crashing on a malformed string") {
    const JSON data = { { "padding", "not-a-vector" } };

    const auto value = data.optional<glm::vec2> ("padding", glm::vec2 (0.0f));

    CHECK (value.x == 0.0f);
    CHECK (value.y == 0.0f);
}

TEST_CASE ("Vector properties fall back to the default when the key is missing") {
    const JSON data = { { "other", "1 2" } };

    const auto value = data.optional<glm::vec2> ("padding", glm::vec2 (9.0f, 9.0f));

    CHECK (value.x == 9.0f);
    CHECK (value.y == 9.0f);
}

TEST_CASE ("Hex colors decode as RRGGBBAA whatever the red channel is") {
    using WallpaperEngine::Data::Builders::ColorBuilder;

    const auto shortForm = ColorBuilder::parse ("#fff");
    CHECK (shortForm.r == 1.0f);
    CHECK (shortForm.b == 1.0f);
    CHECK (shortForm.a == 1.0f);

    const auto withAlpha = ColorBuilder::parse ("#ff000080");
    CHECK (withAlpha.r == 1.0f);
    CHECK (withAlpha.g == 0.0f);
    CHECK (withAlpha.a == Catch::Approx (0x80 / 255.0f));

    const auto plain = ColorBuilder::parse ("#1a2b3c");
    CHECK (plain.r == Catch::Approx (0x1a / 255.0f));
    CHECK (plain.g == Catch::Approx (0x2b / 255.0f));
    CHECK (plain.b == Catch::Approx (0x3c / 255.0f));
    CHECK (plain.a == 1.0f);
}

TEST_CASE ("Colors in the other notations WE writes") {
    using WallpaperEngine::Data::Builders::ColorBuilder;

    const auto shortAlpha = ColorBuilder::parse ("#f08c");
    CHECK (shortAlpha.r == 1.0f);
    CHECK (shortAlpha.g == 0.0f);
    CHECK (shortAlpha.b == Catch::Approx (0x88 / 255.0f));
    CHECK (shortAlpha.a == Catch::Approx (0xcc / 255.0f));

    const auto halfAlpha = ColorBuilder::parse ("#ffffff", 0.5f);
    CHECK (halfAlpha.a == Catch::Approx (127 / 255.0f));

    CHECK_THROWS (ColorBuilder::parse ("#12345"));

    const auto floats = ColorBuilder::parse ("0.5 0.25 1");
    CHECK (floats.r == 0.5f);
    CHECK (floats.g == 0.25f);
    CHECK (floats.b == 1.0f);
    CHECK (floats.a == 1.0f);

    const auto commas = ColorBuilder::parse ("0.5,0.25,1,0.75");
    CHECK (commas.g == 0.25f);
    CHECK (commas.a == 0.75f);

    const auto floatsWithAlpha = ColorBuilder::parse ("0.5 0.25 1", 0.5f);
    CHECK (floatsWithAlpha.a == 0.5f);

    const auto bytes = ColorBuilder::parse ("255 128 0");
    CHECK (bytes.r == 1.0f);
    CHECK (bytes.g == Catch::Approx (128 / 255.0f));
    CHECK (bytes.b == 0.0f);
    CHECK (bytes.a == 1.0f);

    const auto bytesWithAlpha = ColorBuilder::parse ("0 128 255 64");
    CHECK (bytesWithAlpha.a == Catch::Approx (64 / 255.0f));

    const auto trimmedWhite = ColorBuilder::parse ("1 1 1");
    CHECK (trimmedWhite.r == 1.0f);
    CHECK (trimmedWhite.g == 1.0f);

    const auto trimmedBlack = ColorBuilder::parse ("0 0 0");
    CHECK (trimmedBlack.r == 0.0f);
    CHECK (trimmedBlack.b == 0.0f);

    CHECK_THROWS (ColorBuilder::parse ("1 2"));
}
