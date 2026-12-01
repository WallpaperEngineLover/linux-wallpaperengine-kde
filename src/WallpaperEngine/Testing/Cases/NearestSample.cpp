#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

#include "WallpaperEngine/Editor/NearestSample.h"

using WallpaperEngine::Editor::NearestSample;

namespace {
size_t scanned (const std::vector<std::array<float, 3>>& points, float x, float y, float z) {
    size_t best = 0;
    float bestDistance = 3.4e38f;

    for (size_t i = 0; i < points.size (); i++) {
	const float dx = points[i][0] - x, dy = points[i][1] - y;
	const float dz = points[i][2] - z;
	const float distance = (dx * dx + dy * dy) + dz * dz;

	if (distance < bestDistance) {
	    bestDistance = distance;
	    best = i;
	}
    }

    return best;
}

void agree (const std::vector<std::array<float, 3>>& points, std::mt19937& random, float spread, int queries) {
    const NearestSample grid (points);
    std::uniform_real_distribution<float> where (-spread * 1.5f, spread * 1.5f);

    for (int q = 0; q < queries; q++) {
	const float x = where (random), y = where (random), z = where (random) * 0.1f;

	REQUIRE (grid.nearest (x, y, z) == scanned (points, x, y, z));
    }
}
}

TEST_CASE ("the grid picks the sample a scan picks", "[editor]") {
    std::mt19937 random (7);
    std::uniform_real_distribution<float> spread (-100.0f, 100.0f);

    for (const size_t count : { 1u, 63u, 64u, 300u, 4000u }) {
	std::vector<std::array<float, 3>> points;

	points.reserve (count);
	for (size_t i = 0; i < count; i++) {
	    points.push_back ({ spread (random), spread (random), spread (random) * 0.05f });
	}

	agree (points, random, 100.0f, 400);
    }
}

TEST_CASE ("the grid keeps the first of equally near samples", "[editor]") {
    std::mt19937 random (11);
    std::vector<std::array<float, 3>> points;

    for (int copy = 0; copy < 3; copy++) {
	for (int x = 0; x < 20; x++) {
	    for (int y = 0; y < 20; y++) {
		points.push_back ({ static_cast<float> (x), static_cast<float> (y), 0.0f });
	    }
	}
    }

    const NearestSample grid (points);

    for (int x = 0; x < 20; x++) {
	for (int y = 0; y < 20; y++) {
	    REQUIRE (
		grid.nearest (static_cast<float> (x), static_cast<float> (y), 0.0f)
		== scanned (points, static_cast<float> (x), static_cast<float> (y), 0.0f)
	    );
	    REQUIRE (grid.nearest (x + 0.5f, y + 0.5f, 0.0f) == scanned (points, x + 0.5f, y + 0.5f, 0.0f));
	}
    }

    agree (points, random, 20.0f, 400);
}

TEST_CASE ("the grid copes with a line, a cluster and queries far away", "[editor]") {
    std::mt19937 random (3);
    std::vector<std::array<float, 3>> line;
    std::vector<std::array<float, 3>> cluster;
    std::uniform_real_distribution<float> small (-0.001f, 0.001f);

    for (int i = 0; i < 500; i++) {
	line.push_back ({ static_cast<float> (i) * 2.0f, 5.0f, static_cast<float> (i % 7) });
	cluster.push_back ({ 1000.0f + small (random), 1000.0f + small (random), 0.0f });
    }

    agree (line, random, 1000.0f, 300);
    agree (cluster, random, 2000.0f, 300);

    const NearestSample grid (line);

    CHECK (grid.nearest (1.0e30f, -1.0e30f, 0.0f) == scanned (line, 1.0e30f, -1.0e30f, 0.0f));

    std::vector<std::array<float, 3>> longLine;

    longLine.reserve (5000);
    for (int i = 0; i < 5000; i++) {
	longLine.push_back ({ static_cast<float> (i) * 0.5f, 0.0f, 0.0f });
    }

    const NearestSample far (longLine);

    for (const float x : { -5.0e5f, 1.0e6f, 2.0e3f, 1250.25f }) {
	for (const float y : { -3.0e4f, 0.0f, 7.5f }) {
	    CHECK (far.nearest (x, y, 0.0f) == scanned (longLine, x, y, 0.0f));
	}
    }
}

TEST_CASE ("a sample that is not a number never wins", "[editor]") {
    std::vector<std::array<float, 3>> points;

    points.reserve (100);
    for (int i = 0; i < 100; i++) {
	points.push_back ({ static_cast<float> (i), static_cast<float> (i), 0.0f });
    }

    points[10][0] = std::numeric_limits<float>::quiet_NaN ();
    points[11][1] = std::numeric_limits<float>::infinity ();

    const NearestSample grid (points);

    CHECK (grid.nearest (10.0f, 10.0f, 0.0f) == scanned (points, 10.0f, 10.0f, 0.0f));
    CHECK (grid.nearest (11.0f, 11.0f, 0.0f) == scanned (points, 11.0f, 11.0f, 0.0f));
    CHECK (grid.nearest (std::numeric_limits<float>::quiet_NaN (), 0.0f, 0.0f) == 0);
}
