#include "SkeletalIkPreview.h"
#include "SkeletalModel.h"

#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Data/Parsers/ObjectParser.h"
#include "WallpaperEngine/Render/Objects/PuppetMeshFile.h"
#include "WallpaperEngine/Render/Objects/PuppetRig.h"

#include <glm/gtc/type_ptr.hpp>

namespace WallpaperEngine::Editor {
IkPoses ikPoses (const SkeletalModel& model) {
    using namespace WallpaperEngine::Render::Objects;

    IkPoses result;
    const std::vector<char> bytes (model.mdl.begin (), model.mdl.end ());
    const auto mesh = readPuppetMeshFile (bytes);

    if (!mesh.has_value ()) {
	return result;
    }

    const Data::Model::Project project {};

    try {
	PuppetRig loaded;
	loaded.load (bytes, mesh->sections, mesh->meshCount, "preview");

	if (!loaded.hasIK) {
	    return result;
	}

	const auto clips = std::exchange (loaded.clips, {});

	for (const auto& clip : model.clips) {
	    // every clip starts from the rig as loaded, with no physics or rope state left from the one before
	    PuppetRig rig = loaded;

	    if (const auto own
		= std::ranges::find (clips, static_cast<uint64_t> (clip.id), &Render::Objects::PuppetAnimationClip::id);
		own != clips.end ()) {
		rig.clips = { *own };
	    }

	    const Data::JSON::JSON layerJson { { "id", 1 }, { "animation", clip.id } };
	    auto layer = Data::Parsers::ObjectParser::parseAnimationLayer (layerJson, project);
	    const auto* raw = layer.get ();

	    if (!rig.addLayer (*raw, std::move (layer), 0, false)) {
		continue;
	    }

	    auto& frames = result[clip.id];
	    const float step = 1.0f / (clip.fps > 0.0f ? clip.fps : 30.0f);

	    float previous = 0.0f;

	    frames.reserve (static_cast<size_t> (clip.length) + 1);

	    // stepped like a scene's clock, so the physics see the same frame steps
	    for (int frame = 0; frame <= clip.length; frame++) {
		const float time = static_cast<float> (frame) * step;

		rig.updatePose (glm::mat4 (1.0f), time, time - previous);
		previous = time;

		std::vector<std::array<float, 16>> pose;
		pose.reserve (rig.boneModel.size ());

		for (const glm::mat4& bone : rig.boneModel) {
		    std::array<float, 16> flat {};
		    std::copy_n (glm::value_ptr (bone), 16, flat.begin ());
		    pose.push_back (flat);
		}

		frames.push_back (std::move (pose));
	    }
	}
    } catch (...) {
	result.clear ();
    }

    return result;
}

std::vector<BoneBox> boneBoxes (const SkeletalModel& model) {
    using namespace WallpaperEngine::Render::Objects;

    std::vector<BoneBox> boxes;
    const std::vector<char> bytes (model.mdl.begin (), model.mdl.end ());

    try {
	const auto mesh = readPuppetMeshFile (bytes);
	PuppetRig rig;

	if (!mesh.has_value ()) {
	    return boxes;
	}

	rig.load (bytes, mesh->sections, mesh->meshCount, "preview");

	if (rig.bones.empty () || !rig.bones.front ().hasCapsule) {
	    return boxes;
	}

	for (const auto& bone : rig.bones) {
	    BoneBox& box = boxes.emplace_back ();

	    box.extents = { bone.capsuleExtents.x, bone.capsuleExtents.y, bone.capsuleExtents.z };
	    std::copy_n (glm::value_ptr (bone.capsule), 16, box.frame.begin ());
	}
    } catch (const std::exception&) {
	boxes.clear ();
    }

    return boxes;
}
}
