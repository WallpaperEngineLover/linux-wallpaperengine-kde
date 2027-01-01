#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Data/Parsers/ProjectParser.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PuppetAttachments.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"
#include "WallpaperEngine/Editor/SceneDocument.h"
#include "WallpaperEngine/FileSystem/Container.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Editor;
using nlohmann::json;

TEST_CASE ("new objects have the keys the editor gives a fresh one", "[editor]") {
    const auto spot = ObjectTemplates::light ("lspot", 10, 20, 30);

    CHECK (spot.at ("light") == "lspot");
    CHECK (spot.at ("origin") == "10.00000 20.00000 30.00000");
    CHECK (spot.contains ("innercone"));
    CHECK (spot.contains ("outercone"));
    CHECK_FALSE (ObjectTemplates::light ("lpoint", 0, 0, 0).contains ("innercone"));
    CHECK (ObjectTemplates::light ("ldirectional", 0, 0, 0).contains ("cascadedistance2"));
    CHECK_THROWS_WITH (ObjectTemplates::light ("lcone", 0, 0, 0), Catch::Matchers::ContainsSubstring ("lcone"));

    const auto sound = ObjectTemplates::sound ("birds", { "sounds/birds.mp3" });

    CHECK (sound.at ("playbackmode") == "loop");
    CHECK (sound.at ("sound").size () == 1);
    CHECK (ObjectTemplates::text ("hello", 5, 6).at ("text") == "hello");
    CHECK (ObjectTemplates::particleSystem ("rain", 1, 2).at ("particle") == "particles/rain.json");
    CHECK (ObjectTemplates::solidLayer ("bg", 100, 50, 50, 25).at ("size") == "100.00000 50.00000");
}

TEST_CASE ("the utility layers have the keys of the smallest such object of the library", "[editor]") {
    const auto adjustable
	= ObjectTemplates::compositionLayer ("composelayer", "Adjustable Composition Layer", 512, 256, 960, 540);

    CHECK (adjustable.at ("image") == "models/util/composelayer.json");
    CHECK (adjustable.at ("origin") == "960.00000 540.00000 0.00000");
    CHECK (adjustable.at ("size") == "512.00000 256.00000");

    const auto whole
	= ObjectTemplates::compositionLayer ("projectlayer", "Full Composition Layer", 1920, 1080, 960, 540);

    CHECK (whole.at ("image") == "models/util/projectlayer.json");
    CHECK (whole.at ("size") == "1920.00000 1080.00000");
    CHECK (whole.at ("castshadow") == false);

    const auto post
	= ObjectTemplates::compositionLayer ("fullscreenlayer", "Post-processing Layer", 1920, 1080, 960, 540);

    CHECK (post.at ("image") == "models/util/fullscreenlayer.json");
    CHECK_FALSE (post.contains ("origin"));
    CHECK_FALSE (post.contains ("size"));
    CHECK (post.at ("parallaxDepth") == "0.00000 0.00000");
    CHECK_THROWS_WITH (
	ObjectTemplates::compositionLayer ("solidlayer", "x", 1, 1, 0, 0),
	Catch::Matchers::ContainsSubstring ("solidlayer")
    );

    const auto group = ObjectTemplates::transformLayer ("Transform", 10, 20);

    CHECK (group.at ("origin") == "10.00000 20.00000 0.00000");
    CHECK_FALSE (group.contains ("image"));
    CHECK_FALSE (group.contains ("particle"));
}

TEST_CASE ("a scene of the new objects is read by the engine's loader", "[editor]") {
    auto document = SceneDocument::blank2D (1920, 1080);

    document.addObject (ObjectTemplates::solidLayer ("background", 1920, 1080, 960, 540, "0.20000 0.30000 0.50000"));
    document.addObject (ObjectTemplates::light ("lpoint", 960, 540, 100));

    const WallpaperEngine::Testing::TempDir dir ("lwe-templates-test");
    const auto root = std::filesystem::canonical (dir.root);

    WallpaperEngine::Testing::writeSolidLayerFixtures (root);
    WallpaperEngine::Testing::writeFile (root / "scene.json", document.text ());

    auto container = std::make_unique<FileSystem::Container> ();

    container->mount (root, "/");

    const auto project = Data::Parsers::ProjectParser::parse (
	Data::JSON::JSON::parse (R"({ "title": "new", "file": "scene.json", "workshopid": 1 })"),
	std::make_unique<Assets::AssetLocator> (std::move (container))
    );

    REQUIRE (project != nullptr);

    const auto* scene = project->wallpaper->as<Data::Model::Scene> ();

    REQUIRE (scene != nullptr);
    CHECK (scene->objects.size () == 2);
}

TEST_CASE ("the sway puppet template compiles and animates the tip bone", "[editor]") {
    constexpr int size = 64;
    std::vector<uint8_t> alpha (size * size, 0);

    for (int y = 0; y < size; y++) {
	for (int x = 0; x < size; x++) {
	    if ((x - 32) * (x - 32) + (y - 32) * (y - 32) <= 24 * 24) {
		alpha[static_cast<size_t> (y) * size + x] = 255;
	    }
	}
    }

    const PuppetPicture picture { size, size, alpha.data () };
    json source = ObjectTemplates::swayPuppet (size, 1, 0.2);

    source["puppet"]["material"] = "disc";
    source["materialbasedirectory"] = "materials/";

    const auto still = ObjectTemplates::swayPuppet (size, 1, 0.0);

    CHECK (source["animations"].size () == 1);
    CHECK (source["animations"][0]["bones"][0]["angles"]["c2"].size () == 5);
    CHECK_FALSE (still.contains ("animations"));
    CHECK (source["puppet"]["bones"][1]["origin"] == "0.00000 -32.00000 0.00000");

    const auto mdl = compilePuppet (source, &picture);

    REQUIRE (mdl.size () > 200);
    CHECK (std::string (mdl.begin (), mdl.begin () + 8) == "MDLV0026");
    CHECK (std::search (mdl.begin (), mdl.end (), std::begin ("MDLA0007"), std::end ("MDLA0007") - 1) != mdl.end ());

    CHECK (ObjectTemplates::swayPuppet (size, 99, 0.0)["puppet"]["subdivision"] == 4);
}

TEST_CASE ("a chain of joints becomes a skeleton with weights and a wave of sways", "[editor]") {
    constexpr int size = 96;
    std::vector<uint8_t> alpha (size * size, 0);

    for (int y = 4; y < size - 4; y++) {
	for (int x = 36; x < 60; x++) {
	    alpha[static_cast<size_t> (y) * size + x] = 255;
	}
    }

    const PuppetPicture picture { size, size, alpha.data () };
    const std::vector<std::pair<float, float>> joints = { { 0, -40 }, { 0, -15 }, { 0, 10 }, { 0, 35 } };
    json source = ObjectTemplates::chainPuppet (joints, 1, 0.3, 4);

    CHECK (source["puppet"]["bones"].size () == 4);
    CHECK (source["puppet"]["bones"][0]["parent"] == -1);
    CHECK (source["puppet"]["bones"][3]["parent"] == 2);
    CHECK (source["puppet"]["bones"][2]["origin"] == "0.00000 10.00000 0.00000");
    REQUIRE (source["animations"].size () == 1);
    CHECK (source["animations"][0]["bones"].size () == 3);
    for (const auto& track : source["animations"][0]["bones"]) {
	CHECK (track["angles"]["c2"][0]["value"] == track["angles"]["c2"].back ()["value"]);
    }

    CHECK (
	source["animations"][0]["bones"][1]["angles"]["c2"][1]["value"]
	!= source["animations"][0]["bones"][0]["angles"]["c2"][1]["value"]
    );
    CHECK_FALSE (ObjectTemplates::chainPuppet (joints, 1, 0.0, 4).contains ("animations"));
    CHECK_THROWS (ObjectTemplates::chainPuppet ({ { 0, 0 } }, 1, 0.3, 0));

    source["puppet"]["weights"] = automaticPuppetWeights (source, picture);
    source["puppet"]["material"] = "tail";
    source["materialbasedirectory"] = "materials/";

    CHECK (source["puppet"]["weights"].is_array ());
    CHECK (!source["puppet"]["weights"].empty ());

    const auto mdl = compilePuppet (source, &picture);

    REQUIRE (mdl.size () > 200);
    CHECK (std::string (mdl.begin (), mdl.begin () + 8) == "MDLV0026");
    CHECK (puppetOutline (mdl).bones.size () == 4);
}

TEST_CASE ("a skeleton can branch and its sways start later with every step from the root", "[editor]") {
    const std::vector<std::pair<float, float>> joints = { { 0, -40 }, { 0, 0 }, { -20, 30 }, { 20, 30 }, { 20, 45 } };
    const std::vector<int> parents = { -1, 0, 1, 1, 3 };
    const json source = ObjectTemplates::skeletonPuppet (joints, parents, 1, 0.3, 5);

    REQUIRE (source["puppet"]["bones"].size () == 5);
    CHECK (source["puppet"]["bones"][2]["parent"] == 1);
    CHECK (source["puppet"]["bones"][3]["parent"] == 1);
    CHECK (source["puppet"]["bones"][4]["parent"] == 3);

    const auto& tracks = source["animations"][0]["bones"];

    REQUIRE (tracks.size () == 4);
    CHECK (tracks[1]["angles"]["c2"] == tracks[2]["angles"]["c2"]);
    CHECK (tracks[3]["angles"]["c2"] != tracks[2]["angles"]["c2"]);

    const json twoRoots = ObjectTemplates::skeletonPuppet (joints, { -1, 0, -1, 2, 3 }, 1, 0.3, 5);

    CHECK (twoRoots["puppet"]["bones"][2]["parent"] == -1);

    const std::vector<uint8_t> alpha (100 * 120, 255);
    const PuppetPicture picture { 100, 120, alpha.data () };
    json weighted = twoRoots;

    weighted["puppet"]["weights"] = automaticPuppetWeights (weighted, picture);

    const auto bones = puppetOutline (compilePuppet (weighted, &picture)).bones;

    REQUIRE (bones.size () == 5);
    CHECK (bones[1].parent == 0);
    CHECK (bones[2].parent == -1);
    CHECK_THROWS (ObjectTemplates::skeletonPuppet (joints, { -1, 0, 1, 5, 3 }, 1, 0.3, 5));
    CHECK_THROWS (ObjectTemplates::skeletonPuppet (joints, { 0, 0, 1, 1, 3 }, 1, 0.3, 5));
    CHECK_THROWS (ObjectTemplates::skeletonPuppet (joints, { -1, 0 }, 1, 0.3, 5));
}

TEST_CASE ("the weight editor paints a bone onto vertices and hands the samples to the compiler", "[editor]") {
    constexpr int size = 96;
    std::vector<uint8_t> alpha (size * size, 0);

    for (int y = 4; y < size - 4; y++) {
	for (int x = 36; x < 60; x++) {
	    alpha[static_cast<size_t> (y) * size + x] = 255;
	}
    }

    const PuppetPicture picture { size, size, alpha.data () };
    json source = ObjectTemplates::chainPuppet ({ { 0, -40 }, { 0, 0 }, { 0, 40 } }, 1, 0.2, 3);
    PuppetWeightEditor editor (source, picture);

    REQUIRE (editor.boneCount () == 3);
    REQUIRE (!editor.points ().empty ());
    CHECK (editor.faces ().size () > 2);

    size_t top = 0;
    size_t bottom = 0;

    for (size_t i = 0; i < editor.points ().size (); i++) {
	top = editor.points ()[i][1] > editor.points ()[top][1] ? i : top;
	bottom = editor.points ()[i][1] < editor.points ()[bottom][1] ? i : bottom;
    }

    CHECK (editor.points ()[top][1] > 0.0f);
    CHECK (editor.weightOf (top, 2) > editor.weightOf (top, 0));
    CHECK (editor.weightOf (bottom, 0) > editor.weightOf (bottom, 2));

    const float before = editor.weightOf (top, 0);
    WeightBrush brush;

    brush.x = editor.points ()[top][0];
    brush.y = editor.points ()[top][1];
    brush.size = 60.0f;
    brush.hardness = 1.0f;
    brush.opacity = 1.0f;
    brush.amount = 1.0f;
    editor.dab (PuppetWeightEditor::Brush::Add, 0, brush);
    CHECK (editor.weightOf (top, 0) > before);
    editor.dab (PuppetWeightEditor::Brush::Subtract, 0, brush);
    editor.dab (PuppetWeightEditor::Brush::Smooth, 0, brush);

    source["puppet"]["weights"] = editor.samples ();
    source["puppet"]["material"] = "strip";
    source["materialbasedirectory"] = "materials/";
    REQUIRE (source["puppet"]["weights"].size () == editor.points ().size ());
    CHECK (compilePuppet (source, &picture).size () > 200);

    PuppetWeightEditor again (source, picture);

    CHECK (again.weightOf (top, 0) == editor.weightOf (top, 0));
    again.reset ();
    CHECK (again.weightOf (top, 2) > again.weightOf (top, 0));
    again.smoothAll ();
    CHECK (again.weightOf (bottom, 0) > 0.0f);

    json damaged = source;

    damaged["puppet"]["weights"][0]["indices"] = 3;
    CHECK (
	PuppetWeightEditor (damaged, picture).weightOf (top, 2)
	> PuppetWeightEditor (damaged, picture).weightOf (top, 0)
    );

    damaged = lockedPuppetSource (source, picture);
    CHECK_NOTHROW (automaticPuppetWeights (damaged, picture));
    damaged["puppet"]["faces"].push_back ({ 0, 1, damaged["puppet"]["vertices"].size () });
    CHECK_THROWS_AS (automaticPuppetWeights (damaged, picture), std::runtime_error);
}

TEST_CASE ("the physics presets give a bone the original's constraint keys", "[editor]") {
    const json gravity = ObjectTemplates::physicsConstraints ("gravityrotation", 50);

    CHECK (gravity["re"] == true);
    CHECK (gravity["ge"] == true);
    CHECK (gravity["rf"] == 28);
    CHECK (gravity["lamax"] == "0 0 1.57079632679");
    CHECK (ObjectTemplates::physicsConstraints ("dragposition", 100)["tf"] == 5);
    CHECK (ObjectTemplates::physicsConstraints ("dragposition", 0)["tf"] == 50);
    CHECK (ObjectTemplates::physicsConstraints ("dragposition", 0)["rf"] == 20);
    CHECK (ObjectTemplates::physicsConstraints ("bouncyrotation", 50)["se"] == true);
    CHECK (ObjectTemplates::physicsConstraints ("none", 50).is_null ());
    CHECK (ObjectTemplates::physicsConstraints ("nonsense", 50).is_null ());

    constexpr int size = 96;
    std::vector<uint8_t> alpha (size * size, 0);

    for (int y = 4; y < size - 4; y++) {
	for (int x = 36; x < 60; x++) {
	    alpha[static_cast<size_t> (y) * size + x] = 255;
	}
    }

    const PuppetPicture picture { size, size, alpha.data () };
    json source = ObjectTemplates::skeletonPuppet (
	{ { 0, -40 }, { 0, 0 }, { 0, 40 } }, { -1, 0, 1 }, 1, 0.0, 0,
	{ json (), ObjectTemplates::physicsConstraints ("gravityrotation", 50), json () }
    );

    CHECK (source["puppet"]["bones"][0]["constraints"] == json::object ());
    CHECK (source["puppet"]["bones"][1]["constraints"]["preset"] == "gravityrotation");

    source["puppet"]["weights"] = automaticPuppetWeights (source, picture);
    source["puppet"]["material"] = "strip";
    source["materialbasedirectory"] = "materials/";

    const auto mdl = compilePuppet (source, &picture);
    const std::string text (mdl.begin (), mdl.end ());

    CHECK (text.find ("\"rf\"") != std::string::npos);
    CHECK (text.find ("presetresponsiveness") == std::string::npos);
}

TEST_CASE ("the IK presets carry the keys of the original's bone constraints window", "[editor]") {
    const json limbs = ObjectTemplates::physicsConstraints ("ik2limbs", 50);
    const json rope = ObjectTemplates::physicsConstraints ("ikrope4", 50);
    const json limited = ObjectTemplates::physicsConstraints ("ikconstrained", 50);

    CHECK (limbs["ik"] == true);
    CHECK (limbs["ikd"] == 2);
    CHECK (limbs["ikm"] == "");
    CHECK (limbs["preset"] == "ik2limbs");
    CHECK (limbs["rf"] == 20);
    // the real window saves every key of its defaults with the preset's on top (a real editor save, 2026-11-27)
    CHECK (limbs.size () == 43);
    CHECK (limbs["presetresponsiveness"] == 50);
    CHECK (limbs["layout"] == "simple");
    CHECK (limbs["gd"] == "6.123233995736766e-17 -1 0");
    CHECK (rope["ikd"] == 4);
    CHECK (rope["m"] == 600);
    CHECK (rope["tf"] == 5);
    CHECK (rope["ikg"] == false);
    CHECK (rope["ikr"] == false);
    CHECK (rope["ikm"] == "rope");
    CHECK (rope["ge"] == true);
    CHECK (limited["ikce"] == true);
    CHECK (limited["ik"] == false);
}

TEST_CASE ("a bone with the arm and leg preset gets an IK chain, a target and a pole", "[editor]") {
    const json arm = ObjectTemplates::physicsConstraints ("ik2limbs", 50);
    const json source = ObjectTemplates::skeletonPuppet (
	{ { 0, -40 }, { 0, 0 }, { 0, 40 }, { 20, 60 } }, { -1, 0, 1, 2 }, 1, 0.0, 0, { json (), json (), json (), arm }
    );
    const json& puppet = source["puppet"];

    REQUIRE (puppet["iksets"].size () == 1);
    CHECK (puppet["iksets"][0]["bone"] == 1);

    const json& base = puppet["iksets"][0]["subbases"][0];

    REQUIRE (base["chains"].size () == 1);
    CHECK (base["bone"] == 1);
    CHECK (base["chains"][0]["endbone"] == 3);
    CHECK (base["chains"][0]["joints"] == json::array ({ 1, 2, 3 }));

    REQUIRE (puppet["controllers"].size () == 2);
    CHECK (puppet["controllers"][0]["type"] == 1);
    CHECK (puppet["controllers"][0]["id"] == 3);
    CHECK (puppet["controllers"][1]["type"] == 0);
    CHECK (puppet["controllers"][1]["origin"] == "20.00000 60.00000 0.00000");

    float x = 0, y = 0, z = 1;

    REQUIRE (
	std::sscanf (puppet["controllers"][0]["origin"].get<std::string> ().c_str (), "%f %f %f", &x, &y, &z) == 3
    );
    CHECK (std::abs (x + 20.0f) < 0.001f);
    CHECK (std::abs (y - 40.0f) < 0.001f);
    CHECK (z == 0.0f);
}

TEST_CASE ("a straight chain gets its pole across the reach", "[editor]") {
    const json arm = ObjectTemplates::physicsConstraints ("ik2limbs", 50);
    const json source = ObjectTemplates::skeletonPuppet (
	{ { 0, 0 }, { 0, 10 }, { 0, 20 }, { 0, 30 } }, { -1, 0, 1, 2 }, 1, 0.0, 0, { json (), json (), json (), arm }
    );

    CHECK (source["puppet"]["controllers"][0]["origin"] == "-10.00000 20.00000 0.00000");
}

TEST_CASE ("chains are cut at the branches and the rope preset takes four parents", "[editor]") {
    json rope = ObjectTemplates::physicsConstraints ("ikrope4", 50);

    rope["ikg"] = true;
    const json source = ObjectTemplates::skeletonPuppet (
	{ { 0, 0 }, { 0, 10 }, { 0, 20 }, { -5, 30 }, { 5, 30 }, { 5, 40 } }, { -1, 0, 1, 2, 2, 4 }, 1, 0.0, 0,
	{ json (), json (), json (), rope, json (), rope }
    );
    const json& set = source["puppet"]["iksets"][0];

    REQUIRE (source["puppet"]["iksets"].size () == 1);
    CHECK (set["bone"] == 0);
    REQUIRE (set["subbases"].size () == 2);
    CHECK (set["subbases"][0]["bone"] == 0);
    CHECK (set["subbases"][0]["chains"][0]["endbone"] == 2);
    CHECK (set["subbases"][0]["chains"][0]["joints"] == json::array ({ 0, 1, 2 }));
    CHECK (set["subbases"][1]["bone"] == 2);
    REQUIRE (set["subbases"][1]["chains"].size () == 2);
    CHECK (set["subbases"][1]["chains"][0]["endbone"] == 3);
    CHECK (set["subbases"][1]["chains"][0]["joints"] == json::array ({ 2, 3 }));
    CHECK (set["subbases"][1]["chains"][1]["endbone"] == 5);
    CHECK (set["subbases"][1]["chains"][1]["joints"] == json::array ({ 2, 4, 5 }));

    const json& controllers = source["puppet"]["controllers"];

    REQUIRE (controllers.size () == 4);
    CHECK (controllers[0]["type"] == 1);
    CHECK (controllers[0]["id"] == 2);
    CHECK (controllers[1]["type"] == 1);
    CHECK (controllers[1]["id"] == 5);
    CHECK (controllers[2]["type"] == 0);
    CHECK (controllers[2]["id"] == 3);
    CHECK (controllers[3]["id"] == 5);
}

TEST_CASE ("no IK bone writes no chain data and an ikce limit outside a chain stays on", "[editor]") {
    const json limited = ObjectTemplates::physicsConstraints ("ikconstrained", 50);
    const json arm = ObjectTemplates::physicsConstraints ("ik2limbs", 50);
    const json plain = ObjectTemplates::skeletonPuppet (
	{ { 0, 0 }, { 0, 10 }, { 0, 20 } }, { -1, 0, 1 }, 1, 0.0, 0, { json (), limited, json () }
    );

    CHECK_FALSE (plain["puppet"].contains ("iksets"));
    CHECK_FALSE (plain["puppet"].contains ("controllers"));
    CHECK (plain["puppet"]["bones"][1]["constraints"]["ikce"] == true);

    const json inside = ObjectTemplates::skeletonPuppet (
	{ { 0, 0 }, { 0, 10 }, { 0, 20 } }, { -1, 0, 1 }, 1, 0.0, 0, { json (), limited, arm }
    );

    CHECK (inside["puppet"]["bones"][1]["constraints"]["ikce"] == true);
}

TEST_CASE ("a puppet with an IK chain compiles", "[editor]") {
    constexpr int size = 96;
    std::vector<uint8_t> alpha (size * size, 0);

    for (int y = 4; y < size - 4; y++) {
	for (int x = 36; x < 60; x++) {
	    alpha[static_cast<size_t> (y) * size + x] = 255;
	}
    }

    const PuppetPicture picture { size, size, alpha.data () };
    const json arm = ObjectTemplates::physicsConstraints ("ik2limbs", 50);
    json source = ObjectTemplates::skeletonPuppet (
	{ { 0, -40 }, { 0, -10 }, { 0, 15 }, { 0, 40 } }, { -1, 0, 1, 2 }, 1, 0.0, 0, { json (), json (), json (), arm }
    );

    source["puppet"]["weights"] = automaticPuppetWeights (source, picture);
    source["puppet"]["material"] = "strip";
    source["materialbasedirectory"] = "materials/";

    const auto mdl = compilePuppet (source, &picture);

    CHECK (std::string (mdl.begin (), mdl.begin () + 8) == "MDLV0026");
}

TEST_CASE ("lights of a 3D scene have the keys the editor saves for each kind", "[editor]") {
    const auto point = ObjectTemplates::light ("lpoint", 1, 2, 3, 1920, true);
    const auto spot = ObjectTemplates::light ("lspot", 0, 0, 0, 1920, true);
    const auto tube = ObjectTemplates::light ("ltube", 0, 0, 0, 1920, true);
    const auto sun = ObjectTemplates::light ("ldirectional", 0, 0, 0, 1920, true);

    CHECK (point["origin"] == "1.00000 2.00000 3.00000");
    CHECK (point["radius"] == 5.0);
    CHECK (point["intensity"] == 5.0);
    CHECK_FALSE (point.contains ("cascadedistance0"));
    CHECK_FALSE (spot.contains ("origin"));
    CHECK (spot["innercone"] == 20.0);
    CHECK (spot["outercone"] == 30.0);
    CHECK (spot["castshadow"] == false);
    CHECK (tube["controlpoint"] == "2.00000 0.00000 0.00000");
    CHECK (sun["cascadedistance0"] == 3.0);
    CHECK (sun["cascadedistance1"] == 10.0);
    CHECK (sun["cascadedistance2"] == 100.0);
    CHECK_THROWS (ObjectTemplates::light ("ltube", 0, 0, 0, 1920, false));
}

TEST_CASE ("the scene counts its lights by kind, shadow and projected texture for the engine", "[editor]") {
    const auto make = [] (const char* kind, bool shadow, bool cookie) {
	json light = ObjectTemplates::light (kind, 0, 0, 0, 1920, true);

	light["castshadow"] = shadow;

	if (cookie) {
	    light["usecookie"] = true;
	}

	return light;
    };

    // the scene saved from the real editor with these lights: point 2 (one with a shadow), spot 2 (the first with a
    // shadow and a texture, the second asks for a texture too and is not counted as one), tube 1, directional 1 with a
    // shadow
    const json objects = json::array (
	{ make ("lspot", true, true), make ("ltube", false, false), make ("ldirectional", true, false),
	  make ("lpoint", true, false), make ("lspot", false, true), make ("lpoint", false, false) }
    );
    const json counts = SceneDocument::lightConfig (objects);

    CHECK (
	counts
	== json { { "point", 2 },
		  { "pointshadow", 1 },
		  { "spot", 2 },
		  { "spotshadowcookie", 1 },
		  { "tube", 1 },
		  { "directional", 1 },
		  { "directionalshadow", 1 } }
    );
    CHECK (
	SceneDocument::lightConfig (json::array ({ make ("lspot", false, true) }))
	== json { { "spot", 1 }, { "spotcookie", 1 } }
    );
    CHECK (
	SceneDocument::lightConfig (json::array ({ make ("lspot", true, false) }))
	== json { { "spot", 1 }, { "spotshadow", 1 } }
    );
    CHECK (SceneDocument::lightConfig (json::array ()).empty ());

    SceneDocument document = SceneDocument::blank2D (1920, 1080);

    CHECK (document.text ().find ("lightconfig") == std::string::npos);

    const int id = document.addObject (ObjectTemplates::light ("lpoint", 960, 540, 100));

    CHECK (document.text ().find ("\"lightconfig\"") != std::string::npos);
    CHECK (document.root ()["general"].contains ("lightconfig") == false);

    document.setProperty (id, "castshadow", true);
    CHECK (document.text ().find ("\"pointshadow\"") != std::string::npos);
    document.removeObject (id);
    CHECK (document.text ().find ("lightconfig") == std::string::npos);
}

TEST_CASE ("a light changed to another kind keeps its own settings and swaps the kind's keys", "[editor]") {
    json point = ObjectTemplates::light ("lpoint", 1, 2, 3, 1920, true);

    point["intensity"] = 9.0;
    point["castshadow"] = true;
    point["castvolumetrics"] = true;

    const json spot = ObjectTemplates::changeLightType (point, "lspot", 1920, true);

    CHECK (spot["light"] == "lspot");
    CHECK (spot["intensity"] == 9.0);
    CHECK (spot["castshadow"] == true);
    CHECK (spot["castvolumetrics"] == true);
    CHECK (spot["innercone"] == 20.0);
    CHECK (spot["outercone"] == 30.0);
    CHECK (spot["origin"] == "1.00000 2.00000 3.00000");

    json cookie = spot;

    cookie["usecookie"] = true;

    const json sun = ObjectTemplates::changeLightType (cookie, "ldirectional", 1920, true);

    CHECK_FALSE (sun.contains ("innercone"));
    CHECK_FALSE (sun.contains ("usecookie"));
    CHECK (sun["castvolumetrics"] == true);
    CHECK (sun["castshadow"] == true);
    CHECK (sun["cascadedistance2"] == 100.0);
    CHECK (sun["intensity"] == 9.0);

    const json tube = ObjectTemplates::changeLightType (sun, "ltube", 1920, true);

    CHECK_FALSE (tube.contains ("cascadedistance0"));
    CHECK (tube["castshadow"] == false);
    CHECK_FALSE (tube.contains ("castvolumetrics"));
    CHECK (tube["controlpoint"] == "2.00000 0.00000 0.00000");

    const json again = ObjectTemplates::changeLightType (tube, "lpoint", 1920, true);

    CHECK_FALSE (again.contains ("controlpoint"));
    CHECK_FALSE (again.contains ("cascadedistance0"));
    CHECK (ObjectTemplates::changeLightType (cookie, "lspot", 1920, true) == cookie);
    CHECK_THROWS (ObjectTemplates::changeLightType (point, "lcone", 1920, true));
    CHECK_THROWS (ObjectTemplates::changeLightType (point, "ltube", 1920, false));
}

TEST_CASE ("blend rules are written as the constraints window saves them", "[editor]") {
    const json none = ObjectTemplates::blendRulesOf ({});
    const json rules = ObjectTemplates::blendRulesOf ({ { 1, "" }, { 2, "origin" } });

    CHECK (none.is_null ());
    REQUIRE (rules.size () == 2);
    CHECK (rules[0] == json { { "amin", 0 }, { "amax", 5 }, { "target", "1" } });
    CHECK (rules[1]["mode"] == "origin");
    CHECK (rules[1]["target"] == "2");

    const json source = ObjectTemplates::skeletonPuppet (
	{ { 0, 0 }, { 0, 10 }, { 0, 20 } }, { -1, 0, 1 }, 1, 0.0, 0, {}, { json (), json (), rules }
    );

    CHECK_FALSE (source["puppet"]["bones"][1].contains ("blendrules"));
    CHECK (source["puppet"]["bones"][2]["blendrules"] == rules);
}

// the settings object the real editor's Bone Constraints window saved for four presets in Simple mode (Windows VM, tbr
// project, 2026-11-27), the window's default responsiveness 67
TEST_CASE ("the physics presets are the whole settings object the real window writes", "[editor]") {
    const std::vector<std::pair<std::string, std::string>> real = {
	{ "ik2limbs",
	  R"({"a": "1 0 0", "gd": "6.123233995736766e-17 -1 0", "ge": false, "ik": true, "ikce": false, "ikcp": false, "ikcpn": 1, "ikd": 2, "ikfe": false, "ikg": true, "ikm": "", "ikr": true, "ikrd": 25, "ikrmax": 3.1415927, "ikrmin": 0, "ikse": true, "la": false, "lamax": "0 0 3.141592653589793", "lamin": "0 0 -3.141592653589793", "layout": "simple", "lt": false, "ltmax": 100, "m": 20, "preset": "ik2limbs", "presetresponsiveness": 67, "r": true, "rax": false, "ray": false, "raz": true, "re": false, "rf": 20, "ri": 30, "rs": 200, "s": 0, "se": false, "t": false, "tax": true, "tay": true, "taz": true, "tf": 20, "ti": 30, "tm": 200, "ts": 200})" },
	{ "ikrope4",
	  R"({"a": "1 0 0", "gd": "6.123233995736766e-17 -1 0", "ge": true, "ik": true, "ikce": false, "ikcp": false, "ikcpn": 1, "ikd": 4, "ikfe": false, "ikg": false, "ikm": "rope", "ikr": false, "ikrd": 25, "ikrmax": 3.1415927, "ikrmin": 0, "ikse": true, "la": false, "lamax": "0 0 3.141592653589793", "lamin": "0 0 -3.141592653589793", "layout": "simple", "lt": false, "ltmax": 100, "m": 600, "preset": "ikrope4", "presetresponsiveness": 67, "r": true, "rax": false, "ray": false, "raz": true, "re": false, "rf": 20, "ri": 30, "rs": 200, "s": 0, "se": false, "t": false, "tax": true, "tay": true, "taz": true, "tf": 5, "ti": 30, "tm": 200, "ts": 200})" },
	{ "bouncyrotation", R"({"a": "1 0 0", "gd": "6.123233995736766e-17 -1 0", "ge": false, "ik": false, "ikce": false, "ikcp": false, "ikcpn": 1, "ikd": 2, "ikfe": false, "ikg": true, "ikm": "", "ikr": true, "ikrd": 25, "ikrmax": 3.1415927, "ikrmin": 0, "ikse": true, "la": true, "lamax": "0 0 3.141592653589793", "lamin": "0 0 -3.141592653589793", "layout": "simple", "lt": false, "ltmax": 100, "m": 20, "preset": "bouncyrotation", "presetresponsiveness": 67, "r": true, "rax": false, "ray": false, "raz": true, "re": false, "rf": 20, "ri": 30, "rs": 300, "s": 0, "se": true, "t": false, "tax": true, "tay": true, "taz": true, "tf": 20, "ti": 30, "tm": 200, "ts": 200})" },
	{ "gravityposition",
	  R"({"a": "1 0 0", "gd": "6.123233995736766e-17 -1 0", "ge": true, "ik": false, "ikce": false, "ikcp": false, "ikcpn": 1, "ikd": 2, "ikfe": false, "ikg": true, "ikm": "", "ikr": true, "ikrd": 25, "ikrmax": 3.1415927, "ikrmin": 0, "ikse": true, "la": false, "lamax": "0 0 3.141592653589793", "lamin": "0 0 -3.141592653589793", "layout": "simple", "lt": false, "ltmax": 100, "m": 20, "preset": "gravityposition", "presetresponsiveness": 67, "r": false, "rax": false, "ray": false, "raz": true, "re": true, "rf": 20, "ri": 30, "rs": 200, "s": 0, "se": false, "t": true, "tax": true, "tay": true, "taz": true, "tf": 20, "ti": 30, "tm": 200, "ts": 200})" },
    };

    for (const auto& [preset, text] : real) {
	const json want = json::parse (text);
	const json got = ObjectTemplates::physicsConstraints (preset, 67);

	CHECK (got == want);
    }
}

TEST_CASE ("a new model is scaled and placed for the view", "[editor]") {
    const auto close = [] (const std::array<float, 3>& a, const std::array<float, 3>& b) {
	return std::abs (a[0] - b[0]) + std::abs (a[1] - b[1]) + std::abs (a[2] - b[2]) < 1e-4f;
    };

    CHECK (close (ObjectTemplates::placeInView ({ 2, 2, 2 }, { 1, 1, 1 }), { 0, 0, 0 }));
    CHECK (close (ObjectTemplates::placeInView ({ 0, -4, 0 }, { 0, -3, 1 }), { 0, 0, 4 }));
    CHECK (close (ObjectTemplates::placeInView ({ 0, 1, 0 }, { 0, 2, 0 }), { 0, 11, 0 }));
    CHECK (close (ObjectTemplates::placeInView ({ 0, 1, 0 }, { 5, 1, 0 }), { 10, 1, 0 }));
    CHECK (close (ObjectTemplates::placeInView ({ 0, 50, 0 }, { 0, 0, 0 }), { 0, 40, 0 }));

    CHECK (ObjectTemplates::autoScale (2.0f, 3.0f) == 1.0f);
    CHECK (std::abs (ObjectTemplates::autoScale (27.0f, 3.0f) - 0.1f) < 1e-6f);
    CHECK (std::abs (ObjectTemplates::autoScale (0.1f, 3.0f) - 6.0f) < 1e-5f);
    CHECK (ObjectTemplates::autoScale (0.0f, 3.0f) == 1.0f);
}

TEST_CASE ("a skeleton's bones keep the names and the angles of the bone panel", "[editor]") {
    const std::vector<std::pair<float, float>> joints { { 0, -100 }, { 0, 0 }, { 50, 40 } };
    const std::vector<int> parents { -1, 0, 1 };
    // a real save (Windows VM): 20, 10 and 30 degrees are "0.34907 0.17453 0.52360", the name is kept as typed
    const std::vector<std::string> names { "", "", "foo" };
    const std::vector<std::array<double, 3>> angles { { 0, 0, 0 }, { 0, 0, 0 }, { 20, 10, 30 } };
    const auto source = ObjectTemplates::skeletonPuppet (joints, parents, 2, 0.0, 0, {}, {}, names, angles);
    const auto& bones = source["puppet"]["bones"];

    CHECK (bones[0]["name"] == "base");
    CHECK (bones[1]["name"] == "bone 1");
    CHECK (bones[2]["name"] == "foo");
    CHECK (bones[1]["angles"] == "0.00000 0.00000 0.00000");
    CHECK (bones[2]["angles"] == "0.34907 0.17453 0.52360");
    // the origin stays the world position whatever the angle is (the real file: 64.47556 86.49655 0.00000 with 0.52360)
    CHECK (bones[2]["origin"] == "50.00000 40.00000 0.00000");

    const auto plain = ObjectTemplates::skeletonPuppet (joints, parents, 2, 0.0, 0);

    CHECK (plain["puppet"]["bones"][2]["angles"] == "0.00000 0.00000 0.00000");
}

TEST_CASE ("the window's angle texts: gravity pointing down is what a real save holds", "[editor]") {
    // 90 degrees in the Gravity direction knob is the default "6.123233995736766e-17 -1 0" of every real save
    CHECK (ObjectTemplates::directionText (90.0) == "6.123233995736766e-17 -1 0");
    CHECK (ObjectTemplates::directionText (0.0) == "1 0 0");
    CHECK (ObjectTemplates::physicsDefaults (67)["a"] == ObjectTemplates::directionText (0.0));
    CHECK (ObjectTemplates::limitText (180.0) == "0 0 3.141592653589793");
    CHECK (ObjectTemplates::limitText (-180.0) == "0 0 -3.141592653589793");
    CHECK (ObjectTemplates::physicsDefaults (67)["gd"] == ObjectTemplates::directionText (90.0));
    CHECK (ObjectTemplates::physicsDefaults (67)["lamin"] == ObjectTemplates::limitText (-180.0));
    // a real save of the Advanced tab (Windows VM 2026-11-27): tip forward angle 30, minimum angle -45
    CHECK (ObjectTemplates::directionText (30.0) == "0.8660254037844387 -0.49999999999999994 0");
    CHECK (ObjectTemplates::limitText (-45.0) == "0 0 -0.7853981633974483");
}
