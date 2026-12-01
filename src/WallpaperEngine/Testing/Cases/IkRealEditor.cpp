#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdio>
#include <string>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Editor/ObjectTemplates.h"

using json = nlohmann::json;

// The real editor (2.8.42, Windows VM, project tbr, 2026-11-26) loaded this T shaped puppet (bones 0 -> 1 -> 2 and 3)
// with the IK settings below written into the bones' `constraints` by hand and wrote the sets and controllers when the
// puppet window was left (Skeleton > Confirm, after one earlier visit of the window: the sets of a visit are built from
// the flags the visit before loaded)
namespace {
json arm () {
    return { { "ik", true },
	     { "ikce", false },
	     { "ikd", 2 },
	     { "ikfe", false },
	     { "ikg", true },
	     { "ikm", "" },
	     { "ikr", true },
	     { "ikrd", 25 },
	     { "ikse", true },
	     { "m", 20.0 },
	     { "preset", "ik2limbs" },
	     { "re", false },
	     { "se", false },
	     { "tf", 20.0 } };
}

json puppetWith (const std::map<int, json>& constraints) {
    json bones = json::array (
	{ { { "id", 22 },
	    { "angles", "0.00000 -0.00000 0.00000" },
	    { "origin", "0.00000 -120.40680 0.00000" },
	    { "parent", nullptr } },
	  { { "id", 24 },
	    { "angles", "0.00000 -0.00000 0.00000" },
	    { "origin", "0.00000 39.41245 0.00000" },
	    { "parent", 0 } },
	  { { "id", 25 },
	    { "angles", "0.00000 -0.00000 0.00000" },
	    { "origin", "-109.92090 119.68362 0.00000" },
	    { "parent", 1 } },
	  { { "id", 26 },
	    { "angles", "0.00000 -0.00000 0.00000" },
	    { "origin", "109.92090 119.68362 0.00000" },
	    { "parent", 1 } } }
    );

    for (const auto& [index, value] : constraints) {
	bones[static_cast<size_t> (index)]["constraints"] = value;
    }

    return { { "bones", bones } };
}

// the real positions differ from ours in the fifth decimal (the editor multiplies the bones' matrices in float:
// 119.68359 for a bone it was given at 119.68362); everything else must be the same text
void matches (const json& got, const json& want) {
    float a[3];
    float b[3];

    REQUIRE (got.size () == want.size ());

    for (size_t i = 0; i < want.size (); i++) {
	REQUIRE (std::sscanf (got[i]["origin"].get<std::string> ().c_str (), "%f %f %f", a, a + 1, a + 2) == 3);
	REQUIRE (std::sscanf (want[i]["origin"].get<std::string> ().c_str (), "%f %f %f", b, b + 1, b + 2) == 3);
	CHECK (std::abs (a[0] - b[0]) < 1e-4f);
	CHECK (std::abs (a[1] - b[1]) < 1e-4f);
	CHECK (std::abs (a[2] - b[2]) < 1e-4f);
	CHECK (got[i]["angles"] == want[i]["angles"]);
	CHECK (got[i]["id"] == want[i]["id"]);
	CHECK (got[i]["name"] == want[i]["name"]);
	CHECK (got[i]["type"] == want[i]["type"]);
    }
}

json controller (int id, const char* origin, int type) {
    return {
	{ "angles", "0.00000 -0.00000 0.00000" }, { "id", id }, { "name", "" }, { "origin", origin }, { "type", type }
    };
}
}

TEST_CASE ("an IK arm on the last bone: one chain, a pole controller and a target", "[editor]") {
    json puppet = puppetWith ({ { 3, arm () } });

    WallpaperEngine::Editor::ObjectTemplates::addIkData (puppet);

    CHECK (
	puppet["iksets"]
	== json::parse (R"([{"bone": 0, "subbases": [{"bone": 0, "chains": [{"endbone": 3, "joints": [0, 1, 3]}]}]}])")
    );
    matches (
	puppet["controllers"],
	json::array (
	    { controller (26, "-65.08475 54.59884 0.00000", 1), controller (26, "109.92090 119.68359 0.00000", 0) }
	)
    );
}

TEST_CASE ("an arm without the orientation controller has no pole", "[editor]") {
    json off = arm ();
    json puppet;

    off["ikg"] = false;
    puppet = puppetWith ({ { 3, off } });
    WallpaperEngine::Editor::ObjectTemplates::addIkData (puppet);

    CHECK (
	puppet["iksets"]
	== json::parse (R"([{"bone": 0, "subbases": [{"bone": 0, "chains": [{"endbone": 3, "joints": [0, 1, 3]}]}]}])")
    );
    matches (puppet["controllers"], json::array ({ controller (26, "109.92090 119.68359 0.00000", 0) }));
}

TEST_CASE ("a rope asking for four joints on a three bone chain is the same chain as the arm", "[editor]") {
    json rope = arm ();
    json puppet;

    rope["ikm"] = "rope";
    rope["ge"] = true;
    rope["ikd"] = 3;
    rope["preset"] = "ikrope4";
    puppet = puppetWith ({ { 3, rope } });
    WallpaperEngine::Editor::ObjectTemplates::addIkData (puppet);

    CHECK (
	puppet["iksets"]
	== json::parse (R"([{"bone": 0, "subbases": [{"bone": 0, "chains": [{"endbone": 3, "joints": [0, 1, 3]}]}]}])")
    );
    matches (
	puppet["controllers"],
	json::array (
	    { controller (26, "-65.08475 54.59884 0.00000", 1), controller (26, "109.92090 119.68359 0.00000", 0) }
	)
    );
}

TEST_CASE ("two IK bones under one parent: a subbase at the branch, a target each, no pole", "[editor]") {
    json puppet = puppetWith ({ { 2, arm () }, { 3, arm () } });

    WallpaperEngine::Editor::ObjectTemplates::addIkData (puppet);

    CHECK (
	puppet["iksets"]
	== json::parse (R"([{"bone": 0, "subbases": [{"bone": 0, "chains": [{"endbone": 1, "joints": [0, 1]}]},
		{"bone": 1, "chains": [{"endbone": 2, "joints": [1, 2]}, {"endbone": 3, "joints": [1, 3]}]}]}])")
    );
    matches (
	puppet["controllers"],
	json::array (
	    { controller (25, "-109.92090 119.68359 0.00000", 0), controller (26, "109.92090 119.68359 0.00000", 0) }
	)
    );
}

TEST_CASE ("an angle limit outside every chain keeps its flag in the real editor's save", "[editor]") {
    const json limit = { { "ik", false }, { "ikce", true },
			 { "ikm", "" },   { "ikrmax", 3.14159265358979 },
			 { "ikrmin", 0 }, { "preset", "ikconstrained" },
			 { "re", false }, { "se", false } };
    json puppet = puppetWith ({ { 2, limit }, { 3, arm () } });

    WallpaperEngine::Editor::ObjectTemplates::addIkData (puppet);

    CHECK (
	puppet["iksets"]
	== json::parse (R"([{"bone": 0, "subbases": [{"bone": 0, "chains": [{"endbone": 3, "joints": [0, 1, 3]}]}]}])")
    );
    matches (
	puppet["controllers"],
	json::array (
	    { controller (26, "-65.08475 54.59884 0.00000", 1), controller (26, "109.92090 119.68359 0.00000", 0) }
	)
    );
    CHECK (puppet["bones"][2]["constraints"]["ikce"] == true);
}

TEST_CASE ("a bone with only `ik` true takes the native defaults: two parents, no orientation controller", "[editor]") {
    json puppet = puppetWith ({ { 3, json { { "ik", true } } } });

    WallpaperEngine::Editor::ObjectTemplates::addIkData (puppet);

    CHECK (
	puppet["iksets"]
	== json::parse (R"([{"bone": 0, "subbases": [{"bone": 0, "chains": [{"endbone": 3, "joints": [0, 1, 3]}]}]}])")
    );
    matches (puppet["controllers"], json::array ({ controller (26, "109.92090 119.68359 0.00000", 0) }));
}

TEST_CASE ("one parent makes a two joint chain even with the orientation controller on", "[editor]") {
    json puppet = puppetWith ({ { 3, json { { "ik", true }, { "ikd", 1 }, { "ikg", true } } } });

    WallpaperEngine::Editor::ObjectTemplates::addIkData (puppet);

    CHECK (
	puppet["iksets"]
	== json::parse (R"([{"bone": 1, "subbases": [{"bone": 1, "chains": [{"endbone": 3, "joints": [1, 3]}]}]}])")
    );
    matches (puppet["controllers"], json::array ({ controller (26, "109.92090 119.68359 0.00000", 0) }));
}

TEST_CASE ("a limb depth beyond the root stops at the root", "[editor]") {
    json puppet = puppetWith ({ { 3, json { { "ik", true }, { "ikd", 3 } } } });

    WallpaperEngine::Editor::ObjectTemplates::addIkData (puppet);

    CHECK (
	puppet["iksets"]
	== json::parse (R"([{"bone": 0, "subbases": [{"bone": 0, "chains": [{"endbone": 3, "joints": [0, 1, 3]}]}]}])")
    );
}
