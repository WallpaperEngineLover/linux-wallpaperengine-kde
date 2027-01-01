#include <catch2/catch_test_macros.hpp>

#include <cstring>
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

TEST_CASE ("an import stands in the middle of the scene as it is now", "[editor]") {
    ProjectBuilder project = ProjectBuilder::create2D ("Grown", 1920, 1080);

    project.scene ().setGeneral ("orthogonalprojection", { { "width", 3840 }, { "height", 2000 } });

    const int id = project.addImage ("swatch", swatch ());

    CHECK (project.scene ().object (id)->at ("origin") == "1920.00000 1000.00000 0.00000");
}

TEST_CASE ("a texture scaled to cover a size says so in its settings and shows that size", "[editor]") {
    TextureOptions options = importedImageOptions ();

    options.cover = std::pair { 8, 8 };

    const auto settings = textureSettingsOf (options);

    CHECK (settings.at ("cropandresize") == true);
    CHECK (textureOptionsFromJson (settings).cover == options.cover);
    CHECK (texturePictureSize (swatch (), options) == std::pair { 8, 8 });

    options.crop = TextureCrop { 4, 2, 20, 10, 1 };
    CHECK_FALSE (textureSettingsOf (options).contains ("cropandresize"));

    // twice as wide as wanted: the middle stays, a quarter goes on each side
    TextureImage wide { 4, 1, { 1, 1, 1, 255, 2, 2, 2, 255, 3, 3, 3, 255, 4, 4, 4, 255 } };
    const TextureImage middle = coverResized (wide, 2, 1);

    CHECK (middle.rgba == std::vector<uint8_t> { 2, 2, 2, 255, 3, 3, 3, 255 });
}

TEST_CASE ("an import keeps the picture and its texture settings next to the texture", "[editor]") {
    auto project = ProjectBuilder::create2D ("demo", 1280, 720);
    TextureOptions options = importedImageOptions ();

    options.crop = TextureCrop { 4, 2, 20, 10, 1 };

    const int id = project.addImage ("swatch", swatch (), options);
    const auto settings = nlohmann::json::parse (*project.fileText ("materials/swatch.tex-json"));
    const auto material = nlohmann::json::parse (*project.fileText ("materials/swatch.json"));

    CHECK (project.scene ().object (id)->at ("size") == "18.00000 10.00000");
    CHECK (sourceFileOf (*project.file ("materials/swatch.png")) == TextureOptions::SourceFile::Png);
    CHECK (
	settings
	== nlohmann::json { { "bleedtransparentcolors", true },
			    { "clampuvs", true },
			    { "format", "rgba8888" },
			    { "halfmip", true },
			    { "nonpoweroftwo", true },
			    { "croptransparent", true },
			    { "croppadding", 1 },
			    { "cropx0", 4 },
			    { "cropx1", 20 },
			    { "cropy0", 2 },
			    { "cropy1", 10 } }
    );
    CHECK (material.at ("passes").at (0).at ("shader") == "genericimage4");
    CHECK (material.at ("passes").at (0).at ("combos") == nlohmann::json::object ());

    const auto again = textureFiles ("swatch", swatch (), {}, R"({ "editor" : { "a" : 1 }, "halfmip" : true })");
    const auto& text = again.at ("materials/swatch.tex-json");
    const auto kept = nlohmann::json::parse (text.begin (), text.end ());

    CHECK (kept.at ("editor").at ("a") == 1);
    CHECK_FALSE (kept.contains ("halfmip"));
}

TEST_CASE ("a picture in a 3D scene tests and writes the depth", "[editor]") {
    const auto depthOf = [] (const char* general) {
	ProjectBuilder project = ProjectBuilder::open (
	    std::string (R"({"camera": {}, "general": {)") + general + R"(}, "objects": []})",
	    R"({"file": "scene.json"})"
	);

	project.addImage ("flat", { 1, 1, { 255, 255, 255, 255 } });

	const auto pass = nlohmann::json::parse (*project.fileText ("materials/flat.json"))["passes"][0];

	return pass["depthtest"].get<std::string> () + " " + pass["depthwrite"].get<std::string> ();
    };

    CHECK (depthOf (R"("orthogonalprojection": null)") == "enabled enabled");
    CHECK (depthOf ("") == "enabled enabled");
    CHECK (depthOf (R"("orthogonalprojection": {"width": 1920, "height": 1080})") == "disabled disabled");
}

TEST_CASE ("a sprite gets WE 2.9's billboard4 material, the default texture without a picture", "[editor]") {
    auto project = ProjectBuilder::create2D ("demo", 1280, 720);
    const int plain = project.addSprite ("", std::nullopt);
    const int second = project.addSprite ("", std::nullopt);
    const int pictured = project.addSprite ("swatch", swatch ());
    const int saved = project.addSprite ("", std::nullopt, [] (const std::string& path) {
	return path == "materials/sunsprite_greyscale_2_sprite.json";
    });

    CHECK (project.scene ().object (saved)->at ("sprite") == "materials/sunsprite_greyscale_3_sprite.json");
    CHECK (project.scene ().object (plain)->at ("sprite") == "materials/sunsprite_greyscale_sprite.json");
    CHECK (project.scene ().object (plain)->at ("name") == "sunsprite_greyscale_sprite");
    CHECK (project.scene ().object (second)->at ("sprite") == "materials/sunsprite_greyscale_1_sprite.json");
    CHECK (project.scene ().object (pictured)->at ("sprite") == "materials/swatch_sprite.json");
    CHECK (project.hasFile ("materials/swatch.tex"));
    CHECK_FALSE (project.hasFile ("materials/sunsprite_greyscale.tex"));

    const auto material = nlohmann::json::parse (*project.fileText ("materials/sunsprite_greyscale_sprite.json"));
    const auto& pass = material.at ("passes").at (0);

    CHECK (pass.at ("shader") == "billboard4");
    CHECK (pass.at ("blending") == "additive");
    CHECK (pass.at ("depthtest") == "disabled");
    CHECK (pass.at ("depthwrite") == "disabled");
    CHECK (pass.at ("cullmode") == "nocull");
    CHECK (pass.at ("combos") == nlohmann::json { { "LIGHTING", 0 }, { "RECEIVESHADOWS", 1 }, { "SPRITE", 1 } });
    CHECK (pass.at ("textures") == nlohmann::json::array ({ "sprites/sunsprite_greyscale" }));
    CHECK (
	nlohmann::json::parse (*project.fileText ("materials/swatch_sprite.json")).at ("passes").at (0).at ("textures")
	== nlohmann::json::array ({ "swatch" })
    );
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

    const int id = project.addAnimatedImage ("anim", frames, { 0.25f, 0.25f, 0.5f }, options);
    const auto& object = *project.scene ().object (id);

    CHECK (object.at ("size") == "16.00000 8.00000");

    const auto files = project.files ();
    const auto& sheet = files.at ("materials/anim.tex");
    const std::string bytes (sheet.begin (), sheet.end ());
    const std::string material (files.at ("materials/anim.json").begin (), files.at ("materials/anim.json").end ());

    CHECK (bytes.find ("TEXS0003") != std::string::npos);
    CHECK (material.find ("\"SPRITESHEET\" : 1") != std::string::npos);
    CHECK_THROWS (project.addAnimatedImage ("none", {}, {}));

    // a frame sequence is bled frame by frame, a GIF never
    frames[1].rgba[0] = 7;
    frames[1].rgba[3] = 0;

    const auto plain = compileSpriteSheet (frames, 0.1f, options);

    options.bleedTransparent = true;
    CHECK (compileSpriteSheet (frames, 0.1f, options) != plain);
    CHECK (compileSpriteSheet (frames, 0.1f, withSource (options, { 'G', 'I', 'F', '8' })) == plain);
    options.bleedTransparent = false;

    project.addAnimatedImage ("still", { frames[0] }, { 0.1f }, options);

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

TEST_CASE (
    "fileText gives generated and added files, the package lists them sorted without project.json and texture sources",
    "[editor]"
) {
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
	if (path != "project.json" && !path.ends_with (".png") && !path.ends_with (".tex-json")) {
	    expected.push_back (path);
	}
    }

    REQUIRE (packed.size () == expected.size ());

    for (size_t i = 0; i < packed.size (); i++) {
	CHECK (packed[i].name == expected[i]);
	CHECK (packed[i].data == files.at (expected[i]));
    }
}

TEST_CASE ("a puppet of a cropped picture is cut from what the crop leaves", "[editor]") {
    const nlohmann::json source = nlohmann::json::parse (R"({
	"version": "PUED0003", "skinning": true,
	"puppet": { "holes": false, "subdivision": 1,
	    "bones": [ { "id": 0, "name": "root", "origin": "0 0 0", "angles": "0 0 0", "parent": -1 },
		       { "id": 1, "name": "b", "origin": "0 20 0", "angles": "0 0 0", "parent": 0 } ] } })");
    TextureImage image { 128, 96, std::vector<uint8_t> (128 * 96 * 4) };

    for (int y = 20; y < 70; y++) {
	std::fill_n (&image.rgba[(static_cast<size_t> (y) * 128 + 40) * 4], 32 * 4, uint8_t { 255 });
    }

    TextureOptions options;

    options.encoding = TextureEncoding::Rgba8888;

    auto expected = ProjectBuilder::create2D ("demo", 512, 512);
    auto project = ProjectBuilder::create2D ("demo", 512, 512);
    const TextureCrop crop { .x0 = 40, .y0 = 20, .x1 = 72, .y1 = 70, .padding = 2 };

    expected.addPuppet ("arm", croppedPicture (image, crop), source, options);
    options.crop = crop;
    project.addPuppet ("arm", image, source, options);

    CHECK (project.files ().at ("models/arm_puppet.mdl") == expected.files ().at ("models/arm_puppet.mdl"));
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

    broken["puppet"]["faces"] = nlohmann::json::array ({ nlohmann::json::array ({ 0, 1, 99 }) });
    CHECK_THROWS (project.addPuppet ("broken", swatch (), broken));
    CHECK (project.scene ().objectCount () == 1);
    CHECK (project.files ().count ("materials/broken.tex") == 0);

    project.scene ().undo ();
    CHECK (project.scene ().object (id) == nullptr);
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

TEST_CASE ("a model with vertex colours is imported with them unless the box is cleared", "[editor]") {
    const std::string obj = "v 0 0 0 1 0 0\nv 1 0 0 0 1 0\nv 0 1 0 0 0 1\nvt 0 0\nvt 1 0\nvt 0 1\nusemtl red\n"
			    "f 1/1 2/2 3/3\n";

    for (const bool chosen : { true, false }) {
	auto project = ProjectBuilder::create3D ("coloured");

	project.addModel3D ("tri", obj, "newmtl red\nKd 1 1 1\n", {}, {}, {}, {}, nullptr, chosen);

	const auto files = project.files ();
	const auto& config = files.at ("models/tri/tri.json");
	const auto settings = nlohmann::json::parse (config.begin (), config.end ());
	const auto& material = files.at ("materials/models/tri/red.json");
	const auto pass = nlohmann::json::parse (material.begin (), material.end ()).at ("passes").at (0);
	const auto& mdl = files.at ("models/tri/tri.mdl");
	uint32_t format = 0;

	std::memcpy (&format, mdl.data () + 9, 4);

	CHECK (settings.at ("hasvertexcolors") == true);
	CHECK (settings.contains ("vertexcolors") == chosen);
	CHECK (pass.at ("combos").contains ("VERTEXCOLOR") == chosen);
	CHECK (format == (chosen ? 0x800000fu : 0xfu));
    }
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
    CHECK (
	text ("models/cube/cube.json")
	== "{\r\n\t\"hasvertexcolors\" : false,\r\n\t\"normals\" : true,\r\n\t\"separatematerials\" : true,\r\n\t"
	   "\"tangentspace\" : true\r\n}"
    );
    CHECK (
	text ("materials/models/cube/red.json")
	== "{\r\n\t\"passes\" : \r\n\t[\r\n\t\t{\r\n\t\t\t\"combos\" : {},\r\n\t\t\t\"constantshadervalues\" : "
	   "\r\n\t\t\t{\r\n"
	   "\t\t\t\t\"Alpha\" : 1,\r\n\t\t\t\t\"Color\" : \"1 1 1\"\r\n\t\t\t},\r\n\t\t\t\"shader\" "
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

TEST_CASE ("A deleted project file stays deleted until the project is saved", "[editor]") {
    ProjectBuilder project = ProjectBuilder::create2D ("Test", 64, 64);

    project.addFile ("particles/a.json", { 1 });
    project.removeFile ("particles/a.json");
    CHECK_FALSE (project.isDeleted ("particles/a.json"));

    project.deleteFile ("particles/a.json");
    CHECK_FALSE (project.hasFile ("particles/a.json"));
    CHECK (project.withoutHistory ().isDeleted ("particles/a.json"));

    // an action that failed took its own new file back, the folder's old one must not show again
    project.addFile ("particles/a.json", { 2 });
    CHECK (project.withoutHistory ().hasFile ("particles/a.json"));
    project.removeFile ("particles/a.json");
    CHECK (project.isDeleted ("particles/a.json"));

    // what is saved is read from the folder again, where another program may have changed it
    project.addFile ("particles/b.json", { 3 });
    project.markFilesSaved ();
    CHECK (project.deletedFiles ().empty ());
    CHECK (project.filePaths ().empty ());
}

TEST_CASE ("A project on disk has its files, not the deleted ones and none outside the folder", "[editor]") {
    namespace fs = std::filesystem;

    const fs::path root = fs::temp_directory_path () / ("lwe_apply_" + std::to_string (getpid ()));
    const auto write = [&root] (const std::string& name, const std::vector<uint8_t>& bytes) {
	fs::create_directories ((root / name).parent_path ());
	std::ofstream (root / name, std::ios::binary)
	    .write (reinterpret_cast<const char*> (bytes.data ()), static_cast<std::streamsize> (bytes.size ()));

	return true;
    };
    ProjectBuilder project = ProjectBuilder::create2D ("Test", 64, 64);
    std::string failed;

    write ("old.json", { 1 });
    write ("again.json", { 1 });
    project.deleteFile ("old.json");
    project.deleteFile ("again.json");
    project.addFile ("again.json", { 2 });
    CHECK (project.applyTo (root, failed, write));
    CHECK_FALSE (fs::exists (root / "old.json"));
    CHECK (fs::exists (root / "again.json"));
    CHECK (fs::exists (root / "scene.json"));

    project.addFile ("../outside.json", { 3 });
    CHECK_FALSE (project.applyTo (root, failed, write));
    CHECK (failed == "../outside.json");
    CHECK_FALSE (fs::exists (root.parent_path () / "outside.json"));
    fs::remove_all (root);
}

TEST_CASE ("The undo list and the project hold the same bytes of a file", "[editor]") {
    ProjectBuilder project = ProjectBuilder::create2D ("Test", 64, 64);

    project.scene ().setFileSink ([&project] (const std::string& path, const SceneDocument::FileBytes& bytes) {
	bytes ? project.addFile (path, *bytes) : project.deleteFile (path);
    });
    project.scene ().recordFile ("a.tex", std::nullopt, SharedBytes { 1, 2, 3 });

    const auto first = project.sharedFile ("a.tex");

    REQUIRE (first.has_value ());
    project.scene ().recordFile ("a.tex", first, SharedBytes { 4 });
    CHECK (project.file ("a.tex") == std::vector<uint8_t> { 4 });
    project.scene ().undo ();
    CHECK (project.sharedFile ("a.tex")->data () == first->data ());
    CHECK (project.withoutHistory ().sharedFile ("a.tex")->data () == first->data ());
}

TEST_CASE ("the pictures of a model keep their own names and kinds", "[editor]") {
    const std::string shape = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\n";
    const std::string obj = shape
	+ "usemtl one\nf 1/1/1 2/2/1 3/3/1\nusemtl two\nf 1/1/1 2/2/1 3/3/1\nusemtl three\nf 1/1/1 2/2/1 3/3/1\n";
    const std::string mtl
	= "newmtl one\nmap_Kd a/skin.jpg\nnewmtl two\nmap_Kd b/skin.jpg\nnewmtl three\nmap_Kd a/skin.jpg\n";
    TextureImage other = swatch ();

    other.rgba[0] ^= 0xff;

    auto flat = ProjectBuilder::create2D ("demo", 1280, 720);

    flat.addModel ("thing", parseObj (obj, mtl), { { "a/skin.jpg", swatch () }, { "b/skin.jpg", other } }, 400.0f);

    const auto textureOf = [files = flat.files ()] (const std::string& material) {
	const auto& bytes = files.at ("materials/models/thing/" + material + ".json");

	return nlohmann::json::parse (bytes)["passes"][0]["textures"][0].get<std::string> ();
    };

    CHECK (textureOf ("one") == "models/thing/skin");
    CHECK (textureOf ("two") == "models/thing/skin_2");
    CHECK (textureOf ("three") == "models/thing/skin");
    CHECK (*flat.file ("materials/models/thing/skin.tex") == compileTexture (swatch (), {}));
    CHECK (*flat.file ("materials/models/thing/skin_2.tex") == compileTexture (other, {}));

    auto deep = ProjectBuilder::create3D ("t");

    deep.addModel3D (
	"thing", shape + "usemtl one\nf 1/1/1 2/2/1 3/3/1\n", mtl, { { "a/skin.jpg", { { 1, 2, 3 }, swatch () } } }
    );
    CHECK (deep.hasFile ("materials/models/thing/skin.jpg"));
    CHECK_FALSE (deep.hasFile ("materials/models/thing/skin.png"));

    auto loud = ProjectBuilder::create3D ("t");

    loud.addModel3D (
	"thing", shape + "usemtl one\nf 1/1/1 2/2/1 3/3/1\n", "newmtl one\nmap_Kd SKIN.JPG\n",
	{ { "SKIN.JPG", { { 1, 2, 3 }, swatch () } } }
    );
    CHECK (loud.hasFile ("materials/models/thing/SKIN.jpg"));
}

TEST_CASE ("texture settings that nest too deep are left behind when the texture is made again", "[editor]") {
    const auto settingsOf = [] (const std::string& stored) {
	const auto files = textureFiles ("a", swatch (), {}, stored);
	const auto& text = files.at ("materials/a.tex-json");

	return nlohmann::json::parse (text.begin (), text.end ());
    };

    CHECK (settingsOf (R"({"editor": {"mark": 1}})")["editor"]["mark"] == 1);
    CHECK_FALSE (
	settingsOf (R"({"editor": )" + std::string (200000, '[') + std::string (200000, ']') + "}").contains ("editor")
    );
}

TEST_CASE ("long names in an imported model still make files that can be saved", "[editor]") {
    const std::string material (300, 'm');
    const std::string picture = std::string (240, 'p') + ".png";
    const std::string obj = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl " + material
	+ "\nf 1/1/1 2/2/1 3/3/1\nusemtl pictured\nf 1/1/1 2/2/1 3/3/1\n";
    const std::string mtl = "newmtl " + material + "\nKd 1 0 0\nnewmtl pictured\nmap_Kd " + picture + "\n";
    auto project = ProjectBuilder::create3D ("t");

    project.addModel3D ("thing", obj, mtl, { { picture, { { 1 }, swatch () } } });

    const auto files = project.files ();
    const auto& model = files.at ("models/thing/thing.mdl");
    const std::string compiled (model.begin (), model.end ());
    size_t materials = 0;

    for (const auto& [path, bytes] : files) {
	const std::string name = path.substr (path.rfind ('/') + 1);

	CHECK (name.size () <= 255);

	if (path.starts_with ("materials/models/thing/") && path.ends_with (".json")) {
	    CHECK (compiled.find (path + '\0') != std::string::npos);
	    materials++;
	}
    }

    CHECK (materials == 2);
}

TEST_CASE ("a picture that materials share is stored with the settings of the last one", "[editor]") {
    const std::string obj
	= "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl a\nf 1/1/1 2/2/1 3/3/1\n"
	  "usemtl b\nf 1/1/1 2/2/1 3/3/1\nusemtl c\nf 1/1/1 2/2/1 3/3/1\nusemtl d\nf 1/1/1 2/2/1 3/3/1\n";
    TextureOptions sharp;

    sharp.pointFilter = true;

    const auto storedWith
	= [&] (const std::optional<TextureOptions>& third, const std::optional<TextureOptions>& last) {
	      auto project = ProjectBuilder::create3D ("t");

	      project.addModel3D (
		  "thing", obj, "newmtl a\nnewmtl b\nnewmtl c\nnewmtl d\n",
		  { { "skin.png", { { 1 }, swatch (), {} } } }, {},
		  { { "a", { "skin.png", "", {} } },
		    { "b", { "skin.png", "", sharp } },
		    { "c", { "skin.png", "", third } },
		    { "d", { "skin.png", "", last } } }
	      );

	      const auto settings = project.fileText ("materials/models/thing/skin.tex-json").value ();

	      return std::pair { project.file ("materials/models/thing/skin.tex").value (),
				 settings.find ("nointerpolation") != std::string::npos };
	  };

    CHECK (storedWith ({}, {}) == std::pair { compileTexture (swatch (), {}), false });
    CHECK (storedWith ({}, sharp) == std::pair { compileTexture (swatch (), sharp), true });
    CHECK (storedWith (sharp, sharp) == std::pair { compileTexture (swatch (), sharp), true });
}

TEST_CASE ("pictures of one name from two folders stay two pictures in a 3D scene", "[editor]") {
    TextureImage blue = swatch (), up = swatch ();

    for (size_t i = 0; i < blue.rgba.size (); i += 4) {
	blue.rgba[i] = 0;
	up.rgba[i + 2] = 255;
    }

    const std::string obj
	= "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nusemtl wood\nf 1/1/1 2/2/1 3/3/1\n"
	  "usemtl stone\nf 1/1/1 2/2/1 3/3/1\nusemtl copy\nf 1/1/1 2/2/1 3/3/1\n";
    const std::map<std::string, ProjectBuilder::ModelTexture> pictures
	= { { "/wood/colour.png", { { 1 }, swatch (), {} } },
	    { "/stone/Colour.png", { { 2 }, blue, {} } },
	    { "/other/colour.png", { { 1 }, swatch (), {} } },
	    { "/wood/up/colour.png", { { 3 }, up, {} } } };
    auto project = ProjectBuilder::create3D ("t");

    project.addModel3D (
	"thing", obj, "newmtl wood\nnewmtl stone\nnewmtl copy\n", pictures, {},
	{ { "wood", { "/wood/colour.png", "/wood/up/colour.png", {} } },
	  { "stone", { "/stone/Colour.png", "", {} } },
	  { "copy", { "/other/colour.png", "", {} } } }
    );

    const auto files = project.files ();
    const auto shown = [&files] (const std::string& material, size_t slot) {
	const auto material3D = nlohmann::json::parse (files.at ("materials/models/thing/" + material + ".json"));

	return files.at ("materials/" + material3D["passes"][0]["textures"][slot].get<std::string> () + ".png");
    };

    CHECK (shown ("wood", 0) == std::vector<uint8_t> { 1 });
    CHECK (shown ("wood", 1) == std::vector<uint8_t> { 3 });
    CHECK (shown ("stone", 0) == std::vector<uint8_t> { 2 });
    CHECK (shown ("copy", 0) == std::vector<uint8_t> { 1 });
    CHECK (files.contains ("materials/models/thing/colour.tex"));
    CHECK (files.contains ("materials/models/thing/Colour_3.tex"));
    CHECK (std::ranges::count_if (files, [] (const auto& file) { return file.first.ends_with (".tex"); }) == 3);
}
