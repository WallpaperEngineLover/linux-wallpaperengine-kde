#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "WallpaperEngine/Editor/PuppetDepth.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <utility>

#include "WallpaperEngine/Data/Utils/FileIo.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"

using namespace WallpaperEngine::Editor;
using Catch::Matchers::WithinAbs;

namespace {
DepthBrush hard (float x, float y) {
    DepthBrush brush;

    brush.x = x;
    brush.y = y;
    brush.size = 40;
    brush.hardness = 1.0f;
    brush.opacity = 1.0f;
    brush.extent = 1000;

    return brush;
}
}

TEST_CASE ("a raise dab lifts the vertices under the brush by 0.075 percent of the picture size", "[editor]") {
    std::vector<float> depth (3, 0.0f);
    const std::vector<std::array<float, 2>> at = { { 0, 0 }, { 10, 0 }, { 30, 0 } };

    paintDepthDab (depth, at, DepthBrushType::Raise, hard (0, 0));

    CHECK_THAT (depth[0], WithinAbs (0.75, 1e-6));
    CHECK_THAT (depth[1], WithinAbs (0.75, 1e-6));
    CHECK (depth[2] == 0.0f);

    paintDepthDab (depth, at, DepthBrushType::Lower, hard (0, 0));
    CHECK_THAT (depth[0], WithinAbs (0.0, 1e-6));

    paintDepthDab (depth, at, DepthBrushType::Lower, hard (0, 0));
    CHECK_THAT (depth[0], WithinAbs (-0.75, 1e-6));
}

TEST_CASE ("the depth brush falls off smoothly with the opacity and the hardness", "[editor]") {
    std::vector<float> depth (2, 0.0f);
    const std::vector<std::array<float, 2>> at = { { 0, 0 }, { 15, 0 } };
    DepthBrush soft = hard (0, 0);

    soft.hardness = 0.5f;
    soft.opacity = 0.5f;
    paintDepthDab (depth, at, DepthBrushType::Raise, soft);

    CHECK_THAT (depth[0], WithinAbs (0.375, 1e-5));
    CHECK_THAT (depth[1], WithinAbs (0.84375 * 0.375, 1e-5));
}

TEST_CASE ("flatten moves the depth toward zero and stops there", "[editor]") {
    std::vector<float> depth = { 0.5f, -0.5f, 3.0f };
    const std::vector<std::array<float, 2>> at = { { 0, 0 }, { 1, 0 }, { 2, 0 } };

    paintDepthDab (depth, at, DepthBrushType::Flatten, hard (0, 0));

    CHECK_THAT (depth[0], WithinAbs (0.0, 1e-6));
    CHECK_THAT (depth[1], WithinAbs (0.0, 1e-6));
    CHECK_THAT (depth[2], WithinAbs (2.25, 1e-6));
}

TEST_CASE ("smooth moves every vertex in range toward their weighted average", "[editor]") {
    std::vector<float> depth = { 0.0f, 10.0f, 99.0f };
    const std::vector<std::array<float, 2>> at = { { 0, 0 }, { 5, 0 }, { 100, 0 } };

    paintDepthDab (depth, at, DepthBrushType::Smooth, hard (0, 0));

    CHECK_THAT (depth[0], WithinAbs (5.0, 1e-5));
    CHECK_THAT (depth[1], WithinAbs (5.0, 1e-5));
    CHECK (depth[2] == 99.0f);
}

TEST_CASE ("the depth samples are written as the editor writes them", "[editor]") {
    const auto samples = depthSamples ({ { 1.5f, -2.0f }, { 0, 0 } }, { 0.25f, 3.0f }, 1.5);

    REQUIRE (samples["values"].size () == 2);
    CHECK (samples["values"][0] == "1.50000 -2.00000 0.25000");
    CHECK (samples["values"][1] == "0.00000 0.00000 3.00000");
    CHECK (samples["extrusionscale"] == 1.5);
}

TEST_CASE ("importing a grey picture lifts a vertex by its grey as a share of the picture size", "[editor]") {
    std::vector<uint8_t> grey = { 0, 0, 255, 255, 0, 0, 255, 255 };
    const auto depth = depthFromGrey ({ { 1.0f, 0.0f }, { -1.0f, 0.0f }, { 100.0f, 0.0f } }, grey, 4, 2);

    CHECK_THAT (depth[0], WithinAbs (6 * 0.05, 1e-6));
    CHECK (depth[1] == 0.0f);
    CHECK (depth[2] == 0.0f);
}

TEST_CASE ("exporting the depth draws the mesh as grey and importing it again gives the depth back", "[editor]") {
    const std::vector<std::array<float, 2>> at = { { -10, 5 }, { 10, 5 }, { -10, -5 }, { 10, -5 } };
    const std::vector<std::array<uint32_t, 3>> faces = { { 0, 1, 2 }, { 1, 3, 2 } };
    const std::vector<float> depth = { 0.75f, 0.75f, 0.75f, 0.75f };
    const auto grey = depthToGrey (at, faces, depth, 20, 10);

    REQUIRE (grey.size () == 200);

    for (const uint8_t value : grey) {
	CHECK (std::abs (static_cast<int> (value) - 128) <= 1);
    }

    const auto ramp = depthToGrey (at, faces, { -1.0f, 1.5f, -1.0f, 1.5f }, 20, 10);

    CHECK (ramp[5 * 20 + 0] == 0);
    CHECK (ramp[5 * 20 + 19] > 230);

    const auto back = depthFromGrey (at, grey, 20, 10);

    CHECK_THAT (back[0], WithinAbs (0.75, 0.01));
}

TEST_CASE ("pixels outside the mesh stay black in the exported depth", "[editor]") {
    const auto grey = depthToGrey ({ { -2, 2 }, { 2, 2 }, { 0, -2 } }, { { 0, 1, 2 } }, { 1.5f, 1.5f, 1.5f }, 20, 10);

    CHECK (grey[0] == 0);
    CHECK (grey[5 * 20 + 10] > 250);
}

// one click of the real editor's Raise brush (size 40, hardness 50, opacity 100, a 512 x 512 layer) on a flat mesh: the
// vertices it raised, captured in the Windows VM (tbr project, 2026-11-27); the click's centre was fitted at (0, 0.572)
TEST_CASE ("a raise dab matches a click of the real editor's brush", "[editor]") {
    const std::vector<std::pair<std::array<float, 2>, float>> real
	= { { { -25.25117, 10.69968 }, 0.04077 },  { { -19.96001, -6.63651 }, 0.31396 },
	    { { -12.16667, 6.08334 }, 0.71037 },   { { -6.97751, 21.05066 }, 0.29072 },
	    { { 19.0155, -20.9025 }, 0.00954 },    { { 29.44968, -3.84335 }, 0.00028 },
	    { { -19.94151, -19.56799 }, 0.01495 }, { { 3.50351, 12.151 }, 0.74445 },
	    { { 6.07935, -3.06552 }, 0.768 },      { { 19.11752, 11.707 }, 0.26352 },
	    { { -6.94034, -4.85098 }, 0.768 },     { { -20.0435, 12.7355 }, 0.19341 },
	    { { -4.3645, -20.06749 }, 0.32109 },   { { 6.0885, 29.36584 }, 0.00184 },
	    { { 19.099, -1.28 }, 0.43063 },        { { 11.25, -14.08333 }, 0.4711 } };
    std::vector<std::array<float, 2>> at;
    std::vector<float> depth (real.size (), 0.0f);

    at.reserve (real.size ());
    for (const auto& [position, value] : real) {
	at.push_back (position);
    }

    DepthBrush brush;

    brush.x = 0.0f;
    brush.y = 0.572f;
    brush.size = 40;
    brush.hardness = 0.5f;
    brush.opacity = 1.0f;
    brush.extent = 1024;
    paintDepthDab (depth, at, DepthBrushType::Raise, brush);

    for (size_t i = 0; i < real.size (); i++) {
	CHECK_THAT (depth[i], WithinAbs (real[i].second, 1e-4));
    }
}

// a click of each of the other three brushes of the real editor (same size, hardness, opacity and place as above) on a
// mesh painted with a pattern of -3 .. 6: the vertices in range (x, y, depth before, after Lower, after Flatten, after
// Smooth), captured in the Windows VM on 2026-11-27 (the five decimals of the file and the fitted click centre give up
// to 2e-4)
TEST_CASE ("lower, flatten and smooth dabs match clicks of the real editor's brushes", "[editor]") {
    struct Row {
	std::array<float, 2> at;
	float before, lower, flatten, smooth;
    };
    const std::vector<Row> rows = { { { -25.25117, 10.69968 }, 6.25, 6.20923, 6.20923, 6.01419 },
				    { { -19.96001, -6.63651 }, 3.25, 2.93604, 2.93604, 2.66054 },
				    { { -12.16667, 6.08334 }, 0.25, -0.46037, 0.0, 1.69117 },
				    { { -6.97751, 21.05066 }, -0.75, -1.04072, -0.45928, 0.21833 },
				    { { 19.0155, -20.9025 }, 3.25, 3.24046, 3.24046, 3.23209 },
				    { { 29.44968, -3.84335 }, 1.25, 1.24972, 1.24972, 1.2502 },
				    { { -19.94151, -19.56799 }, 6.25, 6.23505, 6.23505, 6.16356 },
				    { { 3.50351, 12.151 }, -0.75, -1.49445, -0.00555, 1.72963 },
				    { { 6.07935, -3.06552 }, 6.25, 5.482, 5.482, 1.80809 },
				    { { 19.11752, 11.707 }, 3.25, 2.98648, 2.98648, 2.75524 },
				    { { -6.94034, -4.85098 }, 0.25, -0.518, 0.0, 1.80809 },
				    { { -20.0435, 12.7355 }, 1.25, 1.05659, 1.05659, 1.39055 },
				    { { -4.3645, -20.06749 }, -1.75, -2.07109, -1.42891, -0.26242 },
				    { { 6.0885, 29.36584 }, 5.25, 5.24816, 5.24816, 5.24177 },
				    { { 19.099, -1.28 }, 5.25, 4.81937, 4.81937, 3.32006 },
				    { { 11.25, -14.08333 }, 2.25, 1.7789, 1.7789, 1.97892 } };
    std::vector<std::array<float, 2>> at;
    DepthBrush brush;

    at.reserve (rows.size ());
    for (const auto& row : rows) {
	at.push_back (row.at);
    }

    brush.x = 0.0f;
    brush.y = 0.572f;
    brush.size = 40;
    brush.hardness = 0.5f;
    brush.opacity = 1.0f;
    brush.extent = 1024;

    for (const auto& [type, member] : { std::pair<DepthBrushType, float Row::*> { DepthBrushType::Lower, &Row::lower },
					{ DepthBrushType::Flatten, &Row::flatten },
					{ DepthBrushType::Smooth, &Row::smooth } }) {
	std::vector<float> depth;

	depth.reserve (rows.size ());
	for (const auto& row : rows) {
	    depth.push_back (row.before);
	}

	paintDepthDab (depth, at, type, brush);

	for (size_t i = 0; i < rows.size (); i++) {
	    CHECK_THAT (depth[i], WithinAbs (rows[i].*member, 3e-4));
	}
    }
}

// Import depth of the real editor (Windows VM, tbr project, 2026-11-27) with a 512 x 512 picture whose grey is x mod
// 256: the vertices it read (x, y, the depth written) every sixth of 216; it samples the pixel the position falls in
// (floor), not the nearest one
TEST_CASE ("the depth import samples the pixel a vertex falls in like the real editor", "[editor]") {
    const std::vector<std::pair<std::array<float, 2>, float>> real
	= { { { -7.36566, -121.758 }, 49.79451 },    { { -23.95416, -146.87384 }, 46.58196 },
	    { { 113.13333, 127.73331 }, 22.68863 },  { { 79.7688, 99.14038 }, 15.86196 },
	    { { 141.23599, 102.21201 }, 28.31059 },  { { -47.25539, 99.51779 }, 41.76314 },
	    { { -3.19656, 89.56412 }, 50.59764 },    { { -92.30119, 99.8624 }, 32.72784 },
	    { { -145.96634, 142.93567 }, 22.08628 }, { { -86.91566, 112.66904 }, 33.93255 },
	    { { -61.89726, 125.37552 }, 38.95216 },  { { -94.45053, 125.56442 }, 32.32627 },
	    { { 141.11758, 133.36081 }, 28.31059 },  { { -19.96001, -6.63651 }, 47.3851 },
	    { { -19.821, -64.80301 }, 47.3851 },     { { -20.08049, 38.59851 }, 47.18431 },
	    { { 11.33334, 44.41666 }, 2.20863 },     { { 20.34799, 114.302 }, 4.01569 },
	    { { 62.79892, 88.60214 }, 12.44863 },    { { -20.06201, 25.66699 }, 47.18431 },
	    { { 24.20483, -18.89417 }, 4.81882 },    { { 5.99582, -87.52318 }, 1.00392 },
	    { { 27.0, -156.0 }, 5.42118 },           { { 27.75565, -115.44501 }, 5.42118 },
	    { { -19.7655, -103.5975 }, 47.3851 },    { { 134.33334, 107.33334 }, 26.9051 },
	    { { 92.16959, 137.2308 }, 18.47216 },    { { 18.97849, -46.87651 }, 3.61412 },
	    { { 19.11752, 11.707 }, 3.8149 },        { { 6.0885, 29.36584 }, 1.20471 },
	    { { -18.41759, 99.22919 }, 47.58588 },   { { -0.6272, 137.88242 }, 51.2 },
	    { { -15.67879, 122.47562 }, 48.18824 },  { { 32.27359, 142.9808 }, 6.4251 },
	    { { -75.83379, 138.32657 }, 36.14117 },  { { -119.03, 101.59399 }, 27.30667 } };
    std::vector<uint8_t> grey (512 * 512);
    std::vector<std::array<float, 2>> at;

    for (size_t i = 0; i < grey.size (); i++) {
	grey[i] = static_cast<uint8_t> ((i % 512) % 256);
    }

    at.reserve (real.size ());
    for (const auto& [position, value] : real) {
	at.push_back (position);
    }

    const auto depth = depthFromGrey (at, grey, 512, 512);

    for (size_t i = 0; i < real.size (); i++) {
	CHECK_THAT (depth[i], WithinAbs (real[i].second, 2e-5));
    }
}

// not run by default: compares Export depth with a real editor's picture (files in LWE_REAL_EXPORT_DIR: puppet.json
// with the depth values, alpha.raw = the layer's alpha, expected.raw / expected_alpha.raw = the exported picture's grey
// and alpha)
TEST_CASE ("the depth export against the real editor's picture", "[.realexport]") {
    const char* folder = std::getenv ("LWE_REAL_EXPORT_DIR");

    REQUIRE (folder != nullptr);

    const auto read = [folder] (const char* name) {
	return WallpaperEngine::Data::Utils::readBytes (std::string (folder) + "/" + name);
    };
    std::ifstream puppetFile (std::string (folder) + "/puppet.json");
    const auto source = nlohmann::json::parse (puppetFile);
    const auto alpha = read ("alpha.raw");
    const auto expected = read ("expected.raw");
    const auto covered = read ("expected_alpha.raw");

    REQUIRE (alpha.size () == 512 * 512);
    REQUIRE (expected.size () == 512 * 512);

    const WallpaperEngine::Editor::PuppetPicture picture { 512, 512, alpha.data () };
    nlohmann::json puppet = source;

    puppet["puppet"].erase ("depth");
    puppet["puppet"].erase ("weights");

    const WallpaperEngine::Editor::PuppetWeightEditor mesh (puppet, picture);
    std::vector<float> depth;

    for (const auto& text : source["puppet"]["depth"]["values"]) {
	float x, y, z;

	std::sscanf (text.get<std::string> ().c_str (), "%f %f %f", &x, &y, &z);
	depth.push_back (z);
    }

    REQUIRE (depth.size () == mesh.points ().size ());

    std::vector<bool> drawn;
    const auto ours = depthToGrey (mesh.points (), mesh.faces (), depth, 512, 512, &drawn);
    size_t wrong = 0;
    size_t worst = 0;
    size_t inside = 0;

    size_t coverageWrong = 0;

    for (size_t i = 0; i < ours.size (); i++) {
	coverageWrong += (covered[i] != 0) != drawn[i] ? 1 : 0;

	if (covered[i] == 0) {
	    continue;
	}

	inside++;

	const size_t diff = ours[i] > expected[i] ? ours[i] - expected[i] : expected[i] - ours[i];

	wrong += diff > 0 ? 1 : 0;
	worst = std::max (worst, diff);
    }

    if (std::getenv ("LWE_REAL_EXPORT_DUMP") != nullptr) {
	std::ofstream (std::string (folder) + "/ours.raw", std::ios::binary)
	    .write (reinterpret_cast<const char*> (ours.data ()), static_cast<std::streamsize> (ours.size ()));
    }

    if (std::getenv ("LWE_REAL_EXPORT_DUMP") != nullptr) {
	std::ofstream mesh_out (std::string (folder) + "/mesh.txt");

	for (size_t i = 0; i < mesh.points ().size (); i++) {
	    mesh_out << "v " << mesh.points ()[i][0] << " " << mesh.points ()[i][1] << " " << depth[i] << "\n";
	}

	for (const auto& f : mesh.faces ()) {
	    mesh_out << "f " << f[0] << " " << f[1] << " " << f[2] << "\n";
	}
    }

    std::cout << "export depth: " << inside << " covered pixels, " << wrong << " differ, worst " << worst << std::endl;
    CHECK (coverageWrong == 0);
    CHECK (wrong * 100 < inside);
}

TEST_CASE ("an export with vertices far off the picture or not a number stays defined", "[editor]") {
    const float nan = std::numeric_limits<float>::quiet_NaN ();
    const std::vector<std::array<float, 2>> at = { { 1e30f, 0 }, { 0, nan }, { -1e30f, 1e30f }, { 2, 2 } };
    std::vector<bool> covered;
    const auto grey = depthToGrey (at, { { 0, 1, 2 }, { 1, 2, 3 } }, { 1.0f, nan, 5.0f, 1e30f }, 20, 10, &covered);

    CHECK (grey.size () == 200);
    CHECK (covered.size () == 200);
}
