#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Maths.h"

using WallpaperEngine::Maths::rayHitsBox;

TEST_CASE ("A ray meets a box in front of it or around it") {
    const glm::vec3 half (2.0f, 1.0f, 0.5f);
    const glm::vec3 forward (0.0f, 0.0f, -1.0f);

    CHECK (rayHitsBox ({ 1.9f, 0.9f, 5.0f }, forward, half) == Catch::Approx (4.5f));
    CHECK_FALSE (rayHitsBox ({ 2.1f, 0.0f, 5.0f }, forward, half).has_value ());
    CHECK_FALSE (rayHitsBox ({ 0.0f, 0.0f, -5.0f }, forward, half).has_value ());
    CHECK (rayHitsBox ({ 0.0f, 0.0f, 0.0f }, forward, half) == Catch::Approx (0.5f));
}
