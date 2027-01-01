#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include "ExpressionFixtures.h"
#include "TestSupport.h"
#include "WallpaperEngine/Editor/AppearanceEdit.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"
#include "WallpaperEngine/Editor/PuppetMesh.h"

using nlohmann::json;
using namespace WallpaperEngine::Editor;
namespace Mesh = PuppetMesh;

namespace {
// 0 1 2
// 3 4 5    two triangles in every square
// 6 7 8
Mesh::Mesh grid (uint32_t size = 3) {
    Mesh::Mesh mesh;

    for (uint32_t y = 0; y < size; y++) {
	for (uint32_t x = 0; x < size; x++) {
	    Mesh::addPoint (mesh, { static_cast<float> (x * 10), static_cast<float> ((size - 1 - y) * 10) });
	}
    }

    for (uint32_t at = 0; at + size < size * size; at++) {
	if (at % size + 1 < size) {
	    mesh.faces.push_back ({ at, at + size, at + 1 });
	    mesh.faces.push_back ({ at + 1, at + size, at + size + 1 });
	}
    }

    return mesh;
}

double areaOf (const Mesh::Mesh& mesh) {
    double area = 0.0;

    for (const auto& [a, b, c] : Mesh::triangles (mesh)) {
	const auto &p = mesh.points[a], &q = mesh.points[b], &r = mesh.points[c];

	area += std::abs ((q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0])) / 2.0;
    }

    return area;
}

struct Picture {
    int width, height;
    std::vector<uint8_t> alpha;

    Picture (int w, int h) : width (w), height (h), alpha (static_cast<size_t> (w) * static_cast<size_t> (h), 0) { }

    void box (int x, int y, int w, int h) {
	for (int row = y; row < y + h; row++) {
	    std::fill_n (alpha.begin () + row * width + x, w, uint8_t { 255 });
	}
    }

    [[nodiscard]] PuppetPicture view () const { return { width, height, alpha.data () }; }
};

json skeleton (const Picture& picture) {
    json source = ObjectTemplates::skeletonPuppet ({ { -20.0f, 0.0f }, { 20.0f, 0.0f } }, { -1, 0 }, 1, 0.0, 0);

    source["puppet"]["material"] = "m";
    source["materialbasedirectory"] = "materials/";
    source["puppet"]["weights"] = automaticPuppetWeights (source, picture.view ());

    return source;
}
}

TEST_CASE ("puppet expressions compile to the original's file", "[editor]") {
    for (const auto& fixture : EXPRESSION_FIXTURES) {
	CAPTURE (fixture.name);

	const std::vector<uint8_t> alpha (256 * 128, 0);
	const PuppetPicture picture { 256, 128, alpha.data () };
	const auto made = compilePuppet (json::parse (fixture.source), &picture);

	CHECK (made.size () == fixture.size);
	CHECK (WallpaperEngine::Testing::fnv (made) == fixture.hash);
    }
}

TEST_CASE ("points, edges and faces of a puppet mesh", "[editor]") {
    Mesh::Mesh mesh = grid ();

    REQUIRE (Mesh::edges (mesh).size () == 16);
    CHECK (Mesh::borderPoints (mesh).size () == 8);
    CHECK (areaOf (mesh) == Catch::Approx (400.0));

    SECTION ("a removed inner point leaves one face") {
	Mesh::removePoints (mesh, { 4 });
	CHECK (mesh.points.size () == 8);
	CHECK (mesh.ids == std::vector<int> { 1, 2, 3, 4, 6, 7, 8, 9 });
	CHECK (mesh.faces.size () == 3);
	CHECK (areaOf (mesh) == Catch::Approx (400.0));
    }

    SECTION ("a removed corner takes its face along") {
	Mesh::removePoints (mesh, { 0 });
	CHECK (areaOf (mesh) == Catch::Approx (350.0));
    }

    SECTION ("a removed point on a straight side changes nothing about the outline") {
	Mesh::removePoints (mesh, { 1 });
	CHECK (areaOf (mesh) == Catch::Approx (400.0));
    }

    SECTION ("everything removed") {
	Mesh::removePoints (mesh, { 0, 1, 2, 3, 4, 5, 6, 7, 8 });
	CHECK (mesh.empty ());
	CHECK (mesh.points.empty ());
    }

    SECTION ("edges") {
	Mesh::removeEdges (mesh, { { 3, 1 } });
	CHECK (mesh.faces.size () == 7);
	CHECK (mesh.faces[0].size () == 4);
	CHECK (areaOf (mesh) == Catch::Approx (400.0));
	Mesh::removeEdges (mesh, { { 0, 1 } });
	CHECK (mesh.faces.size () == 6);
	CHECK (areaOf (mesh) == Catch::Approx (300.0));
	CHECK (mesh.points.size () == 8);
    }

    SECTION ("all edges of a point") {
	Mesh::removeEdges (mesh, { { 4, 1 }, { 4, 2 }, { 4, 3 }, { 4, 5 }, { 4, 6 }, { 4, 7 } });
	CHECK (mesh.points.size () == 8);
	CHECK (areaOf (mesh) == Catch::Approx (400.0));
    }

    SECTION ("faces around one that stays") {
	// 5 x 5 squares: the ring around the middle one becomes one face, which needs one of its edges
	Mesh::Mesh wide = grid (6);
	std::vector<Mesh::Edge> ring;
	const auto inRing
	    = [] (uint32_t point) { return point % 6 >= 1 && point % 6 <= 4 && point >= 6 && point < 30; };
	const auto inMiddle = [] (uint32_t point) { return point == 14 || point == 15 || point == 20 || point == 21; };

	for (const auto& [a, b] : Mesh::edges (wide)) {
	    if (inRing (a) && inRing (b) && inMiddle (a) != inMiddle (b)) {
		ring.emplace_back (a, b);
	    }
	}

	// the corners of the ring have a diagonal of their own
	for (const auto& [a, b] : { Mesh::Edge { 8, 13 }, Mesh::Edge { 22, 27 } }) {
	    ring.emplace_back (a, b);
	}

	Mesh::removeEdges (wide, ring);
	CHECK (areaOf (wide) == Catch::Approx (2500.0));

	const size_t points = wide.points.size ();

	for (const uint32_t point : { 14u, 8u, 9u }) {
	    Mesh::Mesh less = wide;

	    Mesh::removeEdges (less, { { 7, 8 }, { 8, 9 }, { 9, 10 } });
	    CHECK (areaOf (less) == Catch::Approx (2500.0));
	    Mesh::removePoints (less, { point });
	    CHECK (less.points.size () == points - 1);
	    CHECK (areaOf (less) == Catch::Approx (2500.0));
	}
    }

    SECTION ("faces") {
	Mesh::removeFaces (mesh, { 0, 1 });
	CHECK (mesh.points.size () == 8);
	CHECK (areaOf (mesh) == Catch::Approx (300.0));
    }

    SECTION ("inner points and reducing") {
	Mesh::Mesh reduced = mesh;

	Mesh::removeInnerPoints (mesh, {});
	CHECK (mesh.points.size () == 8);
	Mesh::reducePoints (reduced, { 0 });
	CHECK (reduced.points.size () == 7);
    }

    SECTION ("cut open") {
	Mesh::openEdges (mesh, { { 1, 4 }, { 4, 7 } });
	CHECK (mesh.points.size () == 10);
	CHECK (Mesh::pieces (mesh).second == 1);
	CHECK (areaOf (mesh) == Catch::Approx (400.0));

	Mesh::Mesh slit = grid ();

	Mesh::openEdges (slit, { { 1, 4 } });
	CHECK (slit.points.size () == 9);

	Mesh::openEdges (slit, { { 1, 4 }, { 3, 4 }, { 4, 5 } });
	CHECK (slit.points.size () == 11);
    }

    SECTION ("a new face") {
	const uint32_t tip = Mesh::addPoint (mesh, { 30.0f, 15.0f });

	CHECK (mesh.ids.back () == 10);
	CHECK (Mesh::addFace (mesh, { 2, 5, tip }));
	CHECK (areaOf (mesh) == Catch::Approx (450.0));
	CHECK_FALSE (Mesh::addFace (mesh, { 2, 5, 8 }));
	CHECK_FALSE (Mesh::addFace (mesh, { 0, 1 }));
	CHECK_FALSE (Mesh::addFace (mesh, { 0, 8, 2, 6 }));
    }

    SECTION ("written and read") {
	CHECK (Mesh::read (Mesh::write (mesh)) == mesh);
	CHECK (Mesh::read (json ()).empty ());
	CHECK (Mesh::read ({ { "points", { { 0, 0 } } }, { "ids", { 1 } }, { "faces", { { 0, 1, 2 } } } }).empty ());
	CHECK (Mesh::write (Mesh::Mesh {}).is_null ());
    }
}

TEST_CASE ("a locked puppet mesh compiles and keeps its weights", "[editor]") {
    Picture picture (96, 64);

    picture.box (8, 8, 80, 48);

    const PuppetPicture view = picture.view ();

    const json source = skeleton (picture);
    Mesh::Mesh mesh = Mesh::lock (source, picture.view ());
    const json whole = Mesh::applied (source, mesh, picture.view ());

    CHECK (whole["puppet"]["weights"] == source["puppet"]["weights"]);
    CHECK_FALSE (compilePuppet (whole, &view).empty ());

    Mesh::removeInnerPoints (mesh, {});

    const json edited = Mesh::applied (source, mesh, picture.view ());

    CHECK (edited["puppet"]["vertices"].size () == mesh.points.size ());
    CHECK (edited["puppet"]["vertices"][0]["id"] == mesh.ids[0]);
    CHECK_FALSE (compilePuppet (edited, &view).empty ());
}

TEST_CASE ("islands and coverage of appearances on a locked mesh", "[editor]") {
    Picture picture (128, 64);

    picture.box (10, 10, 20, 20);
    picture.box (50, 10, 20, 20);
    picture.box (90, 10, 20, 20);

    const PuppetPicture view = picture.view ();
    const auto sheet = PuppetAppearances::shapesOf (view);
    json groups = json::array ();

    REQUIRE (sheet.shapes.size () == 3);
    AppearanceEdit::addGroup (groups, { 1 }, sheet, "eye", "open");
    AppearanceEdit::addAppearance (groups, 0, { 2 }, sheet, "closed");

    const auto quad = [&picture] (Mesh::Mesh& mesh, float x, float y, float size) {
	const float left = x - picture.width / 2.0f, top = picture.height / 2.0f - y;
	const uint32_t a = Mesh::addPoint (mesh, { left, top });

	Mesh::addPoint (mesh, { left, top - size });
	Mesh::addPoint (mesh, { left + size, top - size });
	Mesh::addPoint (mesh, { left + size, top });
	mesh.faces.push_back ({ a, a + 1, a + 2, a + 3 });
    };
    const auto check = [&] (const Mesh::Mesh& mesh) {
	json source = skeleton (picture);

	source["puppet"]["appearancegroups"] = groups;
	source["puppet"].erase ("weights");

	const json made = Mesh::applied (source, mesh, picture.view ());

	CHECK_FALSE (compilePuppet (made, &view).empty ());

	return std::pair { made["puppet"]["appearancegroups"][0],
			   Mesh::coverageOf (made["puppet"]["appearancegroups"][0], mesh, sheet, 4) };
    };
    Mesh::Mesh mesh;

    SECTION ("one mesh") {
	quad (mesh, 8, 8, 24);
	quad (mesh, 88, 8, 24);

	const auto [group, coverage] = check (mesh);

	CHECK (group["vertexislands"] == json::array ({ 9 }));
	CHECK (group["sourceislands"].empty ());
	CHECK_FALSE (coverage.unsafe);
	CHECK_FALSE (coverage.overflow);
    }

    SECTION ("pieces chosen by hand") {
	quad (mesh, 48, 8, 24);
	quad (mesh, 8, 8, 24);
	quad (mesh, 88, 8, 24);
	Mesh::pickIslands (groups[0], { 10, 11 }, { 9 }, mesh);

	const auto [group, coverage] = check (mesh);

	CHECK (group["vertexislands"] == json::array ({ 10, 11 }));
	CHECK (group["sourceislands"] == json::array ({ 9 }));
	CHECK_FALSE (group.contains (Mesh::PICKED));

	// whichever of its points goes away
	for (uint32_t point = 0; point < mesh.points.size (); point++) {
	    Mesh::Mesh fewer = mesh;

	    Mesh::removePoints (fewer, { point });

	    const json kept = Mesh::withIslands (groups, fewer, sheet)[0];

	    CHECK (kept["vertexislands"] == json::array ({ 10, 11 }));
	    CHECK (kept["sourceislands"] == json::array ({ 9 }));
	}

	// a face between a piece of each list makes them one
	Mesh::Mesh bridged = mesh;

	REQUIRE (Mesh::addFace (bridged, { 0, 1, 4 }));

	const json joined = Mesh::withIslands (groups, bridged, sheet)[0];

	CHECK (joined["vertexislands"] == json::array ({ 9, 10 }));
	CHECK (joined["sourceislands"].empty ());

	Mesh::removeFaces (mesh, { 0 });

	const json left = Mesh::withIslands (groups, mesh, sheet)[0];
	const auto [piece, count] = Mesh::pieces (mesh);

	CHECK (left["vertexislands"].size () == 2);
	CHECK (left["sourceislands"].size () == static_cast<size_t> (count - 2));
    }

    SECTION ("a mesh that is too small") {
	quad (mesh, 10, 10, 15);

	const auto [group, coverage] = check (mesh);

	CHECK (coverage.overflow);
	CHECK_FALSE (coverage.unsafe);
    }

    SECTION ("a mesh on the next drawing") {
	quad (mesh, 8, 8, 46);

	const auto [group, coverage] = check (mesh);

	CHECK (coverage.unsafe);
    }

    SECTION ("a mesh that cannot carry the drawings is refused") {
	using Catch::Matchers::StartsWith;

	CHECK (Mesh::islandProblem (groups, mesh, sheet).empty ());
	quad (mesh, 48, 8, 24);
	CHECK_THAT (Mesh::islandProblem (groups, mesh, sheet), StartsWith ("Assign the existing geometry"));

	groups[0]["type"] = "mesh";
	CHECK_THAT (Mesh::islandProblem (groups, mesh, sheet), StartsWith ("An appearance needs independent"));

	quad (mesh, 8, 8, 24);
	quad (mesh, 88, 8, 24);
	CHECK (Mesh::islandProblem (groups, mesh, sheet).empty ());

	Mesh::Mesh wide;

	quad (wide, 8, 8, 64);
	CHECK_THAT (Mesh::islandProblem (groups, wide, sheet), StartsWith ("A geometry island covers"));
    }

    SECTION ("separate meshes") {
	groups[0]["type"] = "mesh";
	quad (mesh, 8, 8, 24);
	quad (mesh, 48, 8, 24);

	const auto [group, coverage] = check (mesh);

	CHECK (group["appearances"][0]["vertexislands"] == json::array ({ 9 }));
	CHECK (group["appearances"][1]["vertexislands"] == json::array ({ 10 }));
	CHECK_FALSE (coverage.overflow);
	CHECK_FALSE (coverage.unsafe);
    }
}
