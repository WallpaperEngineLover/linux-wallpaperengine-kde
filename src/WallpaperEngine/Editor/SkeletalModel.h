#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "AssimpScene.h"

namespace WallpaperEngine::Editor {
// a scene that the original writes as a static model although it has animations
struct NoSkeleton : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// What resourcecompiler64 -mdl (WE 2.9.50) makes of an .fbx with animations (the scene that Assimp::importFbxScene +
// Assimp::postProcess give): MDLV0026 (with `skinning`: the 80 byte vertex of format 0x180000f, four bone indices and
// weights; without it the 48 byte vertex of format 0xf), MDLS0004 with the skeleton (the skinned bones and all their
// ancestors, breadth first from the root node) and MDLA0007 with one clip per animation, every bone baked to `length`
// frames of origin, angles and scale for a looping clip (flag 4), else `length + 1`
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
	std::vector<float> normals;
	// four a vertex, the last one is the bitangent's sign
	std::vector<float> tangents;
	size_t morphTargets = 0;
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
    // .osmodel: the name a label's material is looked up by in a features file (featureMaterial, else name) and the
    // labels of billboard submeshes
    std::map<std::string, std::string> featureNameOf;
    std::set<std::string> billboardMaterials;
    // whether any mesh has vertex colours, and one with alpha below 1
    bool hasVertexColors = false;
    float height = 0.0f;
    bool hasVertexAlpha = false;
};

// A cut copy of an animation (the `clips` list of the "editor" object in the model's json): the frames `start` to `end`
// of `animation`, written as a clip that refers to its source
struct CutClip {
    uint64_t id = 0;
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
    // WE 2.9: 0, or 1 (kept in the event's text)
    uint32_t type = 0;
};

// What the compiler reads from the "editor" object of the model's json: `animationmapping` (clip ids by animation
// name), `clips`, `attachments`, `events` and `constraints` (the text of a bone's physics settings)
struct SkeletalOptions {
    // Better than the original where it is plainly wrong, at the price of not being byte for byte what it writes: a
    // cut clip may be cut from another cut clip (the original writes garbage) and blend shape keys for a shape the
    // model does not have are dropped (the original sends them to shape 0). WE 2.9 fixed the event lookup by animation
    // name and the `matchloop` rotation itself, both are the same either way now. On by default; false gives what
    // resourcecompiler64 writes, which only the comparison with it uses (lwe-editor-tool skelmdl without `fixed`)
    bool fixBugs = true;
    // the options file's `vertexcolors` (WE 2.9): every mesh gets a packed colour last in its vertices (vertex format
    // 0x8000000; a mesh without colours is white). Only the .osmodel reader has colours so far
    bool vertexColors = false;
    // the options file's `separatedtrs` (WE 2.9 Model Editor "Transform composition: Separated TRS"): model flag 2 in
    // the v26 tail, the engine composes the bones' translation, rotation and scale apart
    bool separatedTrs = false;
    // WE 2.9 refuses the model when a clip's `motionflags` asks for X or Z root rotation (0x4000, 0x10000): the
    // first such clip's name
    std::optional<std::string> unsupportedRootRotation;
    std::vector<AttachmentSpec> attachments;
    std::vector<EventSpec> events;
    std::vector<std::pair<std::string, std::string>> constraints;
    std::map<std::string, uint64_t> animationIds;
    std::vector<CutClip> clips;
    // `additionalfiles`: FBX files (paths below the folder that holds "models") whose animations become clips of this
    // skeleton, after the model's own
    std::vector<std::string> additionalFiles;
    std::vector<Assimp::Animation> extraAnimations;
    // the json's "editor" object as text when it has state machines, blend parameters or blend animations (WE 2.9),
    // written after the clips by writeAnimationGraph
    std::string animationGraph;
};

SkeletalOptions skeletalOptionsFromJson (const std::string& json);
[[nodiscard]] bool separatedTrsOf (const std::string& json);

void loadAdditionalAnimations (SkeletalOptions& options, const std::string& fbxPath);

void loadAdditionalAnimations (
    SkeletalOptions& options, const std::function<std::optional<std::string> (const std::string& path)>& read
);

// Throws for scenes the compiler refuses or the port does not cover (more than 128 bones, no bones at all)
SkeletalModel compileSkeletalScene (
    const Assimp::Scene& scene, bool skinning,
    const std::function<std::string (const std::string& material)>& materialPath, const SkeletalOptions& options = {}
);

// WE 2.9 OpenSpace model (`.osmodel` json and its one buffer) as resourcecompiler64 writes it. Throws for input it
// cannot read
// `optionsJson`: the model's options file (`vertexcolors` is read). A colour outside 0..1 or not finite is refused
// like the compiler does, whether or not the colours are written
SkeletalModel compileOpenSpaceModel (
    const std::string& json, const std::vector<uint8_t>& blob,
    const std::function<std::string (const std::string& material)>& materialPath, const std::string& optionsJson = {}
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
