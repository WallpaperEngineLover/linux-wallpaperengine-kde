#include "PuppetAttachments.h"

#include <algorithm>
#include <exception>
#include <set>

#include <glm/glm.hpp>

#include "WallpaperEngine/Render/Objects/PuppetMeshFile.h"
#include "WallpaperEngine/Render/Objects/PuppetRig.h"

namespace WallpaperEngine::Editor {
std::vector<std::string> attachmentNames (const std::vector<uint8_t>& mdl) {
    std::vector<std::string> names;
    const std::vector<char> data (mdl.begin (), mdl.end ());

    try {
	const auto mesh = Render::Objects::readPuppetMeshFile (data);

	if (!mesh.has_value () || mesh->skeleton >= data.size () || mesh->blendIndices.empty ()) {
	    return names;
	}

	Render::Objects::PuppetRig rig;

	rig.load (data, mesh->sections, mesh->meshCount, "puppet");

	for (const auto& point : rig.attachmentPoints) {
	    names.push_back (point.name);
	}
    } catch (const std::exception&) {
	names.clear ();
    }

    return names;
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
