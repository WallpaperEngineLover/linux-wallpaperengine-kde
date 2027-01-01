#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <vector>

namespace WallpaperEngine::Editor {
struct SkeletalModel;

// per clip id, per frame, each bone's model space matrix
using IkPoses = std::map<uint32_t, std::vector<std::vector<std::array<float, 16>>>>;

// Every frame of the model's clips with its IK solved: the compiled .mdl goes through the engine's own pose update
// (PuppetRig, the clip played alone from its start, one step a frame), so the Model Editor's view shows what a scene
// shows. Bones in model space by clip id; empty when the model has no IK
IkPoses ikPoses (const SkeletalModel& model);

// a bone's box as the .mdl keeps it: half sizes and its place in the bone's space
struct BoneBox {
    std::array<float, 3> extents {};
    std::array<float, 16> frame {};
};

// by bone, empty when the model has none
std::vector<BoneBox> boneBoxes (const SkeletalModel& model);
}
