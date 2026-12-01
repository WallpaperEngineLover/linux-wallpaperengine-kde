#include <algorithm>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Render/Objects/Effects/EffectBounds.h"

using namespace WallpaperEngine::Render::Objects::Effects::EffectBounds;

namespace {
std::vector<uint8_t> blank (int width, int height) {
    return std::vector<uint8_t> (static_cast<size_t> (width) * height);
}

bool covers (const std::vector<Rect>& rects, int x, int y) {
    return std::ranges::any_of (rects, [&] (const Rect& rect) {
	return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
    });
}

long area (const std::vector<Rect>& rects) {
    long total = 0;

    for (const auto& rect : rects) {
	total += static_cast<long> (rect.width) * rect.height;
    }

    return total;
}
}

TEST_CASE ("The tiles of a mask that have a non-zero texel") {
    auto mask = blank (128, 64);

    SECTION ("a mask of zeros has none") { CHECK (scanMask (mask, 128, 64, 32).empty ()); }

    SECTION ("one texel marks its tile") {
	mask[40 * 128 + 70] = 1;
	const auto map = scanMask (mask, 128, 64, 32);

	REQUIRE (map.tilesX == 4);
	REQUIRE (map.tilesY == 2);
	CHECK (map.occupied == std::vector<uint8_t> { 0, 0, 0, 0, 0, 0, 1, 0 });
    }

    SECTION ("a box covers every tile it touches") {
	for (int y = 20; y < 40; y++) {
	    for (int x = 30; x < 100; x++) {
		mask[static_cast<size_t> (y * 128 + x)] = 255;
	    }
	}

	const auto map = scanMask (mask, 128, 64, 32);

	CHECK (map.occupied == std::vector<uint8_t> { 1, 1, 1, 1, 1, 1, 1, 1 });
    }

    SECTION ("a mask that is shorter than it says counts as set everywhere") {
	const auto map = scanMask (std::span (mask).first (10), 128, 64, 32);

	CHECK (std::ranges::all_of (map.occupied, [] (uint8_t tile) { return tile == 1; }));
    }

    SECTION ("sizes that are not a multiple of the tile") {
	auto odd = blank (50, 20);
	odd[19 * 50 + 49] = 3;
	const auto map = scanMask (odd, 50, 20, 32);

	REQUIRE (map.tilesX == 2);
	REQUIRE (map.tilesY == 1);
	CHECK (map.occupied == std::vector<uint8_t> { 0, 1 });
    }
}

TEST_CASE ("Where a pass has to draw") {
    const glm::vec2 maskSize (640.0f, 320.0f);
    const glm::ivec2 target (1280, 640);
    auto mask = blank (640, 320);

    SECTION ("an empty mask draws nothing") {
	CHECK (regionsFor (scanMask (mask, 640, 320), maskSize, 0.0f, target).empty ());
    }

    SECTION ("a texel is drawn with its surroundings and nothing far away") {
	mask[160 * 640 + 320] = 9;
	const auto rects = regionsFor (scanMask (mask, 640, 320), maskSize, 0.0f, target);

	CHECK (covers (rects, 640, 320));
	CHECK (covers (rects, 640 + 3, 320 + 3));
	CHECK (covers (rects, 640 - 3, 320 - 3));
	CHECK_FALSE (covers (rects, 640 + 200, 320));
	CHECK_FALSE (covers (rects, 640, 320 + 200));
	CHECK_FALSE (covers (rects, 10, 10));
	CHECK (area (rects) < 200 * 200);
    }

    SECTION ("two far apart boxes are two pieces, not their bounding box") {
	mask[100 * 640 + 100] = 1;
	mask[250 * 640 + 500] = 1;
	const auto rects = regionsFor (scanMask (mask, 640, 320), maskSize, 0.0f, target);

	CHECK (rects.size () == 2);
	CHECK (covers (rects, 200, 200));
	CHECK (covers (rects, 1000, 500));
	CHECK_FALSE (covers (rects, 640, 320));
    }

    SECTION ("the reach widens the pieces") {
	mask[160 * 640 + 320] = 9;
	const auto map = scanMask (mask, 640, 320);
	const auto plain = regionsFor (map, maskSize, 0.0f, target);
	const auto reached = regionsFor (map, maskSize, 0.05f, target);

	CHECK_FALSE (covers (plain, 640 + 140, 320));
	CHECK_FALSE (covers (plain, 640 - 120, 320));
	CHECK (covers (reached, 640 + 140, 320));
	CHECK (covers (reached, 640 - 120, 320));
	CHECK (area (reached) > area (plain));
    }

    SECTION ("what is near wraps around the edges") {
	mask[160 * 640 + 639] = 9;
	const auto rects = regionsFor (scanMask (mask, 640, 320), maskSize, 0.0f, target);

	CHECK (covers (rects, 1279, 320));
	CHECK (covers (rects, 0, 320));
	CHECK (covers (rects, 2, 320));
    }

    SECTION ("most of the layer is the whole layer") {
	for (int y = 0; y < 320; y++) {
	    for (int x = 0; x < 600; x++) {
		mask[static_cast<size_t> (y) * 640 + x] = 1;
	    }
	}

	const auto rects = regionsFor (scanMask (mask, 640, 320), maskSize, 0.0f, target);

	REQUIRE (rects.size () == 1);
	CHECK (rects[0].x == 0);
	CHECK (rects[0].y == 0);
	CHECK (rects[0].width == 1280);
	CHECK (rects[0].height == 640);
    }

    SECTION ("the pieces stay on the target") {
	mask[319 * 640 + 320] = 1;
	mask[0 * 640 + 320] = 1;

	for (const auto& rect : regionsFor (scanMask (mask, 640, 320), maskSize, 0.02f, target)) {
	    CHECK (rect.x >= 0);
	    CHECK (rect.y >= 0);
	    CHECK (rect.x + rect.width <= 1280);
	    CHECK (rect.y + rect.height <= 640);
	}
    }

    SECTION ("rows with the same runs are one rectangle") {
	for (int y = 100; y < 200; y++) {
	    for (int x = 100; x < 150; x++) {
		mask[static_cast<size_t> (y) * 640 + x] = 1;
	    }
	}

	CHECK (regionsFor (scanMask (mask, 640, 320), maskSize, 0.0f, target).size () == 1);
    }
}

TEST_CASE ("The reach of a shake") {
    CHECK (reachOf (Reach::None, 0.3f) == 0.0f);
    CHECK (reachOf (Reach::ShakeAmplitude, 0.1f) > 0.01f);
    CHECK (reachOf (Reach::ShakeAmplitude, 0.1f) < 0.011f);
}

TEST_CASE ("Only the shipped shaders have a rule") {
    CHECK (findRule (0x0eb29c3d2882f1ebULL, 0x313f7f4033a6ded3ULL) != nullptr);
    CHECK (findRule (0x0eb29c3d2882f1ebULL, 0x4681214dca542252ULL) == nullptr);
    CHECK (findRule (0, 0) == nullptr);

    const auto* shake = findRule (0x0eb29c3d2882f1ebULL, 0x313f7f4033a6ded3ULL);

    REQUIRE (shake != nullptr);
    CHECK (shake->maskSlot == 3);
    CHECK (shake->reach == Reach::ShakeAmplitude);
}
