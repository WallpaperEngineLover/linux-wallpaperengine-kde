#include "PuppetAttachments.h"

#include <algorithm>
#include <exception>
#include <set>

#include <glm/glm.hpp>

#include "WallpaperEngine/Render/Objects/PuppetMeshFile.h"
#include "WallpaperEngine/Render/Objects/PuppetRig.h"

namespace WallpaperEngine::Editor {
namespace {
    Render::Objects::PuppetRig rigOf (const std::vector<uint8_t>& mdl) {
	const std::vector<char> data (mdl.begin (), mdl.end ());
	const auto mesh = Render::Objects::readPuppetMeshFile (data);
	Render::Objects::PuppetRig rig;

	if (mesh.has_value () && mesh->skeleton < data.size () && !mesh->blendIndices.empty ()) {
	    rig.load (data, mesh->sections, mesh->meshCount, "puppet");
	}

	return rig;
    }
}

std::vector<std::string> attachmentNames (const std::vector<uint8_t>& mdl) {
    std::vector<std::string> names;

    try {
	for (const auto& point : rigOf (mdl).attachmentPoints) {
	    names.push_back (point.name);
	}
    } catch (const std::exception&) {
	names.clear ();
    }

    return names;
}

std::vector<std::pair<int, std::string>> clipNames (const std::vector<uint8_t>& mdl) {
    std::vector<std::pair<int, std::string>> names;

    try {
	for (const auto& clip : rigOf (mdl).clips) {
	    names.emplace_back (static_cast<int> (clip.id), clip.name);
	}
    } catch (const std::exception&) {
	names.clear ();
    }

    return names;
}

std::optional<glm::mat4> attachmentPlace (const std::vector<uint8_t>& mdl, const std::string& name) {
    try {
	const auto rig = rigOf (mdl);
	const int index = rig.findAttachment (name);

	if (index < 0) {
	    return std::nullopt;
	}

	const auto& point = rig.attachmentPoints[static_cast<size_t> (index)];

	if (point.boneIndex < 0 || static_cast<size_t> (point.boneIndex) >= rig.bones.size ()) {
	    return std::nullopt;
	}

	return glm::inverse (rig.bones[static_cast<size_t> (point.boneIndex)].inverseBindWorld) * point.localTransform;
    } catch (const std::exception&) {
	return std::nullopt;
    }
}

std::vector<BoneCapsule> boneCapsules (const std::vector<uint8_t>& mdl) {
    std::vector<BoneCapsule> capsules;
    const std::vector<char> data (mdl.begin (), mdl.end ());

    try {
	const auto mesh = Render::Objects::readPuppetMeshFile (data);

	if (!mesh.has_value () || mesh->skeleton >= data.size () || mesh->blendIndices.empty ()) {
	    return capsules;
	}

	Render::Objects::PuppetRig rig;

	rig.load (data, mesh->sections, mesh->meshCount, "puppet");

	for (const auto& bone : rig.bones) {
	    if (!bone.hasCapsule) {
		continue;
	    }

	    const glm::mat4 frame = glm::inverse (bone.inverseBindWorld) * bone.capsule;
	    const float x = bone.capsuleExtents.x;
	    const float y = bone.capsuleExtents.y;
	    BoneCapsule one;
	    const float corners[4][2] = { { x, y }, { -x, y }, { -x, -y }, { x, -y } };

	    one.bone = bone.name;

	    for (int i = 0; i < 4; i++) {
		const glm::vec4 point = frame * glm::vec4 (corners[i][0], corners[i][1], 0.0f, 1.0f);

		one.corners[static_cast<size_t> (i)] = { point.x, point.y };
	    }

	    capsules.push_back (one);
	}
    } catch (const std::exception&) {
	capsules.clear ();
    }

    return capsules;
}

PuppetOutline puppetOutline (const std::vector<uint8_t>& mdl) {
    PuppetOutline outline;
    const std::vector<char> data (mdl.begin (), mdl.end ());

    try {
	const auto mesh = Render::Objects::readPuppetMeshFile (data);

	if (!mesh.has_value ()) {
	    return outline;
	}

	const size_t count = mesh->positions.size () / 3;

	for (size_t i = 0; i < count; i++) {
	    outline.vertices.push_back ({ mesh->positions[i * 3], mesh->positions[i * 3 + 1] });
	}

	std::set<std::pair<uint32_t, uint32_t>> seen;

	for (size_t t = 0; t + 2 < mesh->indices.size (); t += 3) {
	    for (size_t corner = 0; corner < 3; corner++) {
		const uint32_t a = mesh->indices[t + corner];
		const uint32_t b = mesh->indices[t + (corner + 1) % 3];

		if (a < count && b < count && seen.insert ({ std::min (a, b), std::max (a, b) }).second) {
		    outline.edges.push_back ({ a, b });
		}
	    }
	}

	if (mesh->skeleton >= data.size () || mesh->blendIndices.empty ()) {
	    return outline;
	}

	Render::Objects::PuppetRig rig;

	rig.load (data, mesh->sections, mesh->meshCount, "puppet");

	for (const auto& bone : rig.bones) {
	    const glm::vec4 joint = glm::inverse (bone.inverseBindWorld) * glm::vec4 (0.0f, 0.0f, 0.0f, 1.0f);

	    outline.bones.push_back ({ bone.name, bone.parent, { joint.x, joint.y } });
	}
    } catch (const std::exception&) {
	outline.vertices.clear ();
	outline.edges.clear ();
	outline.bones.clear ();
    }

    return outline;
}
}
