#include "CParticle.h"
#include "CParticleDetail.h"

#include "WallpaperEngine/Maths.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <glm/glm.hpp>

using namespace WallpaperEngine::Render::Objects;
using namespace WallpaperEngine::Render::Objects::ParticleDetail;
using namespace WallpaperEngine::Data::Model;

namespace {
// per particle movementpath flags, as WE keeps them
constexpr uint32_t PATH_ATTACHED = 1;
constexpr uint32_t PATH_FREE = 2;
constexpr uint32_t PATH_VELOCITY_HELD = 4;
constexpr uint32_t PATH_STOPPED = 8;
constexpr uint32_t PATH_VELOCITY_PENDING = 0x10;
constexpr uint32_t PATH_FINISHED = 0x20;

constexpr float FLOAT_MAX = std::numeric_limits<float>::max ();

bool finite (const glm::vec3& v) {
    return std::abs (v.x) <= FLOAT_MAX && std::abs (v.y) <= FLOAT_MAX && std::abs (v.z) <= FLOAT_MAX;
}

float wrapInto (float value, float period) {
    // WE takes the remainder in doubles with a truncating divide
    const double quotient = std::trunc (static_cast<double> (value) / period);
    return static_cast<float> (static_cast<double> (value) - quotient * period);
}
}

std::optional<ParticlePath::Frame> CParticle::pathFrame () const {
    const CObject* object = this->componentDependency ("path", 0);

    if (object == nullptr) {
	return std::nullopt;
    }

    const PathCurve* curve = getScene ().pathCurve (object->getId ());

    if (curve == nullptr) {
	return std::nullopt;
    }

    const glm::mat4 world = getScene ().objectWorldMatrix (object->getObject ());
    return ParticlePath::frameOf (*curve, m_worldSpace ? world : glm::inverse (m_frame) * world);
}

std::optional<ParticlePath::Frame> ParticlePath::frameOf (const PathCurve& curve, const glm::mat4& toParticles) {
    if (curve.getSamples ().empty ()) {
	return std::nullopt;
    }

    Frame frame;
    frame.curve = &curve;
    frame.length = curve.getSamples ().back ().length;
    frame.closed = curve.getData ().closed;
    frame.toParticles = toParticles;
    if (!std::isfinite (frame.length) || frame.length <= 0.000001f) {
	return std::nullopt;
    }
    for (int column = 0; column < 4; column++) {
	for (int row = 0; row < 4; row++) {
	    if (!std::isfinite (toParticles[column][row])) {
		return std::nullopt;
	    }
	}
    }

    return frame;
}

std::optional<ParticlePath::Sample> ParticlePath::sample (const Frame& frame, float progress) {
    const auto& samples = frame.curve->getSamples ();
    const size_t count = samples.size ();

    if (!(std::abs (progress) <= FLOAT_MAX)) {
	progress = 0.0f;
    }
    const float distance = std::min (1.0f, std::max (0.0f, progress)) * frame.length;
    const auto found
	= std::lower_bound (samples.begin (), samples.end (), distance, [] (const auto& sample, float value) {
	      return sample.length < value;
	  });
    const size_t index = static_cast<size_t> (found - samples.begin ());
    const size_t upper = index == count ? count - 1 : index;
    const size_t lower = index == 0 || index >= count ? upper : index - 1;

    const float span = samples[upper].length - samples[lower].length;
    const float t = span > 1.1920929e-7f ? (distance - samples[lower].length) / span : 0.0f;
    const glm::vec3 position = samples[lower].position * (1.0f - t) + samples[upper].position * t;
    glm::vec3 tangent = samples[lower].tangent * (1.0f - t) + samples[upper].tangent * t;
    const float tangentLength = glm::dot (tangent, tangent);
    tangent = upper != lower && tangentLength > 1.1920929e-7f ? tangent / std::sqrt (tangentLength)
							      : samples[upper].tangent;

    const glm::vec3 placed = frame.toParticles * glm::vec4 (position, 1.0f);
    const glm::vec3 turned = glm::mat3 (frame.toParticles) * tangent;
    const float turnedLength = glm::dot (turned, turned);
    if (!finite (placed) || !(turnedLength <= FLOAT_MAX) || !(turnedLength > 1.0e-12f)) {
	return std::nullopt;
    }

    return Sample { placed, turned / std::sqrt (turnedLength), turned };
}

std::optional<float> ParticlePath::nearest (const Frame& frame, const glm::vec3& position, float from, float to) {
    if (!finite (position)) {
	return std::nullopt;
    }

    const auto& samples = frame.curve->getSamples ();

    if (frame.points.empty ()) {
	frame.points.reserve (samples.size ());

	for (const auto& point : samples) {
	    frame.points.emplace_back (frame.toParticles * glm::vec4 (point.position, 1.0f));
	}
    }

    const float low = std::min (from, to) * frame.length;
    const float high = std::max (from, to) * frame.length;
    float best = FLOAT_MAX;
    std::optional<float> progress;

    for (size_t i = 1; i < samples.size (); i++) {
	const float start = samples[i - 1].length;
	const float end = samples[i].length;
	if (low > end || start > high || start >= end) {
	    continue;
	}

	const glm::vec3 a = frame.points[i - 1];
	const glm::vec3 leg = frame.points[i] - a;
	const float legSquared = glm::dot (leg, leg);
	const float projected = legSquared > 1.0e-12f ? glm::dot (position - a, leg) / legSquared : 0.0f;
	const float span = end - start;
	const float first = std::max ((low - start) / span, 0.0f);
	const float last = std::min ((high - start) / span, 1.0f);
	const float t = std::min (last, std::max (first, projected));
	const glm::vec3 away = position - (a + leg * t);
	const float distance = glm::dot (away, away);

	if (distance < best) {
	    best = distance;
	    progress = (span * t + start) / frame.length;
	}
    }

    return progress;
}

void CParticle::finishSpawn (ParticleInstance& p, uint32_t& count, const float progress) {
    for (auto& init : m_initializers) {
	init (p);
    }

    this->startPathState (p, progress);
    count++;
}

void CParticle::startPathState (ParticleInstance& p, float progress) {
    if (m_movementPath == nullptr) {
	return;
    }

    const float speed = factorOf (this->speedOverride (m_movementPath->overrideFlags));
    const float speedMin = m_movementPath->speedMin * speed;
    const float speedRange = (m_movementPath->speedMax - m_movementPath->speedMin) * speed;

    p.path.flags = 0;
    p.path.progress = std::isfinite (progress) ? progress : -1.0f;
    p.path.speed = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * speedRange + speedMin;
    p.path.point = p.position;
    p.path.velocity = glm::vec3 (0.0f);
}

OperatorFunc CParticle::createMovementPathOperator (const MovementPathOperator& op) {
    DynamicValue* dragValue = op.drag->value.get ();
    DynamicValue* gravityValue = op.gravity->value.get ();
    DynamicValue* speedOverride = this->speedOverride (op.overrideFlags);
    const bool turnGravity = (op.flags & 1) != 0;
    const float low = std::min (op.start, op.end);
    const float high = std::max (op.start, op.end);
    const float range = high - low;
    m_movementPath = &op;

    // WE 2.9 operator 2. A particle not on the path yet is put on it: at the progress layerpath gave it, else at
    // the point of the stretch nearest to where it was emitted. Then each frame its progress moves by its speed,
    // what happens at the stretch's end follows endbehavior, and the particle takes the path point (mode 0) or
    // the path point's move (mode 1)
    return [this, &op, dragValue, gravityValue, speedOverride, turnGravity, low, high, range] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float,
	       float dt
	   ) {
	if (!(dt > 0.0f)) {
	    return;
	}

	const std::optional<ParticlePath::Frame> frame = pathFrame ();
	glm::vec3 gravity = gravityValue->getVec3 () * factorOf (speedOverride);
	if (turnGravity && !m_worldSpace) {
	    gravity = glm::transpose (glm::mat3 (m_frame)) * gravity;
	}
	const glm::vec3 gravityStep = gravity * dt;
	const float keep = 1.0f - std::min (dragValue->getFloat () * frameScaledDelta (dt), 0.99999988f);
	const bool wholeLoop = frame.has_value () && frame->closed && low == 0.0f && high == 1.0f;
	int behavior = op.endBehavior;
	if (behavior == 0) {
	    behavior = frame.has_value () && frame->closed ? 2 : 1;
	}

	for (uint32_t i = 0; i < count; i++) {
	    auto& p = particles[i];
	    if (!p.alive || !(p.lifetime > 0.0f) || (p.path.flags & PATH_FINISHED) != 0) {
		continue;
	    }

	    const bool free = (p.path.flags & PATH_FREE) != 0;
	    if (op.mode == 1 || free) {
		const glm::vec3 velocity = p.velocity + gravityStep;
		p.position += velocity * dt;
		p.velocity = velocity * keep;
	    }
	    if (free) {
		continue;
	    }
	    if (op.mode != 1) {
		p.velocity = glm::vec3 (0.0f);
	    }
	    if (!frame.has_value ()) {
		continue;
	    }

	    if ((p.path.flags & PATH_ATTACHED) == 0 && !attachToPath (p, op, *frame, low, high)) {
		continue;
	    }

	    float speed = p.path.speed;
	    if (op.travelMode == 0) {
		speed /= frame->length;
	    } else if (op.travelMode == 1) {
		speed *= 0.01f;
	    }
	    if ((p.path.flags & PATH_STOPPED) != 0) {
		speed = 0.0f;
	    }

	    const float previous = p.path.progress;
	    const float step = speed * dt;
	    float progress = previous + step;
	    if (!(std::abs (progress) <= FLOAT_MAX)) {
		continue;
	    }

	    bool wrapped = false;
	    bool leaves = false;
	    if (range <= 1.1920929e-7f) {
		progress = low;
		p.path.flags |= PATH_STOPPED;
	    } else if ((high <= progress && step > 0.0f) || (progress <= low && step < 0.0f)) {
		switch (behavior) {
		    case 2:
			{
			    float into = wrapInto (progress - low, range);
			    if (into < 0.0f) {
				into += range;
			    }
			    progress = into == 0.0f && step < 0.0f ? high : into + low;
			    wrapped = !wholeLoop;
			    break;
			}
		    case 3:
			{
			    float into = wrapInto (progress - low, range * 2.0f);
			    if (into < 0.0f) {
				into += range * 2.0f;
			    }
			    const bool over = range < into;
			    if ((into == range && step > 0.0f) || (into == 0.0f && step < 0.0f) || over) {
				p.path.speed = -p.path.speed;
			    }
			    progress = (over ? range * 2.0f - into : into) + low;
			    break;
			}
		    case 4:
			p.age = p.lifetime;
			p.path.flags |= PATH_FINISHED;
			progress = std::min (std::max (progress, low), high);
			break;
		    case 5:
			leaves = true;
			progress = std::min (std::max (progress, low), high);
			break;
		    default:
			p.path.flags |= PATH_STOPPED;
			progress = std::min (std::max (progress, low), high);
			break;
		}
	    }

	    const std::optional<ParticlePath::Sample> sample = ParticlePath::sample (*frame, progress);
	    if (!sample.has_value ()) {
		continue;
	    }

	    // the first of two half steps takes half of the path's own motion; otherwise only a jump (a wrap, a
	    // particle leaving the path) looks at it, for the velocity it leaves with
	    glm::vec3 pathMotion (0.0f);
	    if (wrapped || leaves || m_firstHalfStep) {
		const std::optional<ParticlePath::Sample> before = ParticlePath::sample (*frame, previous);
		if (!before.has_value ()) {
		    continue;
		}
		pathMotion = before->position - p.path.point;
	    }

	    const float motionShare = m_firstHalfStep ? 0.5f : 1.0f;
	    const glm::vec3 target = sample->position - pathMotion * (1.0f - motionShare);
	    glm::vec3 pathVelocity = (target - p.path.point) / dt;
	    if (wrapped || leaves) {
		pathVelocity = sample->turnedTangent * (frame->length * speed) + pathMotion * (motionShare / dt);
	    }

	    const glm::vec3 position = op.mode == 1 ? p.position - p.path.point + target : target;
	    if (!finite (position) || !finite (pathVelocity)) {
		continue;
	    }

	    p.position = position;
	    p.path.progress = progress;
	    p.path.point = target;

	    if (op.mode != 1 || leaves) {
		p.velocity = op.mode == 1 ? p.velocity + pathVelocity : pathVelocity;
	    }
	    if (op.mode == 1 && !leaves && pathVelocity != glm::vec3 (0.0f)) {
		p.path.velocity = pathVelocity;
		p.path.flags |= PATH_VELOCITY_PENDING;
	    }
	    if (leaves) {
		p.path.flags |= PATH_FREE;
	    }
	    if (wrapped) {
		p.previousPosition = p.position;
	    }
	}
    };
}

bool CParticle::attachToPath (
    ParticleInstance& p, const MovementPathOperator& op, const ParticlePath::Frame& frame, float low, float high
) {
    float progress = p.path.progress;

    if (progress < 0.0f) {
	const std::optional<float> nearest = ParticlePath::nearest (frame, p.path.point, low, high);
	if (!nearest.has_value () || !ParticlePath::sample (frame, *nearest).has_value ()) {
	    return false;
	}
	if (*nearest >= 0.0f) {
	    progress = *nearest;
	}
    }

    progress = std::min (std::max (progress, low), high);
    p.path.progress = progress;

    const std::optional<ParticlePath::Sample> sample = ParticlePath::sample (frame, progress);
    if (!sample.has_value ()) {
	return false;
    }

    float speed = p.path.speed;
    if (op.travelMode == 2) {
	const float distance = frame.closed || op.endBehavior == 2 || op.endBehavior == 3
	    ? (op.end - op.start) * op.laps
	    : op.end - progress;
	speed = distance / std::max (p.lifetime - p.age, 0.001f);
    } else if (op.start > op.end) {
	speed = -speed;
    }
    p.path.speed = std::abs (speed) <= FLOAT_MAX ? speed : 0.0f;
    p.path.point = sample->position;
    p.path.flags |= PATH_ATTACHED;

    if (op.mode == 0) {
	p.position = sample->position;
	p.previousPosition = p.position;
    }

    return true;
}

OperatorFunc CParticle::createMovementPathHold () {
    // WE's operator 44, first in the program of a mode 1 system: a particle's own velocity comes back for the
    // other operators
    return [] (std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float,
	       float) {
	for (uint32_t i = 0; i < count; i++) {
	    auto& p = particles[i];
	    if ((p.path.flags & PATH_VELOCITY_HELD) == 0) {
		continue;
	    }
	    if (p.alive && p.lifetime > 0.0f && (p.path.flags & PATH_FINISHED) == 0) {
		p.velocity = p.path.velocity;
	    }
	    p.path.flags &= ~PATH_VELOCITY_HELD;
	}
    };
}

OperatorFunc CParticle::createMovementPathRelease () {
    // operator 45, last: the path's motion is added to the velocity the frame ends with, the particle's own is kept
    return [] (std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float,
	       float) {
	for (uint32_t i = 0; i < count; i++) {
	    auto& p = particles[i];
	    if ((p.path.flags & PATH_VELOCITY_PENDING) == 0) {
		continue;
	    }
	    p.path.flags &= ~PATH_VELOCITY_PENDING;
	    if (p.alive && p.lifetime > 0.0f) {
		const glm::vec3 own = p.velocity;
		p.velocity = own + p.path.velocity;
		p.path.velocity = own;
		p.path.flags |= PATH_VELOCITY_HELD;
	    }
	}
    };
}

OperatorFunc CParticle::createForcePathOperator (const ForcePathOperator& op) {
    DynamicValue* strengthValue = op.strength->value.get ();
    DynamicValue* attractionValue = op.attraction->value.get ();
    DynamicValue* speedOverride = this->speedOverride (op.overrideFlags);

    // WE 2.9 operator 29: each particle looks for the nearest point of the stretch and gets pushed along the path
    // (backwards when start is past end), pulled towards that point and damped, faded out to radius
    return [this, &op, strengthValue, attractionValue, speedOverride] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float,
	       float dt
	   ) {
	const std::optional<ParticlePath::Frame> frame = pathFrame ();
	if (!frame.has_value ()) {
	    return;
	}

	const float speed = factorOf (speedOverride);
	const float push = (op.start <= op.end ? 1.0f : -1.0f) * strengthValue->getFloat () * speed;
	const float attraction = attractionValue->getFloat () * speed;
	const float scaled = frameScaledDelta (dt);

	for (uint32_t i = 0; i < count; i++) {
	    auto& p = particles[i];
	    if (!p.alive || !(p.lifetime > 0.0f)) {
		continue;
	    }

	    const std::optional<float> nearest = ParticlePath::nearest (*frame, p.position, op.start, op.end);
	    const std::optional<ParticlePath::Sample> sample
		= nearest.has_value () ? ParticlePath::sample (*frame, *nearest) : std::nullopt;
	    if (!sample.has_value ()) {
		continue;
	    }

	    const glm::vec3 toPath = sample->position - p.position;
	    float falloff = 1.0f;
	    if (op.radius > 0.0f) {
		const float distance = glm::length (toPath);
		if (!(distance < op.radius)) {
		    continue;
		}
		falloff = 1.0f - distance / op.radius;
	    }

	    const glm::vec3 velocity
		= (sample->tangent * push + toPath * attraction - p.velocity * op.damping) * (falloff * scaled)
		+ p.velocity;
	    if (finite (velocity)) {
		p.velocity = velocity;
	    }
	}
    };
}

EmitterFunc CParticle::createLayerPathEmitter (const ParticleEmitter& emitter) {
    const size_t clockIndex = m_emitters.size ();
    DynamicValue* countOverride = (emitter.flags & 0x20000) != 0 ? this->emitterCountOverride () : nullptr;

    // WE 2.9 emitter 4: particles start on the system's path between start and end, at random (random ^ exponent)
    // or sequentially over sequencecount spots, moving at speedmin..speedmax along direction in the path's frame
    // (x the tangent, y its side, z out of the path's plane), the one the velocity initializers get as well. The
    // spot's progress goes to movementpath
    return [this, emitter, clockIndex,
	    countOverride] (std::vector<ParticleInstance>& particles, uint32_t& count, float dt) {
	EmitterClock& clock = m_emitterClocks[clockIndex];
	const uint32_t toEmit = this->emitCount (clock, emitter, dt);
	if (toEmit == 0) {
	    return;
	}

	const std::optional<ParticlePath::Frame> frame = pathFrame ();
	if (!frame.has_value ()) {
	    return;
	}

	const float wanted = emitter.sequenceCount * factorOf (countOverride);
	const float spots = std::isfinite (wanted) ? std::max (std::round (wanted), 1.0f) : 1.0f;
	const bool wholeLoop
	    = !emitter.sequenceMirror && frame->closed && std::abs (emitter.pathEnd - emitter.pathStart) >= 0.999999f;
	const float speedScale = factorOf (this->speedOverride (0));
	const glm::mat3 turn (frame->toParticles);

	for (uint32_t i = 0; i < toEmit && count < particles.size (); i++) {
	    double& position = clock.sequence;
	    float& direction = clock.sequenceDirection;
	    position = std::min (static_cast<double> (spots) - 1.0, std::max (0.0, position));

	    float along;
	    if (emitter.sequential) {
		const double last = wholeLoop ? spots : spots - 1.0;
		along = static_cast<float> (last > 1.0 ? position / last : position);
	    } else {
		along = std::pow (WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f), emitter.pathExponent);
	    }
	    along = std::clamp (along, 0.0f, 1.0f);
	    const float progress = emitter.pathStart * (1.0f - along) + emitter.pathEnd * along;

	    glm::vec3 spot;
	    glm::vec3 tangent;
	    if (!frame->curve->evaluate (progress, spot, tangent)) {
		break;
	    }
	    spot = frame->toParticles * glm::vec4 (spot, 1.0f);
	    tangent = turn * tangent;
	    const float tangentLength = glm::dot (tangent, tangent);
	    if (!finite (spot) || !std::isfinite (tangentLength) || tangentLength <= 1.0e-12f) {
		break;
	    }
	    tangent /= std::sqrt (tangentLength);

	    glm::vec3 side = glm::cross (turn * glm::vec3 (0.0f, 0.0f, 1.0f), tangent);
	    if (glm::dot (side, side) <= 1.0e-12f) {
		side = glm::cross (turn * glm::vec3 (0.0f, 1.0f, 0.0f), tangent);
	    }
	    if (glm::dot (side, side) <= 1.0e-12f) {
		break;
	    }
	    side = glm::normalize (side);
	    const glm::vec3 out = glm::cross (tangent, side);

	    const float speed
		= (WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * (emitter.speedMax - emitter.speedMin)
		   + emitter.speedMin)
		* speedScale;
	    const glm::vec3 velocity
		= (tangent * emitter.pathDirection.x + side * emitter.pathDirection.y + out * emitter.pathDirection.z)
		* speed;
	    if (!finite (velocity)) {
		break;
	    }

	    auto& p = particles[count];
	    p.position = spot;
	    this->startSpawn (p, m_colorOverride.tint, 1.0f);
	    p.velocity = velocity;
	    m_emitOrientation = glm::mat3 (tangent, side, out);
	    this->finishSpawn (p, count, progress);

	    if (emitter.sequential && spots > 1.0f) {
		position += direction;
		if (emitter.sequenceMirror) {
		    if (position >= spots - 1.0) {
			direction = -1.0f;
		    } else if (position <= 0.0) {
			direction = 1.0f;
		    }
		} else if (position >= spots) {
		    position = 0.0;
		}
	    }
	}
    };
}
