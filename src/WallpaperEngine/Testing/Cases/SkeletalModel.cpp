#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

#include "SkeletalFixtures.h"
#include "WallpaperEngine/Editor/AssimpScene.h"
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
uint64_t fnv (const std::vector<uint8_t>& data) {
    uint64_t hash = 0xCBF29CE484222325ULL;

    for (const uint8_t byte : data) {
	hash = (hash ^ byte) * 0x100000001B3ULL;
    }

    return hash;
}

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
	    REQUIRE (fnv (model.mdl) == fixture.hash);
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

    CHECK (mdl.starts_with ("MDLV0023"));
    CHECK (mdl.find ("MDLS0004") != std::string::npos);
    CHECK (mdl.find ("MDLA0006") != std::string::npos);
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
    CHECK (skeletalOptionsFromJson (R"({"clips": [{"id": 1}]})").clips.empty ());
    CHECK (skeletalOptionsFromJson ("not json").animationIds.empty ());
}

TEST_CASE ("additional files add their animations after the model's own", "[editor][model][skeleton]") {
    namespace fs = std::filesystem;

    const fs::path root = fs::temp_directory_path () / "lwe_additional_files_test";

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
    std::array<float, 3> carry { 0.0f, 0.0f, 0.0f };
    const std::array<float, 3> offset { 0.0f, 2.0f, 0.0f };

    CHECK (
	modelBoneConstraints (R"({"a": "0 1 0", "s": 50})", nullptr, 0.0f, false, carry)
	== R"({"a":"0 1 0","lamax":null,"lamin":null,"rax":null,"ray":null,"raz":null,"s":50,"tm":10.0,"tp":"0.00000 50.00000 0.00000"})"
    );
    CHECK (
	modelBoneConstraints (R"({"a": "1 0 0"})", &offset, 2.0f, false, carry)
	== R"({"a":"1 0 0","lamax":null,"lamin":null,"rax":null,"ray":null,"raz":null,"s":null,"tm":10.0,"tp":"0.00000 2.00000 0.00000"})"
    );
    CHECK (modelBoneConstraints ("[1]", nullptr, 0.0f, false, carry).empty ());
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

TEST_CASE ("fixBugs: a match loop clip closes its rotation, the original's does not", "[editor][model][skeleton]") {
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

    CHECK (closed (original) > 0.1f);
    CHECK (closed (fixed) < 1e-3f);
}

TEST_CASE ("fixBugs: a clip cut from a cut clip, events by animation name", "[editor][model][skeleton]") {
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

    const std::string eventJson = R"({"editor": {"events": [{"name": "i", "frame": 24, "animation": "idle"}]}})";
    const auto wrong = compileWith (SkeletalFixtures::fbx_ev_names, eventJson, false);
    const auto right = compileWith (SkeletalFixtures::fbx_ev_names, eventJson, true);

    for (const auto& clip : right.clips) {
	CHECK (clip.events.size () == (clip.name == "idle" ? 1u : 0u));
    }

    for (const auto& clip : wrong.clips) {
	CHECK (clip.events.size () == (clip.name == "idle" ? 0u : (clip.name == "run" ? 1u : 0u)));
    }
}

TEST_CASE ("the fixes are on unless the json asks for the original's behaviour", "[editor][model][skeleton]") {
    CHECK (SkeletalOptions {}.fixBugs);
    CHECK (skeletalOptionsFromJson ("{}").fixBugs);
    CHECK (skeletalOptionsFromJson (R"({"editor": {}})").fixBugs);
    CHECK (!skeletalOptionsFromJson (R"({"editor": {"fixbugs": false}})").fixBugs);
    CHECK (skeletalOptionsFromJson (R"({"editor": {"fixbugs": true}})").fixBugs);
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
	CHECK (clip.extraTracks[1].size () == clip.frameCount + 1);
	CHECK (clip.extraAnimated[1]);
    }

    CHECK (std::abs (rig.extras[1].restLocal[3][1] - 2.0f) < 1e-3f);
    REQUIRE (rig.ik.chains[0].links.size () == 1);
    CHECK (std::abs (rig.ik.chains[0].links[0].entries[0].length - 2.0f) < 1e-3f);
    CHECK (rig.ik.chains[0].links[0].entries[0].bones.size () == 3);

    const SkeletalModel original = compileFixed (
	SkeletalFixtures::fbx_offsets,
	R"({"editor": {"fixbugs": false, "constraints": [{"bone": "b2", "config": {"ik": true, "ikd": 2}}]}})"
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
