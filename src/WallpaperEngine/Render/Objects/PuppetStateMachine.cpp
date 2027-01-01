#include "PuppetStateMachine.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

#include "PuppetRig.h"

using namespace WallpaperEngine::Render::Objects;

namespace {
constexpr uint32_t StateResumes = 1;
constexpr uint32_t StateBlends = 2;

constexpr uint32_t ExitTiming = 0x1F;
constexpr uint32_t ExitAfterCycle = 1;
constexpr uint32_t ExitAfterRepetitions = 2;
constexpr uint32_t ExitCommonMarker = 4;
constexpr uint32_t ExitNamedMarker = 8;
constexpr uint32_t ExitFixedTime = 16;
constexpr uint32_t Easing = 0xE0;
constexpr uint32_t DestinationStart = 0xF00;
constexpr uint32_t StartFixedTime = 0x100;
constexpr uint32_t StartNormalized = 0x200;
constexpr uint32_t StartPreserveCycle = 0x400;
constexpr uint32_t StartMatchMarkers = 0x800;
constexpr uint32_t CompletesRequest = 0x1000;

constexpr uint32_t NoTarget = 0xFFFFFFFF;
/** the bits a player keeps over a restart: paused and auto remove */
constexpr uint32_t KeptPlayerFlags = 0x28000000;

bool finite (float value) { return std::isfinite (value); }

// fmod onto 0..length, 0 for a length that is not usable
float wrap (float time, float length) {
    if (!finite (time) || !finite (length) || length <= 0.0f) {
	return 0.0f;
    }

    const float rest = std::fmod (time, length);
    return rest < 0.0f ? rest + length : rest;
}

float clamp01 (float value) {
    if (value >= 1.0f) {
	return 1.0f;
    }

    return value < 0.0f ? 0.0f : value;
}

float easing (uint32_t curve, float t) {
    switch (curve) {
	case 0:
	    return t;
	case 32:
	    return t * t;
	case 64:
	    return (2.0f - t) * t;
	default:
	    return (3.0f - (t + t)) * (t * t);
    }
}

float clipLength (const PuppetAnimationClip& clip) {
    return clip.fps > 0.0f ? static_cast<float> (clip.frameCount) / clip.fps : 0.0f;
}

int32_t stateClip (const PuppetAnimationGraph& graph, const PuppetStateMachine::State& state) {
    if ((state.flags & StateBlends) == 0) {
	return state.source;
    }

    const auto& blend = graph.blendAnimations[static_cast<size_t> (state.source)];
    return static_cast<int32_t> (blend.samples[blend.referenceSample].clip);
}

// the easing's mean over a step of a crossfade (WE 2.9.72 `sub_14031FA30`), 1 once the fade is over
float meanEasing (uint32_t curve, float from, float to) {
    if (to > 1.0f && from < 1.0f) {
	return (meanEasing (curve, from, 1.0f) * (1.0f - from) + (to - 1.0f)) / (to - from);
    }

    const float a = clamp01 (from);
    const float b = clamp01 (to);
    const float squares = a * a + a * b + b * b;

    switch (curve) {
	case 0:
	    return (a + b) * 0.5f;
	case 32:
	    return squares / 3.0f;
	case 64:
	    return a + b - squares / 3.0f;
	default:
	    return squares - (a * a * a + a * a * b + a * b * b + b * b * b) * 0.5f;
    }
}

float startOffset (const PuppetAnimationClip& clip) {
    return (clip.flags & 1) != 0 && clip.rootMotion.has_value () ? static_cast<float> (clip.rootMotion->startOffset)
								 : 0.0f;
}

// where a blend's sample is, in its own frames, when the blend's reference clip is at time: clips cut out of others
// are lined up by the offsets they start at
float sampleFrame (
    const PuppetAnimationClip& clip, const PuppetAnimationClip& reference, const PuppetGraphPlayer& player, float time
) {
    const bool usable = player.end > 0.00000011920929f;
    const float phase = usable ? clamp01 (time / player.end) : 0.0f;
    const float shift = usable ? startOffset (reference) * player.frameTime / player.end : 0.0f;
    const auto frames = static_cast<float> (clip.frameCount);
    const float frame = startOffset (clip) + (phase - shift) * frames;

    return (frame < 0.0f || frame > frames) && frames > 0.00000011920929f ? wrap (frame, frames) : frame;
}
}

PuppetLayerRecord WallpaperEngine::Render::Objects::puppetRecordAt (
    const PuppetAnimationClip& clip, uint32_t index, float frame, float weight
) {
    const auto frames = static_cast<float> (clip.frameCount);
    frame = std::min (frame, frames);
    frame = frame < 0.0f ? 0.0f : frame;

    const int last = static_cast<int> (clip.frameCount) - 1;
    const int whole = std::clamp (static_cast<int> (frame), 0, std::max (last, 0));

    return { .clip = index,
	     .frame0 = static_cast<uint32_t> (whole),
	     .frame1 = puppetNextSample (clip, static_cast<uint32_t> (whole)),
	     .alpha = frame - static_cast<float> (whole),
	     .weight = weight };
}

bool PuppetAnimationGraph::valid (size_t clipCount) const {
    for (const auto& parameter : this->parameters) {
	if (parameter.id == 0 || !finite (parameter.defaultValue) || !finite (parameter.minimum)
	    || !finite (parameter.maximum) || parameter.maximum <= parameter.minimum
	    || parameter.defaultValue < parameter.minimum || parameter.maximum < parameter.defaultValue) {
	    return false;
	}
    }

    const auto parameterIndex
	= [this] (int32_t index) { return index >= 0 && static_cast<size_t> (index) < this->parameters.size (); };

    for (const auto& blend : this->blendAnimations) {
	if (blend.samples.empty () || blend.referenceSample >= blend.samples.size ()
	    || !parameterIndex (blend.parameterX)
	    || (blend.type == PuppetBlendAnimation::Type::Plane && !parameterIndex (blend.parameterY))) {
	    return false;
	}

	for (const auto& sample : blend.samples) {
	    if (sample.clip >= clipCount) {
		return false;
	    }
	}

	for (const auto& triangle : blend.triangles) {
	    for (const auto corner : triangle) {
		if (corner >= blend.samples.size ()) {
		    return false;
		}
	    }
	}

	for (const auto& edge : blend.outline) {
	    if (edge[0] >= blend.samples.size () || edge[1] >= blend.samples.size ()) {
		return false;
	    }
	}
    }

    for (const auto& machine : this->machines) {
	if (machine.states.empty () || machine.targets.empty ()) {
	    return false;
	}

	for (const auto& target : machine.targets) {
	    if (target.entryState < 0 || static_cast<size_t> (target.entryState) >= machine.states.size ()) {
		return false;
	    }
	}

	for (const auto& state : machine.states) {
	    const size_t sources = (state.flags & StateBlends) != 0 ? this->blendAnimations.size () : clipCount;

	    if (!finite (state.playbackRate) || state.playbackRate <= 0.0f
		|| state.minimumAdditionalRepetitions > state.maximumAdditionalRepetitions) {
		return false;
	    }

	    if (state.source < 0 || static_cast<size_t> (state.source) >= sources
		|| static_cast<size_t> (state.firstTransition) + state.transitionCount > machine.transitions.size ()) {
		return false;
	    }
	}

	for (const auto& transition : machine.transitions) {
	    if (transition.destination >= machine.states.size ()
		|| (transition.target != -1 && static_cast<size_t> (transition.target) >= machine.targets.size ())) {
		return false;
	    }
	}
    }

    return true;
}

void PuppetAnimationGraph::normalize () {
    this->normalizedSamples.clear ();

    for (const auto& blend : this->blendAnimations) {
	auto& samples = this->normalizedSamples.emplace_back ();
	const auto& x = this->parameters[static_cast<size_t> (blend.parameterX)];
	const PuppetBlendParameter* y = blend.type == PuppetBlendAnimation::Type::Plane
	    ? &this->parameters[static_cast<size_t> (blend.parameterY)]
	    : nullptr;

	for (const auto& sample : blend.samples) {
	    samples.push_back (
		{ (sample.x - x.minimum) / (x.maximum - x.minimum),
		  y == nullptr ? 0.0f : (sample.y - y->minimum) / (y->maximum - y->minimum) }
	    );
	}
    }
}

bool PuppetBlendValues::set (const PuppetAnimationGraph& graph, size_t parameter, float value) {
    if (!finite (value) || parameter >= this->values.size () || parameter >= graph.parameters.size ()) {
	return false;
    }

    const auto& limits = graph.parameters[parameter];
    value = std::max (limits.minimum, std::min (value, limits.maximum));

    if (this->values[parameter] != value) {
	this->values[parameter] = value;
	this->version++;
    }

    return true;
}

namespace {
// WE 2.9.72 `sub_140322860`: samples without a weight are dropped, the rest adds up to 1, the heaviest first and of
// equal ones the later sample
void settleWeights (std::vector<std::pair<uint32_t, float>>& weights) {
    std::erase_if (weights, [] (const auto& entry) { return !(entry.second > 0.000001f); });

    float sum = 0.0f;
    for (const auto& entry : weights) {
	sum += entry.second;
    }

    if (sum <= 0.00000011920929f) {
	return;
    }

    for (auto& entry : weights) {
	entry.second /= sum;
    }

    std::ranges::stable_sort (weights, [] (const auto& a, const auto& b) {
	return a.second > b.second || (a.second == b.second && a.first > b.first);
    });
}
}

void WallpaperEngine::Render::Objects::updatePuppetBlendWeights (
    const PuppetAnimationGraph& graph, const PuppetBlendValues& values, PuppetGraphPlayer& player
) {
    if (player.blend < 0 || player.weightsVersion == values.version) {
	return;
    }

    player.weightsVersion = values.version;

    const auto& blend = graph.blendAnimations[static_cast<size_t> (player.blend)];
    const auto& samples = graph.normalizedSamples[static_cast<size_t> (player.blend)];
    const auto normalized = [&graph, &values] (int32_t index) {
	const auto& parameter = graph.parameters[static_cast<size_t> (index)];
	const float value = static_cast<size_t> (index) < values.values.size ()
	    ? values.values[static_cast<size_t> (index)]
	    : std::numeric_limits<float>::quiet_NaN ();
	return (value - parameter.minimum) / (parameter.maximum - parameter.minimum);
    };

    auto& weights = player.weights;
    weights.clear ();

    // the comparisons are WE's, a NaN value (never set) takes the same branches
    if (blend.type == PuppetBlendAnimation::Type::Linear) {
	const float x = normalized (blend.parameterX);
	const auto last = static_cast<uint32_t> (samples.size () - 1);

	if (last == 0 || samples[0][0] >= x) {
	    weights.emplace_back (0, 1.0f);
	} else if (x >= samples[last][0]) {
	    weights.emplace_back (last, 1.0f);
	} else {
	    uint32_t upper = 1;
	    while (x > samples[upper][0]) {
		upper++;
	    }

	    const float lower = samples[upper - 1][0];
	    const float t = (x - lower) / (samples[upper][0] - lower);
	    const float alpha = t < 1.0f ? (t < 0.0f ? 0.0f : t) : 1.0f;
	    weights.emplace_back (upper - 1, 1.0f - alpha);
	    weights.emplace_back (upper, alpha);
	}

	settleWeights (weights);
	return;
    }

    const float x = normalized (blend.parameterX);
    const float y = normalized (blend.parameterY);
    constexpr float tolerance = -0.0000099999997f;

    for (const auto& triangle : blend.triangles) {
	const auto& a = samples[triangle[0]];
	const auto& b = samples[triangle[2]];
	const auto& c = samples[triangle[1]];
	const float abx = b[0] - a[0];
	const float aby = b[1] - a[1];
	const float acx = c[0] - a[0];
	const float acy = c[1] - a[1];
	const float area = aby * acx - abx * acy;

	if (area == 0.0f) {
	    continue;
	}

	const float u = ((y - a[1]) * acx - (x - a[0]) * acy) * (1.0f / area);
	const float v = ((x - a[0]) * aby - (y - a[1]) * abx) * (1.0f / area);
	const float w = (1.0f - v) - u;

	if (w >= tolerance && v >= tolerance && u >= tolerance) {
	    weights.emplace_back (triangle[0], std::max (w, 0.0f));
	    weights.emplace_back (triangle[1], std::max (v, 0.0f));
	    weights.emplace_back (triangle[2], u >= 0.0f ? u : 0.0f);
	    settleWeights (weights);
	    return;
	}
    }

    uint32_t from = 0;
    uint32_t to = 0;
    float along = 0.0f;
    float nearest = std::numeric_limits<float>::max ();

    for (const auto& edge : blend.outline) {
	const auto& a = samples[edge[0]];
	const auto& b = samples[edge[1]];
	const float dx = b[0] - a[0];
	const float dy = b[1] - a[1];
	const float length = dy * dy + dx * dx;
	float t = 0.0f;

	if (length > 0.0f) {
	    t = ((x - a[0]) * dx + (y - a[1]) * dy) / length;
	    t = t >= 1.0f ? 1.0f : (t < 0.0f ? 0.0f : t);
	}

	const float px = x - (dx * t + a[0]);
	const float py = y - (dy * t + a[1]);

	if (px * px + py * py < nearest) {
	    nearest = px * px + py * py;
	    from = edge[0];
	    to = edge[1];
	    along = t;
	}
    }

    weights.emplace_back (from, 1.0f - along);
    weights.emplace_back (to, along);
    settleWeights (weights);
}

size_t WallpaperEngine::Render::Objects::appendPuppetPlayerRecords (
    const PuppetAnimationGraph& graph, const std::vector<PuppetAnimationClip>& clips, const PuppetGraphPlayer& player,
    float weight, std::vector<PuppetLayerRecord>& records
) {
    const size_t first = records.size ();

    if (player.clip < 0) {
	return first;
    }

    if (player.blend < 0) {
	const auto& clip = clips[static_cast<size_t> (player.clip)];
	records.push_back (
	    puppetRecordAt (clip, static_cast<uint32_t> (player.clip), player.time / player.frameTime, weight)
	);
	return first;
    }

    // every sample at the player's phase, frames counted in the sample's own clip
    const auto& blend = graph.blendAnimations[static_cast<size_t> (player.blend)];
    size_t main = first;
    float largest = -1.0f;

    for (const auto& [sample, share] : player.weights) {
	if (share >= largest) {
	    largest = share;
	    main = records.size ();
	}

	const uint32_t index = blend.samples[sample].clip;
	const auto& clip = clips[index];
	const float frame = sampleFrame (clip, clips[static_cast<size_t> (player.clip)], player, player.time);

	records.push_back (puppetRecordAt (clip, index, frame, weight * share));
    }

    return main;
}

void WallpaperEngine::Render::Objects::appendPuppetPlayerSteps (
    const PuppetAnimationGraph& graph, const std::vector<PuppetAnimationClip>& clips, const PuppetGraphPlayer& player,
    float from, float to, float wholeLaps, float weight, std::vector<PuppetClipStep>& steps
) {
    if (player.clip < 0 || weight == 0.0f) {
	return;
    }

    if (player.blend < 0) {
	steps.push_back (
	    { .clip = static_cast<uint32_t> (player.clip), .from = from, .to = to, .laps = wholeLaps, .weight = weight }
	);
	return;
    }

    const auto phase
	= [&player] (float time) { return player.end > 0.00000011920929f ? clamp01 (time / player.end) : 0.0f; };
    const auto& reference = clips[static_cast<size_t> (player.clip)];
    const auto& blend = graph.blendAnimations[static_cast<size_t> (player.blend)];

    for (const auto& [sample, share] : player.weights) {
	const uint32_t index = blend.samples[sample].clip;
	const auto& clip = clips[index];
	const float length = clipLength (clip);

	if (length <= 0.0f) {
	    continue;
	}

	const auto frames = static_cast<float> (clip.frameCount);
	const auto at = [&] (float time) {
	    return std::max (0.0f, std::min (sampleFrame (clip, reference, player, time), frames)) / clip.fps;
	};
	const float start = at (from);
	const float end = at (to);

	// a sample may pass its own end while the reference clip doesn't
	steps.push_back (
	    { .clip = index,
	      .from = start,
	      .to = end,
	      .laps = std::round (phase (to) - phase (from) + wholeLaps - (end - start) / length),
	      .weight = weight * share }
	);
    }
}

PuppetMachineLayer::PuppetMachineLayer (
    const PuppetAnimationGraph& graph, const Clips& clips, uint32_t machine, uint32_t target, uint32_t seed
) : m_machine (machine), m_target (target), m_random (seed) {
    const auto& states = graph.machines[machine].states;

    // the parameter values exist once a state blends, NaN until a value is set
    if (std::ranges::any_of (states, [] (const auto& state) { return (state.flags & StateBlends) != 0; })) {
	this->values.values.assign (graph.parameters.size (), std::numeric_limits<float>::quiet_NaN ());
    }

    const auto entry = static_cast<uint32_t> (graph.machines[machine].targets[target].entryState);
    this->enter (graph, clips, entry, nullptr, 0.0f, 0, nullptr);
}

const PuppetStateMachine& PuppetMachineLayer::machine (const PuppetAnimationGraph& graph) const {
    return graph.machines[this->m_machine];
}

void PuppetMachineLayer::clearRequest () {
    this->m_pending = -1;
    this->m_requestBlend = -1.0f;
    this->m_request = RequestNone;
}

void PuppetMachineLayer::endFade () {
    this->m_previous = {};
    this->m_fadeElapsed = 0.0f;
    this->m_fadeDuration = 0.0f;
    this->m_curve = 0;
}

void PuppetMachineLayer::start (
    const PuppetAnimationGraph& graph, const Clips& clips, PuppetGraphPlayer& player, uint32_t state
) const {
    const auto& entry = this->machine (graph).states[state];
    const uint32_t kept = player.flags & KeptPlayerFlags;

    player.blend = (entry.flags & StateBlends) != 0 ? entry.source : -1;
    player.clip = stateClip (graph, entry);
    player.weights.clear ();
    player.weightsVersion = -1;
    player.time = 0.0f;
    player.frameTime = 1.0f;

    // a machine's players are plain loops, the machine decides what follows their end
    const auto& clip = clips[static_cast<size_t> (player.clip)];
    if (clip.fps > 0.0f) {
	player.end = clipLength (clip);

	if (player.end > 0.0f) {
	    player.flags = 0;
	    player.frameTime = 1.0f / clip.fps;
	}
    }

    player.flags |= kept;
}

void PuppetMachineLayer::step (
    const PuppetAnimationGraph& graph, const Clips& clips, PuppetGraphPlayer& player, float delta, float stopAt,
    bool atExit, std::vector<std::string>* events, float weight, std::vector<PuppetClipStep>& steps
) const {
    if (delta <= 0.0f || player.end <= 0.0f || (player.flags & (PuppetClockPaused | PuppetClockStopped)) != 0) {
	return;
    }

    const float from = player.time;
    float to = std::max (0.0f, std::min (from + delta, player.end));

    if (stopAt >= 0.0f) {
	to = stopAt;
    }

    if (to == from && to < player.end) {
	return;
    }

    if (events != nullptr) {
	const auto& clip = clips[static_cast<size_t> (player.clip)];
	firePuppetClipEvents (
	    clip, player.frameTime, player.end, from, to, from > to, true, atExit || to >= player.end, *events
	);
    }

    if (to != from) {
	updatePuppetBlendWeights (graph, this->values, player);
	appendPuppetPlayerSteps (graph, clips, player, from, to, 0.0f, weight, steps);
    }

    player.time = to;
    player.flags = to < player.end ? player.flags & ~PuppetClockStopped : player.flags | PuppetClockStopped;
}

std::pair<uint32_t, uint32_t>
PuppetMachineLayer::transitionsTo (const PuppetStateMachine& machine, uint32_t target) const {
    const auto& state = machine.states[static_cast<size_t> (this->m_state)];
    uint32_t first = 0;
    uint32_t count = 0;

    // sorted by target, the automatic ones (-1) last
    for (uint32_t index = 0; index < state.transitionCount; index++) {
	const uint32_t transition = state.firstTransition + index;
	const auto other = static_cast<uint32_t> (machine.transitions[transition].target);

	if (other == target) {
	    if (count == 0) {
		first = transition;
	    }
	    count++;
	} else if (other > target) {
	    break;
	}
    }

    return { first, count };
}

uint32_t PuppetMachineLayer::pick (const PuppetStateMachine& machine, std::pair<uint32_t, uint32_t> range) {
    const auto [first, count] = range;

    if (count == 1) {
	return first;
    }

    float total = 0.0f;
    for (uint32_t index = 0; index < count; index++) {
	total += machine.transitions[first + index].weight;
    }

    const float threshold = static_cast<float> (this->m_random () >> 8) * 0.000000059604645f * total;
    float sum = 0.0f;

    for (uint32_t index = 0; index < count; index++) {
	sum += machine.transitions[first + index].weight;

	if (sum > threshold) {
	    return first + index;
	}
    }

    return first + count - 1;
}

// where the pending request's transition may leave the current clip, its end when no marker fits
bool PuppetMachineLayer::exitPoint (const PuppetAnimationGraph& graph, const Clips& clips, float& at) const {
    if (this->m_request == RequestNone || this->m_pending == -1) {
	return false;
    }

    const auto& machine = this->machine (graph);
    const auto& transition = machine.transitions[static_cast<size_t> (this->m_pending)];
    const uint32_t timing = transition.flags & ExitTiming;

    if (timing != ExitCommonMarker && timing != ExitNamedMarker && timing != ExitFixedTime) {
	return false;
    }

    const float end = this->m_current.end;
    const float now = std::max (0.0f, std::min (this->m_current.time, end));

    if (timing == ExitFixedTime) {
	const float offset = transition.exitOffset;
	at = finite (offset) && offset >= 0.0f && end >= offset ? offset : end;
	return true;
    }

    const auto& clip = clips[static_cast<size_t> (this->m_current.clip)];
    const PuppetAnimationClip* destination = nullptr;
    float destinationEnd = 0.0f;

    if (timing == ExitCommonMarker) {
	const auto& state = machine.states[transition.destination];
	destination = &clips[static_cast<size_t> (stateClip (graph, state))];
	destinationEnd = clipLength (*destination);
    }

    bool found = false;
    float best = 0.0f;

    for (const auto& event : clip.markers) {
	if (timing == ExitNamedMarker && event.payload != transition.exitMarker) {
	    continue;
	}

	if (destination != nullptr) {
	    const bool shared
		= std::ranges::any_of (destination->markers, [&event, destinationEnd] (const auto& other) {
		      return other.payload == event.payload && finite (other.time) && other.time >= 0.0f
			  && destinationEnd >= other.time;
		  });

	    if (!shared) {
		continue;
	    }
	}

	const float time = event.time;
	if (!finite (time) || time < 0.0f || end < time) {
	    continue;
	}

	const float distance = now <= time ? time - now : (end - now) + time;

	if (!found || best > distance) {
	    best = distance;
	    found = true;
	    at = time;
	}
    }

    if (!found) {
	at = end;
    }

    return true;
}

// "match markers": the source phase between its nearest shared markers, laid onto the destination's markers
bool PuppetMachineLayer::matchMarkers (
    const Clips& clips, const int32_t fromClip, float fromTime, float fromEnd, float& time
) const {
    struct Pair {
	const std::string* name = nullptr;
	float source = 0.0f;
	float destination = 0.0f;
    };

    const auto& source = clips[static_cast<size_t> (fromClip)];
    const auto& destination = clips[static_cast<size_t> (this->m_current.clip)];
    const float toEnd = this->m_current.end;

    // 1 paired, 0 not in the destination, 2 ambiguous or out of range (the whole match is off)
    const auto pairOf = [&] (const PuppetClipEvent& event, Pair& pair) {
	const PuppetClipEvent* match = nullptr;

	for (const auto& other : destination.markers) {
	    if (other.payload == event.payload) {
		if (match != nullptr) {
		    return 2;
		}
		match = &other;
	    }
	}

	if (match == nullptr) {
	    return 0;
	}

	for (const auto& other : source.markers) {
	    if (&other != &event && other.payload == event.payload) {
		return 2;
	    }
	}

	if (!finite (event.time) || event.time < 0.0f || fromEnd < event.time) {
	    return 2;
	}

	if (!finite (match->time) || match->time < 0.0f || toEnd < match->time) {
	    return 2;
	}

	pair = { &event.payload, wrap (event.time, fromEnd), wrap (match->time, toEnd) };
	return 1;
    };

    const auto earlier = [] (const Pair& a, const Pair& b) {
	return a.source < b.source || (a.source == b.source && *a.name < *b.name);
    };

    const float now = wrap (fromTime, fromEnd);
    std::optional<Pair> first;
    std::optional<Pair> last;
    std::optional<Pair> next;
    std::optional<Pair> previous;

    for (const auto& event : source.markers) {
	Pair pair;
	const int result = pairOf (event, pair);

	if (result == 2) {
	    return false;
	}

	if (result == 0) {
	    continue;
	}

	if (!first || earlier (pair, *first)) {
	    first = pair;
	}

	if (!last || last->source < pair.source || (last->source == pair.source && *last->name < *pair.name)) {
	    last = pair;
	}

	if (now < pair.source) {
	    if (!next || earlier (pair, *next)) {
		next = pair;
	    }
	} else if (
	    !previous || pair.source > previous->source
	    || (pair.source == previous->source && *previous->name < *pair.name)
	) {
	    previous = pair;
	}
    }

    if (!first) {
	return false;
    }

    if (!previous) {
	previous = last;
    }

    if (!next) {
	next = first;
    }

    float span = next->source - previous->source;
    if (span < 0.0f) {
	span += fromEnd;
    }
    if (span == 0.0f && *previous->name == *next->name) {
	span = fromEnd;
    }
    if (span <= 0.0f) {
	return false;
    }

    float offset = now - previous->source;
    if (offset < 0.0f) {
	offset += fromEnd;
    }

    float progress = clamp01 (offset / span);
    const Pair anchor = progress >= 0.5f ? *next : *previous;

    if (progress >= 0.5f) {
	progress -= 1.0f;
    }

    const bool forwards = progress >= 0.0f;
    std::optional<Pair> neighbour;
    std::optional<Pair> outer;

    for (const auto& event : source.markers) {
	Pair pair;

	if (pairOf (event, pair) != 1) {
	    continue;
	}

	const auto before = [] (const Pair& a, const Pair& b) {
	    return a.destination < b.destination || (a.destination == b.destination && *a.name < *b.name);
	};

	// forwards: the first destination marker after the anchor, wrapping to the first one; backwards the last one
	// before it, wrapping to the last one
	if (forwards ? before (anchor, pair) : before (pair, anchor)) {
	    if (!neighbour || (forwards ? before (pair, *neighbour) : before (*neighbour, pair))) {
		neighbour = pair;
	    }
	}

	if (!outer || (forwards ? before (pair, *outer) : before (*outer, pair))) {
	    outer = pair;
	}
    }

    if (!neighbour) {
	neighbour = outer;
    }

    float gap = forwards ? neighbour->destination - anchor.destination : anchor.destination - neighbour->destination;
    if (gap < 0.0f) {
	gap += toEnd;
    }
    if (gap == 0.0f && *anchor.name == *neighbour->name) {
	gap = toEnd;
    }
    if (gap <= 0.0f) {
	return false;
    }

    time = wrap (gap * progress + anchor.destination, toEnd);
    return true;
}

// WE's state change: keeps resume points, starts a crossfade from the old player, picks the start time, fires the
// old state's exit and the new state's entry events. mode 0 scene start, 1 forced request, 2 / 3 request routing,
// 4 automatic transition
void PuppetMachineLayer::enter (
    const PuppetAnimationGraph& graph, const Clips& clips, uint32_t state,
    const PuppetStateMachine::Transition* transition, float blend, int mode, std::vector<std::string>* events
) {
    const auto& machine = this->machine (graph);
    const auto& states = machine.states;
    const int32_t previous = this->m_state;
    const float previousTime = this->m_current.time;
    const float previousEnd = this->m_current.end;
    const int32_t previousClip = this->m_current.clip;
    const uint32_t start = transition != nullptr ? transition->flags & DestinationStart : 0;
    const bool routing = mode >= 1 && mode <= 3;
    const auto stateIndex = static_cast<int32_t> (state);

    bool silent = false;
    bool keep = false;
    std::optional<Resume> resumed;

    if (mode == 4 && stateIndex == previous) {
	silent = true;
    } else {
	bool remember = mode == 3 || mode == 4;

	// a request that lands on a state playing the same source goes on playing it
	if (mode == 2) {
	    remember = true;

	    if (previous != -1
		&& (start == 0
		    || ((start == StartPreserveCycle || start == StartMatchMarkers)
			&& (this->m_current.flags & PuppetClockStopped) == 0))) {
		const auto& from = states[static_cast<size_t> (previous)];
		const auto& to = states[state];
		keep = (from.flags & StateBlends) == (to.flags & StateBlends) && from.source == to.source;
	    }
	}

	if (remember && !(routing && previous == stateIndex)) {
	    if (previous != -1) {
		const bool done
		    = (this->m_current.flags & PuppetClockStopped) != 0 || this->m_current.time >= this->m_current.end;
		const auto found = std::ranges::find (this->m_resume, static_cast<uint32_t> (previous), &Resume::state);

		if ((states[static_cast<size_t> (previous)].flags & StateResumes) != 0
		    && (!done || this->m_repetitions != 0)) {
		    auto& entry = found != this->m_resume.end () ? *found : this->m_resume.emplace_back ();
		    entry.state = static_cast<uint32_t> (previous);
		    entry.time = done ? -1.0f : this->m_current.time;
		    entry.repetitions = done ? this->m_repetitions - 1 : this->m_repetitions;
		} else if (found != this->m_resume.end ()) {
		    *found = this->m_resume.back ();
		    this->m_resume.pop_back ();
		}
	    }

	    if (!keep && start == 0 && (states[state].flags & StateResumes) != 0) {
		const auto found = std::ranges::find (this->m_resume, state, &Resume::state);

		if (found != this->m_resume.end ()) {
		    resumed = *found;
		}
	    }
	}
    }

    const int32_t clip = stateClip (graph, states[state]);
    const bool fading = this->m_fadeDuration > this->m_fadeElapsed;
    const bool untouched = transition != nullptr && !routing && blend == 0.0f && start == 0 && previous == stateIndex
	&& previousClip == clip && fading;

    if (!untouched && !keep) {
	const auto& target = clips[static_cast<size_t> (clip)];
	float duration = clipLength (target) / states[state].playbackRate * 0.5f;
	duration = std::min (blend, duration);

	if (duration <= 0.0f || previousClip < 0 || previous == -1) {
	    this->endFade ();
	} else {
	    std::swap (this->m_previous, this->m_current);
	    this->m_outgoing = previous;
	    this->m_fadeElapsed = 0.0f;
	    this->m_fadeDuration = duration;
	    this->m_curve = transition != nullptr ? transition->flags & Easing : 0;
	}
    }

    if (this->m_traced) {
	this->m_trace.push_back (
	    { state, this->m_target, transition != nullptr ? std::optional (transition->id) : std::nullopt,
	      mode == 2 || mode == 3 }
	);
    }

    this->m_state = stateIndex;

    this->m_repetitions = resumed ? resumed->repetitions : this->drawRepetitions (states[state]);
    this->m_ended = false;

    if (!keep) {
	this->start (graph, clips, this->m_current, state);
    }

    if (resumed && resumed->time >= 0.0f) {
	this->m_current.time = std::max (0.0f, std::min (resumed->time, this->m_current.end));
    }

    if (!keep && start != 0 && transition != nullptr) {
	const float end = this->m_current.end;
	const float offset = transition->destinationOffset;
	float time = 0.0f;
	bool preserve = false;

	if (start == StartFixedTime) {
	    time = std::min (offset, end);
	    time = time >= 0.0f ? time : 0.0f;
	} else if (start == StartNormalized) {
	    const float share = std::min (offset, 1.0f);
	    time = end * (share >= 0.0f ? share : 0.0f);
	} else if (start == StartPreserveCycle || previousClip < 0) {
	    preserve = true;
	} else {
	    preserve = !this->matchMarkers (clips, previousClip, previousTime, previousEnd, time);
	}

	if (preserve) {
	    time = previousEnd > 0.0f ? wrap (previousTime, previousEnd) / previousEnd * end : 0.0f;
	}

	this->m_current.time = time;
    }

    if (!silent) {
	auto& out = events != nullptr ? *events : this->m_queued;

	if (previous != -1) {
	    const auto& exits = states[static_cast<size_t> (previous)].exitEvents;
	    out.insert (out.end (), exits.begin (), exits.end ());
	}

	const auto& entries = states[state].entryEvents;
	out.insert (out.end (), entries.begin (), entries.end ());

	if (const auto found = std::ranges::find (this->m_resume, state, &Resume::state);
	    found != this->m_resume.end ()) {
	    *found = this->m_resume.back ();
	    this->m_resume.pop_back ();
	}
    }

    if (this->m_request != RequestNone && machine.targets[this->m_target].entryState == stateIndex) {
	this->clearRequest ();
    }
}

// a pending request takes the current state's transitions labelled with its target when their exit timing fits the
// phase: 0 any time, 1 at the end of a cycle with repetitions left, 2 at the state's end, 3 at the exit point.
// 0 nothing taken, 1 taken, 2 stop (loop guard)
int PuppetMachineLayer::evaluate (
    const PuppetAnimationGraph& graph, const Clips& clips, int phase, std::vector<std::string>* events
) {
    const auto& machine = this->machine (graph);
    int result = 0;
    uint32_t taken = 0;

    while (this->m_request != RequestNone) {
	const int32_t entry = machine.targets[this->m_target].entryState;

	if (this->m_request == RequestRouting && entry == this->m_state) {
	    this->clearRequest ();
	    return result;
	}

	const auto range = this->transitionsTo (machine, this->m_target);

	if (range.second == 0) {
	    if (entry == this->m_state) {
		this->clearRequest ();
	    }
	    return result;
	}

	if (this->m_pending == -1) {
	    this->m_pending = static_cast<int32_t> (this->pick (machine, range));
	}

	const auto& transition = machine.transitions[static_cast<size_t> (this->m_pending)];
	const uint32_t timing = transition.flags & ExitTiming;
	const bool now = timing == 0 || (timing == ExitAfterCycle && (phase == 1 || phase == 2))
	    || (timing == ExitAfterRepetitions && phase == 2)
	    || ((timing == ExitCommonMarker || timing == ExitNamedMarker || timing == ExitFixedTime) && phase == 3);

	if (!now) {
	    return result;
	}

	this->m_request = RequestRouting;
	const float blend = this->m_requestBlend >= 0.0f ? this->m_requestBlend : transition.blendDuration;
	const bool completes = (transition.flags & CompletesRequest) != 0;

	if (timing == 0 && static_cast<int32_t> (transition.destination) == this->m_state) {
	    if (completes) {
		this->clearRequest ();
	    }
	    return result;
	}

	this->m_pending = -1;
	this->enter (graph, clips, transition.destination, &transition, blend, timing != 0 ? 3 : 2, events);

	if (completes) {
	    this->clearRequest ();
	    return 1;
	}

	if (++taken > machine.states.size ()) {
	    return 2;
	}

	result = 1;
	phase = 0;
    }

    return result;
}

bool PuppetMachineLayer::request (
    const PuppetAnimationGraph& graph, const Clips& clips, uint32_t target, bool force, float blend
) {
    if (!force && this->m_request != RequestNone && this->m_target == target) {
	return true;
    }

    this->m_target = target;
    this->m_pending = -1;

    if (force) {
	const auto entry = static_cast<uint32_t> (this->machine (graph).targets[target].entryState);
	this->force (graph, clips, entry, std::max (0.0f, blend));
	return true;
    }

    this->m_requestBlend = blend;
    this->m_request = RequestQueued;

    int phase = 0;
    if ((this->m_current.flags & PuppetClockStopped) != 0) {
	phase = this->m_repetitions != 0 ? 1 : 2;
    }

    return this->evaluate (graph, clips, phase, nullptr) != 2;
}

std::vector<uint32_t> PuppetMachineLayer::availableTargets (const PuppetAnimationGraph& graph, int32_t state) const {
    const auto& machine = this->machine (graph);
    std::vector<uint32_t> targets;

    if (state < 0 || static_cast<size_t> (state) >= machine.states.size ()) {
	return targets;
    }

    const auto& entry = machine.states[static_cast<size_t> (state)];
    uint32_t last = NoTarget;

    for (uint32_t index = 0; index < entry.transitionCount; index++) {
	const auto target = static_cast<uint32_t> (machine.transitions[entry.firstTransition + index].target);

	if (target == NoTarget) {
	    break;
	}

	if (target != last) {
	    targets.push_back (target);
	    last = target;
	}
    }

    return targets;
}

bool PuppetMachineLayer::mayFadeOut (const PuppetAnimationGraph& graph) const {
    if (this->m_fadeDuration > this->m_fadeElapsed || this->m_repetitions != 0) {
	return false;
    }

    const auto& machine = this->machine (graph);
    const auto& state = machine.states[static_cast<size_t> (this->m_state)];

    return state.transitionCount == 0
	|| machine.transitions[state.firstTransition + state.transitionCount - 1u].target != -1;
}

uint32_t PuppetMachineLayer::drawRepetitions (const PuppetStateMachine::State& state) {
    if (state.minimumAdditionalRepetitions == state.maximumAdditionalRepetitions) {
	return state.minimumAdditionalRepetitions;
    }

    std::uniform_int_distribution<uint32_t> repetitions (
	state.minimumAdditionalRepetitions, state.maximumAdditionalRepetitions
    );
    return repetitions (this->m_random);
}

void PuppetMachineLayer::stop () {
    this->m_scriptStopped = true;
    this->m_resume.clear ();
}

void PuppetMachineLayer::play (const PuppetAnimationGraph& graph, const bool layerStopped) {
    if (!this->m_scriptStopped && !layerStopped) {
	return;
    }

    this->m_resume.clear ();
    this->m_repetitions = this->drawRepetitions (this->machine (graph).states[static_cast<size_t> (this->m_state)]);
    this->m_ended = false;
    this->m_scriptStopped = false;
}

void PuppetMachineLayer::force (
    const PuppetAnimationGraph& graph, const Clips& clips, const uint32_t state, const float blend
) {
    this->clearRequest ();
    this->m_resume.clear ();
    this->enter (graph, clips, state, nullptr, blend, 1, nullptr);
}

PuppetMachineLayer::Status PuppetMachineLayer::status (const PuppetAnimationGraph& graph) const {
    Status status;

    status.requested = this->m_request != RequestNone;
    status.repetitions = this->m_repetitions;

    if (status.requested && this->m_pending >= 0) {
	status.pending = this->machine (graph).transitions[static_cast<size_t> (this->m_pending)].id;
    }

    if (this->m_fadeDuration > this->m_fadeElapsed && this->m_outgoing >= 0) {
	status.outgoing = static_cast<uint32_t> (this->m_outgoing);
	status.progress = clamp01 (this->m_fadeElapsed / this->m_fadeDuration);
    }

    return status;
}

PuppetMachineLayer::Frame PuppetMachineLayer::update (
    const PuppetAnimationGraph& graph, const Clips& clips, float dt, uint32_t& layerFlags,
    std::vector<std::string>& fired
) {
    Frame frame;
    const auto& machine = this->machine (graph);

    fired.insert (fired.end (), this->m_queued.begin (), this->m_queued.end ());
    this->m_queued.clear ();

    // the layer's play / pause / stop / setFrame act on the current player like on WE's layer +264
    constexpr uint32_t scripted = PuppetClockPaused | PuppetClockStopped | PuppetClockFrameSet;
    this->m_current.flags = (this->m_current.flags & ~scripted) | (layerFlags & scripted);

    float rest = std::max (0.0f, dt);

    if ((this->m_current.flags & (PuppetClockPaused | PuppetClockStopped)) == 0) {
	this->m_elapsed += rest;
    }

    float exit = 0.0f;
    bool hold = (this->m_current.flags & PuppetClockFrameSet) != 0 && !this->exitPoint (graph, clips, exit);
    this->m_current.flags &= ~PuppetClockFrameSet;

    bool again = false;
    bool holding = false;
    uint32_t guard = 0;

    // a script may set any rate, a frame of a huge one goes through the states millions of times
    for (int rounds = 0; (rest > 0.0f || again) && rounds < 1024; rounds++) {
	if ((this->m_current.flags & PuppetClockPaused) != 0) {
	    break;
	}

	const auto& state = machine.states[static_cast<size_t> (this->m_state)];
	int reason = 0;
	float advance = rest;
	float stopAt = -1.0f;

	if (!hold) {
	    const float toEnd = (this->m_current.flags & PuppetClockStopped) != 0
		? 0.0f
		: std::max (this->m_current.end - this->m_current.time, 0.0f) / state.playbackRate;

	    if (rest >= toEnd) {
		stopAt = this->m_current.end;
		reason = 1;
		advance = toEnd;
	    }

	    if (this->exitPoint (graph, clips, exit)) {
		const bool ahead = this->m_current.time <= exit;
		const float span
		    = ahead ? exit - this->m_current.time : std::max (this->m_current.end - this->m_current.time, 0.0f);
		const float toExit = span / state.playbackRate;

		if (advance >= toExit) {
		    advance = toExit;
		    reason = ahead ? 3 : 2;
		    stopAt = ahead ? exit : this->m_current.end;
		}
	    }
	}

	hold = false;
	const float left = rest - advance;

	if (rest > left) {
	    guard = 0;
	}

	if (advance > 0.0f) {
	    if (this->m_fadeDuration <= this->m_fadeElapsed) {
		this->step (
		    graph, clips, this->m_current, state.playbackRate * advance, stopAt, reason == 3, &fired, 1.0f,
		    frame.steps
		);
	    } else {
		const float share = clamp01 (meanEasing (
		    this->m_curve, clamp01 (this->m_fadeElapsed / this->m_fadeDuration),
		    (this->m_fadeElapsed + advance) / this->m_fadeDuration
		));

		this->step (
		    graph, clips, this->m_previous,
		    advance * machine.states[static_cast<size_t> (this->m_outgoing)].playbackRate, -1.0f, false,
		    nullptr, 1.0f - share, frame.steps
		);
		this->step (
		    graph, clips, this->m_current, state.playbackRate * advance, stopAt, reason == 3, &fired, share,
		    frame.steps
		);
		this->m_fadeElapsed += advance;

		if (this->m_fadeElapsed >= this->m_fadeDuration) {
		    this->endFade ();
		}
	    }
	}

	rest = left >= 0.0f ? left : 0.0f;
	again = false;

	if (reason == 0) {
	    break;
	}

	if (reason == 2) {
	    this->start (graph, clips, this->m_current, static_cast<uint32_t> (this->m_state));
	    again = true;
	    continue;
	}

	if (reason == 3) {
	    if (advance <= 0.0f && this->m_current.end > stopAt) {
		const auto& clip = clips[static_cast<size_t> (this->m_current.clip)];
		firePuppetClipEvents (
		    clip, this->m_current.frameTime, this->m_current.end, stopAt, stopAt, false, true, true, fired
		);
	    }

	    if (++guard > machine.states.size () || this->evaluate (graph, clips, 3, &fired) == 2) {
		break;
	    }

	    continue;
	}

	// the clip's end: a request first, then the repetitions, then an automatic transition, else hold the end
	if (this->m_request != RequestNone) {
	    const int result = this->evaluate (graph, clips, this->m_repetitions != 0 ? 1 : 2, &fired);

	    if (result == 2) {
		break;
	    }

	    if (result == 1) {
		if (++guard > machine.states.size ()) {
		    break;
		}
		continue;
	    }
	}

	if (this->m_repetitions != 0) {
	    // rounds too short to take time would all be counted down in this one frame
	    const bool timeless = left > 0.0f && !(left - this->m_current.end / state.playbackRate < left);

	    this->m_repetitions = timeless ? 0 : this->m_repetitions - 1;
	    this->start (graph, clips, this->m_current, static_cast<uint32_t> (this->m_state));
	    continue;
	}

	const auto automatic = this->transitionsTo (machine, NoTarget);

	if (automatic.second == 0) {
	    hold = true;
	    holding = true;
	    continue;
	}

	if (++guard > machine.states.size ()) {
	    break;
	}

	const auto& transition = machine.transitions[this->pick (machine, automatic)];

	if (static_cast<int32_t> (transition.destination) != this->m_state) {
	    this->m_pending = -1;
	}

	const float blend = this->m_request == RequestRouting && this->m_requestBlend >= 0.0f
	    ? this->m_requestBlend
	    : transition.blendDuration;
	this->enter (graph, clips, transition.destination, &transition, blend, 4, &fired);

	if (this->evaluate (graph, clips, 0, &fired) == 2) {
	    break;
	}
    }

    if (holding && !this->m_ended && this->m_fadeDuration <= this->m_fadeElapsed) {
	this->m_ended = true;
	frame.ended = true;
    }

    // the old player with 1 - eased, the current one with eased
    float eased = 1.0f;
    size_t previousMain = 0;

    if (this->m_fadeDuration > this->m_fadeElapsed) {
	const float t = clamp01 (this->m_fadeElapsed / this->m_fadeDuration);
	eased = easing (this->m_curve, t);

	updatePuppetBlendWeights (graph, this->values, this->m_previous);
	previousMain = appendPuppetPlayerRecords (graph, clips, this->m_previous, 1.0f - eased, frame.records);

	for (auto& record : frame.records) {
	    record.fadingOut = true;
	}
    }

    updatePuppetBlendWeights (graph, this->values, this->m_current);
    const size_t currentMain = appendPuppetPlayerRecords (graph, clips, this->m_current, eased, frame.records);
    frame.main = eased >= 1.0f - eased ? currentMain : previousMain;

    layerFlags
	= (layerFlags & ~(PuppetClockStopped | PuppetClockFrameSet)) | (this->m_current.flags & PuppetClockStopped);
    return frame;
}
