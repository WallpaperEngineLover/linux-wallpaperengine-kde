#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

#include "WallpaperEngine/Data/Parsers/PathParser.h"
#include "WallpaperEngine/Render/Objects/ParticlePath.h"
#include "WallpaperEngine/Render/PathCurve.h"
#include "WallpaperEngine/Render/PathRibbon.h"
#include "WallpaperEngine/Render/PathText.h"

using Catch::Approx;
using WallpaperEngine::Data::Model::PathData;
using WallpaperEngine::Data::Model::PathPoint;
using WallpaperEngine::Render::PathCurve;

namespace {
PathData pathOf (std::initializer_list<glm::vec3> positions, int mode, bool closed = false) {
    PathData data { .closed = closed };

    for (const auto& position : positions) {
	data.points.push_back (PathPoint { .position = position, .mode = mode });
    }

    return data;
}
}

TEST_CASE ("A straight path is walked by its length") {
    for (const int mode : { 0, 3 }) {
	const PathCurve curve (pathOf ({ { 0, 0, 0 }, { 100, 0, 0 }, { 100, 50, 0 } }, mode));
	glm::vec3 position;
	glm::vec3 tangent;

	REQUIRE (curve.evaluate (0.0f, position, tangent));
	CHECK (position.x == Approx (0.0f));
	REQUIRE (curve.evaluate (1.0f, position, tangent));
	CHECK (position.x == Approx (100.0f).margin (1e-3));
	CHECK (position.y == Approx (50.0f).margin (1e-3));

	if (mode == 3) {
	    REQUIRE (curve.evaluate (0.5f, position, tangent));
	    CHECK (position.x == Approx (75.0f).margin (1e-3));
	    CHECK (tangent.x == Approx (1.0f).margin (1e-3));
	    REQUIRE (curve.evaluate (0.9f, position, tangent));
	    CHECK (position.y == Approx (35.0f).margin (1e-3));
	    CHECK (tangent.y == Approx (1.0f).margin (1e-3));
	}
    }
}

TEST_CASE ("An open path clamps its progress and a closed one wraps it") {
    const PathCurve open (pathOf ({ { 0, 0, 0 }, { 10, 0, 0 } }, 3));
    const PathCurve loop (pathOf ({ { 0, 0, 0 }, { 10, 0, 0 }, { 10, 10, 0 }, { 0, 10, 0 } }, 3, true));
    glm::vec3 position;
    glm::vec3 tangent;

    REQUIRE (open.evaluate (1.5f, position, tangent));
    CHECK (position.x == Approx (10.0f));
    REQUIRE (open.evaluate (-1.0f, position, tangent));
    CHECK (position.x == Approx (0.0f));

    REQUIRE (loop.evaluate (1.125f, position, tangent));
    CHECK (position.x == Approx (5.0f).margin (1e-3));
    CHECK (position.y == Approx (0.0f).margin (1e-3));
    CHECK (loop.getSamples ().back ().length == Approx (40.0f).margin (1e-3));
}

TEST_CASE ("Automatic handles round a corner and keep the curve through its points") {
    const PathCurve curve (pathOf ({ { 0, 0, 0 }, { 100, 0, 0 }, { 100, 100, 0 } }, 0));
    const auto& data = curve.getData ();

    CHECK (data.points[1].outgoing.y > 0.0f);
    CHECK (data.points[1].incoming.x < 0.0f);
    CHECK (std::abs (data.points[1].incoming.x + data.points[1].outgoing.x) < 1e-3f);

    bool passes = false;

    for (const auto& sample : curve.getSamples ()) {
	passes |= std::abs (sample.position.x - 100.0f) < 1e-3f && std::abs (sample.position.y) < 1e-3f;
    }

    CHECK (passes);
    CHECK (curve.getSamples ().size () > 4);
}

TEST_CASE ("Mirrored points copy their outgoing handle backwards and corners drop theirs") {
    PathData data = pathOf ({ { 0, 0, 0 }, { 10, 0, 0 } }, 1);

    data.points[0].outgoing = { 3, 4, 0 };
    data.points[1].mode = 3;
    data.points[1].incoming = { 1, 1, 1 };
    PathCurve::resolveHandles (data);

    CHECK (data.points[0].incoming == glm::vec3 (-3, -4, 0));
    CHECK (data.points[1].incoming == glm::vec3 (0.0f));
}

TEST_CASE ("A path deformed image is a ribbon over the fitted range") {
    using WallpaperEngine::Render::buildPathRibbon;
    using WallpaperEngine::Render::PathRibbonSettings;

    const PathCurve curve (pathOf ({ { 0, 0, 0 }, { 1000, 0, 0 } }, 3));

    SECTION ("aligned to the end at full progress, the image's own size by default") {
	const auto ribbon = buildPathRibbon (curve, PathRibbonSettings {}, { 400.0f, 100.0f });

	REQUIRE (ribbon.vertices.size () >= 4);
	CHECK (ribbon.vertices.front ().position.x == Approx (600.0f).margin (1e-2));
	CHECK (ribbon.vertices.front ().position.y == Approx (50.0f));
	CHECK (ribbon.vertices[1].position.y == Approx (-50.0f));
	CHECK (ribbon.vertices.front ().texCoord == glm::vec2 (0.0f, 0.0f));
	CHECK (ribbon.vertices[1].texCoord.y == 1.0f);
	CHECK (ribbon.vertices.back ().position.x == Approx (1000.0f).margin (1e-2));
	CHECK (ribbon.vertices.back ().texCoord.x == 1.0f);
	CHECK (ribbon.indices.size () == (ribbon.vertices.size () / 2 - 1) * 6);
	CHECK (ribbon.reveal.x == -1.0f);
    }

    SECTION ("without alignment the image slides in from before the start") {
	const auto ribbon = buildPathRibbon (
	    curve, PathRibbonSettings { .progress = 0.0f, .alignStart = false, .alignEnd = false }, { 400.0f, 100.0f }
	);

	REQUIRE (ribbon.vertices.size () == 4);
	CHECK (ribbon.vertices.front ().pathDistance.x == Approx (-400.0f));
	CHECK (ribbon.vertices[2].pathDistance.x == Approx (0.0f));
	CHECK (ribbon.vertices[2].texCoord.x == Approx (1.0f));
	CHECK (ribbon.vertices.back ().pathDistance.x == Approx (0.0f));
    }

    SECTION ("the whole path revealed with a feather") {
	const auto ribbon = buildPathRibbon (
	    curve, PathRibbonSettings { .mode = 2, .progress = 0.5f, .feather = 100.0f }, { 400.0f, 100.0f }
	);

	CHECK (ribbon.vertices.front ().position.x == Approx (0.0f));
	CHECK (ribbon.vertices.back ().position.x == Approx (1000.0f).margin (1e-2));
	CHECK (ribbon.reveal.x == Approx (550.0f));
	CHECK (ribbon.reveal.y == Approx (100.0f));
    }

    SECTION ("a ribbon without width draws nothing") {
	CHECK (buildPathRibbon (curve, PathRibbonSettings {}, { 400.0f, 0.0f }).vertices.empty ());
    }
}

TEST_CASE ("The cursor hits a path deformed image on its ribbon") {
    using WallpaperEngine::Render::buildPathRibbon;
    using WallpaperEngine::Render::PathRibbonSettings;

    const PathCurve curve (pathOf ({ { 0, 0, 0 }, { 1000, 0, 0 } }, 3));
    // a 2000 x 1000 view with the depth flattened like the 2D scenes' matrices
    const glm::mat4 view = glm::scale (glm::mat4 (1.0f), glm::vec3 (1e-3f, 2e-3f, 0.0f));
    const auto at = [] (float x, float y) { return glm::vec2 (x * 1e-3f, y * 2e-3f); };

    const auto fitted = buildPathRibbon (curve, PathRibbonSettings {}, { 400.0f, 100.0f });
    const auto quarter = fitted.pick (view, at (700.0f, 25.0f));
    REQUIRE (quarter.has_value ());
    CHECK (quarter->x == Approx (0.25f).margin (1e-4));
    CHECK (quarter->y == Approx (0.25f).margin (1e-4));
    CHECK_FALSE (fitted.pick (view, at (500.0f, 0.0f)).has_value ());
    CHECK_FALSE (fitted.pick (view, at (700.0f, 60.0f)).has_value ());

    const auto revealed = buildPathRibbon (
	curve, PathRibbonSettings { .mode = 2, .progress = 0.5f, .feather = 100.0f }, { 400.0f, 100.0f }
    );
    CHECK (revealed.pick (view, at (540.0f, 0.0f)).has_value ());
    CHECK_FALSE (revealed.pick (view, at (560.0f, 0.0f)).has_value ());

    const auto sliding = buildPathRibbon (
	curve, PathRibbonSettings { .progress = 0.5f, .alignStart = false, .alignEnd = false }, { 400.0f, 100.0f }
    );
    CHECK (sliding.pick (view, at (400.0f, 0.0f)).has_value ());
}

TEST_CASE ("A camera facing path ribbon turns across the view") {
    using WallpaperEngine::Render::buildPathRibbon;
    using WallpaperEngine::Render::PathRibbonFacing;
    using WallpaperEngine::Render::PathRibbonSettings;

    const PathCurve curve (pathOf ({ { 0, 0, 0 }, { 1000, 0, 0 } }, 3));
    PathRibbonSettings settings { .mode = 2,
				  .facing = PathRibbonFacing { glm::mat4 (1.0f), { 500.0f, 1000.0f, 0.0f } } };

    SECTION ("an eye above the path stands the ribbon up with its face to the eye") {
	const auto ribbon = buildPathRibbon (curve, settings, { 400.0f, 100.0f });

	REQUIRE (ribbon.vertices.size () >= 4);
	CHECK (ribbon.vertices[0].position.y == Approx (0.0f).margin (1e-3));
	CHECK (ribbon.vertices[0].position.z == Approx (-50.0f));
	CHECK (ribbon.vertices[1].position.z == Approx (50.0f));
	CHECK (ribbon.vertices[0].normal.y == Approx (1.0f));
	CHECK (ribbon.vertices[0].tangent.w == 1.0f);
    }

    SECTION ("a mirrored world flips the side and the tangent sign, the normal still faces the eye") {
	settings.facing->world = glm::scale (glm::mat4 (1.0f), glm::vec3 (1.0f, 1.0f, -1.0f));
	const auto ribbon = buildPathRibbon (curve, settings, { 400.0f, 100.0f });

	REQUIRE (ribbon.vertices.size () >= 4);
	CHECK (ribbon.vertices[0].tangent.w == -1.0f);
	CHECK (ribbon.vertices[0].position.z == Approx (50.0f));
	CHECK (ribbon.vertices[0].normal.y == Approx (1.0f));
    }

    SECTION ("a flat world draws nothing") {
	settings.facing->world = glm::scale (glm::mat4 (1.0f), glm::vec3 (1.0f, 0.0f, 1.0f));
	CHECK (buildPathRibbon (curve, settings, { 400.0f, 100.0f }).vertices.empty ());
    }
}

TEST_CASE ("Text on a path groups glyph by glyph or word by word") {
    using WallpaperEngine::Render::Objects::TextLayout;
    const std::u32string line = U"ab cd";
    const std::vector<size_t> clusters { 0, 1, 2, 3, 4 };

    CHECK (TextLayout::pathGroupIds (line, clusters, 1) == std::vector<uint32_t> { 0, 1, 2, 3, 4 });
    CHECK (TextLayout::pathGroupIds (line, clusters, 2) == std::vector<uint32_t> { 0, 0, 1, 2, 2 });

    // a combining mark, a zero width joiner and what follows it stay with the glyph before
    const std::u32string joined = U"e\u0301\u200Dx";
    CHECK (TextLayout::pathGroupIds (joined, { 0, 1, 2, 3 }, 1) == std::vector<uint32_t> { 0, 0, 0, 0 });
    CHECK (TextLayout::pathGroupIds (U"abc", { 0, 2 }, 1) == std::vector<uint32_t> { 0, 0, 1 });
}

TEST_CASE ("Text groups sit along the path at their centre's distance") {
    using namespace WallpaperEngine::Render;
    const PathCurve curve (pathOf ({ { 0, 0, 0 }, { 1000, 0, 0 } }, 3));
    Objects::TextLayoutResult layout;

    layout.pathGroups = { { .start = 0, .end = 20, .lineY = 0 }, { .start = 20, .end = 60, .lineY = -40 } };
    layout.pathStart = 0.0f;
    layout.pathEnd = 60.0f;

    auto placed = placePathText (curve, layout, { .progress = 0.0f });
    REQUIRE (placed.size () == 2);
    CHECK (placed[0].visible);
    CHECK (placed[0].position.x == Approx (10.0f));
    CHECK (placed[1].position.x == Approx (40.0f));
    CHECK (placed[1].position.y == Approx (-40.0f));

    placed = placePathText (curve, layout, { .progress = 1.0f });
    CHECK (placed[0].position.x == Approx (950.0f));

    placed = placePathText (curve, layout, { .progress = 1.0f, .alignEnd = false });
    CHECK_FALSE (placed[0].visible);
    placed = placePathText (curve, layout, { .progress = 0.95f, .alignEnd = false });
    CHECK (placed[0].visible);
    CHECK_FALSE (placed[1].visible);

    const PathCurve up (pathOf ({ { 0, 0, 0 }, { 0, 1000, 0 } }, 3));
    placed = placePathText (up, layout, { .progress = 0.0f });
    CHECK (placed[0].direction.y == Approx (1.0f));
    const glm::vec2 corner = pathTextVertex (layout.pathGroups[0], placed[0], { 20.0f, 5.0f }, 0.0f);
    CHECK (corner.x == Approx (-5.0f));
    CHECK (corner.y == Approx (20.0f));

    placed = placePathText (up, layout, { .progress = 0.0f, .turn = false });
    CHECK (placed[0].direction == glm::vec2 (1.0f, 0.0f));
    CHECK (pathTextVertex (layout.pathGroups[0], placed[0], { 20.0f, 5.0f }, -10.0f).y == Approx (5.0f));
}

TEST_CASE ("Particle path samples clamp the progress and turn into particle space") {
    namespace ParticlePath = WallpaperEngine::Render::Objects::ParticlePath;
    const PathCurve curve (pathOf ({ { 0, 0, 0 }, { 100, 0, 0 }, { 100, 50, 0 } }, 3, true));
    const glm::mat4 toParticles = glm::translate (glm::mat4 (1.0f), glm::vec3 (10.0f, 20.0f, 0.0f))
	* glm::rotate (glm::mat4 (1.0f), glm::half_pi<float> (), glm::vec3 (0.0f, 0.0f, 1.0f));
    const auto frame = ParticlePath::frameOf (curve, toParticles);
    REQUIRE (frame.has_value ());
    CHECK (frame->closed);

    const auto start = ParticlePath::sample (*frame, -0.5f);
    REQUIRE (start.has_value ());
    CHECK (start->position.x == Approx (10.0f).margin (1e-3));
    CHECK (start->position.y == Approx (20.0f).margin (1e-3));
    CHECK (start->tangent.y == Approx (1.0f).margin (1e-3));

    // a closed path is not wrapped here, 1.5 stays at the end
    const auto end = ParticlePath::sample (*frame, 1.5f);
    const auto last = ParticlePath::sample (*frame, 1.0f);
    REQUIRE (end.has_value ());
    REQUIRE (last.has_value ());
    CHECK (end->position.x == Approx (last->position.x));
    CHECK (end->position.y == Approx (last->position.y));

    const auto broken = ParticlePath::sample (*frame, std::nanf (""));
    REQUIRE (broken.has_value ());
    CHECK (broken->position.x == Approx (start->position.x));
}

TEST_CASE ("The nearest point of a particle path stays inside its stretch") {
    namespace ParticlePath = WallpaperEngine::Render::Objects::ParticlePath;
    const PathCurve curve (pathOf ({ { 0, 0, 0 }, { 200, 0, 0 } }, 3));
    const auto frame = ParticlePath::frameOf (curve, glm::mat4 (1.0f));
    REQUIRE (frame.has_value ());

    const auto middle = ParticlePath::nearest (*frame, glm::vec3 (50.0f, 30.0f, 0.0f), 0.0f, 1.0f);
    REQUIRE (middle.has_value ());
    CHECK (*middle == Approx (0.25f).margin (1e-4));

    const auto limited = ParticlePath::nearest (*frame, glm::vec3 (50.0f, 30.0f, 0.0f), 1.0f, 0.5f);
    REQUIRE (limited.has_value ());
    CHECK (*limited == Approx (0.5f).margin (1e-4));

    CHECK_FALSE (ParticlePath::nearest (*frame, glm::vec3 (INFINITY, 0.0f, 0.0f), 0.0f, 1.0f).has_value ());
}

TEST_CASE ("The values of a path's points are properties and move its curve") {
    using namespace WallpaperEngine::Data;

    const auto object = JSON::JSON::parse (R"({"path": {"points": [
	{"id": 3, "position": "0 0 0", "mode": 1, "outgoing": "10 0 0"}, {"mode": 2},
	{"id": 5, "position": "100 0 0", "mode": 2, "incoming": {"script": "x", "value": "1 1 1"}},
	{"id": 6, "position": "200 0 0", "mode": 3}]}})");
    const auto path = Parsers::parsePath (object);
    const auto values = Parsers::parsePathValues (object, {});
    std::vector<std::string> keys;

    keys.reserve (values.size ());
    for (const auto& value : values) {
	keys.push_back (value.key);
    }

    CHECK (
	keys
	== std::vector<std::string> { "point3position", "point3outgoing", "point5position", "point5outgoing",
				      "point5incoming", "point6position" }
    );
    CHECK (Model::movedPath (*path, values) == nullptr);

    values[1].value->value->update (glm::vec3 (0.0f, 20.0f, 0.0f), Model::DynamicValue::Script);
    values[2].value->value->update (glm::vec3 (100.0f, 50.0f, 0.0f), Model::DynamicValue::Script);

    const auto moved = Model::movedPath (*path, values);

    REQUIRE (moved != nullptr);
    CHECK (moved->points[0].incoming == glm::vec3 (0.0f, -20.0f, 0.0f));
    CHECK (moved->points[1].position.y == 50.0f);
    CHECK (path->points[1].position.y == 0.0f);
    CHECK (Model::movedPath (*moved, values) == nullptr);

    values[2].value->value->update (glm::vec3 (NAN, 50.0f, 0.0f), Model::DynamicValue::Script);
    CHECK (Model::movedPath (*moved, values) == nullptr);
    values[2].value->value->update (glm::vec3 (0.0f, -100000008.0f, 0.0f), Model::DynamicValue::Script);
    CHECK (Model::movedPath (*moved, values) == nullptr);
    values[2].value->value->update (glm::vec3 (0.0f, 100000000.0f, 0.0f), Model::DynamicValue::Script);
    CHECK (Model::movedPath (*moved, values) != nullptr);
}

// live WE 2.9.74: a layer made by a script may carry the property of a point itself, it wins over the path's own
TEST_CASE ("A point's property on the layer wins over the one in its path") {
    using namespace WallpaperEngine::Data;

    const auto object = JSON::JSON::parse (R"({"point2position": "5 6 7", "path": {"points": [
	{"id": 1, "position": "0 0 0", "mode": 3}, {"id": 2, "position": "100 0 0", "mode": 3}]}})");
    const auto moved = Model::movedPath (*Parsers::parsePath (object), Parsers::parsePathValues (object, {}));

    REQUIRE (moved != nullptr);
    CHECK (moved->points[0].position == glm::vec3 (0.0f));
    CHECK (moved->points[1].position == glm::vec3 (5.0f, 6.0f, 7.0f));
}

TEST_CASE ("Where a curve stands still its direction runs across the points around") {
    using namespace WallpaperEngine::Data;

    // the handles of both ends lie on their points, so the curve starts and ends without a speed
    const auto object = JSON::JSON::parse (R"({"path": {"points": [
	{"id": 1, "position": "0 0 0", "mode": 2, "outgoing": "0 0 0"},
	{"id": 2, "position": "100 0 0", "mode": 2, "incoming": "0 40 0"}]}})");
    const PathCurve curve (*Parsers::parsePath (object));
    glm::vec3 position, tangent;

    REQUIRE (curve.evaluate (0.0f, position, tangent));
    CHECK (tangent.x == Approx (0.92848f).margin (1e-3));
    CHECK (tangent.y == Approx (0.37139f).margin (1e-3));
}
