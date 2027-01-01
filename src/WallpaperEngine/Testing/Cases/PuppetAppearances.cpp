#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include "AppearanceFixtures.h"
#include "TestSupport.h"
#include "WallpaperEngine/Editor/AppearanceEdit.h"
#include "WallpaperEngine/Editor/PathEdit.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"

using nlohmann::json;
using namespace WallpaperEngine::Editor;

namespace {
constexpr int WIDTH = 256;
constexpr int HEIGHT = 128;

struct Box {
    int x, y, width, height;
};

// a body and three eyes, like compile_appearances.py's sheet
struct Artwork {
    std::vector<uint8_t> alpha = std::vector<uint8_t> (static_cast<size_t> (WIDTH) * HEIGHT, 0);

    Artwork () {
	for (const Box& box :
	     { Box { 10, 10, 80, 100 }, Box { 120, 20, 30, 20 }, Box { 160, 22, 34, 20 }, Box { 205, 30, 30, 26 } }) {
	    draw (box);
	}
    }

    void draw (const Box& box) {
	for (int y = box.y; y < box.y + box.height; y++) {
	    for (int x = box.x; x < box.x + box.width; x++) {
		alpha[static_cast<size_t> (y) * WIDTH + static_cast<size_t> (x)] = 255;
	    }
	}
    }

    [[nodiscard]] PuppetPicture picture () const { return { WIDTH, HEIGHT, alpha.data () }; }
};
}

TEST_CASE ("puppets with appearances compile to the original's file", "[editor]") {
    const Artwork artwork;
    const PuppetPicture picture = artwork.picture ();
    MaskPicture mask { WIDTH, HEIGHT, std::vector<uint8_t> (static_cast<size_t> (WIDTH) * HEIGHT * 4, 0) };

    for (int y = 22; y < 42; y++) {
	for (int x = 160; x < 194; x++) {
	    for (size_t channel = 0; channel < 4; channel++) {
		mask.rgba[(static_cast<size_t> (y) * WIDTH + static_cast<size_t> (x)) * 4 + channel] = 255;
	    }
	}
    }

    const PuppetMasks masks { { "mask", mask } };

    for (const AppearanceFixture& fixture : APPEARANCE_FIXTURES) {
	CAPTURE (fixture.name);

	const auto mdl = compilePuppet (json::parse (fixture.source), &picture, &masks);

	CHECK (mdl.size () == fixture.size);
	CHECK (WallpaperEngine::Testing::fnv (mdl) == fixture.hash);
    }
}

TEST_CASE ("the shapes of a picture and how they are found again", "[editor]") {
    Artwork artwork;

    artwork.draw ({ 100, 5, 2, 2 });
    artwork.draw ({ 102, 7, 2, 2 });

    const auto sheet = PuppetAppearances::shapesOf (artwork.picture ());

    REQUIRE (sheet.shapes.size () == 5);
    CHECK (sheet.shapes[0].width == 4);

    for (uint32_t label = 1; label <= sheet.shapes.size (); label++) {
	CHECK (PuppetAppearances::find (PuppetAppearances::describe (sheet.shapes[label - 1]), sheet) == label);
    }

    const json eye { { "anchors", { { 119, 19 } } },
		     { "bounds", { { "x", 118 }, { "y", 18 }, { "width", 30 }, { "height", 20 } } } };
    const json nowhere { { "anchors", { { 60, 120 } } }, { "bounds", eye["bounds"] } };
    const json two { { "anchors", { { 125, 25 }, { 165, 25 } } }, { "bounds", eye["bounds"] } };

    CHECK (PuppetAppearances::find (eye, sheet) == sheet.labels[25 * WIDTH + 125]);
    CHECK (PuppetAppearances::find (nowhere, sheet) == 0);
    CHECK (PuppetAppearances::find (two, sheet) == 0);

    const auto changed = [&eye] (const char* key, const json& value) {
	json shape = eye;
	shape["bounds"][key] = value;

	return shape;
    };

    CHECK (PuppetAppearances::find (changed ("x", 118.0), sheet) != 0);
    CHECK (PuppetAppearances::find (changed ("x", 118.5), sheet) == 0);
    CHECK (PuppetAppearances::find (changed ("y", -1), sheet) == 0);
    CHECK (PuppetAppearances::find (changed ("width", 0), sheet) == 0);
    CHECK (PuppetAppearances::find (changed ("width", 2147483647), sheet) == 0);
    CHECK (
	PuppetAppearances::find (json { { "anchors", { { 119, 4294967296 } } }, { "bounds", eye["bounds"] } }, sheet)
	== 0
    );
}

TEST_CASE ("the Appearances window's groups", "[editor]") {
    const Artwork artwork;
    const auto sheet = PuppetAppearances::shapesOf (artwork.picture ());
    const auto labelAt = [&sheet] (int x, int y) { return sheet.labels[static_cast<size_t> (y) * WIDTH + x]; };
    const uint32_t first = labelAt (125, 25), second = labelAt (165, 25), third = labelAt (210, 35);
    json groups = json::array ();

    CHECK (AppearanceEdit::addGroup (groups, {}, sheet, "eyes", "Reference") == -1);
    REQUIRE (AppearanceEdit::addGroup (groups, { first }, sheet, "eyes", "Reference") == 0);
    REQUIRE (AppearanceEdit::addAppearance (groups, 0, { second }, sheet, "closed") == 1);
    CHECK (groups[0]["appearances"][1]["offset"] == "40 2");
    CHECK (AppearanceEdit::problem (groups, sheet).empty ());
    CHECK_NOTHROW (PuppetAppearances::read (groups, sheet));

    AppearanceEdit::align (groups[0], groups[0]["appearances"][1], sheet, 3.0, -2.0);
    CHECK (groups[0]["appearances"][1]["offset"] == "37 4");
    CHECK (AppearanceEdit::alignment (groups[0], groups[0]["appearances"][1], sheet)[1] == -2.0);
    AppearanceEdit::align (groups[0], groups[0]["appearances"][0], sheet, 3.0, 3.0);
    CHECK (groups[0]["appearances"][0]["offset"] == "0 0");
    CHECK_FALSE (AppearanceEdit::marginReached (groups[0], sheet, 2));
    CHECK (AppearanceEdit::marginReached (groups[0], sheet, 30));

    AppearanceEdit::addAppearance (groups, 0, { second }, sheet, "again");
    CHECK (AppearanceEdit::unresolved (groups, sheet).size () == 2);
    CHECK_FALSE (AppearanceEdit::problem (groups, sheet).empty ());
    CHECK_THROWS (PuppetAppearances::read (groups, sheet));
    AppearanceEdit::replaceShapes (groups[0]["appearances"][2], { third }, sheet);
    CHECK (AppearanceEdit::unresolved (groups, sheet).empty ());

    const json keys = json::array (
	{ { { "id", 1 },
	    { "animation",
	      json::array (
		  { { { "frame", 0 }, { "value", 3 } }, { { "frame", 4 }, { "value", 4 } }, { { "value", 3 } } }
	      ) } },
	  { { "id", 77 }, { "animation", { { { "frame", 0 }, { "value", 3 } } } } } }
    );

    groups[0]["default"] = 4;
    const uint64_t used = AppearanceEdit::highestId (groups);

    CHECK (AppearanceEdit::removeAppearance (groups[0], 2));
    CHECK (AppearanceEdit::highestId (groups) == used - 1);

    json more = groups;

    REQUIRE (AppearanceEdit::addAppearance (more, 0, { third }, sheet, "new", used) == 2);
    CHECK (more[0]["appearances"][2]["id"] == used + 1);
    CHECK (groups[0]["default"] == groups[0]["reference"]);
    CHECK_FALSE (AppearanceEdit::removeAppearance (groups[0], 0));

    const json kept = AppearanceEdit::selectionsFor (keys, groups);

    REQUIRE (kept.size () == 1);
    CHECK (kept[0]["animation"].size () == 1);

    groups[0]["appearances"][0]["name"] = " ";
    CHECK_FALSE (AppearanceEdit::problem (groups, sheet).empty ());
}

TEST_CASE ("weights and the locked mesh of a puppet with appearances", "[editor]") {
    const Artwork artwork;
    const PuppetPicture picture = artwork.picture ();

    for (const AppearanceFixture& fixture : APPEARANCE_FIXTURES) {
	const std::string name = fixture.name;

	if (name != "auto_uv_clip" && name != "auto_mesh_bare") {
	    continue;
	}

	CAPTURE (name);

	json source = json::parse (fixture.source);

	source["puppet"]["weights"] = automaticPuppetWeights (source, picture);

	const bool mesh = name == "auto_mesh_bare";
	size_t painted = 0;

	for (const auto& sample : source["puppet"]["weights"]) {
	    painted += sample.contains ("appearance") ? 1 : 0;
	}

	CHECK ((painted > 0) == mesh);
	CHECK (smoothPuppetWeights (source, picture).size () == source["puppet"]["weights"].size ());

	const json locked = lockedPuppetSource (source, picture);
	const json& group = locked["puppet"]["appearancegroups"][0];

	CHECK (group["vertexislands"].size () == (mesh ? 0 : 1));
	CHECK (group["appearances"][1]["vertexislands"].size () == (mesh ? 1 : 0));

	const auto again = compilePuppet (locked, &picture);

	CHECK_FALSE (again.empty ());
	CHECK (unlockedPuppetSource (locked)["puppet"]["appearancegroups"][0]["vertexislands"].empty ());
    }
}

TEST_CASE ("a path's progress as a timeline", "[editor]") {
    const json once = PathEdit::travelAnimation ({ 5.0, "single", false, true });

    CHECK (once["options"]["length"] == 150);
    CHECK (once["options"]["fps"].get<double> () == Catch::Approx (30.0));
    CHECK (once["c0"][1]["value"] == 1);
    CHECK (once["c0"][0]["front"]["enabled"] == true);
    CHECK (PathEdit::travelAnimation ({ 0.01, "loop", true, false })["options"]["length"] == 1);
    CHECK (PathEdit::travelAnimation ({ 0.0, "loop", true, false }).is_null ());
    CHECK (PathEdit::travelAnimation ({ 1e9, "loop", true, false }).is_null ());

    json object {
	{ "pathprogress", { { "value", 0 }, { "animation", once } } },
	{ "alpha",
	  { { "value", 1 },
	    { "animation", { { "options", { { "parent", { { "key", "pathprogress" } } }, { "rate", 2 } } } } } } }
    };

    PathEdit::detachClocks (object, "pathprogress");
    CHECK_FALSE (object["alpha"]["animation"]["options"].contains ("parent"));
    CHECK_FALSE (object["alpha"]["animation"]["options"].contains ("rate"));
    CHECK (object["alpha"]["animation"]["options"]["length"] == 150);
}
