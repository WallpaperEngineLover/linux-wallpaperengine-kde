#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

#include "WallpaperEngine/Editor/FogGround.h"
#include "WallpaperEngine/Editor/FogSurface.h"
#include "WallpaperEngine/Editor/GroundMesh.h"
#include "WallpaperEngine/Editor/SweepTriangulation.h"

using namespace WallpaperEngine::Editor;

namespace {
TextureImage picture (int width, int height, const auto& depthAt) {
    TextureImage made { width, height, {} };

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    const auto depth = static_cast<uint8_t> (depthAt (x, y));

	    made.rgba.insert (made.rgba.end (), { depth, depth, depth, 255 });
	}
    }

    return made;
}

double areaOf (const auto& points, const auto& face) {
    const auto &a = points[face[0]], &b = points[face[1]], &c = points[face[2]];

    const auto side = [&a] (const auto& to, size_t axis) { return static_cast<double> (to[axis]) - a[axis]; };

    return std::abs (side (b, 0) * side (c, 1) - side (b, 1) * side (c, 0)) * 0.5;
}
}

TEST_CASE ("a square with a hole is triangulated around it", "[editor]") {
    const std::vector<std::array<double, 2>> points { { 0, 0 }, { 9, 0 }, { 9, 9 }, { 0, 9 },
						      { 3, 3 }, { 3, 6 }, { 6, 6 }, { 6, 3 } };
    std::vector<std::array<int, 3>> triangles;

    REQUIRE (sweepTriangulation (points, { 4, 8 }, triangles));
    CHECK (triangles.size () == 8);

    double area = 0.0;

    for (const auto& triangle : triangles) {
	area += areaOf (points, triangle);
    }

    CHECK (std::abs (area - 72.0) < 1e-9);
}

TEST_CASE ("rain falls on everything that is near enough", "[editor]") {
    const auto near = GroundMesh::forWeather (picture (64, 48, [] (int, int) { return 128; }));
    double area = 0.0;

    for (const auto& triangle : near.triangles) {
	area += areaOf (near.samples, triangle);
    }

    CHECK (area == 65535.0 * 65535.0);
    CHECK (std::ranges::all_of (near.samples, [] (const auto& sample) { return sample[2] == 128; }));
    CHECK (
	GroundMesh::asScript ({ { { 0, 0, 9 }, { 0, 65535, 9 }, { 65535, 0, 9 } }, { { 0, 1, 2 } } })
	== "const samples = [0,0,9,0,65535,9,65535,0,9];\nconst triangles = [0,1,2];\n"
    );
}

TEST_CASE ("the fog leaves out what stands on the floor", "[editor]") {
    const auto depthAt = [] (int x, int y) {
	const int floor = y > 80 ? 20 + (y - 80) * 2 : 10;

	return x > 130 && x < 180 && y > 60 && y < 140 ? 200 : floor;
    };
    const auto ground = FogGround::mesh (picture (320, 180, depthAt), 320, 180, 50.0);

    REQUIRE_FALSE (ground.triangles.empty ());
    CHECK (ground.samples.size () == ground.edgeDistances.size ());

    for (const auto& face : ground.triangles) {
	const auto &a = ground.samples[face[0]], &b = ground.samples[face[1]], &c = ground.samples[face[2]];
	const double x = (a[0] + b[0] + c[0]) / 3 / 65535 * 320, y = (a[1] + b[1] + c[1]) / 3 / 65535 * 180;

	CHECK_FALSE ((x > 135 && x < 175 && y > 85 && y < 135));
	CHECK (y > 75);
    }
}

TEST_CASE ("the fog's lists are written as short as they can be", "[editor]") {
    const FogGround::Mesh mesh { { { 0.5, 65535.0, 1.0 / 3.0 } }, { { 0, 0, 0 } }, { 0 }, { 0.1f } };

    CHECK (
	FogGround::asScript (mesh)
	== "const samples = [0.5,65535,0.3333333333333333];\nconst triangles = [0,0,0];\nconst sliverFaces = [0];\n"
	   "const edgeDistances = [0.1];\n"
    );
    CHECK (
	FogGround::asScript ({})
	== "const samples = [];\nconst triangles = [];\nconst sliverFaces = [];\nconst edgeDistances = [];\n"
    );
}

TEST_CASE ("points of two outlines that nearly touch become one", "[editor]") {
    FogSurface::Surface surface { { { 1000, 1000, 50 },
				    { 1000, 9000, 50 },
				    { 9000, 9000, 50 },
				    { 9100, 9000, 54 },
				    { 17000, 1000, 54 },
				    { 17000, 9000, 54 } },
				  { 0, 1, 2, 3, 5, 4 } };

    FogSurface::weld (surface, 1.0);
    CHECK (surface.corners[2] == surface.corners[3]);
    CHECK (surface.points[2].z == 52.0);
}
