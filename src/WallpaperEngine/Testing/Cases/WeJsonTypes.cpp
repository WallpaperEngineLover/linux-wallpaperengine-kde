#include <array>
#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>

#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Data/Model/Material.h"
#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Data/Parsers/MaterialParser.h"
#include "WallpaperEngine/Data/Parsers/ProjectParser.h"
#include "WallpaperEngine/Data/Parsers/PropertyParser.h"
#include "WallpaperEngine/FileSystem/Container.h"

using namespace WallpaperEngine;
using Data::JSON::JSON;
using Data::Model::CullingMode;
using Data::Model::DepthtestMode;
using Data::Model::DepthwriteMode;
using Data::Model::Project;
using Data::Parsers::MaterialParser;
using Data::Parsers::ProjectParser;

namespace {
Data::Model::MaterialPassUniquePtr passWith (const std::string& members) {
    static const Project project {};

    return MaterialParser::parsePass (JSON::parse (R"({ "shader": "genericimage2")" + members + "}"), project);
}
}

// the property tables behind blending, alphawriting, depthtest, depthwrite and cullmode
TEST_CASE ("A render state that is there but not usable takes the first entry of WE's table") {
    const auto missing = passWith ("");

    CHECK (missing->cullmode == CullingMode::CullingMode_Unknown);
    CHECK (missing->depthtest == DepthtestMode::DepthtestMode_Unknown);
    CHECK (missing->depthwrite == DepthwriteMode::DepthwriteMode_Unknown);

    for (const std::string value : { "7", "null", "[]", "{}", "true", "1.5", R"("")", R"("back")", R"("ENABLED")" }) {
	INFO (value);
	const auto pass
	    = passWith (R"(, "cullmode": )" + value + R"(, "depthtest": )" + value + R"(, "depthwrite": )" + value);

	CHECK (pass->cullmode == CullingMode::CullingMode_Normal);
	CHECK (pass->depthtest == DepthtestMode::DepthtestMode_Disabled);
	CHECK (pass->depthwrite == DepthwriteMode::DepthwriteMode_Disabled);
    }

    const auto named = passWith (R"(, "cullmode": "nocull", "depthtest": "enabled", "depthwrite": "enabled")");

    CHECK (named->cullmode == CullingMode::CullingMode_Disable);
    CHECK (named->depthtest == DepthtestMode::DepthtestMode_Enabled);
    CHECK (named->depthwrite == DepthwriteMode::DepthwriteMode_Enabled);

    const auto plain = passWith (R"(, "cullmode": "normal", "depthtest": "disabled", "depthwrite": "disabled")");

    CHECK (plain->cullmode == CullingMode::CullingMode_Normal);
    CHECK (plain->depthtest == DepthtestMode::DepthtestMode_Disabled);
    CHECK (plain->depthwrite == DepthwriteMode::DepthwriteMode_Disabled);
}

// a material pass's combos go through asInt with no type test
TEST_CASE ("Pass combos read like asInt, a bool is 0 or 1") {
    const auto combos = MaterialParser::parseCombos (
	JSON::parse (R"({ "A": true, "B": false, "C": null, "D": 2.7, "E": 3, "F": "x", "G": [], "H": -2 })")
    );

    CHECK (combos.at ("A") == 1);
    CHECK (combos.at ("B") == 0);
    CHECK (combos.at ("C") == 0);
    CHECK (combos.at ("D") == 2);
    CHECK (combos.at ("E") == 3);
    CHECK (combos.at ("F") == 0);
    CHECK (combos.at ("G") == 0);
    CHECK (combos.at ("H") == -2);
    CHECK (MaterialParser::parseCombos (JSON::parse ("7")).empty ());
}

TEST_CASE ("A shader that isn't text becomes WE's error shader") {
    CHECK (passWith ("")->shader == "genericimage2");

    static const Project project {};

    CHECK (MaterialParser::parsePass (JSON::parse (R"({ "shader": 7 })"), project)->shader == "error");
    CHECK (MaterialParser::parsePass (JSON::parse (R"({ "shader": null })"), project)->shader == "error");
    CHECK (MaterialParser::parsePass (JSON::parse (R"({})"), project)->shader == "error");
}

// the type comes from the main file's extension and the "type" key is not read
TEST_CASE ("The project type comes from the main file like in WE") {
    CHECK (ProjectParser::typeOfFile ("scene.json") == Project::Type_Scene);
    CHECK (ProjectParser::typeOfFile ("scene.pkg") == Project::Type_Scene);
    CHECK (ProjectParser::typeOfFile ("anim.GIF") == Project::Type_Scene);
    CHECK (ProjectParser::typeOfFile ("index.html") == Project::Type_Web);
    CHECK (ProjectParser::typeOfFile ("https://example.org/clip.mp4") == Project::Type_Web);
    CHECK (ProjectParser::typeOfFile ("http://example.org") == Project::Type_Web);
    CHECK (ProjectParser::typeOfFile ("www.example.org") == Project::Type_Web);
    CHECK_FALSE (ProjectParser::typeOfFile ("edge://settings").has_value ());

    for (const std::string video : { "a.mp4", "a.wmv", "a.avi", "a.m4v", "a.mov", "a.webm", "a.mkv", "A.MP4" }) {
	INFO (video);
	CHECK (ProjectParser::typeOfFile (video) == Project::Type_Video);
    }

    for (const std::string picture : { "a.png", "a.bmp", "a.jpeg", "a.jpg", "a.jfif", "A.JPG" }) {
	INFO (picture);
	CHECK (ProjectParser::typeOfFile (picture) == Project::Type_StillImage);
    }

    // WE has a rule for .exe (application) too, this engine has no such project type
    CHECK_FALSE (ProjectParser::typeOfFile ("app.exe").has_value ());
    CHECK_FALSE (ProjectParser::typeOfFile ("picture.tga").has_value ());
    CHECK_FALSE (ProjectParser::typeOfFile ("noextension").has_value ());
}

namespace {
Project::Type typeOf (const std::string& projectJson) {
    auto container = std::make_unique<FileSystem::Container> ();
    container->getVFS ().add ("scene.json", R"({ "camera": { "center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0" },
	                   "general": { "orthogonalprojection": { "width": 1920, "height": 1080 } }, "objects": [] })");

    return ProjectParser::parse (
	       JSON::parse (projectJson), std::make_unique<Assets::AssetLocator> (std::move (container))
    )
	->type;
}
}

TEST_CASE ("A project loads whatever its type key says when the file tells the type") {
    CHECK (typeOf (R"({ "type": "scene", "file": "scene.json" })") == Project::Type_Scene);
    CHECK (typeOf (R"({ "type": "Scene", "file": "scene.json" })") == Project::Type_Scene);
    CHECK (typeOf (R"({ "file": "scene.json" })") == Project::Type_Scene);
    CHECK (typeOf (R"({ "type": 7, "file": "scene.json" })") == Project::Type_Scene);
    CHECK (typeOf (R"({ "type": null, "file": "scene.json" })") == Project::Type_Scene);
    CHECK (typeOf (R"({ "type": {}, "file": "scene.json" })") == Project::Type_Scene);
    CHECK (typeOf (R"({ "type": "video", "file": "scene.json" })") == Project::Type_Scene);

    CHECK_THROWS (typeOf (R"({ "file": "scene.dat" })"));
    CHECK_THROWS (typeOf (R"({ "type": 7, "file": "scene.dat" })"));
    CHECK_THROWS (typeOf (R"({ "type": "application", "file": "scene.dat" })"));

    CHECK_THROWS (typeOf (R"({ "type": "scene", "file": 7 })"));
    CHECK_THROWS (typeOf (R"({ "type": "scene" })"));
}

TEST_CASE ("A project whose main file is a picture is a still image wallpaper") {
    for (const std::string file : { "a.png", "a.bmp", "a.jpg", "a.jpeg", "a.jfif" }) {
	INFO (file);
	CHECK (typeOf (R"({ "file": ")" + file + R"(" })") == Project::Type_StillImage);
	CHECK (typeOf (R"({ "type": "image", "file": ")" + file + R"(" })") == Project::Type_StillImage);
	CHECK (typeOf (R"({ "type": "scene", "file": ")" + file + R"(" })") == Project::Type_StillImage);
    }

    CHECK (typeOf (R"({ "type": "image", "file": "scene.dat" })") == Project::Type_StillImage);
}

// "usershadervalues" { property: constant } makes the constant follow the property
TEST_CASE ("usershadervalues bind a pass constant to a user property") {
    Project project {};
    project.properties.emplace (
	"schemecolor",
	Data::Parsers::PropertyParser::parse (
	    JSON { { "type", "color" }, { "text", "Background color" }, { "value", "0.5 0.7 0.8" } }, "schemecolor"
	)
    );

    const auto bound = MaterialParser::parsePass (
	JSON::parse (R"({ "shader": "dome", "usershadervalues": { "schemecolor": "tint" } })"), project
    );

    REQUIRE (bound->constants.contains ("tint"));
    CHECK (bound->constants.at ("tint")->property != nullptr);

    const auto withDefault = MaterialParser::parsePass (
	JSON::parse (
	    R"({ "shader": "dome", "constantshadervalues": { "tint": { "value": "1 0 0" }, "other": 2 }, "usershadervalues": { "schemecolor": "tint", "missing": 7 } })"
	),
	project
    );

    REQUIRE (withDefault->constants.contains ("tint"));
    CHECK (withDefault->constants.at ("tint")->property != nullptr);
    CHECK (withDefault->constants.contains ("other"));
    CHECK (!withDefault->constants.contains ("7"));

    const auto unbound = MaterialParser::parsePass (
	JSON::parse (R"({ "shader": "dome", "usershadervalues": { "nothing": "tint" } })"), project
    );

    CHECK (!unbound->constants.contains ("tint"));
}

TEST_CASE ("Material blending takes the modes WE 2.9 added in its table order") {
    using namespace Data::Model;

    const char* names[] = { "normal",     "translucent",  "additive",        "alphatocoverage",  "screen",
			    "multiply",   "subtractive",  "exclusion",       "lighten",          "darken",
			    "modulate2x", "negativetint", "inversemultiply", "modulatedadditive" };

    for (int index = 0; index < 14; index++) {
	const BlendingMode mode = MaterialParser::parseBlendMode (names[index]);

	CHECK (weBlendingIndex (mode) == index);
	CHECK (blendingFromWeIndex (index) == mode);
    }

    CHECK (MaterialParser::parseBlendMode ("overlay") == BlendingMode_Normal);
    CHECK (blendingFromWeIndex (14) == BlendingMode_Normal);

    // the switch of wallpaper64 2.9 over the same index
    constexpr std::array prep = { 0, 0, 1, 2, 3, 3, 0, 3, 0, 0, 4, 3, 3, 3 };
    for (int index = 0; index < static_cast<int> (prep.size ()); index++) {
	CHECK (nativeBlendPrep (blendingFromWeIndex (index)) == prep[index]);
	// normal and alphatocoverage are the solid ones
	CHECK (isBlended (blendingFromWeIndex (index)) == (index != 0 && index != 3));
    }
}
