#include "CParticle.h"
#include "AudioBandRange.h"
#include "CImage.h"
#include "CMesh.h"
#include "CParticleDetail.h"
#include "CText.h"
#include "WallpaperEngine/Render/DrawStats.h"

#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Maths.h"
#include "WallpaperEngine/Render/Utils/NoiseUtils.h"
#include "WallpaperEngine/Render/Utils/RandomSeed.h"

#include <GL/glew.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <limits>
#include <numeric>

extern double g_Time;
extern double g_RealTime;

using namespace WallpaperEngine::Render::Objects;
using namespace WallpaperEngine::Render::Utils;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Render::Objects::ParticleDetail;

namespace {
EmitterClock startClock (const ParticleEmitter& emitter) {
    return { .delay = emitter.delay, .duration = emitter.duration, .pendingBurst = emitter.instantaneous };
}

bool isKnownEmitter (const ParticleEmitter& emitter) {
    return emitter.name == "boxrandom" || emitter.name == "sphererandom" || emitter.name == "layerimage"
	|| emitter.name == "layerpath";
}
}

CParticle::CParticle (Wallpapers::CScene& scene, const Particle& particle) :
    CObject (scene, particle), CRenderable (scene, particle, *particle.material->material),
    ScriptableObject (scene, particle), m_particle (particle) {
    m_randomFrame = particle.animationMode == "randomframe";
    this->registerProperty ("scale", *particle.scale->value);
    this->registerProperty ("angles", *particle.angles->value);
    this->registerProperty ("parallaxDepth", *particle.parallaxDepth->value);

    // scripts on the instance override keys run like on any other property (property table), the
    // particle reads the values live
    for (const auto& [name, value] : instanceOverrideProperties (particle.instanceOverride)) {
	this->registerProperty (name, *value, "obj" + std::to_string (this->getId ()), name);
    }

    this->detectTextureOrMissing ();
    m_worldSpace = (particle.flags & 1) != 0;
    m_rng.seed (randomSeed (static_cast<uint32_t> (this->getId ())));
    m_frameRng.seed (randomSeed (static_cast<uint32_t> (this->getId ())));

    m_plan = planRenderers (m_particle.renderers);

    for (const auto& emitter : particle.emitters) {
	if (m_ropeEmitterRate == 0.0f) {
	    m_ropeEmitterRate = emitter.rate;
	}
    }
    for (const auto& initializer : particle.initializers) {
	if (m_ropeMeanLifetime == 0.0f && initializer->is<LifetimeRandomInitializer> ()) {
	    const auto& lifetime = *initializer->as<LifetimeRandomInitializer> ();
	    m_ropeMeanLifetime = (lifetime.min->value->getFloat () + lifetime.max->value->getFloat ()) * 0.5f;
	}
    }

    // the pool is maxcount big whatever the count override says, that one only binds emitter rates
    const uint32_t requestedParticles = particle.maxCount > 0 ? particle.maxCount : DEFAULT_MAX_PARTICLES;
    const size_t floatsPerParticle = static_cast<size_t> (m_plan.trailSegments) * 4 * ROPE_FLOATS_PER_VERTEX
	+ (m_plan.has (RendererKind::Rope) ? 4 * ROPE_FLOATS_PER_VERTEX : 0)
	+ (m_plan.hasSprites () ? 4 * SPRITE_FLOATS_PER_VERTEX : 0);

    m_maxParticles = poolSize (particle.maxCount, floatsPerParticle);

    if (m_maxParticles < requestedParticles) {
	sLog.error (
	    "Particle system ", particle.name, " asks for ", requestedParticles, " particles, using ", m_maxParticles
	);
    }

    m_particles.resize (m_maxParticles);
    m_slotUsed.assign (m_maxParticles, 0);

    this->allocateGeometry ();
}

void CParticle::allocateGeometry () {
    constexpr size_t CORNERS = 4;

    if (m_plan.trailSegments > 0) {
	const size_t points = static_cast<size_t> (m_maxParticles) * m_plan.trailSegments;

	m_ropeTrail.vertices.resize (points * CORNERS * ROPE_FLOATS_PER_VERTEX);
	m_trailHistory.resize (points);
	m_trailCount.resize (m_maxParticles);
	m_trailScroll.resize (m_maxParticles);
	m_trailInterval = m_plan.trailLength / static_cast<float> (m_plan.trailSegments);
    }

    if (m_plan.has (RendererKind::Rope)) {
	const size_t segments = std::max (1u, m_maxParticles - 1);

	m_rope.vertices.resize (segments * CORNERS * ROPE_FLOATS_PER_VERTEX);
    }

    if (m_plan.hasSprites ()) {
	m_sprites.vertices.resize (static_cast<size_t> (m_maxParticles) * CORNERS * SPRITE_FLOATS_PER_VERTEX);
    }
}

CParticle::CParticle (CParticle& parent, const ParticleChild& child) : CParticle (parent.getScene (), *child.particle) {
    m_parent = &parent;
    m_childDefinition = &child;
    m_placement = child.transform;
}

void CParticle::noteStats (double milliseconds) const {
    WallpaperEngine::Render::DrawStats::particleSystem (
	this,
	{ m_particleCount, m_particles.size (), m_particles.size () * sizeof (ParticleInstance), milliseconds,
	  this->getId (), this->liveBox () }
    );
}

std::optional<std::array<float, 6>> CParticle::liveBox () const {
    glm::vec3 low (std::numeric_limits<float>::max ());
    glm::vec3 high (std::numeric_limits<float>::lowest ());

    float ratio = 0.5f;

    if (const auto texture = this->getTexture (); texture != nullptr && texture->getResolution ()->x > 0.0f) {
	ratio *= texture->getResolution ()->y / texture->getResolution ()->x;
    }

    // half a particle's height to every side, in depth too, and only the system's own particles; of a sprite sheet the
    // proportions of the whole picture count
    for (uint32_t i = 0; i < m_particleCount; i++) {
	const glm::vec3 at (m_worldModelMatrix * glm::vec4 (m_particles[i].position, 1.0f));
	const float half = m_particles[i].size * ratio * glm::length (glm::vec3 (m_worldModelMatrix[0]));

	if (std::isfinite (at.x + at.y + at.z + half)) {
	    low = glm::min (low, at - half);
	    high = glm::max (high, at + half);
	}
    }

    if (!(low.x <= high.x)) {
	return std::nullopt;
    }

    return std::array { low.x, low.y, low.z, high.x, high.y, high.z };
}

CParticle::~CParticle () {
    WallpaperEngine::Render::DrawStats::forgetParticleSystem (this);

    for (const auto& draw : m_draws) {
	glDeleteVertexArrays (1, &draw.vao);
    }

    for (const auto* geometry : { &m_sprites, &m_rope, &m_ropeTrail }) {
	const GLuint buffers[] = { geometry->vbo, geometry->ebo };

	glDeleteBuffers (2, buffers);
    }
}

void CParticle::setup () {
    if (m_initialized) {
	return;
    }

    if (m_particle.material && m_particle.material->material && !m_particle.material->material->passes.empty ()) {
	auto& firstPass = *m_particle.material->material->passes.begin ();

	auto overbrightIt = firstPass->constants.find ("ui_editor_properties_overbright");
	if (overbrightIt != firstPass->constants.end ()) {
	    m_overbright = overbrightIt->second->value->getFloat ();
	}

	// REFRACT's strength, a material constant of common_particles.h (default 0.05, range -1 to 1)
	auto refractIt = firstPass->constants.find ("ui_editor_properties_refract_amount");
	if (refractIt != firstPass->constants.end ()) {
	    m_refractAmount = refractIt->second->value->getFloat ();
	}
    }

    if (const auto texture = getTexture (); texture && texture->isAnimated ()) {
	m_spritesheetFrames = static_cast<int> (texture->getFrames ().size ());
    }

    // wallpaper64.exe system flag 2: only angularvelocityrandom and angularmovement make angular speed a thing, the
    // remap components ignore it otherwise
    for (const auto& initializer : m_particle.initializers) {
	if (initializer && initializer->is<AngularVelocityRandomInitializer> ()) {
	    m_hasAngularVelocity = true;
	}
    }
    for (const auto& op : m_particle.operators) {
	if (op && op->is<AngularMovementOperator> ()) {
	    m_hasAngularVelocity = true;
	}
    }

    setupEmitters ();
    setupInitializers ();
    setupOperators ();
    setupPasses ();

    m_controlPoints.resize (8);
    for (const auto& cp : m_particle.controlPoints) {
	if (cp.id >= 0 && cp.id < 8) {
	    auto& point = m_controlPoints[cp.id];
	    point.offset = cp.offset;
	    point.linkMouse = (cp.flags & 1) != 0;
	    point.worldSpace = (cp.flags & 2) != 0;
	    point.followParent = (cp.flags & 4) != 0;
	    point.copyUntransformed = (cp.flags & 8) != 0;
	    point.parentIndex = cp.parentControlPoint;
	    // WE starts every control point as a plain translation to its offset
	    point.position = point.offset;

	    if (point.linkMouse) {
		m_hasMouseControlPoint = true;
	    }
	}
    }
    for (size_t i = 0; i < m_controlPoints.size (); i++) {
	m_controlPoints[i].remapOutput = (m_particle.remapOutputControlPoints & (1u << i)) != 0;
    }

    this->updateFrame ();
    this->updateControlPoints ();

    m_initialized = true;

    this->refreshColorOverride ();
    this->setupChildren ();
}

bool CParticle::isShown () const { return this->getScene ().isVisible (*this); }

void CParticle::simulate () {
    if (!m_initialized) {
	return;
    }

    if (!this->isShown ()) {
	// WE starts the layer's time over while it is hidden
	m_layerTime = 0.0;
	return;
    }

    const auto playback = this->getPlayback ();
    const double currentTime = m_hasMouseControlPoint ? g_RealTime : g_Time;

    if (m_time == 0.0) {
	if (playback == Playback::Playing) {
	    this->prewarm (currentTime);
	}
	m_time = currentTime;
	return;
    }

    auto dt = static_cast<float> (currentTime - m_time);
    m_time = currentTime;

    if (dt > 0.0f) {
	dt = std::min (dt, 0.1f);
	update (dt);
    }
}

void CParticle::render () {
    if (!m_initialized || !this->isShown ()) {
	return;
    }

    this->copyRefractSources ();
    this->draw (glm::mat4 (1.0f));
}

void CParticle::updateTextures () const {
    for (const auto& draw : m_draws) {
	if (draw.pass != nullptr) {
	    draw.pass->updatePlaybackTextures ();
	}
    }

    for (const auto& child : m_staticChildren) {
	child->updateTextures ();
    }

    for (const auto& slot : m_eventChildren) {
	for (const auto& child : slot.active) {
	    child->updateTextures ();
	}
    }
}

void CParticle::idleVideoTextures () const {
    for (const auto& draw : m_draws) {
	if (draw.pass != nullptr) {
	    draw.pass->idlePlaybackTextures ();
	}
    }

    for (const auto& child : m_staticChildren) {
	child->idleVideoTextures ();
    }

    for (const auto& slot : m_eventChildren) {
	for (const auto& child : slot.active) {
	    child->idleVideoTextures ();
	}
    }
}

void CParticle::copyRefractSources () const {
    this->copyRefractSource ();

    for (const auto& child : m_staticChildren) {
	child->copyRefractSources ();
    }

    for (const auto& slot : m_eventChildren) {
	for (const auto& child : slot.active) {
	    child->copyRefractSources ();
	}
    }
}

void CParticle::draw (const glm::mat4& base) {
    // world space systems draw with the stack's base, everything else multiplies
    // its +928 matrix onto what the parent left
    const glm::mat4 placement = m_parent == nullptr ? this->objectMatrix () : m_placement;
    const glm::mat4 top = m_worldSpace ? base : base * placement;
    m_worldModelMatrix = m_worldSpace ? glm::mat4 (1.0f) : top;
    m_modelMatrix = this->sceneMatrix () * m_worldModelMatrix;

    if (m_particleCount > 0 && m_particle.material) {
	this->renderParticles ();
    }

    if (m_staticChildren.empty () && m_eventChildren.empty ()) {
	return;
    }

    // drawn right away, depth first: static children, then event children slot by slot. A world space system
    // hands down its raw +928 matrix, for a static child that is only the child transform, not its full frame
    const glm::mat4 childBase = m_worldSpace ? placement : top;
    for (const auto& child : m_staticChildren) {
	child->draw (childBase);
    }
    for (const auto& slot : m_eventChildren) {
	for (const auto& child : slot.active) {
	    child->draw (childBase);
	}
    }
}

void CParticle::prewarm (double now) {
    if (m_prewarmed || m_particle.startTime <= 0.0f) {
	return;
    }
    m_prewarmed = true;

    // whole fixed steps, coarser ones for big systems, and no child events meanwhile
    const float step = m_particle.maxCount < 500 ? 0.05f : 0.2f;
    // the longest one installed is 1000 s; a file asking for more (4294967296 never got past 2^25 in the float count)
    // would freeze the wallpaper at load
    constexpr float MaxStartTime = 3600.0f;
    const float startTime = std::min (m_particle.startTime, MaxStartTime);

    if (startTime < m_particle.startTime) {
	sLog.error ("Particle starttime ", m_particle.startTime, " is too long, using ", MaxStartTime);
    }

    m_prewarming = true;
    m_time = now - startTime;
    for (float done = 0.0f; done < startTime; done += step) {
	m_time += step;
	update (step);
    }
    m_time = now;
    m_prewarming = false;
}

bool CParticle::isPlaying () const {
    // never while paused, otherwise while anything still emits or lives, children included
    return this->getPlayback () != Playback::Paused && !this->isFinished ();
}

void CParticle::applyPlayback (Playback playback) {
    // wallpaper64.exe 2.8.42 IParticleSystem: pause only holds back the emitters (+1719 bit 1, read),
    // stop leaves the pause alone
    if (playback == Playback::Paused) {
	this->setPlayback (Playback::Paused);
	return;
    }

    if (playback == Playback::Playing) {
	// a system with nothing left lets its emitters go again, their timers stay
	this->setPlayback (Playback::Playing);

	if (this->isFinished ()) {
	    this->resumeEmitters ();
	}
	return;
    }

    // every particle and child gone, the emitters back at their start but finished
    this->restart ();
    this->finishEmitters ();
}

const CParticle& CParticle::root () const {
    const CParticle* root = this;

    while (root->m_parent != nullptr) {
	root = root->m_parent;
    }

    return *root;
}

bool CParticle::emissionPaused () const { return this->root ().getPlayback () == Playback::Paused; }

void CParticle::finishEmitters () {
    for (auto& clock : m_emitterClocks) {
	clock.finished = true;
    }
    for (const auto& child : m_staticChildren) {
	child->finishEmitters ();
    }
}

void CParticle::resumeEmitters () {
    for (auto& clock : m_emitterClocks) {
	clock.finished = false;
    }
    m_emissionStopped = false;
    for (const auto& child : m_staticChildren) {
	child->resumeEmitters ();
    }
}

void CParticle::emitParticles (int count) {
    // nothing for a negative count. WE then runs the emission with dt 0, which adds it to every emitter's spawn count,
    // paused or not, as long as the pool has room
    if (count < 0) {
	return;
    }

    m_forcedEmission = count == 0 ? 1 : static_cast<uint32_t> (count);
    const uint32_t firstNew = m_particleCount;

    for (auto& emitter : m_emitters) {
	emitter (m_particles, m_particleCount, 0.0f);
    }

    m_forcedEmission = 0;
    this->registerNewParticles (firstNew);
}

void CParticle::registerNewParticles (uint32_t firstNew) {
    for (uint32_t i = firstNew; i < m_particleCount; i++) {
	auto& p = m_particles[i];
	p.id = m_nextParticleId++;

	// WE puts a new particle in the lowest free pool slot
	const auto freeSlot = std::find (m_slotUsed.begin (), m_slotUsed.end (), 0);
	p.slot = static_cast<uint32_t> (freeSlot - m_slotUsed.begin ());
	if (freeSlot != m_slotUsed.end ()) {
	    *freeSlot = 1;
	}
	m_slotExtent = std::max (m_slotExtent, p.slot + 1);
	if (p.slot < m_ghostUsed.size ()) {
	    m_ghostUsed[p.slot] = 0;
	}

	// at the end of WE's step: a new particle's whole trail history starts where it spawned
	if (!m_trailHistory.empty ()) {
	    std::fill_n (
		m_trailHistory.begin () + static_cast<std::ptrdiff_t> (i) * m_plan.trailSegments, m_plan.trailSegments,
		p.position
	    );
	    m_trailCount[i] = 1;
	    m_trailScroll[i] = 0;
	}

	if (m_hasBirthEvents && !m_prewarming) {
	    m_births.push_back (p.id);
	}
    }
}

void CParticle::update (float dt) {
    const float childDt = dt;

    // instanceoverride "rate" scales the whole simulation's time, not only emission
    dt *= m_particle.instanceOverride.rate->value->getFloat ();

    // prewarming runs the simulation directly, the layer and system clocks only move in real updates
    if (!m_prewarming) {
	m_systemTime += dt;
	if (m_parent == nullptr) {
	    m_layerTime += dt;
	}
    }
    this->m_realClock.update (g_RealTime);

    this->refreshColorOverride ();

    // ages first, so a new particle is drawn at age 0 on its first frame, then control points,
    // emission and operators
    // WE 2.9 (`sub_14020AB60`): a rate of 0 or less freezes the system, 2.8 went on at 0.01
    const bool running = dt > 0.0f;

    if (running) {
	this->ageAndCompactParticles (dt);
    }

    this->updateFrame ();
    this->updateControlPoints ();
    this->moveControlPoints (dt);

    if (running && !this->emissionPaused () && !m_emissionStopped) {
	const uint32_t firstNew = m_particleCount;

	for (auto& emitter : m_emitters) {
	    emitter (m_particles, m_particleCount, dt);
	}

	this->registerNewParticles (firstNew);
    }

    const bool halfSteps = ParticleDetail::runsHalfSteps (this->frameRateSetting ());
    const float stepDt = halfSteps ? dt * 0.5f : dt;

    for (int remaining = !running ? 0 : halfSteps ? 2 : 1; remaining > 0; remaining--) {
	m_firstHalfStep = remaining == 2;
	this->resetFromSpawnValues ();

	for (auto& op : m_operators) {
	    op (m_particles, m_particleCount, m_controlPoints, static_cast<float> (m_time), stepDt);
	}
    }

    if (running) {
	this->updateSpriteFrames ();
	this->pushTrailHistory (dt);
    }

    // prewarming leaves children alone, static ones prewarm on their own when created
    if (!m_prewarming) {
	this->updateChildren (childDt);
    }
}

void CParticle::ageAndCompactParticles (float dt) {
    for (uint32_t i = 0; i < m_particleCount; i++) {
	m_particles[i].age += dt;
    }

    uint32_t writeIdx = 0;
    for (uint32_t readIdx = 0; readIdx < m_particleCount; readIdx++) {
	if (m_particles[readIdx].isAlive ()) {
	    if (writeIdx != readIdx) {
		m_particles[writeIdx] = m_particles[readIdx];
		if (!m_trailHistory.empty ()) {
		    std::copy_n (
			m_trailHistory.begin () + static_cast<std::ptrdiff_t> (readIdx) * m_plan.trailSegments,
			m_plan.trailSegments,
			m_trailHistory.begin () + static_cast<std::ptrdiff_t> (writeIdx) * m_plan.trailSegments
		    );
		    m_trailCount[writeIdx] = m_trailCount[readIdx];
		    m_trailScroll[writeIdx] = m_trailScroll[readIdx];
		}
	    }
	    writeIdx++;
	} else {
	    const uint32_t slot = m_particles[readIdx].slot;
	    if (slot < m_slotUsed.size ()) {
		m_slotUsed[slot] = 0;
	    }
	    if (slot < m_ghostUsed.size ()) {
		m_ghosts[slot] = m_particles[readIdx];
		m_ghostUsed[slot] = 1;
	    }
	    if (m_hasDeathEvents && !m_prewarming) {
		m_deaths.push_back (m_particles[readIdx]);
	    }
	}
    }
    m_ropeDeaths += m_particleCount - writeIdx;
    m_particleCount = writeIdx;
}

void CParticle::moveControlPoints (float dt) {
    for (auto& cp : m_controlPoints) {
	cp.movement = cp.hasPreviousPosition ? cp.position - cp.previousPosition : glm::vec3 (0.0f);
	cp.velocity = cp.hasPreviousPosition && dt > 0.0f ? cp.movement / dt : glm::vec3 (0.0f);
	cp.previousPosition = cp.position;
	cp.hasPreviousPosition = true;
    }
}

// WE starts from the spawn values of what a remapvalue writes, and remembers where particles are for
// collisionquad
void CParticle::resetFromSpawnValues () {
    if (!(m_resetSizeFromBase || m_resetAlphaFromBase || m_resetColorFromBase || m_tracksPreviousPosition)) {
	return;
    }

    for (uint32_t i = 0; i < m_particleCount; i++) {
	auto& p = m_particles[i];
	if (m_resetSizeFromBase) {
	    p.size = p.initial.size;
	}
	if (m_resetAlphaFromBase) {
	    p.alpha = p.initial.alpha;
	}
	if (m_resetColorFromBase) {
	    p.color = p.initial.color;
	}
	if (m_tracksPreviousPosition) {
	    p.previousPosition = p.position;
	}
    }
}

void CParticle::updateSpriteFrames () {
    if (m_spritesheetFrames <= 0) {
	return;
    }

    for (uint32_t i = 0; i < m_particleCount; i++) {
	auto& p = m_particles[i];

	// frame = age / lifetime * sequencemultiplier, the shader takes frac of it. WE's loader only
	// knows "randomframe", every other mode is this one, and the texture's own frame times are not used
	if (m_randomFrame) {
	    if (p.frame < 0.0f) {
		p.frame
		    = static_cast<float> (std::uniform_int_distribution<int> (0, m_spritesheetFrames - 1) (m_frameRng));
	    }
	} else {
	    p.frame = p.getLifetimePos () * m_particle.sequenceMultiplier * static_cast<float> (m_spritesheetFrames);
	}
    }
}

// every interval each particle pushes its position to the front of its history. It runs with the
// vertex build, which prewarming skips
void CParticle::pushTrailHistory (float dt) {
    if (m_trailHistory.empty () || m_prewarming) {
	return;
    }

    m_trailTimer -= dt;
    if (m_trailTimer > 0.0f) {
	return;
    }

    m_trailTimer = m_trailInterval;
    for (uint32_t i = 0; i < m_particleCount; i++) {
	const auto history = m_trailHistory.begin () + static_cast<std::ptrdiff_t> (i) * m_plan.trailSegments;
	std::copy_backward (history, history + m_plan.trailSegments - 1, history + m_plan.trailSegments);
	*history = m_particles[i].position;
	m_trailCount[i] = static_cast<uint16_t> (std::min<int> (m_trailCount[i] + 1, m_plan.trailSegments));
	m_trailScroll[i]++;
    }
}

void CParticle::refreshColorOverride () {
    const auto& instanceOverride = m_particle.instanceOverride;
    const glm::vec3 color = instanceOverride.colorn->value->getVec3 ();
    const glm::vec3 distance = glm::abs (m_particle.colorReference - color);

    m_colorOverride.active = (instanceOverride.hasColor || m_scriptColor) && color.r >= 0.0f
	&& (m_particle.flags & 8) == 0
	&& (distance.x >= 0.0035294117f || distance.y >= 0.0035294117f || distance.z >= 0.0035294117f)
	&& (m_parent == nullptr || m_parent->m_colorOverride.active);

    // the spawn color starts at the brightness override (HDR scene rendering only, not with particle
    // flag 8). A file without a color initializer, or any scene before version 5, also multiplies by the color
    const float brightness
	= getScene ().isHDR () && (m_particle.flags & 8) == 0 ? instanceOverride.brightness->value->getFloat () : 1.0f;
    m_colorOverride.tint
	= (m_colorOverride.active && m_particle.overrideColorTints ? color : glm::vec3 (1.0f)) * brightness;

    if (m_colorOverride.active) {
	m_colorOverride.hsv = WallpaperEngine::Maths::rgbToHsv (color);
	m_colorOverride.shift = m_colorOverride.hsv - WallpaperEngine::Maths::rgbToHsv (m_particle.colorReference);
    }
}

void CParticle::setupChildren () {
    for (const auto& child : m_particle.children) {
	if (child.particle == nullptr) {
	    continue;
	}

	if (child.type == ParticleChildType::Static) {
	    std::unique_ptr<CParticle> instance (new CParticle (*this, child));
	    instance->setup ();
	    instance->prewarm (m_time);
	    m_staticChildren.push_back (std::move (instance));
	    continue;
	}

	m_eventChildren.push_back (EventChildSlot { .child = &child, .active = {}, .pool = {} });
	m_hasBirthEvents |= child.type != ParticleChildType::EventDeath;
	m_hasDeathEvents |= child.type == ParticleChildType::EventDeath;
    }
}

const ParticleInstance* CParticle::findParticle (uint32_t id) const {
    const auto end = m_particles.begin () + m_particleCount;
    const auto it = std::lower_bound (m_particles.begin (), end, id, [] (const ParticleInstance& p, uint32_t value) {
	return p.id < value;
    });

    return it != end && it->id == id ? &*it : nullptr;
}

void CParticle::placeChild (const glm::mat4& placement) { m_placement = placement; }

glm::mat4 CParticle::eventPlacement (const ParticleChild& child, const glm::vec3& position) const {
    // particle positions are in this system's frame, or the world when it is world space; the child's +928
    // matrix is relative to this frame, or the world when the child is world space
    const glm::mat4 placement = glm::translate (glm::mat4 (1.0f), position) * child.transform;
    const bool childWorldSpace = (child.particle->flags & 1) != 0;

    if (childWorldSpace == m_worldSpace) {
	return placement;
    }

    return childWorldSpace ? m_frame * placement : glm::inverse (m_frame) * placement;
}

glm::mat4 CParticle::objectMatrix () const {
    // WE's world matrix, parent chain included: particles parented to a layer or group move and scale with it
    glm::mat4 matrix = getScene ().objectWorldMatrix (m_particle);

    // ortho scenes only, disableparallax is already folded in
    if (getScene ().getScene ().camera.parallax.enabled->value->getBool ()
	&& !getScene ().getCamera ().isPerspective ()) {
	const glm::vec2 offset = getScene ().getParallaxOffset (m_particle);
	matrix = glm::translate (glm::mat4 (1.0f), glm::vec3 (offset.x, -offset.y, 0.0f)) * matrix;
    }

    return matrix;
}

glm::mat4 CParticle::sceneMatrix () const {
    if (getScene ().getCamera ().isPerspective ()) {
	return glm::mat4 (1.0f);
    }

    return glm::scale (glm::mat4 (1.0f), glm::vec3 (1.0f, -1.0f, 1.0f))
	* glm::translate (
	       glm::mat4 (1.0f),
	       glm::vec3 (
		   static_cast<float> (-getScene ().getWidth ()) / 2.0f,
		   static_cast<float> (-getScene ().getHeight ()) / 2.0f, 0.0f
	       )
	);
}

void CParticle::updateFrame () {
    if (m_parent == nullptr) {
	m_placement = this->objectMatrix ();
	m_frame = m_placement;
    } else if (m_worldSpace && m_childDefinition->type != ParticleChildType::Static) {
	// WE replaces the stack top for world space systems
	m_frame = m_placement;
    } else {
	// static children go through, which always multiplies
	m_frame = m_parent->m_frame * m_placement;
    }
}

void CParticle::updateControlPoints () {
    const glm::mat4 toLocal = glm::inverse (m_frame);
    const bool takesParentParticles = m_childDefinition != nullptr && (m_childDefinition->flags & 1) != 0;
    const int firstParticlePoint = m_childDefinition != nullptr ? m_childDefinition->controlPointStartIndex : 0;

    for (size_t i = 0; i < m_controlPoints.size (); i++) {
	auto& cp = m_controlPoints[i];

	if (cp.remapOutput) {
	    continue;
	}

	if (cp.linkMouse) {
	    // the cursor through the scene camera replaces the point's translation, its offset plays no part
	    glm::vec3 cursor = getScene ().unprojectCursor ();
	    if (getScene ().getCamera ().isPerspective ()) {
		// WE keeps x and y of the far plane's point only
		cursor.z = 0.0f;
	    }
	    const glm::vec3 position = glm::vec3 (glm::inverse (this->sceneMatrix ()) * glm::vec4 (cursor, 1.0f));

	    cp.position = m_worldSpace ? glm::vec3 (position.x, position.y, 0.0f)
				       : glm::vec3 (toLocal * glm::vec4 (position, 1.0f));
	    continue;
	}

	if (cp.followParent && m_parent != nullptr && cp.parentIndex >= 0
	    && cp.parentIndex < static_cast<int> (m_parent->m_controlPoints.size ())) {
	    const auto& source = m_parent->m_controlPoints[cp.parentIndex];
	    glm::mat4 matrix (source.orientation);
	    matrix[3] = glm::vec4 (source.position, 1.0f);

	    if (!cp.copyUntransformed && !(m_worldSpace && m_parent->m_worldSpace)) {
		if (m_worldSpace) {
		    matrix = m_parent->m_frame * matrix;
		} else if (m_parent->m_worldSpace) {
		    matrix = toLocal * matrix;
		} else {
		    matrix = toLocal * m_parent->m_frame * matrix;
		}
	    }

	    cp.orientation = glm::mat3 (matrix);
	    cp.position = glm::vec3 (matrix[3]);
	    continue;
	}

	// the parent's particles own these
	if (!cp.followParent && takesParentParticles && static_cast<int> (i) >= firstParticlePoint) {
	    continue;
	}

	// the point's local matrix (its offset, or what the instance override made of it) is local
	// unless flag 2 says world, and the point lives in the system's space. Control point 0 of a world space system
	// always counts as local
	const glm::mat4 local = localControlPointMatrix (i);
	glm::mat4 matrix;
	if (m_worldSpace) {
	    matrix = cp.worldSpace && i != 0 ? local : m_frame * local;
	} else {
	    matrix = cp.worldSpace ? toLocal * local : local;
	}

	cp.orientation = glm::mat3 (matrix);
	cp.position = glm::vec3 (matrix[3]);
    }
}

void CParticle::spawnEventChildren (ParticleChildType type, const ParticleInstance& particle, bool alive) {
    for (auto& slot : m_eventChildren) {
	const auto& child = *slot.child;

	if (slot.broken || child.type != type
	    || slot.active.size () >= static_cast<size_t> (std::max (0, child.maxCount))) {
	    continue;
	}
	if (WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) > child.probability) {
	    continue;
	}

	const glm::mat4 placement = this->eventPlacement (child, particle.position);

	std::unique_ptr<CParticle> instance;
	if (!slot.pool.empty ()) {
	    instance = std::move (slot.pool.back ());
	    slot.pool.pop_back ();
	    instance->placeChild (placement);
	    instance->restart ();
	} else {
	    // the first one is made in the middle of a frame, a shader that does not compile must not end the wallpaper
	    try {
		instance.reset (new CParticle (*this, child));
		instance->m_placement = placement;
		instance->setup ();
	    } catch (const std::exception& e) {
		sLog.error (
		    "Particle ", m_particle.name, " goes on without its child ", child.particle->name, ": ", e.what ()
		);
		slot.broken = true;
		continue;
	    }
	}

	// the inherit components read the event's particle from the first emission on, prewarm included
	instance->m_eventId = alive ? std::optional<uint32_t> (particle.id) : std::nullopt;
	instance->m_eventParticle = particle;
	instance->m_hasEventParticle = true;
	instance->m_following = type == ParticleChildType::EventFollow;
	instance->m_time = m_time;
	instance->prewarm (m_time);
	slot.active.push_back (std::move (instance));
    }
}

void CParticle::passControlPoints (CParticle& child, const ParticleChild& definition) const {
    // child flags bit 0 hands the parent's particles to the control points from the start index on,
    // one each in order. WE never gets past a control point that follows the cursor or the parent or that a remap
    // component owns (flags & 0x10005)
    if ((definition.flags & 1) == 0) {
	return;
    }

    // only the space switch through this system's frame, WE doesn't undo the child's own placement
    glm::mat4 transform (1.0f);
    if (m_worldSpace && !child.m_worldSpace) {
	transform = glm::inverse (m_frame);
    } else if (!m_worldSpace && child.m_worldSpace) {
	transform = m_frame;
    }

    auto& points = child.m_controlPoints;
    int index = std::max (0, definition.controlPointStartIndex);
    if (index >= static_cast<int> (points.size ()) || m_particleCount == 0) {
	return;
    }

    // WE walks its particle pool slot by slot, so the particles go out in slot order, not by age
    std::vector<uint32_t> order (m_particleCount);
    std::iota (order.begin (), order.end (), 0u);
    const size_t wanted = std::min<size_t> (order.size (), points.size () - index);
    std::partial_sort (
	order.begin (), order.begin () + static_cast<long> (wanted), order.end (),
	[this] (uint32_t a, uint32_t b) { return m_particles[a].slot < m_particles[b].slot; }
    );

    for (size_t n = 0; n < wanted; n++) {
	auto& cp = points[index];
	if (cp.linkMouse || cp.followParent || cp.remapOutput) {
	    break;
	}
	cp.position = glm::vec3 (transform * glm::vec4 (m_particles[order[n]].position, 1.0f));
	index++;
    }
}

void CParticle::updateChildren (float dt) {
    for (const auto& child : m_staticChildren) {
	this->passControlPoints (*child, *child->m_childDefinition);
	child->m_time += dt;
	child->update (dt);
    }

    if (m_eventChildren.empty ()) {
	return;
    }

    // WE's death step, then the end of its birth step
    for (const auto& particle : m_deaths) {
	this->spawnEventChildren (ParticleChildType::EventDeath, particle, false);
    }
    m_deaths.clear ();

    for (const uint32_t id : m_births) {
	if (const auto* p = this->findParticle (id)) {
	    const ParticleInstance particle = *p;
	    this->spawnEventChildren (ParticleChildType::EventFollow, particle, true);
	    this->spawnEventChildren (ParticleChildType::EventSpawn, particle, true);
	}
    }
    m_births.clear ();

    // followers move with their particle, once it dies they stop emitting and fade out,
    // and finished instances go back to the pool
    for (auto& slot : m_eventChildren) {
	for (auto it = slot.active.begin (); it != slot.active.end ();) {
	    CParticle& child = **it;

	    if (child.m_eventId.has_value ()) {
		if (const auto* p = this->findParticle (*child.m_eventId)) {
		    child.m_eventParticle = *p;
		    if (child.m_following) {
			child.placeChild (this->eventPlacement (*slot.child, p->position));
		    }
		} else {
		    child.m_eventId.reset ();
		    if (child.m_following) {
			child.m_emissionStopped = true;
		    }
		}
	    }

	    this->passControlPoints (child, *slot.child);
	    child.m_time += dt;
	    child.update (dt);

	    if (child.isFinished ()) {
		slot.pool.push_back (std::move (*it));
		it = slot.active.erase (it);
	    } else {
		++it;
	    }
	}
    }
}

void CParticle::clearEventChildren () {
    for (auto& slot : m_eventChildren) {
	for (auto& child : slot.active) {
	    slot.pool.push_back (std::move (child));
	}
	slot.active.clear ();
    }
    m_births.clear ();
    m_deaths.clear ();
}

void CParticle::restart () {
    m_particleCount = 0;
    m_ropeDeaths = 0;
    std::fill (m_slotUsed.begin (), m_slotUsed.end (), 0);
    std::fill (m_ghostUsed.begin (), m_ghostUsed.end (), 0);
    m_slotExtent = 0;
    m_systemTime = 0.0;
    m_emitters.clear ();
    setupEmitters ();
    m_emissionStopped = false;
    m_prewarmed = false;
    m_eventId.reset ();
    m_hasEventParticle = false;
    m_following = false;
    for (auto& cp : m_controlPoints) {
	cp.hasPreviousPosition = false;
    }
    for (auto& counter : m_sequences) {
	counter.sequence = 0.0f;
    }

    for (const auto& child : m_staticChildren) {
	child->restart ();
    }
    this->clearEventChildren ();
}

void CParticle::restartEmission () {
    m_systemTime = 0.0;
    m_emitterClocks.clear ();
    for (const auto& emitter : m_particle.emitters) {
	if (isKnownEmitter (emitter)) {
	    m_emitterClocks.push_back (startClock (emitter));
	}
    }
    m_emissionStopped = false;
    for (auto& counter : m_sequences) {
	counter.sequence = 0.0f;
    }

    for (const auto& child : m_staticChildren) {
	child->restartEmission ();
    }
}

void CParticle::startEmitterPeriod () {
    // static children with child flag 2 start emitting over, the particles already out stay
    for (const auto& child : m_staticChildren) {
	if ((child->m_childDefinition->flags & 2) != 0) {
	    child->restartEmission ();
	}
    }
    for (auto& counter : m_sequences) {
	if (counter.periodReset) {
	    counter.sequence = 0.0f;
	}
    }
}

bool CParticle::isFinished () const {
    if (m_particleCount > 0 || (!m_emissionStopped && !this->emittersExhausted ())) {
	return false;
    }

    for (const auto& child : m_staticChildren) {
	if (!child->isFinished ()) {
	    return false;
	}
    }
    for (const auto& slot : m_eventChildren) {
	if (!slot.active.empty ()) {
	    return false;
	}
    }

    return true;
}

DynamicValue* CParticle::emitterCountOverride () const {
    // WE binds the instanceoverride count to every emitter's rate, speed to its
    // speedmin/speedmax, unless particle flag 0x20 / 0x10
    return (m_particle.flags & 0x20) == 0 ? m_particle.instanceOverride.count->value.get () : nullptr;
}

bool CParticle::emittersExhausted () const {
    return std::all_of (m_emitterClocks.begin (), m_emitterClocks.end (), [] (const EmitterClock& clock) {
	return clock.finished;
    });
}

const Particle& CParticle::getParticle () const { return m_particle; }

const float& CParticle::getBrightness () const { return m_overbright; }

const float& CParticle::getUserAlpha () const { return m_particle.instanceOverride.alpha->value->getFloat (); }

const float& CParticle::getAlpha () const { return m_particle.instanceOverride.alpha->value->getFloat (); }

const glm::vec3& CParticle::getColor () const {
    static const glm::vec3 defaultColor (1.0f);
    if (m_particle.instanceOverride.color && m_particle.instanceOverride.color->value) {
	return m_particle.instanceOverride.color->value->getVec3 ();
    }
    return defaultColor;
}

const glm::vec4& CParticle::getColor4 () const {
    static const glm::vec4 defaultColor (1.0f);
    if (m_particle.instanceOverride.color && m_particle.instanceOverride.color->value) {
	return m_particle.instanceOverride.color->value->getVec4 ();
    }
    return defaultColor;
}

const glm::vec3& CParticle::getCompositeColor () const { return getColor (); }

void CParticle::setupEmitters () {
    m_emitterClocks.clear ();
    m_imageEmitters.clear ();

    for (const auto& emitter : m_particle.emitters) {
	EmitterFunc func;

	if (emitter.name == "boxrandom") {
	    func = createBoxEmitter (emitter);
	} else if (emitter.name == "sphererandom") {
	    func = createSphereEmitter (emitter);
	} else if (emitter.name == "layerimage") {
	    func = createImageEmitter (emitter);
	} else if (emitter.name == "layerpath") {
	    func = createLayerPathEmitter (emitter);
	} else {
	    sLog.out ("Unknown emitter type: ", emitter.name);
	    continue;
	}

	if (func) {
	    m_emitterClocks.push_back (startClock (emitter));
	    m_emitters.push_back (std::move (func));
	}
    }
}

void CParticle::advanceEmitterPeriod (EmitterClock& clock, const ParticleEmitter& emitter, float dt, float& emitRate) {
    // the loader clamps both minimums to their maximum
    if (clock.period <= 0.0f) {
	clock.period += dt;
	if (clock.period < 0.0f) {
	    emitRate = 0.0f;
	} else {
	    const float minDuration = std::min (emitter.minPeriodicDuration, emitter.maxPeriodicDuration);
	    clock.period
		= WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * (emitter.maxPeriodicDuration - minDuration)
		+ minDuration;
	    clock.pendingBurst = emitter.instantaneous;
	    clock.emittedInPeriod = 0;
	    this->startEmitterPeriod ();
	    if (emitter.name == "layerpath" && (emitter.flags & 0x10000) != 0) {
		clock.sequence = 0.0;
		clock.sequenceDirection = 1.0f;
	    }
	}
    } else {
	clock.period -= dt;
	if (clock.period < 0.0f) {
	    const float minDelay = std::min (emitter.minPeriodicDelay, emitter.maxPeriodicDelay);
	    clock.period
		= -(WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * (emitter.maxPeriodicDelay - minDelay)
		    + minDelay);
	}
    }
}

uint32_t CParticle::accumulateEmission (
    EmitterClock& clock, const ParticleEmitter& emitter, float emitRate, float dt, uint32_t toEmit, int maxPerPeriod
) {
    const bool periodic = (emitter.flags & 4) != 0;

    toEmit += clock.pendingBurst;
    clock.pendingBurst = 0;

    // WE takes the burst off the accumulator too, so an instantaneous burst holds the rate back
    const float accumulated = emitRate * dt + clock.accumulator;
    if (accumulated < 1.0f || clock.duration < 0.0f) {
	clock.accumulator = accumulated - static_cast<float> (toEmit);
	return toEmit;
    }

    int n = static_cast<int> (std::floor (accumulated));
    clock.accumulator = accumulated - static_cast<float> (n + static_cast<int> (toEmit));
    if ((emitter.flags & 2) != 0) {
	n = std::min (n, 1);
    }
    if (periodic && maxPerPeriod != 0) {
	n = std::min (std::max (maxPerPeriod - clock.emittedInPeriod, 0), n);
	clock.emittedInPeriod += n;
    }

    return toEmit + static_cast<uint32_t> (std::max (n, 0));
}

// after the spawn: the delay runs down first, then the duration. Without a duration an emitter stops right away
// unless it has a rate or a periodic burst
void CParticle::advanceEmitterLifetime (EmitterClock& clock, const ParticleEmitter& emitter, float rate, float dt) {
    const bool periodic = (emitter.flags & 4) != 0;

    if (clock.delay > 0.0f) {
	clock.delay -= dt;
    } else if (clock.duration <= 0.0f) {
	if (!(rate > 0.0f || (emitter.instantaneous != 0 && periodic))) {
	    clock.finished = true;
	}
    } else {
	clock.duration -= dt;
	if (clock.duration <= 0.0f) {
	    clock.duration = -1.0f;
	    clock.finished = true;
	}
    }
}

uint32_t CParticle::emitCount (EmitterClock& clock, const ParticleEmitter& emitter, float dt) {
    // The count override is bound to rate and maxtoemitperperiod at load, not with particle flag 0x20
    DynamicValue* countOverride = this->emitterCountOverride ();
    const float count = factorOf (countOverride);
    const float rate = emitter.rate * count;
    const int maxPerPeriod = countOverride != nullptr
	? static_cast<int> (static_cast<float> (emitter.maxToEmitPerPeriod) * count)
	: emitter.maxToEmitPerPeriod;
    const bool room = m_particleCount < m_particles.size ();
    // emitParticles () spawns its count whatever state the emitter is in, the pool only has to have room
    uint32_t toEmit = room ? m_forcedEmission : 0;

    if (!clock.finished && room && clock.delay <= 0.0f && !this->emissionPaused () && !m_emissionStopped) {
	float emitRate = rate;
	if (emitter.audioProcessingMode != 0) {
	    emitRate *= sampleAudio (
		emitter.audioProcessingMode, emitter.audioProcessingBounds, emitter.audioProcessingExponent,
		emitter.audioProcessingFrequencyStart, emitter.audioProcessingFrequencyEnd
	    );
	}

	if ((emitter.flags & 4) != 0) {
	    this->advanceEmitterPeriod (clock, emitter, dt, emitRate);
	}

	toEmit = CParticle::accumulateEmission (clock, emitter, emitRate, dt, toEmit, maxPerPeriod);
    }

    advanceEmitterLifetime (clock, emitter, rate, dt);

    return std::min<uint32_t> (toEmit, static_cast<uint32_t> (m_particles.size ()) - m_particleCount);
}

float CParticle::sampleAudio (
    int mode, const glm::vec2& bounds, float exponent, int frequencyStart, int frequencyEnd
) const {
    // same curve as wallpaper64.exe: modes 1/2/3 read left, right or (left + right) / 2 of the 16 band buffer
    if (mode == 0) {
	return 1.0f;
    }

    const auto [first, last] = audioBandRange (frequencyStart, frequencyEnd);

    const auto& recorder = this->getScene ().getAudioContext ().getRecorder ();
    float peak = 0.0f;

    const float* left = recorder.audio16;
    const float* right = recorder.audio16 + 16;

    for (int i = first; i <= last; i++) {
	if (mode == 1) {
	    peak = std::max (peak, left[i]);
	} else if (mode == 2) {
	    peak = std::max (peak, right[i]);
	} else if (mode == 3) {
	    peak = std::max (peak, (left[i] + right[i]) * 0.5f);
	}
    }

    float t = (peak - bounds.x) / (bounds.y - bounds.x);
    // NaN from equal bounds ends up as 0 like the original
    t = t >= 1.0f ? 1.0f : (t >= 0.0f ? t : 0.0f);

    const float response = std::pow (t * t * (3.0f - 2.0f * t), exponent);

    return response >= 1.0f ? 1.0f : (response >= 0.0f ? response : 0.0f);
}

int CParticle::emitterControlPoint (const ParticleEmitter& emitter) const {
    if (emitter.controlPoint == -1 && !m_particle.controlPoints.empty ()
	&& (m_particle.controlPoints[0].flags & 1) != 0) {
	return 0;
    }

    return emitter.controlPoint;
}

const ControlPointData* CParticle::controlPointAt (int index) const {
    return index >= 0 && index < static_cast<int> (m_controlPoints.size ()) ? &m_controlPoints[index] : nullptr;
}

void CParticle::startSpawn (ParticleInstance& p, const glm::vec3& color, float lifetime) {
    p.acceleration = glm::vec3 (0.0f);
    p.rotation = glm::vec3 (0.0f);
    p.angularVelocity = glm::vec3 (0.0f);
    p.angularAcceleration = glm::vec3 (0.0f);

    p.color = color;
    p.alpha = 1.0f * m_particle.instanceOverride.alpha->value->getFloat ();
    // new slots start at size 0.5, lifetime 1; instanceoverride only scales the randoms
    p.size = 0.5f;
    p.lifetime = lifetime;
    p.age = 0.0f;
    p.alive = true;
    p.frame = -1.0f;
    p.seed = m_usesParticleSeed ? WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) : 0.0f;

    p.initial.color = p.color;
    p.initial.alpha = p.alpha;
    p.initial.size = p.size;
    p.initial.lifetime = p.lifetime;

    // WE starts the step collisionquad looks at where the emitter put the particle
    p.previousPosition = p.position;
    p.checkedPosition = p.position;
}

EmitterFunc CParticle::createBoxEmitter (const ParticleEmitter& emitter) {
    DynamicValue* speedOverride = this->speedOverride (0);
    const int controlPointIndex = this->emitterControlPoint (emitter);

    const size_t clockIndex = m_emitters.size ();
    const bool moving = emitter.speedMin != 0.0f || emitter.speedMax != 0.0f;
    const bool flat = !getScene ().getCamera ().isPerspective ();
    const glm::vec3 directions = emitter.directions.value_or (glm::vec3 (1.0f, 1.0f, flat ? 0.0f : 1.0f));
    const glm::vec3 distanceMax
	= emitter.distanceMax.value_or (flat ? glm::vec3 (256.0f, 256.0f, 0.0f) : glm::vec3 (1.0f));

    return [this, emitter, controlPointIndex, speedOverride, clockIndex, moving, directions,
	    distanceMax] (std::vector<ParticleInstance>& particles, uint32_t& count, float dt) {
	const uint32_t toEmit = this->emitCount (m_emitterClocks[clockIndex], emitter, dt);

	for (uint32_t i = 0; i < toEmit && count < particles.size (); i++) {
	    auto& p = particles[count];

	    const ControlPointData* cp = this->controlPointAt (controlPointIndex);

	    // WE box emitter: u = (2 rand - 1) * directions per axis, then
	    // pos = sign (u) * (|u| * (distancemax - distancemin) + distancemin)
	    glm::vec3 randomPos;
	    for (int axis = 0; axis < 3; axis++) {
		const float u
		    = (WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * 2.0f - 1.0f) * directions[axis];
		const float sign = u > 0.0f ? 1.0f : (u < 0.0f ? -1.0f : 0.0f);
		randomPos[axis] = sign
		    * (std::abs (u) * (distanceMax[axis] - emitter.distanceMin[axis]) + emitter.distanceMin[axis]);
	    }

	    this->placeSpawn (p, cp, controlPointIndex, emitter.origin, randomPos);

	    // WE 2.9: away from the emitter's middle like sphererandom's, a particle in the middle goes anywhere in the
	    // box
	    p.velocity = glm::vec3 (0.0f);
	    if (moving) {
		glm::vec3 direction = randomPos;
		if (glm::length (direction) < 0.0001f) {
		    for (const int axis : { 2, 1, 0 }) {
			direction[axis] = (WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * 2.0f - 1.0f)
			    * directions[axis];
		    }
		    if (cp != nullptr && (controlPointIndex != 0 || m_worldSpace)) {
			direction = cp->orientation * direction;
		    }
		}
		const float speed
		    = (WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * (emitter.speedMax - emitter.speedMin)
		       + emitter.speedMin)
		    * factorOf (speedOverride);
		const float length = glm::length (direction);
		p.velocity = length > 0.0f ? direction * (speed / length) : glm::vec3 (0.0f);
	    }
	    this->startSpawn (p, m_colorOverride.tint, 1.0f);

	    this->finishSpawn (p, count);
	}
    };
}

namespace {
/** RGBA8 readback sampled like WE's D3D sampler for its flags */
struct ReadbackTexture {
    std::vector<uint8_t> data;
    int width = 0;
    int height = 0;
    glm::vec2 realScale { 1.0f };
    bool clamp = true;
    bool point = false;

    explicit ReadbackTexture (const TextureProvider& texture) {
	// what GL holds, not what the header says: a file's picture can have another size, a video brings its own
	glBindTexture (GL_TEXTURE_2D, texture.getTextureID (0));
	glGetTexLevelParameteriv (GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
	glGetTexLevelParameteriv (GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
	if (width <= 0 || height <= 0) {
	    return;
	}
	// the header's size: at render scale 2 the pixels below are one level down
	realScale = glm::vec2 (texture.getRealWidth (), texture.getRealHeight ())
	    / glm::vec2 (texture.getResolution ()->x, texture.getResolution ()->y);
	clamp = (texture.getFlags () & TextureFlags_ClampUVs) != 0;
	point = (texture.getFlags () & TextureFlags_NoInterpolation) != 0;
	data.resize (static_cast<size_t> (width) * height * 4);
	glPixelStorei (GL_PACK_ALIGNMENT, 1);
	glGetTexImage (GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, data.data ());
    }

    [[nodiscard]] bool empty () const { return data.empty (); }

    [[nodiscard]] glm::vec4 texel (int x, int y) const {
	if (clamp) {
	    x = std::clamp (x, 0, width - 1);
	    y = std::clamp (y, 0, height - 1);
	} else {
	    x = ((x % width) + width) % width;
	    y = ((y % height) + height) % height;
	}
	const uint8_t* p = &data[(static_cast<size_t> (y) * width + x) * 4];
	return glm::vec4 (p[0], p[1], p[2], p[3]) / 255.0f;
    }

    [[nodiscard]] glm::vec4 sample (glm::vec2 uv) const {
	const glm::vec2 at = uv * realScale * glm::vec2 (width, height);
	if (point) {
	    const glm::ivec2 base = glm::floor (at);
	    return texel (base.x, base.y);
	}
	const glm::vec2 shifted = at - 0.5f;
	const glm::ivec2 base = glm::floor (shifted);
	const glm::vec2 f = shifted - glm::vec2 (base);
	return glm::mix (
	    glm::mix (texel (base.x, base.y), texel (base.x + 1, base.y), f.x),
	    glm::mix (texel (base.x, base.y + 1), texel (base.x + 1, base.y + 1), f.x), f.y
	);
    }
};
}

void CParticle::downsampleLayerBuffer (ImageEmitter& state, const CFBO& buffer) {
    // quarter size (max 3840x2160) downsample_quarter with WRITEALPHA/OPACITYMASK, read back next frame,
    // pixels at least half opaque relative to the buffer's center
    state.staged.clear ();

    const int width = static_cast<uint16_t> (buffer.getRealWidth ());
    const int height = static_cast<uint16_t> (buffer.getRealHeight ());
    state.stagedSize = glm::ivec2 (width, height);
    if (width < 1 || height < 1) {
	return;
    }
    int cappedWidth = width;
    int cappedHeight = height;
    if (width > 0xF00 || height > 0x870) {
	const float aspect = static_cast<float> (width) / static_cast<float> (height);
	if (aspect < 1.7777778f) {
	    cappedHeight = 2160;
	    cappedWidth = static_cast<int> (aspect * 2160.0f);
	} else {
	    cappedWidth = 3840;
	    cappedHeight = static_cast<int> (3840.0f / aspect);
	}
    }
    const int columns = std::max (2, cappedWidth / 4);
    const int rows = std::max (2, cappedHeight / 4);
    const float scale = static_cast<float> (width) / static_cast<float> (columns);

    const ReadbackTexture source (buffer);
    if (source.empty ()) {
	return;
    }
    std::optional<ReadbackTexture> mask;
    if (state.mask != nullptr) {
	mask.emplace (*state.mask);
	if (mask->empty ()) {
	    mask.reset ();
	}
    }

    const glm::vec2 step = 2.0f / glm::vec2 (source.width, source.height);
    const auto unorm
	= [] (float value) { return static_cast<uint8_t> (std::clamp (value * 255.0f + 0.5f, 0.0f, 255.0f)); };

    for (int x = 0; x < columns; x++) {
	for (int y = 0; y < rows; y++) {
	    const glm::vec2 uv (
		(static_cast<float> (x) + 0.5f) / static_cast<float> (columns),
		(static_cast<float> (y) + 0.5f) / static_cast<float> (rows)
	    );
	    glm::vec4 albedo = (source.sample (uv - step) + source.sample (uv + step)
				+ source.sample (uv + glm::vec2 (-step.x, step.y))
				+ source.sample (uv + glm::vec2 (step.x, -step.y)))
		* 0.25f;
	    if (mask.has_value ()) {
		albedo.a *= mask->sample (uv).r;
	    }
	    if (unorm (albedo.a) < 0x7F) {
		continue;
	    }
	    state.staged.push_back (
		{ .r = unorm (albedo.r),
		  .g = unorm (albedo.g),
		  .b = unorm (albedo.b),
		  .x = static_cast<int16_t> (static_cast<int> (
		      scale * static_cast<float> (x) - static_cast<float> ((width >> 1)) + scale * 0.5f
		  )),
		  .y = static_cast<int16_t> (static_cast<int> (
		      scale * static_cast<float> (y) - static_cast<float> ((height >> 1)) + scale * 0.5f
		  )) }
	    );
	}
    }
}

bool CParticle::readImagePixels (ImageEmitter& state, const CObject& layer) {
    // WE's first call only sets the layer's flags 0x1010, ours draw into _a from the start
    if (!state.flagged) {
	state.flagged = true;
	return false;
    }

    const auto buffer = getScene ().find ("_rt_imageLayerComposite_" + std::to_string (layer.getId ()) + "_a");
    if (buffer == nullptr) {
	return false;
    }
    const auto layerWorld = [&layer] {
	return layer.is<CImage> () ? layer.as<CImage> ()->worldMatrix () : layer.as<CText> ()->worldMatrix ();
    };

    if (state.stage == 2) {
	state.world = layerWorld ();
	if (glm::ivec2 (buffer->getRealWidth (), buffer->getRealHeight ()) != state.size) {
	    state.stage = 0;
	}
	return !state.pixels.empty ();
    }

    const uint32_t frame = getScene ().getFrameCounter ();
    if (!state.requested || state.requestFrame == frame) {
	state.requested = true;
	state.requestFrame = frame;
	return false;
    }

    if (state.stage == 0) {
	CParticle::downsampleLayerBuffer (state, *buffer);
	state.stage = 1;
	return !state.pixels.empty ();
    }

    state.pixels = std::move (state.staged);
    state.staged.clear ();
    state.size = state.stagedSize;
    state.world = layerWorld ();
    state.boneInverseBind.clear ();
    if (layer.is<CImage> ()) {
	if (const auto& rig = layer.as<CImage> ()->getRig (); !rig.bones.empty ()) {
	    assignImagePixelBones (state, rig);
	}
    }
    state.stage = 2;
    return !state.pixels.empty ();
}

namespace {
struct CapsuleBox {
    glm::vec2 a;
    glm::vec2 b;
    glm::vec2 edgeA;
    glm::vec2 edgeB;
    float lengthA;
    float lengthB;
};

CapsuleBox capsuleBox (const glm::mat4& frame, const glm::vec2 extents) {
    const auto corner = [&frame] (float x, float y) { return glm::vec2 (frame * glm::vec4 (x, y, 0.0f, 1.0f)); };
    CapsuleBox box {};

    box.a = corner (extents.x, extents.y);
    box.b = corner (-extents.x, extents.y);
    box.edgeA = box.b - box.a;
    box.edgeB = corner (-extents.x, -extents.y) - box.b;
    box.lengthA = box.edgeA.y * box.edgeA.y + box.edgeA.x * box.edgeA.x;
    box.lengthB = box.edgeB.y * box.edgeB.y + box.edgeB.x * box.edgeB.x;

    return box;
}

float distancePastCapsule (const float alongA, const float alongB, const CapsuleBox& box) {
    float past = alongA >= 0.0f ? 0.0f : -alongA;

    if (alongA > box.lengthA) {
	past = std::max (past, alongA - box.lengthA);
    }

    if (alongB < 0.0f && -alongB > past) {
	past = -alongB;
    }

    if (alongB > box.lengthB) {
	past = std::max (past, alongB - box.lengthB);
    }

    return past;
}

struct PixelBoneState {
    std::vector<float> distance;
    std::vector<bool> inside;
    std::vector<bool> overlapped;

    explicit PixelBoneState (size_t count) :
	distance (count, 0.0f), inside (count, false), overlapped (count, false) { }
};

template <class Pixels>
void assignPixelsToCapsule (Pixels& pixels, PixelBoneState& state, const CapsuleBox& box, const size_t bone) {
    for (size_t n = 0; n < pixels.size (); n++) {
	const float x = pixels[n].x;
	const float y = -static_cast<float> (pixels[n].y);
	const float alongA = (y - box.a.y) * box.edgeA.y + (x - box.a.x) * box.edgeA.x;
	const float alongB = (y - box.b.y) * box.edgeB.y + (x - box.b.x) * box.edgeB.x;

	if (alongA < 0.0f || box.lengthA < alongA || alongB < 0.0f || box.lengthB < alongB) {
	    if (state.inside[n]) {
		continue;
	    }

	    const float past = distancePastCapsule (alongA, alongB, box);

	    if (state.distance[n] == 0.0f || state.distance[n] > past) {
		state.distance[n] = past;
		pixels[n].bone = static_cast<uint8_t> (bone);
	    }
	} else {
	    if (pixels[n].bone != 0xFF && state.inside[n]) {
		state.overlapped[n] = true;
	    }

	    pixels[n].bone = static_cast<uint8_t> (bone);
	    state.inside[n] = true;
	}
    }
}
}

void CParticle::assignImagePixelBones (ImageEmitter& state, const PuppetRig& rig) {
    // a pixel follows the bone whose capsule rectangle holds it, else the nearest one past the edges;
    // pixels in several take the bone of the nearest pixel in only one
    const std::vector<glm::mat4> bind = rig.layerImageBindModel ();
    state.boneInverseBind.resize (bind.size ());
    for (size_t bone = 0; bone < bind.size (); bone++) {
	state.boneInverseBind[bone] = glm::inverse (bind[bone]);
    }

    auto& pixels = state.pixels;
    PixelBoneState assignment (pixels.size ());

    for (size_t bone = 0; bone < rig.bones.size () && bone < 0xFF; bone++) {
	if (!rig.bones[bone].hasCapsule) {
	    continue;
	}

	const glm::mat4 frame = bind[bone] * rig.bones[bone].capsule;

	assignPixelsToCapsule (
	    pixels, assignment, capsuleBox (frame, glm::vec2 (rig.bones[bone].capsuleExtents)), bone
	);
    }

    resolveOverlappedPixels (pixels, assignment.overlapped);
}

void CParticle::tickImageRefresh (ImageEmitter& state, const ParticleEmitter& emitter, float dt) {
    // old pixels stay until the new ones are in
    if ((emitter.flags & 0x20000) != 0) {
	state.refreshTimer += dt;
	if (state.refreshTimer > 1.0f) {
	    state.refreshTimer = std::fmod (state.refreshTimer, 1.0f);
	    if (state.stage != 1) {
		state.stage = 0;
	    }
	}
    }
}

void CParticle::emitImagePixels (
    ImageEmitter& state, const ParticleEmitter& emitter, uint32_t toEmit, const CImage* image,
    std::vector<ParticleInstance>& particles, uint32_t& count
) {
    const PuppetRig* rig = image == nullptr || image->getRig ().bones.empty () ? nullptr : &image->getRig ();

    const glm::mat4 toParticles = this->worldToParticles ();
    const glm::mat4& world = state.world;
    const glm::mat4 current = toParticles * world;
    const glm::mat4 previous = toParticles * state.previousWorld;
    const bool flat = !getScene ().getCamera ().isPerspective ();
    const glm::vec3 offsetMin = emitter.offsetMin.value_or (flat ? glm::vec3 (-5.0f, -5.0f, 0.0f) : glm::vec3 (0.0f));
    const glm::vec3 offsetRange
	= emitter.offsetMax.value_or (flat ? glm::vec3 (5.0f, 5.0f, 0.0f) : glm::vec3 (0.0f)) - offsetMin;

    // per bone: toParticles * world * model * bind^-1, plus last frame's
    struct BoneFrames {
	bool current = false;
	bool previous = false;
	glm::mat4 currentMatrix { 1.0f };
	glm::mat4 previousMatrix { 1.0f };
    };
    std::vector<BoneFrames> boneFrames (rig != nullptr ? state.boneInverseBind.size () : 0);
    const auto pixelFrames = [&] (const ImagePixel& pixel, bool wantPrevious) -> std::pair<glm::mat4, glm::mat4> {
	// no bone: plain layer matrices
	if (pixel.bone >= boneFrames.size ()) {
	    return { current, previous };
	}

	auto& frames = boneFrames[pixel.bone];
	const glm::mat4& inverseBind = state.boneInverseBind[pixel.bone];
	if (!frames.current) {
	    frames.current = true;
	    const glm::mat4 model = pixel.bone < rig->boneModel.size () ? rig->boneModel[pixel.bone] : glm::mat4 (1.0f);
	    frames.currentMatrix = current * model * inverseBind;
	}
	if (wantPrevious && !frames.previous) {
	    frames.previous = true;
	    const glm::mat4 scene = pixel.bone < rig->physicsPreviousScene.size ()
		? rig->physicsPreviousScene[pixel.bone]
		: glm::mat4 (1.0f);
	    frames.previousMatrix = toParticles * scene * inverseBind;
	}
	return { frames.currentMatrix, frames.previousMatrix };
    };

    std::uniform_int_distribution<size_t> pick (0, state.pixels.size () - 1);
    for (uint32_t i = 0; i < toEmit && count < particles.size (); i++) {
	auto& p = particles[count];
	const ImagePixel& pixel = state.pixels[pick (m_rng)];

	glm::vec3 offset (0.0f);
	if ((emitter.flags & 0x80000) != 0) {
	    for (int axis = 0; axis < 3; axis++) {
		offset[axis]
		    = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * offsetRange[axis] + offsetMin[axis];
	    }
	}
	const glm::vec4 local (
	    static_cast<float> (pixel.x) + offset.x, static_cast<float> (-pixel.y) + offset.y, offset.z, 1.0f
	);
	const bool moving = (emitter.flags & 0x40000) != 0 && m_realClock.delta > 0.0f;
	const auto [pixelCurrent, pixelPrevious] = pixelFrames (pixel, moving);
	p.position = glm::vec3 (pixelCurrent * local);

	// flags 0x40000: the pixel's movement over the last frame, times a random speed
	p.velocity = glm::vec3 (0.0f);
	if (moving) {
	    const float speed
		= WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * (emitter.speedMax - emitter.speedMin)
		+ emitter.speedMin;
	    p.velocity = (p.position - glm::vec3 (pixelPrevious * local)) / m_realClock.delta * speed;
	}
	// flags 0x10000: the spawn colour takes the pixel's
	glm::vec3 color = m_colorOverride.tint;
	if ((emitter.flags & 0x10000) != 0) {
	    color *= glm::vec3 (pixel.r, pixel.g, pixel.b) / 255.0f;
	}
	this->startSpawn (p, color, 1.0f);
	m_emitOrientation = glm::mat3 (1.0f);

	this->finishSpawn (p, count);
    }
}

EmitterFunc CParticle::createImageEmitter (const ParticleEmitter& emitter) {
    const size_t clockIndex = m_emitters.size ();
    m_imageEmitters.push_back ({ .index = static_cast<int> (m_imageEmitters.size ()) });
    const size_t stateIndex = m_imageEmitters.size () - 1;

    // looked up without loading at setup, only an already loaded texture masks
    const auto& connections = this->root ().m_particle.componentDependencies;
    const auto record = std::ranges::find_if (connections, [stateIndex] (const auto& cur) {
	return cur.type == "emitterimage" && cur.index == static_cast<int> (stateIndex);
    });
    if (record != connections.end () && !record->mask.empty ()) {
	m_imageEmitters.back ().mask = getContext ().findLoadedTexture (record->mask, getScene ().getScene ().project);
    }

    // WE emitter type 3 (layerimage) with the defaults
    return
	[this, emitter, clockIndex, stateIndex] (std::vector<ParticleInstance>& particles, uint32_t& count, float dt) {
	    ImageEmitter& state = m_imageEmitters[stateIndex];
	    const uint32_t toEmit = this->emitCount (m_emitterClocks[clockIndex], emitter, dt);

	    const CObject* target = this->componentDependency ("emitterimage", state.index);
	    if (target == nullptr || (!target->is<CImage> () && !target->is<CText> ())) {
		return;
	    }
	    const auto* image = target->is<CImage> () ? target->as<CImage> () : nullptr;

	    tickImageRefresh (state, emitter, dt);
	    if (!this->readImagePixels (state, *target)) {
		return;
	    }
	    emitImagePixels (state, emitter, toEmit, image, particles, count);

	    // the frame's image matrix, what the next frame's velocities start from
	    state.previousWorld = state.world;
	};
}

EmitterFunc CParticle::createSphereEmitter (const ParticleEmitter& emitter) {
    DynamicValue* speedOverride = this->speedOverride (0);
    // lifetime 1 unless lifetimerandom sets it
    const float lifetime = 1.0f;

    const int controlPointIndex = this->emitterControlPoint (emitter);

    const size_t clockIndex = m_emitters.size ();
    const bool flat = !getScene ().getCamera ().isPerspective ();
    const glm::vec3 directions = emitter.directions.value_or (glm::vec3 (1.0f, 1.0f, 0.0f));
    const float distanceMax = emitter.distanceMax.value_or (glm::vec3 (flat ? 256.0f : 1.0f)).x;

    return [this, emitter, controlPointIndex, speedOverride, lifetime, clockIndex, directions,
	    distanceMax] (std::vector<ParticleInstance>& particles, uint32_t& count, float dt) {
	const uint32_t toEmit = this->emitCount (m_emitterClocks[clockIndex], emitter, dt);

	for (uint32_t i = 0; i < toEmit && count < particles.size (); i++) {
	    auto& p = particles[count];

	    const ControlPointData* cp = this->controlPointAt (controlPointIndex);

	    // WE sphererandom: a point in the unit ball (cone around x) scaled by
	    // directions, whose length also picks the distance between distancemin and distancemax
	    const float phi = glm::two_pi<float> () * WallpaperEngine::Maths::randomFloat (m_rng, 0.00001f, 1.0f);
	    const float coneMin = -std::cos (emitter.cone * glm::pi<float> ());
	    const float c = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * (1.0f - coneMin) + coneMin;
	    const float r = std::cbrt (WallpaperEngine::Maths::randomFloat (m_rng, 0.00001f, 1.0f));
	    const float s = std::sqrt (std::max (0.0f, 1.0f - c * c));
	    const glm::vec3 point = glm::vec3 (r * c, r * s * std::sin (phi), r * s * std::cos (phi)) * directions;
	    const float pointLength = glm::length (point);
	    const float distance = emitter.distanceMin.x + (distanceMax - emitter.distanceMin.x) * pointLength;
	    glm::vec3 randomPos = pointLength > 0.0f ? point / pointLength : glm::vec3 (0.0f);

	    // a nonzero sign component forces that axis to its sign, zero leaves it alone
	    for (int axis = 0; axis < 3; axis++) {
		if (emitter.sign[axis] > 0.0f) {
		    randomPos[axis] = std::abs (randomPos[axis]);
		} else if (emitter.sign[axis] < 0.0f) {
		    randomPos[axis] = -std::abs (randomPos[axis]);
		}
	    }
	    randomPos *= distance;
	    this->placeSpawn (p, cp, controlPointIndex, emitter.origin, randomPos);

	    // the velocity points along the (control point transformed) offset, a zero offset gets a random direction
	    // inside directions instead
	    glm::vec3 direction = randomPos;
	    if (glm::dot (direction, direction) < 0.0001f) {
		direction = directions
		    * glm::vec3 (
				WallpaperEngine::Maths::randomFloat (m_rng, 0.00001f, 1.0f) * 2.0f - 1.0f,
				WallpaperEngine::Maths::randomFloat (m_rng, 0.00001f, 1.0f) * 2.0f - 1.0f,
				WallpaperEngine::Maths::randomFloat (m_rng, 0.00001f, 1.0f) * 2.0f - 1.0f
		    );
		if (cp != nullptr && (controlPointIndex != 0 || m_worldSpace)) {
		    direction = cp->orientation * direction;
		}
	    }
	    const float directionLength = glm::length (direction);
	    const float speedScale = factorOf (speedOverride);
	    const float speed = (emitter.speedMin
				 + (emitter.speedMax - emitter.speedMin)
				     * WallpaperEngine::Maths::randomFloat (m_rng, 0.00001f, 1.0f))
		* speedScale;
	    p.velocity = directionLength > 0.0f ? direction * (speed / directionLength) : glm::vec3 (0.0f);

	    this->startSpawn (p, m_colorOverride.tint, lifetime);

	    this->finishSpawn (p, count);
	}
    };
}

void CParticle::placeSpawn (
    ParticleInstance& p, const ControlPointData* cp, int controlPointIndex, const glm::vec3& origin, glm::vec3& offset
) {
    // WE box/sphere emitters: the shape turns with the control point's matrix unless it is control
    // point 0 of a local system, the emitter origin is added untransformed, and the velocity initializers get
    // the control point's rotation and scale either way
    if (cp != nullptr && (controlPointIndex != 0 || m_worldSpace)) {
	offset = cp->orientation * offset;
    }

    p.position = origin + offset + (cp != nullptr ? cp->position : glm::vec3 (0.0f));
    m_emitOrientation = cp != nullptr ? cp->orientation : glm::mat3 (1.0f);
}
