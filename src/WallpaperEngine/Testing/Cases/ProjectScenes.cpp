#include "WallpaperEngine/Render/Wallpapers/CScene.h"

#undef CHECK

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <unistd.h>

#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Data/Model/Effect.h"
#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Data/Parsers/EffectParser.h"
#include "WallpaperEngine/Data/Parsers/ObjectParser.h"
#include "WallpaperEngine/Data/Parsers/ProjectParser.h"
#include "WallpaperEngine/FileSystem/Container.h"

using namespace WallpaperEngine;
using WallpaperEngine::Data::JSON::JSON;
using WallpaperEngine::Data::Parsers::ProjectParser;

namespace {
struct ProjectDir {
    std::filesystem::path root;

    ProjectDir () {
	static int counter = 0;
	root = std::filesystem::canonical (std::filesystem::temp_directory_path ())
	    / ("lwe-project-test-" + std::to_string (getpid ()) + "-" + std::to_string (counter++));
	std::filesystem::create_directories (root);
    }

    ~ProjectDir () { std::filesystem::remove_all (root); }

    void write (const std::string& name, const std::string& text) const {
	std::filesystem::create_directories ((root / name).parent_path ());
	std::ofstream (root / name) << text;
    }

    [[nodiscard]] Data::Model::ProjectUniquePtr load (const std::string& projectJson) const {
	auto container = std::make_unique<FileSystem::Container> ();
	container->mount (root, "/");

	return ProjectParser::parse (
	    JSON::parse (projectJson), std::make_unique<Assets::AssetLocator> (std::move (container))
	);
    }
};
}

TEST_CASE ("A script module given as a wallpaper is refused with its own message") {
    ProjectDir dir;
    dir.write ("script.json", R"({ "script": "export function update () { return 1; }" })");

    CHECK_THROWS_WITH (
	dir.load (R"({ "title": "module", "file": "script.json", "workshopid": "1" })"),
	Catch::Matchers::ContainsSubstring ("script module")
    );
}

TEST_CASE ("A scene without a camera section keeps the old message") {
    ProjectDir dir;
    dir.write ("scene.json", R"({ "general": {}, "objects": [] })");

    CHECK_THROWS_WITH (
	dir.load (R"({ "title": "scene", "file": "scene.json" })"), Catch::Matchers::ContainsSubstring ("camera")
    );
}

TEST_CASE ("An empty orthographic scene loads with its general settings") {
    ProjectDir dir;
    dir.write ("scene.json", R"({
	"camera": { "center": "0 0 0", "eye": "0 0 1", "up": "0 1 0", "paths": [] },
	"general": {
	    "orthogonalprojection": { "width": 1920, "height": 1080 },
	    "clearcolor": "0.1 0.2 0.3", "bloom": true, "bloomstrength": 3, "cameraparallax": true,
	    "fogdistance": true, "spritesheetrefreshsync": true
	},
	"objects": [],
	"version": 2
    })");

    const auto project = dir.load (R"({ "title": "scene", "file": "scene.json", "workshopid": 4242 })");

    REQUIRE (project != nullptr);
    CHECK (project->workshopId == "4242");
    CHECK (project->type == Data::Model::Project::Type_Scene);
    CHECK (project->sceneVersion == 2);
    REQUIRE (project->wallpaper != nullptr);
}

// WE starts the scene flags at 38 (bloom 2, camerafade 4, clearenabled 0x20) and only the keys a scene has
// change them; live WE on the Windows VM blooms a scene that has no "bloom" key
TEST_CASE ("A scene without bloom or camerafade keys has both on") {
    ProjectDir dir;
    const auto sceneWith = [&] (const std::string& general) {
	dir.write (
	    "scene.json",
	    R"({
	    "camera": { "center": "0 0 0", "eye": "0 0 1", "up": "0 1 0", "paths": [] },
	    "general": { "orthogonalprojection": { "width": 1920, "height": 1080 })"
		+ general + R"( },
	    "objects": [],
	    "version": 2
	})"
	);

	return dir.load (R"({ "title": "scene", "file": "scene.json" })");
    };

    const auto plain = sceneWith ("");
    const auto* plainScene = plain->wallpaper->as<Data::Model::Scene> ();
    REQUIRE (plainScene != nullptr);
    CHECK (plainScene->camera.bloom.enabled->value->getBool ());
    CHECK (plainScene->camera.fade->value->getBool ());

    const auto off = sceneWith (R"(, "bloom": false, "camerafade": false)");
    const auto* offScene = off->wallpaper->as<Data::Model::Scene> ();
    REQUIRE (offScene != nullptr);
    CHECK_FALSE (offScene->camera.bloom.enabled->value->getBool ());
    CHECK_FALSE (offScene->camera.fade->value->getBool ());
}

TEST_CASE ("The scene's sort flags default off and read customsortorder and transparentsorting") {
    ProjectDir dir;
    const auto sceneWith = [&] (const std::string& general) {
	dir.write (
	    "scene.json",
	    R"({
	    "camera": { "center": "0 0 0", "eye": "0 0 1", "up": "0 1 0", "paths": [] },
	    "general": { "orthogonalprojection": { "width": 1920, "height": 1080 })"
		+ general + R"( },
	    "objects": [],
	    "version": 2
	})"
	);

	return dir.load (R"({ "title": "scene", "file": "scene.json" })");
    };

    const auto plain = sceneWith ("");
    const auto* plainScene = plain->wallpaper->as<Data::Model::Scene> ();
    REQUIRE (plainScene != nullptr);
    CHECK_FALSE (plainScene->customSortOrder->value->getBool ());
    CHECK_FALSE (plainScene->transparentSorting->value->getBool ());

    const auto custom = sceneWith (R"(, "customsortorder": true)");
    const auto* customScene = custom->wallpaper->as<Data::Model::Scene> ();
    REQUIRE (customScene != nullptr);
    CHECK (customScene->customSortOrder->value->getBool ());
    CHECK_FALSE (customScene->transparentSorting->value->getBool ());

    const auto both = sceneWith (R"(, "customsortorder": true, "transparentsorting": true)");
    const auto* bothScene = both->wallpaper->as<Data::Model::Scene> ();
    REQUIRE (bothScene != nullptr);
    CHECK (bothScene->customSortOrder->value->getBool ());
    CHECK (bothScene->transparentSorting->value->getBool ());
}

TEST_CASE ("Perspective scenes and a negative canvas") {
    ProjectDir dir;
    dir.write ("scene.json", R"({
	"camera": { "center": "0 0 0", "eye": "0 0 1", "up": "0 1 0" },
	"general": { "orthogonalprojection": null, "fov": 50 },
	"objects": []
    })");
    CHECK (dir.load (R"({ "file": "scene.json" })") != nullptr);

    dir.write ("scene.json", R"({
	"camera": { "center": "0 0 0", "eye": "0 0 1", "up": "0 1 0" },
	"general": { "orthogonalprojection": { "width": -4, "height": 10 } },
	"objects": []
    })");
    CHECK_THROWS (dir.load (R"({ "file": "scene.json" })"));

    dir.write ("scene.json", R"({
	"camera": { "center": "0 0 0", "eye": "0 0 1", "up": "0 1 0" },
	"general": { "orthogonalprojection": { "auto": true } }
    })");
    CHECK_THROWS (dir.load (R"({ "file": "scene.json" })"));
}

TEST_CASE ("A project without a main file or type is refused") {
    ProjectDir dir;
    dir.write ("scene.json", "{}");

    CHECK_THROWS (dir.load (R"({ "title": "no file" })"));
    CHECK_THROWS (dir.load (R"({ "file": "thing.unknown" })"));
}

namespace {
const char* SCENE_HEAD = R"({
    "camera": { "center": "0 0 0", "eye": "0 0 1", "up": "0 1 0" },
    "general": { "orthogonalprojection": { "width": 1920, "height": 1080 } },
    "objects": )";

Data::Model::ProjectUniquePtr loadObjects (const ProjectDir& dir, const std::string& objects) {
    dir.write ("scene.json", std::string (SCENE_HEAD) + objects + "\n}");

    return dir.load (R"({ "file": "scene.json", "workshopid": "7" })");
}

const Data::Model::SceneData& sceneOf (const Data::Model::ProjectUniquePtr& project) {
    return *static_cast<const Data::Model::Scene*> (project->wallpaper.get ());
}
}

TEST_CASE ("Every particle initializer, operator and emitter name parses") {
    ProjectDir dir;
    const auto project = loadObjects (dir, R"([{
	"id": 1, "name": "particles", "origin": "100 100 0",
	"particle": {
	    "maxcount": 50, "starttime": 0.5,
	    "emitter": [
		{ "name": "boxrandom", "rate": 10, "distancemin": "0 0 0", "distancemax": "100 100 0" },
		{ "name": "sphererandom", "rate": 5, "distancemin": 1, "distancemax": 50 },
		{ "name": "layerimage", "rate": 5, "origin": "0 0 0", "layer": 3 }
	    ],
	    "initializer": [
		{ "name": "colorrandom", "min": "0 0 0", "max": "255 255 255" },
		{ "name": "sizerandom", "min": 1, "max": 5 },
		{ "name": "alpharandom", "min": 0.2, "max": 1 },
		{ "name": "lifetimerandom", "min": 1, "max": 3 },
		{ "name": "velocityrandom", "min": "-10 -10 0", "max": "10 10 0" },
		{ "name": "rotationrandom", "min": 0, "max": 3 },
		{ "name": "angularvelocityrandom", "min": "0 0 -1", "max": "0 0 1" },
		{ "name": "turbulentvelocityrandom", "speedmin": 5, "speedmax": 10, "scale": 1, "timescale": 2 },
		{ "name": "inheritinitialvaluefromevent", "mode": "setcolor" },
		{ "name": "inheritcontrolpointvelocity", "controlpoint": 1, "min": 0.1, "max": 0.2 },
		{ "name": "mapsequencearoundcontrolpoint", "controlpoint": 0, "count": 4, "speed": "0 0 1" },
		{ "name": "hsvcolorrandom", "min": "0 0 0", "max": "1 1 1" },
		{ "name": "colorlist", "colors": [ "1 0 0", "0 1 0" ] },
		{ "name": "positionoffsetrandom", "min": "-5 -5 0", "max": "5 5 0" },
		{ "name": "mapsequencebetweencontrolpoints", "count": 3, "controlpoint": 0, "limit": true },
		{ "name": "remapinitialvalue", "input": "random", "output": "size" },
		{ "name": "unknowninitializer" }
	    ],
	    "operator": [
		{ "name": "movement", "gravity": "0 -50 0", "drag": 0.1 },
		{ "name": "angularmovement", "force": "0 0 1", "drag": 0.1 },
		{ "name": "alphafade", "fadeintime": 0.1, "fadeouttime": 0.5 },
		{ "name": "sizechange", "startvalue": 1, "endvalue": 0, "starttime": 0, "endtime": 1 },
		{ "name": "alphachange", "startvalue": 1, "endvalue": 0 },
		{ "name": "colorchange", "startvalue": "1 1 1", "endvalue": "0 0 0" },
		{ "name": "turbulence", "scale": 1, "speedmin": 1, "speedmax": 2, "timescale": 1 },
		{ "name": "vortex", "controlpoint": 0, "speedinner": 5, "speedouter": 1, "distanceinner": 10, "distanceouter": 100 },
		{ "name": "vortex_v2", "controlpoint": 0, "flags": 1 },
		{ "name": "inheritvaluefromevent", "mode": "setcoloropacity" },
		{ "name": "controlpointattract", "controlpoint": 0, "scale": 10, "threshold": 50 },
		{ "name": "oscillatealpha", "frequencymin": 1, "frequencymax": 2, "scalemin": 0, "scalemax": 1 },
		{ "name": "oscillatesize", "frequencymin": 1, "frequencymax": 2, "scalemin": 0.5, "scalemax": 1 },
		{ "name": "oscillateposition", "frequencymin": 1, "frequencymax": 2, "scalemin": 0, "scalemax": 10 },
		{ "name": "capvelocity", "maxspeed": 100 },
		{ "name": "boids", "separationdistance": 10, "alignmentdistance": 20, "cohesiondistance": 30 },
		{ "name": "remapvalue", "input": "age", "output": "alpha" },
		{ "name": "maintaindistancetocontrolpoint", "controlpoint": 0, "distance": 30 },
		{ "name": "maintaindistancebetweencontrolpoints", "controlpoint0": 0, "controlpoint1": 1, "distance": 30 },
		{ "name": "reducemovementnearcontrolpoint", "controlpoint": 0, "distance": 40 },
		{ "name": "collisionplane", "plane": "0 1 0", "distance": 0, "restitution": 0.5 },
		{ "name": "collisionsphere", "radius": 50, "restitution": 0.5 },
		{ "name": "collisionbox", "size": "10 10 10" },
		{ "name": "collisionbounds" },
		{ "name": "collisionquad" },
		{ "name": "collisionmodel", "model": "x" },
		{ "name": "unknownoperator" }
	    ],
	    "renderer": [
		{ "name": "sprite", "subdivision": 2 },
		{ "name": "spritetrail", "length": 0.5, "maxlength": 10 },
		{ "name": "rope", "subdivision": 4 },
		{ "name": "ropetrail", "length": 1 }
	    ],
	    "controlpoint": [
		{ "id": 0, "offset": "10 0 0", "flags": 1 },
		{ "id": 1, "offset": "0 10 0", "flags": 4 }
	    ],
	    "children": [
		{ "type": "static", "name": "particles/child.json", "maxcount": 5, "probability": 1 },
		{ "type": "eventfollow", "name": "particles/child.json", "origin": "1 2 3", "scale": "2 2 2", "angles": "0 0 1" },
		{ "type": "eventspawn", "name": "particles/child.json" },
		{ "type": "eventdeath", "name": "particles/child.json", "probability": 0.5 },
		{ "type": "bogus", "name": "particles/child.json" }
	    ],
	    "animationmode": "randomframe", "sequencemultiplier": 2, "flags": 1
	},
	"instanceoverride": { "rate": 2, "lifetime": 1.5, "size": 2, "alpha": 0.5, "count": 3, "speed": 1.5, "colorn": "1 0 0" }
    }])");

    REQUIRE (project != nullptr);
    REQUIRE (sceneOf (project).objects.size () == 1);
}

TEST_CASE ("Objects of every kind parse and keep their ids") {
    ProjectDir dir;
    dir.write ("models/box.json", R"({ "material": "materials/box.json", "autosize": true })");
    dir.write ("materials/box.json", R"({ "passes": [ { "shader": "flat", "textures": [ "box" ] } ] })");
    dir.write (
	"models/util/solidlayer.json", R"({ "material": "materials/util/solidlayer.json", "solidlayer": true })"
    );
    dir.write ("materials/util/solidlayer.json", R"({ "passes": [ { "shader": "flat" } ] })");
    dir.write ("particles/child.json", R"({ "emitter": [ { "name": "boxrandom", "rate": 1 } ] })");
    dir.write ("paths/camera.json", R"({ "paths": [
	{ "name": "p", "visible": true, "options": { "length": 100, "fps": 30, "mode": "mirror", "wraploop": true },
	  "center": { "c0": [ { "frame": 0, "value": 0 }, { "frame": 50, "value": 10 } ] },
	  "zoom": [ { "frame": 0, "value": 1 } ] },
	{ "options": { "length": -1, "fps": 30 } },
	{ "name": "bad" }
    ] })");

    const auto project = loadObjects (dir, R"([
	{ "id": 1, "name": "image", "image": "models/box.json", "origin": "960 540 0", "size": "100 100",
	  "alpha": 0.5, "color": "1 0 0", "visible": true, "alignment": "topleft", "brightness": 1.5,
	  "effects": [ { "file": "effects/none.json", "id": 5, "name": "fx", "visible": true, "passes": [
	      { "id": 1, "combos": { "A": 1 }, "constantshadervalues": { "x": 1.0 }, "textures": [ null, "t" ] } ] } ],
	  "animationlayers": [ { "id": 1, "animation": 1, "blend": 1.0, "rate": 1.0, "visible": true, "name": "a" } ],
	  "config": { "passthrough": true } },
	{ "id": 2, "name": "sound", "sound": [ "a.mp3", "b.mp3" ], "playbackmode": "random", "volume": 0.5,
	  "mintime": 1, "maxtime": 2, "origin": "0 0 0" },
	{ "id": 3, "name": "text", "text": "hello", "font": "fonts/x.ttf", "pointsize": 20, "size": "200 50",
	  "horizontalalign": "center", "verticalalign": "top", "padding": 4, "maxwidth": 100, "anchor": "topleft" },
	{ "id": 4, "name": "light", "light": "point", "radius": 100, "intensity": 2, "color": "1 1 1" },
	{ "id": 5, "name": "spot", "light": "lspot", "radius": 100, "innercone": 10, "outercone": 40, "castshadow": true },
	{ "id": 6, "name": "shape", "shape": "quad", "size": "10 10", "color": "1 1 1" },
	{ "id": 7, "name": "camera", "camera": "cam", "path": "paths/camera.json", "queuemode": "random" },
	{ "id": 8, "name": "mesh", "model": "models/none.mdl", "origin": "0 0 0" },
	{ "id": 9, "name": "group", "dependencies": [ 1, 2 ], "parent": 1, "attachment": "a" },
	{ "id": 10, "name": 5, "particle": "particles/child.json" },
	{ "id": 11, "name": "noparticle", "particle": "None" },
	{ "name": "noid" },
	{ "id": "x", "name": "badid", "image": 5 }
    ])");

    REQUIRE (project != nullptr);
    CHECK (sceneOf (project).objects.size () >= 9);
}

TEST_CASE ("A text object keeps its text as a string whatever it looks like") {
    ProjectDir dir;
    const auto project = loadObjects (dir, R"([
	{ "id": 1, "name": "grid", "text": "01 02 03\n04 05 06", "font": "fonts/x.ttf", "size": "100 50" },
	{ "id": 2, "name": "year", "text": "2027", "font": "fonts/x.ttf", "size": "100 50" },
	{ "id": 3, "name": "pair", "text": "1.5 2.5", "font": "fonts/x.ttf", "size": "100 50" },
	{ "id": 4, "name": "word", "text": "hello", "font": "fonts/x.ttf", "size": "100 50" }
    ])");

    REQUIRE (project != nullptr);

    const std::map<std::string, std::string> wanted
	= { { "grid", "01 02 03\n04 05 06" }, { "year", "2027" }, { "pair", "1.5 2.5" }, { "word", "hello" } };
    size_t found = 0;

    for (const auto& object : sceneOf (project).objects) {
	const auto* text = dynamic_cast<const Data::Model::Text*> (object.get ());

	if (text == nullptr || !wanted.contains (object->name)) {
	    continue;
	}

	CHECK (text->text->value->getType () == Data::Model::DynamicValue::String);
	CHECK (text->text->value->getString () == wanted.at (object->name));
	found++;
    }

    CHECK (found == 4);
}

TEST_CASE ("Effect files parse their buffers, functions, conditions and commands") {
    ProjectDir dir;
    dir.write ("materials/fx.json", R"({ "passes": [ { "shader": "flat" } ] })");
    const auto project = loadObjects (dir, "[]");

    dir.write ("effects/fx.json", R"({
	"name": "fx", "description": "d", "group": "g", "preview": "p.gif",
	"dependencies": [ "materials/util/a.json", "b" ],
	"passes": [
	    { "material": "materials/fx.json", "bind": [ { "index": 0, "name": "_rt_a" }, { "index": 1, "name": "previous" } ],
	      "conditions": [ { "QUALITY": 1 }, { "BLUR": { "value": 2, "op": "ge" } }, { "X": { "value": 3, "op": "gt" } },
			      { "Y": { "value": 4, "op": "le" } }, { "Z": { "value": 5, "op": "lt" } }, { "W": { "value": 6 } },
			      { "V": "text" }, 5 ], "compose": true },
	    { "command": "copy", "source": "_rt_a", "target": "_rt_b" },
	    { "command": "swap", "source": "_rt_a", "target": "_rt_b" }
	],
	"fbos": [
	    { "name": "_rt_a", "format": "rgba8888", "scale": 2, "unique": true, "width": 256, "height": 128, "fit": 64,
	      "uvs": "repeat", "clear": "1 0 0 1", "conditions": [ { "A": 1 } ] },
	    { "name": "_rt_b", "format": "rgba8888", "scale": 1.5, "clear": "" },
	    { "name": "_rt_c", "format": "rgba8888", "clear": "0.5 0.5", "width": 5000 },
	    { "name": "_rt_d", "format": "rgba8888", "clear": "1" },
	    { "format": "x" }, { "name": "n" }, { "name": 5, "format": "x" }
	],
	"functions": {
	    "clearAll": { "action": "clear", "fbos": [ "_rt_a", "_rt_b", "nope", 7 ] },
	    "nothing": { "action": "clear", "fbos": [ "nope" ] },
	    "other": { "action": "swap", "fbos": [ "_rt_a" ] },
	    "nofbos": { "action": "clear" },
	    "": { "action": "clear", "fbos": [ "_rt_a" ] },
	    "bad": 5
	}
    })");

    const auto parsed = Data::Parsers::EffectParser::load (*project, "effects/fx.json");

    REQUIRE (parsed != nullptr);
    CHECK (parsed->name == "fx");
    CHECK (parsed->dependencies.size () == 2);
    CHECK (parsed->passes.size () == 3);
    CHECK (parsed->passes[0]->binds.size () == 2);
    CHECK (parsed->passes[0]->compose);
    CHECK (parsed->passes[0]->conditions.tests.size () == 6);
    CHECK (parsed->passes[1]->command == Data::Model::Command_Copy);
    CHECK (parsed->passes[2]->command == Data::Model::Command_Swap);
    REQUIRE (parsed->fbos.size () == 4);
    CHECK (parsed->fbos[0]->scale == 2.0f);
    CHECK (parsed->fbos[0]->unique);
    CHECK (parsed->fbos[0]->repeat);
    CHECK (parsed->fbos[0]->clearOnCreate);
    CHECK (parsed->fbos[1]->clearOnCreate);
    CHECK_FALSE (parsed->fbos[2]->clearOnCreate);
    CHECK_FALSE (parsed->fbos[2]->width.has_value ());
    CHECK_FALSE (parsed->fbos[3]->clearOnCreate);
    REQUIRE (parsed->functions.size () == 1);
    CHECK (parsed->functions[0].name == "clearAll");
    CHECK (parsed->functions[0].fbos.size () == 2);
}

TEST_CASE ("Effect conditions compare a combo with a number") {
    ProjectDir dir;
    dir.write ("effects/c.json", R"({ "passes": [ { "conditions": [ { "A": 1 }, { "B": { "value": 3, "op": "ge" } },
	{ "C": { "value": 3, "op": "gt" } }, { "D": { "value": 3, "op": "le" } }, { "E": { "value": 3, "op": "lt" } } ] },
	{ "conditions": 5 } ] })");
    const auto project = loadObjects (dir, "[]");
    const auto effect = Data::Parsers::EffectParser::load (*project, "effects/c.json");
    const auto& conditions = effect->passes[0]->conditions;
    Data::Model::ComboMap combos;
    combos["A"] = 1;
    combos["B"] = 3;
    combos["C"] = 4;
    combos["D"] = 3;
    combos["E"] = 2;
    CHECK (conditions.holds (combos));

    combos["C"] = 3;
    CHECK_FALSE (conditions.holds (combos));
    combos["C"] = 4;
    combos["E"] = 3;
    CHECK_FALSE (conditions.holds (combos));
    CHECK (effect->passes[1]->conditions.tests.empty ());
}

TEST_CASE ("The alpha initializer reads an exponent like wallpaper64's case 6") {
    ProjectDir dir;
    const auto project = loadObjects (dir, R"([{
	"id": 1, "name": "p", "origin": "0 0 0",
	"particle": { "maxcount": 5, "emitter": [ { "name": "boxrandom", "rate": 1 } ],
	    "initializer": [ { "name": "alpharandom", "min": 0, "max": 1 },
			     { "name": "alpharandom", "min": 0, "max": 1, "exponent": 3 } ] } }])");

    REQUIRE (project != nullptr);
    REQUIRE (sceneOf (project).objects.size () == 1);

    const auto* particle = sceneOf (project).objects[0]->as<Data::Model::Particle> ();
    REQUIRE (particle != nullptr);
    REQUIRE (particle->initializers.size () == 2);

    const auto* plain = particle->initializers[0]->as<Data::Model::AlphaRandomInitializer> ();
    const auto* shaped = particle->initializers[1]->as<Data::Model::AlphaRandomInitializer> ();
    REQUIRE (plain != nullptr);
    REQUIRE (shaped != nullptr);
    CHECK (plain->exponent->value->getFloat () == 1.0f);
    CHECK (shaped->exponent->value->getFloat () == 3.0f);
}

TEST_CASE ("Turbulence and angular movement keep their blend window, a sequence around a point its flags") {
    ProjectDir dir;
    const auto project = loadObjects (dir, R"([{
	"id": 1, "name": "p", "origin": "0 0 0",
	"particle": { "maxcount": 5, "emitter": [ { "name": "boxrandom", "rate": 1 } ],
	    "initializer": [ { "name": "mapsequencearoundcontrolpoint", "count": 8, "flags": 3 } ],
	    "operator": [ { "name": "turbulence", "blendinstart": 0.1, "blendinend": 0.5, "blendoutstart": 0.6, "blendoutend": 0.7 },
			  { "name": "angularmovement", "blendinend": 0.25 } ] } }])");

    REQUIRE (project != nullptr);
    REQUIRE (sceneOf (project).objects.size () == 1);

    const auto* particle = sceneOf (project).objects[0]->as<Data::Model::Particle> ();
    REQUIRE (particle != nullptr);
    REQUIRE (particle->initializers.size () == 1);
    REQUIRE (particle->operators.size () == 2);

    CHECK (particle->initializers[0]->as<Data::Model::MapSequenceAroundControlPointInitializer> ()->flags == 3);

    const auto& turbulence = particle->operators[0]->as<Data::Model::TurbulenceOperator> ()->blend;
    const auto& angular = particle->operators[1]->as<Data::Model::AngularMovementOperator> ()->blend;

    CHECK (turbulence.inStart == 0.1f);
    CHECK (turbulence.inEnd == 0.5f);
    CHECK (turbulence.outStart == 0.6f);
    CHECK (turbulence.outEnd == 0.7f);
    CHECK (angular.inStart == 0.0f);
    CHECK (angular.inEnd == 0.25f);
    CHECK (angular.outEnd == 1.0f);
}

TEST_CASE ("A bind with conditions of its own stays out of the pass when they fail") {
    ProjectDir dir;
    dir.write ("materials/fx.json", R"({ "passes": [ { "shader": "flat" } ] })");
    const auto project = loadObjects (dir, "[]");

    dir.write ("effects/b.json", R"({ "passes": [
	{ "material": "materials/fx.json", "bind": [ { "index": 0, "name": "_rt_dye" }, { "index": 1, "name": "previous" },
	    { "index": 2, "name": "_rt_normal", "conditions": [ { "LIGHTING": 1 } ] } ] } ] })");
    const auto effect = Data::Parsers::EffectParser::load (*project, "effects/b.json");
    const auto& pass = *effect->passes[0];

    REQUIRE (pass.binds.size () == 3);
    REQUIRE (pass.bindConditions.size () == 1);

    Data::Model::ComboMap combos;
    CHECK (pass.activeBinds (combos).size () == 2);
    CHECK_FALSE (pass.activeBinds (combos).contains (2));

    combos["LIGHTING"] = 1;
    CHECK (pass.activeBinds (combos).size () == 3);
}

TEST_CASE ("Passthrough layers nested deeper than three lose their parent, cycles and forward parents load") {
    ProjectDir dir;
    dir.write ("models/pass.json", R"({ "material": "materials/p.json", "passthrough": true })");
    dir.write ("materials/p.json", R"({ "passes": [ { "shader": "flat" } ] })");
    dir.write (
	"models/util/solidlayer.json", R"({ "material": "materials/util/solidlayer.json", "solidlayer": true })"
    );
    dir.write ("materials/util/solidlayer.json", R"({ "passes": [ { "shader": "flat" } ] })");

    const auto project = loadObjects (dir, R"([
	{ "id": 1, "name": "a", "image": "models/pass.json" },
	{ "id": 2, "name": "b", "image": "models/pass.json", "parent": 1 },
	{ "id": 3, "name": "c", "image": "models/pass.json", "parent": 2 },
	{ "id": 4, "name": "d", "image": "models/pass.json", "parent": 3 },
	{ "id": 5, "name": "e", "image": "models/pass.json", "parent": 4 },
	{ "id": 6, "name": "late child", "image": "models/pass.json", "parent": 9 },
	{ "id": 7, "name": "cycle a", "image": "models/util/solidlayer.json", "parent": 8 },
	{ "id": 8, "name": "cycle b", "image": "models/util/solidlayer.json", "parent": 7 },
	{ "id": 9, "name": "late parent", "image": "models/util/solidlayer.json" },
	{ "id": 10, "name": "self", "image": "models/util/solidlayer.json", "parent": 10 },
	{ "id": 11, "name": "orphan", "image": "models/util/solidlayer.json", "parent": 99 },
	{ "id": 12, "name": "deep late", "image": "models/pass.json", "parent": 13 },
	{ "id": 13, "name": "deep late 2", "image": "models/pass.json", "parent": 14 },
	{ "id": 14, "name": "deep late 3", "image": "models/pass.json", "parent": 15 },
	{ "id": 15, "name": "deep late 4", "image": "models/pass.json" }
    ])");

    REQUIRE (project != nullptr);
    const auto& objects = sceneOf (project).objects;
    REQUIRE (objects.size () == 15);
    CHECK (objects[2]->parent == std::optional<int> (2));
    CHECK_FALSE (objects[3]->parent.has_value ());
    CHECK (objects[4]->parent == std::optional<int> (4));
}

TEST_CASE ("Camera path files, light counts and engine properties come from the scene file") {
    ProjectDir dir;
    dir.write ("paths/a.json", R"({ "paths": [
	{ "duration": 4, "transforms": [ { "eye": "0 0 5", "center": "0 0 0", "up": "0 1 0", "zoom": 2, "timestamp": 0.5 },
					 { "eye": "1 1 1" }, { "disabled": true }, 5, { "eye": "2 2 2", "zoom": "x" } ] },
	{ "disabled": true, "transforms": [ {} ] },
	{ "duration": 1, "transforms": [ {} ] },
	{ "transforms": [] },
	{ "duration": 9, "transforms": [ {} ] }
    ] })");
    dir.write ("paths/bad.json", "not json");
    dir.write ("paths/nolist.json", R"({ "paths": 5 })");
    dir.write ("scene.json", R"({
	"camera": { "center": "0 0 0", "eye": "0 0 1", "up": "0 1 0", "paths": [ "paths/a.json", "paths/bad.json", "paths/nolist.json", "paths/none.json", 5 ] },
	"general": {
	    "orthogonalprojection": { "width": 1920, "height": 1080 },
	    "cameraparallax": { "value": true }, "cameraparallaxmouseinfluence": 0.5,
	    "lightconfig": { "point": 3, "spot": 20, "tube": 1, "directional": 2, "spotcookie": 7, "pointshadow": 1 },
	    "fogdistance": true, "camerashake": true, "hdr": true, "bloom": true
	},
	"objects": [ { "id": 1, "name": "voice", "sound": [ "a.mp3" ] }, 5, { "id": 2, "name": "model sound", "model": "m.mdl", "sound": [ "b.mp3" ] } ]
    })");

    const auto project = dir.load (R"({ "file": "scene.json" })");

    REQUIRE (project != nullptr);
    const auto& scene = sceneOf (project);
    CHECK (scene.engineProperties.volume);
    CHECK (scene.engineProperties.cameraParallax);
    CHECK (scene.lightConfig.point == 3);
    CHECK (scene.lightConfig.spot == 4);
    CHECK (scene.lightConfig.spotCookie == 3);
}

TEST_CASE ("Every property type of a project describes itself") {
    ProjectDir dir;
    dir.write ("scene.json", R"({
	"camera": { "center": "0 0 0", "eye": "0 0 1", "up": "0 1 0" },
	"general": { "orthogonalprojection": { "width": 1920, "height": 1080 } }, "objects": [] })");

    const auto project = dir.load (R"({ "file": "scene.json", "general": { "properties": {
	"schemecolor": { "type": "color", "value": "0.1 0.2 0.3", "text": "Color", "order": 1 },
	"toggle": { "type": "bool", "value": true, "text": "Toggle" },
	"amount": { "type": "slider", "value": 5, "min": 0, "max": 10, "step": 1, "text": "Amount", "fraction": false },
	"fraction": { "type": "slider", "value": 0.5, "min": 0, "max": 1, "fraction": true, "precision": 2 },
	"choice": { "type": "combo", "value": "b", "options": [ { "label": "A", "value": "a" }, { "label": "B", "value": "b" } ] },
	"label": { "type": "text", "text": "Hello" },
	"input": { "type": "textinput", "value": "typed" },
	"texture": { "type": "scenetexture", "value": "materials/x.tex" },
	"picture": { "type": "file", "value": "", "fileType": "image" },
	"folder": { "type": "directory", "value": "" },
	"shortcut": { "type": "usershortcut", "value": "" },
	"unknown": { "type": "mystery", "value": 1 },
	"notanobject": 5
    } } })");

    REQUIRE (project != nullptr);
    CHECK (project->properties.size () >= 10);

    for (const auto& [name, property] : project->properties) {
	CAPTURE (name);
	CHECK_FALSE (property->dump ().empty ());
	CHECK_NOTHROW (static_cast<void> (property->toString ()));
    }
}

TEST_CASE ("The instance override values a script can bind to carry the names the particle registers") {
    ProjectDir dir;
    const auto project = loadObjects (dir, R"([{
	"id": 1, "name": "particles", "origin": "0 0 0",
	"particle": { "maxcount": 10, "emitter": [ { "name": "boxrandom", "rate": 1 } ] },
	"instanceoverride": { "size": 2, "rate": 3, "controlpoint2": "4 5 6", "controlpointangle5": "0 0 1" }
    }])");

    REQUIRE (project != nullptr);
    REQUIRE (sceneOf (project).objects.size () == 1);

    const auto* particle = sceneOf (project).objects.front ()->as<Data::Model::Particle> ();
    const auto properties = Data::Model::instanceOverrideProperties (particle->instanceOverride);

    const auto find = [&properties] (const std::string& name) -> Data::Model::DynamicValue* {
	for (const auto& [propertyName, value] : properties) {
	    if (propertyName == name) {
		return value;
	    }
	}

	return nullptr;
    };

    SECTION ("the keys every particle has are always there, with the file's value or the default") {
	for (const auto* key : { "alpha", "size", "lifetime", "rate", "speed", "count", "brightness", "colorn" }) {
	    CHECK (find (std::string ("instanceoverride.") + key) != nullptr);
	}

	REQUIRE (find ("instanceoverride.size") != nullptr);
	CHECK (find ("instanceoverride.size")->getFloat () == 2.0f);
	CHECK (find ("instanceoverride.rate")->getFloat () == 3.0f);
	CHECK (find ("instanceoverride.alpha")->getFloat () == 1.0f);
    }

    SECTION ("a control point slot is only there when the file gave it") {
	CHECK (find ("instanceoverride.controlpoint2") != nullptr);
	CHECK (find ("instanceoverride.controlpointangle5") != nullptr);
	CHECK (find ("instanceoverride.controlpoint0") == nullptr);
	CHECK (find ("instanceoverride.controlpoint5") == nullptr);
	CHECK (find ("instanceoverride.controlpointangle2") == nullptr);
	CHECK (properties.size () == 10);
    }

    SECTION ("each name belongs to its own value") {
	CHECK (find ("instanceoverride.size") != find ("instanceoverride.rate"));
	CHECK (find ("instanceoverride.controlpoint2")->getVec3 () == glm::vec3 (4.0f, 5.0f, 6.0f));
    }
}

TEST_CASE ("An object's instance only reaches a model that is instanced") {
    ProjectDir dir;
    dir.write ("materials/box.json", R"({ "passes": [ { "shader": "flat", "textures": [ "util/white" ] } ] })");
    dir.write ("models/plain.json", R"({ "material": "materials/box.json", "autosize": false })");
    dir.write (
	"models/instanced.json", R"({ "instanced": true, "material": "materials/box.json", "autosize": false })"
    );

    const auto project = loadObjects (dir, R"([
	{ "id": 1, "name": "plain", "image": "models/plain.json", "size": "100 100",
	  "instance": { "id": 5, "textures": [ "other" ], "usertextures": [ "tex" ] } },
	{ "id": 2, "name": "instanced", "image": "models/instanced.json", "size": "100 100",
	  "instance": { "id": 6, "textures": [ "other" ], "usertextures": [ "tex" ] } }
    ])");

    REQUIRE (project != nullptr);
    REQUIRE (sceneOf (project).objects.size () == 2);

    const auto firstPass = [&] (size_t index) -> const Data::Model::MaterialPass& {
	const auto* image = sceneOf (project).objects[index]->as<Data::Model::Image> ();

	return *image->model->material->passes.front ();
    };

    CHECK (firstPass (0).usertextures.empty ());
    CHECK (firstPass (0).textures.at (0) == "util/white");
    CHECK (firstPass (1).usertextures.size () == 1);
    CHECK (firstPass (1).textures.at (0) == "other");
}

TEST_CASE ("An image's alignment is matched as a whole name and falls back to center", "[scene]") {
    using WallpaperEngine::Data::Parsers::ObjectParser;
    using namespace WallpaperEngine::Data::Model;

    CHECK (ObjectParser::parseAlignment ("center") == ImageAlignment_Center);
    CHECK (ObjectParser::parseAlignment ("top") == ImageAlignment_Top);
    CHECK (ObjectParser::parseAlignment ("bottomleft") == (ImageAlignment_Bottom | ImageAlignment_Left));
    CHECK (ObjectParser::parseAlignment ("topright") == (ImageAlignment_Top | ImageAlignment_Right));
    CHECK (ObjectParser::parseAlignment ("topleft") == (ImageAlignment_Top | ImageAlignment_Left));
    CHECK (ObjectParser::parseAlignment ("bottomright") == (ImageAlignment_Bottom | ImageAlignment_Right));
    CHECK (ObjectParser::parseAlignment ("bottom") == ImageAlignment_Bottom);
    CHECK (ObjectParser::parseAlignment ("left") == ImageAlignment_Left);
    CHECK (ObjectParser::parseAlignment ("right") == ImageAlignment_Right);
    CHECK (ObjectParser::parseAlignment ("top left") == ImageAlignment_Center);
    CHECK (ObjectParser::parseAlignment ("Left") == ImageAlignment_Center);
    CHECK (ObjectParser::parseAlignment ("") == ImageAlignment_Center);
}

TEST_CASE ("LightingV1 counts the scene's own lights and shadows three of them as WE 2.9 does") {
    ProjectDir dir;
    dir.write ("scene.json", R"({
	"camera": { "center": "0 0 0", "eye": "0 0 1", "up": "0 1 0" },
	"general": {
	    "orthogonalprojection": { "width": 1920, "height": 1080 },
	    "lightconfig": { "directional": 2, "directionalshadow": 1, "point": 1 }
	},
	"objects": [
	    { "id": 1, "name": "p1", "light": "lpoint", "castshadow": true },
	    { "id": 2, "name": "p2", "light": "lpoint", "castshadow": true },
	    { "id": 3, "name": "p3", "light": "lpoint" },
	    { "id": 4, "name": "s1", "light": "lspot", "castshadow": true, "usecookie": true },
	    { "id": 5, "name": "s2", "light": "lspot", "castshadow": true, "usecookie": true },
	    { "id": 6, "name": "s3", "light": "lspot", "castshadow": true },
	    { "id": 7, "name": "s4", "light": "lspot", "usecookie": true },
	    { "id": 8, "name": "t1", "light": "ltube" },
	    { "id": 9, "name": "d1", "light": "ldirectional", "castshadow": true }
	]
    })");
    const auto project = dir.load (R"({ "file": "scene.json", "workshopid": "7" })");
    const auto& scene = *static_cast<const Data::Model::Scene*> (project->wallpaper.get ());

    const auto lit = Render::Wallpapers::CScene::lightingV1Counts (scene, true);
    CHECK (lit.points == 3);
    CHECK (lit.spots == 4);
    CHECK (lit.tubes == 1);
    CHECK (lit.pointShadows == 2);
    CHECK (lit.spotShadowCookies == 1);
    CHECK (lit.spotCookies == 2);
    CHECK (lit.spotShadows == 0);
    CHECK (lit.directionals == 2);
    CHECK (lit.directionalShadows == 1);

    const auto unshadowed = Render::Wallpapers::CScene::lightingV1Counts (scene, false);
    CHECK (unshadowed.points == 3);
    CHECK (unshadowed.pointShadows == 0);
    CHECK (unshadowed.spotShadowCookies == 0);
    CHECK (unshadowed.spotCookies == 3);
    CHECK (unshadowed.directionalShadows == 0);
}

TEST_CASE ("Cookie spots past the light and projection slots stay plain spots") {
    const auto countsOf = [] (const int cookieSpots, const std::string& config) {
	std::string objects;

	for (int id = 1; id <= cookieSpots; id++) {
	    objects += (id > 1 ? "," : "") + std::string (R"({ "name": "s", "light": "lspot", "usecookie": true, )")
		+ (id > cookieSpots - 3 ? R"("castshadow": true, )" : "") + R"("id": )" + std::to_string (id) + " }";
	}

	ProjectDir dir;
	dir.write (
	    "scene.json",
	    R"({ "camera": { "center": "0 0 0", "eye": "0 0 1", "up": "0 1 0" },
		 "general": { "orthogonalprojection": { "width": 1920, "height": 1080 }, "lightconfig": )"
		+ config + R"( }, "objects": [ )" + objects + " ] }"
	);
	const auto project = dir.load (R"({ "file": "scene.json", "workshopid": "7" })");

	return Render::Wallpapers::CScene::lightingV1Counts (
	    *static_cast<const Data::Model::Scene*> (project->wallpaper.get ()), true
	);
    };

    const auto crowded = countsOf (30, R"({ "directional": 3, "directionalshadow": 3 })");
    const int slots = Render::Shaders::kLightsPerKind;

    CHECK (crowded.spots == slots);
    CHECK (crowded.spotShadowCookies == 3);
    CHECK (crowded.directionalShadows == 3);
    CHECK (crowded.features () == Render::Shaders::kFeatureProjections);

    const auto spotsOnly = countsOf (30, "{}");

    CHECK (spotsOnly.spotShadowCookies == 3);
    CHECK (spotsOnly.spotCookies == slots - 3);
    CHECK (countsOf (5, "{}").spotCookies == 2);
}

TEST_CASE ("Assets from before WE 2.9 light by lightconfig, also what a script adds later") {
    const auto countsOf = [] (const std::string& config, const bool shadows) {
	ProjectDir dir;
	dir.write (
	    "scene.json",
	    R"({ "camera": { "center": "0 0 0", "eye": "0 0 1", "up": "0 1 0" },
		 "general": { "orthogonalprojection": { "width": 1920, "height": 1080 }, "lightconfig": )"
		+ config + R"( }, "objects": [ { "id": 1, "name": "s", "light": "lspot" } ] })"
	);
	const auto project = dir.load (R"({ "file": "scene.json", "workshopid": "7" })");

	return Render::Wallpapers::CScene::lightConfigCounts (
	    *static_cast<const Data::Model::Scene*> (project->wallpaper.get ()), shadows
	);
    };
    const std::string config = R"({ "point": 2, "spot": 3, "spotshadow": 1, "spotshadowcookie": 1, "tube": 1 })";
    const auto lit = countsOf (config, true);

    CHECK (lit.points == 2);
    CHECK (lit.spots == 3);
    CHECK (lit.tubes == 1);
    CHECK (lit.spotShadows == 1);
    CHECK (lit.spotShadowCookies == 1);
    CHECK (lit.spotCookies == 0);

    const auto unshadowed = countsOf (config, false);

    CHECK (unshadowed.spotShadows == 0);
    CHECK (unshadowed.spotShadowCookies == 0);
    CHECK (unshadowed.spotCookies == 1);

    const auto unlisted = countsOf (R"({ "directional": 1 })", true);

    CHECK (unlisted.points == 0);
    CHECK (unlisted.spots == 1);
    CHECK (unlisted.directionals == 1);
}

TEST_CASE ("A light reads WE 2.9's penumbra and volumetric keys with the light constructor's defaults") {
    ProjectDir dir;
    const auto project = loadObjects (dir, R"([
	{ "id": 1, "name": "plain", "light": "ldirectional" },
	{ "id": 2, "name": "set", "light": "ldirectional", "penumbra": 2.5, "volumetricsscattering": 0.8, "distance": 40 }
    ])");
    const auto& objects = sceneOf (project).objects;
    const auto* plain = objects[0]->as<Data::Model::Light> ();
    const auto* set = objects[1]->as<Data::Model::Light> ();

    CHECK (plain->penumbra->value->getFloat () == 1.0f);
    CHECK (plain->volumetricsScattering->value->getFloat () == 0.5f);
    CHECK (plain->distance->value->getFloat () == 100.0f);
    CHECK (set->penumbra->value->getFloat () == 2.5f);
    CHECK (set->volumetricsScattering->value->getFloat () == 0.8f);
    CHECK (set->distance->value->getFloat () == 40.0f);
}

TEST_CASE ("What a particle file leaves out waits for the kind of scene, a colour change ends in black") {
    ProjectDir dir;
    const auto project = loadObjects (dir, R"([ { "id": 1, "name": "p", "particle": {
	"material": "materials/dot.json",
	"emitter": [ { "name": "boxrandom" }, { "name": "sphererandom", "directions": "1 0 0", "distancemax": 40 } ],
	"operator": [ { "name": "colorchange" } ]
    } } ])");
    const auto* particle = sceneOf (project).objects[0]->as<Data::Model::Particle> ();

    REQUIRE (particle->emitters.size () == 2);
    CHECK_FALSE (particle->emitters[0].directions.has_value ());
    CHECK_FALSE (particle->emitters[0].distanceMax.has_value ());
    CHECK (particle->emitters[1].directions == glm::vec3 (1.0f, 0.0f, 0.0f));
    CHECK (particle->emitters[1].distanceMax->x == 40.0f);

    REQUIRE (particle->operators.size () == 1);
    const auto* change = particle->operators[0]->as<Data::Model::ColorChangeOperator> ();
    CHECK (change->startValue->value->getVec3 () == glm::vec3 (1.0f));
    CHECK (change->endValue->value->getVec3 () == glm::vec3 (0.0f));
}

TEST_CASE ("A light is of the kind its property names at the moment") {
    ProjectDir dir;
    const auto project = loadObjects (dir, R"([
	{ "id": 1, "name": "a", "light": "lpoint" }, { "id": 2, "name": "b", "light": "nonsense" }
    ])");
    const auto& objects = sceneOf (project).objects;
    const auto* light = objects[0]->as<Data::Model::Light> ();

    CHECK (light->type () == Data::Model::LightType::Point);
    CHECK (objects[1]->as<Data::Model::Light> ()->type () == Data::Model::LightType::Legacy);

    light->typeName->value->update (std::string ("ltube"), Data::Model::DynamicValue::UpdateSource::Script);
    CHECK (light->type () == Data::Model::LightType::Tube);
}

TEST_CASE ("Scripts that make lights are told from lights that have a kind") {
    const auto makes = [] (const std::string& objects) {
	ProjectDir dir;
	const auto project = loadObjects (dir, objects);

	return Render::Wallpapers::CScene::scriptsMakeLights (sceneOf (project));
    };
    const std::string lamp = R"({ "id": 1, "name": "lamp", "light": "lspot" })";
    const auto host = [] (const std::string& script) {
	return R"({ "id": 2, "name": "host", "visible": { "value": true, "script": ")" + script + R"(" } })";
    };

    CHECK_FALSE (makes ("[" + lamp + "]"));
    CHECK_FALSE (makes ("[" + lamp + "," + host ("thisScene.createLayer ('models/a.json');") + "]"));
    CHECK (makes ("[" + lamp + "," + host ("thisScene.getLayer ('lamp').light = 'lpoint';") + "]"));
    CHECK (makes ("[" + host (R"(thisScene.createLayer ({ \"light\": \"ltube\" });)") + "]"));
    CHECK (makes ("[" + lamp + "," + host ("thisScene.duplicateLayer ('lamp');") + "]"));
    CHECK_FALSE (makes ("[" + host ("thisScene.duplicateLayer ('image');") + "]"));
}

// WE logs a layer whose model it cannot load and keeps the layer; an animation layer only needs its "animation"
TEST_CASE ("One object that does not load costs neither the wallpaper nor its children") {
    ProjectDir dir;
    dir.write ("scene.json", R"({
	"camera": { "center": "0 0 0", "eye": "0 0 1", "up": "0 1 0", "paths": [] },
	"general": { "orthogonalprojection": { "width": 1920, "height": 1080 } },
	"objects": [
	    { "id": 7, "name": "broken", "image": "models/missing.json" },
	    { "id": 8, "name": "child", "parent": 7 },
	    { "id": 9, "name": "puppet", "image": "models/puppet.json", "animationlayers": [ { "animation": 3 } ] }
	],
	"version": 2
    })");
    dir.write ("models/puppet.json", R"({ "material": "materials/puppet.json" })");
    dir.write ("materials/puppet.json", R"({ "passes": [ { "shader": "genericimage2", "textures": [ "t" ] } ] })");

    const auto project = dir.load (R"({ "title": "scene", "file": "scene.json" })");
    const auto& objects = project->wallpaper->as<Data::Model::Scene> ()->objects;

    REQUIRE (objects.size () == 3);
    CHECK (objects[0]->id == 7);
    CHECK_FALSE (objects[0]->is<Data::Model::Image> ());
    CHECK (objects[1]->parent == 7);
    REQUIRE (objects[2]->is<Data::Model::Image> ());
    REQUIRE (objects[2]->as<Data::Model::Image> ()->animationLayers.size () == 1);
    CHECK (objects[2]->as<Data::Model::Image> ()->animationLayers[0]->animation->value->getInt () == 3);
}

TEST_CASE ("A property that does not parse is left out and a workshop id can be longer than an int") {
    ProjectDir dir;
    dir.write ("clip.mp4", "");

    const auto project = dir.load (R"({ "title": "clip", "file": "clip.mp4", "workshopid": 3444535389,
	"general": { "properties": {
	    "broken": { "type": "combo", "text": "No options", "value": "1" },
	    "speed": { "type": "slider", "text": "Speed", "value": 2, "min": 0, "max": 4 }
	} } })");

    CHECK (project->workshopId == "3444535389");
    CHECK_FALSE (project->properties.contains ("broken"));
    CHECK (project->properties.contains ("speed"));
}
