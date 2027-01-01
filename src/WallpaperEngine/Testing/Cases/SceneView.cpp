#include <numbers>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "WallpaperEngine/Editor/SceneView.h"

using namespace WallpaperEngine::Editor::SceneView;
using Catch::Approx;

TEST_CASE ("the free camera looks around the eye", "[editor]") {
    const Camera ahead { { 1, 2, 3 }, { 1, 2, -7 }, { 0, 1, 0 } };
    const Camera right = turned (ahead, 100.0, 0.0);

    CHECK (right.eye == ahead.eye);
    CHECK (right.up == ahead.up);
    CHECK (right.centre.x == Approx (1.0 + 10.0 * std::sin (0.7)));
    CHECK (right.centre.z == Approx (3.0 - 10.0 * std::cos (0.7)));
    CHECK (turned (ahead, 0.0, 100.0).centre.y == Approx (2.0 - 10.0 * std::sin (0.7)));

    const double limit = 10.0 * std::cos (std::numbers::pi / 180.0);

    CHECK (turned (ahead, 0.0, 230.0).centre.y == Approx (2.0 - limit));
    CHECK (turned (ahead, 0.0, -230.0).centre.y == Approx (2.0 + limit));

    const Camera turnedAbout = rolled (ahead, 50.0);

    CHECK (turnedAbout.centre == ahead.centre);
    CHECK (turnedAbout.up.x == Approx (-std::sin (0.5)));
    CHECK (turnedAbout.up.y == Approx (std::cos (0.5)));
    CHECK (turned (turnedAbout, 10.0, 0.0).up == glm::dvec3 (0, 1, 0));
}

TEST_CASE ("a click takes the nearest layer", "[editor]") {
    const auto at = [] (double z) { return glm::translate (glm::dmat4 (1.0), glm::dvec3 (0, 0, z)); };
    const glm::dvec3 half (0.5);
    const Ray ray { { 0, 0, 0 }, { 0, 0, -1 } };
    const std::vector<Box> boxes = {
	{ 1, at (-5), -half, half },
	{ 2, at (0), -half, half },
	{ 3, at (-3), { -1, -1, 0 }, { 1, 1, 0 } },
	{ 4, at (-3), { -1, -1, 0 }, { 1, 1, 0 } },
	{ 5, at (4), -half, half },
	{ 6, glm::translate (at (-2), glm::dvec3 (3, 0, 0)), -half, half },
	{ 7, glm::scale (at (-2), glm::dvec3 (0.0)), -half, half },
    };

    // two at the same place: the one that is drawn later; the box around the eye comes last
    CHECK (clickOrder (hitBoxes (ray, boxes)) == std::vector { 4, 3, 1, 2 });
    CHECK (hitBoxes ({ { 0, 9, 0 }, { 0, 0, -1 } }, boxes).empty ());
}

TEST_CASE ("holding the button steps through the layers", "[editor]") {
    const std::vector<int> layers { 4, 3, 1 };
    Steps steps;

    steps.start (4);
    CHECK (steps.next (layers, 4) == 3);
    CHECK (steps.next (layers, 3) == 1);
    CHECK (steps.next (layers, 1) == 4);
    CHECK (steps.next (layers, 4) == 3);

    steps.start (-1);
    CHECK (steps.next ({ 7 }, -1) == 7);
    CHECK (steps.next ({ 7 }, 7) == 7);
    CHECK (steps.next ({}, 7) == -1);
}

TEST_CASE ("a drag follows an axis of the scene", "[editor]") {
    const Ray ray { { 2, 3, 10 }, { 0, 0, -1 } };

    CHECK (alongAxis (ray, { 1, 0, 0 }, { 1, 0, 0 }) == Approx (1.0));
    CHECK (alongAxis (ray, { 1, 0, 0 }, { 0, 2, 0 }) == Approx (1.5));
    CHECK_FALSE (alongAxis (ray, { 1, 0, 0 }, { 0, 0, 1 }).has_value ());

    const auto [first, second] = acrossAxis ({ 0, 0, 1 });
    const auto from = aroundAxis ({ first + glm::dvec3 (0, 0, 5), { 0, 0, -1 } }, {}, { 0, 0, 1 });
    const auto to = aroundAxis ({ second + glm::dvec3 (0, 0, 5), { 0, 0, -1 } }, {}, { 0, 0, 1 });

    REQUIRE ((from && to));
    CHECK (*to - *from == Approx (std::numbers::pi / 2.0));
    CHECK (glm::dot (glm::cross (first, second), glm::dvec3 (0, 0, 1)) == Approx (1.0));
    CHECK_FALSE (aroundAxis (ray, {}, { 0, 1, 0 }).has_value ());
}
