#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "SkeletalFixtures.h"
#include "TestSupport.h"
#include "WallpaperEngine/Editor/AssimpScene.h"
#include "WallpaperEngine/Editor/FbxReader.h"
#include "WallpaperEngine/Editor/FbxTree.h"
#include "WallpaperEngine/Editor/ModelCompiler.h"
#include "WallpaperEngine/Editor/ProjectBuilder.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"
#include "WallpaperEngine/Editor/SkeletalIkPreview.h"
#include "WallpaperEngine/Editor/SkeletalModel.h"
#include "WallpaperEngine/Editor/UcrtMath.h"
#include "WallpaperEngine/Render/Objects/PuppetMeshFile.h"
#include "WallpaperEngine/Render/Objects/PuppetRig.h"

using namespace WallpaperEngine::Editor;

namespace {
SkeletalModel compile (const std::string& fbx, const std::string& folder, const std::string& json = "") {
    Assimp::Scene scene = Assimp::importFbxScene (fbx);

    Assimp::postProcess (scene);

    // the fixtures are what the real compiler wrote
    SkeletalOptions options = skeletalOptionsFromJson (json);

    options.fixBugs = false;

    return compileSkeletalScene (
	scene, true, [&folder] (const std::string& material) { return defaultMaterialPath (folder, material); }, options
    );
}
}

TEST_CASE ("skeletal FBX files compile to what resourcecompiler64 -mdl writes", "[editor][model][skeleton]") {
    // each fixture is an ASCII FBX (tools/wecompare/probes/skel_fbx.py) and the hash of the real compiler's file for
    // it: skinned and rigid meshes, bone offsets, a branching skeleton, textures, several clips and twenty bones (the
    // compiler's hash map rehashes, which decides the order of the bones)
    for (const auto& fixture : SkeletalFixtures::all) {
	DYNAMIC_SECTION (fixture.name) {
	    const SkeletalModel model
		= compile (fixture.fbx, std::string ("materials/models/") + fixture.name, fixture.json);

	    REQUIRE (model.mdl.size () == fixture.size);
	    REQUIRE (WallpaperEngine::Testing::fnv (model.mdl) == fixture.hash);
	}
    }
}

TEST_CASE ("a scene without animations is not a skeletal model", "[editor][model][skeleton]") {
    const std::string text = SkeletalFixtures::fbx_base;
    const auto stack = text.find ("\tAnimationStack:");
    const auto layer = text.find ("\tAnimationLayer:");

    REQUIRE (stack != std::string::npos);
    REQUIRE (layer != std::string::npos);
    REQUIRE (Assimp::importAnimatedFbxScene (text).has_value ());

    std::string stripped = text;

    stripped.erase (stack, layer - stack);
    stripped.erase (
	stripped.find ("\tAnimationLayer:"),
	stripped.find ("\tAnimationCurveNode:") - stripped.find ("\tAnimationLayer:")
    );
    REQUIRE_FALSE (Assimp::importAnimatedFbxScene (stripped).has_value ());
}

TEST_CASE (
    "the Windows runtime's sine and cosine round some results the other way than glibc", "[editor][model][skeleton]"
) {
    // values the 2.8.42 build's own sinf / cosf code returns (checked on the exe's code path through the byte identical
    // compiles of the animated fixtures); the angle of a key of an FBX curve decides every bit of the quaternion made
    // of it
    REQUIRE (Ucrt::cosf (0.0f) == 1.0f);
    REQUIRE (Ucrt::sinf (0.0f) == 0.0f);
    REQUIRE (Ucrt::sinf (1.5707964f) == 1.0f);
    REQUIRE (Ucrt::cosf (3.1415927f) == -1.0f);
    REQUIRE (Ucrt::sinf (-0.5f) == -Ucrt::sinf (0.5f));
    REQUIRE (Ucrt::cosf (-2.5f) == Ucrt::cosf (2.5f));

    // the turn that closes a matchloop clip; the double function rounded is one ulp off at the last three
    CHECK (Ucrt::acosf (1.0f) == 0.0f);
    CHECK (Ucrt::acosf (-1.0f) == 3.1415927f);
    CHECK (Ucrt::acosf (-0.5f) == 2.0943952f);
    CHECK (Ucrt::acosf (0.620661139f) == 0.901210666f);
    CHECK (Ucrt::acosf (0.843973219f) == 0.566148281f);
    CHECK (Ucrt::acosf (0.979604483f) == 0.202312768f);
}

TEST_CASE ("points and lines in a skeletal model are removed like the compiler does", "[editor][model][skeleton]") {
    std::string text = SkeletalFixtures::fbx_base;
    const auto indices = text.find ("PolygonVertexIndex:");

    REQUIRE (indices != std::string::npos);

    const auto values = text.find ("a: ", indices) + 3;
    const auto end = text.find ('\n', values);

    text.replace (values, end - values, "0,-2,1,3,-3,2,3,-5,3,5,-5");
    CHECK_NOTHROW (compile (text, "materials/models/x"));
}

TEST_CASE (
    "an animated FBX in a 3D scene gets a skeleton, skinned vertices and an animation layer",
    "[editor][model][skeleton]"
) {
    const std::string fbx = SkeletalFixtures::fbx_tree;
    auto project = ProjectBuilder::create3D ("rig");
    const int id = project.addModel3D ("rig", "", "", {}, {}, {}, fbx);
    const auto files = project.files ();
    const auto text = [&files] (const std::string& path) {
	const auto& data = files.at (path);

	return std::string (data.begin (), data.end ());
    };

    CHECK (text ("models/rig/rig.json").find ("\"skinning\" : true") != std::string::npos);
    CHECK (text ("models/rig/rig.fbx") == fbx);

    const std::string mdl = text ("models/rig/rig.mdl");

    CHECK (mdl.starts_with ("MDLV0026"));
    CHECK (mdl.find ("MDLS0004") != std::string::npos);
    CHECK (mdl.find ("MDLA0007") != std::string::npos);
    CHECK (mdl.find ("idle") != std::string::npos);
    CHECK (files.count ("materials/models/rig/mat.json") == 1);

    const nlohmann::json object = *project.scene ().object (id);
    const auto& layers = object.at ("animationlayers");

    REQUIRE (layers.size () == 1);
    CHECK (layers[0].at ("animation") == 1);
    CHECK (layers[0].at ("name") == "idle");
    CHECK (layers[0].at ("visible") == true);
}

TEST_CASE (
    "the runtime's atan2f gives the angles of the quadrants and the shortcut for tiny ratios",
    "[editor][model][skeleton]"
) {
    CHECK (Ucrt::atan2f (1.0f, 1.0f) == 0.7853982f);
    CHECK (Ucrt::atan2f (1.0f, -1.0f) == 2.3561945f);
    CHECK (Ucrt::atan2f (-1.0f, -1.0f) == -2.3561945f);
    CHECK (Ucrt::atan2f (-1.0f, 1.0f) == -0.7853982f);
    CHECK (Ucrt::atan2f (2.0f, 0.0f) == 1.5707964f);
    CHECK (Ucrt::atan2f (0.0f, -1.0f) == 3.1415927f);
    CHECK (Ucrt::atan2f (6.2e-5f, 1.0f) == 6.2e-5f);
    CHECK (Ucrt::atan2f (0.25f, 1.0f) == std::atan2 (0.25f, 1.0f));
}

TEST_CASE ("numbers in an ASCII FBX file are read the way Assimp's fast_atof reads them", "[editor][model][skeleton]") {
    const auto tree
	= Fbx::parseTree ("; FBX 7.4.0 project file\nTest: 7.66907, 9.6042304, 1.969371, -0.5, 100, 2.5e-3\n");

    REQUIRE (tree.size () == 1);

    const auto& values = tree[0].properties;

    REQUIRE (values.size () == 6);
    CHECK (static_cast<float> (values[0].number) == 7.6690702f);
    CHECK (static_cast<float> (values[1].number) == 9.604231f);
    CHECK (static_cast<float> (values[2].number) == 1.9693711f);
    CHECK (values[3].number == -0.5);
    CHECK (values[4].number == 100.0);
    CHECK (static_cast<float> (values[5].number) == 2.5f * std::pow (10.0f, -3.0f));

    // too small for a double, too large for one
    const auto edge = Fbx::parseTree ("; FBX 7.4.0 project file\nTest: 1e-320, 7, 1e999\n");

    REQUIRE (edge.at (0).properties.size () == 3);
    CHECK (edge[0].properties[0].number == 0.0);
    CHECK (edge[0].properties[1].integer == 7);
    CHECK_THROWS (Fbx::parseTree ("; FBX 7.4.0 project file\nTest: -\n"));
}

TEST_CASE (
    "a bone whose vertices are all joined into those of another one weighs nothing", "[editor][model][skeleton]"
) {
    const auto list = [] (const std::string& of, int count) {
	std::string text;

	for (int i = 0; i < count; i++) {
	    text += (i > 0 ? "," : "") + of;
	}

	return text;
    };
    const int copies = 200;
    std::string corners, own, ones;

    for (int i = 0; i < copies; i++) {
	const int first = i * 3;

	corners += (i > 0 ? "," : "") + std::to_string (first) + "," + std::to_string (first + 1) + ","
	    + std::to_string (~(first + 2));

	for (int k = first; i > 0 && k < first + 3; k++) {
	    own += (own.empty () ? "" : ",") + std::to_string (k);
	    ones += ones.empty () ? "1" : ",1";
	}
    }

    // the same triangle over and over, the first one on a, the others on b
    const std::string fbx
	= "; FBX 7.4.0 project file\nObjects: {\nGeometry: 10, \"Geometry::g\", \"Mesh\" {\nVertices: *"
	+ std::to_string (copies * 9) + " { a: " + list ("0,0,0,1,0,0,0,1,0", copies) + " }\nPolygonVertexIndex: *"
	+ std::to_string (copies * 3) + " { a: " + corners + " }\n}\n" + R"(
Model: 100, "Model::a", "LimbNode" { }
Model: 101, "Model::b", "LimbNode" { }
Model: 102, "Model::m", "Mesh" { }
Deformer: 20, "Deformer::s", "Skin" { }
Deformer: 21, "SubDeformer::a", "Cluster" { Indexes: *3 { a: 0,1,2 } Weights: *3 { a: 1,1,1 } }
Deformer: 22, "SubDeformer::b", "Cluster" { Indexes: *1 { a: )"
	+ own + " } Weights: *1 { a: " + ones + R"( } }
AnimationStack: 1, "AnimStack::s", "" { }
AnimationLayer: 2, "AnimLayer::l", "" { }
AnimationCurveNode: 3, "AnimCurveNode::T", "" { }
AnimationCurve: 4, "AnimCurve::", "" { KeyTime: *2 { a: 0,46186158000 } KeyValueFloat: *2 { a: 0,1 } }
}
Connections: {
C: "OO", 100, 0
C: "OO", 101, 100
C: "OO", 102, 0
C: "OO", 10, 102
C: "OO", 20, 10
C: "OO", 21, 20
C: "OO", 22, 20
C: "OO", 100, 21
C: "OO", 101, 22
C: "OO", 2, 1
C: "OO", 3, 2
C: "OP", 3, 101, "Lcl Translation"
C: "OP", 4, 3, "d|X"
}
)";
    const SkeletalModel model
	= compileSkeletalFbx (fbx, SkeletalOptions {}, true, [] (const std::string& material) { return material; });

    REQUIRE (model.meshes.size () == 1);
    REQUIRE (model.meshes[0].boneWeights.size () == 3 * 4);

    for (size_t vertex = 0; vertex < 3; vertex++) {
	CHECK (model.boneNames.at (model.meshes[0].boneIndices[vertex * 4]) == "a");
	CHECK (model.meshes[0].boneWeights[vertex * 4] == 1.0f);
	CHECK (model.meshes[0].boneWeights[vertex * 4 + 1] == 0.0f);
    }
}

TEST_CASE ("an animated FBX keeps its vertex colours, with blend shapes too", "[editor][model][skeleton]") {
    const std::string element = "\t\tLayerElementMaterial: 0 {";
    const std::string list = "PolygonVertexIndex: *";
    std::string fbx = SkeletalFixtures::fbx_morph_two;
    std::string index = "0";

    for (int left = std::stoi (fbx.substr (fbx.find (list) + list.size ())); left > 1; left--) {
	index += ",0";
    }

    fbx.replace (
	fbx.find (element), element.size (),
	"\t\tLayerElementColor: 0 {\n\t\t\tMappingInformationType: \"ByPolygonVertex\"\n"
	"\t\t\tReferenceInformationType: \"IndexToDirect\"\n\t\t\tColors: *4 {\n\t\t\t\ta: 1,0.5,0,0.25\n\t\t\t}\n"
	"\t\t\tColorIndex: *4 {\n\t\t\t\ta: "
	    + index + "\n\t\t\t}\n\t\t}\n" + element
    );

    const std::vector<uint8_t> packed { 255, 127, 0, 63 };
    const auto painted = [&packed] (const std::vector<uint8_t>& mdl) {
	return std::search (mdl.begin (), mdl.end (), packed.begin (), packed.end ()) != mdl.end ();
    };

    for (const bool chosen : { true, false }) {
	auto project = ProjectBuilder::create3D ("face");

	project.addModel3D ("face", "", "", {}, {}, {}, fbx, nullptr, chosen);

	const auto files = project.files ();
	const auto& config = files.at ("models/face/face.json");
	const auto settings = nlohmann::json::parse (config.begin (), config.end ());

	CHECK (settings.at ("hasvertexcolors") == true);
	CHECK (settings.contains ("vertexcolors") == chosen);
	CHECK (painted (files.at ("models/face/face.mdl")) == chosen);
    }

    // the real compiler writes the split mesh white
    const auto real = compile (fbx, "materials/models/face", R"({"vertexcolors": true})");

    CHECK (real.hasVertexAlpha);
    CHECK_FALSE (painted (real.mdl));
}

TEST_CASE ("an animation too long for a model file is refused before it is baked", "[editor][model][skeleton]") {
    Assimp::Scene scene = Assimp::importFbxScene (SkeletalFixtures::fbx_morph_two);
    const auto name = [] (const std::string& material) { return material; };

    Assimp::postProcess (scene);
    REQUIRE_FALSE (scene.animations.empty ());
    CHECK_NOTHROW (compileSkeletalScene (scene, true, name));

    for (const double frames : { 1e9, 1e18 }) {
	scene.animations.front ().duration = frames;
	CHECK_THROWS_AS (compileSkeletalScene (scene, true, name), std::runtime_error);
    }
}

// compared with resourcecompiler64 2.9.74 byte for byte
TEST_CASE ("a mirrored mesh of an animated FBX has its tangents on the other side", "[editor][model][skeleton]") {
    const auto sideOf = [] (const std::string& scale) {
	const std::string fbx = R"(; FBX 7.4.0 project file
Objects: {
Geometry: 10, "Geometry::g", "Mesh" {
Vertices: *9 { a: 0,0,0,1,0,0,0,1,0 }
PolygonVertexIndex: *3 { a: 0,1,-3 }
LayerElementNormal: 0 {
MappingInformationType: "ByPolygonVertex"
ReferenceInformationType: "Direct"
Normals: *9 { a: 0,0,1,0,0,1,0,0,1 }
}
LayerElementUV: 0 {
MappingInformationType: "ByPolygonVertex"
ReferenceInformationType: "Direct"
UV: *6 { a: 0,0,1,0,0,1 }
}
}
Model: 100, "Model::a", "LimbNode" { }
Model: 101, "Model::m", "Mesh" { Properties70: { P: "Lcl Scaling", "Lcl Scaling", "", "A", )"
	    + scale + R"( } }
AnimationStack: 1, "AnimStack::s", "" { }
AnimationLayer: 2, "AnimLayer::l", "" { }
AnimationCurveNode: 3, "AnimCurveNode::T", "" { }
AnimationCurve: 4, "AnimCurve::", "" { KeyTime: *2 { a: 0,46186158000 } KeyValueFloat: *2 { a: 0,1 } }
}
Connections: {
C: "OO", 100, 0
C: "OO", 101, 0
C: "OO", 10, 101
C: "OO", 2, 1
C: "OO", 3, 2
C: "OP", 3, 100, "Lcl Translation"
C: "OP", 4, 3, "d|X"
}
)";
	const SkeletalModel model
	    = compileSkeletalFbx (fbx, SkeletalOptions {}, true, [] (const std::string& material) { return material; });

	return model.meshes.at (0).tangents.at (3);
    };

    CHECK (sideOf ("1,1,1") == -1.0f);
    CHECK (sideOf ("-1,1,1") == 1.0f);
    CHECK (sideOf ("-1,-1,1") == -1.0f);
}

TEST_CASE ("an animated FBX with blend shapes gets its morph targets and weight tracks", "[editor][model][skeleton]") {
    const std::string fbx = SkeletalFixtures::fbx_morph_two;
    auto project = ProjectBuilder::create3D ("face");
    project.addModel3D ("face", "", "", {}, {}, {}, fbx);
    const auto files = project.files ();
    const auto& data = files.at ("models/face/face.mdl");
    const std::string mdl (data.begin (), data.end ());

    CHECK (mdl.find ("MDMP0001") != std::string::npos);
    CHECK (mdl.find ("smile.smile") != std::string::npos);
    CHECK (mdl.find ("frown.frown") != std::string::npos);
    // the mesh header of the morph mesh carries 0x400
    const size_t meshAt = mdl.find ("materials/models/face/");

    REQUIRE (meshAt != std::string::npos);
    CHECK (static_cast<uint8_t> (mdl[mdl.find ('\0', meshAt) + 2]) == 0x04);
}

TEST_CASE ("the json of a model gives clip ids and cut clips", "[editor][model][skeleton]") {
    const SkeletalOptions options = skeletalOptionsFromJson (
	R"({"normals": true, "editor": {"animationmapping": {"a": 7, "b": 7.0, "c": 7.5, "d": "7", "e": -1, "f": 4294967295},
	"clips": [{"id": 5, "name": "cut", "animation": "a", "start": -3, "end": 6.9, "matchloop": true, "rootmotion": "hips",
	"motionflags": 4294967295, "frameoffset": 40}, {"id": 6, "name": "no animation"}], "additionalfiles": ["models/x/y.fbx", 3]}})"
    );

    CHECK (options.animationIds.size () == 3);
    CHECK (options.animationIds.at ("a") == 7);
    CHECK (options.animationIds.at ("b") == 7);
    CHECK (options.animationIds.at ("f") == 4294967295u);
    REQUIRE (options.clips.size () == 1);
    CHECK (options.clips[0].start == 0);
    CHECK (options.clips[0].end == 6);
    CHECK (options.clips[0].matchLoop);
    CHECK (options.clips[0].rootMotion == "hips");
    CHECK (options.clips[0].motionFlags == 0);
    CHECK (options.clips[0].frameOffset == 40);
    CHECK (options.additionalFiles == std::vector<std::string> { "models/x/y.fbx" });
    CHECK (skeletalOptionsFromJson (R"({"editor": {"clips": [{"id": 1}]}})").clips.empty ());

    const auto below = skeletalOptionsFromJson (
	R"({"editor": {"clips": [{"id": 5, "name": "a", "animation": "a", "start": 1, "end": 6, "frameoffset": -3}]}})"
    );

    REQUIRE (below.clips.size () == 1);
    CHECK (below.clips[0].frameOffset == 0);
    CHECK (skeletalOptionsFromJson ("not json").animationIds.empty ());
}

TEST_CASE ("additional files add their animations after the model's own", "[editor][model][skeleton]") {
    namespace fs = std::filesystem;

    const fs::path root = fs::temp_directory_path () / ("lwe_additional_files_test-" + std::to_string (getpid ()));

    fs::remove_all (root);
    fs::create_directories (root / "models" / "x");

    const auto write = [&root] (const char* name, const char* text) {
	std::ofstream (root / "models" / "x" / name, std::ios::binary) << text;
    };

    write ("x.fbx", SkeletalFixtures::fbx_base);
    write ("extra.fbx", SkeletalFixtures::fbx_clip_mix);

    SkeletalOptions options = skeletalOptionsFromJson (
	R"({"editor": {"additionalfiles": ["models/x/extra.fbx", "models/x/none.fbx", "extra.fbx"]}})"
    );

    loadAdditionalAnimations (options, (root / "models" / "x" / "x.fbx").string ());

    Assimp::Scene main = Assimp::importFbxScene (SkeletalFixtures::fbx_base);
    Assimp::Scene extra = Assimp::importFbxScene (SkeletalFixtures::fbx_clip_mix);

    Assimp::postProcess (main);
    Assimp::postProcess (extra);
    CHECK (options.extraAnimations.size () == extra.animations.size ());
    CHECK (!extra.animations.empty ());

    const std::vector<uint8_t> plain = compile (SkeletalFixtures::fbx_base, "materials/models/x").mdl;
    const SkeletalModel withExtra = compileSkeletalScene (
	main, true, [] (const std::string&) { return std::string ("materials/models/x/DefaultMaterial.json"); }, options
    );

    CHECK (withExtra.mdl.size () > plain.size ());
    fs::remove_all (root);
}

TEST_CASE ("the json attachments, events and constraints of a model", "[editor][model][skeleton]") {
    const SkeletalOptions options = skeletalOptionsFromJson (
	R"({"editor": {"attachments": [{"name": "hand", "bone": "b2", "transform": "1 0"}, {"name": "x", "bone": 3, "transform": "1"}],
	"events": [{"name": "step", "frame": 6.9, "clip": 2}, {"name": "go", "frame": 1, "animation": "idle"}, {"name": 5, "frame": 1, "clip": 1}, {"name": "no", "frame": 1}],
	"constraints": [{"bone": "b1", "config": {"a": "0 1 0"}}, {"bone": "b2", "config": 5}]}})"
    );

    REQUIRE (options.attachments.size () == 1);
    CHECK (options.attachments[0].bone == "b2");
    REQUIRE (options.events.size () == 2);
    CHECK (options.events[0].frame == 6);
    CHECK (options.events[0].hasClip);
    CHECK (options.events[0].clip == 2);
    CHECK (!options.events[1].hasClip);
    CHECK (options.events[1].animation == "idle");
    REQUIRE (options.constraints.size () == 1);
    CHECK (options.constraints[0].second == R"({"a":"0 1 0"})");
}

TEST_CASE ("a bone's constraint text gets the physics defaults and a tail position", "[editor][model][skeleton]") {
    ModelBoneReach child;

    child.children = 1;
    child.longest = 2.0f;
    child.childOffset = { 0.0f, 2.0f, 0.0f };

    CHECK (
	modelBoneConstraints (R"({"a": "0 1 0", "s": 50})", {})
	== R"({"a":"0 1 0","lamax":null,"lamin":null,"rax":null,"ray":null,"raz":null,"s":50,"tm":10.0,"tp":"0.000003 49.999996 0"})"
    );
    CHECK (
	modelBoneConstraints (R"({"a": "1 0 0"})", child)
	== R"({"a":"1 0 0","lamax":null,"lamin":null,"rax":null,"ray":null,"raz":null,"s":null,"tm":10.0,"tp":"0 2 0"})"
    );
    CHECK (modelBoneConstraints ("[1]", {}).empty ());
}

TEST_CASE (
    "WE 2.9 takes a model bone's tail from its skin, then its children, box and offset", "[editor][model][skeleton]"
) {
    ModelBoneReach skin;

    skin.skinTip = { -0.5f / 3.0f, 5.0f / 3.0f, 0.0f };
    skin.children = 1;
    skin.longest = 1.0f;
    skin.childOffset = { 0.0f, 1.0f, 0.0f };

    // the skin wins over the child; its length is the scale without `s`
    CHECK (modelBoneConstraints (R"({"a": "x"})", skin).find (R"("tp":"-0.166667 1.666667 0")") != std::string::npos);

    ModelBoneReach leaf;

    leaf.hasParent = true;
    leaf.parentOffset = 3.0f;
    CHECK (modelBoneConstraints ("{}", leaf).find (R"("tp":"3 0 0")") != std::string::npos);

    leaf.boxReach = 0.5f;
    CHECK (modelBoneConstraints ("{}", leaf).find (R"("tp":"0.5 0 0")") != std::string::npos);

    // several children: their distance but the x axis; nothing at all: 1
    ModelBoneReach several;

    several.children = 2;
    several.longest = 4.0f;
    CHECK (modelBoneConstraints ("{}", several).find (R"("tp":"4 0 0")") != std::string::npos);
    CHECK (modelBoneConstraints ("{}", {}).find (R"("tp":"1 0 0")") != std::string::npos);
}

namespace {
SkeletalModel compileWith (const char* fbx, const std::string& json, bool fixBugs) {
    Assimp::Scene scene = Assimp::importFbxScene (fbx);

    Assimp::postProcess (scene);

    SkeletalOptions options = skeletalOptionsFromJson (json);

    options.fixBugs = fixBugs;

    return compileSkeletalScene (scene, true, [] (const std::string&) { return std::string (); }, options);
}

float poseSpread (const SkeletalModel::ClipInfo& clip) {
    float spread = 0.0f;

    for (size_t bone = 0; bone < clip.poses.front ().size (); bone++) {
	for (size_t k = 0; k < 16; k++) {
	    spread = std::max (spread, std::fabs (clip.poses.front ()[bone][k] - clip.poses.back ()[bone][k]));
	}
    }

    return spread;
}
}

TEST_CASE ("a match loop clip closes its rotation with either setting, as WE 2.9 does", "[editor][model][skeleton]") {
    const std::string json = SkeletalFixtures::json_clip_loop;
    const auto original = compileWith (SkeletalFixtures::fbx_clip_loop, json, false);
    const auto fixed = compileWith (SkeletalFixtures::fbx_clip_loop, json, true);

    const auto closed = [] (const SkeletalModel& model) {
	for (const auto& clip : model.clips) {
	    if (clip.cut && clip.name == "cut") {
		return poseSpread (clip);
	    }
	}

	return -1.0f;
    };

    CHECK (closed (original) < 1e-3f);
    CHECK (closed (fixed) == closed (original));
}

TEST_CASE ("fixBugs: a clip cut from a cut clip; events by animation name either way", "[editor][model][skeleton]") {
    const std::string cutJson
	= R"({"editor": {"clips": [{"id": 5, "name": "cut", "animation": "idle", "start": 4, "end": 12},
	{"id": 6, "name": "again", "animation": "cut", "start": 1, "end": 3}]}})";
    const auto original = compileWith (SkeletalFixtures::fbx_clip_cut, cutJson, false);
    const auto fixed = compileWith (SkeletalFixtures::fbx_clip_cut, cutJson, true);

    // the original takes only animations as sources (and writes garbage for a clip as a source)
    CHECK (fixed.clips.size () == original.clips.size () + 1);
    REQUIRE (fixed.clips.back ().name == "again");
    CHECK (fixed.clips.back ().cut);
    CHECK (fixed.clips.back ().length == 2);

    // a cut from the first frame on has an end as well
    const std::string wholeJson
	= R"({"editor": {"clips": [{"id": 5, "name": "cut", "animation": "idle", "start": 0, "end": 6},
	{"id": 6, "name": "again", "animation": "cut", "start": 2, "end": 20}]}})";

    CHECK (compileWith (SkeletalFixtures::fbx_clip_cut, wholeJson, true).clips.back ().length == 4);

    const std::string eventJson = R"({"editor": {"events": [{"name": "i", "frame": 24, "animation": "idle"}]}})";
    // WE 2.9 fixed the event lookup (2.8 tested "not equal"), so both settings send it to "idle"
    for (const bool fix : { false, true }) {
	for (const auto& clip : compileWith (SkeletalFixtures::fbx_ev_names, eventJson, fix).clips) {
	    CHECK (clip.events.size () == (clip.name == "idle" ? 1u : 0u));
	}
    }
}

TEST_CASE ("the fixes are always on for a sidecar json", "[editor][model][skeleton]") {
    CHECK (SkeletalOptions {}.fixBugs);
    CHECK (skeletalOptionsFromJson ("{}").fixBugs);
    CHECK (skeletalOptionsFromJson (R"({"editor": {"fixbugs": false}})").fixBugs);
}

namespace {
WallpaperEngine::Render::Objects::PuppetRig loadRig (const SkeletalModel& model) {
    using namespace WallpaperEngine::Render::Objects;

    const std::vector<char> bytes (model.mdl.begin (), model.mdl.end ());
    const auto mesh = readPuppetMeshFile (bytes);
    PuppetRig rig;

    REQUIRE (mesh.has_value ());
    rig.load (bytes, mesh->sections, mesh->meshCount, "ik");

    return rig;
}

SkeletalModel compileFixed (const std::string& fbx, const std::string& json) {
    Assimp::Scene scene = Assimp::importFbxScene (fbx);

    Assimp::postProcess (scene);

    return compileSkeletalScene (
	scene, true, [] (const std::string& material) { return defaultMaterialPath ("materials/models/ik", material); },
	skeletalOptionsFromJson (json)
    );
}
}

TEST_CASE ("IK presets on a 3D model write chains, controllers and their clip tracks", "[editor][model][skeleton]") {
    // the offsets fixture's bones stand apart in the bind pose: b0 at 0, b1 one up, b2 two up
    const std::string arm
	= R"({"editor": {"constraints": [{"bone": "b2", "config": {"ik": true, "ikd": 2, "ikg": true, "ikse": true, "ikm": ""}}]}})";
    const SkeletalModel plain = compileFixed (SkeletalFixtures::fbx_offsets, "");
    const SkeletalModel fixed = compileFixed (SkeletalFixtures::fbx_offsets, arm);
    const auto rig = loadRig (fixed);

    REQUIRE (rig.ik.chains.size () == 1);
    REQUIRE (rig.extras.size () == 2);
    CHECK (rig.extras[0].type == 1);
    CHECK (rig.extras[1].type == 0);
    REQUIRE (rig.clips.size () == plain.clips.size ());

    for (const auto& clip : rig.clips) {
	REQUIRE (clip.extraTracks.size () == 2);
	// a looping clip (flags 4) has frameCount samples
	CHECK (clip.extraTracks[1].size () == ((clip.flags & 4) != 0 ? clip.frameCount : clip.frameCount + 1));
	CHECK (clip.extraAnimated[1]);
    }

    CHECK (std::abs (rig.extras[1].restLocal[3][1] - 2.0f) < 1e-3f);
    REQUIRE (rig.ik.chains[0].links.size () == 1);
    CHECK (std::abs (rig.ik.chains[0].links[0].entries[0].length - 2.0f) < 1e-3f);
    CHECK (rig.ik.chains[0].links[0].entries[0].bones.size () == 3);

    const SkeletalModel original = compileWith (
	SkeletalFixtures::fbx_offsets,
	R"({"editor": {"constraints": [{"bone": "b2", "config": {"ik": true, "ikd": 2}}]}})", false
    );

    CHECK (loadRig (original).extras.empty ());
    CHECK (loadRig (plain).ik.chains.empty ());
}

TEST_CASE ("a 3D IK target kept at rest is not animated by the clips", "[editor][model][skeleton]") {
    const SkeletalModel model = compileFixed (
	SkeletalFixtures::fbx_offsets,
	R"({"editor": {"constraints": [{"bone": "b2", "config": {"ik": true, "ikd": 1, "ikg": false, "lweiktarget": "rest"}}]}})"
    );
    const auto rig = loadRig (model);

    REQUIRE (rig.extras.size () == 1);
    REQUIRE (!rig.clips.empty ());
    CHECK (!rig.clips[0].extraAnimated[0]);
    CHECK (
	model.mdl.end ()
	== std::search (model.mdl.begin (), model.mdl.end (), std::begin ("lweiktarget"), std::end ("lweiktarget") - 1)
    );
}

TEST_CASE ("a 3D IK chain whose joints share a spot in the bind pose is left out", "[editor][model][skeleton]") {
    // every bone of the tree fixture sits at the origin in its bind pose
    const SkeletalModel model = compileFixed (
	SkeletalFixtures::fbx_tree,
	R"({"editor": {"constraints": [{"bone": "legR", "config": {"ik": true, "ikd": 1}}]}})"
    );
    const auto rig = loadRig (model);

    CHECK (rig.ik.chains.empty ());
    CHECK (rig.extras.empty ());
}

TEST_CASE ("a 3D rope chain hangs still when the clock steps a frame at a time", "[editor][model][skeleton]") {
    for (const char* stretch : { "false", "true" }) {
	const SkeletalModel model = compileFixed (
	    SkeletalFixtures::fbx_offsets,
	    std::string (
		R"({"editor": {"constraints": [{"bone": "b2", "config": {"ik": true, "ikm": "rope", "ikd": 2, "ge": true, )"
		R"("ikg": false, "ikr": false, "ikfe": false, "m": 600, "tf": 5, "lweiktarget": "rest", "ikse": )"
	    ) + stretch
		+ "}}]}}"
	);
	auto rig = loadRig (model);
	float settled = 0.0f;

	REQUIRE (rig.ik.chains.size () == 1);
	float previous = 0.0f;

	for (int frame = 0; frame <= 600; frame++) {
	    const float time = static_cast<float> (frame) / 30.0f;

	    rig.updatePose (glm::mat4 (1.0f), time, time - previous);
	    previous = time;

	    if (frame == 300) {
		settled = rig.boneModel[2][3][1];
	    }
	}

	// WE shows a rope joint where the Verlet step put it, one step of gravity (600 / 900) below the constrained
	// place
	CHECK (std::abs (settled - (1.0f - 600.0f / 900.0f)) < 1e-3f);
	CHECK (std::abs (rig.boneModel[2][3][1] - settled) < 1e-4f);
    }
}

TEST_CASE ("the Model Editor's Solve IK poses every clip frame like a scene does", "[editor][model][skeleton]") {
    const SkeletalModel plain = compileFixed (SkeletalFixtures::fbx_offsets, "");
    const SkeletalModel rope = compileFixed (
	SkeletalFixtures::fbx_offsets,
	R"({"editor": {"constraints": [{"bone": "b2", "config": {"ik": true, "ikm": "rope", "ikd": 2, "ge": true, )"
	R"("ikg": false, "ikr": false, "ikfe": false, "m": 600, "tf": 5, "lweiktarget": "rest", "ikse": false}}]}})"
    );

    CHECK (WallpaperEngine::Editor::ikPoses (plain).empty ());

    const auto poses = WallpaperEngine::Editor::ikPoses (rope);

    REQUIRE (!rope.clips.empty ());
    REQUIRE (poses.size () == rope.clips.size ());

    for (const auto& clip : rope.clips) {
	const auto found = poses.find (clip.id);

	REQUIRE (found != poses.end ());
	REQUIRE (found->second.size () == static_cast<size_t> (clip.length) + 1);
	CHECK (found->second.front ().size () == loadRig (rope).boneModel.size ());

	// the rope (b1 to b2, one unit in the bind pose) never stretches, and the solver moves the joint
	float longest = 0.0f;

	for (const auto& pose : found->second) {
	    const float dx = pose[2][12] - pose[1][12];
	    const float dy = pose[2][13] - pose[1][13];
	    const float dz = pose[2][14] - pose[1][14];

	    longest = std::max (longest, std::sqrt (dx * dx + dy * dy + dz * dz));
	}

	CHECK (longest < 1.0f + 1e-3f);
	CHECK (std::abs (found->second.back ()[2][13] - found->second.front ()[2][13]) > 0.01f);
    }
}

// LWE_TEST_FBX=<file> tests "[.realrig]": IK on the hands and feet of a real character (Mixamo's bone names)
TEST_CASE ("Solve IK on a real character", "[.realrig]") {
    const char* path = std::getenv ("LWE_TEST_FBX");

    if (path == nullptr) {
	SKIP ("LWE_TEST_FBX names no file");
    }

    std::ifstream file (path, std::ios::binary);
    const std::string fbx { std::istreambuf_iterator<char> (file), {} };
    const auto seconds = [] (auto&& run) {
	const auto start = std::chrono::steady_clock::now ();

	run ();

	return std::chrono::duration<double> (std::chrono::steady_clock::now () - start).count ();
    };
    const SkeletalModel plain = compileFixed (fbx, "");
    std::string constraints;
    std::vector<size_t> ends;

    for (size_t bone = 0; bone < plain.boneNames.size (); bone++) {
	const std::string& name = plain.boneNames[bone];

	if (name.ends_with ("Hand") || name.ends_with ("Foot")) {
	    ends.push_back (bone);
	    constraints += (constraints.empty () ? "" : ",") + std::string (R"({"bone": ")") + name
		+ R"(", "config": {"preset": "ik2limbs", "ik": true, "ikd": 2, "ikm": "", "ikg": false, "ikr": false,)"
		+ R"( "ikrd": 0, "ikse": false, "ikfe": false, "lweiktarget": "rest"}})";
	}
    }

    REQUIRE (ends.size () == 4);

    SkeletalModel solved;
    WallpaperEngine::Editor::IkPoses poses;
    const double compiling
	= seconds ([&] { solved = compileFixed (fbx, R"({"editor": {"constraints": [)" + constraints + "]}}"); });
    const double solving = seconds ([&] { poses = WallpaperEngine::Editor::ikPoses (solved); });
    const auto rig = loadRig (solved);
    size_t frames = 0;
    float stretched = 0.0f;
    float missed = 0.0f;

    REQUIRE (rig.hasIK);
    REQUIRE (poses.size () == solved.clips.size ());

    const auto at = [] (const std::array<float, 16>& bone) { return glm::vec3 (bone[12], bone[13], bone[14]); };
    size_t reached = 0;

    for (const auto& [id, clip] : poses) {
	for (const auto& pose : clip) {
	    frames++;

	    for (const auto& bone : pose) {
		REQUIRE (std::ranges::all_of (bone, [] (float value) { return std::isfinite (value); }));
	    }

	    for (const size_t end : ends) {
		const glm::vec3 target = at (solved.bindPose[end]);
		size_t joint = end;
		float reach = 0.0f;

		for (int up = 0; up < 2; up++) {
		    const auto parent = static_cast<size_t> (rig.bones[joint].parent);
		    const float rest = glm::distance (at (solved.bindPose[joint]), at (solved.bindPose[parent]));

		    stretched = std::max (
			stretched, std::abs (glm::distance (at (pose[joint]), at (pose[parent])) / rest - 1.0f)
		    );
		    reach += rest;
		    joint = parent;
		}

		// a target out of reach is missed by what the stretched limb lacks
		const float lacking = std::max (0.0f, glm::distance (at (pose[joint]), target) - reach);

		reached += lacking == 0.0f ? 1 : 0;
		missed = std::max (missed, std::abs (glm::distance (at (pose[end]), target) - lacking));
	    }
	}
    }

    WARN (
	plain.boneNames.size () << " bones, " << solved.clips.size () << " clips, " << frames << " frames; compiling "
				<< compiling << " s, solving " << solving << " s; largest stretch " << stretched
				<< ", target in reach " << reached << " of " << frames * ends.size () << ", missed by "
				<< missed << " more than it had to"
    );
    // WE stops at a tenth of a squared unit or after its passes, which end early on an almost straight limb
    CHECK (missed < 5.0f);
    CHECK (stretched < 0.01f);
}

TEST_CASE ("a curve, a bone or a shape the FBX importer cannot read is left out alone", "[editor][model][skeleton]") {
    const auto file = [] (const std::string& keys) {
	return R"(; FBX 7.4.0 project file
Objects: {
Geometry: 10, "Geometry::g", "Mesh" {
Vertices: *9 { a: 0,0,0,1,0,0,0,1,0 }
PolygonVertexIndex: *3 { a: 0,1,-3 }
}
Geometry: 11, "Geometry::lost", "Shape" { Indexes: *1 { a: 1 } Vertices: *3 { a: 5,0,0 } }
Geometry: 12, "Geometry::up", "Shape" {
Indexes: *2 { a: 2,9 } Vertices: *6 { a: 0,5,0,1,1,1 } Normals: *6 { a: 0,0,0,0,0,0 }
}
Model: 100, "Model::a", "LimbNode" { }
Model: 101, "Model::m", "Mesh" { }
Deformer: 19, "Deformer::first", "Skin" { }
Deformer: 20, "Deformer::s", "Skin" { }
Deformer: 21, "SubDeformer::gone", "Cluster" { Indexes: *1 { a: 0 } Weights: *1 { a: 1 } }
Deformer: 22, "SubDeformer::a", "Cluster" { Indexes: *4 { a: 0,1,2,9 } Weights: *4 { a: 1,1,1,1 } }
Deformer: 23, "SubDeformer::m", "Cluster" { Indexes: *1 { a: 0 } Weights: *1 { a: 1 } }
Deformer: 30, "Deformer::b", "BlendShape" { }
Deformer: 31, "SubDeformer::c", "BlendShapeChannel" { DeformPercent: 50 }
AnimationStack: 1, "AnimStack::s", "" { }
AnimationLayer: 2, "AnimLayer::l", "" { }
AnimationCurveNode: 3, "AnimCurveNode::T", "" { }
AnimationCurve: 4, "AnimCurve::", "" { KeyTime: *2 { a: 0,46186158000 } KeyValueFloat: *2 { a: 0,1 } }
AnimationCurve: 5, "AnimCurve::", "" { )"
	    + keys + R"( }
}
Connections: {
C: "OO", 100, 0
C: "OO", 101, 0
C: "OO", 10, 101
C: "OO", 19, 10
C: "OO", 20, 10
C: "OO", 30, 10
C: "OO", 21, 20
C: "OO", 22, 20
C: "OO", 100, 22
C: "OO", 23, 19
C: "OO", 101, 23
C: "OO", 31, 30
C: "OO", 11, 31
C: "OO", 12, 31
C: "OO", 2, 1
C: "OO", 3, 2
C: "OP", 3, 100, "Lcl Translation"
C: "OP", 4, 3, "d|X"
C: "OP", 5, 3, "d|Y"
}
)";
    };

    for (const char* keys :
	 { "KeyVer: 4008", "KeyTime: *0 { } KeyValueFloat: *0 { }", "KeyTime: *2 { a: 0,1 } KeyValueFloat: *1 { a: 7 }",
	   "KeyTime: *2 { a: 5,5 } KeyValueFloat: *2 { a: 7,8 }" }) {
	CAPTURE (keys);

	const auto scene = Assimp::importAnimatedFbxScene (file (keys));

	REQUIRE (scene.has_value ());
	REQUIRE (scene->animations.size () == 1);
	REQUIRE (scene->animations[0].channels.size () == 1);
	REQUIRE (scene->animations[0].channels[0].positions.size () == 2);
	CHECK (scene->animations[0].channels[0].positions[1].value == Assimp::Vec3 { 1.0f, 0.0f, 0.0f });

	REQUIRE (scene->meshes.size () == 1);
	REQUIRE (scene->meshes[0].bones.size () == 1);
	CHECK (scene->meshes[0].bones[0].name == "a");
	CHECK (scene->meshes[0].bones[0].weights.size () == 3);
	REQUIRE (scene->meshes[0].animMeshes.size () == 1);
	CHECK (scene->meshes[0].animMeshes[0].name == "c.up");
	CHECK (scene->meshes[0].animMeshes[0].weight == 1.0f);
	CHECK (scene->meshes[0].animMeshes[0].positions.at (2) == Assimp::Vec3 { 0.0f, 6.0f, 0.0f });
    }

    CHECK_NOTHROW (compileSkeletalFbx (
	file ("KeyVer: 4008"), SkeletalOptions {}, true, [] (const std::string& material) { return material; }
    ));
}

TEST_CASE ("an FBX that would never end is refused", "[editor][model][skeleton]") {
    const auto file = [] (const std::string& models, const std::string& links, const std::string& keys) {
	return R"(; FBX 7.4.0 project file
Objects: {
Geometry: 10, "Geometry::g", "Mesh" {
Vertices: *12 { a: 0,0,0,1,0,0,0,1,0,0,0,1 }
PolygonVertexIndex: *6 { a: 0,1,-3,0,1,-4 }
}
AnimationStack: 1, "AnimStack::s", "" { }
AnimationLayer: 2, "AnimLayer::l", "" { }
AnimationCurveNode: 3, "AnimCurveNode::R", "" { }
AnimationCurve: 4, "AnimCurve::", "" { )"
	    + keys + " }\n" + models + R"(}
Connections: {
C: "OO", 2, 1
C: "OO", 3, 2
C: "OP", 3, 100, "Lcl Rotation"
C: "OP", 4, 3, "d|X"
)" + links + "}\n";
    };
    const auto model = [] (int id) {
	return "Model: " + std::to_string (id) + ", \"Model::m" + std::to_string (id) + "\", \"Mesh\" { }\n";
    };
    const auto link
	= [] (int from, int to) { return "C: \"OO\", " + std::to_string (from) + ", " + std::to_string (to) + "\n"; };
    const std::string turning = "KeyTime: *2 { a: 0,46186158000 } KeyValueFloat: *2 { a: 0,400 }";
    const std::string pair = model (100) + model (101), chain = link (100, 0) + link (101, 100) + link (10, 101);

    CHECK (Assimp::importFbxScene (file (pair, chain, turning)).root->children.size () == 1);
    CHECK_THROWS (Assimp::importFbxScene (file (pair, chain + link (100, 101), turning)));

    // every model hangs on both of the step before
    std::string steps = pair, twice = link (100, 0) + link (101, 0);

    for (int i = 102; i < 180; i++) {
	steps += model (i);
	twice += link (i, (i / 2 - 1) * 2) + link (i, (i / 2 - 1) * 2 + 1);
    }

    CHECK_THROWS (Assimp::importFbxScene (file (steps, twice + link (10, 179), turning)));

    // 180 degrees and more get keys in between, for which there is no time here
    for (const char* keys : { "KeyTime: *2 { a: 0,100 } KeyValueFloat: *2 { a: 0,1000000 }",
			      "KeyTime: *2 { a: 0,46186158000000 } KeyValueFloat: *2 { a: -1e15,1e15 }",
			      "KeyTime: *2 { a: 0,46186158000000 } KeyValueFloat: *2 { a: 0,1e9 }" }) {
	CAPTURE (keys);
	CHECK_THROWS (Assimp::importFbxScene (file (pair, chain, keys)));
    }

    // a node without a name is the parent of the root, which has none either
    const std::string nameless = "Model: 101, \"Model::\", \"Mesh\" { }\n";
    const auto compiled = [] (const std::string& fbx) {
	return compileSkeletalFbx (fbx, SkeletalOptions {}, true, [] (const std::string& m) { return m; });
    };

    CHECK_THROWS_WITH (
	compiled (file (model (100) + nameless, link (100, 0) + link (101, 100) + link (10, 101), turning)),
	"a bone or a mesh of the model has no name"
    );

    // as the root it makes a static model like in the original
    const std::string rooted = file (model (100) + nameless, link (101, 0) + link (100, 101) + link (10, 101), turning);
    std::string library;
    const std::string obj = fbxToObj (rooted, library);
    auto project = ProjectBuilder::create3D ("nameless");

    CHECK_THROWS_AS (compiled (rooted), NoSkeleton);
    CHECK_NOTHROW (project.addModel3D ("nameless", obj, library, {}, {}, {}, rooted));

    // two keys at one time are no reason to refuse it
    CHECK_NOTHROW (
	Assimp::importFbxScene (file (pair, chain, "KeyTime: *2 { a: 100,100 } KeyValueFloat: *2 { a: 0,360 }"))
    );
}
