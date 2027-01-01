#include <catch2/catch_test_macros.hpp>

#include <set>

#include "WallpaperEngine/Editor/PuppetSplice.h"

using nlohmann::json;
using WallpaperEngine::Editor::PuppetSplice::opened;

namespace {
// two rows of three squares, the points numbered from 1 row by row
json strip () {
    json vertices = json::array (), faces = json::array ();

    for (int y = 0; y < 3; y++) {
	for (int x = 0; x < 4; x++) {
	    vertices.push_back (
		{ { "id", y * 4 + x + 1 },
		  { "position", std::to_string (x * 10) + " " + std::to_string (y * 10) + " 0" } }
	    );
	}
    }

    for (int y = 0; y < 2; y++) {
	for (int x = 0; x < 3; x++) {
	    const int at = y * 4 + x;

	    faces.push_back ({ at, at + 1, at + 5 });
	    faces.push_back ({ at, at + 5, at + 4 });
	}
    }

    return { { "vertices", vertices }, { "faces", faces } };
}

std::set<size_t> facesWith (const json& puppet, int point) {
    std::set<size_t> found;

    for (size_t f = 0; f < puppet["faces"].size (); f++) {
	if (puppet["faces"][f].front () == point || puppet["faces"][f][1] == point || puppet["faces"][f][2] == point) {
	    found.insert (f);
	}
    }

    return found;
}
}

TEST_CASE ("marked edges of a locked mesh open", "[editor]") {
    json puppet = strip ();

    CHECK (opened (puppet) == puppet);

    puppet["spliceedges"] = { 1, 2 };
    puppet["duplicatedvertices"] = { { "6", { 13 } } };
    puppet["vertices"][5]["adjacentvertexids"] = { 5, 7 };
    puppet["vertices"][5]["duplicatedvertices"] = { 13 };

    SECTION ("a point between two cuts becomes two") {
	std::vector<size_t> origins;
	const json open = opened (puppet, &origins);

	CHECK (origins == std::vector<size_t> { 5 });
	REQUIRE (open["vertices"].size () == 13);
	CHECK (open["vertices"][12]["id"] == 13);
	CHECK (open["vertices"][12]["position"] == open["vertices"][5]["position"]);
	CHECK_FALSE (open["vertices"][5].contains ("adjacentvertexids"));
	CHECK_FALSE (open.contains ("spliceedges"));

	const std::set<size_t> kept = facesWith (open, 5), moved = facesWith (open, 12);

	CHECK (kept.size () + moved.size () == 6);
	CHECK (kept == std::set<size_t> { 6, 8, 9 });
	CHECK (moved == std::set<size_t> { 0, 1, 3 });
    }

    // the faces resourcecompiler64 gives the copy
    SECTION ("the cut goes through the points as they were moved by hand") {
	puppet["vertices"][5]["offset"] = "0 7 0";
	CHECK (facesWith (opened (puppet), 12) == std::set<size_t> { 0, 1, 3, 6, 8 });

	puppet["vertices"][5]["offset"] = "0 0 0";
	puppet["vertices"][6]["offset"] = "0 14 0";
	CHECK (facesWith (opened (puppet), 12) == std::set<size_t> { 0, 3 });
    }

    SECTION ("an end that is not in the mesh leaves the faces alone") {
	puppet["vertices"][5]["adjacentvertexids"] = { 5, 99 };

	const json open = opened (puppet);

	CHECK (open["vertices"].size () == 13);
	CHECK (open["faces"] == puppet["faces"]);
    }

    SECTION ("without marked edges nothing is opened") {
	puppet["spliceedges"] = json::array ();
	CHECK (opened (puppet) == puppet);
    }
}
