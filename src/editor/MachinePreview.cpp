#include "MachinePreview.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <set>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "WallpaperEngine/Editor/AnimationGraphWriter.h"
#include "WallpaperEngine/Render/Objects/PuppetRootMotion.h"

using nlohmann::json;
using namespace WallpaperEngine::Render::Objects;

namespace Editor {
namespace {
    glm::mat3 rotationOf (const glm::mat4& matrix) {
	glm::mat3 out { 1.0f };

	for (int axis = 0; axis < 3; axis++) {
	    const float length = glm::length (glm::vec3 (matrix[axis]));

	    if (length > 0.0f) {
		out[axis] = glm::vec3 (matrix[axis]) / length;
	    }
	}

	return out;
    }

    struct Placement {
	glm::vec3 position { 0.0f };
	glm::quat rotation { 1.0f, 0.0f, 0.0f, 0.0f };
	glm::vec3 scale { 0.0f };
	float weight = 0.0f;

	void add (const glm::mat4& local, float share) {
	    const auto [place, towards, size] = decomposePuppetTrs (local);

	    if (weight == 0.0f) {
		rotation = towards * share;
	    } else {
		rotation += (glm::dot (rotation, towards) < 0.0f ? -towards : towards) * share;
	    }

	    position += place * share;
	    scale += size * share;
	    weight += share;
	}

	[[nodiscard]] glm::mat4 matrix () const {
	    const glm::mat4 turned
		= glm::translate (glm::mat4 (1.0f), position / weight) * glm::mat4_cast (glm::normalize (rotation));

	    return glm::scale (turned, scale / weight);
	}
    };
}

std::vector<WallpaperEngine::Editor::GraphClip> MachinePreview::graphClips (const std::vector<Clip>& clips) {
    std::vector<WallpaperEngine::Editor::GraphClip> out;

    for (const Clip& source : clips) {
	auto& clip = out.emplace_back (source.id, source.fps, source.length);

	for (const auto& [frame, payload] : source.events) {
	    clip.events.emplace_back (static_cast<float> (frame) / std::max (source.fps, 0.001f), payload);
	}
    }

    return out;
}

MachinePreview::MachinePreview (const json& editor, std::vector<Clip> clips, std::vector<int> parents) :
    m_sources (std::move (clips)), m_parents (std::move (parents)) {
    const auto checked = graphClips (m_sources);

    for (const Clip& source : m_sources) {
	PuppetAnimationClip& clip = m_clips.emplace_back ();

	clip.id = source.id;
	clip.fps = source.fps;
	clip.frameCount = static_cast<uint32_t> (std::max (0, source.length));

	for (const auto& [frame, payload] : source.events) {
	    clip.addEvent (static_cast<float> (frame) / std::max (source.fps, 0.001f), payload);
	}
    }

    if (auto graph = PuppetAnimationGraph::read (
	    WallpaperEngine::Editor::writeAnimationGraph (editor.dump (), checked), checked.size ()
	)) {
	m_graph = std::move (*graph);
    }
}

int MachinePreview::targetIndex (const std::string& id) const {
    const auto& targets = m_layer->machine (m_graph).targets;
    const auto found
	= std::ranges::find_if (targets, [&id] (const auto& target) { return std::to_string (target.id) == id; });

    return found == targets.end () ? -1 : static_cast<int> (found - targets.begin ());
}

void MachinePreview::reset () {
    m_layer.reset ();
    m_blend.reset ();
    m_ended = false;
    m_offset = {};
    m_yaw = 0.0f;
}

bool MachinePreview::start (const std::string& machine, const std::string& target) {
    reset ();
    m_machine = machine;
    m_target = target;

    for (uint32_t m = 0; m < m_graph.machines.size (); m++) {
	const auto& entry = m_graph.machines[m];

	if (std::to_string (entry.id) != machine) {
	    continue;
	}

	for (uint32_t t = 0; t < entry.targets.size (); t++) {
	    if (std::to_string (entry.targets[t].id) == target) {
		m_layer = std::make_unique<PuppetMachineLayer> (m_graph, m_clips, m, t, std::random_device {}());
	    }
	}
    }

    if (m_layer == nullptr) {
	return false;
    }

    m_layer->trace ();

    for (size_t p = 0; p < m_graph.parameters.size (); p++) {
	m_layer->values.set (m_graph, p, m_graph.parameters[p].defaultValue);
    }

    step (0.0f);

    return true;
}

bool MachinePreview::startBlend (const std::string& blend) {
    reset ();

    for (size_t b = 0; b < m_graph.blendAnimations.size (); b++) {
	const auto& entry = m_graph.blendAnimations[b];

	if (std::to_string (entry.id) != blend || entry.samples.empty ()) {
	    continue;
	}

	PuppetGraphPlayer& player = m_blend.emplace ();
	player.blend = static_cast<int32_t> (b);
	player.clip = static_cast<int32_t> (entry.samples[entry.referenceSample].clip);

	const auto& clip = m_clips[static_cast<size_t> (player.clip)];

	player.frameTime = 1.0f / std::max (clip.fps, 0.001f);
	player.end = static_cast<float> (clip.frameCount) * player.frameTime;
	m_blendValues = {};

	for (const auto& parameter : m_graph.parameters) {
	    m_blendValues.values.push_back (parameter.defaultValue);
	}

	stepBlend (0.0f);

	return true;
    }

    return false;
}

void MachinePreview::stepBlend (const float seconds) {
    PuppetGraphPlayer& player = *m_blend;
    const float from = player.time;
    float laps = 0.0f;

    if (player.end > 0.0f) {
	const float to = from + seconds;

	laps = std::floor (to / player.end);
	player.time = to - laps * player.end;
    }

    m_frame = {};
    updatePuppetBlendWeights (m_graph, m_blendValues, player);
    appendPuppetPlayerSteps (m_graph, m_clips, player, from, player.time, laps, 1.0f, m_frame.steps);
    appendPuppetPlayerRecords (m_graph, m_clips, player, 1.0f, m_frame.records);
}

void MachinePreview::step (float seconds) {
    if (m_paused) {
	seconds = 0.0f;
    }

    if (m_blend.has_value ()) {
	stepBlend (seconds);
    } else if (m_layer != nullptr) {
	uint32_t flags = 0;
	std::vector<std::string> fired;

	m_frame = m_layer->update (m_graph, m_clips, seconds, flags, fired);
	m_ended = m_ended || m_frame.ended;
    }

    move (m_frame.steps);
}

bool MachinePreview::request (const std::string& target, bool force) {
    const int index = m_layer != nullptr ? targetIndex (target) : -1;

    if (index < 0) {
	return false;
    }

    m_ended = false;

    return m_layer->request (m_graph, m_clips, static_cast<uint32_t> (index), force, -1.0f);
}

void MachinePreview::force (const std::string& state) {
    if (m_layer == nullptr) {
	return;
    }

    const auto& states = m_layer->machine (m_graph).states;

    for (uint32_t at = 0; at < states.size (); at++) {
	if (std::to_string (states[at].id) == state) {
	    m_ended = false;
	    m_layer->force (m_graph, m_clips, at);
	}
    }
}

void MachinePreview::restart () {
    const auto kept = m_layer != nullptr ? m_layer->values : PuppetBlendValues {};

    if (start (m_machine, m_target) && kept.values.size () == m_layer->values.values.size ()) {
	m_layer->values = kept;
    }
}

void MachinePreview::setRootMotion (const bool on) {
    m_rootMotion = on;
    m_offset = {};
    m_yaw = 0.0f;
}

glm::mat4 MachinePreview::rootAt (const Clip& clip, const float frame) const {
    const auto at = [&clip] (const int wanted) {
	const auto last = static_cast<int> (clip.poses->size ()) - 1;

	return glm::make_mat4 ((
				   *clip.poses
	)[static_cast<size_t> (std::clamp (clip.start + wanted, 0, last))][static_cast<size_t> (clip.rootBone)]
				   .data ());
    };
    const int whole = static_cast<int> (std::floor (frame));
    const float share = frame - static_cast<float> (whole);
    const glm::mat4 from = at (whole), to = at (whole + 1);
    const glm::quat turn = glm::slerp (decomposePuppetTrs (from).rotation, decomposePuppetTrs (to).rotation, share);
    glm::mat4 out = glm::mat4_cast (turn);

    out[3] = glm::mix (from[3], to[3], share);

    return out;
}

namespace {
    PuppetRootMotionFrames framesOf (const glm::mat4& first, const glm::mat4& last) {
	PuppetRootMotionFrames frames { .first = first, .last = last };

	frames.inverseFirst = glm::inverse (glm::mat3 (frames.first));

	return frames;
    }
}

void MachinePreview::move (const std::vector<PuppetClipStep>& steps) {
    PuppetRootMotionSum motion;

    for (const PuppetClipStep& step : steps) {
	const Clip& clip = m_sources[step.clip];

	if (!m_rootMotion || !clip.moves () || (step.from == step.to && step.laps == 0.0f)) {
	    continue;
	}

	const auto poseAt = [&] (const float time) { return rootAt (clip, time * clip.fps); };

	motion.add (measurePuppetRootMotion (
	    clip.motionFlags, framesOf (rootAt (clip, 0.0f), rootAt (clip, static_cast<float> (clip.length))),
	    poseAt (step.from), poseAt (step.to), step.laps, step.weight
	));
    }

    glm::vec3 offset = glm::make_vec3 (m_offset.data ());

    offset += glm::mat3 (glm::rotate (glm::mat4 (1.0f), m_yaw, glm::vec3 (0, 1, 0))) * motion.offset;
    m_yaw += motion.yaw;

    if (reach > 0.0f && glm::length (offset) > reach) {
	offset = glm::vec3 (0.0f);
    }

    m_offset = { offset.x, offset.y, offset.z };
}

PuppetBlendValues* MachinePreview::values () {
    return m_layer != nullptr ? &m_layer->values : m_blend.has_value () ? &m_blendValues : nullptr;
}

void MachinePreview::setParameter (const std::string& id, float value) {
    PuppetBlendValues* now = values ();

    for (size_t p = 0; now != nullptr && p < m_graph.parameters.size (); p++) {
	if (std::to_string (m_graph.parameters[p].id) == id) {
	    now->set (m_graph, p, value);
	}
    }
}

std::vector<MachinePreview::Parameter> MachinePreview::parameters () const {
    const auto* now = const_cast<MachinePreview*> (this)->values ();
    std::vector<Parameter> out;
    std::set<int32_t> used;

    const auto use = [this, &used] (const int32_t blend) {
	const auto& entry = m_graph.blendAnimations[static_cast<size_t> (blend)];

	used.insert ({ entry.parameterX, entry.parameterY });
    };

    if (m_blend.has_value ()) {
	use (m_blend->blend);
    } else if (m_layer != nullptr) {
	for (const auto& state : m_layer->machine (m_graph).states) {
	    if ((state.flags & 2) != 0) {
		use (state.source);
	    }
	}
    }

    for (size_t p = 0; now != nullptr && p < now->values.size (); p++) {
	const auto& entry = m_graph.parameters[p];

	if (used.contains (static_cast<int32_t> (p))) {
	    out.push_back ({ std::to_string (entry.id), entry.name, entry.minimum, entry.maximum, now->values[p] });
	}
    }

    return out;
}

float MachinePreview::phase () const {
    return m_blend.has_value () && m_blend->end > 0.0f ? m_blend->time / m_blend->end : 0.0f;
}

std::vector<std::pair<uint64_t, float>> MachinePreview::weights () const {
    std::vector<std::pair<uint64_t, float>> out;

    out.reserve (m_frame.records.size ());
    for (const auto& record : m_frame.records) {
	out.emplace_back (m_sources[record.clip].id, record.weight);
    }

    return out;
}

std::vector<MachinePreview::Mixed> MachinePreview::mixed () const {
    std::vector<Mixed> out;

    if (!m_blend.has_value ()) {
	return out;
    }

    const auto& samples = m_graph.blendAnimations[static_cast<size_t> (m_blend->blend)].samples;

    for (const auto& [at, share] : m_blend->weights) {
	if (share > 0.0f) {
	    out.push_back ({ m_sources[samples[at].clip].id, samples[at].x, samples[at].y });
	}
    }

    return out;
}

MachinePreview::Status MachinePreview::status () const {
    Status out;

    if (m_layer == nullptr) {
	return out;
    }

    const auto& machine = m_layer->machine (m_graph);
    const auto now = m_layer->status (m_graph);

    out.state = state ();
    out.requested = now.requested;
    out.ended = m_ended;
    out.repetitions = now.repetitions;
    out.frame = m_layer->player ().time / m_layer->player ().frameTime;

    if (now.requested) {
	out.requestedTarget = std::to_string (machine.targets[m_layer->target ()].id);
	out.pendingTransition = now.pending ? std::to_string (*now.pending) : std::string ();
    }

    if (now.outgoing) {
	out.outgoing = std::to_string (machine.states[*now.outgoing].id);
	out.progress = now.progress;
    }

    return out;
}

std::vector<MachinePreview::Entry> MachinePreview::takeTrace () {
    std::vector<Entry> out;

    if (m_layer == nullptr) {
	return out;
    }

    const auto& machine = m_layer->machine (m_graph);

    for (const auto& entry : m_layer->takeTrace ()) {
	out.push_back (
	    { std::to_string (machine.states[entry.state].id),
	      entry.transition ? std::to_string (*entry.transition) : std::string () }
	);
    }

    return out;
}

std::string MachinePreview::state () const {
    if (m_layer == nullptr || m_layer->state () < 0) {
	return {};
    }

    return std::to_string (m_layer->machine (m_graph).states[static_cast<size_t> (m_layer->state ())].id);
}

// the root bone's place under its parent, put back to where the clip starts
glm::mat4
MachinePreview::pulled (const Pose& pose, const glm::mat4& first, const glm::mat4& last, const Clip& clip) const {
    const auto bone = static_cast<size_t> (clip.rootBone);
    const int parent = m_parents[bone];
    const glm::mat4 world = glm::make_mat4 (pose[bone].data ());
    const glm::mat4 above = parent < 0 ? glm::mat4 (1.0f) : glm::make_mat4 (pose[static_cast<size_t> (parent)].data ());
    const glm::mat4 local = glm::inverse (above) * world;
    const float scale = glm::length (glm::vec3 (above[0]));
    glm::mat4 turned (rotationOf (world));
    glm::mat4 frame (rotationOf (above));
    auto [position, rotation, size] = decomposePuppetTrs (local);

    turned[3] = world[3];
    frame[3] = above[3];
    pullPuppetRoot (clip.motionFlags, framesOf (first, last), turned, 1.0f).apply (frame, scale, position, rotation);

    return glm::scale (glm::translate (glm::mat4 (1.0f), position) * glm::mat4_cast (rotation), size);
}

MachinePreview::Pose MachinePreview::pose () const {
    std::vector<Placement> bones (m_parents.size ());

    for (const auto& record : m_frame.records) {
	const Clip& clip = m_sources[record.clip];

	if (clip.poses == nullptr || clip.poses->empty () || record.weight <= 0.0f) {
	    continue;
	}

	const std::array<std::pair<uint32_t, float>, 2> parts { std::pair { record.frame0, 1.0f - record.alpha },
								std::pair { record.frame1, record.alpha } };

	for (const auto& [frame, share] : parts) {
	    const size_t at = std::min (static_cast<size_t> (clip.start) + frame, clip.poses->size () - 1);
	    const Pose& pose = (*clip.poses)[at];
	    const auto root = clip.moves () && pose.size () == bones.size ()
		? pulled (pose, rootAt (clip, 0.0f), rootAt (clip, static_cast<float> (clip.length)), clip)
		: glm::mat4 (1.0f);

	    for (size_t bone = 0; share > 0.0f && bone < bones.size () && pose.size () == bones.size (); bone++) {
		const glm::mat4 world = glm::make_mat4 (pose[bone].data ());
		const int parent = m_parents[bone];
		const glm::mat4 local = clip.moves () && static_cast<int> (bone) == clip.rootBone ? root
		    : parent < 0                                                                  ? world
				 : glm::inverse (glm::make_mat4 (pose[static_cast<size_t> (parent)].data ())) * world;

		bones[bone].add (local, share * record.weight);
	    }
	}
    }

    if (std::ranges::any_of (bones, [] (const Placement& bone) { return bone.weight <= 0.0f; })) {
	return {};
    }

    std::vector<glm::mat4> worlds (bones.size ());
    std::vector<bool> known (bones.size ());
    Pose out (bones.size ());

    const auto resolve = [&] (auto&& self, size_t bone) -> const glm::mat4& {
	if (!known[bone]) {
	    const int parent = m_parents[bone];

	    known[bone] = true;
	    worlds[bone] = parent < 0 ? bones[bone].matrix ()
				      : self (self, static_cast<size_t> (parent)) * bones[bone].matrix ();
	}

	return worlds[bone];
    };

    const glm::mat4 placed = glm::rotate (
	glm::translate (glm::mat4 (1.0f), glm::make_vec3 (m_offset.data ())), m_yaw, glm::vec3 (0, 1, 0)
    );

    for (size_t bone = 0; bone < bones.size (); bone++) {
	const glm::mat4 world = placed * resolve (resolve, bone);

	std::copy_n (glm::value_ptr (world), 16, out[bone].begin ());
    }

    return out;
}
}
