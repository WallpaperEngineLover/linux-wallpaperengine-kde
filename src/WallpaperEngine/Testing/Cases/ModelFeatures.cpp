#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstring>

#include "OpenSpaceFixtures.h"
#include "WallpaperEngine/Editor/AssimpScene.h"
#include "WallpaperEngine/Editor/EmbeddedTextures.h"
#include "WallpaperEngine/Editor/ModelFeatures.h"
#include "WallpaperEngine/Editor/ProjectBuilder.h"
#include "WallpaperEngine/Editor/SkeletalModel.h"

using namespace WallpaperEngine::Editor;
using nlohmann::json;
using namespace OpenSpaceFixtures;

namespace {
json fileJson (const ProjectBuilder& project, const std::string& path) {
    const auto bytes = project.file (path);

    REQUIRE (bytes.has_value ());

    return json::parse (std::string (bytes->begin (), bytes->end ()));
}

const char* const FEATURES = R"({
    "schema": "raymap.engine_features.v1",
    "materials": [
        {"obj_material": "Leafy", "required_features": ["alpha_testing", "two_sided_geometry"],
         "texture_scroll": {"enabled": true, "uv_delta_per_second_at_60_hz": [0.25, -0.5]}},
        {"base_texture": {"exported_png": "C:/export/WALL.png"}, "required_features": ["light_blending"],
         "sector_fog": {"color": [1, 0.5, 0.25, 1], "blend_near": 0.1, "blend_far": 0.9, "near": 10, "far": 200}},
        {"obj_material": "glass", "required_features": ["alpha_blending", "alpha_testing"]}
    ],
    "textures": [
        {"exported_png": "leaf.png", "sampler": {"u": "clamp", "v": "mirror"}},
        {"exported_png": "glass.png", "signals": {"decoded_alpha": {"mode": "binary"}},
         "required_features": ["sampler_clamp"]}
    ]
})";
}

TEST_CASE ("a model features file sets blending, culling, fog and scrolling by name and texture", "[editor]") {
    const ModelFeatures features = ModelFeatures::parse (FEATURES);
    json pass = { { "combos", json::object () }, { "shader", "generic4" } };
    json constants = json::object ();

    ModelFeatures::apply (features.material ("leafy", "leaf.png"), pass, constants);
    CHECK (pass["blending"] == "alphatocoverage");
    CHECK (pass["cullmode"] == "nocull");
    CHECK (pass["combos"]["UVSCROLLING"] == 1);
    CHECK (constants["uvscrollspeed"] == "0.25 -0.5");

    pass = { { "combos", json::object () } };
    constants = json::object ();
    ModelFeatures::apply (features.material ("Wall", "wall.png"), pass, constants);
    CHECK (pass["blending"] == "additive");
    CHECK (pass["combos"]["FOG"] == 0);
    CHECK (pass["combos"]["LIGHTING"] == 0);
    CHECK (pass["combos"]["MATERIALFOG"] == 1);
    CHECK (constants["materialfogcolor"] == "1 0.5 0.25 1");
    CHECK (constants["materialfogparams"] == "0.1 0.9 10 200");

    pass = {};
    constants = json::object ();
    ModelFeatures::apply (features.material ("glass", "glass.png"), pass, constants);
    CHECK (pass["blending"] == "alphatocoverage");
    CHECK (features.texture ("Glass.png").clampU);
    CHECK (features.texture ("Glass.png").clampV);
    CHECK (features.texture ("leaf.png").clampU);
    CHECK (features.texture ("leaf.png").mirrorV);
    CHECK_FALSE (features.texture ("leaf.png").clampV);

    CHECK (ModelFeatures::keyOf ("a\\B/C.PNG") == "c.png");
    CHECK (ModelFeatures::keyOf ("dir\\Leaf.PNG") == "leaf.png");
    CHECK_THROWS (ModelFeatures::parse ("[]"));
    CHECK_THROWS (ModelFeatures::parse (R"({"schema": "raymap.engine_features.v2"})"));
    CHECK_THROWS (ModelFeatures::parse (R"({"materials": []})"));
}

TEST_CASE ("an .osmodel imports with its buffer, billboard materials and the features file", "[editor]") {
    const std::vector<uint8_t> buffer = bytesOfHex (TREE_BUFFER);
    const ModelFeatures features = ModelFeatures::parse (FEATURES);
    ProjectBuilder project = ProjectBuilder::create3D ("osmodel");
    const int id = project.addOpenSpaceModel3D ("tree", TREE_OSMODEL, buffer, {}, {}, {}, &features);

    CHECK (id > 0);
    CHECK (project.hasFile ("models/tree/tree.osmodel"));
    CHECK (project.file ("models/tree/tree.bin") == buffer);
    CHECK (project.hasFile ("models/tree/tree.mdl"));

    const json config = fileJson (project, "models/tree/tree.json");

    CHECK (
	config
	== json {
	    { "hasvertexcolors", false }, { "normals", true }, { "separatematerials", true }, { "tangentspace", true } }
    );

    const json wall = fileJson (project, "materials/models/tree/wall.json")["passes"][0];
    const json leaf = fileJson (project, "materials/models/tree/leaf_billboard.json")["passes"][0];

    CHECK (wall["shader"] == "generic4");
    CHECK (wall["blending"] == "additive");
    CHECK (leaf["shader"] == "billboard4");
    CHECK (leaf["combos"]["RECEIVESHADOWS"] == 0);
    CHECK (leaf["cullmode"] == "nocull");
    CHECK (leaf["constantshadervalues"]["uvscrollspeed"] == "0.25 -0.5");

    const json object = *project.scene ().object (id);

    CHECK (object["model"] == "models/tree/tree.mdl");
    REQUIRE (object["animationlayers"].size () == 1);
    CHECK (object["animationlayers"][0]["name"] == "idle");
}

// tools/wecompare/probes/osmodel.py compare: events, source_index, odd_id, zero_id
TEST_CASE ("an .osmodel's animations keep their events and their numbers", "[editor]") {
    json document = json::parse (TREE_OSMODEL);
    json& animation = document["animations"][0];
    const auto compiled = [&document] {
	return compileOpenSpaceModel (document.dump (), bytesOfHex (TREE_BUFFER), [] (const std::string& material) {
	    return material;
	});
    };

    animation["framesPerSecond"] = 4;
    animation["events"] = json::parse (
	R"([{"name": "late", "frame": 2.5, "type": 1}, {"name": 7, "frame": 1}, {"name": "word", "frame": "3"}, "text"])"
    );
    animation["id"] = -3;
    animation["sourceAnimationIndex"] = 6;

    const auto model = compiled ();

    REQUIRE (model.clips.size () == 1);
    CHECK (model.clips[0].id == 7);
    REQUIRE (model.clips[0].events.size () == 1);
    CHECK (model.clips[0].events[0] == std::pair { 0.625f, std::string (R"({"frame":2.5,"name":"late","type":1})") });

    document["animations"].push_back (json (document["animations"][0]));
    CHECK_THROWS (compiled ());
    document["animations"].erase (1);
    document["animations"][0]["id"] = 0;
    CHECK_THROWS (compiled ());
}

TEST_CASE ("an .osmodel with a buffer outside its folder is refused", "[editor]") {
    json document = json::parse (TREE_OSMODEL);

    document["buffers"][0]["uri"] = "../tree.bin";

    ProjectBuilder project = ProjectBuilder::create3D ("osmodel");

    CHECK_THROWS (project.addOpenSpaceModel3D ("tree", document.dump (), bytesOfHex (TREE_BUFFER), {}));
}

TEST_CASE ("an FBX's embedded picture is found by its file name and named like WE's import", "[editor]") {
    // a triangle whose material's DiffuseColor texture has a Video with a one pixel PNG as content
    const std::string fbx
	= "Objects:  {\n"
	  "\tGeometry: 1, \"Geometry::\", \"Mesh\" {\n"
	  "\t\tVertices: *9 {\n\t\t\ta: 0,0,0,1,0,0,0,1,0\n\t\t}\n"
	  "\t\tPolygonVertexIndex: *3 {\n\t\t\ta: 0,1,-3\n\t\t}\n"
	  "\t\tLayerElementMaterial: 0 {\n\t\t\tMappingInformationType: \"AllSame\"\n"
	  "\t\t\tReferenceInformationType: \"IndexToDirect\"\n"
	  "\t\t\tMaterials: *1 {\n\t\t\t\ta: 0\n\t\t\t}\n\t\t}\n\t}\n"
	  "\tModel: 2, \"Model::q\", \"Mesh\" {\n\t}\n"
	  "\tMaterial: 3, \"Material::leaf\", \"\" {\n\t}\n"
	  "\tTexture: 4, \"Texture::t\", \"\" {\n\t\tRelativeFilename: \"pics\\\\leaf.png\"\n\t}\n"
	  "\tVideo: 5, \"Video::v\", \"Clip\" {\n\t\tRelativeFilename: \"C:/export/leaf.png\"\n"
	  "\t\tContent: "
	  "\"iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGP4z8DwHwAFAAH/iZk9HQAAAABJRU5ErkJggg==\"\n\t}\n"
	  "\tTexture: 6, \"Texture::n\", \"\" {\n\t\tRelativeFilename: \"nrm.png\"\n\t}\n"
	  "\tVideo: 7, \"Video::w\", \"Clip\" {\n\t\tRelativeFilename: \"nrm.png\"\n"
	  "\t\tContent: \"/9j/4A==\"\n\t}\n"
	  "}\n"
	  "Connections:  {\n\tC: \"OO\", 2, 0\n\tC: \"OO\", 1, 2\n\tC: \"OO\", 3, 2\n"
	  "\tC: \"OP\", 6, 3, \"NormalMap\"\n\tC: \"OO\", 7, 6\n"
	  "\tC: \"OP\", 4, 3, \"DiffuseColor\"\n\tC: \"OO\", 5, 4\n}\n";
    const auto scene = Assimp::importFbxScene (fbx);

    REQUIRE (scene.textures.size () == 2);
    CHECK (scene.textures[1].fileName == "nrm.png");
    CHECK (embeddedTextureName (scene.textures[1], 1, true) == std::optional<std::string> ("embedded_normal_1.jpg"));
    CHECK (std::any_of (scene.materials.begin (), scene.materials.end (), [] (const Assimp::Material& material) {
	return material.name == "leaf" && material.normalTexture == "nrm.png";
    }));
    CHECK (scene.textures[0].fileName == "C:/export/leaf.png");
    REQUIRE (scene.textures[0].data.size () > 8);
    CHECK (scene.textures[0].data[1] == 'P');
    CHECK (embeddedTextureFor (scene.textures, "pics\\leaf.png") == std::optional<size_t> (0));
    CHECK (embeddedTextureFor (scene.textures, "*0") == std::optional<size_t> (0));
    CHECK_FALSE (embeddedTextureFor (scene.textures, "Leaf.png"));
    CHECK (embeddedTextureName (scene.textures[0], 0, false) == std::optional<std::string> ("embedded_0.png"));
    CHECK (embeddedTextureName (scene.textures[0], 3, true) == std::optional<std::string> ("embedded_normal_3.png"));

    const Assimp::EmbeddedTexture jpeg { "a.bin", { 0xFF, 0xD8, 0xFF, 0xE0 } };
    const Assimp::EmbeddedTexture targa { "dir/a.TGA", { 0, 0, 2, 0 } };
    const Assimp::EmbeddedTexture webp { "a.png", { 'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P' } };

    CHECK (embeddedTextureName (jpeg, 1, false) == std::optional<std::string> ("embedded_1.jpg"));
    CHECK (embeddedTextureName (targa, 2, false) == std::optional<std::string> ("embedded_2.tga"));
    CHECK_FALSE (embeddedTextureName (webp, 0, false));
}

TEST_CASE ("an .osmodel's rotation near a gimbal lock gives the compiler's exact angles", "[editor]") {
    std::vector<uint8_t> buffer = bytesOfHex (TREE_BUFFER);
    const std::array<float, 4> rotation = { -0.584599972f, 0.234200001f, 0.719699979f, 0.292199999f };
    const std::array<float, 3> angles = { -0.0219209455f, 1.36249208f, 2.35248017f };
    std::array<uint8_t, sizeof (angles)> expected {};

    std::memcpy (buffer.data () + 280 + 12, rotation.data (), sizeof (rotation));
    std::memcpy (expected.data (), angles.data (), sizeof (angles));

    const auto model
	= compileOpenSpaceModel (TREE_OSMODEL, buffer, [] (const std::string& material) { return material; });

    CHECK_FALSE (std::ranges::search (model.mdl, expected).empty ());
}

TEST_CASE ("an .osmodel's meshes are baked set by set in each set's mesh order", "[editor]") {
    const std::vector<uint8_t> buffer = bytesOfHex (TREE_BUFFER);
    const auto labels = [&buffer] (const json& sets) {
	json document = json::parse (TREE_OSMODEL);

	document["meshSets"] = sets;
	document["animations"] = json::array ();

	std::vector<std::string> out;

	for (const auto& mesh : compileOpenSpaceModel (document.dump (), buffer, [] (const std::string& material) {
				    return material;
				}).meshes) {
	    out.push_back (mesh.label);
	}

	return out;
    };

    CHECK (
	labels (json::parse (R"([{"node": 0, "meshes": [1, 0]}])"))
	== std::vector<std::string> { "leaf_billboard", "wall" }
    );
    CHECK (
	labels (json::parse (R"([{"node": 0, "meshes": [0], "defaultChoice": 0}, {"node": 1, "meshes": [0]}])"))
	== std::vector<std::string> { "wall", "wall" }
    );
}

TEST_CASE ("an .osmodel's mesh set without a default choice is the same as one with a negative choice", "[editor]") {
    const std::vector<uint8_t> buffer = bytesOfHex (TREE_BUFFER);
    const auto compiled = [&buffer] (const json& choice) {
	json document = json::parse (TREE_OSMODEL);

	document["meshSets"][0].erase ("defaultChoice");

	if (!choice.is_null ()) {
	    document["meshSets"][0]["defaultChoice"] = choice;
	}

	return compileOpenSpaceModel (
		   document.dump (), buffer, [] (const std::string& material) { return material; }
	).mdl;
    };

    CHECK (compiled (-1) == compiled (nullptr));
    CHECK (compiled (0) != compiled (nullptr));
}

TEST_CASE ("an .osmodel with a parent not listed before its node or places past its buffer is refused", "[editor]") {
    const std::vector<uint8_t> buffer = bytesOfHex (TREE_BUFFER);
    const auto compiled = [&buffer] (const json& document) {
	return compileOpenSpaceModel (document.dump (), buffer, [] (const std::string& material) { return material; });
    };
    json document = json::parse (TREE_OSMODEL);

    for (const int parent : { 1000000, 1, -2 }) {
	document["nodes"][1]["parent"] = parent;
	CHECK_THROWS_AS (compiled (document), std::runtime_error);
    }

    for (const char* view : { "/animations/0/nodeTransforms/byteOffset", "/meshes/0/vertexBuffer/byteOffset",
			      "/meshes/0/indexBuffer/byteOffset" }) {
	document = json::parse (TREE_OSMODEL);
	CHECK_NOTHROW (compiled (document));
	document[json::json_pointer (view)] = UINT64_MAX - 15;
	CHECK_THROWS_AS (compiled (document), std::runtime_error);
	document[json::json_pointer (view)] = buffer.size ();
	CHECK_THROWS_AS (compiled (document), std::runtime_error);
    }

    std::string deep = TREE_OSMODEL;

    deep.replace (deep.find ("\"animations\":["), 14, "\"animations\":" + std::string (200000, '['));
    CHECK_THROWS_AS (
	compileOpenSpaceModel (deep, buffer, [] (const std::string& material) { return material; }), std::runtime_error
    );
}

TEST_CASE ("an .osmodel whose animation hangs its nodes on nothing or in a circle is refused", "[editor]") {
    const auto compiled = [] (const std::array<int16_t, 2>& parents) {
	std::vector<uint8_t> buffer = bytesOfHex (TREE_BUFFER);

	// the parents of the second frame
	std::memcpy (buffer.data () + 440 + 4, parents.data (), 4);

	return compileOpenSpaceModel (TREE_OSMODEL, buffer, [] (const std::string& material) { return material; });
    };

    CHECK_NOTHROW (compiled ({ -1, 0 }));
    CHECK_NOTHROW (compiled ({ 1, -1 }));

    const std::vector<std::array<int16_t, 2>> refused { { 1, 0 }, { -1, 1 }, { -1, 2 }, { -1, -2 }, { 300, 0 } };

    for (const auto& parents : refused) {
	CHECK_THROWS_AS (compiled (parents), std::runtime_error);
    }
}

// compared with resourcecompiler64 2.9.74
TEST_CASE ("an .osmodel's texture and loop of another type are those of a missing one", "[editor]") {
    const std::vector<uint8_t> buffer = bytesOfHex (TREE_BUFFER);
    const auto compiled = [&buffer] (const char* list, const char* key, const json& value) {
	json document = json::parse (TREE_OSMODEL);
	json& entry = document[list][0];

	entry[key] = value;

	if (value.is_discarded ()) {
	    entry.erase (key);
	}

	return compileOpenSpaceModel (document.dump (), buffer, [] (const std::string& material) { return material; });
    };
    const json missing (json::value_t::discarded);

    for (const json& value : { json (nullptr), json (5), json::array () }) {
	const auto model = compiled ("materials", "albedoTexture", value);

	CHECK (model.materials.front () == "texture_white");
	CHECK (model.mdl == compiled ("materials", "albedoTexture", missing).mdl);
	CHECK (compiled ("animations", "loop", value).mdl == compiled ("animations", "loop", missing).mdl);
    }
}

TEST_CASE ("an .osmodel with counts its buffer cannot hold or nodes it does not have is refused", "[editor]") {
    const std::vector<uint8_t> buffer = bytesOfHex (TREE_BUFFER);
    const auto refused = [&buffer] (const char* place, const json& value) {
	json document = json::parse (TREE_OSMODEL);

	document[json::json_pointer (place)] = value;

	CHECK_THROWS_AS (
	    compileOpenSpaceModel (document.dump (), buffer, [] (const std::string& material) { return material; }),
	    std::runtime_error
	);
    };

    refused ("/nodes", json::array ());
    refused ("/meshSets/0/node", 7);
    refused ("/meshSets/0/node", -1);
    refused ("/animations/0/frameCount", 1000000);
    refused ("/animations/0/frameCount", -1);
    refused ("/animations/0/frameCount", 0);
    refused ("/animations/0/framesPerSecond", 0);
    refused ("/animations/0/framesPerSecond", nullptr);
    refused ("/meshSets/0/defaultChoice", 1);
    refused ("/meshes/0/indexBuffer/indexCount", 4294967295u);
    refused ("/meshes/0/vertexBuffer/vertexCount", 4294967295u);
}

TEST_CASE ("an .osmodel takes its attachments and bone constraints from the options", "[editor]") {
    const std::vector<uint8_t> buffer = bytesOfHex (TREE_BUFFER);
    const std::string bone = json::parse (TREE_OSMODEL)["nodes"][0]["name"].get<std::string> ();
    const auto compiled = [&buffer] (const json& options) {
	const auto mdl
	    = compileOpenSpaceModel (
		  TREE_OSMODEL, buffer, [] (const std::string& material) { return material; }, options.dump ()
	    )
		  .mdl;

	return std::string (mdl.begin (), mdl.end ());
    };
    const auto attached = [] (const std::string& name) {
	return json {
	    { "editor",
	      { { "attachments",
		  { { { "name", "hand" }, { "bone", name }, { "transform", "1 0 0 0 0 1 0 0 0 0 1 0 5 6 7 1" } } } } } }
	};
    };
    const std::string plain = compiled (json::object ());

    CHECK (plain.find ("MDAT0001") == std::string::npos);
    // the block's name, its end, the count, the bone, the name and sixteen floats
    CHECK (compiled (attached (bone)).size () == plain.size () + 9 + 4 + 2 + 2 + 5 + 64);
    CHECK (compiled (attached ("nobody")) == plain);

    const std::string tied = compiled (
	{ { "editor",
	    { { "constraints",
		{ { { "bone", bone },
		    { "config",
		      { { "simulation", true },
			{ "preset", "bouncyrotation" },
			{ "presetresponsiveness", 50 } } } } } } } } }
    );

    CHECK (tied != plain);
    CHECK (tied.find ("\"tp\":") != std::string::npos);

    // two bones of one name: the last one is meant, for the attachments and for the constraints
    json document = json::parse (TREE_OSMODEL);

    document["nodes"][1]["name"] = bone;

    const auto twice
	= compileOpenSpaceModel (
	      document.dump (), buffer, [] (const std::string& material) { return material; },
	      json { { "editor", { { "constraints", { { { "bone", bone }, { "config", { { "s", 7 } } } } } } } } }
		  .dump ()
	)
	      .mdl;
    const std::string text (twice.begin (), twice.end ());
    const size_t second = text.find (bone + '\0', text.find (bone + '\0', text.find ("MDLS0004")) + 1);

    CHECK (text.find ("\"tp\":") > second);
}

// probes/osmodel.py root_slide, swap_* and swing_*: byte identical to resourcecompiler64 2.9.74
TEST_CASE (
    "an .osmodel gets bone weights with skinning and a parent table where a clip's parents are not its nodes'",
    "[editor]"
) {
    const std::vector<uint8_t> buffer = bytesOfHex (TREE_BUFFER);
    const auto compiled = [&buffer] (const json& document, const json& options) {
	return compileOpenSpaceModel (
		   document.dump (), buffer, [] (const std::string& material) { return material; }, options.dump ()
	)
	    .mdl;
    };
    const auto formatOf = [] (const std::vector<uint8_t>& mdl) {
	uint32_t format = 0;
	std::memcpy (&format, mdl.data () + 9, sizeof (format));
	return format;
    };
    json document = json::parse (TREE_OSMODEL);
    const auto plain = compiled (document, json::object ());
    const auto skinned = compiled (document, { { "skinning", true } });

    CHECK (formatOf (plain) == 0xfu);
    CHECK (formatOf (skinned) == 0x180000fu);
    CHECK (skinned.size () == plain.size () + 8 * 32);

    // the clip keeps "side" under "root" the whole time, the skeleton no longer does
    document["nodes"][1]["parent"] = -1;
    const auto moved = compiled (document, json::object ());
    const size_t samples = document["animations"][0]["frameCount"].get<size_t> ();

    // block header, table count, a table index for every further sample, the table and its order
    CHECK (moved.size () == plain.size () + 12 + 4 + samples * 2 + 2 * 2 * 2);
}
