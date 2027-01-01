#include <algorithm>
#include <cmath>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include "WallpaperEngine/Render/EditorDrawing.h"

using Catch::Approx;
using WallpaperEngine::Render::EditorDrawing;
using Result = EditorDrawing::Result;

namespace {
// 200x100 pixels on 200x100 units
EditorDrawing::View flatView () {
    return { .viewProjection = glm::ortho (0.0f, 200.0f, 0.0f, 100.0f, -100.0f, 100.0f),
	     .viewport = { 200.0f, 100.0f } };
}

glm::vec2 pixelOf (const EditorDrawing::Vertex& vertex) {
    return (glm::vec2 (vertex.clip) / vertex.clip.w + 1.0f) * glm::vec2 (100.0f, 50.0f);
}
}

TEST_CASE ("editorDraw shapes take the original's number of vertices", "[editordraw]") {
    EditorDrawing drawing;
    const EditorDrawing::Style style;
    const std::vector<glm::vec3> path { { 10, 10, 0 }, { 60, 10, 0 }, { 60, 60, 0 } };

    drawing.beginFrame (flatView ());
    CHECK (drawing.empty ());
    CHECK (drawing.wireSphere ({ 50, 50, 0 }, { .radius = 10 }, style) == Result::Done);
    CHECK (drawing.vertices (EditorDrawing::Wires, true).size () == 8 * 14);
    CHECK (drawing.polyline (path, true, { .depthTest = false }) == Result::Done);
    CHECK (drawing.vertices (EditorDrawing::Wires, false).size () == 6);
    CHECK (drawing.wireSphere ({}, { .radius = 1, .longitudes = 2 }, style) == Result::Invalid);
    CHECK (drawing.wireCircle ({}, 1.0f, 257, style) == Result::Invalid);
    CHECK (drawing.ribbon (path, 0.0f, false, style) == Result::Invalid);

    // only the side towards the viewer is there
    CHECK (drawing.box ({ 50, 50, 0 }, glm::vec3 (10), true, style) == Result::Done);
    REQUIRE (drawing.vertices (EditorDrawing::Shaded, true).size () == 6);
    CHECK (drawing.vertices (EditorDrawing::Shaded, true)[0].normal == glm::vec3 (0, 0, 1));
}

TEST_CASE ("editorDraw budgets count per script and per frame", "[editordraw]") {
    EditorDrawing drawing;
    const EditorDrawing::Style style;
    const std::vector<glm::vec3> half (0x4000, glm::vec3 (1.0f));

    drawing.beginFrame (flatView ());
    CHECK (drawing.polyline (half, true, style) == Result::Done);
    CHECK (drawing.line ({}, {}, style) == Result::ScriptBudget);
    drawing.discardScript ();
    CHECK (drawing.empty ());
    CHECK (drawing.vertices (EditorDrawing::Wires, true).empty ());

    for (int script = 0; script < 2; script++) {
	drawing.beginScript ();
	CHECK (drawing.polyline (half, true, style) == Result::Done);
    }

    drawing.beginScript ();
    CHECK (drawing.line ({}, {}, style) == Result::FrameBudget);
}

TEST_CASE ("editorDraw lines are as thick as asked and mitered", "[editordraw]") {
    EditorDrawing drawing;
    const EditorDrawing::Style style;

    drawing.beginFrame (flatView ());
    CHECK (
	drawing.ribbon (std::vector<glm::vec3> { { 10, 10, 0 }, { 60, 10, 0 }, { 60, 60, 0 } }, 4, false, style)
	== Result::Done
    );

    const auto& corner = drawing.vertices (EditorDrawing::Ribbons, true);

    REQUIRE (corner.size () == 12);
    CHECK (pixelOf (corner[0]).y == Approx (12.0f));
    CHECK (pixelOf (corner[1]).y == Approx (8.0f));
    CHECK (pixelOf (corner[2]).x == Approx (58.0f));
    CHECK (pixelOf (corner[2]).y == Approx (12.0f));
    CHECK (pixelOf (corner[5]).x == Approx (62.0f));
    CHECK (pixelOf (corner[5]).y == Approx (8.0f));

    // a sharp turn gets a bevel of its own
    drawing.beginFrame (flatView ());
    CHECK (
	drawing.ribbon (std::vector<glm::vec3> { { 10, 10, 0 }, { 60, 10, 0 }, { 10, 12, 0 } }, 4, false, style)
	== Result::Done
    );
    CHECK (drawing.vertices (EditorDrawing::Ribbons, true).size () == 15);
}

TEST_CASE ("an editorDraw box in pixels keeps its size", "[editordraw]") {
    EditorDrawing drawing;
    const auto view = glm::lookAt (glm::vec3 (0, 0, 5), glm::vec3 (0), glm::vec3 (0, 1, 0));

    drawing.beginFrame (
	{ .viewProjection = glm::perspective (1.0f, 2.0f, 0.1f, 100.0f) * view,
	  .eye = { 0, 0, 5 },
	  .perspective = true,
	  .viewport = { 200.0f, 100.0f } }
    );
    CHECK (drawing.wireBox ({ 0, 0, -20 }, 20.0f, {}) == Result::Done);

    float low = 1000.0f, high = 0.0f;

    for (const auto& vertex : drawing.vertices (EditorDrawing::Wires, true)) {
	low = std::min (low, pixelOf (vertex).y);
	high = std::max (high, pixelOf (vertex).y);
    }

    // the front of the box is half its size nearer than the middle, which has the 20 pixels
    const float size = 2.0f * 25.0f * std::tan (0.5f) / 100.0f * 20.0f;

    CHECK (high - low == Approx (20.0f * 25.0f / (25.0f - size / 2.0f)));
}

TEST_CASE ("the floor of a 3D scene has the original's lines", "[editordraw]") {
    EditorDrawing::View view = flatView ();

    view.eye = { 2.4f, 2.0f, 8.0f };

    const auto grid = EditorDrawing::floorGrid (view, glm::vec3 (0.2f));

    REQUIRE (grid.size () == 61 * 2 * 4);

    CHECK (grid[30 * 8 + 1].world == glm::vec3 (2.0f, 0.0f, 8.0f));
    CHECK (grid[30 * 8].world == glm::vec3 (-29.0f, 0.0f, 8.0f));
    CHECK (grid[30 * 8 + 1].color == glm::vec4 (1.0f));
    CHECK (grid[30 * 8].color == glm::vec4 (0.2f, 0.2f, 0.2f, 0.0f));
    CHECK (std::abs (grid[1].color.x - (0.2f * 30.0f + 1.0f) / 31.0f) < 1e-5f);

    CHECK (EditorDrawing::floorGrid (view, glm::vec3 (0.5f))[30 * 8 + 1].color == glm::vec4 (0.0f, 0.0f, 0.0f, 1.0f));
    view.eye.y = 16.0f;
    CHECK (EditorDrawing::floorGrid (view, glm::vec3 (0.2f))[30 * 8].world.x == 4.0f - 31.0f * 4.0f);

    const auto axes = EditorDrawing::floorAxes (view, glm::vec3 (0.2f));

    REQUIRE (axes.size () == 12);
    CHECK (axes[0].world == glm::vec3 (-500.0f, 0.0f, 0.0f));
    CHECK (axes[5].color == glm::vec4 (0.0f, 1.0f, 0.0f, 1.0f));
}
