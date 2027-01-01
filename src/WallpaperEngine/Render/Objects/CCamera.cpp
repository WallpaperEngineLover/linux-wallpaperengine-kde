#include "CCamera.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <nlohmann/json.hpp>

#include "WallpaperEngine/Application/DayFraction.h"
#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Render/Utils/RandomSeed.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"
#include "WallpaperEngine/Scripting/AnimationSystem.h"
#include "WallpaperEngine/Scripting/ScriptEngine.h"

using namespace WallpaperEngine::Render::Objects;

CCamera::CCamera (Wallpapers::CScene& scene, const SceneCamera& camera) :
    CObject (scene, camera), ScriptableObject (scene, camera), m_camera (camera),
    m_random (Render::Utils::randomSeed (static_cast<uint32_t> (camera.id))) {
    this->registerProperty ("fov", *camera.fov->value);
    this->registerProperty ("zoom", *camera.zoom->value);
    this->registerProperty ("queuemode", *camera.queueMode);
    this->registerProperty ("repeatsequence", *camera.repeatSequence->value);
    this->registerProperty ("disableaftercompletion", *camera.disableAfterCompletion->value);
    this->registerProperty ("backgroundplay", *camera.backgroundPlay->value);

    // an unknown name is the table's first entry
    camera.queueMode->listen (
	[mode = camera.queueMode.get ()] (const DynamicValue&, const DynamicValue::UpdateSource source) {
	    if (mode->getString () != "random" && mode->getString () != "sequential") {
		mode->update (std::string ("random"), source);
	    }
	}
    );

    for (const auto& timeline : camera.timelines) {
	Entry entry { .runtimeId = scene.nextPathEntryId (),
		      .name = timeline.name,
		      .visible = timeline.visible,
		      .rate = timeline.rate };
	entry.clock.clip.fps = timeline.fps;
	entry.clock.clip.frameCount = static_cast<uint32_t> (timeline.length);

	for (const auto& event : timeline.events) {
	    entry.clock.clip.events.push_back ({ .time = event.time, .payload = event.payload });
	}

	const int index = static_cast<int> (this->m_entries.size ());

	this->m_entries.push_back (std::move (entry));
	this->resetClock (index);

	if (timeline.visible) {
	    this->m_bag.push_back (index);
	}
    }
}

// the clock scripts can move: not a linked entry's, nor one that follows the time of day
PuppetActiveAnimation* CCamera::ownClock (const int index) {
    if (index < 0 || index >= this->getPathCount ()) {
	return nullptr;
    }

    const auto& timeline = this->m_camera.timelines[index];
    return timeline.globalAnimation.has_value () || timeline.timeOfDay ? nullptr : &this->m_entries[index].clock;
}

bool CCamera::globalChanged (const int index) const {
    const auto* clock = this->globalClock (index);
    return clock != nullptr && clock->changedSinceStep ();
}

void CCamera::entryMoved (const int index) {
    if (index >= 0 && index == this->m_current
	&& (this->m_finished || this->m_camera.timelines[index].globalAnimation.has_value ())) {
	this->m_moved = true;
    }
}

bool CCamera::playEntry (const int index, const bool fromStart) {
    if (index < 0 || index >= this->getPathCount () || !this->m_entries[index].visible) {
	return false;
    }

    bool takeOver = fromStart || this->m_finished || this->m_current != index || this->m_play == index;

    if (auto* clock = this->ownClock (index); clock != nullptr) {
	if (fromStart || (clock->flags & PuppetClockStopped) != 0) {
	    takeOver = true;
	    clock->time = 0.0f;
	    clock->flags &= ~(PuppetClockStopped | PuppetClockBackwards);
	}

	clock->flags &= ~PuppetClockPaused;
    } else if (this->m_camera.timelines[index].globalAnimation.has_value ()) {
	auto* global = this->globalClock (index);

	if (global == nullptr) {
	    return false;
	}

	takeOver = takeOver || global->stepped ().ended;

	if (fromStart) {
	    global->stop ();
	}

	global->play ();
    }

    this->m_finished = false;
    this->m_moved = false;
    this->m_skip = false;
    this->m_play = takeOver ? index : -1;
    return true;
}

void CCamera::pauseEntry (const int index) {
    if (auto* clock = this->ownClock (index); clock != nullptr) {
	clock->flags |= PuppetClockPaused;
    } else if (auto* global = this->globalClock (index); global != nullptr) {
	global->pause ();
    }
}

void CCamera::stopEntry (const int index) {
    if (auto* clock = this->ownClock (index); clock != nullptr) {
	clock->time = 0.0f;
	clock->flags = (clock->flags | PuppetClockPaused) & ~(PuppetClockStopped | PuppetClockBackwards);
    } else if (auto* global = this->globalClock (index); global != nullptr) {
	global->stop ();
    }

    this->entryMoved (index);
}

void CCamera::setEntryFrame (const int index, const float frame) {
    if (!std::isfinite (frame) || index < 0 || index >= this->getPathCount ()) {
	return;
    }

    const auto& timeline = this->m_camera.timelines[index];

    if (auto* clock = this->ownClock (index); clock != nullptr) {
	clock->time = std::max (std::min (frame, static_cast<float> (static_cast<int> (timeline.length))), 0.0f)
	    * (1.0f / timeline.fps);

	if ((clock->flags & PuppetClockStopped) != 0) {
	    clock->flags = (clock->flags | PuppetClockPaused) & ~PuppetClockStopped;
	}
    } else if (auto* global = this->globalClock (index); global != nullptr) {
	global->jump (frame);
    }

    this->entryMoved (index);
}

void CCamera::resetEntry (const int index) {
    if (auto* clock = this->ownClock (index); clock != nullptr) {
	if ((clock->flags & PuppetClockStopped) != 0) {
	    clock->flags |= PuppetClockPaused;
	}

	clock->time = 0.0f;
	clock->flags &= ~(PuppetClockStopped | PuppetClockBackwards);
    } else if (auto* global = this->globalClock (index); global != nullptr) {
	global->rewind ();
    }

    this->entryMoved (index);
}

void CCamera::setPathRate (const int index, const float rate) {
    if (std::isfinite (rate)) {
	this->m_entries[index].rate = rate;
    }
}

bool CCamera::hasClock (const int index) const {
    return !this->m_camera.timelines[index].globalAnimation.has_value () || this->globalClock (index) != nullptr;
}

const char* CCamera::clockSource (const int index) const {
    const auto& timeline = this->m_camera.timelines[index];

    if (timeline.globalAnimation.has_value ()) {
	const auto* clock = this->globalClock (index);
	return clock != nullptr && clock->getDefinition ().timeOfDay ? "timeofday" : "global";
    }

    return timeline.timeOfDay ? "timeofday" : "local";
}

bool CCamera::isPathPlaying (const int index) const {
    if (index < 0 || index >= this->getPathCount ()) {
	return false;
    }

    const auto& timeline = this->m_camera.timelines[index];

    if (timeline.globalAnimation.has_value ()) {
	const auto* clock = this->globalClock (index);
	return clock != nullptr && (clock->getDefinition ().timeOfDay || clock->isPlaying ());
    }

    if (timeline.timeOfDay) {
	return true;
    }

    return index == this->m_current && this->getScene ().isVisible (*this) && this->m_entries[index].visible
	&& !this->m_finished && (this->m_active || this->m_camera.backgroundPlay->value->getBool ())
	&& (this->m_entries[index].clock.flags & (PuppetClockPaused | PuppetClockStopped)) == 0;
}

float CCamera::pathFrame (const int index) const {
    if (index < 0 || index >= this->getPathCount ()) {
	return 0.0f;
    }

    const auto& timeline = this->m_camera.timelines[index];

    if (timeline.globalAnimation.has_value ()) {
	const auto* clock = this->globalClock (index);
	return clock != nullptr ? clock->getFrame () : 0.0f;
    }

    if (timeline.timeOfDay) {
	return static_cast<float> (static_cast<int> (timeline.length))
	    * WallpaperEngine::Application::localDayFraction ();
    }

    return this->m_entries[index].clock.time * timeline.fps;
}

const SceneCamera& CCamera::getCamera () const { return this->m_camera; }

bool CCamera::repeats () const { return this->m_camera.repeatSequence->value->getBool (); }

WallpaperEngine::Scripting::AnimationClock* CCamera::globalClock (const int index) const {
    if (index < 0 || index >= this->getPathCount ()) {
	return nullptr;
    }

    const auto& link = this->m_camera.timelines[index].globalAnimation;

    return link.has_value () ? this->getScene ().getScriptEngine ().getAnimations ().globalClock (*link) : nullptr;
}

// a linked entry has stopped when its global clock has (a single one at its end)
bool CCamera::stopped (const int index) const {
    if (this->m_camera.timelines[index].globalAnimation.has_value ()) {
	const auto* clock = this->globalClock (index);
	return clock == nullptr || clock->stepped ().ended;
    }

    return (this->m_entries[index].clock.flags & PuppetClockStopped) != 0;
}

bool CCamera::endsNow (const int index) const {
    const auto* clock = this->globalClock (index);

    return clock != nullptr && clock->lastStep ().done
	&& clock->lastStep ().serial != this->m_entries[index].globalStep;
}

// WE 2.9 never picks a linked entry whose global animation is missing or has stopped
bool CCamera::pickable (const int index) const {
    if (!this->m_entries[index].visible || (!this->repeats () && this->m_entries[index].played)) {
	return false;
    }

    return !this->m_camera.timelines[index].globalAnimation.has_value () || !this->stopped (index)
	|| this->endsNow (index);
}

void CCamera::resetClock (const int index) {
    const auto& timeline = this->m_camera.timelines[index];
    auto& clock = this->m_entries[index].clock;

    clock.time = 0.0f;
    clock.flags = timeline.mode == PropertyAnimation::Mode::Mirror ? PuppetClockMirror
	: timeline.mode == PropertyAnimation::Mode::Single         ? PuppetClockSingle
								   : 0;

    if (timeline.startPaused) {
	clock.flags |= PuppetClockPaused;
    }

    this->m_entries[index].timeOfDayStarted = false;
}

// WE 2.9: sequential walks on from the current entry, random draws from a bag of the visible entries (never the
// last one twice in a row); a skip passes over the current entry unless nothing else can play
int CCamera::pickNext () {
    const int count = static_cast<int> (this->m_entries.size ());
    const bool sequential = this->m_camera.queueMode->getString () == "sequential";
    int index = this->m_current;
    int fallback = -1;

    for (int tries = sequential ? count : count * 2; tries > 0; tries--) {
	if (sequential) {
	    index = (index + 1) % count;
	} else {
	    if (this->m_bag.empty ()) {
		for (int candidate = 0; candidate < count; candidate++) {
		    if (this->m_entries[candidate].visible) {
			this->m_bag.push_back (candidate);
		    }
		}

		if (this->m_bag.empty ()) {
		    break;
		}
	    }

	    const int size = static_cast<int> (this->m_bag.size ());
	    int pick = std::uniform_int_distribution<int> (0, size - 1) (this->m_random);

	    for (int turn = 0; turn < size && this->m_last == this->m_bag[pick]; turn++) {
		pick = (pick + 1) % size;
	    }

	    index = this->m_bag[pick];
	    this->m_bag.erase (this->m_bag.begin () + pick);
	    this->m_last = index;
	}

	if (this->pickable (index)) {
	    if (!this->m_skip || index != this->m_current) {
		return index;
	    }

	    fallback = index;
	}
    }

    return fallback;
}

void CCamera::pathEvent (const char* type, const int index) {
    nlohmann::json event { { "type", type } };

    if (index >= 0) {
	event["path"] = this->m_entries[index].name;
	event["pathid"] = this->m_camera.timelines[index].id;
    }

    this->m_events.emplace_back ("cameraEvent", event.dump ());
}

void CCamera::start (const int index) {
    this->m_current = index;
    this->m_skip = false;

    if (!this->repeats ()) {
	this->m_entries[index].played = true;
    }
}

// nothing left to play: a sequence that does not repeat has finished, the camera holds its last pose
void CCamera::finish () {
    this->m_skip = false;

    if (this->repeats () || std::ranges::none_of (this->m_entries, &Entry::played)) {
	this->m_current = -1;
	return;
    }

    this->m_finished = true;
    this->pathEvent ("allpathscompleted", -1);

    if (this->m_camera.disableAfterCompletion->value->getBool ()) {
	this->m_camera.visible->value->update (false, DynamicValue::UpdateSource::Script);
    }
}

PuppetClockStep CCamera::stepClock (const int index, const float dt) {
    const auto& timeline = this->m_camera.timelines[index];
    auto& entry = this->m_entries[index];

    // a linked entry does not step: the entry's own events on the frames its global clock went over fire, and it is
    // done when that clock stopped in this step
    if (timeline.globalAnimation.has_value ()) {
	PuppetClockStep step;
	const auto* clock = this->globalClock (index);

	if (clock == nullptr) {
	    return step;
	}

	const auto& moved = clock->lastStep ();

	if (moved.serial == entry.globalStep) {
	    return step;
	}

	for (const auto& span : moved.spans) {
	    std::vector<std::pair<float, const std::string*>> hits;

	    for (const auto& event : timeline.events) {
		if (const float at = event.time * timeline.fps; span.contains (at)) {
		    hits.emplace_back (span.backwards ? -at : at, &event.payload);
		}
	    }

	    std::ranges::stable_sort (hits, {}, &std::pair<float, const std::string*>::first);

	    for (const auto& [at, payload] : hits) {
		this->m_events.emplace_back ("animationEvent", *payload);
	    }
	}

	step.done = moved.done;
	entry.globalStep = moved.serial;
	return step;
    }

    const float frameTime = 1.0f / timeline.fps;
    const float duration = timeline.length * frameTime;
    std::vector<std::string> fired;
    PuppetClockStep step;

    if (timeline.timeOfDay) {
	// the entry spans the day; after the first frame the clock takes the shorter way round to the new time
	const float target = duration * WallpaperEngine::Application::localDayFraction ();

	if (entry.timeOfDayStarted) {
	    const float delta = WallpaperEngine::Application::shorterWayRound (entry.clock.time, target, duration);

	    if (delta != 0.0f) {
		step = stepPuppetClock (entry.clock, frameTime, duration, delta, &fired);
	    }
	}

	entry.clock.time = target;
	entry.timeOfDayStarted = true;
    } else {
	step = stepPuppetClock (entry.clock, frameTime, duration, dt * entry.rate, &fired);
    }

    for (auto& payload : fired) {
	this->m_events.emplace_back ("animationEvent", std::move (payload));
    }

    return step;
}

// WE 2.9 samples the tracks on whole frames and blends the two around the clock's time
CCamera::Pose CCamera::sample (const int index, const glm::mat4& world, const glm::mat4& parent) const {
    const auto& timeline = this->m_camera.timelines[index];
    const int frames = static_cast<int> (timeline.length);
    const auto* global = this->globalClock (index);
    const float frame = global != nullptr ? global->stepped ().frame : this->m_entries[index].clock.time * timeline.fps;
    const float clamped = frame >= 0.0f ? std::min (frame, static_cast<float> (frames)) : 0.0f;
    const auto track = [&] (const std::vector<AnimationKeyframe>& keys, float& target) {
	if (!keys.empty ()) {
	    target = Scripting::evaluateAnimationCurve (keys, clamped, timeline.fps, frames);
	}
    };

    // components without a track keep the camera's own transform, the center 5 units down its view axis
    glm::vec3 eye (world[3]);
    glm::vec3 center = eye - glm::normalize (glm::vec3 (world[2])) * 5.0f;
    glm::vec3 up = glm::normalize (glm::vec3 (world[1]));

    for (int component = 0; component < 3; component++) {
	track (timeline.center[component], center[component]);
	track (timeline.eye[component], eye[component]);
	track (timeline.up[component], up[component]);
    }

    Pose pose { .world = parent * glm::inverse (glm::lookAt (eye, center, up)), .zoom = 1.0f, .fov = 50.0f };
    track (timeline.zoom, pose.zoom);
    track (timeline.fov, pose.fov);

    return pose;
}

std::optional<CCamera::Pose>
CCamera::updateTimeline (const float dt, const glm::mat4& world, const glm::mat4& parent, const bool active) {
    this->m_active = active;

    if (this->m_entries.empty () || (!active && !this->m_camera.backgroundPlay->value->getBool ())) {
	return this->m_pose;
    }

    if (this->m_finished) {
	if (this->m_moved && this->m_current >= 0 && !this->globalChanged (this->m_current)) {
	    this->m_moved = false;
	    this->m_pose = this->sample (this->m_current, world, parent);
	}

	return this->m_pose;
    }

    int next = -1;
    bool started = false;

    if (this->m_current >= 0 && !this->m_skip && this->m_play < 0
	&& (!this->stopped (this->m_current) || this->endsNow (this->m_current))) {
	if (this->m_moved && this->globalChanged (this->m_current)) {
	    return this->m_pose;
	}

	next = this->m_current;
    } else {
	// an entry that ended plays again from its start when it comes round
	if (auto* clock = this->ownClock (this->m_current);
	    clock != nullptr && (clock->flags & PuppetClockStopped) != 0 && this->repeats ()) {
	    clock->flags &= ~PuppetClockStopped;
	    clock->time = 0.0f;
	}

	const bool skipping = this->m_skip;
	next = std::exchange (this->m_play, -1);

	if (next < 0 && this->m_queued >= 0) {
	    if (const int queued = std::exchange (this->m_queued, -1); this->playEntry (queued, false)) {
		this->m_play = -1;
		next = queued;

		if (this->globalChanged (queued)) {
		    this->m_play = queued;
		    return this->m_pose;
		}
	    }
	}

	const bool asked = next >= 0;

	if (!asked) {
	    next = this->pickNext ();
	}

	started = next >= 0 && (asked || !skipping || next != this->m_current);

	if (next < 0) {
	    this->finish ();
	    return this->m_pose;
	}

	this->start (next);
    }

    this->m_moved = false;
    const size_t mark = this->m_events.size ();
    const PuppetClockStep step = this->stepClock (next, dt);
    this->m_pose = this->sample (next, world, parent);

    // WE sends it after the first pose, ahead of the clip's own events
    if (started) {
	this->pathEvent ("pathstarted", next);
	std::rotate (
	    this->m_events.begin () + static_cast<std::ptrdiff_t> (mark), this->m_events.end () - 1,
	    this->m_events.end ()
	);
    }

    if (step.done && this->stopped (next)) {
	this->pathEvent ("pathcompleted", next);
    }

    return this->m_pose;
}

CCamera::Events CCamera::takeEvents () { return std::exchange (this->m_events, {}); }

int CCamera::getPathCount () const { return static_cast<int> (this->m_entries.size ()); }

int CCamera::getCurrentPath () const { return this->m_current; }

int CCamera::findPath (const std::string& nameOrId) const {
    for (int index = 0; index < this->getPathCount (); index++) {
	const std::string& id = this->getPathId (index);

	if (this->getPathName (index) == nameOrId || (!id.empty () && id == nameOrId)) {
	    return index;
	}
    }

    return -1;
}

bool CCamera::queuePath (const int index) {
    if (this->m_finished || index < 0 || index >= this->getPathCount () || !this->m_entries[index].visible
	|| (this->m_camera.timelines[index].globalAnimation.has_value () && this->globalClock (index) == nullptr)) {
	return false;
    }

    this->m_queued = index;
    return true;
}

void CCamera::setPathVisible (const int index, const bool visible) {
    if (std::exchange (this->m_entries[index].visible, visible) == visible) {
	return;
    }

    if (visible) {
	this->m_bag.push_back (index);
	return;
    }

    std::erase (this->m_bag, index);

    for (int* waiting : { &this->m_play, &this->m_queued }) {
	if (*waiting == index) {
	    *waiting = -1;
	}
    }

    if (this->m_current == index && !this->m_finished) {
	this->m_current = -1;
    }
}

void CCamera::skipPath () {
    if (!this->m_finished) {
	this->m_play = -1;
	this->m_skip = true;
    }
}

void CCamera::restartSequence () {
    this->m_finished = false;
    this->m_moved = false;
    this->m_skip = false;
    this->m_play = -1;
    this->m_queued = -1;
    this->m_current = -1;
    this->m_bag.clear ();

    for (int index = 0; index < this->getPathCount (); index++) {
	this->m_entries[index].played = false;
	this->resetClock (index);
    }
}

bool CCamera::isSequenceFinished () const { return this->m_finished; }
