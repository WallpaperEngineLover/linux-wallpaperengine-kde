#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "WallpaperEngine/Render/Objects/CoverRect.h"

using Catch::Matchers::WithinAbs;
using WallpaperEngine::Render::Objects::coverRect;

namespace {
void checkRect (const glm::vec4& rect, float u0, float v0, float u1, float v1) {
    CHECK_THAT (rect.x, WithinAbs (u0, 1e-6));
    CHECK_THAT (rect.y, WithinAbs (v0, 1e-6));
    CHECK_THAT (rect.z, WithinAbs (u1, 1e-6));
    CHECK_THAT (rect.w, WithinAbs (v1, 1e-6));
}
}

TEST_CASE ("A user image covers its layer and the overflow is cropped evenly") {
    const glm::vec2 whole (1.0f, 1.0f);

    SECTION ("a wide image loses its sides") { checkRect (coverRect (2.5f, 1.0f, whole), 0.3f, 0.0f, 0.7f, 1.0f); }

    SECTION ("a tall image loses its top and bottom") {
	checkRect (coverRect (0.5f, 1.0f, whole), 0.0f, 0.25f, 1.0f, 0.75f);
    }

    SECTION ("the same aspect shows all of it") {
	checkRect (coverRect (16.0f / 9.0f, 16.0f / 9.0f, whole), 0.0f, 0.0f, 1.0f, 1.0f);
    }

    SECTION ("a wide layer crops a square image from the top and bottom") {
	checkRect (coverRect (1.0f, 2.0f, whole), 0.0f, 0.25f, 1.0f, 0.75f);
    }

    SECTION ("the crop is centered") {
	const auto rect = coverRect (3.0f, 1.0f, whole);

	CHECK_THAT (rect.x + rect.z, WithinAbs (1.0f, 1e-6));
	CHECK_THAT (rect.y + rect.w, WithinAbs (1.0f, 1e-6));
    }

    SECTION ("a texture that fills part of its allocation scales the rectangle") {
	checkRect (coverRect (1.0f, 1.0f, glm::vec2 (0.5f, 0.25f)), 0.0f, 0.0f, 0.5f, 0.25f);

	checkRect (coverRect (0.5f, 1.0f, glm::vec2 (0.5f, 0.25f)), 0.0f, 0.0625f, 0.5f, 0.1875f);
    }
}
