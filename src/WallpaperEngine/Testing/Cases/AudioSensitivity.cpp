#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Data/Model/WallpaperOverrides.h"
#include "WallpaperEngine/Data/Utils/AudioSensitivity.h"
#include "WallpaperEngine/Render/Objects/AudioBandRange.h"

using WallpaperEngine::Data::Model::WallpaperOverrides;
using WallpaperEngine::Data::Utils::scaleAudioRange;
using WallpaperEngine::Render::Objects::audioBandRange;

TEST_CASE ("The audio sensitivity override matches by object id") {
    WallpaperOverrides overrides;
    overrides.audioSensitivity["24"] = 0.5f;

    const auto result = overrides.objectAudioSensitivity (24, "transbig");

    REQUIRE (result.has_value ());
    CHECK (result.value () == Catch::Approx (0.5f));
}

TEST_CASE ("The audio sensitivity override matches by object name") {
    WallpaperOverrides overrides;
    overrides.audioSensitivity["transbig"] = 0.5f;

    const auto result = overrides.objectAudioSensitivity (24, "transbig");

    REQUIRE (result.has_value ());
    CHECK (result.value () == Catch::Approx (0.5f));
}

TEST_CASE ("The audio sensitivity override falls back to the * wildcard with no specific match") {
    WallpaperOverrides overrides;
    overrides.audioSensitivity["*"] = 0.25f;

    const auto result = overrides.objectAudioSensitivity (99, "unrelated-object");

    REQUIRE (result.has_value ());
    CHECK (result.value () == Catch::Approx (0.25f));
}

TEST_CASE ("The audio sensitivity override prefers a specific match over the * wildcard") {
    WallpaperOverrides overrides;
    overrides.audioSensitivity["*"] = 0.25f;
    overrides.audioSensitivity["24"] = 2.0f;

    const auto result = overrides.objectAudioSensitivity (24, "transbig");

    REQUIRE (result.has_value ());
    CHECK (result.value () == Catch::Approx (2.0f));
}

TEST_CASE ("The audio sensitivity override returns nullopt with no match at all") {
    WallpaperOverrides overrides;
    overrides.audioSensitivity["24"] = 0.5f;

    CHECK_FALSE (overrides.objectAudioSensitivity (99, "unrelated-object").has_value ());
}

TEST_CASE ("scaleAudioRange at multiplier 1 leaves the original range untouched") {
    const auto [min, max] = scaleAudioRange (0.9f, 1.1f, 1.0f);

    CHECK (min == Catch::Approx (0.9f));
    CHECK (max == Catch::Approx (1.1f));
}

TEST_CASE ("scaleAudioRange at multiplier 0 collapses to the midpoint - locked, no pulse") {
    const auto [min, max] = scaleAudioRange (0.9f, 1.1f, 0.0f);

    CHECK (min == Catch::Approx (1.0f));
    CHECK (max == Catch::Approx (1.0f));
    CHECK (min == max);
}

TEST_CASE ("scaleAudioRange at multiplier 2 doubles the swing around the same midpoint") {
    const auto [min, max] = scaleAudioRange (0.9f, 1.1f, 2.0f);

    CHECK (min == Catch::Approx (0.8f));
    CHECK (max == Catch::Approx (1.2f));
}

TEST_CASE ("scaleAudioRange works for a midpoint other than 1.0") {
    // e.g. an alpha-driven pulse authored around 0.5 instead of a scale pulse around 1.0
    const auto [min, max] = scaleAudioRange (0.3f, 0.7f, 0.5f);

    CHECK (min == Catch::Approx (0.4f));
    CHECK (max == Catch::Approx (0.6f));
}

TEST_CASE ("An audio band range is clamped to 15 and swapped like WE's parser leaves it") {
    CHECK (audioBandRange (0, 1) == std::pair (0, 1));
    // 1326866242's operator names start 4 and end 1, WE samples bands 1 to 4
    CHECK (audioBandRange (4, 1) == std::pair (1, 4));
    CHECK (audioBandRange (0, 16) == std::pair (0, 15));
    // compared as unsigned: a negative index is above 15
    CHECK (audioBandRange (-1, 3) == std::pair (3, 15));
    CHECK (audioBandRange (15, 15) == std::pair (15, 15));
}
