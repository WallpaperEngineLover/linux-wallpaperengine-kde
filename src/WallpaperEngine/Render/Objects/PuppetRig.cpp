#include "PuppetRig.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <ranges>
#include <set>
#include <stdexcept>
#include <string_view>
#include <strings.h>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>

#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Parsers/ObjectParser.h"
#include "WallpaperEngine/Data/Utils/BinaryReader.h"
#include "WallpaperEngine/Data/Utils/FloatCompare.h"
#include "WallpaperEngine/Data/Utils/MemoryStream.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/Objects/PuppetMeshFile.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render::Objects;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Data::Parsers;
using namespace WallpaperEngine::Data::Utils;

namespace {
constexpr uint32_t PuppetClockMirror = 1;
constexpr uint32_t PuppetClockSingle = 2;
constexpr uint32_t PuppetClockFrameSet = 0x2000000;
constexpr uint32_t PuppetClockPaused = 0x20000000;
constexpr uint32_t PuppetClockStopped = 0x40000000;
constexpr uint32_t PuppetClockBackwards = 0x80000000;

// WE's timeline step (2.8.42, fmodf results taken from the asm): loops wrap, mirrors turn around at
// either end, single clips stop on their end
void stepPuppetClock (
    PuppetActiveAnimation& clock, float duration, float delta, std::vector<std::string>* fired = nullptr
) {
    if ((clock.flags & (PuppetClockPaused | PuppetClockStopped)) != 0
	|| ((clock.flags & PuppetClockSingle) != 0 && clock.time >= duration) || duration <= 0.0f) {
	return;
    }

    if ((clock.flags & PuppetClockBackwards) != 0) {
	delta = -delta;
    }

    const float time = clock.time + delta;
    const auto fire = [&clock, fired] (const auto& passed) {
	if (fired == nullptr) {
	    return;
	}

	for (const auto& event : clock.clip.events) {
	    if (passed (event.time)) {
		fired->push_back (event.payload);
	    }
	}
    };

    // events passed since the last time, including across a loop wrap
    if (delta > 0.0f) {
	fire ([&clock, time] (float at) { return at >= clock.time && time > at; });
    } else {
	fire ([&clock, time] (float at) { return at > time && clock.time >= at; });
    }

    clock.time = time;

    if ((clock.flags & PuppetClockSingle) != 0) {
	if (time >= duration) {
	    clock.flags |= PuppetClockStopped;
	    clock.time = duration;
	}
	return;
    }

    if ((clock.flags & PuppetClockMirror) == 0) {
	if (time < 0.0f) {
	    clock.time = std::fmod (time + duration, duration);

	    if (clock.time >= 0.0f) {
		fire ([&clock, duration] (float at) { return at > clock.time && duration >= at; });
	    }
	}
	if (clock.time >= duration) {
	    clock.time = std::fmod (clock.time, duration);

	    if (duration > clock.time) {
		fire ([&clock] (float at) { return at >= 0.0f && clock.time > at; });
	    }
	}
	return;
    }

    if ((clock.flags & PuppetClockBackwards) != 0) {
	if (time <= 0.0f) {
	    clock.time = -std::fmod (time, duration);
	    clock.flags &= ~PuppetClockBackwards;
	}
	return;
    }

    if (time >= duration) {
	clock.flags |= PuppetClockBackwards;
	clock.time = duration - std::fmod (time, duration);
    }
}

// blend, faded in over the first min(duration / 2, blendtime) seconds and out over the last ones. A
// clip that doesn't stop on its end drops the fade in once it is done
float puppetLayerWeight (PuppetActiveAnimation& layer, float duration) {
    const float blendTime = layer.blendTime;
    const float ramp = std::min (duration * 0.5f, blendTime);
    const bool canFade = std::min (duration, blendTime) > std::numeric_limits<float>::epsilon ();
    float weight = layer.layer->blend->value->getFloat ();

    if (layer.blendIn) {
	const float fade = canFade ? std::min (layer.time / ramp, 1.0f) : 1.0f;
	weight *= fade;

	if ((layer.flags & PuppetClockSingle) == 0 && fade >= 1.0f) {
	    layer.blendIn = false;
	}
    }

    if (layer.blendOut && canFade) {
	weight *= std::min ((duration - layer.time) / ramp, 1.0f);
    }

    return weight;
}

struct PuppetBoneSet {
    std::vector<PuppetBone> bones;
    // the section after MDLS's second bone array: MDLA, or MDAT with attachment points; the caller checks which
    size_t nextSectionOffset = 0;
    // MDLS v2+ records after the bones, every MDLA clip carries one track per entry of each
    uint32_t extraCount = 0;
    uint32_t constraintCount = 0;
    std::vector<int> drawOrder;
    std::vector<int> hitOrder;
    std::vector<PuppetExtra> extras;
    PuppetIKRig ik;
};

void parsePuppetCapsules (const BinaryReader& reader, PuppetBoneSet& result, size_t nextSectionOffset);

// a 4x4 matrix in the file's row-vector, row-major layout: glm's column-major constructor transposes it into the
// column-vector matrix
glm::mat4 readPuppetMatrix (const BinaryReader& reader) {
    float m[16];
    for (float& value : m) {
	value = reader.nextFloat ();
    }

    return glm::mat4 (
	m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]
    );
}

uint16_t readPuppetUInt16 (const BinaryReader& reader) {
    uint16_t value = 0;
    reader.next (reinterpret_cast<char*> (&value), sizeof (value));

    return value;
}

void readPuppetBoneRecords (const BinaryReader& reader, uint32_t boneCount, PuppetBoneSet& result) {
    for (uint32_t i = 0; i < boneCount; i++) {
	std::string name = reader.nextNullTerminatedString ();
	const uint32_t type = reader.nextUInt32 ();
	const int parent = reader.nextInt ();
	const uint32_t matrixBytes = reader.nextUInt32 ();

	glm::mat4 bindLocal (1.0f);
	if (matrixBytes == sizeof (float) * 16) {
	    bindLocal = readPuppetMatrix (reader);
	} else {
	    // a bad decode, don't seek by an untrusted amount
	    constexpr uint32_t maxPlausibleMatrixBytes = 4096;
	    if (matrixBytes > maxPlausibleMatrixBytes) {
		sLog.error (
		    "Puppet bone ", i, " has an implausible matrix byte count (", matrixBytes, "), stopping here (",
		    result.bones.size (), " bone(s) kept)"
		);
		break;
	    }
	    reader.base ().seekg (static_cast<std::streamoff> (matrixBytes), std::ios::cur);
	}

	const std::string physics = reader.nextNullTerminatedString ();

	result.bones.push_back (
	    PuppetBone { .name = std::move (name),
			 .parent = parent,
			 .bindLocal = bindLocal,
			 .restLocal = bindLocal,
			 .physics = PuppetBonePhysics::parse (physics),
			 .type = type,
			 .ik = PuppetBoneIK::parse (physics) }
	);
    }
}

void readPuppetExtras (const BinaryReader& reader, uint16_t extraCount, PuppetBoneSet& result) {
    for (uint16_t i = 0; i < extraCount; i++) {
	reader.skipNullTerminatedString ();
	PuppetExtra extra;
	extra.bone = reader.nextUInt32 ();
	extra.type = reader.nextUInt32 ();
	extra.restLocal = readPuppetMatrix (reader);
	result.extras.push_back (extra);
    }
}

// a flag byte and then a matrix per bone and per extra record: the rest pose. The vertices and the inverse bind
// matrices stay in the bone records' space, the pose starts from these when they are there, so a puppet whose parts sit
// apart in its texture's layout (3227072870) gets put together
void readPuppetRestPose (const BinaryReader& reader, PuppetBoneSet& result) {
    if (reader.next () == 0) {
	return;
    }

    for (auto& bone : result.bones) {
	bone.restLocal = readPuppetMatrix (reader);
    }

    for (auto& extra : result.extras) {
	extra.restLocal = readPuppetMatrix (reader);
    }
}

void readPuppetConstraints (const BinaryReader& reader, uint32_t constraintCount, int version, PuppetBoneSet& result) {
    for (uint32_t i = 0; i < constraintCount && reader.base ().good (); i++) {
	const uint32_t bone = reader.nextUInt32 ();
	PuppetConstraintRule rule;
	rule.weight = reader.nextUInt32 ();
	rule.target = reader.nextUInt32 ();
	rule.flags = version >= 4 ? reader.nextUInt32 () : 0;

	if (rule.flags & 2) {
	    rule.start = reader.nextFloat ();
	    rule.range = std::max (reader.nextFloat (), 0.00000011920929f);
	}

	if (bone >= result.bones.size ()) {
	    continue;
	}

	if (result.bones[bone].type & 2) {
	    for (size_t extra = 0; extra < result.extras.size (); extra++) {
		if (result.extras[extra].bone == bone && result.extras[extra].type == 0) {
		    result.ik.extraRules[extra].push_back (rule);
		    break;
		}
	    }
	} else {
	    result.bones[bone].rules.push_back (rule);
	}
    }
}

// bone lengths and child rest directions (P+224, P+248)
void readPuppetChildDirections (const BinaryReader& reader, PuppetIKRig& ik) {
    const uint16_t groups = readPuppetUInt16 (reader);
    ik.lengths.resize (groups);
    for (float& length : ik.lengths) {
	length = reader.nextFloat ();
    }
    ik.childDirections.resize (groups);
    for (uint16_t i = 0; i < groups && reader.base ().good (); i++) {
	const uint16_t children = readPuppetUInt16 (reader);
	for (uint16_t j = 0; j < children && reader.base ().good (); j++) {
	    const uint32_t child = reader.nextUInt32 ();
	    const float x = reader.nextFloat ();
	    const float y = reader.nextFloat ();
	    const float z = reader.nextFloat ();
	    ik.childDirections[i][child] = glm::vec3 (x, y, z);
	}
    }
}

PuppetIKLink readPuppetIKLink (const BinaryReader& reader) {
    PuppetIKLink link;
    link.bone = reader.nextUInt32 ();
    const uint16_t entries = readPuppetUInt16 (reader);
    for (uint16_t k = 0; k < entries && reader.base ().good (); k++) {
	PuppetIKEntry entry;
	entry.endBone = reader.nextUInt32 ();
	entry.flags = reader.nextUInt32 ();
	entry.length = reader.nextFloat ();
	entry.minReach = reader.nextFloat ();
	entry.bones.resize (readPuppetUInt16 (reader));
	for (int& bone : entry.bones) {
	    bone = reader.nextInt ();
	}
	link.entries.push_back (std::move (entry));
    }

    return link;
}

// IK chains (P+272)
void readPuppetIKChains (const BinaryReader& reader, PuppetIKRig& ik) {
    const uint16_t chains = readPuppetUInt16 (reader);
    for (uint16_t i = 0; i < chains && reader.base ().good (); i++) {
	PuppetIKChain chain;
	chain.root = reader.nextUInt32 ();

	const uint32_t chainExtras = reader.nextUInt32 ();

	// more than the section holds is a bad read, which ends the chain list like any other
	if (!reader.fits (chainExtras, sizeof (uint32_t))) {
	    reader.base ().setstate (std::ios::failbit);
	    break;
	}

	chain.extras.resize (chainExtras);
	for (uint32_t& extra : chain.extras) {
	    extra = reader.nextUInt32 ();
	}
	const uint16_t links = readPuppetUInt16 (reader);
	for (uint16_t j = 0; j < links && reader.base ().good (); j++) {
	    chain.links.push_back (readPuppetIKLink (reader));
	}
	ik.chains.push_back (std::move (chain));
    }
}

// the two blocks WE reads before the per bone collision capsules: bone lengths with their child
// directions, and the IK chains. Chains and extras are only linked to the bones when the reads were clean
void readPuppetIK (const BinaryReader& reader, PuppetBoneSet& result) {
    auto& ik = result.ik;

    readPuppetChildDirections (reader, ik);
    readPuppetIKChains (reader, ik);

    // WE fastfails on bad bone indices, drop the chain instead
    const auto boneIndex
	= [&result] (int bone) { return bone >= 0 && static_cast<size_t> (bone) < result.bones.size (); };
    std::erase_if (ik.chains, [&boneIndex] (const PuppetIKChain& chain) {
	return !boneIndex (static_cast<int> (chain.root))
	    || std::ranges::any_of (chain.links, [&boneIndex] (const PuppetIKLink& link) {
		   return !boneIndex (static_cast<int> (link.bone))
		       || std::ranges::any_of (link.entries, [&boneIndex] (const PuppetIKEntry& entry) {
			      return !boneIndex (static_cast<int> (entry.endBone))
				  || !std::ranges::all_of (entry.bones, boneIndex);
			  });
	       });
    });

    if (reader.base ().good ()) {
	for (size_t i = 0; i < ik.chains.size (); i++) {
	    result.bones[ik.chains[i].root].chain = static_cast<int> (i);
	}

	for (uint32_t i = 0; i < result.extras.size (); i++) {
	    ik.extraBones.push_back (result.extras[i].bone);
	    auto& map = result.extras[i].type == 0 ? ik.targets : ik.poles;
	    if (result.extras[i].type <= 1) {
		map[result.extras[i].bone] = i;
	    }
	}
    } else {
	ik = {};
    }
}

// flag byte + cursor box test order, MDLS v3+ another flag byte + bone draw order
void readPuppetOrders (const BinaryReader& reader, int version, size_t nextSectionOffset, PuppetBoneSet& result) {
    const auto atEnd = [&reader, nextSectionOffset] () {
	return !reader.base ().good () || static_cast<size_t> (reader.base ().tellg ()) >= nextSectionOffset;
    };

    if (!atEnd () && reader.next () != 0) {
	result.hitOrder.resize (result.bones.size ());

	for (int& bone : result.hitOrder) {
	    bone = static_cast<int> (std::min<uint32_t> (reader.nextUInt32 (), result.bones.size () - 1));
	}
    }

    if (version >= 3 && !atEnd () && reader.next () != 0) {
	result.drawOrder.resize (result.bones.size ());

	for (int& order : result.drawOrder) {
	    order = reader.nextInt ();
	}
    }

    if (!reader.base ().good () || static_cast<size_t> (reader.base ().tellg ()) > nextSectionOffset) {
	reader.base ().clear ();
	result.drawOrder.clear ();
	result.hitOrder.clear ();
    }
}

// MDLS bones (bind pose, parents, physics JSON) and the record counts sizing the MDLA tracks; inverse binds come from
// the bind pose, the file's copy is skipped
PuppetBoneSet parsePuppetBones (const BinaryReader& reader, size_t mdlsOffset) {
    reader.base ().seekg (static_cast<std::streamoff> (mdlsOffset), std::ios::beg);

    char header[10] = {};
    reader.next (header, sizeof (header) - 1);

    const uint32_t nextSectionOffset = reader.nextUInt32 ();
    const uint32_t boneCount = reader.nextUInt32 ();

    // only a garbage read gives this many
    constexpr uint32_t maxPlausibleBoneCount = 512;
    if (boneCount > maxPlausibleBoneCount) {
	sLog.error ("Puppet bone count (", boneCount, ") looks implausible, skipping puppet mesh skinning");
	return {};
    }

    PuppetBoneSet result;
    result.nextSectionOffset = nextSectionOffset;
    result.bones.reserve (boneCount);

    readPuppetBoneRecords (reader, boneCount, result);

    // the reader returns garbage past the end instead of failing
    if (!reader.base ().good ()) {
	throw std::runtime_error ("the skeleton is cut short");
    }

    // the rest of MDLS as 2.8.42 reads it, only the two counts matter here
    const int version = static_cast<int> (std::strtol (header + 4, nullptr, 10));

    if (version < 2 || result.bones.size () != boneCount) {
	return result;
    }

    const uint16_t extraCount = readPuppetUInt16 (reader);

    readPuppetExtras (reader, extraCount, result);
    readPuppetRestPose (reader, result);

    const uint32_t constraintCount = reader.nextUInt32 ();
    result.ik.extraRules.resize (result.extras.size ());
    readPuppetConstraints (reader, constraintCount, version, result);

    if (!reader.base ().good () || static_cast<size_t> (reader.base ().tellg ()) > nextSectionOffset) {
	reader.base ().clear ();
	sLog.error ("Puppet MDLS records after the bones don't fit the section, animation tracks may not line up");
	return result;
    }

    result.extraCount = extraCount;
    result.constraintCount = constraintCount;

    readPuppetIK (reader, result);

    if (!reader.base ().good () || static_cast<size_t> (reader.base ().tellg ()) >= nextSectionOffset) {
	reader.base ().clear ();
	return result;
    }

    if (reader.next () != 0) {
	parsePuppetCapsules (reader, result, nextSectionOffset);
    }

    readPuppetOrders (reader, version, nextSectionOffset, result);

    return result;
}

void parsePuppetCapsules (const BinaryReader& reader, PuppetBoneSet& result, size_t nextSectionOffset) {
    for (auto& bone : result.bones) {
	for (int axis = 0; axis < 3; axis++) {
	    bone.capsuleExtents[axis] = reader.nextFloat ();
	}
	float m[16];
	for (float& value : m) {
	    value = reader.nextFloat ();
	}
	bone.capsule = glm::mat4 (
	    m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]
	);
	bone.hasCapsule = true;
    }

    if (!reader.base ().good () || static_cast<size_t> (reader.base ().tellg ()) > nextSectionOffset) {
	reader.base ().clear ();
	sLog.error ("Puppet MDLS collision capsules don't fit the section, ignoring them");
	for (auto& bone : result.bones) {
	    bone.hasCapsule = false;
	}
    }
}

// parents don't necessarily come before children (puppet eyes/eyebrows)
void resolveBoneWorldTransform (
    size_t index, const std::vector<int>& parents, const std::vector<glm::mat4>& locals, std::vector<glm::mat4>& world,
    std::vector<bool>& resolved, std::vector<bool>& visiting
) {
    if (resolved[index]) {
	return;
    }

    const int parent = parents[index];
    // missing, out-of-range or cyclic parents count as roots
    if (parent < 0 || static_cast<size_t> (parent) >= parents.size () || visiting[index]) {
	world[index] = locals[index];
    } else {
	visiting[index] = true;
	resolveBoneWorldTransform (static_cast<size_t> (parent), parents, locals, world, resolved, visiting);
	visiting[index] = false;
	world[index] = world[static_cast<size_t> (parent)] * locals[index];
    }

    resolved[index] = true;
}

std::vector<glm::mat4>
composeBoneWorldTransforms (const std::vector<int>& parents, const std::vector<glm::mat4>& locals) {
    const size_t boneTotal = locals.size ();
    std::vector<glm::mat4> world (boneTotal);
    std::vector<bool> resolved (boneTotal);
    std::vector<bool> visiting (boneTotal);

    for (size_t i = 0; i < locals.size (); i++) {
	resolveBoneWorldTransform (i, parents, locals, world, resolved, visiting);
    }

    return world;
}

struct PuppetAttachmentPointSet {
    std::vector<PuppetAttachmentPoint> points;
    size_t mdlaOffset = 0;
};

// Parses the optional MDAT section (named attachment points other objects can follow, e.g. scene.json's "attachment":
// "orb"). 2.8.42 reads a u16 count, then per point a u16 bone, the name and a 64 byte matrix. Keeps
// the points parsed so far and stops at the first implausible entry
PuppetAttachmentPointSet
parsePuppetAttachmentPoints (const BinaryReader& reader, size_t mdatOffset, uint32_t boneCount) {
    reader.base ().seekg (static_cast<std::streamoff> (mdatOffset), std::ios::beg);

    char header[9];
    reader.next (header, sizeof (header));

    PuppetAttachmentPointSet result;
    result.mdlaOffset = reader.nextUInt32 ();

    uint16_t pointCount = 0;
    reader.next (reinterpret_cast<char*> (&pointCount), sizeof (pointCount));

    uint16_t nextBoneIndex = 0;
    reader.next (reinterpret_cast<char*> (&nextBoneIndex), sizeof (nextBoneIndex));

    constexpr uint16_t maxPlausiblePointCount = 256;
    if (pointCount > maxPlausiblePointCount) {
	sLog.error ("Puppet attachment point count (", pointCount, ") looks implausible, ignoring attachment points");
	return result;
    }

    for (uint16_t i = 0; i < pointCount; i++) {
	const std::string name = reader.nextNullTerminatedString ();

	float m[16];
	for (float& value : m) {
	    value = reader.nextFloat ();
	}

	const uint16_t boneIndex = nextBoneIndex;
	if (i + 1 < pointCount) {
	    reader.next (reinterpret_cast<char*> (&nextBoneIndex), sizeof (nextBoneIndex));
	}

	if (name.empty () || boneIndex >= boneCount) {
	    sLog.error (
		"Puppet attachment point ", i, " (name=", name, ", bone=", boneIndex,
		") looks implausible, stopping here (", result.points.size (), " point(s) kept)"
	    );
	    break;
	}

	// same row-major-to-column-major transpose trick used for PuppetBone::bindLocal
	const glm::mat4 localTransform (
	    m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]
	);

	result.points.push_back (
	    PuppetAttachmentPoint { .name = name, .boneIndex = boneIndex, .localTransform = localTransform }
	);
    }

    return result;
}

PuppetKeyframe readPuppetKeyframe (const BinaryReader& reader) {
    PuppetKeyframe keyframe;
    keyframe.position = { reader.nextFloat (), reader.nextFloat (), reader.nextFloat () };
    keyframe.rotation = { reader.nextFloat (), reader.nextFloat (), reader.nextFloat () };
    keyframe.scale = { reader.nextFloat (), reader.nextFloat (), reader.nextFloat () };
    // the loader turns the euler angles into a quaternion right away, same order as the matrices
    keyframe.orientation = glm::angleAxis (keyframe.rotation.z, glm::vec3 (0.0f, 0.0f, 1.0f))
	* glm::angleAxis (keyframe.rotation.y, glm::vec3 (0.0f, 1.0f, 0.0f))
	* glm::angleAxis (keyframe.rotation.x, glm::vec3 (1.0f, 0.0f, 0.0f));

    return keyframe;
}

// the byte count, then a keyframe per sample: false when the count is not what the clip's length says
bool readKeyframeTrack (const BinaryReader& reader, uint32_t sampleCount, std::vector<PuppetKeyframe>& track) {
    if (reader.nextUInt32 () != sampleCount * 9 * sizeof (float)) {
	return false;
    }

    track.reserve (sampleCount);

    for (uint32_t sample = 0; sample < sampleCount; sample++) {
	track.push_back (readPuppetKeyframe (reader));
    }

    return true;
}

bool readFloatTrack (const BinaryReader& reader, uint32_t sampleCount, std::vector<float>& track) {
    if (reader.nextUInt32 () != sampleCount * sizeof (float)) {
	return false;
    }

    track.resize (sampleCount);

    for (float& sample : track) {
	sample = reader.nextFloat ();
    }

    return true;
}

void readBoneTracks (
    const BinaryReader& reader, PuppetAnimationClip& clip, uint32_t boneCount, uint32_t sampleCount, bool& valid
) {
    clip.boneTracks.resize (boneCount);
    clip.boneAnimated.assign (boneCount, true);
    clip.boneFlags.assign (boneCount, 0);

    for (uint32_t boneIndex = 0; boneIndex < boneCount && valid; boneIndex++) {
	// bit 0 keeps the bone out of this clip, the blend masks it (2.8.42)
	clip.boneFlags[boneIndex] = reader.nextUInt32 ();
	clip.boneAnimated[boneIndex] = (clip.boneFlags[boneIndex] & 1) == 0;

	if (!readKeyframeTrack (reader, sampleCount, clip.boneTracks[boneIndex])) {
	    valid = false;
	}
    }
}

// MDLA v2: the extra records' tracks and the constraint (blend rule) weight tracks
void readExtraTracks (
    const BinaryReader& reader, PuppetAnimationClip& clip, const PuppetBoneSet& rig, uint32_t sampleCount, bool& valid
) {
    clip.extraTracks.resize (rig.extraCount);
    clip.extraAnimated.assign (rig.extraCount, true);

    for (uint32_t extra = 0; extra < rig.extraCount && valid; extra++) {
	clip.extraAnimated[extra] = (reader.nextUInt32 () & 1) == 0;

	if (!readKeyframeTrack (reader, sampleCount, clip.extraTracks[extra])) {
	    valid = false;
	}
    }

    clip.constraintTracks.resize (rig.constraintCount);
    clip.constraintFlags.assign (rig.constraintCount, 0);

    for (uint32_t constraint = 0; constraint < rig.constraintCount && valid; constraint++) {
	clip.constraintFlags[constraint] = reader.nextUInt32 ();

	if (!readFloatTrack (reader, sampleCount, clip.constraintTracks[constraint])) {
	    valid = false;
	}
    }
}

// MDLA v3: g_BlendMap tracks (clip +216) and the bone alpha tracks (clip +240)
void readBlendTracks (
    const BinaryReader& reader, PuppetAnimationClip& clip, uint32_t boneCount, uint32_t sampleCount, bool& valid
) {
    const uint32_t blendTracks = reader.nextUInt32 ();

    if (!reader.fits (blendTracks, 2 * sizeof (uint32_t))) {
	valid = false;
	return;
    }

    clip.blendTracks.resize (blendTracks);

    for (uint32_t track = 0; track < blendTracks; track++) {
	reader.skipUInt32 ();

	if (reader.nextUInt32 () != sampleCount * sizeof (float)) {
	    valid = false;
	    break;
	}

	clip.blendTracks[track].resize (sampleCount);

	for (float& sample : clip.blendTracks[track]) {
	    sample = reader.nextFloat ();
	}
    }

    if (valid && reader.next () != 0) {
	clip.boneAlphaTracks.resize (boneCount);

	for (uint32_t boneIndex = 0; boneIndex < boneCount; boneIndex++) {
	    reader.skipUInt32 ();

	    if (!readFloatTrack (reader, sampleCount, clip.boneAlphaTracks[boneIndex])) {
		valid = false;
		break;
	    }
	}

	if (!valid) {
	    clip.boneAlphaTracks.clear ();
	}
    }
}

// MDLA v4: per mesh morph weight tracks: a u32 whose bit 0 enables them, a u32, a u16 count and per track the target
// and its samples
void readMorphTracks (
    const BinaryReader& reader, PuppetAnimationClip& clip, uint32_t meshCount, uint32_t sampleCount, bool& valid
) {
    clip.morphTracks.resize (meshCount);

    for (uint32_t mesh = 0; mesh < meshCount && valid; mesh++) {
	if ((reader.nextUInt32 () & 1) == 0) {
	    continue;
	}

	auto& meshTracks = clip.morphTracks[mesh];
	meshTracks.enabled = true;
	reader.skipUInt32 ();
	uint16_t count = 0;
	reader.next (reinterpret_cast<char*> (&count), sizeof (count));

	for (uint16_t i = 0; i < count; i++) {
	    PuppetAnimationClip::MorphTrack track;
	    reader.next (reinterpret_cast<char*> (&track.target), sizeof (track.target));

	    if (!readFloatTrack (reader, sampleCount, track.samples)) {
		valid = false;
		break;
	    }

	    meshTracks.tracks.push_back (std::move (track));
	}
    }
}

// MDLA v6: a flag byte and one float track per bone, the bones' draw order offsets (clip +264)
void readDrawOrderTracks (
    const BinaryReader& reader, PuppetAnimationClip& clip, uint32_t boneCount, uint32_t sampleCount, bool& valid
) {
    clip.drawOrderTracks.resize (boneCount);

    for (uint32_t boneIndex = 0; boneIndex < boneCount; boneIndex++) {
	reader.skipUInt32 ();

	if (!readFloatTrack (reader, sampleCount, clip.drawOrderTracks[boneIndex])) {
	    valid = false;
	    break;
	}
    }

    if (!valid) {
	clip.drawOrderTracks.clear ();
    }
}

// flag 1: a record that plays a clip loaded before this one
void readRootMotion (
    const BinaryReader& reader, PuppetAnimationClip& clip, const std::vector<PuppetAnimationClip>& clips,
    const PuppetBoneSet& rig, uint32_t flags
) {
    PuppetAnimationClip::RootMotion record;
    reader.next (reinterpret_cast<char*> (&record.clip), sizeof (record.clip));
    record.frameStart = reader.nextUInt32 ();
    record.frameEnd = reader.nextUInt32 ();
    record.startOffset = reader.nextUInt32 ();
    record.bone = static_cast<int> (reader.nextUInt32 ());

    // the clip it plays has to come before it; WE stops loading the file otherwise
    if (record.clip >= clips.size ()) {
	sLog.error ("Animation clip ", clip.name, " refers to clip ", record.clip, " which isn't loaded yet");
	return;
    }

    // with root motion the loader samples the root bone at the first and the last frame: the ones the
    // record names in the clip it plays, or with 0x400 frame 0 and the end of this clip's own samples
    if ((flags & 0x1F800) != 0) {
	const bool own = (flags & 0x400) != 0;
	const PuppetAnimationClip& source = own ? clip : clips[record.clip];
	const uint32_t first = own ? 0 : record.frameStart;
	const uint32_t last = own ? puppetSampleCount (clip) - 1 : record.frameEnd;

	record.frames.first = samplePuppetBoneChain (rig.bones, source, record.bone, first, first, 0.0f);
	record.frames.inverseFirst = glm::inverse (glm::mat3 (record.frames.first));
	record.frames.last = samplePuppetBoneChain (rig.bones, source, record.bone, last, last, 0.0f);
    }

    clip.rootMotion = record;
}

void readClipEvents (const BinaryReader& reader, PuppetAnimationClip& clip) {
    const uint32_t eventCount = reader.nextUInt32 ();

    for (uint32_t i = 0; i < eventCount && reader.base ().good (); i++) {
	PuppetClipEvent event;
	event.time = reader.nextFloat ();
	event.payload = reader.nextNullTerminatedString ();
	clip.events.push_back (std::move (event));
    }
}

// MDLA v7 (WE 2.9), after the events: typed blocks (type, a u32, byte size, data), none of them is played here
bool skipClipBlocks (const BinaryReader& reader) {
    const uint32_t blocks = reader.nextUInt32 ();

    if (!reader.fits (blocks, 3 * sizeof (uint32_t))) {
	return false;
    }

    for (uint32_t block = 0; block < blocks; block++) {
	reader.skipUInt32 ();
	reader.skipUInt32 ();
	const uint32_t bytes = reader.nextUInt32 ();

	if (bytes > reader.remaining ()) {
	    return false;
	}

	reader.base ().seekg (bytes, std::ios::cur);
    }

    return true;
}

// the tracks of one clip, `version` of the section deciding which of them follow the bone tracks; false once a
// track does not match the layout
bool readClipBody (
    const BinaryReader& reader, PuppetAnimationClip& clip, const std::vector<PuppetAnimationClip>& clips,
    const PuppetBoneSet& rig, int version, uint32_t flags, uint32_t boneCount, uint32_t meshCount
) {
    const uint32_t sampleCount = puppetSampleCount (clip.frameCount, flags);
    bool valid = true;

    readBoneTracks (reader, clip, boneCount, sampleCount, valid);

    if (version >= 2) {
	readExtraTracks (reader, clip, rig, sampleCount, valid);
    }

    if (version >= 3 && valid) {
	readBlendTracks (reader, clip, boneCount, sampleCount, valid);
    }

    if (version >= 4 && valid && reader.next () != 0) {
	readMorphTracks (reader, clip, meshCount, sampleCount, valid);
    }

    if (version >= 5 && valid) {
	for (int axis = 0; axis < 3; axis++) {
	    clip.boundsMin[axis] = reader.nextFloat ();
	}
	for (int axis = 0; axis < 3; axis++) {
	    clip.boundsMax[axis] = reader.nextFloat ();
	}
    }

    if (version >= 6 && valid && reader.next () != 0) {
	readDrawOrderTracks (reader, clip, boneCount, sampleCount, valid);
    }

    clip.flags = flags;

    if ((flags & 1) && valid) {
	readRootMotion (reader, clip, clips, rig, flags);
    }

    if (valid) {
	readClipEvents (reader, clip);
    }

    if (version >= 7 && valid) {
	valid = skipClipBlocks (reader);
    }

    return valid;
}

// Parses every baked animation clip out of the MDLA section (see docs/rendering/MDL_FILES.md), laid out like
// 2.8.42 reads it. Only the bone tracks are used, everything after them is skipped by its size.
std::vector<PuppetAnimationClip> parsePuppetAnimationClips (
    const BinaryReader& reader, size_t mdlaOffset, uint32_t expectedBoneCount, const PuppetBoneSet& rig,
    uint32_t meshCount
) {
    reader.base ().seekg (static_cast<std::streamoff> (mdlaOffset), std::ios::beg);

    char header[10] = {};
    reader.next (header, sizeof (header) - 1);
    const int version = static_cast<int> (std::strtol (header + 4, nullptr, 10));

    const uint32_t sectionEnd = reader.nextUInt32 ();
    const uint32_t clipCount = reader.nextUInt32 ();

    constexpr uint32_t maxPlausibleClipCount = 4096;
    if (clipCount > maxPlausibleClipCount) {
	sLog.error ("Puppet animation clip count (", clipCount, ") looks implausible, skipping animation entirely");
	return {};
    }

    std::vector<PuppetAnimationClip> clips;
    clips.reserve (clipCount);

    for (uint32_t clipIndex = 0; clipIndex < clipCount; clipIndex++) {
	PuppetAnimationClip clip;
	reader.next (reinterpret_cast<char*> (&clip.id), sizeof (clip.id));
	clip.name = reader.nextNullTerminatedString ();
	clip.mode = reader.nextNullTerminatedString ();
	clip.fps = reader.nextFloat ();
	clip.frameCount = reader.nextUInt32 ();
	// 4 and 8 only mean something from v7 on (WE 2.9 masks them off below)
	const uint32_t flags = reader.nextUInt32 () & (version >= 7 ? ~0u : ~PuppetClipNoEndSample);
	const uint32_t boneCount = reader.nextUInt32 ();

	// the loader takes the clip's own bone count and compares it with nothing: a clip may name
	// fewer bones than the rig has (the last two clips of koopa_troopa name none), the bones past its tracks are
	// left alone
	constexpr uint32_t maxPlausibleFrameCount = 100000;
	if (clip.frameCount > maxPlausibleFrameCount || boneCount > expectedBoneCount) {
	    sLog.error (
		"Puppet animation clip ", clipIndex, " has an implausible frame/bone count (frames=", clip.frameCount,
		", bones=", boneCount, ", expected ", expectedBoneCount, "), stopping here"
	    );
	    break;
	}

	const bool valid = readClipBody (reader, clip, clips, rig, version, flags, boneCount, meshCount);

	if (!valid || !reader.base ().good ()) {
	    reader.base ().clear ();
	    sLog.error ("Puppet animation clip ", clip.name, " doesn't match the MDLA layout, stopping here");
	    if (!valid) {
		break;
	    }
	}

	clips.push_back (std::move (clip));
    }

    // v7 puts records after the clips that nothing here reads, the section's end skips them
    if (version < 7 && clips.size () == clipCount && static_cast<size_t> (reader.base ().tellg ()) != sectionEnd) {
	sLog.error (
	    "Puppet MDLA clips end at ", static_cast<size_t> (reader.base ().tellg ()), " but the section ends at ",
	    sectionEnd
	);
    }

    return clips;
}

glm::vec3 lerp (const glm::vec3& a, const glm::vec3& b, float alpha) { return a + (b - a) * alpha; }

// glm::slerp as WE's sample code has it inlined: the shorter way round, plain lerp once the angle gets tiny
glm::quat slerp (const glm::quat& a, glm::quat b, float alpha) {
    float cosine = glm::dot (a, b);

    if (cosine < 0.0f) {
	b = -b;
	cosine = -cosine;
    }

    if (cosine > 1.0f - std::numeric_limits<float>::epsilon ()) {
	return a * (1.0f - alpha) + b * alpha;
    }

    const float angle = std::acos (cosine);
    return (a * std::sin ((1.0f - alpha) * angle) + b * std::sin (alpha * angle)) / std::sin (angle);
}
}

glm::mat4 WallpaperEngine::Render::Objects::samplePuppetBoneChain (
    const std::vector<PuppetBone>& bones, const PuppetAnimationClip& clip, int bone, uint32_t frame0, uint32_t frame1,
    float alpha
) {
    // WE: the bone's local matrices up the parent chain, translate * rotate
    // without the scale, the rotation slerped
    glm::mat4 result (1.0f);

    for (size_t depth = 0; bone >= 0 && static_cast<size_t> (bone) < bones.size () && depth < bones.size (); depth++) {
	if (static_cast<size_t> (bone) >= clip.boneTracks.size ()) {
	    break;
	}

	const auto& track = clip.boneTracks[bone];

	if (frame0 >= track.size () || frame1 >= track.size ()) {
	    break;
	}

	const glm::vec3 position = track[frame0].position * (1.0f - alpha) + track[frame1].position * alpha;
	const glm::quat orientation = slerp (track[frame0].orientation, track[frame1].orientation, alpha);

	result = glm::translate (glm::mat4 (1.0f), position) * glm::mat4_cast (orientation) * result;
	bone = bones[bone].parent;
    }

    return result;
}

void PuppetRig::clear () { *this = PuppetRig (); }

void PuppetRig::load (const std::vector<char>& data, size_t sections, uint32_t meshCount, const std::string& name) {
    this->clear ();

    const auto mdlsOffset = findMdlSection (data, sections, "MDLS");

    if (!mdlsOffset.has_value ()) {
	throw std::runtime_error ("the file has no skeleton");
    }

    auto buffer = std::make_unique<char[]> (data.size ());
    std::copy (data.begin (), data.end (), buffer.get ());
    const BinaryReader reader (std::make_shared<MemoryStream> (std::move (buffer), data.size ()));

    auto boneSet = parsePuppetBones (reader, *mdlsOffset);

    const size_t bindBoneCount = boneSet.bones.size ();
    std::vector<int> bindParents (bindBoneCount);
    std::vector<glm::mat4> bindLocals (bindBoneCount);
    for (size_t i = 0; i < boneSet.bones.size (); i++) {
	bindParents[i] = boneSet.bones[i].parent;
	bindLocals[i] = boneSet.bones[i].bindLocal;
    }

    const std::vector<glm::mat4> worldBind = composeBoneWorldTransforms (bindParents, bindLocals);
    for (size_t i = 0; i < boneSet.bones.size (); i++) {
	boneSet.bones[i].inverseBindWorld = glm::inverse (worldBind[i]);
    }

    this->bones = std::move (boneSet.bones);
    this->boneDrawOrder = std::move (boneSet.drawOrder);
    this->boneHitOrder = std::move (boneSet.hitOrder);
    this->boneModel = worldBind;
    this->bindModel = worldBind;
    this->extras = boneSet.extras;
    this->ik = std::move (boneSet.ik);
    this->hasIK = !this->ik.chains.empty ();
    this->extraModel.resize (this->extras.size ());
    for (size_t i = 0; i < this->extras.size (); i++) {
	this->extraModel[i] = this->extras[i].restLocal;
    }
    this->physicsState.assign (this->bones.size (), {});
    this->ropeJoints.assign (this->bones.size (), {});
    this->constraintWeights.assign (boneSet.constraintCount, 0.0f);
    this->hasPhysics
	= std::ranges::any_of (this->bones, [] (const PuppetBone& bone) { return bone.physics.simulated (); });
    this->hasRestPose
	= std::ranges::any_of (this->bones, [] (const PuppetBone& bone) { return bone.restLocal != bone.bindLocal; });

    // WE walks the sections after the meshes in whatever order they come: every one is "TAGnnnn\0" and the
    // absolute offset of the next one, an empty tag or the end of the file ends it. MDAT holds attachment points, MDMP
    // morph targets (read by the model), MDLA the clips
    size_t offset = sections;
    std::set<size_t> visited;

    while (offset + 13 <= data.size () && data[offset] != 0 && visited.insert (offset).second) {
	const std::string tag (data.data () + offset, 4);
	uint32_t next = 0;
	std::memcpy (&next, data.data () + offset + 9, sizeof (next));

	if (tag == "MDAT") {
	    auto attachmentSet
		= parsePuppetAttachmentPoints (reader, offset, static_cast<uint32_t> (this->bones.size ()));
	    this->attachmentPoints = std::move (attachmentSet.points);
	} else if (tag == "MDMP") {
	    this->morphSection = offset;
	} else if (tag == "MDLE" && std::string_view (data.data () + offset, 8) == "MDLE0002") {
	    const size_t matrices = offset + 17;
	    if (matrices + this->bones.size () * 64 <= data.size ()) {
		this->layerImageBindLocal.resize (this->bones.size ());
		for (size_t bone = 0; bone < this->bones.size (); bone++) {
		    float m[16];
		    std::memcpy (m, data.data () + matrices + bone * 64, sizeof (m));
		    this->layerImageBindLocal[bone] = glm::mat4 (
			m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14],
			m[15]
		    );
		}
	    }
	} else if (tag == "MDLA") {
	    this->clips = parsePuppetAnimationClips (
		reader, offset, static_cast<uint32_t> (this->bones.size ()), boneSet, meshCount
	    );
	}

	if (next <= offset) {
	    sLog.error ("Section ", tag, " of ", name, " doesn't point past itself, the sections after it are skipped");
	    break;
	}

	offset = next;
    }

    if (!this->attachmentPoints.empty ()) {
	std::string names;
	for (const auto& point : this->attachmentPoints) {
	    names += (names.empty () ? "" : ", ") + point.name;
	}
	sLog.out ("Found ", this->attachmentPoints.size (), " attachment point(s) on ", name, ": ", names);
    }
}

void PuppetRig::addSceneLayers (const std::vector<ImageAnimationLayerUniquePtr>& sceneLayers) {
    // a layer plays the clip whose id is its "animation" value, layers without a match are dropped (2.8.42); layer and
    // clip names don't have to agree (3521337568's "j" plays "动画 1")
    for (size_t index = 0; index < sceneLayers.size (); index++) {
	this->addLayer (*sceneLayers[index], nullptr, index, false);
    }

    this->nextLayerSerial = sceneLayers.size ();

    for (const auto& active : this->layers) {
	sLog.out (
	    "Playing animation ", active.clip.name, " (", active.clip.mode, ", ", active.clip.fps, " fps, ",
	    active.clip.frameCount, " frames)"
	);
    }
}

std::vector<glm::mat4> PuppetRig::skinMatrices () const {
    std::vector<glm::mat4> skin (this->bones.size ());

    for (size_t i = 0; i < this->bones.size (); i++) {
	skin[i]
	    = (i < this->boneModel.size () ? this->boneModel[i] : glm::mat4 (1.0f)) * this->bones[i].inverseBindWorld;
    }

    return skin;
}

bool PuppetRig::clipBounds (glm::vec3& min, glm::vec3& max) const {
    glm::vec3 lower (std::numeric_limits<float>::max ());
    glm::vec3 upper (-std::numeric_limits<float>::max ());
    bool found = false;

    for (const auto& layer : this->layers) {
	if (layer.layer == nullptr || !layer.layer->visible->value->getBool ()) {
	    continue;
	}

	found = found || layer.clip.boundsMax.x > layer.clip.boundsMin.x;
	lower = glm::min (lower, layer.clip.boundsMin);
	upper = glm::max (upper, layer.clip.boundsMax);
    }

    if (found) {
	min = lower;
	max = upper;
    }

    return found;
}

PuppetActiveAnimation* PuppetRig::findLayer (size_t serial) {
    const auto it = std::ranges::find (this->layers, serial, &PuppetActiveAnimation::serial);

    return it == this->layers.end () ? nullptr : &*it;
}

// the layer plays the clip whose id is its "animation", without one it isn't created. autosort puts it
// after the last non-additive layer, "index" at that position (never past the last one), otherwise it goes last
bool PuppetRig::addLayer (
    const ImageAnimationLayer& layer, ImageAnimationLayerUniquePtr owned, size_t serial, bool autoRemove
) {
    if (!layer.animation) {
	return false;
    }

    const auto id = static_cast<uint64_t> (layer.animation->value->getInt ());
    const auto match = std::ranges::find (this->clips, id, &PuppetAnimationClip::id);

    if (match == this->clips.end ()) {
	return false;
    }

    // "mirror" sets flag 1, "single" flag 2, anything else loops; starts at 0, playing
    uint32_t flags = 0;
    if (strcasecmp (match->mode.c_str (), "mirror") == 0) {
	flags |= PuppetClockMirror;
    } else if (strcasecmp (match->mode.c_str (), "single") == 0) {
	flags |= PuppetClockSingle;
    }

    PuppetActiveAnimation entry {
	.clip = *match,
	.layer = &layer,
	.ownedLayer = std::move (owned),
	.serial = serial,
	.blendIn = layer.blendIn,
	// only a clip that stops on its end fades out
	.blendOut = layer.blendOut && (flags & PuppetClockSingle) != 0,
	.additive = layer.additive,
	.blendTime = layer.blendTime,
	.autoRemove = autoRemove,
	.flags = flags,
    };

    auto& list = this->layers;
    auto position = list.end ();

    if (layer.autosort) {
	position = std::find_if (list.rbegin (), list.rend (), [] (const PuppetActiveAnimation& other) {
		       return !other.additive;
		   }).base ();
    } else if (layer.index.has_value () && !list.empty ()) {
	const auto index = std::clamp<int64_t> (*layer.index, 0, static_cast<int64_t> (list.size ()) - 1);
	position = list.begin () + index;
    }

    list.insert (position, std::move (entry));
    return true;
}

size_t PuppetRig::getLayerCount () const { return this->layers.size (); }

std::optional<size_t> PuppetRig::getLayerAt (int64_t index) const {
    if (index < 0 || index >= static_cast<int64_t> (this->layers.size ())) {
	return std::nullopt;
    }

    return this->layers[static_cast<size_t> (index)].serial;
}

std::optional<size_t> PuppetRig::findLayerByName (const std::string& name) const {
    // WE keeps the last layer with that name
    std::optional<size_t> result = std::nullopt;

    if (name.empty ()) {
	return result;
    }

    for (const auto& layer : this->layers) {
	if (layer.layer->name == name) {
	    result = layer.serial;
	}
    }

    return result;
}

// a config without blendin/blendout fades both ways. A clip name looks the clip up by name and puts its
// id into the config, an object is the layer JSON itself with the config's keys written over it
std::optional<size_t> PuppetRig::createLayer (
    const Data::JSON::JSON& animation, const Data::JSON::JSON& config, bool autoRemove, const Project& project
) {
    if (this->clips.empty ()) {
	return std::nullopt;
    }

    auto settings = config.is_object () ? config : Data::JSON::JSON::object ();

    if (!settings.contains ("blendin")) {
	settings["blendin"] = true;
    }
    if (!settings.contains ("blendout")) {
	settings["blendout"] = true;
    }

    Data::JSON::JSON layerJson;

    if (animation.is_string ()) {
	const auto name = animation.get<std::string> ();
	const auto clip = std::ranges::find (this->clips, name, &PuppetAnimationClip::name);

	if (name.empty () || clip == this->clips.end () || clip->id == 0) {
	    return std::nullopt;
	}

	layerJson = std::move (settings);
	layerJson["animation"] = clip->id;
    } else if (animation.is_object ()) {
	layerJson = animation;

	for (const auto& [key, value] : settings.items ()) {
	    layerJson[key] = value;
	}
    } else {
	return std::nullopt;
    }

    if (!layerJson.contains ("animation") || !layerJson["animation"].is_number ()) {
	return std::nullopt;
    }

    const size_t serial = this->nextLayerSerial++;

    // WE hands out a fresh id when the config has none
    if (!layerJson.contains ("id") || !layerJson["id"].is_number ()) {
	layerJson["id"] = static_cast<int> (serial);
    }

    ImageAnimationLayerUniquePtr owned;

    try {
	owned = ObjectParser::parseAnimationLayer (layerJson, project);
    } catch (const std::exception& ex) {
	sLog.error ("createAnimationLayer: invalid layer config: ", ex.what ());
	return std::nullopt;
    }

    const auto& layer = *owned;

    if (!this->addLayer (layer, std::move (owned), serial, autoRemove)) {
	return std::nullopt;
    }

    return serial;
}

bool PuppetRig::destroyLayersByName (const std::string& name) {
    if (name.empty ()) {
	return false;
    }

    return this->removeLayers ([&name] (const PuppetActiveAnimation& layer) { return layer.layer->name == name; }) > 0;
}

bool PuppetRig::destroyLayer (size_t serial) {
    return this->removeLayers ([serial] (const PuppetActiveAnimation& layer) { return layer.serial == serial; }) > 0;
}

// after the pose: a layer that ended runs its ended callbacks, a playSingleAnimation one is removed
std::vector<std::string> PuppetRig::takeFiredEvents () { return std::exchange (this->firedEvents, {}); }

void PuppetRig::finishEndedLayers (const std::function<void (size_t)>& dispatch) {
    std::vector<size_t> ended;

    for (const auto& layer : this->layers) {
	if (layer.ended) {
	    ended.push_back (layer.serial);
	}
    }

    // callbacks may create or destroy layers, so layers are looked up again by serial
    for (const size_t serial : ended) {
	dispatch (serial);
    }

    this->removeLayers ([&ended] (const PuppetActiveAnimation& layer) {
	return layer.autoRemove && std::ranges::find (ended, layer.serial) != ended.end ();
    });
}

size_t PuppetRig::removeLayers (const std::function<bool (const PuppetActiveAnimation&)>& predicate) {
    const auto removed = std::ranges::stable_partition (this->layers, std::not_fn (predicate));
    const auto count = static_cast<size_t> (std::ranges::distance (removed));

    for (auto& layer : removed) {
	if (layer.ownedLayer != nullptr) {
	    this->removedLayers.push_back (std::move (layer));
	}
    }

    const auto firstRemoved = removed.begin ();
    this->layers.erase (firstRemoved, this->layers.end ());
    return count;
}

std::vector<glm::mat4> PuppetRig::layerImageBindModel () const {
    const bool own = this->layerImageBindLocal.size () == this->bones.size ();
    std::vector<glm::mat4> result (this->bones.size (), glm::mat4 (1.0f));

    // a parent listed later is still unset, WE reads it uninitialised
    for (size_t i = 0; i < this->bones.size (); i++) {
	const glm::mat4& local = own ? this->layerImageBindLocal[i] : this->bones[i].bindLocal;
	const int parent = this->bones[i].parent;
	result[i] = parent >= 0 && static_cast<size_t> (parent) < result.size () ? result[parent] * local : local;
    }

    return result;
}

std::vector<PuppetActiveAnimation> PuppetRig::takeRemovedLayers () { return std::exchange (this->removedLayers, {}); }

void PuppetRig::updateMorphWeights (const std::vector<PuppetLayerSample>& samples) {
    // every mesh's weights start at zero each frame, then the layers apply theirs in order. A layer at
    // full weight sets them (a weight of about 0 switches the target off), additive ones add theirs kept between
    // the two values, the others blend towards theirs and clamp to 0..1. Layers at zero weight are skipped
    for (auto& mesh : this->morphWeights) {
	mesh.active = 0;
	std::ranges::fill (mesh.weights, 0.0f);
    }

    constexpr float epsilon = 1.1920929e-7f;

    for (const auto& sample : samples) {
	if (WallpaperEngine::Data::Utils::isZero (sample.weight)) {
	    continue;
	}

	const bool direct = WallpaperEngine::Data::Utils::sameFloat (sample.weight, 1.0f) && !sample.additive;
	const auto& meshes = sample.clip->morphTracks;

	if (this->morphWeights.size () < meshes.size ()) {
	    this->morphWeights.resize (meshes.size ());
	}

	for (size_t mesh = 0; mesh < meshes.size (); mesh++) {
	    if (!meshes[mesh].enabled) {
		continue;
	    }

	    auto& state = this->morphWeights[mesh];

	    for (const auto& track : meshes[mesh].tracks) {
		if (track.target >= 64 || track.samples.size () <= sample.frame1) {
		    continue;
		}

		if (state.weights.size () <= track.target) {
		    state.weights.resize (track.target + 1, 0.0f);
		}

		const float value = (1.0f - sample.alpha) * track.samples[sample.frame0]
		    + sample.alpha * track.samples[sample.frame1];
		const uint64_t bit = uint64_t (1) << track.target;
		float& weight = state.weights[track.target];

		if (direct) {
		    if (std::abs (value) < epsilon) {
			state.active &= ~bit;
		    } else {
			state.active |= bit;
			weight = value;
		    }
		} else if (sample.additive) {
		    if (std::abs (value) >= epsilon) {
			const float added = value * sample.weight;
			state.active |= bit;
			weight = std::clamp (weight + added, std::min (weight, added), std::max (weight, added));
		    }
		} else {
		    if (std::abs (value) >= epsilon) {
			state.active |= bit;
		    }

		    weight = (1.0f - sample.weight) * weight + sample.weight * value;

		    if (this->morphBlendClamped) {
			weight = std::clamp (weight, 0.0f, 1.0f);
		    }
		}
	    }
	}
    }
}

namespace {
// q and -q are the same rotation, blends take the one on the same side
glm::quat nlerp (const glm::quat& a, glm::quat b, const float t) {
    if (glm::dot (a, b) < 0.0f) {
	b = -b;
    }
    return glm::normalize (a * (1.0f - t) + b * t);
}
}

struct PuppetRig::PoseChannel {
    std::vector<glm::vec3> positions;
    std::vector<glm::vec3> scales;
    std::vector<glm::quat> orientations;
    std::vector<glm::quat> restOrientations;

    template <typename Items>
    explicit PoseChannel (const Items& items) :
	positions (items.size ()), scales (items.size ()), orientations (items.size ()),
	restOrientations (items.size ()) {
	for (size_t i = 0; i < items.size (); i++) {
	    const glm::mat4& rest = items[i].restLocal;
	    this->positions[i] = glm::vec3 (rest[3]);
	    this->scales[i] = glm::vec3 (
		glm::length (glm::vec3 (rest[0])), glm::length (glm::vec3 (rest[1])), glm::length (glm::vec3 (rest[2]))
	    );
	    this->restOrientations[i] = glm::normalize (
		glm::quat_cast (
		    glm::mat3 (
			glm::vec3 (rest[0]) / this->scales[i].x, glm::vec3 (rest[1]) / this->scales[i].y,
			glm::vec3 (rest[2]) / this->scales[i].z
		    )
		)
	    );
	    this->orientations[i] = this->restOrientations[i];
	}
    }

    // one layer's clip samples: blended towards or added as the difference from rest
    template <typename Items, typename Tracks, typename Animated>
    void blend (const PuppetLayerSample& sample, const Items& items, const Tracks& tracks, const Animated& animated) {
	for (size_t i = 0; i < items.size (); i++) {
	    if (i >= tracks.size () || tracks[i].size () <= sample.frame1 || (i < animated.size () && !animated[i])) {
		continue;
	    }

	    const auto& from = tracks[i][sample.frame0];
	    const auto& to = tracks[i][sample.frame1];
	    const glm::vec3 samplePosition = lerp (from.position, to.position, sample.alpha);
	    const glm::vec3 sampleScale = lerp (from.scale, to.scale, sample.alpha);
	    const glm::quat sampleOrientation = nlerp (from.orientation, to.orientation, sample.alpha);
	    const float weight = sample.weight;

	    if (sample.additive) {
		const glm::mat4& rest = items[i].restLocal;
		const glm::vec3 restPosition (rest[3]);
		const glm::vec3 restScale (
		    glm::length (glm::vec3 (rest[0])), glm::length (glm::vec3 (rest[1])),
		    glm::length (glm::vec3 (rest[2]))
		);
		this->positions[i] += (samplePosition - restPosition) * weight;
		this->scales[i] += (sampleScale - restScale) * weight;
		const glm::quat delta = glm::conjugate (this->restOrientations[i]) * sampleOrientation;
		this->orientations[i]
		    = this->orientations[i] * nlerp (glm::quat (1.0f, 0.0f, 0.0f, 0.0f), delta, weight);
	    } else {
		this->positions[i] = this->positions[i] * (1.0f - weight) + samplePosition * weight;
		this->scales[i] = this->scales[i] * (1.0f - weight) + sampleScale * weight;
		this->orientations[i] = nlerp (this->orientations[i], sampleOrientation, weight);
	    }
	}
    }
};

std::vector<PuppetLayerSample> PuppetRig::blendLayers (
    const float dt, PoseChannel& boneChannel, PoseChannel& extraChannel, PuppetRootMotionHost* host
) {
    std::vector<PuppetLayerSample> samples;

    for (size_t index = 0; index < this->layers.size (); index++) {
	auto& candidate = this->layers[index];
	candidate.ended = false;

	if (candidate.layer == nullptr || !candidate.layer->visible->value->getBool ()) {
	    continue;
	}

	const auto& clip = candidate.clip;
	if (clip.fps <= 0.0f || clip.frameCount == 0) {
	    continue;
	}

	const float frameTime = puppetFrameTime (clip);
	const float duration = puppetDuration (clip);

	const uint32_t previousFlags = candidate.flags;
	const float previousTime = candidate.time;
	stepPuppetClock (candidate, duration, dt * candidate.layer->rate->value->getFloat (), &this->firedEvents);

	// a layer ends when a single clip stops, a mirror turns around or a loop wraps, unless it was paused, stopped
	// or moved by setFrame() since the last step
	if ((previousFlags & (PuppetClockFrameSet | PuppetClockPaused | PuppetClockStopped)) == 0) {
	    if ((candidate.flags & PuppetClockSingle) != 0) {
		candidate.ended = (candidate.flags & PuppetClockStopped) != 0;
	    } else if ((candidate.flags & PuppetClockMirror) != 0) {
		candidate.ended = (previousFlags & PuppetClockBackwards) != (candidate.flags & PuppetClockBackwards);
	    } else {
		candidate.ended = previousTime > candidate.time;
	    }
	}
	candidate.flags &= ~PuppetClockFrameSet;

	const float time = candidate.time;

	const int lastFrame = static_cast<int> (clip.frameCount) - 1;
	const int frame0 = std::clamp (static_cast<int> (time / frameTime), 0, lastFrame);
	PuppetLayerSample sample { .clip = &clip,
				   .frame0 = static_cast<uint32_t> (frame0),
				   .frame1 = puppetNextSample (clip, static_cast<uint32_t> (frame0)),
				   .alpha = std::fmod (time, frameTime) / frameTime,
				   .weight = puppetLayerWeight (candidate, duration),
				   .additive = candidate.additive };

	// models only: a clip with flags & 1 and without 0x400 plays the frames of the clip its record
	// names, from frameStart on
	if (host != nullptr && (clip.flags & 0x401) == 1 && clip.rootMotion.has_value ()
	    && clip.rootMotion->clip < this->clips.size ()) {
	    sample.clip = &this->clips[clip.rootMotion->clip];
	    sample.frame0 += clip.rootMotion->frameStart;
	    sample.frame1 += clip.rootMotion->frameStart;
	}

	samples.push_back (sample);

	if (WallpaperEngine::Data::Utils::isZero (sample.weight)) {
	    candidate.rootMotion.started = false;
	    continue;
	}

	boneChannel.blend (sample, this->bones, sample.clip->boneTracks, sample.clip->boneAnimated);
	extraChannel.blend (sample, this->extras, sample.clip->extraTracks, sample.clip->extraAnimated);

	if (host == nullptr || !host->rootMotionEnabled () || (clip.flags & 0x1F800) == 0
	    || !clip.rootMotion.has_value ()) {
	    candidate.rootMotion.started = false;
	    continue;
	}

	float rest = 1.0f;

	for (size_t above = index + 1; above < this->layers.size (); above++) {
	    auto& layer = this->layers[above];

	    if (layer.layer == nullptr || !layer.layer->visible->value->getBool () || layer.additive) {
		continue;
	    }

	    const float aboveDuration = layer.clip.fps > 0.0f ? puppetDuration (layer.clip) : 0.0f;
	    rest *= 1.0f - puppetLayerWeight (layer, aboveDuration);
	}

	if (rest > 0.0001f) {
	    this->applyRootMotion (candidate, sample, boneChannel.positions, boneChannel.orientations, rest, *host);
	}

	candidate.rootMotion.started = true;
	candidate.rootMotion.time = candidate.time;
    }

    return samples;
}

void PuppetRig::updatePose (
    const glm::mat4& objectWorld, const float time, const float frameStep, PuppetRootMotionHost* host
) {
    if (this->bones.empty ()) {
	return;
    }

    // WE's layer blend (2.8.42, models): bones start at the MDLS rest pose, each visible
    // layer steps its clock (dt * rate) and blends towards its clip's sample or adds its difference
    // from rest when additive; bones flagged off in a clip keep what they have
    const float dt = this->clockTime < 0.0f ? 0.0f : std::max (time - this->clockTime, 0.0f);
    this->clockTime = time;

    const size_t count = this->bones.size ();
    const size_t extraCount = this->extras.size ();
    // extras (P+576/P+584)
    PoseChannel boneChannel (this->bones);
    PoseChannel extraChannel (this->extras);

    const auto samples = this->blendLayers (dt, boneChannel, extraChannel, host);

    this->poseAnimated
	= !samples.empty () || this->hasPhysics || this->poseScripted || this->hasRestPose || this->hasIK;

    // no scale
    for (size_t i = 0; i < extraCount; i++) {
	this->extraModel[i] = glm::translate (glm::mat4 (1.0f), extraChannel.positions[i])
	    * glm::mat4_cast (extraChannel.orientations[i]);
    }

    std::vector<int> animatedParents (count);
    std::vector<glm::mat4> animatedLocals (count);

    for (size_t i = 0; i < count; i++) {
	animatedParents[i] = this->bones[i].parent;

	// no animation layer playing, physics runs on the rest pose like WE
	if (samples.empty ()) {
	    animatedLocals[i] = this->bones[i].restLocal;
	    continue;
	}

	animatedLocals[i] = glm::translate (glm::mat4 (1.0f), boneChannel.positions[i])
	    * glm::mat4_cast (boneChannel.orientations[i]) * glm::scale (glm::mat4 (1.0f), boneChannel.scales[i]);
    }

    // root motion may have moved the object, WE takes the world matrix again for the bones
    this->composePose (
	animatedParents, animatedLocals, host != nullptr ? host->rootMotionWorld () : objectWorld, frameStep
    );
    this->updateMorphWeights (samples);
    this->updateDrawOrder (samples);
    this->updateBoneAlpha (samples);
    this->updateBlendMap (samples);
    this->updateConstraintWeights (samples);
}

void PuppetRig::updateConstraintWeights (const std::vector<PuppetLayerSample>& samples) {
    // puppet +592 persists across frames, zeroed only by a first layer that isn't a full weight set
    for (size_t layer = 0; layer < samples.size (); layer++) {
	const auto& sample = samples[layer];
	const auto& tracks = sample.clip->constraintTracks;
	const bool direct = WallpaperEngine::Data::Utils::sameFloat (sample.weight, 1.0f) && !sample.additive;

	if (layer == 0 && !direct) {
	    std::ranges::fill (this->constraintWeights, 0.0f);
	}

	for (size_t track = 0; track < tracks.size () && track < this->constraintWeights.size (); track++) {
	    if ((sample.clip->constraintFlags[track] & 1) != 0 || sample.frame1 >= tracks[track].size ()) {
		continue;
	    }

	    const float value
		= (1.0f - sample.alpha) * tracks[track][sample.frame0] + sample.alpha * tracks[track][sample.frame1];
	    float& current = this->constraintWeights[track];

	    if (direct) {
		current = value;
	    } else if (!sample.additive) {
		current = (1.0f - sample.weight) * current + sample.weight * value;
	    } else {
		current += value * sample.weight;
	    }
	}
    }
}

void PuppetRig::updateBlendMap (const std::vector<PuppetLayerSample>& samples) {
    // instance +848 persists across frames: set, lerp or add per layer
    for (const auto& sample : samples) {
	const auto& tracks = sample.clip->blendTracks;
	const bool direct = WallpaperEngine::Data::Utils::sameFloat (sample.weight, 1.0f) && !sample.additive;

	for (size_t track = 0; track < tracks.size () && track < this->blendMap.size (); track++) {
	    if (sample.frame1 >= tracks[track].size ()) {
		continue;
	    }

	    const float value
		= (1.0f - sample.alpha) * tracks[track][sample.frame0] + sample.alpha * tracks[track][sample.frame1];
	    float& current = this->blendMap[track];

	    if (direct) {
		current = value;
	    } else if (!sample.additive) {
		current = (1.0f - sample.weight) * current + sample.weight * value;
	    } else {
		current += value * sample.weight;
	    }
	}
    }
}

void PuppetRig::updateBoneAlpha (const std::vector<PuppetLayerSample>& samples) {
    if (!this->boneAlphaEnabled) {
	return;
    }

    // starts at 1 every frame; additive layers move by (value - 1) * weight, bones with (flags & 3) == 1 are skipped
    this->boneAlpha.assign (this->bones.size (), 1.0f);

    for (const auto& sample : samples) {
	const auto& tracks = sample.clip->boneAlphaTracks;
	const bool direct = WallpaperEngine::Data::Utils::sameFloat (sample.weight, 1.0f) && !sample.additive;

	for (size_t bone = 0; bone < tracks.size () && bone < this->boneAlpha.size (); bone++) {
	    if (bone < sample.clip->boneFlags.size () && (sample.clip->boneFlags[bone] & 3) == 1) {
		continue;
	    }

	    if (sample.frame1 >= tracks[bone].size ()) {
		continue;
	    }

	    const float value
		= (1.0f - sample.alpha) * tracks[bone][sample.frame0] + sample.alpha * tracks[bone][sample.frame1];
	    float& alpha = this->boneAlpha[bone];

	    if (direct) {
		alpha = value;
	    } else if (!sample.additive) {
		alpha = (1.0f - sample.weight) * alpha + sample.weight * value;
	    } else {
		alpha = std::clamp (
		    alpha + (value - 1.0f) * sample.weight, std::min (alpha, value), std::max (alpha, value)
		);
	    }
	}
    }
}

void PuppetRig::updateDrawOrder (const std::vector<PuppetLayerSample>& samples) {
    this->drawOrderTouched = false;

    if (!this->drawOrderEnabled) {
	return;
    }

    // every frame starts from the MDLS orders; a layer at full weight sets its clip's value for the frame it is on
    // (no interpolation), a blended one lerps towards it by its weight, an additive one moves by (value - MDLS
    // order) * weight without passing the value
    this->drawOrder.assign (this->bones.size (), 0.0f);

    for (size_t bone = 0; bone < this->bones.size () && bone < this->boneDrawOrder.size (); bone++) {
	this->drawOrder[bone] = static_cast<float> (this->boneDrawOrder[bone]);
    }

    for (const auto& sample : samples) {
	const auto& tracks = sample.clip->drawOrderTracks;
	const bool direct = WallpaperEngine::Data::Utils::sameFloat (sample.weight, 1.0f) && !sample.additive;

	for (size_t bone = 0; bone < tracks.size () && bone < this->drawOrder.size (); bone++) {
	    if (bone < sample.clip->boneFlags.size () && (sample.clip->boneFlags[bone] & 3) == 1) {
		continue;
	    }

	    if (sample.frame0 >= tracks[bone].size ()) {
		continue;
	    }

	    const float value = tracks[bone][sample.frame0];
	    float& order = this->drawOrder[bone];

	    if (direct) {
		order = value;
	    } else if (!sample.additive) {
		order = (1.0f - sample.weight) * order + sample.weight * value;
	    } else {
		const float rest
		    = bone < this->boneDrawOrder.size () ? static_cast<float> (this->boneDrawOrder[bone]) : 0.0f;
		order = std::clamp (
		    order + (value - rest) * sample.weight, std::min (order, value), std::max (order, value)
		);
	    }

	    this->drawOrderTouched = true;
	}
    }
}

void PuppetRig::applyRootMotion (
    PuppetActiveAnimation& layer, const PuppetLayerSample& sample, std::vector<glm::vec3>& positions,
    std::vector<glm::quat>& orientations, const float rest, PuppetRootMotionHost& host
) const {
    const auto& clip = layer.clip;
    const auto& record = *clip.rootMotion;

    if (record.bone < 0 || static_cast<size_t> (record.bone) >= this->bones.size ()) {
	return;
    }

    // the root bone from the clip that is playing, and when the layer starts what it counts from: the record's start
    // offset (frame 0 with 0x400), the first frame without one
    const auto& source = *sample.clip;
    const glm::mat4 current
	= samplePuppetBoneChain (this->bones, source, record.bone, sample.frame0, sample.frame1, sample.alpha);
    glm::mat4 start = record.frames.first;

    if (!layer.rootMotion.started && record.startOffset != 0) {
	const uint32_t frame = (clip.flags & 0x400) != 0 ? 0 : record.startOffset + record.frameStart;
	start = samplePuppetBoneChain (this->bones, source, record.bone, frame, frame, 0.0f);
    }

    const auto step = stepPuppetRootMotion (
	clip.flags, record.frames, current, start, layer.time, sample.weight, rest, glm::mat3 (host.rootMotionWorld ()),
	layer.rootMotion, positions[record.bone], orientations[record.bone]
    );

    if (step.moves) {
	host.rootMotionMove (step.offset);
    }

    if (step.turns) {
	host.rootMotionTurn (turnPuppetRootMotion (host.rootMotionAngles (), step.yaw));
    }
}

void PuppetRig::composePose (
    const std::vector<int>& parents, const std::vector<glm::mat4>& locals, const glm::mat4& objectWorld,
    const float frameStep
) {
    const size_t count = parents.size ();
    const float dt = std::max (frameStep, 0.0f);

    // WE swaps the current and previous scene matrices first, so whatever a script wrote into the current
    // ones last frame is what the physics compares against
    const bool hasPrevious = this->boneScene.size () == count;
    if (hasPrevious) {
	this->physicsPreviousScene = this->boneScene;
    }

    // WE runs the physics on the bones' scene transforms (object world * bone)
    const glm::mat4& object = objectWorld;
    const float objectScale = (glm::length (glm::vec3 (object[0])) + glm::length (glm::vec3 (object[1]))
			       + glm::length (glm::vec3 (object[2])))
	/ 3.0f;

    // model matrices (P+712) persist across frames like WE, the solver starts from last frame
    std::vector<glm::mat4> model = this->boneModel.size () == count ? this->boneModel : this->bindModel;
    model.resize (count, glm::mat4 (1.0f));
    std::vector<glm::mat4> scene (count);
    std::vector<glm::mat4> local = locals;
    std::vector<uint8_t> resolved (count, 0);
    std::vector<int> ikParents (count);
    std::vector<PuppetBoneIK> ikSettings (count);

    for (size_t i = 0; i < count; i++) {
	ikParents[i] = this->bones[i].parent;
	ikSettings[i] = this->bones[i].ik;
    }

    const auto resolve = [&] (const auto& self, size_t index) -> void {
	if (resolved[index] != 0) {
	    return;
	}

	resolved[index] = 1;
	const int parent = parents[index];
	const bool parented = parent >= 0 && static_cast<size_t> (parent) < count;

	if (parented && resolved[parent] != 1) {
	    self (self, static_cast<size_t> (parent));
	}

	// posed by the solver
	if ((this->bones[index].type & 2) && this->bones[index].chain < 0) {
	    scene[index] = object * model[index];
	    local[index] = parented ? glm::inverse (model[parent]) * model[index] : model[index];
	    resolved[index] = 2;
	    return;
	}

	model[index] = parented ? model[parent] * locals[index] : locals[index];

	for (const auto& rule : this->bones[index].rules) {
	    if (rule.target < count) {
		const float weight
		    = rule.weight < this->constraintWeights.size () ? this->constraintWeights[rule.weight] : 0.0f;
		model[index] = blendPuppetTransform (model[index], model[rule.target], weight);
	    }
	}

	scene[index] = object * model[index];
	const auto& physics = this->bones[index].physics;

	// the first frame has nothing to compare against and only records where the bones are
	if (physics.simulated () && hasPrevious) {
	    model[index] = model[index]
		* stepPuppetBonePhysics (
			       physics, this->physicsState[index], scene[index], this->physicsPreviousScene[index], dt,
			       objectScale
		);
	    scene[index] = object * model[index];
	}

	if (const int chain = this->bones[index].chain;
	    chain >= 0 && static_cast<size_t> (chain) < this->ik.chains.size ()) {
	    const auto& solved = this->ik.chains[chain];
	    const bool rope = std::ranges::any_of (solved.links, [] (const PuppetIKLink& link) {
		return std::ranges::any_of (link.entries, [] (const PuppetIKEntry& entry) {
		    return (entry.flags & 4) != 0;
		});
	    });

	    applyPuppetChainConstraints (this->ik, solved, this->constraintWeights, model, this->extraModel);

	    if (rope) {
		stepPuppetRopeChain (
		    this->ik, solved, ikSettings, model, this->extraModel, object, this->ropeJoints,
		    this->ropeEnvironment, dt
		);
	    }

	    solvePuppetIKChain (
		this->ik, solved, ikParents, ikSettings, model, this->extraModel, this->bindModel, object,
		this->ropeJoints
	    );
	}

	resolved[index] = 2;
    };

    for (size_t i = 0; i < count; i++) {
	resolve (resolve, i);
    }

    this->boneLocal = std::move (local);
    this->boneModel = std::move (model);
    this->boneScene = std::move (scene);
}

bool PuppetRig::hasPose () const { return !this->bones.empty () && this->boneScene.size () == this->bones.size (); }

int PuppetRig::findBone (const std::string& name) const {
    for (size_t i = 0; i < this->bones.size (); i++) {
	if (this->bones[i].name == name) {
	    return static_cast<int> (i);
	}
    }

    return -1;
}

int PuppetRig::findAttachment (const std::string& name) const {
    const auto point = std::ranges::find (this->attachmentPoints, name, &PuppetAttachmentPoint::name);

    return point == this->attachmentPoints.end () ? -1 : static_cast<int> (point - this->attachmentPoints.begin ());
}

std::optional<glm::mat4> PuppetRig::attachmentMatrix (int index) const {
    if (index < 0 || static_cast<size_t> (index) >= this->attachmentPoints.size ()) {
	return std::nullopt;
    }

    const auto& point = this->attachmentPoints[index];

    if (point.boneIndex < 0 || static_cast<size_t> (point.boneIndex) >= this->boneModel.size ()) {
	return std::nullopt;
    }

    return this->boneModel[point.boneIndex] * point.localTransform;
}

const glm::mat4& PuppetRig::getBoneTransform (int bone) const { return this->boneScene[bone]; }

namespace {
// no t >= 0 check
bool lineHitsBox (const glm::vec3& origin, const glm::vec3& direction, const glm::vec3& extents, float& enter) {
    float leave = std::numeric_limits<float>::max ();
    enter = std::numeric_limits<float>::lowest ();

    for (int axis = 0; axis < 3; axis++) {
	const float a = (extents[axis] - origin[axis]) / direction[axis];
	const float b = (-extents[axis] - origin[axis]) / direction[axis];

	enter = std::max (enter, std::min (a, b));
	leave = std::min (leave, std::max (a, b));
    }

    return leave >= enter;
}
}

std::string PuppetRig::hitBoxName (int bone) const {
    return this->bones[bone].name.empty () ? std::to_string (bone) : this->bones[bone].name;
}

std::optional<std::string> PuppetRig::imageHitBox (const glm::vec3& origin, const glm::vec3& direction) const {
    if (!this->hasPose () || this->boneHitOrder.empty () || !this->bones.front ().hasCapsule) {
	return std::nullopt;
    }

    for (int bone : std::views::reverse (this->boneHitOrder)) {
	const glm::mat4 toBox = glm::inverse (this->boneScene[bone] * this->bones[bone].capsule);
	const glm::vec3 localOrigin = toBox * glm::vec4 (origin, 1.0f);
	const glm::vec3 localDirection = glm::normalize (glm::vec3 (toBox * glm::vec4 (direction, 0.0f)));
	float enter;

	if (lineHitsBox (localOrigin, localDirection, this->bones[bone].capsuleExtents, enter)) {
	    return this->hitBoxName (bone);
	}
    }

    return std::nullopt;
}

std::optional<std::string> PuppetRig::modelHitBox (
    const glm::vec3& origin, const glm::vec3& direction, const glm::mat4& objectWorld, glm::vec3& local
) const {
    if (this->bones.empty () || !this->bones.front ().hasCapsule || this->boneModel.size () != this->bones.size ()) {
	return std::nullopt;
    }

    std::optional<std::string> name;
    float nearest = std::numeric_limits<float>::max ();

    for (size_t bone = 0; bone < this->bones.size (); bone++) {
	const glm::mat4 toBox = glm::inverse (objectWorld * this->boneModel[bone] * this->bones[bone].capsule);
	const glm::vec3 localOrigin = toBox * glm::vec4 (origin, 1.0f);
	const glm::vec3 localDirection = glm::normalize (glm::vec3 (toBox * glm::vec4 (direction, 0.0f)));
	float enter;

	if (lineHitsBox (localOrigin, localDirection, this->bones[bone].capsuleExtents, enter) && enter < nearest) {
	    nearest = enter;
	    local = localOrigin + localDirection * enter;
	    name = this->hitBoxName (static_cast<int> (bone));
	}
    }

    return name;
}

void PuppetRig::setBoneTransform (int bone, const glm::mat4& transform, const glm::mat4& objectWorld) {
    // only this bone, its children keep their matrices until the next update
    this->boneScene[bone] = transform;
    this->boneModel[bone] = glm::inverse (objectWorld) * transform;
    this->poseScripted = true;
    this->poseAnimated = true;
}

const glm::mat4& PuppetRig::getLocalBoneTransform (int bone) const { return this->boneLocal[bone]; }

void PuppetRig::setLocalBoneTransform (int bone, const glm::mat4& transform, const glm::mat4& objectWorld) {
    this->boneLocal[bone] = transform;

    // the bone and every later bone whose parent was touched, in index order
    const glm::mat4& object = objectWorld;
    std::set<int> touched;

    const int count = static_cast<int> (this->bones.size ());

    for (int index = bone; index < count; index++) {
	const int parent = this->bones[index].parent;

	if (index != bone && !touched.contains (parent)) {
	    continue;
	}

	touched.insert (index);
	this->boneModel[index]
	    = parent < 0 || parent >= count ? this->boneLocal[index] : this->boneModel[parent] * this->boneLocal[index];
	this->boneScene[index] = object * this->boneModel[index];
    }

    this->poseScripted = true;
    this->poseAnimated = true;
}

void PuppetRig::applyBonePhysicsImpulse (int bone, const glm::vec3& directional, const glm::vec3& angularDegrees) {
    if (bone >= 0 && static_cast<size_t> (bone) < this->physicsState.size ()) {
	applyPuppetBoneImpulse (this->physicsState[bone], directional, angularDegrees);
    }
}

void PuppetRig::resetBonePhysics (int bone) {
    // rope joints included
    if (bone >= 0 && static_cast<size_t> (bone) < this->physicsState.size ()) {
	this->physicsState[bone] = {};
    }

    if (bone >= 0 && static_cast<size_t> (bone) < this->ropeJoints.size ()) {
	this->ropeJoints[bone] = {};
    }
}
