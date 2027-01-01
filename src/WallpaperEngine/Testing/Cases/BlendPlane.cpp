#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Editor/BlendPlane.h"

using namespace WallpaperEngine::Editor;
using json = nlohmann::json;

namespace {
json parameter (double low, double high, double value) {
    return { { "minimum", low }, { "maximum", high }, { "default", value } };
}
}

TEST_CASE ("A blend parameter's range is usable whatever the file says", "[editor][blend]") {
    CHECK (blendRange (json ()).maximum == 1.0);
    CHECK (blendRange (parameter (3, -1, 0)).minimum == -1.0);
    CHECK (blendRange (parameter (2, 2, 2)).maximum == 3.0);
    CHECK (blendDefault (parameter (1, 2, 0)) == 1.0);
    CHECK (blendRange (parameter (-1, 1, 0)).share (0.5) == 0.75);
    CHECK (blendRange (parameter (-1, 1, 0)).share (7) == 1.0);
    CHECK (blendRange (parameter (-1, 1, 0)).at (-3) == -1.0);
}

TEST_CASE ("A dragged blend sample sticks to zero and goes to quarters with Shift", "[editor][blend]") {
    const BlendRange range { -1.0, 1.0 };

    CHECK (blendSnap (0.009, range, false) == 0.0);
    CHECK (blendSnap (0.011, range, false) == static_cast<double> (0.011f));
    CHECK (blendSnap (0.4, range, true) == 0.5);
    CHECK (blendSnap (-0.375, range, true) == -0.25);
    // only quarters inside the range, and none is no grid
    CHECK (blendSnap (0.9, { 0.1, 0.9 }, true) == 0.75);
    CHECK (blendSnap (0.1, { 0.1, 0.9 }, true) == 0.25);
    CHECK (blendSnap (0.15, { 0.1, 0.2 }, true) == static_cast<double> (0.15f));
    CHECK (blendSnap (0.001, { 0.0, 0.1 }, false) == static_cast<double> (0.001f));
}

TEST_CASE ("A new blend sample goes where none is", "[editor][blend]") {
    const json x = parameter (0, 1, 0), y = parameter (-1, 1, 0);
    std::vector<double> line;

    for (const double expected : { 0.0, 1.0, 0.5, 0.25, 0.75, 0.125 }) {
	const double value = freeThreshold (x, line);

	CHECK (value == expected);
	line.push_back (value);
    }

    std::vector<BlendPlace> plane;

    // the default is an end of x, so three of the seven places are the same as others
    for (const BlendPlace& expected :
	 std::vector<BlendPlace> { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { 0.25, -1 }, { 0.5, -1 } }) {
	const BlendPlace place = freeBlendPlace (x, y, plane);

	CHECK (place == expected);
	plane.push_back (place);
    }
}

// speed -1..2 and turn 0..1 in the window of WE 2.9.74, sample by sample
TEST_CASE ("New blend samples take the places WE's window picks", "[editor][blend]") {
    const json x = parameter (-1, 2, 0.3), y = parameter (0, 1, 0.5);
    std::vector<BlendPlace> plane;

    for (const auto& [first, second] : std::vector<std::pair<float, float>> { { 0.3f, 0.5f },
									      { 2.0f, 0.5f },
									      { 0.3f, 1.0f },
									      { -1.0f, 0.5f },
									      { 0.3f, 0.0f },
									      { 2.0f, 1.0f },
									      { -1.0f, 0.0f },
									      { -0.25f, 0.0f },
									      { 0.5f, 0.0f },
									      { 1.25f, 0.0f } }) {
	const BlendPlace place = freeBlendPlace (x, y, plane);

	CHECK (place == BlendPlace { first, second });
	plane.push_back (place);
    }
}
