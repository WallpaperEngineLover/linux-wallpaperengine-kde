#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <unistd.h>

#include <sstream>

#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WallpaperEngine/Data/Assets/Package.h"
#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Data/Parsers/PackageParser.h"
#include "WallpaperEngine/Data/Parsers/ProjectParser.h"
#include "WallpaperEngine/Editor/PackageWriter.h"
#include "WallpaperEngine/Editor/ProjectBuilder.h"
#include "WallpaperEngine/FileSystem/Container.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Editor;

namespace {
TextureImage swatch () {
    TextureImage image { 32, 16, {} };

    for (int i = 0; i < 32 * 16; i++) {
	image.rgba.insert (image.rgba.end (), { 200, 60, 60, 255 });
    }

    return image;
}
}

TEST_CASE ("an imported image becomes a layer with its texture, material and model", "[editor]") {
    auto project = ProjectBuilder::create2D ("demo", 1280, 720);
    const int id = project.addImage ("swatch", swatch ());

    CHECK (id == 1);

    const auto& object = *project.scene ().object (id);

    CHECK (object.at ("image") == "models/swatch.json");
    CHECK (object.at ("origin") == "640.00000 360.00000 0.00000");
    CHECK (object.at ("size") == "32.00000 16.00000");

    const auto files = project.files ();

    CHECK (files.count ("materials/swatch.tex") == 1);
    CHECK (files.count ("materials/swatch.json") == 1);
    CHECK (files.count ("models/swatch.json") == 1);
    CHECK (files.count ("scene.json") == 1);
    CHECK (files.count ("project.json") == 1);

    const std::string model (files.at ("models/swatch.json").begin (), files.at ("models/swatch.json").end ());

    CHECK (model == "{\r\n\t\"autosize\" : true,\r\n\t\"material\" : \"materials/swatch.json\"\r\n}");
}

TEST_CASE ("a cropped import writes the importer's cropoffset into the model", "[editor]") {
    auto project = ProjectBuilder::create2D ("demo", 1280, 720);

    project.addImage (
	"swatch", swatch (), {}, std::pair<float, float> { 660.0f, 375.0f }, std::pair<float, float> { 20.0f, -15.5f }
    );

    const auto files = project.files ();
    const std::string model (files.at ("models/swatch.json").begin (), files.at ("models/swatch.json").end ());

    CHECK (
	model
	== "{\r\n\t\"autosize\" : true,\r\n\t\"cropoffset\" : \"20.00000 -15.50000\",\r\n\t\"material\" : "
	   "\"materials/swatch.json\"\r\n}"
    );
    CHECK (project.scene ().object (1)->at ("origin") == "660.00000 375.00000 0.00000");
}

TEST_CASE ("the frames of a GIF become one sprite sheet layer", "[editor]") {
    auto project = ProjectBuilder::create2D ("demo", 1280, 720);
    std::vector<TextureImage> frames;

    for (int frame = 0; frame < 3; frame++) {
	TextureImage image { 16, 8, {} };

	for (int i = 0; i < 16 * 8; i++) {
	    image.rgba.insert (image.rgba.end (), { static_cast<uint8_t> (frame * 100), 0, 0, 255 });
	}

	frames.push_back (std::move (image));
    }

    TextureOptions options;

    options.encoding = TextureEncoding::Rgba8888;
    options.mipmaps = false;

    const int id = project.addAnimatedImage ("anim", frames, 0.25f, options);
    const auto& object = *project.scene ().object (id);

    CHECK (object.at ("size") == "16.00000 8.00000");

    const auto files = project.files ();
    const auto& sheet = files.at ("materials/anim.tex");
    const std::string bytes (sheet.begin (), sheet.end ());
    const std::string material (files.at ("materials/anim.json").begin (), files.at ("materials/anim.json").end ());

    CHECK (bytes.find ("TEXS0003") != std::string::npos);
    CHECK (material.find ("\"SPRITESHEET\" : 1") != std::string::npos);
    CHECK_THROWS (project.addAnimatedImage ("none", {}, 0.1f));

    project.addAnimatedImage ("still", { frames[0] }, 0.1f, options);

    const auto still = project.files ();
    const std::string stillBytes (still.at ("materials/still.tex").begin (), still.at ("materials/still.tex").end ());
    const std::string stillMaterial (
	still.at ("materials/still.json").begin (), still.at ("materials/still.json").end ()
    );

    CHECK (stillBytes.find ("TEXS0003") == std::string::npos);
    CHECK (stillMaterial.find ("SPRITESHEET") == std::string::npos);
}

TEST_CASE ("an imported model becomes an mdl, its materials and a model layer", "[editor]") {
    auto project = ProjectBuilder::create2D ("demo", 1280, 720);
    const ObjModel model = parseObj (
	"mtllib x.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nusemtl skin one\nf 1/1 2/2 3/3\n",
	"newmtl skin one\nKd 0.5 0.5 1\nmap_Kd pics/skin.png\n"
    );
    std::map<std::string, TextureImage> textures;

    textures["pics/skin.png"] = swatch ();

    const int id = project.addModel ("thing", model, textures, 400.0f);
    const auto& object = *project.scene ().object (id);

    CHECK (object.at ("model") == "models/thing/thing.mdl");
    CHECK (object.at ("origin") == "640.00000 360.00000 0.00000");
    CHECK (object.at ("scale") == "400.00000 400.00000 400.00000");

    const auto files = project.files ();

    CHECK (files.count ("models/thing/thing.mdl") == 1);
    CHECK (files.count ("materials/models/thing/skin_one.json") == 1);
    CHECK (files.count ("materials/models/thing/skin.tex") == 1);

    const auto& material = files.at ("materials/models/thing/skin_one.json");
    const std::string text (material.begin (), material.end ());

    CHECK (text.find ("generic2") != std::string::npos);
    CHECK (text.find ("models/thing/skin") != std::string::npos);
    CHECK (text.find ("\"Color\" : \"0.50000 0.50000 1.00000\"") != std::string::npos);

    const auto& mdl = files.at ("models/thing/thing.mdl");
    const std::string head (mdl.begin (), mdl.begin () + 8);

    CHECK (head == "MDLV0014");
}

TEST_CASE ("a built project loads in the engine, from a folder and from its package", "[editor]") {
    auto project = ProjectBuilder::create2D ("demo", 1280, 720);

    project.addImage ("swatch", swatch ());

    const auto root = std::filesystem::canonical (std::filesystem::temp_directory_path ())
	/ ("lwe-builder-test-" + std::to_string (getpid ()));

    const auto files = project.files ();

    for (const auto& [path, data] : files) {
	std::filesystem::create_directories ((root / path).parent_path ());
	std::ofstream (root / path, std::ios::binary)
	    .write (reinterpret_cast<const char*> (data.data ()), static_cast<std::streamsize> (data.size ()));
    }

    auto container = std::make_unique<FileSystem::Container> ();

    container->mount (root, "/");

    const auto loaded = Data::Parsers::ProjectParser::parse (
	Data::JSON::JSON::parse (std::string (files.at ("project.json").begin (), files.at ("project.json").end ())),
	std::make_unique<Assets::AssetLocator> (std::move (container))
    );

    REQUIRE (loaded != nullptr);
    CHECK (loaded->title == "demo");

    const auto* scene = loaded->wallpaper->as<Data::Model::Scene> ();

    REQUIRE (scene != nullptr);
    CHECK (scene->objects.size () == 1);

    std::filesystem::remove_all (root);

    const auto bytes = project.package ();
    const auto package = Data::Parsers::PackageParser::parse (
	std::make_shared<std::stringstream> (std::string (bytes.begin (), bytes.end ()))
    );

    REQUIRE (package != nullptr);
    CHECK (package->files.size () == 4);
}

TEST_CASE ("fileText gives generated and added files, the package lists them sorted without project.json", "[editor]") {
    auto project = ProjectBuilder::create2D ("demo", 640, 360);

    project.addImage ("swatch", swatch ());
    project.addFile ("aaa/first.txt", { 'o', 'k' });
    project.addFile ("zzz/last.txt", { 'z' });

    const auto files = project.files ();

    CHECK (
	project.fileText ("scene.json")
	== std::string (files.at ("scene.json").begin (), files.at ("scene.json").end ())
    );
    CHECK (
	project.fileText ("project.json")
	== std::string (files.at ("project.json").begin (), files.at ("project.json").end ())
    );
    CHECK (project.fileText ("aaa/first.txt") == "ok");
    CHECK (!project.fileText ("missing.txt"));

    const auto packed = readPackage (project.package ());
    std::vector<std::string> expected;

    for (const auto& [path, bytes] : files) {
	if (path != "project.json") {
	    expected.push_back (path);
	}
    }

    REQUIRE (packed.size () == expected.size ());

    for (size_t i = 0; i < packed.size (); i++) {
	CHECK (packed[i].name == expected[i]);
	CHECK (packed[i].data == files.at (expected[i]));
    }
}

TEST_CASE ("an imported puppet gets its model, mdl and animation layer", "[editor]") {
    auto project = ProjectBuilder::create2D ("demo", 512, 512);
    const nlohmann::json source = nlohmann::json::parse (R"({
	"version": "PUED0002", "skinning": true,
	"puppet": {
	    "bones": [ { "id": 0, "name": "root", "origin": "0 0 0", "angles": "0 0 0", "parent": -1 },
		       { "id": 1, "name": "b", "origin": "30 0 0", "angles": "0 0 0", "parent": 0 } ],
	    "vertices": [
		{ "id": 0, "position": "0 0 0", "uvs": "0 0", "indices": "1 0 0 0", "weights": "1 0 0 0" },
		{ "id": 1, "position": "64 0 0", "uvs": "1 0", "indices": "1 0 0 0", "weights": "1 0 0 0" },
		{ "id": 2, "position": "0 64 0", "uvs": "0 1", "indices": "1 0 0 0", "weights": "1 0 0 0" },
		{ "id": 3, "position": "64 64 0", "uvs": "1 1", "indices": "1 0 0 0", "weights": "1 0 0 0" } ],
	    "faces": [ [ 0, 1, 2 ], [ 1, 3, 2 ] ] },
	"animations": [ { "id": 7, "name": "spin", "mode": "loop", "wraploop": true, "fps": 30, "length": 30, "bones": [
	    { "id": 1, "angles": { "c2": [ { "frame": 0, "value": 0 }, { "frame": 30, "value": 6.28 } ] } } ] } ]
    })");
    const int id = project.addPuppet ("blob", swatch (), source);
    const auto files = project.files ();

    CHECK (files.count ("models/blob_puppet.mdl") == 1);

    const std::string model (files.at ("models/blob.json").begin (), files.at ("models/blob.json").end ());

    CHECK (model.find ("\"puppet\" : \"models/blob_puppet.mdl\"") != std::string::npos);

    const auto& layers = project.scene ().object (id)->at ("animationlayers");

    REQUIRE (layers.size () == 1);
    CHECK (layers[0].at ("animation") == 7);
    CHECK (layers[0].at ("name") == "spin");
    CHECK (layers[0].at ("id") != id);

    auto broken = source;

    broken["puppet"].erase ("faces");
    CHECK_THROWS (project.addPuppet ("broken", swatch (), broken));
    CHECK (project.scene ().objectCount () == 1);
    CHECK (project.files ().count ("materials/broken.tex") == 0);
}

TEST_CASE ("project.json values are set and flagged as changed", "[editor]") {
    auto project = ProjectBuilder::create2D ("Before", 1920, 1080);

    CHECK_FALSE (project.projectChanged ());
    CHECK (project.project ()["title"] == "Before");

    project.setProjectValue ("title", "After");
    project.setProjectValue ("preview", "preview.jpg");

    CHECK (project.projectChanged ());
    CHECK (project.project ()["title"] == "After");

    const auto files = project.files ();
    const std::string text (files.at ("project.json").begin (), files.at ("project.json").end ());

    CHECK (text.find ("\"After\"") != std::string::npos);
    CHECK (text.find ("\"preview\" : \"preview.jpg\"") != std::string::npos);

    // a project.json with a trailing comma (the real loader accepts it) opens
    const auto opened = ProjectBuilder::open (
	SceneDocument::blank2D (640, 360).text (), R"({"title": "Loose", "type": "scene", "file": "scene.json", })"
    );

    CHECK (opened.project ()["title"] == "Loose");
    CHECK_FALSE (opened.projectChanged ());
}

TEST_CASE ("a scene whose projection size is null opens", "[editor]") {
    const std::string scene
	= R"({"camera": {}, "general": {"orthogonalprojection": {"width": null, "height": 720}}, "objects": [], "version": 5})";

    CHECK_NOTHROW (ProjectBuilder::open (scene, R"({"title": "Null size", "type": "scene", "file": "scene.json"})"));
}

TEST_CASE ("the 3D Scene template is a perspective scene with the editor's default camera", "[editor]") {
    auto project = ProjectBuilder::create3D ("tri");
    const auto& root = project.scene ().root ();

    CHECK (root["objects"].empty ());
    CHECK (root["version"] == 5);
    CHECK (root["general"]["orthogonalprojection"].is_null ());
    CHECK_FALSE (root["general"].contains ("perspectiveoverridefov"));
    CHECK (root["general"]["bloom"] == true);
    CHECK (root["general"]["transparentsorting"] == true);
    CHECK (root["general"]["clearcolor"] == "0.70000 0.70000 0.70000");
    CHECK (root["camera"]["eye"] == "2.00000 2.00000 2.00000");
    CHECK (root["camera"]["center"] == "0.00000 0.00000 0.00000");

    const auto files = project.files ();
    const std::string scene (files.at ("scene.json").begin (), files.at ("scene.json").end ());
    const auto again = ProjectBuilder::open (
	scene, std::string (files.at ("project.json").begin (), files.at ("project.json").end ())
    );

    CHECK (again.scene ().root () == root);
}

TEST_CASE (
    "a model in a 3D scene is what the editor writes: the original files, generic4 materials, a bare layer", "[editor]"
) {
    // the editor's own output for this cube on the Windows VM (2026-11-27)
    const std::string obj
	= "mtllib cube.mtl\nv -1 -1 -1\nv 1 -1 -1\nv 1 1 -1\nv -1 1 -1\nvt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nvn 0 0 -1\n"
	  "usemtl red\nf 1/1/1 2/2/1 3/3/1 4/4/1\n";
    const std::string mtl = "newmtl red\nKd 0.8 0.2 0.2\n";
    auto project = ProjectBuilder::create3D ("cube");
    const int id = project.addModel3D ("cube", obj, mtl, {});
    const auto files = project.files ();
    const auto text = [&files] (const std::string& path) {
	const auto& data = files.at (path);

	return std::string (data.begin (), data.end ());
    };

    CHECK (text ("models/cube/cube.obj") == obj);
    CHECK (text ("models/cube/cube.mtl") == mtl);
    CHECK (text ("models/cube/cube.json") == "{\r\n\t\"normals\" : true,\r\n\t\"tangentspace\" : true\r\n}");
    CHECK (
	text ("materials/models/cube/red.json")
	== "{\r\n\t\"passes\" : \r\n\t[\r\n\t\t{\r\n\t\t\t\"combos\" : {},\r\n\t\t\t\"constantshadervalues\" : "
	   "\r\n\t\t\t{\r\n"
	   "\t\t\t\t\"Alpha\" : 1,\r\n\t\t\t\t\"Color\" : \"1.00000 1.00000 1.00000\"\r\n\t\t\t},\r\n\t\t\t\"shader\" "
	   ": \"generic4\",\r\n"
	   "\t\t\t\"textures\" : [ \"util/white\" ]\r\n\t\t}\r\n\t]\r\n}"
    );
    CHECK (files.count ("models/cube/cube.mdl") == 1);

    const nlohmann::json object = *project.scene ().object (id);

    CHECK (object.at ("model") == "models/cube/cube.mdl");
    CHECK (object.at ("name") == "cube");
    CHECK (object.at ("solid") == true);
    CHECK (object.at ("disablepropagation") == false);
    CHECK_FALSE (object.contains ("origin"));
    CHECK_FALSE (object.contains ("scale"));
}

TEST_CASE ("a model with a picture in a 3D scene names its material after the picture", "[editor]") {
    // the editor, VM 2026-11-27: map_Kd cube2_tex.png made materials/models/cube2/cube2_tex.json, the picture, a dxt5
    // .tex-json and the .tex
    const std::string obj = "mtllib m.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl red\nf "
			    "1/1/1 2/2/1 3/3/1\n";
    const std::string mtl = "newmtl red\nmap_Kd maps/cube2_tex.png\n";
    ProjectBuilder::ModelTexture picture { { 1, 2, 3 }, swatch () };
    auto project = ProjectBuilder::create3D ("t");

    project.addModel3D ("cube2", obj, mtl, { { "maps/cube2_tex.png", picture } });

    const auto files = project.files ();

    CHECK (files.count ("materials/models/cube2/cube2_tex.json") == 1);
    CHECK (files.at ("materials/models/cube2/cube2_tex.png") == std::vector<uint8_t> { 1, 2, 3 });
    CHECK (files.count ("materials/models/cube2/cube2_tex.tex") == 1);

    const auto& tex = files.at ("materials/models/cube2/cube2_tex.tex-json");

    CHECK (
	std::string (tex.begin (), tex.end ()) == "{\r\n\t\"format\" : \"dxt5\",\r\n\t\"nonpoweroftwo\" : true\r\n}"
    );

    const auto& material = files.at ("materials/models/cube2/cube2_tex.json");

    CHECK (std::string (material.begin (), material.end ()).find ("\"models/cube2/cube2_tex\"") != std::string::npos);

    TextureOptions chosen;

    chosen.encoding = TextureEncoding::Rgba8888;
    chosen.mipmaps = false;
    chosen.clampUvs = true;
    chosen.pointFilter = true;

    auto second = ProjectBuilder::create3D ("t");

    second.addModel3D ("cube2", obj, mtl, { { "maps/cube2_tex.png", picture } }, chosen);

    const auto secondFiles = second.files ();
    const auto& settings = secondFiles.at ("materials/models/cube2/cube2_tex.tex-json");

    CHECK (
	std::string (settings.begin (), settings.end ())
	== "{\r\n\t\"clampuvs\" : true,\r\n\t\"format\" : \"rgba8888\",\r\n\t\"nointerpolation\" : "
	   "true,\r\n\t\"nomip\" : true,\r\n"
	   "\t\"nonpoweroftwo\" : true\r\n}"
    );
}

TEST_CASE ("Select Texture and Select Normal Map of a material in a 3D scene", "[editor]") {
    // the editor, VM 2026-11-27: a material `red` without a picture got a chosen texture and normal map: the material
    // keeps its name, its textures are both, the normal map is "rg88n" with half mipmaps and only the Clamp UVs box
    const std::string obj = "mtllib m.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl red\nf "
			    "1/1/1 2/2/1 3/3/1\n";
    TextureOptions options;

    options.clampUvs = true;
    options.mipmaps = false;
    options.pointFilter = true;

    ProjectBuilder::ModelTexture diffuse { { 1 }, swatch () };
    ProjectBuilder::ModelTexture normal { { 2 }, swatch () };
    auto project = ProjectBuilder::create3D ("t");

    project.addModel3D (
	"cube", obj, "newmtl red\nKd 1 0 0\n", { { "a/cube2_tex.png", diffuse }, { "b/nrm_map.png", normal } }, options,
	{ { "red", { "a/cube2_tex.png", "b/nrm_map.png" } } }
    );

    const auto files = project.files ();
    const auto text = [&files] (const std::string& path) {
	const auto& data = files.at (path);

	return std::string (data.begin (), data.end ());
    };

    CHECK (
	text ("materials/models/cube/red.json")
	== "{\r\n\t\"passes\" : \r\n\t[\r\n\t\t{\r\n\t\t\t\"combos\" : {},\r\n\t\t\t\"shader\" : \"generic4\",\r\n"
	   "\t\t\t\"textures\" : [ \"models/cube/cube2_tex\", \"models/cube/nrm_map\" ]\r\n\t\t}\r\n\t]\r\n}"
    );
    CHECK (
	text ("materials/models/cube/cube2_tex.tex-json")
	== "{\r\n\t\"clampuvs\" : true,\r\n\t\"format\" : \"dxt5\",\r\n\t\"nointerpolation\" : true,\r\n\t\"nomip\" : "
	   "true,\r\n"
	   "\t\"nonpoweroftwo\" : true\r\n}"
    );
    CHECK (
	text ("materials/models/cube/nrm_map.tex-json")
	== "{\r\n\t\"clampuvs\" : true,\r\n\t\"format\" : \"rg88n\",\r\n\t\"halfmip\" : true,\r\n\t\"nonpoweroftwo\" : "
	   "true\r\n}"
    );
    CHECK (files.count ("materials/models/cube/nrm_map.tex") == 1);
}
