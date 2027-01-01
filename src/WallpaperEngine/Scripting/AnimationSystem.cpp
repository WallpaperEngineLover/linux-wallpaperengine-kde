#include "AnimationSystem.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <ranges>

#include "WallpaperEngine/Application/DayFraction.h"
#include "WallpaperEngine/Data/Parsers/DynamicValueParser.h"
#include "WallpaperEngine/Data/Utils/FloatCompare.h"

using namespace WallpaperEngine::Scripting;

namespace {
int NextSystemId = 0;
int NextClockId = 0;
std::optional<AnimationSystem::Preview> CurrentPreview;
int PreviewChanges = 0;
std::map<int, AnimationSystem*> Systems;

// "value": 1 parses as an int but animates as a float
int componentCount (DynamicValue::UnderlyingType type) {
    switch (type) {
	case DynamicValue::Int:
	case DynamicValue::Float:
	    return 1;
	case DynamicValue::Vec2:
	    return 2;
	case DynamicValue::Vec3:
	    return 3;
	case DynamicValue::Vec4:
	    return 4;
	default:
	    return 0;
    }
}

glm::vec4 readComponents (const DynamicValue& value) {
    switch (value.getType ()) {
	case DynamicValue::Int:
	case DynamicValue::Float:
	    return { value.getFloat (), 0.0f, 0.0f, 0.0f };
	case DynamicValue::Vec2:
	    return { value.getVec2 (), 0.0f, 0.0f };
	case DynamicValue::Vec3:
	    return { value.getVec3 (), 0.0f };
	case DynamicValue::Vec4:
	    return value.getVec4 ();
	default:
	    return glm::vec4 (0.0f);
    }
}

void writeComponents (DynamicValue& value, const glm::vec4& components) {
    const auto source = DynamicValue::UpdateSource::Script;

    switch (value.getType ()) {
	case DynamicValue::Int:
	case DynamicValue::Float:
	    value.update (components.x, source);
	    break;
	case DynamicValue::Vec2:
	    value.update (glm::vec2 (components), source);
	    break;
	case DynamicValue::Vec3:
	    value.update (glm::vec3 (components), source);
	    break;
	case DynamicValue::Vec4:
	    value.update (components, source);
	    break;
	default:
	    break;
    }
}

float cubicBezier (float p0, float p1, float p2, float p3, float t) {
    const float u = 1.0f - t;
    return u * u * u * p0 + 3.0f * u * u * t * p1 + 3.0f * u * t * t * p2 + t * t * t * p3;
}

// where the curve 0, x1, x2, 1 reaches target: Newton steps from the target itself, halving when one leaves the
// bracket (WE 2.9; 2.8 halved its way from the start of the segment)
float curveParameter (float x1, float x2, float target, float tolerance) {
    float low = 0.0f;
    float high = 1.0f;
    float t = target;

    for (int iteration = 0; iteration < 24; iteration++) {
	const float error = cubicBezier (0.0f, x1, x2, 1.0f, t) - target;

	if (std::fabs (error) <= tolerance) {
	    break;
	}

	(error >= 0.0f ? high : low) = t;

	const float u = 1.0f - t;
	const float slope = 6.0f * u * t * (x2 - x1) + 3.0f * u * u * x1 + 3.0f * t * t * (1.0f - x2);
	float next = (high + low) * 0.5f;

	if (std::fabs (slope) > 0.00000011920929f) {
	    const float newton = t - error / slope;

	    if (newton > low && newton < high) {
		next = newton;
	    }
	}

	if (next == t) {
	    break;
	}

	t = next;
    }

    return t;
}

// a linked property keeps its keys, whether and where they close to a loop is the global animation's
std::shared_ptr<const PropertyAnimation>
linkedAnimation (const std::shared_ptr<const PropertyAnimation>& own, const PropertyAnimation& global) {
    if (!global.wrapLoop) {
	return own;
    }

    auto closed = std::make_shared<PropertyAnimation> (*own);

    for (auto& curve : closed->curves) {
	WallpaperEngine::Data::Parsers::DynamicValueParser::closeLoop (curve, static_cast<int> (global.length));
    }

    return closed;
}
}

float WallpaperEngine::Scripting::sampleAnimationFrame (const std::vector<AnimationKeyframe>& keys, const int frame) {
    if (keys.empty ()) {
	return 0.0f;
    }

    if (static_cast<float> (frame) <= keys.front ().frame) {
	return keys.front ().value;
    }

    for (size_t i = 1; i < keys.size (); i++) {
	const auto& previous = keys[i - 1];
	const auto& current = keys[i];
	const int start = static_cast<int> (previous.frame);
	const int end = static_cast<int> (current.frame);

	if (frame < start || frame >= end) {
	    continue;
	}

	if (start == frame || current.step) {
	    return previous.value;
	}

	// handle x is in half segments, the whole segment is 0..1 here
	const float share = 1.0f / static_cast<float> (end - start);
	const float target = static_cast<float> (frame - start) * share;
	const float change = current.value - previous.value;
	const float x1 = previous.front.x * 0.5f;
	const float x2 = current.back.x * 0.5f + 1.0f;
	const float y1 = previous.value + previous.front.y;
	const float y2 = current.value + current.back.y;

	if (y1 == x1 * change + previous.value && y2 == x2 * change + previous.value) {
	    return target * change + previous.value;
	}

	const float t = curveParameter (x1, x2, target, std::max (share * 0.01f, 0.00000011920929f));

	return cubicBezier (previous.value, y1, y2, current.value, t);
    }

    return keys.back ().value;
}

float WallpaperEngine::Scripting::evaluateAnimationCurve (
    const std::vector<AnimationKeyframe>& keys, const float frame, const float fps, const int frameCount
) {
    if (keys.empty ()) {
	return 0.0f;
    }

    if (frameCount <= 0 || fps <= 0.0f) {
	return sampleAnimationFrame (keys, static_cast<int> (frame));
    }

    // whole frames get sampled and blended
    const float clamped = std::clamp (frame, 0.0f, static_cast<float> (frameCount));
    const int first = std::min (static_cast<int> (clamped), frameCount - 1);
    const int second = first + 1;
    const float blend = clamped - static_cast<float> (first);

    return sampleAnimationFrame (keys, first) * (1.0f - blend) + sampleAnimationFrame (keys, second) * blend;
}

AnimationClock::AnimationClock (
    int id, DynamicValue& rootValue, std::shared_ptr<const PropertyAnimation> definition, AnimationClock* global
) : m_id (id), m_rootValue (&rootValue), m_definition (std::move (definition)), m_global (global) {
    m_playing = !m_definition->startPaused || m_definition->timeOfDay;
    m_rate = m_definition->rate;
    m_stepped = this->state ();
}

const PropertyAnimation& AnimationClock::getDefinition () const {
    static const PropertyAnimation missing { .fps = 0.0f };

    if (!this->linked ()) {
	return *m_definition;
    }

    return m_global != nullptr ? m_global->getDefinition () : missing;
}

float AnimationClock::getFrame () const {
    if (this->linked ()) {
	return m_global != nullptr ? m_global->getFrame () : 0.0f;
    }

    return m_frame;
}

bool AnimationClock::isPlaying () const {
    return this->linked () ? m_global != nullptr && m_global->isPlaying () : m_playing;
}

void AnimationClock::addBinding (DynamicValue& value, std::shared_ptr<const PropertyAnimation> data) {
    m_bindings.push_back (Binding { .value = &value, .data = std::move (data) });
}

void AnimationClock::restore (const State& state) {
    m_frame = std::clamp (state.frame, 0.0f, std::max (m_definition->length, 0.0f));
    m_rate = state.rate;
    m_direction = state.direction;
    m_playing = state.playing;
    m_ended = state.ended;
    m_stepped = this->state ();
}

void AnimationClock::removeBinding (const DynamicValue& value) {
    std::erase_if (m_bindings, [&value] (const Binding& binding) { return binding.value == &value; });
}

void AnimationClock::play () {
    if (this->linked ()) {
	if (m_global != nullptr) {
	    m_global->play ();
	}

	return;
    }

    if (m_definition->timeOfDay) {
	return;
    }

    if (m_ended) {
	m_ended = false;
	this->setFrame (0.0f);
    }

    m_playing = true;
}

void AnimationClock::pause () {
    if (this->linked ()) {
	if (m_global != nullptr) {
	    m_global->pause ();
	}
    } else if (!m_definition->timeOfDay) {
	m_playing = false;
    }
}

void AnimationClock::stop () {
    if (this->linked ()) {
	if (m_global != nullptr) {
	    m_global->stop ();
	}

	return;
    }

    if (m_definition->timeOfDay) {
	return;
    }

    m_playing = false;
    m_ended = false;
    m_direction = 1.0f;
    this->setFrame (0.0f);
}

void AnimationClock::rewind () {
    const bool playing = m_playing;
    this->stop ();
    m_playing = playing;
}

void AnimationClock::jump (const float frame) {
    if (m_definition->timeOfDay || !std::isfinite (frame)) {
	return;
    }

    m_playing = m_playing || m_ended;
    m_ended = false;
    this->setFrame (frame);
}

void AnimationClock::setFrame (float frame) {
    if (this->linked ()) {
	if (m_global != nullptr) {
	    m_global->jump (frame);
	}

	return;
    }

    if (m_definition->timeOfDay) {
	return;
    }

    m_frame = std::clamp (frame, 0.0f, std::max (m_definition->length, 0.0f));
    this->applyCurrentFrame ();
}

void AnimationClock::seek (const float seconds, const bool playing) {
    if (this->linked ()) {
	return;
    }

    const float length = std::max (m_definition->length, 0.0f);
    float frame = std::max (seconds * m_definition->fps * std::abs (m_rate), 0.0f);

    m_direction = 1.0f;
    m_ended = false;
    m_playing = playing;

    if (length > 0.0f && frame > length && m_definition->mode == PropertyAnimation::Mode::Loop) {
	frame = std::fmod (frame, length);
    } else if (length > 0.0f && frame > length && m_definition->mode == PropertyAnimation::Mode::Mirror) {
	frame = std::fmod (frame, length * 2.0f);
	m_direction = frame > length ? -1.0f : 1.0f;
	frame = frame > length ? length * 2.0f - frame : frame;
    }

    m_frame = std::min (frame, length);
    m_stepped = this->state ();
    this->applyCurrentFrame ();
}

void AnimationClock::applyCurrentFrame () {
    for (auto& binding : m_bindings) {
	this->applyBinding (binding);
    }
}

void AnimationClock::applyBinding (const Binding& binding) const {
    const int count = componentCount (binding.value->getType ());

    if (count == 0) {
	return;
    }

    const glm::vec4 current = readComponents (*binding.value);
    glm::vec4 target = current;

    for (int component = 0; component < count; component++) {
	const auto& keys = binding.data->curves[component];

	if (keys.empty ()) {
	    continue;
	}

	target[component]
	    = evaluateAnimationCurve (keys, m_frame, m_definition->fps, static_cast<int> (m_definition->length));
    }

    if (target != current) {
	writeComponents (*binding.value, target);
    }
}

// WE 2.9 (`sub_14029B390`): a step holds the frame it starts on, the one it ends on only where the animation ends or
// wraps, so an event on frame 0 fires with the first step
bool AnimationClock::Span::contains (const float frame) const {
    if (this->backwards) {
	return (this->includeFrom ? frame <= this->from : frame < this->from)
	    && (this->includeTo ? frame >= this->to : frame > this->to);
    }

    return (this->includeFrom ? frame >= this->from : frame > this->from)
	&& (this->includeTo ? frame <= this->to : frame < this->to);
}

void AnimationClock::collectEvents (const Span& span, std::vector<FiredEvent>& out) {
    m_step.spans.push_back (span);
    this->hitEvents (span, out);
}

void AnimationClock::hitEvents (const Span& span, std::vector<FiredEvent>& out) const {
    std::vector<const AnimationEvent*> hits;

    for (const auto& event : m_definition->events) {
	if (span.contains (event.frame)) {
	    hits.push_back (&event);
	}
    }

    std::ranges::stable_sort (hits, [&span] (const AnimationEvent* a, const AnimationEvent* b) {
	return span.backwards ? a->frame > b->frame : a->frame < b->frame;
    });

    for (const auto* hit : hits) {
	out.push_back (FiredEvent { .name = hit->name, .frame = hit->frame });
    }
}

std::vector<AnimationClock::FiredEvent> AnimationClock::tick (float deltaSeconds) {
    std::vector<FiredEvent> fired;

    if (!this->linked ()) {
	fired = this->step (deltaSeconds);
	m_stepped = this->state ();
    } else if (m_global != nullptr) {
	for (const auto& span : m_global->lastStep ().spans) {
	    this->hitEvents (span, fired);
	}
    }

    return fired;
}

std::vector<AnimationClock::FiredEvent> AnimationClock::step (float deltaSeconds) {
    std::vector<FiredEvent> fired;
    const float length = m_definition->length;
    m_step.serial++;
    m_step.spans.clear ();
    m_step.done = false;

    // WE 2.9 timeofday: the frame is the time of day over the whole length; after the first frame the clock moves
    // the shorter way round to it, passing the events on the way
    if (m_definition->timeOfDay && length > 0.0f) {
	const float target = length * WallpaperEngine::Application::localDayFraction ();

	if (m_timeOfDayStarted) {
	    const float delta = WallpaperEngine::Application::shorterWayRound (m_frame, target, length);
	    const float to = m_frame + delta;

	    if (to > length) {
		this->collectEvents ({ m_frame, length, false, true, true }, fired);
		this->collectEvents ({ 0.0f, to - length, false, true, false }, fired);
	    } else if (to < 0.0f) {
		this->collectEvents ({ m_frame, 0.0f, true, true, true }, fired);
		this->collectEvents ({ length, to + length, true, true, false }, fired);
	    } else if (delta != 0.0f) {
		this->collectEvents ({ m_frame, to, delta < 0.0f, true, false }, fired);
	    }
	}

	m_frame = target;
	m_timeOfDayStarted = true;
	this->applyCurrentFrame ();
	return fired;
    }

    // WE writes every bound property each frame, paused or not, so a paused timeline
    // keeps its frame on screen even if a script assigned the property in between
    if (!m_playing || length <= 0.0f) {
	this->applyCurrentFrame ();
	return fired;
    }

    const float step = deltaSeconds * m_definition->fps * m_rate * m_direction;

    if (WallpaperEngine::Data::Utils::isZero (step)) {
	this->applyCurrentFrame ();
	return fired;
    }

    float from = m_frame;
    float to = from + step;
    bool forward = step > 0.0f;
    bool includeFrom = true;

    if (m_definition->mode == PropertyAnimation::Mode::Single) {
	m_frame = std::clamp (to, 0.0f, length);
	m_step.done = forward ? to >= length : to <= 0.0f;
	this->collectEvents ({ from, m_frame, !forward, true, m_step.done }, fired);

	if (m_step.done) {
	    m_playing = false;
	    m_ended = true;
	}

	this->applyCurrentFrame ();
	return fired;
    }

    const bool mirror = m_definition->mode == PropertyAnimation::Mode::Mirror;

    // a short timeline can go round several times in a step; anything past this is just phase
    for (int wraps = 0; wraps < 256; wraps++) {
	// landing right on an edge turns a mirror around with the edge left for the next step, a loop is at 0 again
	if (mirror ? !(forward ? to > length : to < 0.0f) : !(forward ? to >= length : to < 0.0f)) {
	    break;
	}

	const float edge = forward ? length : 0.0f;
	this->collectEvents ({ from, edge, !forward, includeFrom, true }, fired);

	if (mirror) {
	    to = forward ? 2.0f * length - to : -to;
	    from = edge;
	    forward = !forward;
	    m_direction = -m_direction;
	    includeFrom = false;
	} else {
	    to = forward ? to - length : to + length;
	    from = forward ? 0.0f : length;
	    includeFrom = true;
	}
    }

    to = std::clamp (to, 0.0f, length);

    if (from != to) {
	this->collectEvents ({ from, to, !forward, includeFrom, false }, fired);
    }

    if (mirror && (forward ? to >= length : to <= 0.0f)) {
	m_direction = -m_direction;
    }

    m_frame = to;
    this->applyCurrentFrame ();

    return fired;
}

AnimationSystem::AnimationSystem () : m_id (++NextSystemId) { Systems.emplace (m_id, this); }

AnimationSystem::~AnimationSystem () { Systems.erase (m_id); }

AnimationSystem* AnimationSystem::find (int id) {
    const auto it = Systems.find (id);

    return it == Systems.end () ? nullptr : it->second;
}

void AnimationSystem::add (const std::string& group, const std::string& key, DynamicValue& value) {
    if (value.getAnimation () == nullptr) {
	return;
    }

    m_pending.push_back (Entry { .group = group, .key = key, .value = &value });
    m_linked = false;
}

void AnimationSystem::remove (const DynamicValue& value) {
    std::erase_if (m_pending, [&value] (const Entry& entry) { return entry.value == &value; });
    std::erase_if (m_entries, [&value] (const Entry& entry) { return entry.value == &value; });

    for (auto group = m_groups.begin (); group != m_groups.end ();) {
	std::erase_if (group->second, [&value] (const auto& slot) { return slot.second == &value; });
	group = group->second.empty () ? m_groups.erase (group) : std::next (group);
    }

    m_bound.erase (&value);
    m_byValue.erase (&value);

    for (const auto& clock : m_clocks) {
	clock->removeBinding (value);
    }

    // the timeline of a gone root has nothing left to drive: what was bound to it goes back to be linked again, each
    // finds its root anew (the property that replaced it, or itself)
    std::map<const DynamicValue*, AnimationClock::State> orphans;

    std::erase_if (m_clocks, [&] (const auto& clock) {
	if (&clock->getRootValue () != &value) {
	    return false;
	}

	for (const auto& binding : clock->getBindings ()) {
	    m_bound.erase (binding.value);
	    m_byValue.erase (binding.value);
	    orphans.insert_or_assign (binding.value, clock->state ());
	}

	return true;
    });

    if (orphans.empty ()) {
	return;
    }

    for (const auto& entry : m_entries) {
	if (const auto orphan = orphans.find (entry.value); orphan != orphans.end ()) {
	    m_pending.push_back (entry);
	    m_pending.back ().inherited = orphan->second;
	}
    }

    std::erase_if (m_entries, [&orphans] (const Entry& entry) { return orphans.contains (entry.value); });
    m_linked = false;
}

void AnimationSystem::removeObject (int objectId) {
    const std::string own = "obj" + std::to_string (objectId);
    const std::string layers = "animationlayer" + std::to_string (objectId) + "[";
    const auto ours = [&] (const std::string& group) {
	return group == own || group.starts_with (own + "/") || group.starts_with (layers);
    };

    std::set<const DynamicValue*> gone;

    for (auto* entries : { &m_pending, &m_entries }) {
	for (const auto& entry : *entries) {
	    if (ours (entry.group)) {
		gone.insert (entry.value);
	    }
	}

	std::erase_if (*entries, [&] (const Entry& entry) { return ours (entry.group); });
    }

    if (gone.empty ()) {
	return;
    }

    std::erase_if (m_groups, [&] (const auto& group) { return ours (group.first); });

    for (const auto* value : gone) {
	m_bound.erase (value);
	m_byValue.erase (value);
    }

    // a timeline of a property only ever binds values of its own group, a global one those of any object
    for (const auto& [id, clock] : m_globalClocks) {
	for (const auto* value : gone) {
	    clock->removeBinding (*value);
	}
    }

    std::erase_if (m_clocks, [&] (const auto& clock) { return gone.contains (&clock->getRootValue ()); });
}

AnimationClock* AnimationSystem::findByName (const std::string& name, const std::optional<std::string>& objectGroup) {
    if (!m_linked) {
	this->link ();
    }

    for (const auto& entry : m_entries) {
	if (objectGroup.has_value () && entry.group != *objectGroup && !entry.group.starts_with (*objectGroup + "/")) {
	    continue;
	}

	if (entry.value->getAnimation ()->name == name || entry.key == name) {
	    return this->clockOf (*entry.value);
	}
    }

    return nullptr;
}

AnimationClock* AnimationSystem::clockOf (const DynamicValue& value) {
    if (!m_linked) {
	this->link ();
    }

    const auto it = m_byValue.find (&value);

    return it == m_byValue.end () ? nullptr : it->second;
}

AnimationClock* AnimationSystem::clock (int id) {
    for (const auto& clock : m_clocks) {
	if (clock->getId () == id) {
	    return clock.get ();
	}
    }

    return nullptr;
}

void AnimationSystem::setGlobalAnimations (const std::map<int, std::shared_ptr<const PropertyAnimation>>& animations) {
    m_globalDefinitions = animations;

    // they run from the start of the scene, not from when a property or a camera path first follows one
    for (const int id : animations | std::views::keys) {
	static_cast<void> (this->globalClock (id)); //-V530
    }
}

AnimationClock* AnimationSystem::globalClock (const int id) {
    if (const auto found = m_globalClocks.find (id); found != m_globalClocks.end ()) {
	return found->second;
    }

    const auto definition = m_globalDefinitions.find (id);

    if (definition == m_globalDefinitions.end ()) {
	return nullptr;
    }

    auto& root = m_globalRoots[id];
    root = std::make_unique<DynamicValue> (0.0f);
    auto clock = std::make_unique<AnimationClock> (++NextClockId, *root, definition->second);
    clock->setRate (definition->second->rate);
    auto* result = clock.get ();
    m_globalClocks.emplace (id, result);
    m_clocks.push_back (std::move (clock));

    return result;
}

void AnimationSystem::link () {
    m_linked = true;

    std::map<const DynamicValue*, AnimationClock::State> inherited;

    for (auto& entry : m_pending) {
	m_groups[entry.group].emplace (entry.key, entry.value);

	if (entry.inherited.has_value ()) {
	    inherited.insert_or_assign (entry.value, *entry.inherited);
	    entry.inherited.reset ();
	}
    }

    // like WE, a timeline that has a parent itself or follows a global animation takes no children: they run on their
    // own
    const auto resolveRoot = [this] (const Entry& entry) {
	const auto& parentKey = entry.value->getAnimation ()->parent;

	if (!parentKey.has_value ()) {
	    return entry.value;
	}

	const auto& siblings = m_groups[entry.group];
	const auto parent = siblings.find (*parentKey);

	if (parent == siblings.end ()) {
	    return entry.value;
	}

	const auto animation = parent->second->getAnimation ();
	const bool root
	    = animation != nullptr && !animation->parent.has_value () && !animation->globalAnimation.has_value ();

	return root ? parent->second : entry.value;
    };

    for (const auto& entry : m_pending) {
	if (entry.value->getAnimation ()->globalAnimation.has_value ()) {
	    continue;
	}

	DynamicValue* root = resolveRoot (entry);

	if (m_byValue.contains (root)) {
	    continue;
	}

	auto clock = std::make_unique<AnimationClock> (++NextClockId, *root, root->getAnimation ());

	if (const auto state = inherited.find (root); state != inherited.end ()) {
	    clock->restore (state->second);
	}

	m_byValue.emplace (root, clock.get ());
	m_clocks.push_back (std::move (clock));
    }

    std::set<AnimationClock*> touched;

    for (const auto& entry : m_pending) {
	if (!m_bound.insert (entry.value).second) {
	    continue;
	}

	// WE 2.9: a property linked to a global animation plays on that timeline; an unknown id leaves it still
	if (const auto& global = entry.value->getAnimation ()->globalAnimation; global.has_value ()) {
	    auto* clock = this->globalClock (*global);
	    auto own
		= std::make_unique<AnimationClock> (++NextClockId, *entry.value, entry.value->getAnimation (), clock);
	    m_byValue.emplace (entry.value, own.get ());
	    m_clocks.push_back (std::move (own));

	    if (clock != nullptr) {
		clock->addBinding (
		    *entry.value, linkedAnimation (entry.value->getAnimation (), clock->getDefinition ())
		);
		touched.insert (clock);
	    }

	    continue;
	}

	auto* clock = m_byValue.at (resolveRoot (entry));
	clock->addBinding (*entry.value, entry.value->getAnimation ());
	m_byValue.emplace (entry.value, clock);
	touched.insert (clock);
    }

    m_entries.insert (m_entries.end (), m_pending.begin (), m_pending.end ());

    // paused timelines still show their first frame, which is what hides collapsed UI at startup
    for (auto* clock : touched) {
	clock->applyCurrentFrame ();
    }

    m_pending.clear ();
}

void AnimationSystem::setPreview (const std::optional<Preview> preview) {
    CurrentPreview = preview;
    PreviewChanges++;
}

void AnimationSystem::tick (float deltaSeconds) {
    if (!m_linked) {
	this->link ();
    }

    if (CurrentPreview.has_value () && (!CurrentPreview->playing || m_previewSeen != PreviewChanges)) {
	m_previewSeen = PreviewChanges;

	for (const auto& clock : m_clocks) {
	    clock->seek (CurrentPreview->seconds, CurrentPreview->playing);
	}

	return;
    }

    if (m_previewSeen != PreviewChanges) {
	m_previewSeen = PreviewChanges;

	for (const auto& clock : m_clocks) {
	    if (!clock->getDefinition ().startPaused) {
		clock->play ();
	    }
	}
    }

    for (const auto& clock : m_clocks) {
	for (auto& event : clock->tick (deltaSeconds)) {
	    m_events.push_back (
		PendingEvent { .clock = clock->getId (), .name = std::move (event.name), .frame = event.frame }
	    );
	}
    }
}

std::vector<AnimationSystem::PendingEvent> AnimationSystem::takeEvents () {
    std::vector<PendingEvent> events;
    events.swap (m_events);

    return events;
}
