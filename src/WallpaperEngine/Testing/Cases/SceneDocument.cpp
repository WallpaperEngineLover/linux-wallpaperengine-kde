#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Data/Parsers/ProjectParser.h"
#include "WallpaperEngine/Editor/SceneDocument.h"
#include "WallpaperEngine/FileSystem/Container.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Editor;
using nlohmann::json;

namespace {
json solidLayer (const std::string& name) {
    return { { "image", "models/util/solidlayer.json" },
	     { "name", name },
	     { "origin", "960.00000 540.00000 0.00000" },
	     { "size", "1920.00000 1080.00000" } };
}
}

TEST_CASE ("a new 2D scene has the editor's defaults", "[editor]") {
    const auto document = SceneDocument::blank2D (1920, 1080);
    const json& root = document.root ();

    CHECK (root["version"] == SceneDocument::VERSION);
    CHECK (root["general"]["orthogonalprojection"] == json ({ { "height", 1080 }, { "width", 1920 } }));
    CHECK (root["general"]["clearcolor"] == "0.70000 0.70000 0.70000");
    CHECK (root["general"]["bloomthreshold"] == 0.65);
    CHECK (document.objectCount () == 0);
    CHECK_FALSE (document.canUndo ());
    CHECK_FALSE (document.modified ());
}

TEST_CASE ("a new scene is read by the engine's own loader", "[editor]") {
    auto document = SceneDocument::blank2D (2560, 1440);
    const int id = document.addObject (solidLayer ("background"));

    CHECK (id == 1);

    const WallpaperEngine::Testing::TempDir dir ("lwe-editor-test");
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
    CHECK (project->sceneVersion == SceneDocument::VERSION);

    const auto* scene = project->wallpaper->as<Data::Model::Scene> ();

    REQUIRE (scene != nullptr);
    CHECK (scene->objects.size () == 1);
}

TEST_CASE ("objects get ids that no object, effect or pass uses", "[editor]") {
    auto document = SceneDocument::parse (R"({
	"camera": {}, "general": {}, "version": 5,
	"objects": [ { "id": 3, "effects": [ { "id": 9, "passes": [ { "id": 10 } ] } ] } ]
    })");

    CHECK (document.nextId () == 11);

    json layer = solidLayer ("effect layer");

    layer["effects"]
	= json::array ({ { { "file", "effects/blur/effect.json" }, { "passes", json::array ({ json::object () }) } } });

    CHECK (document.addObject (layer) == 11);
    CHECK (document.object (11)->at ("effects")[0]["id"] == 12);
    CHECK (document.object (11)->at ("effects")[0]["passes"][0]["id"] == 13);
    CHECK (document.addObject ({ { "id", 40 }, { "image", "a.json" } }) == 40);
    CHECK (document.nextId () == 41);
}

TEST_CASE ("edits can be undone and redone in order", "[editor]") {
    auto document = SceneDocument::blank2D (1920, 1080);
    const int first = document.addObject (solidLayer ("one"));
    const int second = document.addObject (solidLayer ("two"));
    const std::string untouched = document.text ();

    document.setProperty (first, "alpha", 0.5);
    document.setProperty (first, "name", "renamed");
    document.eraseProperty (second, "size");
    document.removeObject (first);

    CHECK (document.objectCount () == 1);
    CHECK (document.object (second)->contains ("size") == false);

    document.undo ();
    REQUIRE (document.object (first) != nullptr);
    CHECK (document.root ()["objects"][0]["id"] == first);
    CHECK (document.object (first)->at ("name") == "renamed");

    document.undo ();
    document.undo ();
    CHECK (document.object (first)->at ("name") == "one");
    CHECK (document.object (first)->at ("alpha") == 0.5);

    document.undo ();
    CHECK (document.object (first)->contains ("alpha") == false);
    CHECK (document.object (second)->at ("size") == "1920.00000 1080.00000");
    CHECK (document.text () == untouched);

    document.redo ();
    document.redo ();
    CHECK (document.object (first)->at ("name") == "renamed");

    document.setProperty (second, "visible", false);
    CHECK_FALSE (document.canRedo ());
}

TEST_CASE ("modified follows the save point through undo and redo", "[editor]") {
    auto document = SceneDocument::blank2D (1920, 1080);
    const int id = document.addObject (solidLayer ("layer"));

    CHECK (document.modified ());
    document.markSaved ();
    CHECK_FALSE (document.modified ());

    document.setProperty (id, "alpha", 0.25);
    CHECK (document.modified ());
    document.undo ();
    CHECK_FALSE (document.modified ());
    document.redo ();
    CHECK (document.modified ());

    document.undo ();
    document.setProperty (id, "alpha", 0.75);
    CHECK (document.modified ());
    document.markSaved ();
    CHECK_FALSE (document.modified ());
}

TEST_CASE ("a scene without objects is refused", "[editor]") {
    CHECK_THROWS_WITH (SceneDocument::parse ("{}"), Catch::Matchers::ContainsSubstring ("objects"));
    CHECK_THROWS (SceneDocument::parse ("["));
}

TEST_CASE ("a document writes back the scene it read", "[.editorjson]") {
    const char* dir = std::getenv ("LWE_EDITOR_JSON_DIR");

    if (dir == nullptr) {
	SKIP ("LWE_EDITOR_JSON_DIR is not set");
    }

    int checked = 0;
    std::string failures;

    for (const auto& entry : std::filesystem::recursive_directory_iterator (dir)) {
	if (!entry.is_regular_file () || entry.path ().filename () != "scene.json") {
	    continue;
	}

	const std::string text = WallpaperEngine::Testing::readFile (entry.path ());
	SceneDocument document = SceneDocument::parse (text);

	checked++;

	if (document.text (DoubleStyle::Shortest) != text && document.text (DoubleStyle::Digits17) != text) {
	    failures += entry.path ().string () + "\n";
	}
    }

    INFO (failures);
    REQUIRE (checked > 0);
    REQUIRE (failures.empty ());
}

TEST_CASE ("an object moves in the drawing order and the move can be undone", "[editor]") {
    auto document = SceneDocument::blank2D (1920, 1080);
    const int a = document.addObject (solidLayer ("a"));
    const int b = document.addObject (solidLayer ("b"));
    const int c = document.addObject (solidLayer ("c"));
    const auto order = [&document] {
	std::vector<int> ids;

	for (const auto& object : document.root ()["objects"]) {
	    ids.push_back (object["id"].get<int> ());
	}

	return ids;
    };
    const std::string untouched = document.text ();

    document.moveObject (a, 2);
    CHECK (order () == std::vector<int> { b, c, a });

    document.moveObject (c, 0);
    CHECK (order () == std::vector<int> { c, b, a });

    document.moveObject (c, 99);
    CHECK (order () == std::vector<int> { b, a, c });

    document.moveObject (c, 2);

    document.undo ();
    document.undo ();
    document.undo ();
    CHECK (order () == std::vector<int> { a, b, c });
    CHECK (document.text () == untouched);

    document.redo ();
    CHECK (order () == std::vector<int> { b, c, a });
    CHECK_THROWS (document.moveObject (777, 0));
}

TEST_CASE ("scene wide values are edits that can be undone", "[editor]") {
    auto document = SceneDocument::blank2D (1920, 1080);
    const std::string untouched = document.text ();

    document.setGeneral ("clearcolor", "1.00000 0.00000 0.00000");
    document.setGeneral ("hdr", true);
    document.setCamera ("fov", 70.0);

    CHECK (document.root ()["general"]["clearcolor"] == "1.00000 0.00000 0.00000");
    CHECK (document.root ()["general"]["hdr"] == true);
    CHECK (document.root ()["camera"]["fov"] == 70.0);
    CHECK (document.modified ());

    document.undo ();
    CHECK (document.root ()["general"]["hdr"] == true);
    CHECK_FALSE (document.root ()["camera"].contains ("fov"));

    document.undo ();
    document.undo ();
    CHECK (document.text () == untouched);
    CHECK_FALSE (document.modified ());

    document.redo ();
    CHECK (document.root ()["general"]["clearcolor"] == "1.00000 0.00000 0.00000");
}

TEST_CASE ("a scene is written back in the dialect it was read in", "[editor]") {
    auto fresh = SceneDocument::blank2D (1920, 1080);

    fresh.addObject (solidLayer ("tinted"));
    fresh.setProperty (fresh.root ()["objects"][0]["id"].get<int> (), "alpha", 0.09000000357627869);

    for (const auto style : { DoubleStyle::Shortest, DoubleStyle::Digits17 }) {
	const std::string written = fresh.text (style);
	auto read = SceneDocument::parse (written);

	CHECK (read.doubleStyle () == style);
	CHECK (read.text () == written);
	read.setProperty (read.root ()["objects"][0]["id"].get<int> (), "brightness", 1.5);
	const bool longForm = read.text ().find ("0.090000003576278687") != std::string::npos;

	CHECK (longForm == (style == DoubleStyle::Digits17));
    }

    CHECK (
	SceneDocument::parse (R"({"objects":[],"x":0.090000003576278687,   "version":5})").doubleStyle ()
	== DoubleStyle::Digits17
    );
    CHECK (SceneDocument::parse (R"({"objects":[],"x":0.09,   "version":5})").doubleStyle () == DoubleStyle::Shortest);
}

TEST_CASE ("file edits are undone and redone with the scene's own", "[editor]") {
    SceneDocument document = SceneDocument::blank2D (1920, 1080);
    std::map<std::string, std::vector<uint8_t>> files;
    const auto sink = [&files] (const std::string& path, const SceneDocument::FileBytes& bytes) {
	if (bytes) {
	    files[path] = *bytes;
	} else {
	    files.erase (path);
	}
    };

    document.setFileSink (sink);

    const std::vector<uint8_t> one { 1 };
    const std::vector<uint8_t> two { 2 };
    const std::vector<uint8_t> three { 3 };

    document.recordFile ("materials/a.json", std::nullopt, one);
    CHECK (files["materials/a.json"] == one);
    CHECK (document.modified ());

    document.recordFile ("materials/a.json", one, two);
    document.recordFile ("materials/a.json", two, three, true);
    CHECK (files["materials/a.json"] == three);

    document.undo ();
    CHECK (files["materials/a.json"] == one);
    document.redo ();
    CHECK (files["materials/a.json"] == three);

    document.undo ();
    document.undo ();
    CHECK (files.count ("materials/a.json") == 0);
    CHECK_FALSE (document.canUndo ());

    document.recordFile ("x.json", std::nullopt, one);
    document.addObject ({ { "name", "layer" } });
    document.undo ();
    CHECK (files.count ("x.json") == 1);
    document.undo ();
    CHECK (files.count ("x.json") == 0);
}

TEST_CASE ("joined edits are one step of Undo and Redo", "[editor]") {
    SceneDocument document = SceneDocument::blank2D (1920, 1080);
    std::map<std::string, std::vector<uint8_t>> files;

    document.setFileSink ([&files] (const std::string& path, const SceneDocument::FileBytes& bytes) {
	if (bytes) {
	    files[path] = *bytes;
	} else {
	    files.erase (path);
	}
    });

    const size_t before = document.objectCount ();

    document.addObject ({ { "name", "first" } });
    document.addObject ({ { "name", "layer" } });
    document.recordFile ("a.json", std::nullopt, std::vector<uint8_t> { 1 });
    document.joinLast ();
    document.recordFile ("b.json", std::nullopt, std::vector<uint8_t> { 2 });
    document.joinLast ();

    document.undo ();
    CHECK (files.empty ());
    CHECK (document.objectCount () == before + 1);

    document.redo ();
    CHECK (files.size () == 2);
    CHECK (document.objectCount () == before + 2);
    CHECK_FALSE (document.canRedo ());

    document.undo ();
    document.undo ();
    CHECK (document.objectCount () == before);
    CHECK_FALSE (document.canUndo ());
}

TEST_CASE ("a change of a project value is undone and redone through the sink", "[editor]") {
    SceneDocument document = SceneDocument::blank2D (1920, 1080);
    nlohmann::json held = { { "properties", { { "a", 1 } } } };

    document.setProjectSink ([&held] (const std::string& key, const nlohmann::json& value) {
	CHECK (key == "general");
	held = value;
    });

    const nlohmann::json before = held;
    const nlohmann::json after = { { "properties", { { "a", 1 }, { "b", 2 } } } };

    document.recordProjectValue ("general", before, after);
    CHECK (held == after);
    CHECK (document.canUndo ());
    CHECK (document.modified ());

    document.undo ();
    CHECK (held == before);
    CHECK_FALSE (document.modified ());

    document.redo ();
    CHECK (held == after);
}
