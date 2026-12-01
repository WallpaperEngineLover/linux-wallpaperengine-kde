#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "AssimpScene.h"

namespace WallpaperEngine::Editor {
// What resourcecompiler64 -mdl makes of an .fbx with animations (the scene that Assimp::importFbxScene +
// Assimp::postProcess give): MDLV0023 (with `skinning`: the 80 byte vertex of format 0x180000f, four bone indices and
// weights; without it the 48 byte vertex of format 0xf), MDLS0004 with the skeleton (the skinned bones and all their
// ancestors, breadth first from the root node) and MDLA0006 with one clip per animation, every bone baked to `length +
// 1` frames of origin, angles and scale (sub_14009C500 and the writer of sub_140020260)
struct SkeletalModel {
    std::vector<uint8_t> mdl;
    std::vector<std::string> materials;
    std::map<std::string, std::string> textureOfMaterial;
    std::vector<std::string> boneNames;
    std::vector<int> boneParents;
    std::vector<std::array<float, 16>> bindPose;
    struct MeshInfo {
	// the material label (the texture's file stem) and two texture coordinates a vertex
	std::string label;
	std::vector<float> uv;
	std::vector<float> positions;
	std::vector<uint32_t> indices;
	std::vector<uint32_t> boneIndices;
	std::vector<float> boneWeights;
    };
    std::vector<MeshInfo> meshes;
    struct ClipInfo {
	uint32_t id = 0;
	std::string name;
	int length = 0;
	bool cut = false;
	float fps = 30.0f;
	std::vector<std::pair<float, std::string>> events;
	std::vector<std::vector<std::array<float, 16>>> poses;
    };
    std::vector<ClipInfo> clips;
};

// A cut copy of an animation (the `clips` list of the "editor" object in the model's json): the frames `start` to `end`
// of `animation`, written as a clip that refers to its source
struct CutClip {
    uint32_t id = 0;
    std::string name;
    std::string animation;
    int start = 0;
    int end = 0;
    bool matchLoop = false;
    std::string rootMotion;
    uint32_t motionFlags = 0;
    uint32_t frameOffset = 0;
};

// A named place on a bone (the json `attachments`): `transform` is sixteen numbers separated by spaces
struct AttachmentSpec {
    std::string name;
    std::string bone;
    std::string transform;
};

// An event of a clip at a frame (the json `events`), the clip by its id or, without one, by its animation name
struct EventSpec {
    std::string name;
    int frame = 0;
    bool hasClip = false;
    uint64_t clip = 0;
    std::string animation;
};

// What the compiler reads from the "editor" object of the model's json: `animationmapping` (clip ids by animation
// name), `clips`, `attachments`, `events` and `constraints` (the text of a bone's physics settings)
struct SkeletalOptions {
    // Better than the original where it is plainly wrong, at the price of not being byte for byte what it writes: an
    // event named by `animation` goes to the clip of that name (the original tests "not equal"), a cut clip may be cut
    // from another cut clip (the original writes garbage), blend shape keys for a shape the model does not have are
    // dropped (the original sends them to shape 0), and a `matchloop` clip really closes the rotation of its loop (the
    // original works the correction out and then blends it in with the weight 0). On by default; `"fixbugs": false` in
    // the json's "editor" object (the Model Editor's "Keep the original compiler's behaviour") or false here gives what
    // resourcecompiler64 writes, which the comparison with it uses
    bool fixBugs = true;
    std::vector<AttachmentSpec> attachments;
    std::vector<EventSpec> events;
    std::vector<std::pair<std::string, std::string>> constraints;
    std::map<std::string, uint32_t> animationIds;
    std::vector<CutClip> clips;
    // `additionalfiles`: FBX files (paths below the folder that holds "models") whose animations become clips of this
    // skeleton, after the model's own
    std::vector<std::string> additionalFiles;
    std::vector<Assimp::Animation> extraAnimations;
};

SkeletalOptions skeletalOptionsFromJson (const std::string& json);

void loadAdditionalAnimations (SkeletalOptions& options, const std::string& fbxPath);

void loadAdditionalAnimations (
    SkeletalOptions& options, const std::function<std::optional<std::string> (const std::string& path)>& read
);

// Throws for scenes the compiler refuses or the port does not cover (more than 128 bones, no bones at all)
SkeletalModel compileSkeletalScene (
    const Assimp::Scene& scene, bool skinning,
    const std::function<std::string (const std::string& material)>& materialPath, const SkeletalOptions& options = {}
);

SkeletalModel compileSkeletalFbx (
    const std::string& fbx, const std::string& sidecarJson, bool skinning,
    const std::function<std::string (const std::string& material)>& materialPath,
    const std::function<std::optional<std::string> (const std::string& path)>& read = {}
);

SkeletalModel compileSkeletalFbx (
    const std::string& fbx, const SkeletalOptions& options, bool skinning,
    const std::function<std::string (const std::string& material)>& materialPath
);
}
