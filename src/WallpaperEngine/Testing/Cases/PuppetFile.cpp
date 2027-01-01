#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Editor/PathSafety.h"
#include "WallpaperEngine/Editor/PuppetFile.h"

using nlohmann::json;
using namespace WallpaperEngine::Editor;

namespace {
json source () {
    return json::parse (R"({
	"version": "PUED0003",
	"animations": [{"id": 1, "bones": [{"id": 1}], "blendrules": [{"id": 1, "target": 0}]}],
	"puppet": {
	    "bones": [
		{"id": 0, "parent": -1, "name": "root"},
		{"id": 1, "parent": 0, "name": "arm", "blendrules": [{"target": "0", "blendmode": "origin"}]}
	    ],
	    "blendshapes": [{"id": 1, "settings": {"modifierbone": "1"}}],
	    "weights": [{"indices": "1 0 0 0", "weights": "0.7 0.3 0 0"}]
	}
    })");
}
}

TEST_CASE ("bone ids of a puppet file", "[editor]") {
    CHECK (PuppetFile::bonesIds ({}, 2, 30) == std::vector<int> { 30, 31 });
    CHECK (PuppetFile::bonesIds ({ 40, 0, 40 }, 3, 5) == std::vector<int> { 40, 41, 42 });
    CHECK (PuppetFile::pathFor ("models/a_puppet.mdl") == "models/a_puppet.json");
}

TEST_CASE ("a puppet file names bones by id and is read by position", "[editor]") {
    const json own = { { "sway", 3 } };
    const json file = PuppetFile::written (source (), { 31, 30 }, { 64, 32, "materials/a.json", "materials/a" }, own);
    const json& puppet = file["puppet"];

    CHECK (PuppetFile::idsOf (file) == std::vector<int> { 31, 30 });
    CHECK_FALSE (puppet["bones"][0].contains ("parent"));
    CHECK (puppet["bones"][1]["parent"] == 0);
    CHECK (puppet["bones"][1]["blendrules"][0]["target"] == "31");
    CHECK (puppet["blendshapes"][0]["settings"]["modifierbone"] == "30");
    CHECK (puppet["weights"][0]["indices"] == "30 31 31 31");
    CHECK (file["animations"][0]["blendrules"][0]["target"] == 31);
    CHECK (file["poses"].is_null ());

    const json back = PuppetFile::numbered (file);

    CHECK (back["puppet"]["weights"] == source ()["puppet"]["weights"]);
    CHECK (back["puppet"]["blendshapes"][0]["settings"]["modifierbone"] == "1");
    CHECK (back["animations"][0]["bones"][0]["id"] == 1);
}

TEST_CASE ("lost and repeated bone ids of a puppet file", "[editor]") {
    const json file = json::parse (R"({
	"version": "PUED0003",
	"animations": [{"id": 1, "bones": [{"id": 9}, {"id": 5}], "blendrules": [{"id": 7, "target": 9}]}],
	"poses": [{"bones": [{"id": 9}, {"id": 5}]}],
	"puppet": {
	    "bones": [{"id": 5}, {"id": 7}, {"id": 7}, {"id": 8}],
	    "referencepose": [{"id": 9}, {"id": 8}],
	    "blendshapes": [{"id": 1, "settings": {"modifierbone": "9"}}],
	    "weights": [{"indices": "8 7 9 5", "weights": "0.4 0.3 0.2 0.1"}]
	}
    })");
    const json back = PuppetFile::numbered (file);
    const json& puppet = back["puppet"];

    CHECK (PuppetFile::idsOf (back) == std::vector<int> { 0, 1, 2, 3 });
    CHECK (puppet["weights"][0]["indices"] == "3 2 0 0");
    CHECK (puppet["referencepose"] == json::array ({ { { "id", 3 } } }));
    CHECK (puppet["blendshapes"][0]["settings"]["modifierbone"] == "-1");
    CHECK (back["animations"][0]["bones"] == json::array ({ { { "id", 0 } } }));
    CHECK (back["animations"][0]["blendrules"].empty ());
    CHECK (back["poses"][0]["bones"].size () == 1);
}

TEST_CASE ("every version before the current one is converted", "[editor]") {
    for (const char* version : { "PUED0001", "PUED0002" }) {
	json file = source ();

	file["version"] = version;
	file["puppet"]["bones"][1]["constraints"] = { { "r", true }, { "se", true }, { "ri", 0 }, { "rs", 200 } };

	const json back = PuppetFile::numbered (file);

	CHECK (back["version"] == "PUED0003");
	CHECK (back["puppet"]["bones"][1]["constraints"]["ri"] == 30.0);
	CHECK (back["puppet"]["bones"][1]["constraints"]["rs"] == 150.0);
    }
}

TEST_CASE ("our settings in a puppet file end with a foreign change", "[editor]") {
    const json own = { { "sway", 3 }, { "share", 0.1 } };
    json file = json::parse (PuppetFile::written (source (), { 1, 2 }, {}, own).dump ());

    CHECK (PuppetFile::ownPart (file) == own);
    file["puppet"]["bones"][1]["name"] = "leg";
    CHECK (PuppetFile::ownPart (file).is_null ());
    CHECK (PuppetFile::ownPart (json::object ()).is_null ());
    CHECK (PuppetFile::numbered (json::object ()).is_null ());
}

TEST_CASE ("an expression from before WE 2.9 gets the matrix of the new one", "[editor]") {
    const auto upgraded = [] (const char* text) { return PuppetFile::expressionFromBefore29 (json::parse (text)); };

    CHECK (
	upgraded (R"({"id": 1, "blendshapes": {"4": 0.5}, "modifydefault": true})")
	== json::parse (R"({"id": 1, "blendshapematrix": [{"x": 1, "y": 0, "blendshapes": {"4": 0.5}}]})")
    );
    CHECK (
	upgraded (R"({"modifydefault": true, "blendshapematrix": [{"x": 0, "y": 0, "blendshapes": {"4": 1, "5": 1}},
						      {"x": 1, "y": 0, "blendshapes": {"4": 0.25}}]})")
	== json::parse (R"({"blendshapematrix": [{"x": 1, "y": 0, "blendshapes": {"4": 0.25, "5": 1}}]})")
    );

    const char* wide = R"({"xmin": -1, "modifydefault": %, "blendshapematrix": [
	{"x": -1, "y": 0, "blendshapes": {"4": 1}}, {"x": 0, "y": 0, "blendshapes": {"5": 1}}]})";
    const auto cells = [&] (const char* flag) {
	std::string text = wide;

	text.replace (text.find ('%'), 1, flag);

	return upgraded (text.c_str ())["blendshapematrix"].size ();
    };

    CHECK (cells ("true") == 2);
    CHECK (cells ("false") == 1);
    CHECK_FALSE (upgraded (R"({"id": 1, "modifydefault": true})").contains ("modifydefault"));
}

TEST_CASE ("a puppet moves with a picture of another size and stays where it is shown", "[editor]") {
    // the numbers are WE 2.9.74's (tools/wecompare/probes/puppet_resize.py)
    const json file = json::parse (R"({
	"editor": {"width": 574, "height": 650},
	"puppet": {
	    "bones": [{"id": 31, "origin": "0.5 37.5 0", "angles": "0 0 0.4"},
		      {"id": 30, "origin": "-251 -276 0", "angles": "0 0 0", "parent": 0},
		      {"id": 77, "origin": "100 -50 0", "angles": "0 0 -0.6"}],
	    "referencepose": [{"id": 31, "alpha": 1.0, "transform": "1 0 0 0 0 1 0 0 0 0 1 0 -10 25 0 1"}],
	    "weights": [{"localpos": "-256 -222 0"}],
	    "vertices": [{"position": "10 20 0", "uvs": "0.5 0.5"}]},
	"animations": [{"bones": [{"id": 31}, {"id": 30}, {"id": 77, "origin": {"c0": [{"frame": 0, "value": -1.0}]}}]}]
    })");
    const auto moved = PuppetFile::resized (file, 700, 760);

    REQUIRE (moved);

    const json& puppet = (*moved)["puppet"];
    const json& bones = (*moved)["animations"][0]["bones"];

    CHECK ((*moved)["editor"] == json::parse (R"({"width": 700, "height": 760})"));
    CHECK (puppet["bones"][0]["origin"] == "-62.5 92.5 0");
    CHECK (puppet["bones"][1]["origin"] == "-314 -221 0");
    CHECK (puppet["weights"][0]["localpos"] == "-319 -167 0");
    CHECK (puppet["vertices"][0]["position"] == "-53 75 0");
    CHECK (puppet["vertices"][0]["uvs"] == "0.41 0.427632");
    REQUIRE (puppet["referencepose"].size () == 2);
    CHECK (puppet["referencepose"][0]["transform"] == "1 0 0 0 0 1 0 0 0 0 1 0 26.608833 -50.191711 0 1");
    CHECK (puppet["referencepose"][1]["transform"] == "1 0 0 0 0 1 0 0 0 0 1 0 83.051483 -9.820984 0 1");
    CHECK (bones[0]["origin"]["c0"][0]["value"] == 53.0);
    CHECK (bones[0]["origin"]["c1"][0]["value"] == -30.0);
    CHECK_FALSE (bones[1].contains ("origin"));
    CHECK (bones[2]["origin"]["c0"][0]["value"] == 62.0);
    CHECK (bones[2]["origin"]["c1"][0]["value"] == -55.0);
    CHECK (*PuppetFile::resized (file, 574, 650) == file);
}

TEST_CASE ("a grown sheet with appearances keeps its geometry and moves the origin", "[editor]") {
    const json file = json::parse (R"({
	"editor": {"width": 364, "height": 379},
	"puppet": {
	    "bones": [{"id": 32, "origin": "-86 -16.5 0"}],
	    "vertices": [{"position": "10 20 0", "uvs": "0.5 0.5"}],
	    "appearancegroups": [{"appearances": [
		{"offset": "0 70", "shapes": [{"bounds": {"x": 78, "y": 318, "width": 83, "height": 37}}]}]}]}
    })");
    const auto grown = PuppetFile::resized (file, 480, 460);

    REQUIRE (grown);
    CHECK ((*grown)["editor"]["textureorigin"] == "-182 189.5");
    CHECK ((*grown)["puppet"]["bones"][0]["origin"] == "-86 -16.5 0");
    CHECK ((*grown)["puppet"]["vertices"][0]["position"] == "10 20 0");
    CHECK (PuppetFile::resized (file, 354, 369));
    CHECK_FALSE (PuppetFile::resized (file, 344, 319));

    const json middle = PuppetFile::centred (*grown);

    CHECK (middle["editor"]["textureorigin"] == "-240 230");
    CHECK (middle["puppet"]["bones"][0]["origin"] == "-144 24 0");
    CHECK (middle["puppet"]["vertices"][0]["position"] == "-48 60.5 0");
    CHECK (PuppetFile::centred (middle) == middle);
}

TEST_CASE ("file names are made as WE's editor makes them", "[editor]") {
    using WallpaperEngine::Editor::windowsFileName;

    CHECK (windowsFileName ("my sheet: 'a'") == "my_sheet___a_");
    CHECK (windowsFileName ("end..") == "end._");
    CHECK (windowsFileName ("CON") == "CON_");
    CHECK (windowsFileName ("lpt1.old.x") == "lpt1_.old.x");
    CHECK (windowsFileName ("com0") == "com0");
    CHECK (windowsFileName ("console") == "console");
    CHECK (windowsFileName ("") == "_");
}
