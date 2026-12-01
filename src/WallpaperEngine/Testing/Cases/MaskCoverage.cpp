#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <random>
#include <vector>

#include "WallpaperEngine/Editor/MaskCoverage.h"

using WallpaperEngine::Editor::MaskCoverage;
using WallpaperEngine::Editor::MaskPicture;

namespace {
bool scanned (const MaskPicture& picture, int x0, int x1, int y0, int y1) {
    for (int x = std::max (0, x0); x < std::min (picture.width, x1); x++) {
	for (int y = std::max (0, y0); y < std::min (picture.height, y1); y++) {
	    if (picture.rgba[(static_cast<size_t> (y) * picture.width + x) * 4] > 5) {
		return true;
	    }
	}
    }

    return false;
}

MaskPicture sparse (int width, int height, double fill, std::mt19937& random) {
    MaskPicture picture;
    std::uniform_real_distribution<double> chance (0.0, 1.0);
    std::uniform_int_distribution<int> level (0, 12);

    picture.width = width;
    picture.height = height;
    picture.rgba.assign (static_cast<size_t> (width) * height * 4, 0);

    for (size_t i = 0; i < static_cast<size_t> (width) * height; i++) {
	picture.rgba[i * 4] = chance (random) < fill ? static_cast<uint8_t> (level (random)) : 0;
    }

    return picture;
}
}

TEST_CASE ("the coverage table answers like a scan of the rectangle", "[editor]") {
    std::mt19937 random (5);

    for (const double fill : { 0.0, 0.001, 0.02, 0.5 }) {
	const MaskPicture picture = sparse (37, 23, fill, random);
	const MaskCoverage table (picture);
	const MaskCoverage direct (picture, 0);
	std::uniform_int_distribution<int> at (-10, 50);

	for (int round = 0; round < 3000; round++) {
	    const int x0 = at (random), x1 = at (random), y0 = at (random), y1 = at (random);
	    const bool expected = scanned (picture, x0, x1, y0, y1);

	    REQUIRE (table.anySet (x0, x1, y0, y1) == expected);
	    REQUIRE (direct.anySet (x0, x1, y0, y1) == expected);
	}
    }
}

TEST_CASE ("a picture with less pixel data than its size has no set pixel past the data", "[editor]") {
    MaskPicture picture;

    picture.width = 4;
    picture.height = 4;
    picture.rgba.assign (4 * 2 * 4, 0);
    picture.rgba[(1 * 4 + 1) * 4] = 200;

    const MaskCoverage table (picture);

    CHECK (table.anySet (0, 4, 0, 4));
    CHECK (table.anySet (1, 2, 1, 2));
    CHECK_FALSE (table.anySet (0, 4, 2, 4));
}
