#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <set>

#include <glm/glm.hpp>

#include "WallpaperEngine/Editor/PathEdit.h"
#include "WallpaperEngine/Render/PathCurve.h"

using nlohmann::json;
namespace PathEdit = WallpaperEngine::Editor::PathEdit;
using PathEdit::Part;

namespace {
json threePoints () {
    json path = PathEdit::create (false);

    PathEdit::extend (path, { 0.0f, 0.0f, 0.0f }, false);
    PathEdit::extend (path, { 100.0f, 50.0f, 0.0f }, false);
    PathEdit::extend (path, { 200.0f, 0.0f, 0.0f }, false);

    return path;
}
}

TEST_CASE ("a new path is empty in a 2D scene and two points long in a 3D one") {
    CHECK (PathEdit::read (PathEdit::create (false)).points.empty ());

    const auto deep = PathEdit::read (PathEdit::create (true));

    REQUIRE (deep.points.size () == 2);
    CHECK (deep.points[1].position == glm::vec3 (2.0f, 0.0f, 0.0f));
}

TEST_CASE ("points are added at both ends, on the curve and get ids of their own") {
    json path = threePoints ();

    CHECK (PathEdit::extend (path, { -50.0f, 0.0f, 0.0f }, true) == 0);

    const auto before = PathEdit::read (path);
    const glm::vec3 expected = PathEdit::pointOf (before, 1, 0.25f);

    CHECK (PathEdit::split (path, 1, 0.25f) == 2);

    const auto data = PathEdit::read (path);

    REQUIRE (data.points.size () == 5);
    CHECK (glm::distance (data.points[2].position, expected) < 1e-4f);
    CHECK (data.points[2].mode == 0);

    std::set<uint64_t> ids;

    for (const auto& point : data.points) {
	CHECK (point.id > 0);
	ids.insert (point.id);
    }

    CHECK (ids.size () == 5);
    CHECK_FALSE (PathEdit::split (path, 4, 0.5f).has_value ());
    PathEdit::toggleClosed (path);
    CHECK_FALSE (PathEdit::extend (path, {}, false).has_value ());
    CHECK (PathEdit::split (path, 4, 0.5f) == 5);
}

TEST_CASE ("a path keeps two points") {
    json path = threePoints ();

    CHECK_FALSE (PathEdit::remove (path, 7));
    CHECK (PathEdit::remove (path, 1));
    CHECK_FALSE (PathEdit::remove (path, 0));
    CHECK (PathEdit::read (path).points.size () == 2);
}

TEST_CASE ("a handle mode change keeps the curve and mirrored handles stay opposite") {
    json path = threePoints ();
    const glm::vec3 outgoing = PathEdit::read (path).points[1].outgoing;

    CHECK_FALSE (PathEdit::move (path, 1, Part::Outgoing, { 1.0f, 2.0f, 0.0f }));
    REQUIRE (PathEdit::cycleMode (path, 1));
    CHECK (glm::distance (PathEdit::read (path).points[1].outgoing, outgoing) < 1e-4f);
    REQUIRE (PathEdit::move (path, 1, Part::Incoming, { -10.0f, 20.0f, 0.0f }));
    CHECK (PathEdit::read (path).points[1].outgoing == glm::vec3 (10.0f, -20.0f, 0.0f));
    REQUIRE (PathEdit::cycleMode (path, 1));
    REQUIRE (PathEdit::move (path, 1, Part::Incoming, { -5.0f, 0.0f, 0.0f }));
    CHECK (PathEdit::read (path).points[1].outgoing == glm::vec3 (10.0f, -20.0f, 0.0f));
    REQUIRE (PathEdit::resetHandles (path, 1, false));
    CHECK (glm::distance (PathEdit::read (path).points[1].outgoing, outgoing) < 1e-4f);
    REQUIRE (PathEdit::cycleMode (path, 1));
    CHECK (PathEdit::read (path).points[1].outgoing == glm::vec3 (0.0f));
    CHECK_FALSE (PathEdit::resetHandles (path, 1, false));
    REQUIRE (PathEdit::cycleMode (path, 1));
    CHECK (PathEdit::read (path).points[1].mode == 0);
}

TEST_CASE ("a reversed path is the same curve from its other end") {
    json path = threePoints ();

    PathEdit::cycleMode (path, 1);
    PathEdit::move (path, 1, Part::Outgoing, { 30.0f, 40.0f, 0.0f });
    PathEdit::cycleMode (path, 2);
    PathEdit::cycleMode (path, 2);
    PathEdit::move (path, 2, Part::Incoming, { -70.0f, 5.0f, 0.0f });

    const WallpaperEngine::Render::PathCurve forward (PathEdit::read (path), 2);

    REQUIRE (PathEdit::reverse (path));

    const WallpaperEngine::Render::PathCurve backward (PathEdit::read (path), 2);

    for (const float at : { 0.0f, 0.2f, 0.5f, 0.9f, 1.0f }) {
	glm::vec3 a, b, tangent;

	REQUIRE (forward.evaluate (at, a, tangent));
	REQUIRE (backward.evaluate (1.0f - at, b, tangent));
	CHECK (glm::distance (a, b) < 0.5f);
    }
}

TEST_CASE ("reversing a path turns the keys of mirrored handles") {
    json path = threePoints ();

    path["points"][1]["mode"] = 1;
    path["points"][1]["incoming"] = "-10 0 0";
    path["points"][1]["outgoing"] = json::parse (
	R"({"value": "10 0 0", "animation": {"c0": [
	{"frame": 0, "value": 4, "back": {"x": -1, "y": 2}, "front": {"x": 1, "y": -3}}, {"frame": 9, "value": -5}], "c1": []}})"
    );

    REQUIRE (PathEdit::reverse (path));

    const json& turned = path["points"][1];
    const json& keys = turned["outgoing"]["animation"]["c0"];

    CHECK (turned["incoming"] == "10 0 0");
    CHECK (turned["outgoing"]["value"] == "-10 0 0");
    CHECK (keys[0]["value"] == -4);
    CHECK (keys[0]["back"] == json::parse (R"({"x": -1, "y": -2})"));
    CHECK (keys[0]["front"] == json::parse (R"({"x": 1, "y": 3})"));
    CHECK (keys[1]["value"] == 5);
}

TEST_CASE ("the nearest place on a path") {
    const auto data = PathEdit::read (threePoints ());
    const auto hit = PathEdit::nearest (data, PathEdit::pointOf (data, 1, 0.5f) + glm::vec3 (0.0f, 0.0f, 9.0f));

    REQUIRE (hit.has_value ());
    CHECK (hit->segment == 1);
    CHECK (hit->t == Catch::Approx (0.5f).margin (0.01));
    CHECK (hit->distance < 0.1f);
    CHECK_FALSE (PathEdit::nearest ({}, {}).has_value ());
}

TEST_CASE ("values bound to something else are not overwritten") {
    json path = threePoints ();

    path["points"][1]["position"] = { { "user", "place" }, { "value", "5 6 7" } };
    CHECK_FALSE (PathEdit::move (path, 1, Part::Position, {}));
    CHECK (PathEdit::read (path).points[1].position == glm::vec3 (5.0f, 6.0f, 7.0f));
    CHECK (path["points"][1]["position"]["user"] == "place");
}

TEST_CASE ("an animated path keeps its curve and its points can still be moved") {
    json path = threePoints ();
    const auto before = PathEdit::read (path).points;

    path["points"][1]["mode"] = 2;
    path["points"][1]["outgoing"] = "5 0 0";
    path["points"][2]["position"] = { { "user", "place" }, { "value", "200 0 0" } };
    REQUIRE (PathEdit::animate (path) == "point1position");

    const json& point = path["points"][1];

    for (const char* key : { "position", "incoming", "outgoing" }) {
	CAPTURE (key);
	CHECK (point[key]["animation"]["scope"] == "local");
	CHECK (point[key]["animation"]["relative"] == true);
	CHECK (point[key]["animation"]["c2"].size () == 1);
	CHECK (point[key]["animation"]["options"]["parent"]["key"] == "point1position");
	CHECK (point[key]["animation"]["options"]["length"] == 60);
    }

    CHECK (point["position"]["animation"]["c0"][0]["value"] == 0.0);
    CHECK (point["position"]["value"] == "100 50 0");

    const json& clock = path["points"][0]["position"]["animation"]["options"];

    CHECK (clock["pathanimation"] == true);
    CHECK (clock["children"].size () == 3);
    CHECK_FALSE (clock.contains ("parent"));
    CHECK_FALSE (path["points"][0]["outgoing"].is_object ());
    CHECK_FALSE (path["points"][2]["position"].contains ("animation"));
    CHECK (PathEdit::read (path).points[1].position == before[1].position);

    const json animated = path;

    CHECK (PathEdit::animate (path) == "point1position");
    CHECK (path == animated);

    auto tracks = PathEdit::animationOf (path);

    REQUIRE (tracks.size () == 4);
    CHECK (PathEdit::labelOf (path, tracks[3].key) == "Point 2 outgoing");
    tracks[0].animation["options"]["length"] = 90;
    tracks[0].animation["options"].erase ("wraploop");
    PathEdit::setAnimation (path, tracks);
    CHECK (path["points"][1]["outgoing"]["animation"]["options"]["length"] == 90);
    CHECK_FALSE (path["points"][1]["outgoing"]["animation"]["options"].contains ("wraploop"));
    CHECK (path["points"][1]["outgoing"]["animation"]["options"]["parent"]["key"] == "point1position");

    CHECK (PathEdit::move (path, 1, Part::Position, { 1.0f, 2.0f, 3.0f }));
    CHECK (path["points"][1]["position"]["value"] == "1 2 3");
    CHECK (path["points"][1]["position"].contains ("animation"));

    CHECK (PathEdit::removeAnimation (path));
    CHECK (path["points"][1]["position"] == "1 2 3");
    CHECK (path["points"][2]["position"]["user"] == "place");
    CHECK_FALSE (PathEdit::removeAnimation (path));
}

TEST_CASE ("an animated path stays on one timeline when its points change") {
    json path = threePoints ();

    REQUIRE (PathEdit::animate (path) == "point1position");
    path["points"][0]["position"]["animation"]["options"]["length"] = 90;
    path["points"][0]["position"]["animation"]["options"]["events"] = { { { "frame", 3 }, { "name", "a" } } };
    path["points"][1]["position"]["animation"]["options"]["events"] = { { { "frame", 5 }, { "name", "b" } } };

    const json before = path;
    const auto optionsOf
	= [&path] (size_t index) -> const json& { return path["points"][index]["position"]["animation"]["options"]; };

    // the leader goes: the next position takes its settings and the others follow that one
    REQUIRE (PathEdit::remove (path, 0));
    CHECK (optionsOf (0)["pathanimation"] == true);
    CHECK_FALSE (optionsOf (0).contains ("parent"));
    CHECK (optionsOf (0)["length"] == 90);
    CHECK (optionsOf (0)["events"].size () == 2);
    CHECK (optionsOf (0)["children"] == json::parse (R"([{"key": "point3position"}])"));
    CHECK (optionsOf (1)["parent"]["key"] == "point2position");
    CHECK (PathEdit::animationOf (path).size () == 2);

    // a new point and a new handle join, one whose animation was taken away does not
    path = before;
    path["points"][2]["position"] = "200 0 0";
    REQUIRE (PathEdit::split (path, 0, 0.5f) == 1);
    CHECK (optionsOf (1)["parent"]["key"] == "point1position");
    CHECK (optionsOf (1)["length"] == 90);
    CHECK (path["points"][3]["position"].is_string ());
    REQUIRE (PathEdit::cycleMode (path, 2));
    CHECK (path["points"][2]["outgoing"]["animation"]["options"]["parent"]["key"] == "point1position");
    CHECK (optionsOf (0)["children"].size () == 3);

    // nobody left to lead: the follower runs on its own
    path = json::parse (R"({"points": [
	{"id": 1, "position": {"value": "0 0 0", "animation": {"scope": "local", "c0": [{"frame": 0, "value": 0}],
	    "options": {"fps": 30, "length": 90, "mode": "loop", "pathanimation": true}}}},
	{"id": 2, "position": {"value": "1 0 0", "user": "place"}, "mode": 2, "incoming": "0 0 0",
	    "outgoing": {"value": "1 0 0", "animation": {"scope": "local", "c0": [{"frame": 0, "value": 0}],
		"options": {"fps": 30, "length": 60, "mode": "loop", "parent": {"key": "point1position"}}}}},
	{"id": 3, "position": {"value": "2 0 0", "user": "place"}}]})");
    REQUIRE (PathEdit::remove (path, 0));

    const json& alone = path["points"][0]["outgoing"]["animation"]["options"];

    CHECK_FALSE (alone.contains ("parent"));
    CHECK (alone["length"] == 90);

    path = threePoints ();
    REQUIRE (PathEdit::extend (path, { 1.0f, 2.0f, 3.0f }, false).has_value ());
    CHECK (path["points"][3]["position"].is_string ());
}
