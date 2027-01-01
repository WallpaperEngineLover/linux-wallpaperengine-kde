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

TEST_CASE ("a new object does not get the id a layer still names", "[editor]") {
    for (const char* key : { "parent", "pathsource", "pathdeformsource" }) {
	auto document = SceneDocument::blank2D (1920, 1080);
	const int layer = document.addObject (solidLayer ("one"));
	const int gone = document.addObject ({ { "name", "Path" }, { "path", json::object () } });

	document.setProperty (layer, key, gone);
	document.removeObject (gone);

	CHECK (document.nextId () != gone);
    }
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

TEST_CASE ("an undone light leaves the light counts of the scene as they were", "[editor]") {
    const json light = { { "light", "lpoint" }, { "name", "lamp" }, { "origin", "0 0 0" } };

    // a script makes the lights of the first scene
    for (const char* general : { R"({"lightconfig": {"point": 4}})", "{}" }) {
	SceneDocument document
	    = SceneDocument::parse (std::string (R"({"general": )") + general + R"(, "objects": [], "version": 5})");
	const std::string before = document.text ();
	const int id = document.addObject (light);
	const std::string lit = document.text ();

	CHECK (lit != before);
	document.setProperty (id, "castshadow", true);
	document.undo ();
	CHECK (document.text () == lit);
	document.undo ();
	CHECK (document.text () == before);
	CHECK (document.withoutHistory ().text () == before);
	document.redo ();
	CHECK (document.text () == lit);
	CHECK (document.withoutHistory ().text () == lit);
    }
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

    document.setProjectSink ([&held] (const std::string& key, const nlohmann::json& value, const nlohmann::json& from) {
	CHECK (key == "general");
	CHECK (from == held);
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

TEST_CASE ("a plain value leaves the animation of its property alone", "[editor]") {
    auto document = SceneDocument::blank2D (100, 100);
    const int id = document.nextId ();
    const nlohmann::json animation = { { "c0", nlohmann::json::array () } };

    document.addObject (
	{ { "id", id },
	  { "name", "a" },
	  { "alpha", { { "animation", animation }, { "value", 1.0 } } },
	  { "angles", { { "script", "x" }, { "value", "0 0 0" } } } }
    );
    CHECK (document.setValue (id, "alpha", 0.5));
    CHECK ((*document.object (id))["alpha"] == nlohmann::json { { "animation", animation }, { "value", 0.5 } });
    CHECK_FALSE (document.setValue (id, "angles", "1 1 1"));
    CHECK (document.setValue (id, "scale", "2 2 2"));
    CHECK ((*document.object (id))["scale"] == "2 2 2");
    CHECK_THROWS (document.setValue (id + 1, "scale", "2 2 2"));
}

TEST_CASE ("copies of linked layers are linked to each other", "[editor]") {
    auto document = SceneDocument::blank2D (100, 100);
    const auto add = [&document] (json object) { return document.addObject (std::move (object)); };
    const int outside = add ({ { "name", "outside" } });
    const int path = add ({ { "name", "path" } });
    const int copiedPath = add ({ { "name", "path" } });
    const int follower = add (
	{ { "name", "leaf" },
	  { "parent", path },
	  { "pathsource", path },
	  { "pathdeformsource", outside },
	  { "dependencies", json::array ({ { { "id", path }, { "type", "path" } }, { { "id", outside } } }) } }
    );
    json copy = *document.object (follower);

    copy.erase ("id");

    const int copied = add (copy);
    const size_t depth = document.undoDepth ();

    document.linkCopies ({ { path, copiedPath }, { follower, copied } });

    const json& linked = *document.object (copied);

    CHECK (linked["parent"] == copiedPath);
    CHECK (linked["pathsource"] == copiedPath);
    CHECK (linked["pathdeformsource"] == outside);
    CHECK (linked["dependencies"][0]["id"] == copiedPath);
    CHECK (linked["dependencies"][1]["id"] == outside);
    CHECK ((*document.object (follower))["pathsource"] == path);
    CHECK (document.undoDepth () > depth);

    document.undo ();
    CHECK (document.object (copied) == nullptr);
}

TEST_CASE ("layers taken from another scene keep showing each other", "[editor]") {
    auto document = SceneDocument::blank2D (100, 100);
    const auto textures = [] (const json& list) {
	return json::array ({ { { "passes", json::array ({ { { "textures", list } } }) } } });
    };
    const json shown = { nullptr, "_rt_imageLayerComposite_40_a", "_rt_imageLayerComposite_77_b", "util/white" };

    for (int i = 0; i < 50; i++) {
	document.addObject ({ { "name", "own" } });
    }

    const int source = document.addObject ({ { "name", "source" } });
    const int reader = document.addObject (
	{ { "name", "reader" },
	  { "dependencies", { 40, 77 } },
	  { "pathsource", 77 },
	  { "effects", json::array ({ { { "passes", json::array ({ { { "textures", shown } } }) } } }) },
	  { "instance", { { "textures", shown } } } }
    );

    SECTION ("a duplicate goes on with what it showed") {
	document.linkCopies ({ { 40, source }, { 41, reader } });

	CHECK ((*document.object (reader))["dependencies"] == json { 40, 77 });
	CHECK ((*document.object (reader))["effects"][0]["passes"][0]["textures"] == shown);
    }

    SECTION ("an asset's layers show each other, and nothing of this scene") {
	document.linkCopies ({ { 40, source }, { 41, reader } }, true);

	const json linked = *document.object (reader);
	const int stranger = linked["dependencies"][1].get<int> ();

	CHECK (linked["dependencies"][0] == source);
	CHECK (document.object (stranger) == nullptr);
	CHECK (linked["pathsource"] == stranger);

	const json renamed = { nullptr, "_rt_imageLayerComposite_" + std::to_string (source) + "_a",
			       "_rt_imageLayerComposite_" + std::to_string (stranger) + "_b", "util/white" };

	CHECK (linked["effects"][0]["passes"][0]["textures"] == renamed);
	CHECK (linked["instance"]["textures"] == renamed);
	CHECK (document.addObject ({ { "name", "next" } }) > stranger);
    }
}

TEST_CASE ("a new layer never gets a number that is taken or still named", "[editor]") {
    auto document = SceneDocument::blank2D (100, 100);

    document.addObject ({ { "id", 5 }, { "name", "a" }, { "dependencies", { 9, { { "id", 12 } } } } });
    CHECK (document.nextId () == 13);

    document.addObject (
	{ { "id", 6 }, { "effects", { { { "id", 7 }, { "textures", { "_rt_imageLayerComposite_40_a" } } } } } }
    );
    CHECK (document.nextId () == 41);

    document.addObject ({ { "id", 2147483646 }, { "name", "last" } });

    const int first = document.addObject ({ { "name", "b" } });
    const int second = document.addObject ({ { "name", "c" } });

    CHECK (first > 0);
    CHECK (second > 0);
    CHECK (first != second);
}

TEST_CASE ("undo puts a damaged section back", "[editor]") {
    auto document = SceneDocument::parse (R"({"camera": {}, "general": null, "objects": []})");

    document.setGeneral ("bloom", true);
    CHECK (document.root ()["general"] == json { { "bloom", true } });
    document.undo ();
    CHECK (document.root ()["general"].is_null ());
}

TEST_CASE ("rolling back takes the edits away without a Redo", "[editor]") {
    auto document = SceneDocument::blank2D (100, 100);
    std::map<std::string, std::vector<uint8_t>> files;

    document.setFileSink ([&files] (const std::string& path, const SceneDocument::FileBytes& bytes) {
	if (bytes) {
	    files[path] = *bytes;
	} else {
	    files.erase (path);
	}
    });

    const int id = document.addObject ({ { "name", "layer" } });
    const std::string before = document.text ();
    const size_t depth = document.undoDepth ();

    document.markSaved ();
    document.recordFile ("a.json", std::nullopt, std::vector<uint8_t> { 1 });
    document.setProperty (id, "name", "half done");
    document.joinLast ();
    document.rollBackTo (depth);

    CHECK (document.undoDepth () == depth);
    CHECK (document.text () == before);
    CHECK (files.empty ());
    CHECK_FALSE (document.canRedo ());
    CHECK_FALSE (document.modified ());

    document.rollBackTo (depth);
    CHECK (document.undoDepth () == depth);

    document.undo ();
    CHECK (document.object (id) == nullptr);
    CHECK (document.canRedo ());
}

TEST_CASE ("a layer is found after the list changed under the remembered places", "[editor]") {
    SceneDocument document = SceneDocument::blank2D (100, 100);
    const int first = document.addObject ({ { "name", "first" } });
    const int second = document.addObject ({ { "name", "second" } });
    const int third = document.addObject ({ { "name", "third" } });

    REQUIRE (document.object (third) != nullptr);
    document.removeObject (first);
    CHECK (document.object (first) == nullptr);
    REQUIRE (document.object (second) != nullptr);
    CHECK ((*document.object (second))["name"] == "second");
    CHECK ((*document.object (third))["name"] == "third");
    document.undo ();
    REQUIRE (document.object (first) != nullptr);
    CHECK ((*document.object (first))["name"] == "first");
    CHECK ((*document.object (third))["name"] == "third");
}

TEST_CASE ("of two layers with one id the first is meant, whatever was looked up before", "[editor]") {
    SceneDocument document
	= SceneDocument::parse (R"({"objects":[{"id":3},{"id":1,"name":"a"},{"id":1,"name":"b"}],"version":2})");

    REQUIRE (document.object (1) != nullptr);
    CHECK ((*document.object (1))["name"] == "a");
    document.removeObject (3);
    CHECK ((*document.object (1))["name"] == "a");
    document.setProperty (1, "name", "changed");
    CHECK (document.object (99) == nullptr);
    document.undo ();
    CHECK (document.root ()["objects"][0]["name"] == "a");
    CHECK (document.root ()["objects"][1]["name"] == "b");
}

TEST_CASE ("a scene that nests without end is refused", "[editor]") {
    CHECK_THROWS (
	SceneDocument::parse (R"({"objects": [], "x": )" + std::string (200000, '[') + std::string (200000, ']') + "}")
    );
}

TEST_CASE ("undoing the first key of a missing section takes the section away again", "[editor]") {
    SceneDocument document = SceneDocument::parse (R"({"camera": {}, "objects": []})");

    document.setGeneral ("hdr", true);
    document.setCamera ("fov", 70.0);
    document.undo ();
    CHECK (document.root ().contains ("camera"));
    document.undo ();
    CHECK_FALSE (document.root ().contains ("general"));
    document.redo ();
    CHECK (document.root ()["general"]["hdr"] == true);
}
