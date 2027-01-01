#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "WallpaperEngine/Editor/PuppetDepth.h"
#include "WallpaperEngine/Editor/PuppetView.h"

using namespace WallpaperEngine::Editor;
using Catch::Matchers::WithinAbs;

TEST_CASE ("rotate is glm's: a quarter turn about y takes x to -z", "[editor]") {
    const Mat4 turned = rotate (Mat4 (), 1.5707963f, { 0, 2, 0 });
    const Vec3 moved = transformPoint (turned, { 1, 0, 0 });

    CHECK_THAT (moved[0], WithinAbs (0.0, 1e-6));
    CHECK_THAT (moved[2], WithinAbs (-1.0, 1e-6));
}

TEST_CASE ("the inverse of a view matrix gives the identity back", "[editor]") {
    Mat4 m = rotate (rotate (Mat4 (), 0.7f, { 1, 2, 3 }), -0.3f, { 0, 1, 0 });

    m.at (3, 0) = 12.0f;
    m.at (3, 1) = -4.0f;
    m.at (3, 2) = 3.0f;

    const Mat4 product = m * inverse (m);

    for (int column = 0; column < 4; column++) {
	for (int row = 0; row < 4; row++) {
	    CHECK_THAT (product.at (column, row), WithinAbs (column == row ? 1.0 : 0.0, 1e-5));
	}
    }
}

TEST_CASE ("an orbit turns the model about the screen's up axis, then its right axis", "[editor]") {
    PuppetView view;

    CHECK_FALSE (view.turned ());
    view.orbit (0.5f, 0.0f, view.view);

    const Vec3 moved = transformPoint (view.view, { 1, 0, 0 });

    CHECK_THAT (moved[0], WithinAbs (std::cos (0.5), 1e-6));
    CHECK_THAT (moved[2], WithinAbs (-std::sin (0.5), 1e-6));
    CHECK (view.turned ());

    view.reset ();
    CHECK_FALSE (view.turned ());
}

TEST_CASE ("a pan slides the model by half the layer height per unit of the pointer's move", "[editor]") {
    PuppetView view;

    view.layerHeight = 800.0f;
    view.pan (0.25f, 0.5f, view.view);
    CHECK_THAT (view.view.at (3, 0), WithinAbs (100.0, 1e-4));
    CHECK_THAT (view.view.at (3, 1), WithinAbs (-200.0, 1e-4));
    CHECK_THAT (view.view.at (3, 2), WithinAbs (0.0, 1e-4));

    view.pan (-0.25f, -0.5f, view.view);
    view.pan (0.5f, 0.0f, view.view);
    view.orbit (1.5707963f, 0.0f, view.view);
    CHECK_THAT (view.view.at (3, 0), WithinAbs (0.0, 1e-3));
    CHECK_THAT (view.view.at (3, 2), WithinAbs (-200.0, 1e-3));
}

TEST_CASE ("a pan across a model turned to face sideways refuses (the axes lie along the view)", "[editor]") {
    PuppetView view;

    view.orbit (1.5707963f, 0.0f, view.view);

    const Mat4 before = view.view;

    view.pan (1.0f, 0.0f, view.view);
    CHECK (view.view.v == before.v);
}

TEST_CASE ("the pick takes the triangle nearest the viewer", "[editor]") {
    const std::vector<Vec3> world
	= { { 0, 0, 1 }, { 10, 0, 1 }, { 0, 10, 1 }, { 0, 0, 5 }, { 10, 0, 5 }, { 0, 10, 5 } };
    const std::vector<std::array<uint32_t, 3>> faces = { { 0, 1, 2 }, { 3, 4, 5 } };

    const auto hit = pickMesh (world, faces, 2.0f, 2.0f);

    REQUIRE (hit);
    CHECK_THAT ((*hit)[2], WithinAbs (5.0, 1e-6));
    CHECK_FALSE (pickMesh (world, faces, 9.0f, 9.0f));
}

TEST_CASE ("a smudge drags the vertices under the brush along with the pointer", "[editor]") {
    std::vector<std::array<float, 2>> positions = { { 0, 0 }, { 5, 0 }, { 100, 0 } };
    std::vector<float> depth = { 0, 0, 0 };
    const Mat4 model;
    const auto world = worldPositions (model, positions, depth);
    DepthBrush brush;

    brush.size = 40;
    brush.hardness = 1.0f;
    brush.opacity = 1.0f;
    brush.extent = 2000;

    smudgeDepthDab (positions, depth, world, model, { 0, 0, 0 }, { 10, 4, 6 }, brush);

    CHECK_THAT (positions[0][0], WithinAbs (0.6, 1e-5));
    CHECK_THAT (positions[0][1], WithinAbs (0.24, 1e-5));
    CHECK_THAT (depth[0], WithinAbs (0.36, 1e-5));
    CHECK_THAT (positions[1][0], WithinAbs (5.6, 1e-5));
    CHECK (positions[2][0] == 100.0f);
    CHECK (depth[2] == 0.0f);
}

TEST_CASE ("a smudge in a turned view moves the vertices along the model's own axes", "[editor]") {
    std::vector<std::array<float, 2>> positions = { { 0, 0 } };
    std::vector<float> depth = { 0 };
    const Mat4 model = rotate (Mat4 (), 1.5707963f, { 0, 1, 0 });
    const auto world = worldPositions (model, positions, depth);
    DepthBrush brush;

    brush.size = 40;
    brush.hardness = 1.0f;
    brush.opacity = 1.0f;
    brush.extent = 2000;

    smudgeDepthDab (positions, depth, world, model, { 0, 0, 0 }, { 10, 0, 0 }, brush);

    CHECK_THAT (positions[0][0], WithinAbs (0.0, 1e-5));
    CHECK_THAT (depth[0], WithinAbs (0.6, 1e-5));
}

TEST_CASE (
    "the shading shader: a face looking at the viewer is 0.847 grey like the real editor's picture", "[editor]"
) {
    // the real editor's picture of a flat mesh blends to exactly pow (0.5 + 0.5 / sqrt (3), 0.7)
    CHECK_THAT (shadingGrey ({ 0, 0, 1 }), WithinAbs (0.847, 1e-3));
    CHECK_THAT (shadingGrey ({ 1, 1, 1 }), WithinAbs (1.0, 1e-5));
    CHECK_THAT (shadingGrey ({ -1, -1, -1 }), WithinAbs (0.0, 1e-5));
}

TEST_CASE ("vertex normals of a flat mesh look toward +z whatever the winding", "[editor]") {
    const std::vector<std::array<float, 2>> at = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
    const std::vector<std::array<uint32_t, 3>> faces = { { 0, 1, 2 }, { 1, 3, 2 } };
    const auto flat = vertexNormals (at, { 0, 0, 0, 0 }, faces);

    for (const auto& n : flat) {
	CHECK_THAT (n[2], WithinAbs (1.0, 1e-6));
    }

    const auto reversed = vertexNormals (at, { 0, 0, 0, 0 }, { { 0, 2, 1 }, { 1, 2, 3 } });

    CHECK_THAT (reversed[0][2], WithinAbs (1.0, 1e-6));

    const auto slope = vertexNormals (at, { 0, 1, 0, 1 }, faces);

    CHECK (slope[0][0] < 0.0f);
    CHECK (slope[0][2] > 0.0f);

    // a flat face and one ten times its size that stands on end: the edge they share lies halfway
    const auto corner = vertexNormals (
	{ { 0, 0 }, { 0, 1 }, { -1, 0 }, { 0.001f, 0 } }, { 0, 0, 0, 10 }, { { 0, 1, 2 }, { 0, 3, 1 } }
    );

    CHECK_THAT (corner[0][0], WithinAbs (-0.7071, 1e-3));
    CHECK_THAT (corner[0][2], WithinAbs (0.7071, 1e-3));
}

TEST_CASE ("orbits match the real editor's pictures: orthographic, one turn per pointer event", "[editor]") {
    // real editor 2026-11-27 (Windows VM, Paint Depth on the 512 x 512 T, preview 448 px wide, 446 px = the picture): a
    // layer corner (x, y) in picture pixels from the layer centre (y up) and where it was drawn after Alt + left drag
    const double scale = 446.0 / 512.0;
    const auto screen = [&] (const PuppetView& view, double sx, double sy) {
	const Vec3 moved
	    = transformPoint (view.view, { static_cast<float> (sx / scale), static_cast<float> (sy / scale), 0.0f });

	return std::array<double, 2> { moved[0] * scale, moved[1] * scale };
    };

    SECTION ("150 px to the right in one go: no perspective, the width shrinks by the cosine") {
	PuppetView view;

	view.orbit (150.0f / 448.0f * 2.0f, 0.0f, view.view);
	// bar top left / top right (x -131 / +131 from the centre, y +115): drawn at 587 / 792 with the centre at 689
	CHECK_THAT (screen (view, -131, 115)[0], WithinAbs (587 - 689, 1.5));
	CHECK_THAT (screen (view, 131, 115)[0], WithinAbs (792 - 689, 1.5));
	CHECK_THAT (screen (view, -131, 115)[1], WithinAbs (115, 0.6));
	CHECK_THAT (screen (view, 131, 115)[1], WithinAbs (115, 0.6));
    }

    SECTION ("120 px up in one go") {
	PuppetView view;

	view.orbit (0.0f, -120.0f / 448.0f * 2.0f, view.view);
	// the T's top edge (y +115) and the stem's foot (y -148) were drawn at 253 and 478 with the centre at 349
	CHECK_THAT (screen (view, 0, 115)[1], WithinAbs (349 - 253, 3.0));
	CHECK_THAT (screen (view, 0, -148)[1], WithinAbs (349 - 478, 3.0));
    }

    SECTION ("a drag of 12 events (100 px right, 20 px up): the turns add up in the model's frame") {
	PuppetView view;

	for (int step = 0; step < 12; step++) {
	    view.orbit (100.0f / 448.0f * 2.0f / 12.0f, -20.0f / 448.0f * 2.0f / 12.0f, view.view);
	}

	CHECK_THAT (screen (view, -131, 115)[0], WithinAbs (494 - 615, 2.0));
	CHECK_THAT (screen (view, -131, 115)[1], WithinAbs (349 - 233, 2.0));
	CHECK_THAT (screen (view, 131, 115)[0], WithinAbs (730 - 615, 2.0));
	CHECK_THAT (screen (view, 131, 115)[1], WithinAbs (349 - 237, 2.0));
    }
}

TEST_CASE ("a 3D scene's camera keeps the flat picture in place and draws near parts larger", "[editor]") {
    PuppetView view;
    Mat4 layer;

    layer.at (3, 0) = 10.0f;
    view.lookFrom (layer, { 10, 0, 100 }, { 10, 0, 0 }, { 0, 1, 0 });

    REQUIRE (view.eye.has_value ());
    CHECK_THAT (view.forward[2], WithinAbs (-1.0, 1e-5));
    CHECK_THAT (view.right[0], WithinAbs (1.0, 1e-5));

    const auto flat = view.seen ({ 30, -20, 0 });
    const auto raised = view.seen ({ 30, -20, 50 });

    REQUIRE ((flat && raised));
    CHECK_THAT ((*flat)[0], WithinAbs (30.0, 1e-4));
    CHECK_THAT ((*flat)[1], WithinAbs (-20.0, 1e-4));
    CHECK_THAT ((*raised)[0], WithinAbs (60.0, 1e-4));
    CHECK_THAT ((*raised)[1], WithinAbs (-40.0, 1e-4));
    CHECK ((*raised)[2] > (*flat)[2]);
    CHECK_THAT (view.unseen (*raised)[0], WithinAbs (30.0, 1e-4));
    CHECK_THAT (view.unseen (*raised)[2], WithinAbs (50.0, 1e-3));
    CHECK_FALSE (view.seen ({ 0, 0, 100 }).has_value ());

    // a camera that looks at the layer's back gives no perspective
    PuppetView back;

    back.lookFrom (layer, { 10, 0, -100 }, { 10, 0, 0 }, { 0, 1, 0 });
    CHECK_FALSE (back.eye.has_value ());
}
