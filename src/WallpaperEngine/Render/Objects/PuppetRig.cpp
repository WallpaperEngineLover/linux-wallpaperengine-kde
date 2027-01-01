#include "PuppetRig.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <ranges>
#include <set>
#include <stdexcept>
#include <string_view>
#include <strings.h>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <nlohmann/json.hpp>

#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Parsers/ObjectParser.h"
#include "WallpaperEngine/Data/Utils/BinaryReader.h"
#include "WallpaperEngine/Data/Utils/FloatCompare.h"
#include "WallpaperEngine/Data/Utils/MemoryStream.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Maths.h"
#include "WallpaperEngine/Render/Objects/PuppetMeshFile.h"
#include "WallpaperEngine/Render/Utils/RandomSeed.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render::Objects;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Data::Parsers;
using namespace WallpaperEngine::Data::Utils;

// WE 2.9 fires a clip's events by ranges: forwards in file order, backwards from the last time down with events of
// one time kept in file order. An event on the clip's end frame counts as at the duration
void WallpaperEngine::Render::Objects::firePuppetClipEvents (
    const PuppetAnimationClip& clip, float frameTime, float duration, float from, float to, bool backwards,
    bool withStart, bool withEnd, std::vector<std::string>& fired
) {
    const auto& events = clip.events;
    const float end = static_cast<float> (clip.frameCount) * frameTime;
    const auto at
	= [&events, end, duration] (size_t index) { return events[index].time == end ? duration : events[index].time; };

    if (!backwards) {
	for (size_t index = 0; index < events.size (); index++) {
	    const float time = at (index);

	    if ((withStart ? time >= from : time > from) && (withEnd ? to >= time : to > time)) {
		fired.push_back (events[index].payload);
	    }
	}

	return;
    }

    for (size_t last = events.size (); last > 0;) {
	size_t first = last - 1;
	const float time = at (first);

	while (first > 0 && at (first - 1) == time) {
	    first--;
	}

	if ((withStart ? from >= time : from > time) && (withEnd ? time >= to : time > to)) {
	    for (size_t index = first; index < last; index++) {
		fired.push_back (events[index].payload);
	    }
	}

	last = first;
    }
}

PuppetClockStep WallpaperEngine::Render::Objects::stepPuppetClock (
    PuppetActiveAnimation& clock, const float frameTime, const float duration, float delta,
    std::vector<std::string>* fired
) {
    PuppetClockStep step { .from = clock.time, .to = clock.time };

    if ((clock.flags & (PuppetClockPaused | PuppetClockStopped)) != 0 || duration <= 0.0f || delta == 0.0f) {
	return step;
    }

    if (clock.time > duration && clock.time == static_cast<float> (clock.clip.frameCount) * frameTime) {
	clock.time = duration;
    }

    step.from = step.to = clock.time;

    const bool wasBackwards = (clock.flags & PuppetClockBackwards) != 0;
    const bool mirror = (clock.flags & PuppetClockSingle) == 0 && (clock.flags & PuppetClockMirror) != 0;
    const float start = clock.time;

    if (wasBackwards) {
	delta = -delta;
    }

    step.delta = delta;

    const float time = delta + start;

    if ((clock.flags & PuppetClockSingle) != 0) {
	step.done = delta <= 0.0f ? !(time > 0.0f) : !(time < duration);
	clock.time = std::max (0.0f, std::min (time, duration));
	step.to = clock.time;
	step.delta = clock.time - start;

	if (step.done) {
	    clock.flags |= PuppetClockStopped;
	}

	if (fired != nullptr && !clock.clip.events.empty () && (step.delta != 0.0f || step.done)) {
	    firePuppetClipEvents (
		clock.clip, frameTime, duration, step.from, step.to, step.delta < 0.0f, true, step.done, *fired
	    );
	}

	return step;
    }

    if (time == start) {
	step.delta = 0.0f;
	return step;
    }

    clock.time = time;

    const bool backwards = delta < 0.0f;

    if (time <= 0.0f || time >= duration) {
	float rest = std::fmod (time, duration);
	const float turns = std::round ((time - rest) / duration);

	if (rest == 0.0f) {
	    rest = 0.0f;
	}

	const float whole = turns - (rest < 0.0f ? 1.0f : 0.0f);
	float startTurn = backwards ? (start > 0.0f ? 1.0f : 0.0f) : (start == duration ? 1.0f : 0.0f);

	if (start < 0.0f || start > duration) {
	    float startRest = std::fmod (start, duration);
	    const float startTurns = std::round ((start - startRest) / duration);

	    if (startRest == 0.0f) {
		startRest = 0.0f;
	    }

	    startTurn = startTurns + (backwards ? (startRest > 0.0f ? 1.0f : 0.0f) : (startRest < 0.0f ? -1.0f : 0.0f));
	}

	if (backwards) {
	    step.done = startTurn > (rest > 0.0f ? 1.0f : 0.0f) + turns;
	    step.laps = -whole;
	} else {
	    step.done = whole > startTurn;
	    step.laps = whole;
	}

	if (mirror) {
	    if (!backwards && rest == 0.0f) {
		step.laps -= 1.0f;
	    }

	    float position = std::fabs (rest);
	    const bool odd = std::fmod (turns, 2.0f) != 0.0f;

	    if (odd) {
		position = duration - position;
	    }

	    clock.time = position;

	    if (position != duration && (position == 0.0f || wasBackwards == ((time < 0.0f) != odd))) {
		clock.flags &= ~PuppetClockBackwards;
	    } else {
		clock.flags |= PuppetClockBackwards;
	    }
	} else {
	    if (rest < 0.0f) {
		rest += duration;
	    }

	    clock.time = rest;
	    step.wholeLaps = whole;
	}
    }

    step.to = clock.time;

    if (fired == nullptr || clock.clip.events.empty () || (step.delta == 0.0f && !step.done)
	|| !(step.from >= 0.0f && duration >= step.from)) {
	return step;
    }

    float from = step.from;
    bool reverse = step.delta < 0.0f;
    bool withStart = true;

    // a script may set any rate, a frame of a huge one passes the clip's end millions of times
    const int laps = step.laps > 0.0f ? static_cast<int> (std::ceil (std::min (step.laps, 256.0f))) : 0;

    for (int lap = 0; lap < laps; lap++) {
	const float end = reverse ? 0.0f : duration;

	firePuppetClipEvents (clock.clip, frameTime, duration, from, end, reverse, withStart, true, *fired);

	if (mirror) {
	    from = end;
	    reverse = !reverse;
	    withStart = false;
	} else {
	    from = reverse ? duration : 0.0f;
	    withStart = true;
	}
    }

    if (from != step.to) {
	firePuppetClipEvents (clock.clip, frameTime, duration, from, step.to, reverse, withStart, false, *fired);
    }

    return step;
}

namespace {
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

template <typename T> T nextValue (const BinaryReader& reader) {
    T value {};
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
    const auto groups = nextValue<uint16_t> (reader);
    ik.lengths.resize (groups);
    for (float& length : ik.lengths) {
	length = reader.nextFloat ();
    }
    ik.childDirections.resize (groups);
    for (uint16_t i = 0; i < groups && reader.base ().good (); i++) {
	const auto children = nextValue<uint16_t> (reader);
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
    const auto entries = nextValue<uint16_t> (reader);
    for (uint16_t k = 0; k < entries && reader.base ().good (); k++) {
	PuppetIKEntry entry;
	entry.endBone = reader.nextUInt32 ();
	entry.flags = reader.nextUInt32 ();
	entry.length = reader.nextFloat ();
	entry.minReach = reader.nextFloat ();
	entry.bones.resize (nextValue<uint16_t> (reader));
	for (int& bone : entry.bones) {
	    bone = reader.nextInt ();
	}
	link.entries.push_back (std::move (entry));
    }

    return link;
}

// IK chains (P+272)
void readPuppetIKChains (const BinaryReader& reader, PuppetIKRig& ik) {
    const auto chains = nextValue<uint16_t> (reader);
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
	const auto links = nextValue<uint16_t> (reader);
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

    const auto extraCount = nextValue<uint16_t> (reader);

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
    // the count comes from the file's header, every mesh has at least its flags here
    if (!reader.fits (meshCount, sizeof (uint32_t))) {
	valid = false;
	return;
    }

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
    const BinaryReader& reader, PuppetAnimationClip& clip, const std::vector<PuppetAnimationClip>& clips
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

    clip.rootMotion = record;
}

// with root motion the loader samples the root bone at the first and the last frame, once the clip's parent tables are
// known: the frames the record names in the clip it plays, else (0x400, or no record) 0 and frameCount of the clip
// itself; past the samples a looping clip wraps to 0 and a holding one stays on its last (2.9.72 `sub_1402B8C40`)
void measureRootMotion (
    PuppetAnimationClip& clip, const std::vector<PuppetAnimationClip>& clips, const PuppetBoneSet& rig
) {
    auto& record = *clip.rootMotion;
    const bool other = (clip.flags & 0x401) == 1;
    const auto& source = other ? clips[record.clip] : clip;
    const auto sample = [&] (const uint32_t wanted) {
	const uint32_t frame = puppetSampleAt (source, wanted);
	return samplePuppetBoneChain (rig.bones, source, record.bone, frame, frame, 0.0f);
    };

    record.frames.first = sample (other ? record.frameStart : 0);
    record.frames.inverseFirst = glm::inverse (glm::mat3 (record.frames.first));
    record.frames.last = sample (other ? record.frameEnd : clip.frameCount);
}

// WE 2.9: root motion flags without a record (an OpenSpace clip): the root bone, measured on the clip itself
void readOwnRootMotion (
    const BinaryReader& reader, PuppetAnimationClip& clip, uint16_t index, const PuppetBoneSet& rig, bool& valid
) {
    PuppetAnimationClip::RootMotion record;
    record.clip = index;
    record.bone = static_cast<int> (reader.nextUInt32 ());

    if (record.bone < 0 || static_cast<size_t> (record.bone) >= rig.bones.size ()) {
	valid = false;
	return;
    }

    clip.rootMotion = record;
}

void readClipEvents (const BinaryReader& reader, PuppetAnimationClip& clip) {
    const uint32_t eventCount = reader.nextUInt32 ();

    for (uint32_t i = 0; i < eventCount && reader.base ().good (); i++) {
	const float time = reader.nextFloat ();
	clip.addEvent (time, reader.nextNullTerminatedString ());
    }
}

// types 1 and 3: u32 group count, per group its index and a u16 choice per sample
bool readMeshSelections (
    const BinaryReader& reader, uint32_t bytes, uint32_t sampleCount,
    std::vector<PuppetAnimationClip::MeshSelectionTrack>& tracks
) {
    if (bytes < sizeof (uint32_t)) {
	return false;
    }

    const uint32_t groups = reader.nextUInt32 ();
    const uint64_t each = sizeof (uint32_t) + uint64_t { sampleCount } * sizeof (uint16_t);

    if (each * groups != bytes - sizeof (uint32_t)) {
	return false;
    }

    for (uint32_t group = 0; group < groups; group++) {
	PuppetAnimationClip::MeshSelectionTrack track;
	track.group = reader.nextUInt32 ();
	track.choices.resize (sampleCount);

	for (auto& choice : track.choices) {
	    choice = nextValue<uint16_t> (reader);
	}

	tracks.push_back (std::move (track));
    }

    return true;
}

// type 2: u16 table count, a u16 table per sample, then per table each bone's parent (0xFFFF none) and an order of
// the bones that puts parents first; WE (2.9.50 model loader) stops the process on anything else
bool readParentTables (
    const BinaryReader& reader, uint32_t bytes, uint32_t sampleCount, uint32_t boneCount, PuppetAnimationClip& clip
) {
    if (bytes % 2 != 0 || boneCount == 0) {
	return false;
    }

    std::vector<uint16_t> data (bytes / 2);
    reader.next (reinterpret_cast<char*> (data.data ()), bytes);

    const uint64_t tables = data.empty () ? 0 : data[0];

    if (tables == 0 || data.size () != uint64_t { sampleCount } + ((2 * tables * boneCount) | 1)) {
	return false;
    }

    std::vector<uint16_t> ofSample (data.begin () + 1, data.begin () + 1 + sampleCount);

    if (std::ranges::any_of (ofSample, [&] (const uint16_t table) { return table >= tables; })) {
	return false;
    }

    std::vector<std::vector<int>> parents (tables, std::vector<int> (boneCount, -1));

    for (uint64_t table = 0; table < tables; table++) {
	const size_t at = 1 + sampleCount + table * 2 * boneCount;
	std::vector<bool> placed (boneCount, false);

	for (uint32_t bone = 0; bone < boneCount; bone++) {
	    const uint16_t parent = data[at + bone];

	    if (parent != 0xFFFF) {
		parents[table][bone] = parent;
	    }
	}

	for (uint32_t step = 0; step < boneCount; step++) {
	    const uint16_t bone = data[at + boneCount + step];

	    if (bone >= boneCount || placed[bone]) {
		return false;
	    }

	    const int parent = parents[table][bone];

	    if (parent != -1 && (parent >= static_cast<int> (boneCount) || !placed[parent])) {
		return false;
	    }

	    placed[bone] = true;
	}
    }

    clip.parentTableOfSample = std::move (ofSample);
    clip.parentTables = std::move (parents);
    return true;
}

// MDLA v7 (WE 2.9), after the events: typed blocks (type, a u32, byte size, data); type 1 holds the appearance
// choices of a model's meshes, 3 those of an image puppet's parts, 2 the parents of each sample
bool readClipBlocks (const BinaryReader& reader, uint32_t sampleCount, uint32_t boneCount, PuppetAnimationClip& clip) {
    const uint32_t blocks = reader.nextUInt32 ();

    if (!reader.fits (blocks, 3 * sizeof (uint32_t))) {
	return false;
    }

    for (uint32_t block = 0; block < blocks; block++) {
	const uint32_t type = reader.nextUInt32 ();
	reader.skipUInt32 ();
	const uint32_t bytes = reader.nextUInt32 ();

	if (bytes > reader.remaining ()) {
	    return false;
	}

	if (type == 1 || type == 3) {
	    if (!readMeshSelections (
		    reader, bytes, sampleCount, type == 1 ? clip.meshSelections : clip.partSelections
		)) {
		return false;
	    }

	    continue;
	}

	if (type == 2) {
	    if (!readParentTables (reader, bytes, sampleCount, boneCount, clip)) {
		return false;
	    }

	    continue;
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
	readRootMotion (reader, clip, clips);
    } else if ((flags & 0x1F800) != 0 && valid) {
	readOwnRootMotion (reader, clip, static_cast<uint16_t> (clips.size ()), rig, valid);
    }

    if (valid) {
	readClipEvents (reader, clip);
    }

    if (version >= 7 && valid) {
	valid = readClipBlocks (reader, sampleCount, boneCount, clip);
    }

    if (valid && (flags & 0x1F800) != 0 && clip.rootMotion.has_value ()) {
	measureRootMotion (clip, clips, rig);
    }

    return valid;
}

// every count is checked against what is left like WE's loader does, a record is at least its fixed bytes
bool readStateMachine (const BinaryReader& reader, PuppetStateMachine& machine) {
    machine.id = nextValue<uint64_t> (reader);
    machine.name = reader.nextNullTerminatedString ();
    machine.defaultTarget = nextValue<int32_t> (reader);
    const uint32_t targetCount = reader.nextUInt32 ();
    const uint32_t stateCount = reader.nextUInt32 ();
    const auto transitionCount = nextValue<uint16_t> (reader);

    if (!reader.fits (targetCount, 13) || !reader.fits (stateCount, 37) || !reader.fits (transitionCount, 37)) {
	return false;
    }

    machine.targets.resize (targetCount);
    for (auto& target : machine.targets) {
	target.id = nextValue<uint64_t> (reader);
	target.name = reader.nextNullTerminatedString ();
	target.entryState = nextValue<int32_t> (reader);
    }

    std::vector<std::pair<uint8_t, uint8_t>> eventCounts;
    machine.states.resize (stateCount);
    for (auto& state : machine.states) {
	state.id = nextValue<uint64_t> (reader);
	state.name = reader.nextNullTerminatedString ();
	state.source = nextValue<int32_t> (reader);
	state.playbackRate = reader.nextFloat ();
	state.minimumAdditionalRepetitions = reader.nextUInt32 ();
	state.maximumAdditionalRepetitions = reader.nextUInt32 ();
	state.flags = reader.nextUInt32 ();
	state.firstTransition = nextValue<uint16_t> (reader);
	state.transitionCount = nextValue<uint16_t> (reader);
	nextValue<uint16_t> (reader); // the first event, they are read in order
	const auto entry = static_cast<uint8_t> (reader.next ());
	const auto exit = static_cast<uint8_t> (reader.next ());
	eventCounts.emplace_back (entry, exit);
    }

    machine.transitions.resize (transitionCount);
    for (auto& transition : machine.transitions) {
	transition.id = nextValue<uint64_t> (reader);
	transition.target = nextValue<int32_t> (reader);
	transition.destination = reader.nextUInt32 ();
	transition.blendDuration = reader.nextFloat ();
	transition.weight = reader.nextFloat ();
	transition.flags = reader.nextUInt32 ();
	transition.destinationOffset = reader.nextFloat ();
	transition.exitOffset = reader.nextFloat ();
	transition.exitMarker = reader.nextNullTerminatedString ();
    }

    // the event strings follow all the states, per state its entry events and then its exit events
    for (size_t index = 0; index < machine.states.size (); index++) {
	auto& state = machine.states[index];
	for (uint8_t event = 0; event < eventCounts[index].first; event++) {
	    state.entryEvents.push_back (reader.nextNullTerminatedString ());
	}
	for (uint8_t event = 0; event < eventCounts[index].second; event++) {
	    state.exitEvents.push_back (reader.nextNullTerminatedString ());
	}
    }

    return reader.base ().good ();
}

bool readBlendAnimation (const BinaryReader& reader, PuppetBlendAnimation& blend) {
    blend.id = nextValue<uint64_t> (reader);
    blend.name = reader.nextNullTerminatedString ();
    blend.type = static_cast<PuppetBlendAnimation::Type> (nextValue<int32_t> (reader));
    blend.parameterX = nextValue<int32_t> (reader);
    blend.parameterY = nextValue<int32_t> (reader);
    const uint32_t sampleCount = reader.nextUInt32 ();
    blend.referenceSample = reader.nextUInt32 ();
    const uint32_t triangleCount = reader.nextUInt32 ();
    const uint32_t outlineCount = reader.nextUInt32 ();

    if (!reader.fits (static_cast<uint64_t> (sampleCount) + triangleCount, 12) || !reader.fits (outlineCount, 8)) {
	return false;
    }

    blend.samples.resize (sampleCount);
    for (auto& sample : blend.samples) {
	sample.clip = reader.nextUInt32 ();
	sample.x = reader.nextFloat ();
	sample.y = reader.nextFloat ();
    }

    blend.triangles.resize (triangleCount);
    for (auto& triangle : blend.triangles) {
	for (auto& corner : triangle) {
	    corner = reader.nextUInt32 ();
	}
    }

    blend.outline.resize (outlineCount);
    for (auto& edge : blend.outline) {
	edge[0] = reader.nextUInt32 ();
	edge[1] = reader.nextUInt32 ();
    }

    return reader.base ().good ();
}

bool readAnimationGraph (const BinaryReader& reader, PuppetAnimationGraph& graph) {
    const uint32_t machineCount = reader.nextUInt32 ();
    if (!reader.fits (machineCount, 4)) {
	return false;
    }

    graph.machines.resize (machineCount);
    for (auto& machine : graph.machines) {
	if (!readStateMachine (reader, machine)) {
	    return false;
	}
    }

    const uint32_t parameterCount = reader.nextUInt32 ();
    if (!reader.fits (parameterCount, 21)) {
	return false;
    }

    graph.parameters.resize (parameterCount);
    for (auto& parameter : graph.parameters) {
	parameter.id = nextValue<uint64_t> (reader);
	parameter.name = reader.nextNullTerminatedString ();
	parameter.defaultValue = reader.nextFloat ();
	parameter.minimum = reader.nextFloat ();
	parameter.maximum = reader.nextFloat ();
    }

    const uint32_t blendCount = reader.nextUInt32 ();
    if (!reader.fits (blendCount, 37)) {
	return false;
    }

    graph.blendAnimations.resize (blendCount);
    for (auto& blend : graph.blendAnimations) {
	if (!readBlendAnimation (reader, blend)) {
	    return false;
	}
    }

    return reader.base ().good ();
}

// Parses every baked animation clip out of the MDLA section (see docs/rendering/MDL_FILES.md), laid out like
// 2.8.42 reads it. Only the bone tracks are used, everything after them is skipped by its size.
std::vector<PuppetAnimationClip> parsePuppetAnimationClips (
    const BinaryReader& reader, size_t mdlaOffset, uint32_t expectedBoneCount, const PuppetBoneSet& rig,
    uint32_t meshCount, PuppetAnimationGraph& graph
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
	const bool whole = valid && reader.base ().good ();

	if (!whole) {
	    reader.base ().clear ();
	    sLog.error ("Puppet animation clip ", clip.name, " doesn't match the MDLA layout, stopping here");
	}

	if (valid) {
	    clips.push_back (std::move (clip));
	}

	if (!whole) {
	    break;
	}
    }

    if (version >= 7 && clips.size () == clipCount && !readAnimationGraph (reader, graph)) {
	reader.base ().clear ();
	graph = {};
	sLog.error ("Puppet MDLA state machines don't match the layout, the model plays without them");
    } else if (version >= 7 && !graph.valid (clips.size ())) {
	graph = {};
	sLog.error ("Puppet MDLA state machines or blend animations are invalid, the model plays without them");
    } else if (clips.size () == clipCount && static_cast<size_t> (reader.base ().tellg ()) != sectionEnd) {
	sLog.error (
	    "Puppet MDLA clips end at ", static_cast<size_t> (reader.base ().tellg ()), " but the section ends at ",
	    sectionEnd
	);
    }

    graph.normalize ();
    return clips;
}

glm::vec3 lerp (const glm::vec3& a, const glm::vec3& b, float alpha) { return a + (b - a) * alpha; }

// q and -q are the same rotation, blends take the one on the same side
glm::quat nlerp (const glm::quat& a, glm::quat b, const float t) {
    if (glm::dot (a, b) < 0.0f) {
	b = -b;
    }
    return glm::normalize (a * (1.0f - t) + b * t);
}
}

// glm::slerp as WE's sample code has it inlined: the shorter way round, plain lerp once the angle gets tiny
glm::quat WallpaperEngine::Render::Objects::quatSlerp (const glm::quat& a, glm::quat b, float alpha) {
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

void PuppetAnimationClip::addEvent (float time, std::string payload) {
    const auto parsed = nlohmann::json::parse (payload, nullptr, false);
    const auto type = parsed.is_object () ? parsed.find ("type") : parsed.end ();

    if (!parsed.is_object () || type == parsed.end () || !type->is_number () || *type != 1) {
	this->events.push_back ({ time, std::move (payload) });
	return;
    }

    if (const auto named = parsed.find ("name"); named != parsed.end () && named->is_string ()
	&& !named->get_ref<const std::string&> ().empty () && std::isfinite (time)) {
	this->markers.push_back ({ time, named->get<std::string> () });
    }
}

std::optional<PuppetAnimationGraph> PuppetAnimationGraph::read (const std::vector<uint8_t>& bytes, size_t clipCount) {
    auto buffer = std::make_unique<char[]> (bytes.size ());
    std::ranges::copy (bytes, buffer.get ());

    const BinaryReader reader (std::make_shared<MemoryStream> (std::move (buffer), bytes.size ()));
    PuppetAnimationGraph graph;

    if (!readAnimationGraph (reader, graph) || !graph.valid (clipCount)) {
	return std::nullopt;
    }

    graph.normalize ();

    return graph;
}

PuppetTrs WallpaperEngine::Render::Objects::decomposePuppetTrs (const glm::mat4& transform) {
    PuppetTrs result;
    glm::mat3 basis (transform);

    for (int axis = 0; axis < 3; axis++) {
	result.scale[axis] = glm::length (basis[axis]);

	if (result.scale[axis] > 0.0f) {
	    basis[axis] /= result.scale[axis];
	}
    }

    if (glm::determinant (basis) < 0.0f) {
	result.scale.x = -result.scale.x;
	basis[0] = -basis[0];
    }

    result.position = glm::vec3 (transform[3]);
    result.rotation = glm::quat_cast (basis);
    return result;
}

glm::mat4 WallpaperEngine::Render::Objects::composePuppetTrs (const PuppetTrs& trs) {
    return glm::translate (glm::mat4 (1.0f), trs.position) * glm::mat4_cast (trs.rotation)
	* glm::scale (glm::mat4 (1.0f), trs.scale);
}

PuppetTrs WallpaperEngine::Render::Objects::separatedPuppetChild (const PuppetTrs& parent, const PuppetTrs& local) {
    return { .position = parent.position + parent.rotation * (parent.scale * local.position),
	     .rotation = parent.rotation * local.rotation,
	     .scale = parent.scale * local.scale };
}

PuppetTrs
WallpaperEngine::Render::Objects::blendPuppetTrs (const PuppetTrs& from, const PuppetTrs& to, const float amount) {
    return { .position = from.position * (1.0f - amount) + to.position * amount,
	     .rotation = quatSlerp (from.rotation, to.rotation, amount),
	     .scale = from.scale * (1.0f - amount) + to.scale * amount };
}

PuppetTrs WallpaperEngine::Render::Objects::movePuppetTrs (const PuppetTrs& bone, const glm::mat4& physics) {
    return { .position = bone.position + bone.rotation * (bone.scale * glm::vec3 (physics[3])),
	     .rotation = bone.rotation * glm::quat_cast (glm::mat3 (physics)),
	     .scale = bone.scale };
}

std::vector<PuppetTrs> WallpaperEngine::Render::Objects::composePuppetTable (
    const std::vector<PuppetTrs>& locals, const std::vector<int>& parents
) {
    const size_t count = locals.size ();
    std::vector<PuppetTrs> world (count);
    std::vector<uint8_t> placed (count, 0);

    const auto place = [&] (const auto& self, const size_t bone) -> void {
	if (placed[bone] != 0) {
	    return;
	}

	placed[bone] = 1;
	const int parent = parents[bone];

	if (parent < 0 || static_cast<size_t> (parent) >= count) {
	    world[bone] = locals[bone];
	    return;
	}

	self (self, static_cast<size_t> (parent));
	world[bone] = separatedPuppetChild (world[parent], locals[bone]);
    };

    for (size_t bone = 0; bone < count; bone++) {
	place (place, bone);
    }

    return world;
}

std::vector<glm::mat4> WallpaperEngine::Render::Objects::composePuppetTableAffine (
    const std::vector<PuppetTrs>& locals, const std::vector<int>& parents
) {
    std::vector<glm::mat4> matrices (locals.size ());
    std::ranges::transform (locals, matrices.begin (), composePuppetTrs);

    return composeBoneWorldTransforms (parents, matrices);
}

// a bone's parent in a clip's sample: the sample's table when the clip changes parents (WE 2.9 flags & 2)
int WallpaperEngine::Render::Objects::puppetParentAt (
    const std::vector<PuppetBone>& bones, const PuppetAnimationClip& clip, int bone, uint32_t frame
) {
    if (frame < clip.parentTableOfSample.size ()) {
	const auto& table = clip.parentTables[clip.parentTableOfSample[frame]];

	if (static_cast<size_t> (bone) < table.size ()) {
	    return table[bone];
	}
    }

    return bones[bone].parent;
}

glm::mat4 WallpaperEngine::Render::Objects::samplePuppetBoneChain (
    const std::vector<PuppetBone>& bones, const PuppetAnimationClip& clip, int bone, uint32_t frame0, uint32_t frame1,
    float alpha
) {
    // WE 2.9 (`sub_1402C2340`): place and rotation up the parent chain, a parent scales what hangs from it evenly by
    // its x scale, the bone's own scale is left out
    glm::vec3 place (0.0f);
    glm::quat turn (1.0f, 0.0f, 0.0f, 0.0f);

    for (size_t depth = 0; bone >= 0 && static_cast<size_t> (bone) < bones.size () && depth < bones.size (); depth++) {
	if (static_cast<size_t> (bone) >= clip.boneTracks.size ()) {
	    break;
	}

	const auto& track = clip.boneTracks[bone];

	if (frame0 >= track.size () || frame1 >= track.size ()) {
	    break;
	}

	const glm::vec3 position = track[frame0].position * (1.0f - alpha) + track[frame1].position * alpha;
	const glm::quat orientation = nlerp (track[frame0].orientation, track[frame1].orientation, alpha);

	if (depth > 0) {
	    place *= track[frame0].scale.x * (1.0f - alpha) + track[frame1].scale.x * alpha;
	}

	place = position + orientation * place;
	turn = orientation * turn;
	bone = puppetParentAt (bones, clip, bone, frame0);
    }

    glm::mat4 result = glm::mat4_cast (turn);
    result[3] = glm::vec4 (place, 1.0f);
    return result;
}

void PuppetRig::clear () { *this = PuppetRig (); }

void PuppetRig::load (
    const std::vector<char>& data, size_t sections, uint32_t meshCount, const std::string& name,
    bool separatedTrs, //-V688
    bool clipParents
) {
    this->clear ();
    this->separatedTrs = separatedTrs;
    this->clipParents = clipParents;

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

    std::vector<glm::mat4> worldBind = composeBoneWorldTransforms (bindParents, bindLocals);

    // WE composes the rest pose of a separated TRS model the same way it poses it (2.9.72 `sub_140301210`)
    if (separatedTrs) {
	std::vector<PuppetTrs> parts (bindBoneCount);

	std::ranges::transform (bindLocals, parts.begin (), decomposePuppetTrs);
	parts = composePuppetTable (parts, bindParents);
	std::ranges::transform (parts, worldBind.begin (), composePuppetTrs);
    }
    for (size_t i = 0; i < boneSet.bones.size (); i++) {
	boneSet.bones[i].inverseBindWorld = glm::inverse (worldBind[i]);
    }

    if (mdlVersion (data) < 26) {
	for (auto& bone : boneSet.bones) {
	    bone.physics.convertFromBefore29 ();
	}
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
	    // the bones went to this->bones above, the clips sample root motion along them
	    boneSet.bones = this->bones;
	    this->clips = parsePuppetAnimationClips (
		reader, offset, static_cast<uint32_t> (this->bones.size ()), boneSet, meshCount, this->animationGraph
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

    const auto add = [&] (const PuppetAnimationClip& clip) {
	if (clip.boundsMax.x > clip.boundsMin.x) {
	    found = true;
	    lower = glm::min (lower, clip.boundsMin);
	    upper = glm::max (upper, clip.boundsMax);
	}
    };
    const auto addPlayer = [&] (const PuppetGraphPlayer& player) {
	if (player.blend >= 0) {
	    for (const auto& sample : this->animationGraph.blendAnimations[player.blend].samples) {
		add (this->clips[sample.clip]);
	    }
	} else if (player.clip >= 0) {
	    add (this->clips[player.clip]);
	}
    };

    for (const auto& layer : this->layers) {
	if (layer.layer == nullptr || !layer.layer->visible->value->getBool ()) {
	    continue;
	}

	if (layer.machine.has_value ()) {
	    addPlayer (layer.machine->player ());

	    if (const auto* outgoing = layer.machine->fadingPlayer ()) {
		addPlayer (*outgoing);
	    }
	} else if (layer.blendPlayer.blend >= 0) {
	    addPlayer (layer.blendPlayer);
	} else {
	    add (layer.clip);
	}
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

namespace {
uint32_t clipModeFlags (const PuppetAnimationClip& clip) {
    // "mirror" sets flag 1, "single" flag 2, anything else loops; starts at 0, playing
    if (strcasecmp (clip.mode.c_str (), "mirror") == 0) {
	return PuppetClockMirror;
    }

    return strcasecmp (clip.mode.c_str (), "single") == 0 ? PuppetClockSingle : 0;
}

template <typename Items> std::optional<size_t> indexOfId (const Items& items, uint64_t id) {
    for (size_t index = 0; index < items.size (); index++) {
	if (items[index].id == id) {
	    return index;
	}
    }

    return std::nullopt;
}

// a state machine or blend samples the rig's own clips: its layer only needs what is not a track, those are the most of
// a clip
PuppetAnimationClip withoutTracks (const PuppetAnimationClip& clip) {
    PuppetAnimationClip header;

    header.id = clip.id;
    header.name = clip.name;
    header.mode = clip.mode;
    header.fps = clip.fps;
    header.frameCount = clip.frameCount;
    header.events = clip.events;
    header.markers = clip.markers;
    header.boundsMin = clip.boundsMin;
    header.boundsMax = clip.boundsMax;
    header.flags = clip.flags;
    header.rootMotion = clip.rootMotion;

    return header;
}
}

bool PuppetRig::addGraphLayer (PuppetActiveAnimation& entry, const ImageAnimationLayer& layer) {
    const auto& graph = this->animationGraph;
    PuppetBlendValues* values = nullptr;

    if (layer.stateMachine.has_value ()) {
	const auto machine = indexOfId (graph.machines, *layer.stateMachine);
	if (!machine.has_value ()) {
	    return false;
	}

	const auto& targets = graph.machines[*machine].targets;
	const auto target = layer.target.has_value () ? indexOfId (targets, *layer.target)
						      : std::optional<size_t> (graph.machines[*machine].defaultTarget);
	if (!target.has_value () || *target >= targets.size ()) {
	    return false;
	}

	entry.machine.emplace (
	    graph, this->clips, static_cast<uint32_t> (*machine), static_cast<uint32_t> (*target),
	    Render::Utils::randomSeed (static_cast<uint32_t> (entry.serial))
	);
	entry.clip = withoutTracks (this->clips[static_cast<size_t> (entry.machine->player ().clip)]);
	values = &entry.machine->values;
    } else {
	const auto blend = indexOfId (graph.blendAnimations, *layer.blendAnimation);
	if (!blend.has_value ()) {
	    return false;
	}

	const auto& animation = graph.blendAnimations[*blend];
	const auto reference = animation.samples[animation.referenceSample].clip;
	entry.clip = withoutTracks (this->clips[reference]);
	entry.flags = clipModeFlags (entry.clip);
	entry.blendOut = layer.blendOut && (entry.flags & PuppetClockSingle) != 0;
	entry.blendPlayer.clip = static_cast<int32_t> (reference);
	entry.blendPlayer.blend = static_cast<int32_t> (*blend);
	entry.blendValues.values.assign (graph.parameters.size (), std::numeric_limits<float>::quiet_NaN ());
	values = &entry.blendValues;
    }

    for (const auto& [id, value] : layer.parameters) {
	const auto parameter = indexOfId (graph.parameters, id);
	if (!parameter.has_value () || !values->set (graph, *parameter, value)) {
	    return false;
	}
    }

    return true;
}

bool PuppetRig::addLayer (
    const ImageAnimationLayer& layer, ImageAnimationLayerUniquePtr owned, size_t serial, bool autoRemove
) {
    // WE 2.9 refuses a layer unless exactly one of the three is given
    const int kinds = (layer.hasAnimation ? 1 : 0) + (layer.blendAnimation.has_value () ? 1 : 0)
	+ (layer.stateMachine.has_value () ? 1 : 0);

    if (layer.malformed || kinds > 1) {
	return false;
    }

    if (layer.blendAnimation.has_value () || layer.stateMachine.has_value ()) {
	PuppetActiveAnimation entry {
	    .layer = &layer,
	    .ownedLayer = std::move (owned),
	    .serial = serial,
	    .blendIn = layer.blendIn,
	    .blendOut = layer.blendOut,
	    .additive = layer.additive,
	    .blendTime = layer.blendTime,
	    .autoRemove = autoRemove,
	};

	if (!this->addGraphLayer (entry, layer)) {
	    return false;
	}

	this->insertLayer (std::move (entry), layer);
	return true;
    }

    if (!layer.animation) {
	return false;
    }

    const auto id = static_cast<uint64_t> (layer.animation->value->getInt ());
    const auto match = std::ranges::find (this->clips, id, &PuppetAnimationClip::id);

    if (match == this->clips.end ()) {
	return false;
    }

    const uint32_t flags = clipModeFlags (*match);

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

    this->insertLayer (std::move (entry), layer);
    return true;
}

// autosort puts the layer after the last non-additive one, "index" at that position (never past the last one),
// otherwise it goes last
void PuppetRig::insertLayer (PuppetActiveAnimation entry, const ImageAnimationLayer& layer) {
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

// a config without blendin/blendout fades both ways. A name is a clip's or (WE 2.9 models) a blend animation's, whose
// id goes into the config, an object is the layer JSON itself with the config's keys written over it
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
	const auto idNamed = [&name] (const auto& items) -> uint64_t {
	    for (const auto& item : items) {
		if (item.name == name) {
		    return item.id;
		}
	    }

	    return 0;
	};

	if (name.empty ()) {
	    return std::nullopt;
	}

	layerJson = std::move (settings);

	if (const uint64_t clip = idNamed (this->clips); clip != 0) {
	    layerJson["animation"] = clip;
	} else if (const uint64_t blend = idNamed (this->animationGraph.blendAnimations); blend != 0) {
	    layerJson["blendanimation"] = blend;
	} else {
	    return std::nullopt;
	}
    } else if (animation.is_object ()) {
	layerJson = animation;

	for (const auto& [key, value] : settings.items ()) {
	    layerJson[key] = value;
	}
    } else {
	return std::nullopt;
    }

    if (std::ranges::none_of (std::array { "animation", "blendanimation", "statemachine" }, [&] (const char* key) {
	    return layerJson.contains (key) && layerJson[key].is_number ();
	})) {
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

    this->removedLayers.insert (
	this->removedLayers.end (), std::make_move_iterator (removed.begin ()), std::make_move_iterator (removed.end ())
    );
    this->layers.erase (removed.begin (), this->layers.end ()); //-V539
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

std::vector<uint16_t>
PuppetRig::appearanceChoices (const std::vector<uint16_t>& defaults, const SelectionTracks tracks) const {
    std::vector<uint16_t> choices = defaults;
    std::vector<float> weights (defaults.size (), 1.0f);

    for (const auto& source : this->selectionSources) {
	if (WallpaperEngine::Data::Utils::isZero (source.weight)) {
	    continue;
	}

	for (const auto& track : source.clip->*tracks) {
	    if (track.group >= choices.size () || source.frame >= track.choices.size ()) {
		continue;
	    }

	    weights[track.group] *= 1.0f - source.weight;

	    if (source.weight >= weights[track.group]) {
		weights[track.group] = source.weight;
		choices[track.group] = track.choices[source.frame];
	    }
	}
    }

    return choices;
}

std::vector<std::pair<uint32_t, float>>
WallpaperEngine::Render::Objects::activeMorphTargets (const PuppetMorphWeights& state) {
    std::vector<std::pair<uint32_t, float>> targets;

    for (uint32_t target = 0; target < state.weights.size (); target++) {
	const float weight = state.weights[target];

	if (std::abs (weight) < 1.1920929e-7f
	    || (targets.size () == MAX_ACTIVE_MORPH_TARGETS && !(targets.back ().second < weight))) {
	    continue;
	}

	const auto at = std::ranges::find_if (targets, [weight] (const auto& entry) { return entry.second < weight; });
	const auto index = at - targets.begin ();

	if (targets.size () == MAX_ACTIVE_MORPH_TARGETS) {
	    targets.pop_back ();
	}

	targets.insert (targets.begin () + index, { target, weight });
    }

    return targets;
}

void PuppetRig::blendMorphRecords (const std::span<const PuppetLayerSample> records) {
    // WE 2.9: the clips of one layer give one value per target, summed by their shares, a clip without the target
    // counts as the weight so far (additive layers: 0); the layer then applies it like a single clip's, always
    // clamped
    const bool additive = records.front ().additive;
    const float layerWeight = records.front ().layerWeight;
    size_t meshCount = 0;

    for (const auto& record : records) {
	meshCount = std::max (meshCount, record.clip->morphTracks.size ());
    }

    if (this->morphWeights.size () < meshCount) {
	this->morphWeights.resize (meshCount);
    }

    for (size_t mesh = 0; mesh < meshCount; mesh++) {
	auto& state = this->morphWeights[mesh];
	std::map<uint32_t, std::vector<std::optional<float>>> targets;

	for (size_t k = 0; k < records.size (); k++) {
	    const auto& record = records[k];
	    const auto& meshes = record.clip->morphTracks;

	    if (mesh >= meshes.size () || !meshes[mesh].enabled) {
		continue;
	    }

	    for (const auto& track : meshes[mesh].tracks) {
		if (track.target >= 64 || track.samples.size () <= record.frame1) {
		    continue;
		}

		auto& values = targets[track.target];
		values.resize (records.size ());
		values[k] = (1.0f - record.alpha) * track.samples[record.frame0]
		    + record.alpha * track.samples[record.frame1];
	    }
	}

	for (const auto& [target, values] : targets) {
	    if (state.weights.size () <= target) {
		state.weights.resize (target + 1, 0.0f);
	    }

	    float& weight = state.weights[target];
	    float sum = 0.0f;

	    for (size_t k = 0; k < records.size (); k++) {
		sum += values[k].value_or (additive ? 0.0f : weight) * records[k].share;
	    }

	    const float added = sum * layerWeight;
	    weight = additive ? std::clamp (weight + added, std::min (weight, added), std::max (weight, added))
			      : std::clamp ((1.0f - layerWeight) * weight + added, 0.0f, 1.0f);

	    if (std::abs (weight) >= std::numeric_limits<float>::epsilon ()) {
		state.active |= uint64_t (1) << target;
	    }
	}
    }
}

void PuppetRig::updateMorphWeights (const std::vector<PuppetLayerSample>& samples) {
    // every mesh's weights start at zero each frame, then the layers apply theirs in order. A layer at
    // full weight sets them (a weight of about 0 switches the target off), additive ones add theirs kept between
    // the two values, the others blend towards theirs and clamp to 0..1. Layers at zero weight are skipped
    for (auto& mesh : this->morphWeights) {
	mesh.active = 0;
	std::ranges::fill (mesh.weights, 0.0f);
    }

    constexpr float epsilon = 1.1920929e-7f;

    for (size_t index = 0; index < samples.size (); index += samples[index].records) {
	const auto& sample = samples[index];

	if (sample.records > 1) {
	    if (!WallpaperEngine::Data::Utils::isZero (sample.layerWeight)) {
		this->blendMorphRecords (std::span (samples).subspan (index, sample.records));
	    }
	    continue;
	}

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
		    // WE 2.9 writes the value whatever its size (2.8 left the weight and cleared the bit)
		    weight = value;

		    if (std::abs (value) < epsilon) {
			state.active &= ~bit;
		    } else {
			state.active |= bit;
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
	    glm::mat3 basis (rest);

	    // an axis scaled to nothing has no direction
	    for (int axis = 0; axis < 3; axis++) {
		if (this->scales[i][axis] > 0.0f) {
		    basis[axis] /= this->scales[i][axis];
		}
	    }

	    this->restOrientations[i] = glm::normalize (glm::quat_cast (basis));
	    this->orientations[i] = this->restOrientations[i];
	}
    }

    [[nodiscard]] PuppetTrs local (const size_t index) const {
	return { .position = this->positions[index],
		 .rotation = this->orientations[index],
		 .scale = this->scales[index] };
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
	    this->apply (
		items, i, lerp (from.position, to.position, sample.alpha), lerp (from.scale, to.scale, sample.alpha),
		nlerp (from.orientation, to.orientation, sample.alpha), sample.weight, sample.additive
	    );
	}
    }

    // WE 2.9's model layers with several clips (a crossfade between states, the samples of a blend): every clip
    // sampled on its own, bones it leaves alone taking the pose so far (additive layers: the rest pose), then summed
    // by the clips' weights (two clips: 1 - w1 and w1, one clip: from the pose so far by its weight), rotations
    // aligned to the first one and normalised, the old and the new player of a crossfade each on its own before they
    // are summed; the layer weight then blends towards that like for a single clip
    template <typename Items, typename TracksOf>
    void blend (
	const std::vector<PuppetLayerSample>& records, float weight, bool additive, const Items& items,
	const TracksOf& tracksOf
    ) {
	if (records.empty ()) {
	    return;
	}

	const size_t fading = static_cast<size_t> (std::ranges::count (records, true, &PuppetLayerSample::fadingOut));
	const bool players = records.size () > 2 && fading > 0 && fading < records.size ();

	for (size_t i = 0; i < items.size (); i++) {
	    const PuppetTrs start = additive ? this->rest (items[i], i) : this->local (i);
	    glm::vec3 position (0.0f);
	    glm::vec3 scale (0.0f);
	    std::array<RotationSum, 2> rotations;
	    glm::quat orientation = start.rotation;
	    bool animated = false;

	    for (size_t k = 0; k < records.size (); k++) {
		const auto& record = records[k];
		const auto& [tracks, flags] = tracksOf (*record.clip);
		PuppetTrs pose = start;

		if (i < tracks.size () && tracks[i].size () > record.frame1 && (i >= flags.size () || flags[i])) {
		    const auto& from = tracks[i][record.frame0];
		    const auto& to = tracks[i][record.frame1];
		    pose.position = lerp (from.position, to.position, record.alpha);
		    pose.scale = lerp (from.scale, to.scale, record.alpha);
		    pose.rotation = nlerp (from.orientation, to.orientation, record.alpha);
		    animated = true;
		}

		if (records.size () == 1) {
		    position = lerp (start.position, pose.position, record.weight);
		    scale = lerp (start.scale, pose.scale, record.weight);
		    orientation = nlerp (start.rotation, pose.rotation, record.weight);
		    break;
		}

		const float share = records.size () == 2 && k == 0 ? 1.0f - records[1].weight : record.weight;
		position += pose.position * share;
		scale += pose.scale * share;
		rotations[players && !record.fadingOut ? 1 : 0].add (pose.rotation, share);
	    }

	    if (!animated) {
		continue;
	    }

	    if (players) {
		RotationSum both;
		both.add (glm::normalize (rotations[0].sum), rotations[0].weight);
		both.add (glm::normalize (rotations[1].sum), rotations[1].weight);
		orientation = glm::normalize (both.sum);
	    } else if (records.size () > 1) {
		orientation = glm::normalize (rotations[0].sum);
	    }

	    this->apply (items, i, position, scale, orientation, weight, additive);
	}
    }

    struct RotationSum {
	glm::quat first { 1.0f, 0.0f, 0.0f, 0.0f };
	glm::quat sum { 0.0f, 0.0f, 0.0f, 0.0f };
	float weight = 0.0f;
	bool empty = true;

	void add (const glm::quat& rotation, const float share) {
	    if (this->empty) {
		this->first = rotation;
		this->empty = false;
	    }

	    this->sum += rotation * (glm::dot (this->first, rotation) < 0.0f ? -share : share);
	    this->weight += share;
	}
    };

    template <typename Item> [[nodiscard]] PuppetTrs rest (const Item& item, const size_t index) const {
	const glm::mat4& rest = item.restLocal;
	return { .position = glm::vec3 (rest[3]),
		 .rotation = this->restOrientations[index],
		 .scale = glm::vec3 (
		     glm::length (glm::vec3 (rest[0])), glm::length (glm::vec3 (rest[1])),
		     glm::length (glm::vec3 (rest[2]))
		 ) };
    }

    template <typename Items>
    void apply (
	const Items& items, size_t i, const glm::vec3& samplePosition, const glm::vec3& sampleScale,
	const glm::quat& sampleOrientation, float weight, bool additive
    ) {
	if (!additive) {
	    this->positions[i] = this->positions[i] * (1.0f - weight) + samplePosition * weight;
	    this->scales[i] = this->scales[i] * (1.0f - weight) + sampleScale * weight;
	    this->orientations[i] = nlerp (this->orientations[i], sampleOrientation, weight);
	    return;
	}

	const PuppetTrs start = this->rest (items[i], i);
	this->positions[i] += (samplePosition - start.position) * weight;
	this->scales[i] += (sampleScale - start.scale) * weight;
	const glm::quat delta = glm::conjugate (start.rotation) * sampleOrientation;
	this->orientations[i] = this->orientations[i] * nlerp (glm::quat (1.0f, 0.0f, 0.0f, 0.0f), delta, weight);
    }
};

struct PuppetRig::PoseParents {
    ParentChoice base;
    ParentChoice firstChoice;
    ParentChoice secondChoice;
    std::optional<PoseChannel> second;
    float mix = 0.0f;
};

void PuppetRig::ParentChoice::offer (const PuppetLayerSample& sample, const float layerWeight) {
    this->weight *= 1.0f - layerWeight;

    if (layerWeight >= this->weight) {
	*this = { .clip = sample.clip, .frame = sample.frame0, .weight = layerWeight };
    }
}

std::vector<int> PuppetRig::parentsOf (const ParentChoice& choice) const {
    std::vector<int> parents (this->bones.size ());

    for (size_t bone = 0; bone < parents.size (); bone++) {
	parents[bone] = choice.clip != nullptr
	    ? puppetParentAt (this->bones, *choice.clip, static_cast<int> (bone), choice.frame)
	    : this->bones[bone].parent;
    }

    return parents;
}

std::vector<PuppetRig::PoseTarget> PuppetRig::blendAcrossParents (
    const std::vector<PuppetLayerSample>& records, const size_t main, const float weight, const bool additive,
    PoseChannel& pose, PoseParents& parents
) const {
    const auto tracksOf = [] (const PuppetAnimationClip& clip) {
	return std::pair<const decltype (clip.boneTracks)&, const std::vector<bool>&> (
	    clip.boneTracks, clip.boneAnimated
	);
    };
    const bool hadSecond = parents.second.has_value ();
    std::vector<PoseTarget> targets (records.size (), { .first = false });

    if (!this->clipParents || additive || main >= records.size ()) {
	pose.blend (records, weight, additive, this->bones, tracksOf);

	if (hadSecond) {
	    parents.second->blend (records, weight, additive, this->bones, tracksOf);
	}

	for (size_t i = 0; i < records.size (); i++) {
	    targets[i] = { .first = true, .second = hadSecond, .weight = records[i].weight * weight };
	}

	return targets;
    }

    std::vector<std::vector<int>> tables;
    tables.reserve (records.size ());
    for (const auto& record : records) {
	tables.push_back (this->parentsOf ({ .clip = record.clip, .frame = record.frame0 }));
    }

    // the clips that hang the bones like the main one, and like the heaviest of the others; the rest is left out
    std::optional<size_t> other;
    for (size_t i = 0; i < records.size (); i++) {
	if (tables[i] != tables[main] && records[i].weight > 0.0f
	    && (!other.has_value () || records[i].weight >= records[*other].weight)) {
	    other = i;
	}
    }

    struct Group {
	std::vector<size_t> members;
	float weight = 0.0f;
    };
    std::array<Group, 2> groups;
    for (size_t i = 0; i < records.size (); i++) {
	if (tables[i] == tables[main] || (other.has_value () && tables[i] == tables[*other])) {
	    auto& group = groups[tables[i] == tables[main] ? 0 : 1];
	    group.members.push_back (i);
	    group.weight += records[i].weight;
	}
    }

    const bool all = groups[0].members.size () == records.size ();
    const auto blendGroup = [&] (const Group& group, PoseChannel& into, const float amount) {
	const float whole = all || group.weight <= 0.0f ? 1.0f : group.weight;
	std::vector<PuppetLayerSample> members;

	for (const size_t i : group.members) {
	    members.push_back (records[i]);
	    members.back ().weight /= whole;
	    targets[i].weight = members.back ().weight * amount;
	}

	into.blend (members, amount, false, this->bones, tracksOf);
    };
    const auto mark = [&] (const Group& group, const bool first, const bool second) {
	for (const size_t i : group.members) {
	    targets[i].first = first;
	    targets[i].second = second;
	}
    };
    const bool whole = WallpaperEngine::Data::Utils::sameFloat (weight, 1.0f);

    if (hadSecond) {
	blendGroup (groups[0], pose, weight);
	blendGroup (groups[0], *parents.second, weight);
	mark (groups[0], true, true);
	parents.firstChoice.offer (records[main], weight);
	parents.secondChoice.offer (records[main], weight);

	if (whole) {
	    parents.second.reset ();
	}
    } else if (!groups[1].members.empty ()) {
	parents.firstChoice = parents.secondChoice = parents.base;
	parents.firstChoice.offer (records[main], weight);
	parents.secondChoice.offer (records[*other], weight);
	parents.second = pose;
	blendGroup (groups[0], pose, weight);
	blendGroup (groups[1], *parents.second, weight);
	mark (groups[0], true, false);
	mark (groups[1], false, true);
	parents.mix = groups[0].members.size () + groups[1].members.size () == records.size ()
	    ? groups[1].weight
	    : groups[1].weight / (groups[0].weight + groups[1].weight);
    } else if (!whole && this->parentsOf (parents.base) != tables[main]) {
	parents.firstChoice = parents.base;
	parents.secondChoice = { .clip = records[main].clip, .frame = records[main].frame0 };
	parents.second = pose;
	blendGroup (groups[0], *parents.second, 1.0f);
	mark (groups[0], false, true);
	parents.mix = weight;
    } else {
	blendGroup (groups[0], pose, weight);
	mark (groups[0], true, false);
    }

    parents.base.offer (records[main], weight);
    return targets;
}

float WallpaperEngine::Render::Objects::puppetMachineLayerWeight (
    PuppetActiveAnimation& layer, const PuppetAnimationGraph& graph
) {
    const auto& machine = *layer.machine;
    const auto& player = machine.player ();
    const float blendTime = layer.blendTime;
    float weight = layer.layer->blend->value->getFloat ();

    // the fade in runs on the machine's play time, the fade out only while nothing can follow the current state
    if (layer.blendIn) {
	float fade = 1.0f;
	if (blendTime > std::numeric_limits<float>::epsilon ()) {
	    fade = std::min (machine.elapsed () / blendTime, 1.0f);
	}

	weight *= fade;

	if (fade >= 1.0f) {
	    layer.blendIn = false;
	}
    }

    if (layer.blendOut && machine.mayFadeOut (graph)
	&& std::min (player.end, blendTime) > std::numeric_limits<float>::epsilon ()) {
	const float fade = (player.end - player.time) / std::min (player.end * 0.5f, blendTime);

	if (fade <= 1.0f) {
	    weight *= fade;
	}
    }

    return weight;
}

namespace {
PuppetLayerSample
sampleOf (const PuppetAnimationClip& clip, const PuppetLayerRecord& record, const float weight, const bool additive) {
    return { .clip = &clip,
	     .frame0 = record.frame0,
	     .frame1 = record.frame1,
	     .alpha = record.alpha,
	     .weight = weight,
	     .additive = additive,
	     .fadingOut = record.fadingOut };
}
}

void PuppetRig::blendRecords (
    const LayerFrame& frame, PoseChannel& boneChannel, PoseChannel& extraChannel, PoseParents& parents,
    PuppetRootMotionHost* host, std::vector<PuppetLayerSample>& samples
) {
    const auto& layer = this->layers[frame.layer];
    const auto& records = frame.records;
    const float weight = frame.weight;
    std::vector<PuppetLayerSample> clipSamples;

    for (const auto& record : records) {
	PuppetLayerSample sample = sampleOf (this->clips[record.clip], record, record.weight, layer.additive);

	if (host != nullptr) {
	    this->mapRootMotionSource (sample);
	}

	clipSamples.push_back (sample);
    }

    // the layer's appearance choices come from its main record only
    if (!layer.additive && frame.main < clipSamples.size ()) {
	const auto& main = clipSamples[frame.main];
	this->selectionSources.push_back ({ main.clip, main.frame0, weight });
    }

    // draw order and the other per clip tracks take every clip by its share of the layer, morph weights the sum
    const size_t first = samples.size ();
    for (auto sample : clipSamples) {
	sample.records = static_cast<uint32_t> (clipSamples.size ());
	sample.share
	    = clipSamples.size () == 2 && samples.size () == first ? 1.0f - clipSamples[1].weight : sample.weight;
	sample.layerWeight = weight;
	sample.weight *= weight;
	samples.push_back (sample);
    }

    if (WallpaperEngine::Data::Utils::isZero (weight)) {
	return;
    }

    const auto targets
	= this->blendAcrossParents (clipSamples, frame.main, weight, layer.additive, boneChannel, parents);
    extraChannel.blend (clipSamples, weight, layer.additive, this->extras, [] (const PuppetAnimationClip& clip) {
	return std::pair<const decltype (clip.extraTracks)&, const std::vector<bool>&> (
	    clip.extraTracks, clip.extraAnimated
	);
    });

    if (host != nullptr && frame.rest > 0.0001f) {
	for (size_t slot = 0; slot < records.size (); slot++) {
	    this->pullRoot (this->clips[records[slot].clip], clipSamples[slot], boneChannel, parents, targets[slot]);
	}
    }
}

// WE 2.9 (`sub_1402FFB00`): a clip with flags & 1 and without 0x400 plays the frames of the clip its record names from
// frameStart on; a frame past that clip's samples wraps to 0 when it loops (flags 4) and holds its last one otherwise
void PuppetRig::mapRootMotionSource (PuppetLayerSample& sample) const {
    const auto& clip = *sample.clip;

    if ((clip.flags & 0x401) != 1 || !clip.rootMotion.has_value () || clip.rootMotion->clip >= this->clips.size ()) {
	holdAcrossParentChange (sample);
	return;
    }

    const auto& source = this->clips[clip.rootMotion->clip];
    const auto map
	= [&] (const uint32_t frame) { return puppetSampleAt (source, frame + clip.rootMotion->frameStart); };

    sample.clip = &source;
    sample.frame0 = map (sample.frame0);
    sample.frame1 = map (sample.frame1);
    holdAcrossParentChange (sample);
}

// WE 2.9 (2.9.50 `sub_1402FFEC0`): two samples under different parents are not blended, the first one holds
void PuppetRig::holdAcrossParentChange (PuppetLayerSample& sample) {
    const auto& tables = sample.clip->parentTableOfSample;

    if (sample.frame0 < tables.size () && sample.frame1 < tables.size ()
	&& tables[sample.frame0] != tables[sample.frame1]) {
	sample.frame1 = sample.frame0;
	sample.alpha = 0.0f;
    }
}

std::vector<PuppetRig::LayerFrame> PuppetRig::stepLayers (const float dt) {
    std::vector<LayerFrame> frames;

    for (size_t index = 0; index < this->layers.size (); index++) {
	auto& candidate = this->layers[index];
	candidate.ended = false;

	if (candidate.layer == nullptr || !candidate.layer->visible->value->getBool ()) {
	    continue;
	}

	if (candidate.machine.has_value ()) {
	    // the layer's clock is the machine's current player: what scripts did to it (setFrame, stop) goes in
	    candidate.machine->player ().time = candidate.time;
	    auto played = candidate.machine->update (
		this->animationGraph, this->clips, dt * candidate.layer->rate->value->getFloat (), candidate.flags,
		this->firedEvents
	    );
	    candidate.ended = played.ended;
	    candidate.time = candidate.machine->player ().time;
	    frames.push_back (
		{ .layer = index,
		  .records = std::move (played.records),
		  .main = played.main,
		  .weight = puppetMachineLayerWeight (candidate, this->animationGraph),
		  .steps = std::move (played.steps) }
	    );
	    continue;
	}

	const auto& clip = candidate.clip;
	// a clip of a single key has no length and still poses the bones (live WE 2.9.74)
	if (clip.fps <= 0.0f || puppetSampleCount (clip) == 0) {
	    continue;
	}

	const float frameTime = puppetFrameTime (clip);
	const float duration = puppetDuration (clip);

	const uint32_t previousFlags = candidate.flags;
	const float previousTime = candidate.time;
	const auto step = stepPuppetClock (
	    candidate, frameTime, duration, dt * candidate.layer->rate->value->getFloat (), &this->firedEvents
	);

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

	LayerFrame frame { .layer = index, .weight = puppetLayerWeight (candidate, duration) };

	// a blend animation layer runs this clock on its reference clip and plays every weighted sample at its phase
	if (candidate.blendPlayer.blend >= 0) {
	    auto& player = candidate.blendPlayer;
	    player.time = candidate.time;
	    player.end = duration;
	    player.frameTime = frameTime;
	    updatePuppetBlendWeights (this->animationGraph, candidate.blendValues, player);
	    frame.main = appendPuppetPlayerRecords (this->animationGraph, this->clips, player, 1.0f, frame.records);
	    appendPuppetPlayerSteps (
		this->animationGraph, this->clips, player, step.from, step.to, step.wholeLaps, 1.0f, frame.steps
	    );
	} else {
	    // the blend comes from the same number as the index: a fmod of the time (2.8) can still be a whole frame
	    // away where the division already rounded up, and the pose jumps a frame ahead
	    frame.single = true;
	    frame.records.push_back (puppetRecordAt (clip, 0, candidate.time / frameTime, 1.0f));
	    frame.steps.push_back ({ .from = step.from, .to = step.to, .laps = step.wholeLaps });
	}

	frames.push_back (std::move (frame));
    }

    float rest = 1.0f;

    for (auto& frame : std::views::reverse (frames)) {
	frame.rest = rest;

	if (!this->layers[frame.layer].additive) {
	    rest *= 1.0f - frame.weight;
	}
    }

    return frames;
}

std::vector<PuppetLayerSample> PuppetRig::blendLayers (
    const float dt, PoseChannel& boneChannel, PoseChannel& extraChannel, PoseParents& parents,
    PuppetRootMotionHost* host
) {
    std::vector<PuppetLayerSample> samples;
    PuppetRootMotionSum motion;

    this->selectionSources.clear ();

    for (const auto& frame : this->stepLayers (dt)) {
	const auto& layer = this->layers[frame.layer];
	const bool weighs = !WallpaperEngine::Data::Utils::isZero (frame.weight);

	if (host != nullptr && weighs && frame.rest > 0.0001f) {
	    PuppetRootMotionSum way;

	    for (const auto& step : frame.steps) {
		way.add (this->measureClipStep (frame.single ? layer.clip : this->clips[step.clip], step));
	    }

	    motion.add (way, frame.weight * frame.rest);
	}

	if (!frame.single) {
	    this->blendRecords (frame, boneChannel, extraChannel, parents, host, samples);
	    continue;
	}

	const auto& clip = layer.clip;
	const auto& record = frame.records.front ();
	PuppetLayerSample sample = sampleOf (clip, record, frame.weight, layer.additive);

	// models only: a clip with flags & 1 and without 0x400 plays the frames of the clip its record
	// names, from frameStart on
	if (host != nullptr) {
	    this->mapRootMotionSource (sample);
	}

	if (!layer.additive) {
	    this->selectionSources.push_back ({ sample.clip, sample.frame0, sample.weight });
	}

	samples.push_back (sample);

	if (!weighs) {
	    continue;
	}

	PoseTarget target { .weight = sample.weight };

	if (this->clipParents) {
	    PuppetLayerSample whole = sample;
	    whole.weight = 1.0f;
	    target = this->blendAcrossParents ({ whole }, 0, sample.weight, sample.additive, boneChannel, parents)
			 .front ();
	} else {
	    boneChannel.blend (sample, this->bones, sample.clip->boneTracks, sample.clip->boneAnimated);
	}

	extraChannel.blend (sample, this->extras, sample.clip->extraTracks, sample.clip->extraAnimated);

	if (host != nullptr && frame.rest > 0.0001f) {
	    this->pullRoot (clip, sample, boneChannel, parents, target);
	}
    }

    this->rootMotionDelta = glm::vec3 (0.0f);
    this->rootMotionYawDelta = 0.0f;

    if (host != nullptr) {
	this->moveByRootMotion (motion, *host);
    }

    return samples;
}

void PuppetRig::updatePose (
    const glm::mat4& objectWorld, const double time, const float frameStep, PuppetRootMotionHost* host
) {
    if (this->bones.empty ()) {
	return;
    }

    // WE's layer blend (2.8.42, models): bones start at the MDLS rest pose, each visible
    // layer steps its clock (dt * rate) and blends towards its clip's sample or adds its difference
    // from rest when additive; bones flagged off in a clip keep what they have
    const float dt = this->clockTime < 0.0 ? 0.0f : static_cast<float> (std::max (time - this->clockTime, 0.0));
    this->clockTime = time;

    const size_t count = this->bones.size ();
    const size_t extraCount = this->extras.size ();
    // extras (P+576/P+584)
    PoseChannel boneChannel (this->bones);
    PoseChannel extraChannel (this->extras);

    PoseParents parents;

    const auto samples = this->blendLayers (dt, boneChannel, extraChannel, parents, host);

    this->poseAnimated
	= !samples.empty () || this->hasPhysics || this->poseScripted || this->hasRestPose || this->hasIK;

    // no scale
    for (size_t i = 0; i < extraCount; i++) {
	this->extraModel[i] = glm::translate (glm::mat4 (1.0f), extraChannel.positions[i])
	    * glm::mat4_cast (extraChannel.orientations[i]);
    }

    std::vector<PuppetTrs> locals (count);

    for (size_t i = 0; i < count; i++) {
	// no animation layer playing, physics runs on the rest pose like WE
	locals[i] = samples.empty () ? decomposePuppetTrs (this->bones[i].restLocal) : boneChannel.local (i);
    }

    // root motion may have moved the object, WE takes the world matrix again for the bones
    const glm::mat4 world = host != nullptr ? host->rootMotionWorld () : objectWorld;

    if (parents.second.has_value ()) {
	std::vector<PuppetTrs> others (count);

	for (size_t i = 0; i < count; i++) {
	    others[i] = parents.second->local (i);
	}

	this->composePoses (
	    locals, this->parentsOf (parents.firstChoice), others, this->parentsOf (parents.secondChoice), parents.mix,
	    world, frameStep
	);
    } else {
	this->composePose (this->parentsOf (parents.base), locals, world, frameStep, samples.empty ());
    }

    this->updateMorphWeights (samples);
    this->updateDrawOrder (samples);
    this->updateBoneAlpha (samples);
    this->updateBlendMap (samples);
    this->updateConstraintWeights (samples);
}

namespace {
void blendTrack (float& current, const PuppetLayerSample& sample, const std::vector<float>& track, const bool direct) {
    const float value = (1.0f - sample.alpha) * track[sample.frame0] + sample.alpha * track[sample.frame1];

    if (direct) {
	current = value;
    } else if (!sample.additive) {
	current = (1.0f - sample.weight) * current + sample.weight * value;
    } else {
	current += value * sample.weight;
    }
}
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

	    blendTrack (this->constraintWeights[track], sample, tracks[track], direct);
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

	    blendTrack (this->blendMap[track], sample, tracks[track], direct);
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

std::vector<float> PuppetRig::boneShadowHeights () const {
    const size_t count = this->bones.size ();

    if (count == 0 || this->boneDrawOrder.size () != count) {
	return {};
    }

    // the animated values count only on frames a layer wrote them
    const bool animated = this->drawOrderTouched;
    std::vector<float> heights (count, 0.0f);
    std::vector<float> shifts (count, 0.0f);

    for (size_t bone = 0; bone < count; bone++) {
	const auto order = static_cast<float> (this->boneDrawOrder[bone]);
	const float moved = animated && bone < this->drawOrder.size () ? order + this->drawOrder[bone] : order;
	float shift = (moved - order) / 100.0f;
	const int parent = this->bones[bone].parent;

	if (parent < 0 || static_cast<size_t> (parent) >= bone) {
	    heights[bone] = order / 100.0f;
	} else {
	    const float step = this->boneDrawOrder[bone] >= this->boneDrawOrder[parent] ? 1.0f : -1.0f;

	    heights[bone] = heights[parent] - shifts[parent] + step;
	    shift += shifts[parent];
	}

	shifts[bone] = shift;
	heights[bone] += shift;
    }

    return heights;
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

glm::mat4 PuppetRig::rootPoseAt (const PuppetAnimationClip& clip, const int bone, const float time) const {
    PuppetLayerSample sample = sampleOf (clip, puppetRecordAt (clip, 0, time * clip.fps, 1.0f), 1.0f, false);

    this->mapRootMotionSource (sample);
    return samplePuppetBoneChain (this->bones, *sample.clip, bone, sample.frame0, sample.frame1, sample.alpha);
}

bool PuppetRig::hasRootMotion (const PuppetAnimationClip& clip) const {
    return (clip.flags & 0x1F800) != 0 && clip.rootMotion.has_value () && clip.rootMotion->bone >= 0
	&& static_cast<size_t> (clip.rootMotion->bone) < this->bones.size () && clip.fps > 0.0f;
}

PuppetRootMotionSum PuppetRig::measureClipStep (const PuppetAnimationClip& clip, const PuppetClipStep& step) const {
    if (!this->hasRootMotion (clip) || step.weight == 0.0f || (step.from == step.to && step.laps == 0.0f)) {
	return {};
    }

    const auto& record = *clip.rootMotion;

    return measurePuppetRootMotion (
	clip.flags, record.frames, this->rootPoseAt (clip, record.bone, step.from),
	this->rootPoseAt (clip, record.bone, step.to), step.laps, step.weight
    );
}

void PuppetRig::pullRootOf (
    PoseChannel& pose, const std::vector<int>& parents, const int bone, const PuppetRootPull& pull
) const {
    glm::vec3 place (0.0f);
    glm::quat turn (1.0f, 0.0f, 0.0f, 0.0f);
    float scale = 1.0f;
    int parent = parents[bone];

    for (size_t depth = 0; parent >= 0 && static_cast<size_t> (parent) < parents.size () && depth < parents.size ();
	 depth++) {
	place = pose.positions[parent] + pose.orientations[parent] * (place * pose.scales[parent].x);
	turn = pose.orientations[parent] * turn;
	scale *= pose.scales[parent].x;
	parent = parents[parent];
    }

    glm::mat4 world = glm::mat4_cast (turn);
    world[3] = glm::vec4 (place, 1.0f);
    pull.apply (world, scale, pose.positions[bone], pose.orientations[bone]);
}

void PuppetRig::pullRoot (
    const PuppetAnimationClip& clip, const PuppetLayerSample& sample, PoseChannel& pose, PoseParents& parents,
    const PoseTarget& target
) const {
    if (!this->hasRootMotion (clip) || target.weight == 0.0f) {
	return;
    }

    const auto& record = *clip.rootMotion;
    const glm::mat4 current
	= samplePuppetBoneChain (this->bones, *sample.clip, record.bone, sample.frame0, sample.frame1, sample.alpha);
    const auto pull = pullPuppetRoot (clip.flags, record.frames, current, target.weight);
    const bool two = parents.second.has_value ();

    if (target.first) {
	this->pullRootOf (pose, this->parentsOf (two ? parents.firstChoice : parents.base), record.bone, pull);
    }

    if (target.second && two) {
	this->pullRootOf (*parents.second, this->parentsOf (parents.secondChoice), record.bone, pull);
    }
}

// the way is reported whether or not the model has "rootmotion" on, only the object's move needs it (live probe
// root_motion.py: off keeps the model in place)
void PuppetRig::moveByRootMotion (const PuppetRootMotionSum& motion, PuppetRootMotionHost& host) {
    this->rootMotionDelta = glm::mat3 (host.rootMotionWorld ()) * motion.offset;
    this->rootMotionYawDelta = motion.yaw;

    if (!host.rootMotionEnabled ()) {
	return;
    }

    if ((motion.flags & 0x3800) != 0) {
	host.rootMotionMove (this->rootMotionDelta);
    }

    if ((motion.flags & 0x8000) != 0) {
	host.rootMotionTurn (turnPuppetRootMotion (host.rootMotionAngles (), motion.yaw));
    }
}

namespace {
float meanScale (const glm::mat4& object) {
    return (glm::length (glm::vec3 (object[0])) + glm::length (glm::vec3 (object[1]))
	    + glm::length (glm::vec3 (object[2])))
	/ 3.0f;
}
}

void PuppetRig::composePose (
    const std::vector<int>& parents, const std::vector<PuppetTrs>& locals, const glm::mat4& objectWorld,
    const float frameStep, const bool resting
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
    const float objectScale = meanScale (object);

    // model matrices (P+712) persist across frames like WE, the solver starts from last frame
    std::vector<glm::mat4> model = this->boneModel.size () == count ? this->boneModel : this->bindModel;
    model.resize (count, glm::mat4 (1.0f));
    std::vector<glm::mat4> scene (count);
    std::vector<glm::mat4> local (count);

    for (size_t i = 0; i < count; i++) {
	local[i] = resting ? this->bones[i].restLocal : composePuppetTrs (locals[i]);
    }

    std::vector<uint8_t> resolved (count, 0);
    std::vector<PuppetTrs> worldTrs (this->separatedTrs ? count : 0);
    std::vector<int> ikParents (this->hasIK ? count : 0);
    std::vector<PuppetBoneIK> ikSettings (this->hasIK ? count : 0);

    for (size_t i = 0; i < ikParents.size (); i++) {
	ikParents[i] = this->bones[i].parent;
	ikSettings[i] = this->bones[i].ik;
    }

    // constraints and the solver may have moved a bone since its parts were composed
    const auto partsOf = [&] (const size_t bone) -> const PuppetTrs& {
	if (composePuppetTrs (worldTrs[bone]) != model[bone]) {
	    worldTrs[bone] = decomposePuppetTrs (model[bone]);
	}

	return worldTrs[bone];
    };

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

	if (this->separatedTrs) {
	    worldTrs[index] = parented ? separatedPuppetChild (partsOf (parent), locals[index]) : locals[index];
	    model[index] = composePuppetTrs (worldTrs[index]);
	} else {
	    model[index] = parented ? model[parent] * local[index] : local[index];
	}

	for (const auto& rule : this->bones[index].rules) {
	    if (rule.target < count) {
		const float weight
		    = rule.weight < this->constraintWeights.size () ? this->constraintWeights[rule.weight] : 0.0f;
		model[index] = blendPuppetTransform (model[index], model[rule.target], weight);
	    }
	}

	scene[index] = object * model[index];
	const auto& physics = this->bones[index].physics;

	// the first frame has no earlier pose: nothing has moved, but the bones fall already
	if (physics.simulated ()) {
	    const glm::mat4 moved = stepPuppetBonePhysics (
		physics, this->physicsState[index], scene[index],
		hasPrevious ? this->physicsPreviousScene[index] : scene[index], dt, objectScale
	    );

	    if (this->separatedTrs) {
		worldTrs[index] = movePuppetTrs (partsOf (index), moved);
		model[index] = composePuppetTrs (worldTrs[index]);
	    } else {
		model[index] = model[index] * moved;
	    }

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

void PuppetRig::composePoses (
    const std::vector<PuppetTrs>& first, const std::vector<int>& firstParents, const std::vector<PuppetTrs>& second,
    const std::vector<int>& secondParents, const float mix, const glm::mat4& objectWorld, const float frameStep
) {
    const size_t count = first.size ();
    const bool hasPrevious = this->boneScene.size () == count;

    if (hasPrevious) {
	this->physicsPreviousScene = this->boneScene;
    }

    const float dt = std::max (frameStep, 0.0f);
    const float objectScale = meanScale (objectWorld);
    std::vector<PuppetTrs> parts;
    this->boneLocal.resize (count);
    this->boneScene.resize (count);

    if (this->separatedTrs) {
	parts = composePuppetTable (first, firstParents);
	const auto others = composePuppetTable (second, secondParents);
	this->boneModel.resize (count);

	for (size_t i = 0; i < count; i++) {
	    parts[i] = blendPuppetTrs (parts[i], others[i], mix);
	    this->boneModel[i] = composePuppetTrs (parts[i]);
	}
    } else {
	this->boneModel = composePuppetTableAffine (first, firstParents);
	const auto others = composePuppetTableAffine (second, secondParents);

	for (size_t i = 0; i < count; i++) {
	    this->boneModel[i] = this->boneModel[i] * (1.0f - mix) + others[i] * mix;
	}
    }

    // the blended bones have no parents any more, one moved by its physics leaves the others where they are
    for (size_t i = 0; i < count; i++) {
	this->boneLocal[i] = composePuppetTrs (first[i]);
	this->boneScene[i] = objectWorld * this->boneModel[i];

	if (!this->bones[i].physics.simulated ()) {
	    continue;
	}

	const glm::mat4 moved = stepPuppetBonePhysics (
	    this->bones[i].physics, this->physicsState[i], this->boneScene[i],
	    hasPrevious ? this->physicsPreviousScene[i] : this->boneScene[i], dt, objectScale
	);
	this->boneModel[i]
	    = this->separatedTrs ? composePuppetTrs (movePuppetTrs (parts[i], moved)) : this->boneModel[i] * moved;
	this->boneScene[i] = objectWorld * this->boneModel[i];
    }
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

	if (Maths::rayHitsBox (localOrigin, localDirection, this->bones[bone].capsuleExtents).has_value ()) {
	    return this->hitBoxName (bone);
	}
    }

    return std::nullopt;
}

bool PuppetRig::hasModelBoxes () const {
    return !this->bones.empty () && this->bones.front ().hasCapsule && this->boneModel.size () == this->bones.size ();
}

std::vector<PuppetRig::ModelBox> PuppetRig::modelBoxes (const glm::mat4& objectWorld) const {
    std::vector<ModelBox> boxes;

    if (!this->hasModelBoxes ()) {
	return boxes;
    }

    for (size_t bone = 0; bone < this->bones.size (); bone++) {
	if (this->heldBones.empty () || this->heldBones[bone]) {
	    boxes.push_back (
		{ .bone = static_cast<int> (bone),
		  .frame = objectWorld * this->boneModel[bone] * this->bones[bone].capsule,
		  .extents = this->bones[bone].capsuleExtents }
	    );
	}
    }

    return boxes;
}

std::optional<std::string> PuppetRig::modelHitBox (
    const glm::vec3& origin, const glm::vec3& direction, const glm::mat4& objectWorld, glm::vec3& local
) const {
    std::optional<std::string> name;
    float nearest = std::numeric_limits<float>::max ();

    for (const auto& box : this->modelBoxes (objectWorld)) {
	const glm::mat4 toBox = glm::inverse (box.frame);
	const glm::vec3 localOrigin = toBox * glm::vec4 (origin, 1.0f);
	const glm::vec3 localDirection = glm::normalize (glm::vec3 (toBox * glm::vec4 (direction, 0.0f)));
	const auto hit = Maths::rayHitsBox (localOrigin, localDirection, box.extents);

	if (hit.has_value () && *hit < nearest) {
	    nearest = *hit;
	    local = localOrigin + localDirection * nearest;
	    name = this->hitBoxName (box.bone);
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
