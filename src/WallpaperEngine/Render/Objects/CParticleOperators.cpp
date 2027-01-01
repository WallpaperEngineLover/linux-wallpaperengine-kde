#include "CImage.h"
#include "CMesh.h"
#include "CParticle.h"
#include "CParticleDetail.h"
#include "CText.h"

#include "WallpaperEngine/Application/DayFraction.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Maths.h"
#include "WallpaperEngine/Render/Utils/NoiseUtils.h"

#include <GL/glew.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <glm/gtc/constants.hpp>
#include <limits>
#include <utility>

extern double g_Time;
extern double g_RealTime;

using namespace WallpaperEngine::Render::Objects;
using namespace WallpaperEngine::Render::Utils;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Render::Objects::ParticleDetail;

void CParticle::setupInitializers () {
    for (const auto& initializer : m_particle.initializers) {
	if (!initializer) {
	    continue;
	}

	InitializerFunc func;

	if (initializer->is<ColorRandomInitializer> ()) {
	    func = createColorRandomInitializer (*initializer->as<ColorRandomInitializer> ());
	} else if (initializer->is<SizeRandomInitializer> ()) {
	    func = createSizeRandomInitializer (*initializer->as<SizeRandomInitializer> ());
	} else if (initializer->is<AlphaRandomInitializer> ()) {
	    func = createAlphaRandomInitializer (*initializer->as<AlphaRandomInitializer> ());
	} else if (initializer->is<LifetimeRandomInitializer> ()) {
	    func = createLifetimeRandomInitializer (*initializer->as<LifetimeRandomInitializer> ());
	} else if (initializer->is<VelocityRandomInitializer> ()) {
	    func = createVelocityRandomInitializer (*initializer->as<VelocityRandomInitializer> ());
	} else if (initializer->is<RotationRandomInitializer> ()) {
	    func = createRotationRandomInitializer (*initializer->as<RotationRandomInitializer> ());
	} else if (initializer->is<AngularVelocityRandomInitializer> ()) {
	    func = createAngularVelocityRandomInitializer (*initializer->as<AngularVelocityRandomInitializer> ());
	} else if (initializer->is<TurbulentVelocityRandomInitializer> ()) {
	    func = createTurbulentVelocityRandomInitializer (*initializer->as<TurbulentVelocityRandomInitializer> ());
	} else if (initializer->is<MapSequenceAroundControlPointInitializer> ()) {
	    func = createMapSequenceAroundControlPointInitializer (
		*initializer->as<MapSequenceAroundControlPointInitializer> ()
	    );
	} else if (initializer->is<InheritInitialValueFromEventInitializer> ()) {
	    func = createInheritInitialValueFromEventInitializer (
		*initializer->as<InheritInitialValueFromEventInitializer> ()
	    );
	} else if (initializer->is<InheritControlPointVelocityInitializer> ()) {
	    func = createInheritControlPointVelocityInitializer (
		*initializer->as<InheritControlPointVelocityInitializer> ()
	    );
	} else if (initializer->is<HsvColorRandomInitializer> ()) {
	    func = createHsvColorRandomInitializer (*initializer->as<HsvColorRandomInitializer> ());
	} else if (initializer->is<ColorListInitializer> ()) {
	    func = createColorListInitializer (*initializer->as<ColorListInitializer> ());
	} else if (initializer->is<PositionOffsetRandomInitializer> ()) {
	    func = createPositionOffsetRandomInitializer (*initializer->as<PositionOffsetRandomInitializer> ());
	} else if (initializer->is<MapSequenceBetweenControlPointsInitializer> ()) {
	    func = createMapSequenceBetweenControlPointsInitializer (
		*initializer->as<MapSequenceBetweenControlPointsInitializer> ()
	    );
	} else if (initializer->is<RemapInitialValueInitializer> ()) {
	    func = createRemapInitialValueInitializer (*initializer->as<RemapInitialValueInitializer> ());
	} else {
	    sLog.out ("Unknown initializer type");
	}

	if (func) {
	    m_initializers.push_back (std::move (func));
	}
    }
}

InitializerFunc CParticle::createColorRandomInitializer (const ColorRandomInitializer& init) {
    DynamicValue* minValue = init.min->value.get ();
    DynamicValue* maxValue = init.max->value.get ();
    DynamicValue* exponentValue = init.exponent->value.get ();

    // one random for all three channels. An active override color moves
    // both ends in HSV first
    const bool shifted = (init.overrideFlags & 8) == 0;

    return [this, minValue, maxValue, exponentValue, shifted] (ParticleInstance& p) {
	glm::vec3 min = minValue->getVec3 () / 255.0f;
	glm::vec3 max = maxValue->getVec3 () / 255.0f;
	if (shifted && m_colorOverride.active) {
	    min = shiftColor (min, m_colorOverride.shift, m_colorOverride.hsv.x);
	    max = shiftColor (max, m_colorOverride.shift, m_colorOverride.hsv.x);
	}

	float t = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f);
	if (const float exponent = exponentValue->getFloat (); exponent != 1.0f) {
	    t = std::pow (t, exponent);
	}
	p.color *= (max - min) * t + min;
	p.initial.color = p.color;
    };
}

InitializerFunc CParticle::createSizeRandomInitializer (const SizeRandomInitializer& init) {
    DynamicValue* minValue = init.min ? init.min->value.get () : nullptr;
    DynamicValue* maxValue = init.max ? init.max->value.get () : nullptr;
    DynamicValue* exponentValue = init.exponent->value.get ();
    DynamicValue* sizeOverride = ((m_particle.flags | init.overrideFlags) & 0x80) == 0
	? m_particle.instanceOverride.size->value.get ()
	: nullptr;

    return [this, minValue, maxValue, exponentValue, sizeOverride] (ParticleInstance& p) {
	float t = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f);
	float exponent = exponentValue->getFloat ();
	// 5 to 50 in an orthographic scene, 0.001 to 1 in a 3D one
	const bool flat = !getScene ().getCamera ().isPerspective ();
	float min = minValue != nullptr ? minValue->getFloat () : (flat ? 5.0f : 0.001f);
	float max = maxValue != nullptr ? maxValue->getFloat () : (flat ? 50.0f : 1.0f);

	float adjustedT = std::pow (t, exponent);
	p.size = (min + adjustedT * (max - min)) * factorOf (sizeOverride) / 2.0f;
	p.initial.size = p.size;
    };
}

InitializerFunc CParticle::createAlphaRandomInitializer (const AlphaRandomInitializer& init) {
    DynamicValue* minValue = init.min->value.get ();
    DynamicValue* maxValue = init.max->value.get ();
    DynamicValue* exponentValue = init.exponent->value.get ();
    DynamicValue* alphaOverride = m_particle.instanceOverride.alpha->value.get ();

    // (random ^ exponent * (max - min) + min), the plain random for an exponent of 1
    return [this, minValue, maxValue, exponentValue, alphaOverride] (ParticleInstance& p) {
	const float min = minValue->getFloat ();
	float t = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f);
	if (const float exponent = exponentValue->getFloat (); exponent != 1.0f) {
	    t = std::pow (t, exponent);
	}
	p.alpha = (t * (maxValue->getFloat () - min) + min) * alphaOverride->getFloat ();
	p.initial.alpha = p.alpha;
    };
}

InitializerFunc CParticle::createLifetimeRandomInitializer (const LifetimeRandomInitializer& init) {
    DynamicValue* minValue = init.min->value.get ();
    DynamicValue* maxValue = init.max->value.get ();
    DynamicValue* exponentValue = init.exponent->value.get ();
    DynamicValue* lifetimeOverride = ((m_particle.flags | init.overrideFlags) & 0x40) == 0
	? m_particle.instanceOverride.lifetime->value.get ()
	: nullptr;

    // min + random ^ exponent * (max - min), at least 0.001
    return [this, minValue, maxValue, exponentValue, lifetimeOverride] (ParticleInstance& p) {
	float t = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f);
	if (const float exponent = exponentValue->getFloat (); exponent != 1.0f) {
	    t = std::pow (t, exponent);
	}
	const float min = minValue->getFloat ();
	const float lifetime = (min + t * (maxValue->getFloat () - min)) * factorOf (lifetimeOverride);
	p.lifetime = std::max (lifetime, 0.001f);
	p.initial.lifetime = p.lifetime;
    };
}

namespace {
glm::vec3 randomExponentVec3 (std::mt19937& rng, const glm::vec3& min, const glm::vec3& max, float exponent) {
    glm::vec3 result;
    for (int i = 0; i < 3; i++) {
	float t = WallpaperEngine::Maths::randomFloat (rng, 0.0f, 1.0f);
	if (exponent != 1.0f) {
	    t = std::pow (t, exponent);
	}
	result[i] = min[i] + t * (max[i] - min[i]);
    }
    return result;
}
}

InitializerFunc CParticle::createVelocityRandomInitializer (const VelocityRandomInitializer& init) {
    DynamicValue* minValue = init.min ? init.min->value.get () : nullptr;
    DynamicValue* maxValue = init.max ? init.max->value.get () : nullptr;
    DynamicValue* exponentValue = init.exponent->value.get ();
    DynamicValue* speedOverride = this->speedOverride (init.overrideFlags);

    // z is drawn first, then y and x
    return [this, minValue, maxValue, exponentValue, speedOverride] (ParticleInstance& p) {
	const bool flat = !getScene ().getCamera ().isPerspective ();
	const glm::vec3 min = minValue != nullptr ? minValue->getVec3 ()
	    : flat                                ? glm::vec3 (-32.0f, -32.0f, 0.0f)
						  : glm::vec3 (-1.0f);
	const glm::vec3 max = maxValue != nullptr ? maxValue->getVec3 ()
	    : flat                                ? glm::vec3 (32.0f, 32.0f, 0.0f)
						  : glm::vec3 (1.0f);
	const float exponent = exponentValue->getFloat ();

	glm::vec3 vel;
	for (int i = 2; i >= 0; i--) {
	    float t = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f);
	    if (exponent != 1.0f) {
		t = std::pow (t, exponent);
	    }
	    vel[i] = min[i] + t * (max[i] - min[i]);
	}
	if (speedOverride != nullptr) {
	    vel *= speedOverride->getFloat ();
	}
	p.velocity += m_emitOrientation * vel;
    };
}

InitializerFunc CParticle::createRotationRandomInitializer (const RotationRandomInitializer& init) {
    DynamicValue* minValue = init.min->value.get ();
    DynamicValue* maxValue = init.max->value.get ();
    DynamicValue* exponentValue = init.exponent->value.get ();

    return [this, minValue, maxValue, exponentValue] (ParticleInstance& p) {
	p.rotation
	    += randomExponentVec3 (m_rng, minValue->getVec3 (), maxValue->getVec3 (), exponentValue->getFloat ());
    };
}

InitializerFunc CParticle::createAngularVelocityRandomInitializer (const AngularVelocityRandomInitializer& init) {
    DynamicValue* minValue = init.min->value.get ();
    DynamicValue* maxValue = init.max->value.get ();
    DynamicValue* exponentValue = init.exponent->value.get ();
    DynamicValue* speedOverride = this->speedOverride (init.overrideFlags);

    return [this, minValue, maxValue, exponentValue, speedOverride] (ParticleInstance& p) {
	glm::vec3 result
	    = randomExponentVec3 (m_rng, minValue->getVec3 (), maxValue->getVec3 (), exponentValue->getFloat ());
	if (speedOverride != nullptr) {
	    result *= speedOverride->getFloat ();
	}
	p.angularVelocity += result;
    };
}

InitializerFunc CParticle::createTurbulentVelocityRandomInitializer (const TurbulentVelocityRandomInitializer& init) {
    DynamicValue* speedMin = init.speedMin ? init.speedMin->value.get () : nullptr;
    DynamicValue* speedMax = init.speedMax ? init.speedMax->value.get () : nullptr;
    DynamicValue* offsetVal = init.offset->value.get ();
    DynamicValue* scaleVal = init.scale->value.get ();
    DynamicValue* forwardVal = init.forward->value.get ();
    DynamicValue* timeScaleVal = init.timeScale->value.get ();
    DynamicValue* phaseMinVal = init.phaseMin->value.get ();
    DynamicValue* phaseMaxVal = init.phaseMax->value.get ();
    DynamicValue* rightVal = init.right->value.get ();
    DynamicValue* speedOverride = this->speedOverride (init.overrideFlags);
    DynamicValue* audioModeValue = init.audioProcessingMode->value.get ();
    DynamicValue* audioBoundsValue = init.audioProcessingBounds->value.get ();
    DynamicValue* audioExponentValue = init.audioProcessingExponent->value.get ();
    DynamicValue* audioStartValue = init.audioProcessingFrequencyStart->value.get ();
    DynamicValue* audioEndValue = init.audioProcessingFrequencyEnd->value.get ();

    // same formula as wallpaper64.exe
    return [this, speedMin, speedMax, offsetVal, scaleVal, forwardVal, timeScaleVal, phaseMinVal, phaseMaxVal, rightVal,
	    speedOverride, audioModeValue, audioBoundsValue, audioExponentValue, audioStartValue,
	    audioEndValue] (ParticleInstance& p) {
	const float audio = sampleAudio (
	    audioModeValue->getInt (), audioBoundsValue->getVec2 (), audioExponentValue->getFloat (),
	    audioStartValue->getInt (), audioEndValue->getInt ()
	);
	const float phaseMin = phaseMinVal->getFloat ();
	const float phaseRange = (phaseMaxVal->getFloat () - phaseMin) * audio;
	// the renderer's scene clock is added to the phase
	const float phase = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * phaseRange + phaseMin
	    + getScene ().getSceneClock ();
	const float timeScale = timeScaleVal->getFloat () * m_particle.instanceOverride.rate->value->getFloat ();

	const float angle
	    = simplexNoise1D (phase * timeScale) * glm::pi<float> () * scaleVal->getFloat () + offsetVal->getFloat ();
	// 100 to 250 in an orthographic scene, 0.5 to 1 in a 3D one
	const bool flat = !getScene ().getCamera ().isPerspective ();
	const float speed = WallpaperEngine::Maths::randomFloat (
	    m_rng, speedMin != nullptr ? speedMin->getFloat () : (flat ? 100.0f : 0.5f),
	    speedMax != nullptr ? speedMax->getFloat () : (flat ? 250.0f : 1.0f)
	);

	glm::vec3 right = rightVal->getVec3 ();

	if (glm::length (right) < 0.0001f) {
	    right = glm::vec3 (0.0f, 0.0f, 1.0f);
	}

	const glm::vec3 direction = glm::mat3 (glm::rotate (glm::mat4 (1.0f), angle, right)) * forwardVal->getVec3 ();

	p.velocity += m_emitOrientation * (direction * speed * factorOf (speedOverride));
    };
}

InitializerFunc
CParticle::createMapSequenceAroundControlPointInitializer (const MapSequenceAroundControlPointInitializer& init) {
    // the loader's basis: the axis normalized, (0, 0, 1) when zero, and two directions around it
    glm::vec3 axis = init.axis == glm::vec3 (0.0f) ? glm::vec3 (0.0f, 0.0f, 1.0f) : glm::normalize (init.axis);
    glm::vec3 across (1.0f, 0.0f, 0.0f);
    glm::vec3 up (0.0f, 1.0f, 0.0f);
    if (axis.x != 0.0f || axis.y != 0.0f) {
	const glm::vec3 side = glm::cross (axis, glm::vec3 (0.0f, 0.0f, 1.0f));
	across = glm::normalize (side);
	up = glm::normalize (glm::cross (axis, side));
    }

    const int controlPoint = init.controlPoint;
    const bool mirror = init.mirror;
    const float boundsMin = init.bounds.x;
    const float boundsRange = init.bounds.y - init.bounds.x;
    const glm::vec3 speedMin = init.speedMin;
    const glm::vec3 speedRange = init.speedMax - init.speedMin;
    DynamicValue* speedOverride = this->speedOverride (init.overrideFlags);
    // read since WE 2.9
    DynamicValue* countOverride = (init.flags & 1) != 0 ? this->emitterCountOverride () : nullptr;
    const float spots = init.count * factorOf (countOverride);
    SequenceCounter& counter = m_sequences.emplace_back (
	SequenceCounter { .step = 1.0f / std::fmax (spots, 0.000099999997f), .periodReset = (init.flags & 2) != 0 }
    );

    // the particle is turned around the control point's axis to the sequence's angle, keeping
    // its distance from the axis and its height along it, then gets a random speed in that frame
    return [this, axis, across, up, controlPoint, mirror, boundsMin, boundsRange, speedMin, speedRange, speedOverride,
	    &counter] (ParticleInstance& p) {
	const ControlPointData& point = m_controlPoints[controlPoint];
	const glm::vec3 center = point.position;
	const glm::vec3 pointAxis = point.orientation * axis;
	const glm::vec3 pointAcross = point.orientation * across;
	const glm::vec3 pointUp = point.orientation * up;

	const glm::vec3 relative = p.position - center;
	const float along = glm::dot (relative, pointAxis);
	const float radius = glm::length (relative - along * pointAxis);

	const float angle = (counter.sequence * boundsRange + boundsMin) * glm::two_pi<float> ();
	const float sine = std::sin (angle);
	const float cosine = std::cos (angle);
	const glm::vec3 outwards = sine * pointAcross + cosine * pointUp;
	const glm::vec3 around = cosine * pointAcross - sine * pointUp;

	const float randomZ = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f);
	const float randomX = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f);
	const float randomY = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f);
	const glm::vec3 velocity = around * (speedMin.x + randomX * speedRange.x)
	    + outwards * (speedMin.y + randomY * speedRange.y) + pointAxis * (speedMin.z + randomZ * speedRange.z);

	p.position = outwards * radius + (along * pointAxis + center);
	p.velocity += velocity * factorOf (speedOverride);

	counter.sequence += counter.step;
	if (counter.sequence > 1.0f) {
	    if (mirror) {
		counter.step = -counter.step;
		counter.sequence = 1.0f - (counter.sequence - 1.0f);
	    } else {
		counter.sequence = std::fmod (counter.sequence, 1.0f);
	    }
	} else if (counter.sequence < 0.0f) {
	    counter.sequence = -counter.sequence;
	    counter.step = -counter.step;
	}
    };
}

namespace {
void applyEventInput (ParticleInstance& p, const ParticleInstance& source, ParticleEventInput input, bool initial) {
    switch (input) {
	case ParticleEventInput::SetColor:
	    p.color = source.color;
	    break;
	case ParticleEventInput::MultiplyColor:
	    p.color *= source.color;
	    break;
	case ParticleEventInput::SetOpacity:
	    p.alpha = source.alpha;
	    break;
	case ParticleEventInput::MultiplyOpacity:
	    p.alpha *= source.alpha;
	    break;
	case ParticleEventInput::SetColorOpacity:
	    p.color = source.color;
	    p.alpha = source.alpha;
	    break;
	case ParticleEventInput::MultiplyColorOpacity:
	    p.color *= source.color;
	    p.alpha *= source.alpha;
	    break;
	case ParticleEventInput::SetVelocity:
	    p.velocity = source.velocity;
	    break;
	case ParticleEventInput::AddVelocity:
	    p.velocity += source.velocity;
	    break;
	case ParticleEventInput::SetSize:
	    p.size = source.size;
	    break;
	case ParticleEventInput::MultiplySize:
	    p.size *= source.size;
	    break;
	case ParticleEventInput::SetRotation:
	    p.rotation = source.rotation;
	    break;
	case ParticleEventInput::AddRotation:
	    p.rotation += source.rotation;
	    break;
	case ParticleEventInput::SetAngularVelocity:
	    p.angularVelocity = source.angularVelocity;
	    break;
	case ParticleEventInput::AddAngularVelocity:
	    p.angularVelocity += source.angularVelocity;
	    break;
    }

    if (initial) {
	p.initial.color = p.color;
	p.initial.alpha = p.alpha;
	p.initial.size = p.size;
    }
}
}

InitializerFunc
CParticle::createInheritInitialValueFromEventInitializer (const InheritInitialValueFromEventInitializer& init) {
    const ParticleEventInput input = init.input;

    // the event's particle as it was, a dead one included
    return [this, input] (ParticleInstance& p) {
	if (m_hasEventParticle) {
	    applyEventInput (p, m_eventParticle, input, true);
	}
    };
}

InitializerFunc
CParticle::createInheritControlPointVelocityInitializer (const InheritControlPointVelocityInitializer& init) {
    const int controlPoint = init.controlPoint;
    DynamicValue* minValue = init.min->value.get ();
    DynamicValue* maxValue = init.max->value.get ();
    DynamicValue* speedOverride = this->speedOverride (init.overrideFlags);

    // a random share of how fast the control point moved over the last frame
    return [this, controlPoint, minValue, maxValue, speedOverride] (ParticleInstance& p) {
	if (controlPoint < 0 || controlPoint >= static_cast<int> (m_controlPoints.size ())) {
	    return;
	}
	const auto& cp = m_controlPoints[controlPoint];
	glm::vec3 velocity = cp.velocity;
	// a world space system's control points move in the world, back into its own space unless flag 2 made
	// the point a world one, then through the emitter's orientation like every velocity initializer
	if (m_worldSpace && !cp.worldSpace) {
	    velocity = glm::mat3 (glm::inverse (m_frame)) * velocity;
	}
	const float share = WallpaperEngine::Maths::randomFloat (m_rng, minValue->getFloat (), maxValue->getFloat ())
	    * factorOf (speedOverride);
	p.velocity += m_emitOrientation * (velocity * share);
    };
}

OperatorFunc CParticle::createInheritValueFromEventOperator (const InheritValueFromEventOperator& op) {
    const ParticleEventInput input = op.input;

    // same clamps as WE so the blend windows never have zero length
    const float inStart = std::min (op.blend.x, op.blend.y - 0.0001f);
    const float inEnd = op.blend.y;
    const float outStart = op.blend.z;
    const float outEnd = std::max (op.blend.w, op.blend.z + 0.0001f);

    // every frame while the event's particle lives, nothing for eventdeath children
    return
	[this, input, inStart, inEnd, outStart, outEnd] (
	    std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float, float
	) {
	    if (!m_eventId.has_value ()) {
		return;
	    }

	    for (uint32_t i = 0; i < count; i++) {
		auto& p = particles[i];
		const float life = p.getLifetimePos ();
		const float weight = std::clamp ((life - inStart) / (inEnd - inStart), 0.0f, 1.0f)
		    * std::clamp ((outEnd - life) / (outEnd - outStart), 0.0f, 1.0f);

		if (weight >= 1.0f) {
		    applyEventInput (p, m_eventParticle, input, false);
		    continue;
		}

		ParticleInstance target = p;
		applyEventInput (target, m_eventParticle, input, false);
		p.color = glm::mix (p.color, target.color, weight);
		p.alpha = glm::mix (p.alpha, target.alpha, weight);
		p.velocity = glm::mix (p.velocity, target.velocity, weight);
		p.size = glm::mix (p.size, target.size, weight);
		p.rotation = glm::mix (p.rotation, target.rotation, weight);
		p.angularVelocity = glm::mix (p.angularVelocity, target.angularVelocity, weight);
	    }
	};
}

void CParticle::setupOperators () {
    // WE 2.9's loader turns the cursor attract ops 49 / 50 into 51 / 52 when a collisionmodelstatic with a precision
    // has flags & 8: they then mark the particles they moved, and the sliced collision tests those out of turn
    for (const auto& op : m_particle.operators) {
	if (op && op->is<CollisionOperator> ()) {
	    const auto& collision = *op->as<CollisionOperator> ();

	    if (collision.shape == ParticleCollisionShape::StaticModel && collision.precision > 0.0f
		&& (collision.flags & 8) != 0) {
		m_markAttractMoves = true;
	    }
	}
    }

    // WE 2.9 loads one of the two movement operators, whichever comes first
    bool moves = false;

    for (const auto& op : m_particle.operators) {
	if (!op) {
	    continue;
	}

	if ((op->is<MovementOperator> () || op->is<MovementPathOperator> ()) && std::exchange (moves, true)) {
	    continue;
	}

	OperatorFunc func;

	if (op->is<MovementOperator> ()) {
	    func = createMovementOperator (*op->as<MovementOperator> ());
	} else if (op->is<MovementPathOperator> ()) {
	    func = createMovementPathOperator (*op->as<MovementPathOperator> ());
	} else if (op->is<ForcePathOperator> ()) {
	    func = createForcePathOperator (*op->as<ForcePathOperator> ());
	} else if (op->is<AngularMovementOperator> ()) {
	    func = createAngularMovementOperator (*op->as<AngularMovementOperator> ());
	} else if (op->is<AlphaFadeOperator> ()) {
	    func = createAlphaFadeOperator (*op->as<AlphaFadeOperator> ());
	} else if (op->is<SizeChangeOperator> ()) {
	    func = createSizeChangeOperator (*op->as<SizeChangeOperator> ());
	} else if (op->is<AlphaChangeOperator> ()) {
	    func = createAlphaChangeOperator (*op->as<AlphaChangeOperator> ());
	} else if (op->is<ColorChangeOperator> ()) {
	    func = createColorChangeOperator (*op->as<ColorChangeOperator> ());
	} else if (op->is<TurbulenceOperator> ()) {
	    func = createTurbulenceOperator (*op->as<TurbulenceOperator> ());
	} else if (op->is<VortexOperator> ()) {
	    func = createVortexOperator (*op->as<VortexOperator> ());
	} else if (op->is<ControlPointAttractOperator> ()) {
	    func = createControlPointAttractOperator (*op->as<ControlPointAttractOperator> ());
	} else if (op->is<OscillateAlphaOperator> ()) {
	    func = createOscillateAlphaOperator (*op->as<OscillateAlphaOperator> ());
	} else if (op->is<OscillateSizeOperator> ()) {
	    func = createOscillateSizeOperator (*op->as<OscillateSizeOperator> ());
	} else if (op->is<OscillatePositionOperator> ()) {
	    func = createOscillatePositionOperator (*op->as<OscillatePositionOperator> ());
	} else if (op->is<InheritValueFromEventOperator> ()) {
	    func = createInheritValueFromEventOperator (*op->as<InheritValueFromEventOperator> ());
	} else if (op->is<CapVelocityOperator> ()) {
	    func = createCapVelocityOperator (*op->as<CapVelocityOperator> ());
	} else if (op->is<BoidsOperator> ()) {
	    func = createBoidsOperator (*op->as<BoidsOperator> ());
	    if (!m_hasBoids) {
		m_hasBoids = true;
		m_ghosts.resize (m_maxParticles);
		m_ghostUsed.assign (m_maxParticles, 0);
	    }
	} else if (op->is<RemapValueOperator> ()) {
	    func = createRemapValueOperator (*op->as<RemapValueOperator> ());
	} else if (op->is<MaintainDistanceToControlPointOperator> ()) {
	    func = createMaintainDistanceToControlPointOperator (*op->as<MaintainDistanceToControlPointOperator> ());
	} else if (op->is<MaintainDistanceBetweenControlPointsOperator> ()) {
	    func = createMaintainDistanceBetweenControlPointsOperator (
		*op->as<MaintainDistanceBetweenControlPointsOperator> ()
	    );
	} else if (op->is<ReduceMovementNearControlPointOperator> ()) {
	    func = createReduceMovementNearControlPointOperator (*op->as<ReduceMovementNearControlPointOperator> ());
	} else if (op->is<CollisionOperator> ()) {
	    func = createCollisionOperator (*op->as<CollisionOperator> ());
	} else {
	    sLog.out ("Unknown operator type");
	}

	if (func) {
	    m_operators.push_back (std::move (func));
	}
    }

    // WE's loader puts a mode 1 movementpath's two helpers first and last in the operator program
    if (m_movementPath != nullptr && m_movementPath->mode == 1) {
	m_operators.insert (m_operators.begin (), createMovementPathHold ());
	m_operators.push_back (createMovementPathRelease ());
    }
}

OperatorFunc CParticle::createMovementOperator (const MovementOperator& op) {
    DynamicValue* dragValue = op.drag->value.get ();
    DynamicValue* gravityValue = op.gravity->value.get ();
    DynamicValue* speedOverride = this->speedOverride (op.overrideFlags);

    // velocity first, then position with the new velocity, then drag over the frame scaled dt.
    // It runs over every pool slot, dead ones included
    const bool turnGravity = (op.flags & 1) != 0;
    const bool restingStays = (op.flags & 2) != 0;
    DynamicValue* limitValue = op.gravitySpeedLimit->value.get ();

    return [this, dragValue, gravityValue, speedOverride, turnGravity, restingStays, limitValue] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float,
	       float dt
	   ) {
	const float speed = factorOf (speedOverride);
	glm::vec3 gravity = gravityValue->getVec3 () * speed;
	// WE multiplies the gravity by the frame's 3x3 from the other side (its transpose), so drawn
	// through the frame a rotation cancels out and the scale applies twice
	if (turnGravity && !m_worldSpace) {
	    gravity = glm::transpose (glm::mat3 (m_frame)) * gravity;
	}
	const float drag = std::min (dragValue->getFloat () * frameScaledDelta (dt), 0.99999988f);
	const glm::vec3 step = gravity * dt;

	// WE 2.9: with a speed limit (or flag 2) gravity only adds up to the limit along its direction, and a
	// particle at rest stays at rest under flag 2. The limit is scaled by the speed override like the gravity
	const float rawLimit = limitValue->getFloat ();
	const bool limited = rawLimit > 0.0f || restingStays;
	const float limit = rawLimit > 0.0f ? rawLimit * speed : std::numeric_limits<float>::max ();

	const auto move = [&] (ParticleInstance& p) {
	    const glm::vec3 velocity
		= limited ? limitedGravity (p.velocity, gravity, dt, limit, restingStays) : p.velocity + step;
	    p.position += velocity * dt;
	    p.velocity = velocity * (1.0f - drag);
	};

	for (uint32_t i = 0; i < count; i++) {
	    if (particles[i].alive) {
		move (particles[i]);
	    }
	}
	for (uint32_t slot = 0; slot < m_ghostUsed.size (); slot++) {
	    if (m_ghostUsed[slot]) {
		move (m_ghosts[slot]);
	    }
	}
    };
}

OperatorFunc CParticle::createAngularMovementOperator (const AngularMovementOperator& op) {
    DynamicValue* dragValue = op.drag->value.get ();
    DynamicValue* forceValue = op.force->value.get ();
    DynamicValue* speedOverride = this->speedOverride (op.overrideFlags);
    const BlendWindow blend = makeBlendWindow (op.blend);

    // like movement: the speed override only scales the force (a loader binding)
    return [this, dragValue, forceValue, speedOverride, blend] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float,
	       float dt
	   ) {
	const float drag = std::min (dragValue->getFloat () * frameScaledDelta (dt), 0.99999988f);
	glm::vec3 force = forceValue->getVec3 ();
	if (speedOverride != nullptr) {
	    force *= speedOverride->getFloat ();
	}
	const glm::vec3 step = force * dt;

	for (uint32_t i = 0; i < count; i++) {
	    auto& p = particles[i];
	    if (!p.alive) {
		continue;
	    }

	    const float weight = blendWeight (blend, p);
	    const glm::vec3 angularVelocity = p.angularVelocity + step * weight;
	    p.rotation += angularVelocity * (dt * weight);
	    p.angularVelocity = angularVelocity * (1.0f - drag * weight);
	}
    };
}

OperatorFunc CParticle::createAlphaFadeOperator (const AlphaFadeOperator& op) {
    DynamicValue* fadeInTimeValue = op.fadeInTime->value.get ();
    DynamicValue* fadeOutTimeValue = op.fadeOutTime->value.get ();

    // the loader sets system flag 0x10 for alphafade, alphachange and oscillatealpha: WE starts every
    // pass from the spawn alpha and they multiply it
    m_resetAlphaFromBase = true;

    return
	[fadeInTimeValue, fadeOutTimeValue] (
	    std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float, float
	) {
	    float fadeInTime = fadeInTimeValue->getFloat ();
	    float fadeOutTime = fadeOutTimeValue->getFloat ();

	    for (uint32_t i = 0; i < count; i++) {
		auto& p = particles[i];
		if (!p.alive) {
		    continue;
		}

		float life = p.getLifetimePos ();

		if (life <= fadeInTime) {
		    p.alpha *= WallpaperEngine::Maths::fadeValue (life, 0.0f, fadeInTime, 0.0f, 1.0f);
		} else if (life > fadeOutTime) {
		    p.alpha *= 1.0f - WallpaperEngine::Maths::fadeValue (life, fadeOutTime, 1.0f, 0.0f, 1.0f);
		}
	    }
	};
}

OperatorFunc CParticle::createSizeChangeOperator (const SizeChangeOperator& op) {
    DynamicValue* startTimeValue = op.startTime->value.get ();
    DynamicValue* endTimeValue = op.endTime->value.get ();
    DynamicValue* startValueValue = op.startValue->value.get ();
    DynamicValue* endValueValue = op.endValue->value.get ();

    // wallpaper64.exe binds the instanceoverride size to both values, on top of
    // sizerandom's own binding. Particle flag 0x80 turns the size bindings off
    DynamicValue* sizeOverride = ((m_particle.flags | op.overrideFlags) & 0x80) == 0
	? m_particle.instanceOverride.size->value.get ()
	: nullptr;

    return
	[startTimeValue, endTimeValue, startValueValue, endValueValue, sizeOverride] (
	    std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float, float
	) {
	    const float scale = factorOf (sizeOverride);
	    float startTime = startTimeValue->getFloat ();
	    float endTime = endTimeValue->getFloat ();
	    float startValue = startValueValue->getFloat () * scale;
	    float endValue = endValueValue->getFloat () * scale;

	    for (uint32_t i = 0; i < count; i++) {
		auto& p = particles[i];
		if (!p.alive) {
		    continue;
		}

		float life = p.getLifetimePos ();
		float multiplier = WallpaperEngine::Maths::fadeValue (life, startTime, endTime, startValue, endValue);
		p.size *= multiplier;
	    }
	};
}

OperatorFunc CParticle::createAlphaChangeOperator (const AlphaChangeOperator& op) {
    DynamicValue* startTimeValue = op.startTime->value.get ();
    DynamicValue* endTimeValue = op.endTime->value.get ();
    DynamicValue* startValueValue = op.startValue->value.get ();
    DynamicValue* endValueValue = op.endValue->value.get ();

    m_resetAlphaFromBase = true;

    return
	[startTimeValue, endTimeValue, startValueValue, endValueValue] (
	    std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float, float
	) {
	    float startTime = startTimeValue->getFloat ();
	    float endTime = endTimeValue->getFloat ();
	    float startValue = startValueValue->getFloat ();
	    float endValue = endValueValue->getFloat ();

	    for (uint32_t i = 0; i < count; i++) {
		auto& p = particles[i];
		if (!p.alive) {
		    continue;
		}

		float life = p.getLifetimePos ();
		float multiplier = WallpaperEngine::Maths::fadeValue (life, startTime, endTime, startValue, endValue);
		p.alpha *= multiplier;
	    }
	};
}

OperatorFunc CParticle::createColorChangeOperator (const ColorChangeOperator& op) {
    DynamicValue* startTimeValue = op.startTime->value.get ();
    DynamicValue* endTimeValue = op.endTime->value.get ();
    DynamicValue* startValueValue = op.startValue->value.get ();
    DynamicValue* endValueValue = op.endValue->value.get ();

    // system flag 8: the pass starts from the spawn color
    m_resetColorFromBase = true;
    const bool shifted = (op.overrideFlags & 8) == 0;

    return
	[this, startTimeValue, endTimeValue, startValueValue, endValueValue, shifted] (
	    std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float, float
	) {
	    float startTime = startTimeValue->getFloat ();
	    float endTime = endTimeValue->getFloat ();
	    glm::vec3 startValue = startValueValue->getVec3 ();
	    glm::vec3 endValue = endValueValue->getVec3 ();
	    // same shift as colorrandom
	    if (shifted && m_colorOverride.active) {
		startValue = shiftColor (startValue, m_colorOverride.shift, m_colorOverride.hsv.x);
		endValue = shiftColor (endValue, m_colorOverride.shift, m_colorOverride.hsv.x);
	    }

	    for (uint32_t i = 0; i < count; i++) {
		auto& p = particles[i];
		if (!p.alive) {
		    continue;
		}

		float life = p.getLifetimePos ();

		glm::vec3 color;
		color.r = WallpaperEngine::Maths::fadeValue (life, startTime, endTime, startValue.r, endValue.r);
		color.g = WallpaperEngine::Maths::fadeValue (life, startTime, endTime, startValue.g, endValue.g);
		color.b = WallpaperEngine::Maths::fadeValue (life, startTime, endTime, startValue.b, endValue.b);

		p.color *= color;
	    }
	};
}

OperatorFunc CParticle::createTurbulenceOperator (const TurbulenceOperator& op) {
    DynamicValue* scaleValue = op.scale ? op.scale->value.get () : nullptr;
    DynamicValue* speedMinValue = op.speedMin ? op.speedMin->value.get () : nullptr;
    DynamicValue* speedMaxValue = op.speedMax ? op.speedMax->value.get () : nullptr;
    DynamicValue* timeScaleValue = op.timeScale ? op.timeScale->value.get () : nullptr;
    DynamicValue* maskValue = op.mask ? op.mask->value.get () : nullptr;
    DynamicValue* phaseMinValue = op.phaseMin->value.get ();
    DynamicValue* phaseMaxValue = op.phaseMax->value.get ();
    // the loader binds speedmin/speedmax to the speed override unless particle flag 0x10, timescale to the rate
    DynamicValue* speedOverride = this->speedOverride (op.overrideFlags);
    DynamicValue* rateOverride = m_particle.instanceOverride.rate->value.get ();
    DynamicValue* audioModeValue = op.audioProcessingMode->value.get ();
    DynamicValue* audioBoundsValue = op.audioProcessingBounds->value.get ();
    DynamicValue* audioExponentValue = op.audioProcessingExponent->value.get ();
    DynamicValue* audioStartValue = op.audioProcessingFrequencyStart->value.get ();
    DynamicValue* audioEndValue = op.audioProcessingFrequencyEnd->value.get ();
    const BlendWindow blend = makeBlendWindow (op.blend);

    this->m_usesParticleSeed = true;

    // defaults. phasemin is loaded but never read
    return [this, scaleValue, speedMinValue, speedMaxValue, timeScaleValue, maskValue, phaseMinValue, phaseMaxValue,
	    speedOverride, rateOverride, audioModeValue, audioBoundsValue, audioExponentValue, audioStartValue,
	    audioEndValue, blend] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float,
	       float dt
	   ) {
	const bool flat = !getScene ().getCamera ().isPerspective ();
	const glm::vec3 mask
	    = maskValue != nullptr ? maskValue->getVec3 () : (flat ? glm::vec3 (1.0f, 1.0f, 0.0f) : glm::vec3 (1.0f));
	if (mask.x == 0.0f && mask.y == 0.0f && mask.z == 0.0f) {
	    return;
	}

	const float audio = audioModeValue->getInt () != 0
	    ? sampleAudio (
		  audioModeValue->getInt (), audioBoundsValue->getVec2 (), audioExponentValue->getFloat (),
		  audioStartValue->getInt (), audioEndValue->getInt ()
	      )
	    : 1.0f;
	const float speed = factorOf (speedOverride);
	const float speedMin = (speedMinValue != nullptr ? speedMinValue->getFloat () : (flat ? 500.0f : 1.0f)) * speed;
	const float speedMax
	    = (speedMaxValue != nullptr ? speedMaxValue->getFloat () : (flat ? 1000.0f : 5.0f)) * speed;
	const float speedRange = (speedMax - speedMin) * audio;
	const float scaledMin = speedMin * audio;
	const float phaseRange = phaseMaxValue->getFloat () - phaseMinValue->getFloat ();
	const float scale = scaleValue != nullptr ? scaleValue->getFloat () : (flat ? 0.01f : 0.5f);
	const float timeScale = (timeScaleValue != nullptr ? timeScaleValue->getFloat () : (flat ? 20.0f : 1.0f))
	    * rateOverride->getFloat ();
	// the renderer's scene clock moves the noise field
	const float time = getScene ().getSceneClock () * timeScale;
	const glm::vec3 step = mask * frameScaledDelta (dt);

	const auto push = [&] (ParticleInstance& p) {
	    const float phase = p.seed * phaseRange + time;
	    const float x = scale * (phase + p.position.x);
	    const float y = scale * (phase + p.position.y);
	    const float z = scale * (phase + p.position.z);
	    const float strength = (p.seed * speedRange + scaledMin) * blendWeight (blend, p);

	    glm::vec3 delta (0.0f);

	    if (mask.x != 0.0f) {
		delta.x = simplexNoise3D (x, y, z);
	    }
	    if (mask.y != 0.0f) {
		delta.y = simplexNoise3D (z, x, y);
	    }
	    if (mask.z != 0.0f) {
		delta.z = simplexNoise3D (y, z, x);
	    }

	    delta *= step * strength;
	    p.velocity += delta;
	};

	for (uint32_t i = 0; i < count; i++) {
	    if (particles[i].alive) {
		push (particles[i]);
	    }
	}
	for (uint32_t slot = 0; slot < m_ghostUsed.size (); slot++) {
	    if (m_ghostUsed[slot]) {
		push (m_ghosts[slot]);
	    }
	}
    };
}

namespace {
struct VortexValues {
    int controlPoint;
    bool v2;
    bool infiniteAxis;
    bool useCenterForce;
    bool ringShape;
    BlendWindow blend;
    DynamicValue* axis;
    DynamicValue* offset;
    DynamicValue* distanceInner;
    DynamicValue* distanceOuter;
    DynamicValue* speedInner;
    DynamicValue* speedOuter;
    DynamicValue* centerForce;
    DynamicValue* ringRadius;
    DynamicValue* ringWidth;
    DynamicValue* ringPullDistance;
    DynamicValue* ringPullForce;
    DynamicValue* audioMode;
    DynamicValue* audioBounds;
    DynamicValue* audioExponent;
    DynamicValue* audioStart;
    DynamicValue* audioEnd;
    DynamicValue* speedOverride;
};

struct VortexFrame {
    glm::vec3 axis;
    glm::vec3 center;
    float start;
    float rangeScale;
    float ringRadius;
    float ringPull;
    float centerPull;
    float innerSpeed;
    float speedRange;
};

void vortexSpeeds (
    const VortexValues& v, bool flat, float audio, float scaledDt, float& innerSpeed, float& speedRange
) {
    const float speedScale = factorOf (v.speedOverride);
    const float speedInner
	= (v.speedInner != nullptr ? v.speedInner->getFloat () : (flat ? 2500.0f : 1.0f)) * speedScale;
    const float speedOuter = v.speedOuter->getFloat () * speedScale;

    innerSpeed = speedInner * audio * scaledDt;
    speedRange = (speedOuter - speedInner) * audio * scaledDt;
}

void vortexRange (const VortexValues& v, bool flat, float& start, float& rangeScale) {
    if (v.ringShape) {
	const float pullDistance
	    = v.ringPullDistance != nullptr ? v.ringPullDistance->getFloat () : (flat ? 50.0f : 0.25f);

	start = v.ringWidth != nullptr ? v.ringWidth->getFloat () : (flat ? 50.0f : 0.2f);
	rangeScale = pullDistance != 0.0f ? 1.0f / pullDistance : 1.0f;

	return;
    }

    const float distanceOuter = v.distanceOuter != nullptr ? v.distanceOuter->getFloat () : (flat ? 650.0f : 2.0f);

    start = v.distanceInner != nullptr ? v.distanceInner->getFloat () : (flat ? 500.0f : 1.0f);
    rangeScale = start != distanceOuter ? 1.0f / (distanceOuter - start) : 1.0f;
}

VortexFrame
vortexFrame (const VortexValues& v, const ControlPointData& point, bool flat, float audio, float scaledDt, float dt) {
    VortexFrame frame {};

    // the loader normalizes the axis, (0, 0, 1) when it is too short
    frame.axis = v.axis->getVec3 ();
    frame.axis = glm::length (frame.axis) >= 0.001f ? glm::normalize (frame.axis) : glm::vec3 (0.0f, 0.0f, 1.0f);
    frame.center = point.position;

    if (v.v2) {
	// turned (and scaled) by the control point's matrix, not normalized again
	frame.axis = point.orientation * frame.axis;
    } else {
	frame.center += v.offset->getVec3 ();
    }

    vortexSpeeds (v, flat, audio, scaledDt, frame.innerSpeed, frame.speedRange);
    vortexRange (v, flat, frame.start, frame.rangeScale);
    frame.ringRadius = v.ringRadius != nullptr ? v.ringRadius->getFloat () : (flat ? 300.0f : 1.0f);
    frame.ringPull = (v.ringPullForce != nullptr ? v.ringPullForce->getFloat () : (flat ? 10.0f : 0.05f)) * dt;
    frame.centerPull = v.useCenterForce ? v.centerForce->getFloat () / dt : 0.0f;

    return frame;
}

void spinParticle (ParticleInstance& p, const VortexValues& v, const VortexFrame& f, float dt) {
    const glm::vec3& position = p.position;
    const glm::vec3& velocity = p.velocity;
    const glm::vec3 toParticle = position - f.center;
    const glm::vec3 along = v.infiniteAxis ? f.axis * glm::dot (toParticle, f.axis) : glm::vec3 (0.0f);
    const glm::vec3 radial = toParticle - along;
    const float distance = glm::length (radial);

    // WE's rsqrt turns a particle on the axis into NaN, leave it alone instead
    if (distance == 0.0f) {
	return;
    }

    const glm::vec3 direction = radial / distance;
    const float weight = v.v2 ? blendWeight (v.blend, p) : 1.0f;
    float t;

    if (v.ringShape) {
	t = std::clamp ((std::abs (f.ringRadius - distance) - f.start) * f.rangeScale, 0.0f, 1.0f);
    } else {
	t = std::clamp ((distance - f.start) * f.rangeScale, 0.0f, 1.0f);
    }

    glm::vec3 change = glm::cross (direction, f.axis) * ((t * f.speedRange + f.innerSpeed) * weight);

    if (v.v2) {
	// keeps the particle at its distance from the axis over the coming move, and pulls it onto the ring
	const glm::vec3 next = velocity * dt + position - f.center - along;
	const float nextDistance = glm::length (next);
	float pull = nextDistance > 0.0f ? (distance / nextDistance - 1.0f) * f.centerPull : 0.0f;

	if (v.ringShape) {
	    const float falloff = 1.0f - t;

	    pull += (falloff != 1.0f ? std::copysign (falloff, f.ringRadius - distance) : 0.0f) * f.ringPull;
	}

	change += next * (pull * weight);
    }

    p.velocity += change;
}
}

OperatorFunc CParticle::createVortexOperator (const VortexOperator& op) {
    const VortexValues values {
	op.controlPoint,
	op.v2,
	(op.flags & 1) != 0,
	// vortex (v1) reads neither centerforce nor the ring
	op.v2 && (op.flags & 2) != 0,
	op.v2 && (op.flags & 4) != 0,
	makeBlendWindow (op.blend),
	op.axis->value.get (),
	op.offset->value.get (),
	op.distanceInner ? op.distanceInner->value.get () : nullptr,
	op.distanceOuter ? op.distanceOuter->value.get () : nullptr,
	op.speedInner ? op.speedInner->value.get () : nullptr,
	op.speedOuter->value.get (),
	op.centerForce->value.get (),
	op.ringRadius ? op.ringRadius->value.get () : nullptr,
	op.ringWidth ? op.ringWidth->value.get () : nullptr,
	op.ringPullDistance ? op.ringPullDistance->value.get () : nullptr,
	op.ringPullForce ? op.ringPullForce->value.get () : nullptr,
	op.audioProcessingMode->value.get (),
	op.audioProcessingBounds->value.get (),
	op.audioProcessingExponent->value.get (),
	op.audioProcessingFrequencyStart->value.get (),
	op.audioProcessingFrequencyEnd->value.get (),
	this->speedOverride (op.overrideFlags),
    };

    // WE's operator types 15/16 (vortex) and 37 (vortex_v2), with their loaders and defaults
    return [this, values] (
	       std::vector<ParticleInstance>& particles, uint32_t count,
	       const std::vector<ControlPointData>& controlPoints, float, float dt
	   ) {
	const bool flat = !getScene ().getCamera ().isPerspective ();
	const float audio = values.audioMode->getInt () != 0
	    ? sampleAudio (
		  values.audioMode->getInt (), values.audioBounds->getVec2 (), values.audioExponent->getFloat (),
		  values.audioStart->getInt (), values.audioEnd->getInt ()
	      )
	    : 1.0f;
	const VortexFrame frame
	    = vortexFrame (values, controlPoints[values.controlPoint], flat, audio, frameScaledDelta (dt), dt);

	for (uint32_t i = 0; i < count; i++) {
	    if (particles[i].alive) {
		spinParticle (particles[i], values, frame, dt);
	    }
	}

	for (uint32_t slot = 0; slot < m_ghostUsed.size (); slot++) {
	    if (m_ghostUsed[slot]) {
		spinParticle (m_ghosts[slot], values, frame, dt);
	    }
	}
    };
}

OperatorFunc CParticle::createControlPointAttractOperator (const ControlPointAttractOperator& op) {
    const int controlPoint = op.controlPoint;
    const bool deleteNear = (op.flags & 1) != 0;
    const bool clampToPoint = (op.flags & 2) != 0;
    DynamicValue* scaleValue = op.scale ? op.scale->value.get () : nullptr;
    DynamicValue* thresholdValue = op.threshold ? op.threshold->value.get () : nullptr;
    DynamicValue* deleteThresholdValue = op.deleteThreshold ? op.deleteThreshold->value.get () : nullptr;
    DynamicValue* speedOverride = this->speedOverride (op.overrideFlags);

    const BlendWindow blend = makeBlendWindow (op.blend);

    if (deleteNear) {
	m_tracksPreviousPosition = true;
    }

    if ((op.flags & 4) != 0) {
	return createCursorAttractOperator (op);
    }

    return [this, controlPoint, deleteNear, clampToPoint, scaleValue, thresholdValue, deleteThresholdValue,
	    speedOverride, blend] (
	       std::vector<ParticleInstance>& particles, uint32_t count,
	       const std::vector<ControlPointData>& controlPoints, float, float dt
	   ) {
	const bool flat = !getScene ().getCamera ().isPerspective ();
	const float scale
	    = (scaleValue != nullptr ? scaleValue->getFloat () : (flat ? 512.0f : 20.0f)) * factorOf (speedOverride);
	const float threshold = thresholdValue != nullptr ? thresholdValue->getFloat () : (flat ? 512.0f : 5.0f);
	const float force = scale * frameScaledDelta (dt);
	const glm::vec3 center = controlPoints[controlPoint].position;

	const auto attract = [&] (ParticleInstance& p) {
	    const glm::vec3 toCenter = center - p.position;
	    const float distance = glm::length (toCenter);
	    if (!(distance < threshold) || !(distance > std::numeric_limits<float>::min ())) {
		return;
	    }
	    float pull = (1.0f - distance / threshold) * force;
	    if (clampToPoint && distance < pull) {
		pull = distance;
	    }
	    pull *= blendWeight (blend, p);
	    p.velocity += toCenter * (pull / distance);
	};

	for (uint32_t i = 0; i < count; i++) {
	    if (particles[i].alive) {
		attract (particles[i]);
	    }
	}
	for (uint32_t slot = 0; slot < m_ghostUsed.size (); slot++) {
	    if (m_ghostUsed[slot]) {
		attract (m_ghosts[slot]);
	    }
	}

	if (!deleteNear) {
	    return;
	}

	// a particle whose step since the operators started came within deletethreshold dies
	const float deleteThreshold
	    = deleteThresholdValue != nullptr ? deleteThresholdValue->getFloat () : (flat ? 15.0f : 0.5f);
	for (uint32_t i = 0; i < count; i++) {
	    auto& p = particles[i];
	    if (!p.alive) {
		continue;
	    }
	    const glm::vec3 step = p.position - p.previousPosition;
	    const float length = glm::length (step);
	    const glm::vec3 direction = length > 0.0f ? step / length : step;
	    const float along = std::clamp (glm::dot (center - p.previousPosition, direction), 0.0f, length);
	    const glm::vec3 closest = center - (p.previousPosition + direction * along);
	    if (!(deleteThreshold * deleteThreshold < glm::dot (closest, closest))) {
		p.age = p.lifetime;
	    }
	}
    };
}

OperatorFunc CParticle::createCursorAttractOperator (const ControlPointAttractOperator& op) {
    const bool deleteNear = (op.flags & 1) != 0;
    const bool clampToPoint = (op.flags & 2) != 0;
    DynamicValue* scaleValue = op.scale ? op.scale->value.get () : nullptr;
    DynamicValue* thresholdValue = op.threshold ? op.threshold->value.get () : nullptr;
    DynamicValue* deleteThresholdValue = op.deleteThreshold ? op.deleteThreshold->value.get () : nullptr;
    DynamicValue* maxDownwardValue = op.maxDownwardSpeed->value.get ();
    DynamicValue* liftValue = op.lift->value.get ();
    DynamicValue* speedOverride = this->speedOverride (op.overrideFlags);
    const BlendWindow blend = makeBlendWindow (op.blend);

    // WE 2.9 flag 4: the pull goes towards the ray through the cursor (the camera's view axis in 2D), only on x and
    // y of the velocity, with lift added on y. Particles behind the ray's start or falling faster than
    // maxdownwardspeed are left alone; scale, maxdownwardspeed and lift follow the speed override
    return [this, deleteNear, clampToPoint, scaleValue, thresholdValue, deleteThresholdValue, maxDownwardValue,
	    liftValue, speedOverride, blend] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float,
	       float dt
	   ) {
	const bool flat = !getScene ().getCamera ().isPerspective ();
	const float speed = factorOf (speedOverride);
	const float scale = (scaleValue != nullptr ? scaleValue->getFloat () : (flat ? 512.0f : 20.0f)) * speed;
	const float threshold
	    = std::max (thresholdValue != nullptr ? thresholdValue->getFloat () : (flat ? 512.0f : 5.0f), 0.0f);
	const float deleteThreshold
	    = deleteThresholdValue != nullptr ? deleteThresholdValue->getFloat () : (flat ? 15.0f : 0.5f);
	const float maxDownward = maxDownwardValue->getFloat () * speed;
	const float lowest = maxDownward > 0.0f ? -maxDownward : -std::numeric_limits<float>::max ();
	const float force = scale * dt;
	const float rise = liftValue->getFloat () * speed * dt;

	// ops 51 / 52 (`sub_14022C540`): the marks of the frame start empty at the first of them, cursor or not
	if (m_markAttractMoves && m_attractMarkTime != g_Time) {
	    m_attractMarkTime = g_Time;
	    m_attractMoved.assign ((count + 3) / 4, 0);
	}

	const auto [rayStart, rayDirection] = getScene ().cursorRay ();
	const glm::mat4 toSystem = glm::inverse (this->sceneMatrix ());
	const glm::mat4 toLocal = m_worldSpace ? toSystem : glm::inverse (m_frame) * toSystem;
	const glm::vec3 origin = glm::vec3 (toLocal * glm::vec4 (rayStart, 1.0f));
	const glm::vec3 axisRaw = glm::vec3 (toLocal * glm::vec4 (rayDirection, 0.0f));
	if (!(glm::dot (axisRaw, axisRaw) > 0.0f) || !std::isfinite (glm::dot (axisRaw, axisRaw))) {
	    return;
	}
	const glm::vec3 axis = glm::normalize (axisRaw);

	const auto attract = [&] (ParticleInstance& p) -> bool {
	    if (!(lowest < p.velocity.y)) {
		return false;
	    }
	    const glm::vec3 offset = p.position - origin;
	    const float along = glm::dot (offset, axis);
	    const glm::vec3 across = offset - axis * along;
	    const float distanceSquared = glm::dot (across, across);

	    if (deleteNear) {
		const glm::vec3 previousOffset = p.previousPosition - origin;
		const float previousAlong = glm::dot (previousOffset, axis);
		const glm::vec3 previousAcross = previousOffset - axis * previousAlong;
		const glm::vec3 sweep = across - previousAcross;
		const float sweepSquared = glm::dot (sweep, sweep);
		float t = std::clamp (
		    -glm::dot (sweep, previousAcross) / (sweepSquared > 0.0f ? sweepSquared : 1.0f), 0.0f, 1.0f
		);
		const float alongStep = along - previousAlong;
		if (alongStep * t + previousAlong < 0.0f) {
		    t = -previousAlong / (alongStep != 0.0f ? alongStep : 1.0f);
		}
		const glm::vec3 nearest = sweep * t + previousAcross;
		if (std::max (previousAlong, along) >= 0.0f
		    && glm::dot (nearest, nearest) <= deleteThreshold * deleteThreshold) {
		    p.age = p.lifetime;
		}
	    }

	    if (!(along >= 0.0f) || !(distanceSquared < threshold * threshold)) {
		return false;
	    }
	    const float distance = std::sqrt (distanceSquared);
	    const float falloff = std::max (0.0f, 1.0f - distance / std::max (threshold, 1.0e-6f));
	    float pull = force * falloff;
	    if (clampToPoint) {
		pull = std::min (pull, distance);
	    }
	    const float weight = blendWeight (blend, p);
	    const float inverse = distance > 0.0f ? 1.0f / distance : 1.0f;
	    const glm::vec2 before (p.velocity.x, p.velocity.y);
	    p.velocity.x -= across.x * inverse * pull * weight;
	    p.velocity.y += (rise * falloff - pull * across.y * inverse) * weight;
	    return before != glm::vec2 (p.velocity.x, p.velocity.y);
	};

	for (uint32_t i = 0; i < count; i++) {
	    auto& p = particles[i];

	    if (p.alive && attract (p) && m_markAttractMoves && p.age < p.lifetime && p.lifetime > 0.0f
		&& i / 4 < m_attractMoved.size ()) {
		m_attractMoved[i / 4] |= static_cast<uint8_t> (1u << (i % 4));
	    }
	}
	for (uint32_t slot = 0; slot < m_ghostUsed.size (); slot++) {
	    if (m_ghostUsed[slot]) {
		attract (m_ghosts[slot]);
	    }
	}
    };
}

namespace {
/** oscillatealpha/oscillatesize as the loader stores them: min and max - min */
struct OscillationRanges {
    float frequencyMin;
    float frequencyRange;
    float phaseMin;
    float phaseRange;
    float scaleMin;
    float scaleRange;
};

template <typename T> OscillationRanges oscillationRanges (const T& op) {
    const float frequencyMin = op.frequencyMin->value->getFloat ();
    const float phaseMin = op.phaseMin->value->getFloat ();
    const float scaleMin = op.scaleMin->value->getFloat ();
    return {
	.frequencyMin = frequencyMin,
	.frequencyRange = op.frequencyMax->value->getFloat () - frequencyMin,
	.phaseMin = phaseMin,
	.phaseRange = op.phaseMax->value->getFloat () - phaseMin,
	.scaleMin = scaleMin,
	.scaleRange = op.scaleMax->value->getFloat () - scaleMin,
    };
}

/** WE, from the particle's spawn random */
float oscillateFactor (const ParticleInstance& p, const OscillationRanges& ranges) {
    const float frequency = p.seed * ranges.frequencyRange + ranges.frequencyMin;
    const float phase = p.seed * ranges.phaseRange + ranges.phaseMin;
    return (std::sin ((phase + p.age) * frequency) + 1.0f) * (p.seed * ranges.scaleRange * 0.5f) + ranges.scaleMin;
}
}

OperatorFunc CParticle::createOscillateAlphaOperator (const OscillateAlphaOperator& op) {
    const OscillateAlphaOperator* definition = &op;
    const BlendWindow blend = makeBlendWindow (op.blend);
    m_resetAlphaFromBase = true;
    m_usesParticleSeed = true;

    // case 8, blended 30 lerps the factor from 1
    return
	[definition, blend] (
	    std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float, float
	) {
	    const OscillationRanges ranges = oscillationRanges (*definition);
	    for (uint32_t i = 0; i < count; i++) {
		auto& p = particles[i];
		if (!p.alive) {
		    continue;
		}
		const float factor = oscillateFactor (p, ranges);
		p.alpha *= blend.active ? 1.0f - (1.0f - factor) * blendWeight (blend, p) : factor;
	    }
	};
}

OperatorFunc CParticle::createOscillateSizeOperator (const OscillateSizeOperator& op) {
    const OscillateSizeOperator* definition = &op;
    const BlendWindow blend = makeBlendWindow (op.blend);
    m_usesParticleSeed = true;

    // case 9, blended 31
    return
	[definition, blend] (
	    std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float, float
	) {
	    const OscillationRanges ranges = oscillationRanges (*definition);
	    for (uint32_t i = 0; i < count; i++) {
		auto& p = particles[i];
		if (!p.alive) {
		    continue;
		}
		const float factor = oscillateFactor (p, ranges);
		p.size *= blend.active ? 1.0f - (1.0f - factor) * blendWeight (blend, p) : factor;
	    }
	};
}

OperatorFunc CParticle::createOscillatePositionOperator (const OscillatePositionOperator& op) {
    DynamicValue* frequencyMinValue = op.frequencyMin->value.get ();
    DynamicValue* frequencyMaxValue = op.frequencyMax->value.get ();
    DynamicValue* phaseMinValue = op.phaseMin->value.get ();
    DynamicValue* phaseMaxValue = op.phaseMax->value.get ();
    DynamicValue* scaleMinValue = op.scaleMin->value.get ();
    DynamicValue* scaleMaxValue = op.scaleMax ? op.scaleMax->value.get () : nullptr;
    DynamicValue* maskValue = op.mask->value.get ();
    // the loader binds the frequencies to the speed override unless particle flag 0x10
    DynamicValue* speedOverride = this->speedOverride (op.overrideFlags);
    const BlendWindow blend = makeBlendWindow (op.blend);
    const bool onlyWhenMoving = op.onlyWhenMoving;
    m_usesParticleSeed = true;

    // case 7, blended 29 scales the move by the weight. x and z share one wave, y's is 2pi * random ahead. Its
    // phase is in seconds, the move is the wave's change since the last frame
    return [this, frequencyMinValue, frequencyMaxValue, phaseMinValue, phaseMaxValue, scaleMinValue, scaleMaxValue,
	    maskValue, speedOverride, blend, onlyWhenMoving] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float,
	       float dt
	   ) {
	const float speed = factorOf (speedOverride);
	const float frequencyMin = frequencyMinValue->getFloat () * speed;
	const float frequencyRange = frequencyMaxValue->getFloat () * speed - frequencyMin;
	const float phaseMin = phaseMinValue->getFloat ();
	const float phaseRange = phaseMaxValue->getFloat () - phaseMin;
	const float scaleMin = scaleMinValue->getFloat ();
	const float scaleMax = scaleMaxValue != nullptr ? scaleMaxValue->getFloat ()
							: (getScene ().getCamera ().isPerspective () ? 0.5f : 10.0f);
	const float scaleRange = scaleMax - scaleMin;
	const glm::vec3 mask = maskValue->getVec3 ();

	for (uint32_t i = 0; i < count; i++) {
	    auto& p = particles[i];
	    if (!p.alive) {
		continue;
	    }

	    const float frequency = p.seed * frequencyRange + frequencyMin;
	    const float time = p.seed * phaseRange + phaseMin + p.age;
	    const float shifted = p.seed * glm::two_pi<float> () + time;
	    float scale = p.seed * scaleRange + scaleMin;
	    scale *= blendWeight (blend, p);
	    const float wave = (std::sin (time * frequency) - std::sin ((time - dt) * frequency)) * scale;
	    const float waveY = (std::sin (shifted * frequency) - std::sin ((shifted - dt) * frequency)) * scale;

	    if (onlyWhenMoving && p.velocity == glm::vec3 (0.0f)) {
		continue;
	    }
	    p.position += glm::vec3 (wave * mask.x, waveY * mask.y, wave * mask.z);
	}
    };
}

namespace {
/** 0.0 up to the zero range wallpaper64.exe replaces with FLT_EPSILON */
glm::vec3 remapRange (const glm::vec3& min, const glm::vec3& max) {
    glm::vec3 range = max - min;
    for (int i = 0; i < 3; i++) {
	if (range[i] == 0.0f) {
	    range[i] = 1.1920929e-7f;
	}
    }
    return range;
}

bool remapIsVector (ParticleRemapValue value) { return static_cast<int> (value) > 12; }

glm::vec3 remapSelectComponent (const glm::vec3& value, ParticleRemapComponent component) {
    switch (component) {
	case ParticleRemapComponent::X:
	    return glm::vec3 (value.x);
	case ParticleRemapComponent::Y:
	    return glm::vec3 (value.y);
	case ParticleRemapComponent::Z:
	    return glm::vec3 (value.z);
	case ParticleRemapComponent::Sum:
	    return glm::vec3 ((value.y + value.x) + value.z);
	case ParticleRemapComponent::Average:
	    return glm::vec3 (((value.y + value.x) + value.z) * 0.33333334f);
	case ParticleRemapComponent::Max:
	    return glm::vec3 (std::fmax (std::fmax (value.x, value.y), value.z));
	case ParticleRemapComponent::Min:
	    return glm::vec3 (std::fmin (std::fmin (value.x, value.y), value.z));
	default:
	    return value;
    }
}

float remapApply (ParticleRemapOperation operation, float current, float value) {
    switch (operation) {
	case ParticleRemapOperation::Remap:
	    return value;
	case ParticleRemapOperation::Multiply:
	    return value * current;
	case ParticleRemapOperation::Add:
	    return value + current;
	case ParticleRemapOperation::Subtract:
	    return current - value;
	default:
	    return current;
    }
}

template <typename Apply>
glm::vec3 remapComponents (
    ParticleRemapComponent component, const Apply& apply, glm::vec3 current, const glm::vec3& target, bool allFromX
) {
    switch (component) {
	case ParticleRemapComponent::All:
	    for (int c = 0; c < 3; c++) {
		current[c] = apply (current[c], allFromX ? target.x : target[c]);
	    }
	    break;
	case ParticleRemapComponent::X:
	    current.x = apply (current.x, target.x);
	    break;
	case ParticleRemapComponent::Y:
	    current.y = apply (current.y, target.y);
	    break;
	case ParticleRemapComponent::Z:
	    current.z = apply (current.z, target.z);
	    break;
	default:
	    break;
    }
    return current;
}

/** The transform functions, seed is the particle's random as integer bits */
float remapTransformOperator (
    ParticleRemapTransform transform, float value, float scale, int octaves, float fbmAmplitude, int32_t seed
) {
    switch (transform) {
	case ParticleRemapTransform::Sine:
	    return std::sin (value * (scale * glm::pi<float> ()) - glm::half_pi<float> ()) * 0.5f + 0.5f;
	case ParticleRemapTransform::Square:
	    {
		const float scaled = value * scale;
		return std::nearbyint (scaled - std::trunc (scaled)) + (scaled < 0.0f ? 1.0f : 0.0f);
	    }
	case ParticleRemapTransform::Saw:
	    {
		const float scaled = value * scale;
		return (scaled - std::trunc (scaled)) + (value < 0.0f ? 1.0f : 0.0f);
	    }
	case ParticleRemapTransform::Triangle:
	    {
		const float scaled = std::fabs (value * scale);
		return 1.0f - std::fabs ((scaled - std::trunc (scaled)) * 2.0f - 1.0f);
	    }
	case ParticleRemapTransform::SimplexNoise:
	    return hashedNoise2D (seed, value * scale, 0.0f) * 0.5f + 0.5f;
	case ParticleRemapTransform::FbmNoise:
	    return hashedNoiseFbm (octaves, fbmAmplitude, seed, value * scale, 0.0f) * 0.5f + 0.5f;
	default:
	    return value;
    }
}

/** The transform functions: floor instead of trunc, 1D noise without a seed */
float remapTransformInitial (ParticleRemapTransform transform, float value, float scale, int octaves) {
    switch (transform) {
	case ParticleRemapTransform::Sine:
	    return std::sin ((value * glm::pi<float> ()) * scale - glm::half_pi<float> ()) * 0.5f + 0.5f;
	case ParticleRemapTransform::Square:
	    {
		const float scaled = value * scale;
		return std::round (scaled - std::floor (scaled)) + (scaled < 0.0f ? 1.0f : 0.0f);
	    }
	case ParticleRemapTransform::Saw:
	    {
		const float scaled = value * scale;
		return (scaled - std::floor (scaled)) + (value < 0.0f ? 1.0f : 0.0f);
	    }
	case ParticleRemapTransform::Triangle:
	    {
		const float scaled = std::fabs (value * scale);
		return 1.0f - std::fabs ((scaled - std::floor (scaled)) * 2.0f - 1.0f);
	    }
	case ParticleRemapTransform::SimplexNoise:
	    return simplexNoise1D (value * scale) * 0.5f + 0.5f;
	case ParticleRemapTransform::FbmNoise:
	    return simplexFbm1D (value, scale, octaves) * 0.5f + 0.5f;
	default:
	    return value;
    }
}

int32_t particleSeedBits (const ParticleInstance& p) {
    int32_t bits;
    std::memcpy (&bits, &p.seed, sizeof (bits));
    return bits;
}

}

glm::mat4 CParticle::localControlPointMatrix (size_t index) const {
    const auto& cp = m_controlPoints[index];
    glm::mat4 local = glm::translate (glm::mat4 (1.0f), cp.offset);

    // skipped for points with flags 0x10005 like WE
    if (cp.followParent || index >= m_particle.instanceOverride.controlPoints.size ()) {
	return local;
    }

    const auto& angles = m_particle.instanceOverride.controlPointAngles[index];
    const auto& scriptAngles = m_scriptControlPointAngles[index];

    if (angles || scriptAngles) {
	const glm::vec3 angle = angles ? angles->value->getVec3 () : *scriptAngles;
	const float cx = std::cos (angle.x), sx = std::sin (angle.x);
	const float cy = std::cos (angle.y), sy = std::sin (angle.y);
	const float cz = std::cos (angle.z), sz = std::sin (angle.z);
	const glm::mat3 rotation (
	    cy * cz, cy * sz, -sy, sy * cz * sx - cx * sz, sy * sz * sx + cx * cz, sx * cy, cx * cz * sy + sx * sz,
	    cx * sz * sy - sx * cz, cx * cy
	);
	local[0] = glm::vec4 (rotation[0], 0.0f);
	local[1] = glm::vec4 (rotation[1], 0.0f);
	local[2] = glm::vec4 (rotation[2], 0.0f);
    }

    if (const auto& position = m_particle.instanceOverride.controlPoints[index]; position) {
	local[3] = glm::vec4 (position->value->getVec3 (), 1.0f);
    } else if (const auto& scriptPosition = m_scriptControlPoints[index]) {
	local[3] = glm::vec4 (*scriptPosition, 1.0f);
    }

    return local;
}

glm::vec3 CParticle::getInstanceColor () const {
    const auto& instanceOverride = m_particle.instanceOverride;

    return instanceOverride.hasColor || m_scriptColor ? instanceOverride.colorn->value->getVec3 () : glm::vec3 (-1.0f);
}

void CParticle::setInstanceColor (const glm::vec3& color) {
    m_scriptColor = true;
    m_particle.instanceOverride.colorn->value->update (color, DynamicValue::UpdateSource::Script);
}

glm::vec3 CParticle::getInstanceControlPoint (size_t index, bool angle) const {
    const auto& scene
	= angle ? m_particle.instanceOverride.controlPointAngles : m_particle.instanceOverride.controlPoints;
    const auto& script = angle ? m_scriptControlPointAngles : m_scriptControlPoints;

    if (index >= scene.size ()) {
	return glm::vec3 (0.0f);
    }

    if (scene[index]) {
	return scene[index]->value->getVec3 ();
    }

    return script[index].value_or (glm::vec3 (std::numeric_limits<float>::max (), 0.0f, 0.0f));
}

void CParticle::setInstanceControlPoint (size_t index, bool angle, const glm::vec3& value) {
    const auto& scene
	= angle ? m_particle.instanceOverride.controlPointAngles : m_particle.instanceOverride.controlPoints;
    auto& script = angle ? m_scriptControlPointAngles : m_scriptControlPoints;

    if (index >= scene.size ()) {
	return;
    }

    if (scene[index]) {
	scene[index]->value->update (value, DynamicValue::UpdateSource::Script);
	return;
    }

    // WE skips a point whose x is FLT_MAX
    if (value.x == std::numeric_limits<float>::max ()) {
	script[index].reset ();
    } else {
	script[index] = value;
    }
}

float CParticle::frameScaledDelta (float dt) const {
    const float ratio = m_realClock.delta > 0.0f ? std::min (1.0f, 0.025f / m_realClock.delta) : 1.0f;
    return std::pow (ratio, 0.7f) * dt;
}

int CParticle::frameRateSetting () const {
    return getScene ().getContext ().getApp ().getContext ().settings.render.maximumFPS;
}

float CParticle::layerTime () const { return static_cast<float> (this->root ().m_layerTime); }

glm::vec3 CParticle::remapLayerOrigin () const { return glm::vec3 (this->root ().objectMatrix ()[3]); }

InitializerFunc CParticle::createHsvColorRandomInitializer (const HsvColorRandomInitializer& init) {
    DynamicValue* hueMinValue = init.hueMin->value.get ();
    DynamicValue* hueMaxValue = init.hueMax->value.get ();
    DynamicValue* saturationMinValue = init.saturationMin->value.get ();
    DynamicValue* saturationMaxValue = init.saturationMax->value.get ();
    DynamicValue* valueMinValue = init.valueMin->value.get ();
    DynamicValue* valueMaxValue = init.valueMax->value.get ();
    const int steps = init.hueSteps;
    const bool shifted = (init.overrideFlags & 8) == 0;

    return [this, hueMinValue, hueMaxValue, saturationMinValue, saturationMaxValue, valueMinValue, valueMaxValue, steps,
	    shifted] (ParticleInstance& p) {
	float hueMin = hueMinValue->getFloat ();
	float hueSpan = 0.0f;
	float step = 0.0f;
	if (static_cast<float> (steps) > 1.0f) {
	    const float span = hueMaxValue->getFloat () - hueMin;
	    // a full circle has as many steps as hues, anything shorter ends on huemax
	    float divisions = static_cast<float> (steps) - 1.0f;
	    if (std::fabs (std::fmod (span, 1.0f)) < 0.0027777778f) {
		divisions += 1.0f;
	    }
	    hueSpan = span != 0.0f ? span : 1.0f;
	    step = hueSpan / divisions;
	}

	float saturationMin = saturationMinValue->getFloat ();
	float saturationSpan = saturationMaxValue->getFloat () - saturationMin;
	float valueMin = valueMinValue->getFloat ();
	float valueSpan = valueMaxValue->getFloat () - valueMin;

	// the ranges get centered on the override color
	if (shifted && m_colorOverride.active) {
	    const glm::vec3& target = m_colorOverride.hsv;
	    const auto center = [] (float goal, float& min, float& span) {
		min = std::clamp (goal - (span * 0.5f + min) + min, 0.0f, 1.0f);
		if (min + span > 1.0f) {
		    span = 1.0f - std::fmin (min, 1.0f);
		}
	    };
	    center (target.y, saturationMin, saturationSpan);
	    center (target.z, valueMin, valueSpan);
	    hueMin = target.x - (hueSpan * 0.5f + hueMin) + hueMin;
	}

	// rand () / 32767 can reach steps + 1, clamped back
	const int draw = std::uniform_int_distribution<int> (0, 32767) (m_rng);
	int index = static_cast<int> ((static_cast<float> (draw) / 32767.0f) * static_cast<float> (steps + 1) + 0.0f);
	index = std::max (0, std::min (steps, index));

	const float hue = static_cast<float> (index) * step + hueMin;
	const float saturation
	    = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * saturationSpan + saturationMin;
	const float value = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * valueSpan + valueMin;

	p.color *= WallpaperEngine::Maths::hsvToRgb ({ hue, saturation, value });
	p.initial.color = p.color;
    };
}

InitializerFunc CParticle::createColorListInitializer (const ColorListInitializer& init) {
    // WE keeps the colors as HSV, an empty list is one pure red
    std::vector<glm::vec3> colors;
    colors.reserve (init.colors.size ());
    for (const auto& color : init.colors) {
	colors.push_back (WallpaperEngine::Maths::rgbToHsv (color));
    }
    if (colors.empty ()) {
	colors.emplace_back (0.0f, 1.0f, 1.0f);
    }

    DynamicValue* hueNoiseValue = init.hueNoise->value.get ();
    DynamicValue* saturationNoiseValue = init.saturationNoise->value.get ();
    DynamicValue* valueNoiseValue = init.valueNoise->value.get ();

    // a random entry, each channel randomized within its noise
    const bool shifted = (init.overrideFlags & 8) == 0;

    return [this, colors, hueNoiseValue, saturationNoiseValue, valueNoiseValue, shifted] (ParticleInstance& p) {
	const auto& picked = colors[std::uniform_int_distribution<size_t> (0, colors.size () - 1) (m_rng)];
	const glm::vec3 noise (
	    hueNoiseValue->getFloat (), saturationNoiseValue->getFloat (), valueNoiseValue->getFloat ()
	);

	// an active override color moves every entry by its distance to the first one
	const glm::vec3 offset
	    = shifted && m_colorOverride.active ? m_colorOverride.hsv - colors.front () : glm::vec3 (0.0f);

	glm::vec3 hsv;
	for (int i = 0; i < 3; i++) {
	    const float low = std::max (picked[i] - noise[i], 0.0f);
	    const float high = std::min (noise[i] + picked[i], 1.0f);
	    hsv[i] = WallpaperEngine::Maths::randomFloat (m_rng, 0.0f, 1.0f) * (high - low) + low + offset[i];
	}
	hsv.x -= std::floor (hsv.x);
	hsv.y = std::clamp (hsv.y, 0.0f, 1.0f);
	hsv.z = std::clamp (hsv.z, 0.0f, 1.0f);

	p.color *= WallpaperEngine::Maths::hsvToRgb (hsv);
	p.initial.color = p.color;
    };
}

InitializerFunc CParticle::createPositionOffsetRandomInitializer (const PositionOffsetRandomInitializer& init) {
    DynamicValue* directionsValue = init.directions ? init.directions->value.get () : nullptr;
    DynamicValue* signValue = init.sign->value.get ();
    DynamicValue* scaleValue = init.scale ? init.scale->value.get () : nullptr;
    DynamicValue* distanceValue = init.distance ? init.distance->value.get () : nullptr;
    DynamicValue* timeScaleValue = init.timeScale->value.get ();
    // WE's count is unsigned, a negative one is past the limit of 8
    const int octaves = init.octaves < 0 ? 8 : init.octaves;

    return
	[this, directionsValue, signValue, scaleValue, distanceValue, timeScaleValue, octaves] (ParticleInstance& p) {
	    const bool flat = !getScene ().getCamera ().isPerspective ();
	    const glm::vec3 directions = directionsValue != nullptr ? directionsValue->getVec3 ()
								    : (flat ? glm::vec3 (1, 1, 0) : glm::vec3 (1));
	    const float scale = scaleValue != nullptr ? scaleValue->getFloat () : (flat ? 0.001f : 1.0f);
	    const float distance = distanceValue != nullptr ? distanceValue->getFloat () : (flat ? 100.0f : 0.1f);
	    const glm::vec3 sign = signValue->getVec3 ();
	    // the renderer's scene clock is the time axis of the noise
	    const float time = timeScaleValue->getFloat () * getScene ().getSceneClock ();
	    const glm::vec3 position = p.position;

	    const auto fbm = [octaves] (float x, float y) {
		float sum = 0.0f;
		float total = 0.0f;
		float amplitude = 1.0f;
		float frequency = 1.0f;
		for (int octave = 0; octave < octaves; octave++) {
		    const float noise = simplexNoise2D (frequency * x, frequency * y) * amplitude;
		    total += amplitude;
		    amplitude *= 0.5f;
		    frequency += frequency;
		    sum += noise;
		}
		return sum / total;
	    };

	    glm::vec3 offset (
		fbm (position.x * scale, time) * directions.x, fbm (time, position.y * scale) * directions.y,
		fbm (position.z * scale, -time) * directions.z
	    );

	    // sign pushes the offset to one side per axis
	    if (glm::length (sign) > 1.1920929e-7f) {
		const glm::vec3 absoluteSign = glm::abs (sign);
		offset = glm::abs (offset) * sign + offset * (1.0f - absoluteSign);
	    }

	    p.position = offset * distance + position;
	};
}

InitializerFunc
CParticle::createMapSequenceBetweenControlPointsInitializer (const MapSequenceBetweenControlPointsInitializer& init) {
    const int start = init.controlPointStart;
    const int end = init.controlPointEnd;
    const uint32_t flags = init.flags;
    const bool mirror = init.mirror;
    const float boundsMin = init.bounds.x;
    const float boundsRange = init.bounds.y - init.bounds.x;
    DynamicValue* arcAmountValue = init.arcAmount->value.get ();
    DynamicValue* arcDirectionValue = init.arcDirection->value.get ();
    DynamicValue* sizeReductionValue = init.sizeReductionAmount->value.get ();

    // with flag 0x10 the instance override's count takes part
    float step;
    if ((flags & 0x10) != 0 && (m_particle.flags & 0x20) == 0) {
	const float countOverride = m_particle.instanceOverride.count->value->getFloat ();
	step = 1.0f / std::fmax (init.count * countOverride - 1.0f, 0.000099999997f);
    } else {
	step = 1.0f / (init.count - 1.0f <= 0.000099999997f ? 0.000099999997f : init.count - 1.0f);
    }
    SequenceCounter& counter
	= m_sequences.emplace_back (SequenceCounter { .step = step, .periodReset = (flags & 0x20) != 0 });

    // spread along the line between two control points, one step per particle
    return [this, start, end, flags, mirror, boundsMin, boundsRange, arcAmountValue, arcDirectionValue,
	    sizeReductionValue, &counter] (ParticleInstance& p) {
	float& sequence = counter.sequence;
	float& stride = counter.step;
	const glm::vec3 first = m_controlPoints[start].position;
	const glm::vec3 line = m_controlPoints[end].position - first;
	const float length = std::fmax (glm::length (line), 1.1754944e-38f);
	const glm::vec3 direction = line / length;

	glm::vec3 position = p.position;
	if (m_worldSpace) {
	    position -= first;
	}
	const float along = glm::dot (position, direction);
	glm::vec3 offset = position - along * direction;
	const float at = sequence * boundsRange + boundsMin;
	const float middle = 1.0f - std::pow (std::fabs ((sequence + sequence) - 1.0f), 2.0f);

	if ((flags & 1) != 0) {
	    offset *= middle;
	}
	position = offset + ((at * direction) * length + first);
	if ((flags & 8) != 0) {
	    position += arcDirectionValue->getVec3 () * (middle * length * arcAmountValue->getFloat ());
	}
	p.position = position;

	if ((flags & 2) != 0) {
	    p.velocity *= middle;
	}
	if ((flags & 4) != 0) {
	    const float reduction = sizeReductionValue->getFloat ();
	    p.size *= (1.0f - reduction) + reduction * middle;
	    p.initial.size = p.size;
	}

	sequence += stride;
	if (sequence > 1.0f) {
	    if (mirror) {
		stride = -stride;
		sequence = 1.0f - (sequence - 1.0f);
	    } else {
		sequence = 0.0f;
	    }
	} else if (sequence < 0.0f) {
	    sequence = -sequence;
	    stride = -stride;
	}
    };
}

glm::vec3 CParticle::remapInitialInput (const ParticleRemap& remap, ParticleInstance& p) {
    // scalars fill every component, the base values are read where the engine keeps them
    switch (remap.input) {
	case ParticleRemapValue::LifetimeFraction:
	    return glm::vec3 (m_randomFrame ? p.seed : 0.0f);
	case ParticleRemapValue::MaxLifetime:
	    return glm::vec3 (p.lifetime);
	case ParticleRemapValue::Size:
	    return glm::vec3 (p.initial.size);
	case ParticleRemapValue::Opacity:
	    return glm::vec3 (p.initial.alpha);
	case ParticleRemapValue::Speed:
	    return glm::vec3 (glm::length (p.velocity));
	case ParticleRemapValue::Rotation:
	    return glm::vec3 (p.rotation.z);
	case ParticleRemapValue::AngularSpeed:
	    return glm::vec3 (m_hasAngularVelocity ? p.angularVelocity.z : 0.0f);
	case ParticleRemapValue::DistanceToControlPoint:
	    return glm::vec3 (glm::length (p.position - m_controlPoints[remap.inputControlPoint0].position));
	case ParticleRemapValue::DistanceToCamera:
	    return glm::vec3 (this->distanceToCamera (p.position));
	case ParticleRemapValue::PositionBetweenTwoControlPoints:
	    {
		// the engine reads the output control points here, same as remapvalue
		const glm::vec3 first = m_controlPoints[remap.outputControlPoint0].position;
		glm::vec3 line = m_controlPoints[remap.outputControlPoint1].position - first;
		const float length = glm::length (line);
		if (length <= 1.1920929e-7f) {
		    return glm::vec3 (0.0f);
		}
		line /= length;
		return glm::vec3 (glm::dot (p.position - first, line) / length);
	    }
	case ParticleRemapValue::Runtime:
	    return glm::vec3 (getScene ().getSceneClock ());
	case ParticleRemapValue::TimeOfDay:
	    return glm::vec3 (dayFraction ());
	case ParticleRemapValue::ParticleSystemTime:
	    return glm::vec3 (static_cast<float> (m_systemTime));
	case ParticleRemapValue::LayerTime:
	    return glm::vec3 (layerTime ());
	case ParticleRemapValue::Color:
	    return p.initial.color;
	case ParticleRemapValue::Position:
	    return p.position;
	case ParticleRemapValue::Velocity:
	    return p.velocity;
	case ParticleRemapValue::ControlPoint:
	case ParticleRemapValue::DeltaToControlPoint:
	case ParticleRemapValue::DirectionToControlPoint:
	    {
		// the engine writes zeros into the control point's translation here instead of reading it
		m_controlPoints[remap.inputControlPoint0].position = glm::vec3 (0.0f);
		if (remap.input == ParticleRemapValue::ControlPoint) {
		    return glm::vec3 (0.0f);
		}
		const glm::vec3 delta = -p.position;
		if (remap.input == ParticleRemapValue::DeltaToControlPoint) {
		    return delta;
		}
		const float length = glm::length (delta);
		return length != 0.0f ? delta / length : glm::vec3 (0.0f);
	    }
	case ParticleRemapValue::LayerOrigin:
	    return remapLayerOrigin ();
	default:
	    return glm::vec3 (0.0f);
    }
}

glm::vec3 CParticle::remapInitialValue (
    const ParticleRemap& remap, const glm::vec3& inputRange, const glm::vec3& outputRange, ParticleInstance& p
) {
    glm::vec3 value = remapInitialInput (remap, p);
    if (remapIsVector (remap.input)) {
	value = remapSelectComponent (value, remap.inputComponent);
    }
    value = (value - remap.inputRangeMin) / inputRange;
    if ((remap.flags & 1) != 0) {
	value = glm::clamp (value, 0.0f, 1.0f);
    }

    value.x = remapTransformInitial (remap.transform, value.x, remap.transformInputScale, remap.transformOctaves);
    if (remapIsVector (remap.output)) {
	for (int i = 1; i < 3; i++) {
	    value[i]
		= remapTransformInitial (remap.transform, value[i], remap.transformInputScale, remap.transformOctaves);
	}
    }

    value = value * outputRange + remap.outputRangeMin;
    if ((remap.flags & 2) != 0) {
	value = glm::clamp (value, 0.0f, 1.0f);
    }

    return value;
}

void CParticle::remapStoreInitial (const ParticleRemap& remap, ParticleInstance& p, const glm::vec3& value) {
    const auto apply = [&remap] (float current, float target) { return remapApply (remap.operation, current, target); };
    const auto applyVector = [&remap, &apply] (const glm::vec3& current, const glm::vec3& target) {
	return remapComponents (remap.outputComponent, apply, current, target, false);
    };

    switch (remap.output) {
	case ParticleRemapValue::MaxLifetime:
	    p.lifetime = apply (p.lifetime, value.x);
	    p.initial.lifetime = p.lifetime;
	    break;
	case ParticleRemapValue::Size:
	    p.initial.size = apply (p.initial.size, value.x);
	    p.size = p.initial.size;
	    break;
	case ParticleRemapValue::Opacity:
	    p.initial.alpha = apply (p.initial.alpha, value.x);
	    p.alpha = p.initial.alpha;
	    break;
	case ParticleRemapValue::Speed:
	    {
		const float speed = glm::length (p.velocity);
		float scale = apply (speed, value.x);
		if (speed != 0.0f) {
		    scale /= speed;
		}
		p.velocity *= scale;
		break;
	    }
	case ParticleRemapValue::Rotation:
	    p.rotation.z = apply (p.rotation.z, value.x);
	    break;
	case ParticleRemapValue::AngularSpeed:
	    if (m_hasAngularVelocity) {
		p.angularVelocity.z = apply (p.angularVelocity.z, value.x);
	    }
	    break;
	case ParticleRemapValue::DistanceToControlPoint:
	    {
		const glm::vec3 point = m_controlPoints[remap.outputControlPoint0].position;
		glm::vec3 offset = p.position - point;
		const float distance = glm::length (offset);
		if (distance != 0.0f) {
		    offset /= distance;
		}
		p.position = point + offset * apply (distance, value.x);
		break;
	    }
	case ParticleRemapValue::PositionBetweenTwoControlPoints:
	    {
		const glm::vec3 first = m_controlPoints[remap.outputControlPoint0].position;
		glm::vec3 line = m_controlPoints[remap.outputControlPoint1].position - first;
		const float length = glm::length (line);
		if (length > 1.1920929e-7f) {
		    line /= length;
		}
		const glm::vec3 relative = p.position - first;
		const float along = glm::dot (relative, line);
		const glm::vec3 offset = relative - along * line;
		const float fraction = apply (length > 1.1920929e-7f ? along / length : along, value.x);
		p.position = (first + offset) + (line * fraction) * length;
		break;
	    }
	case ParticleRemapValue::Color:
	    p.initial.color = applyVector (p.initial.color, value);
	    p.color = p.initial.color;
	    break;
	case ParticleRemapValue::Position:
	    p.position = applyVector (p.position, value);
	    break;
	case ParticleRemapValue::Velocity:
	    p.velocity = applyVector (p.velocity, value);
	    break;
	case ParticleRemapValue::ControlPoint:
	    {
		auto& point = m_controlPoints[remap.outputControlPoint0];
		point.position = applyVector (point.position, value);
		break;
	    }
	case ParticleRemapValue::DeltaToControlPoint:
	    {
		const glm::vec3 point = m_controlPoints[remap.outputControlPoint0].position;
		p.position = point - applyVector (point - p.position, value);
		break;
	    }
	case ParticleRemapValue::DirectionToControlPoint:
	    {
		const glm::vec3 point = m_controlPoints[remap.outputControlPoint0].position;
		glm::vec3 direction = point - p.position;
		const float distance = glm::length (direction);
		if (distance != 0.0f) {
		    direction /= distance;
		}
		direction = applyVector (direction, value);
		const float length = glm::length (direction);
		p.position = point - (length != 0.0f ? direction / length : glm::vec3 (0.0f)) * distance;
		break;
	    }
	default:
	    break;
    }
}

namespace {
// every octave is half as strong as the one before, past these nothing is left of it; a file may ask for any number
ParticleRemap withUsefulOctaves (ParticleRemap remap) {
    remap.transformOctaves = std::min (remap.transformOctaves, 32);
    return remap;
}
}

InitializerFunc CParticle::createRemapInitialValueInitializer (const RemapInitialValueInitializer& init) {
    const ParticleRemap remap = withUsefulOctaves (init.remap);
    const glm::vec3 inputRange = remapRange (remap.inputRangeMin, remap.inputRangeMax);
    const glm::vec3 outputRange = remap.outputRangeMax - remap.outputRangeMin;
    if (remap.input == ParticleRemapValue::LifetimeFraction && m_randomFrame) {
	m_usesParticleSeed = true;
    }

    return [this, remap, inputRange, outputRange] (ParticleInstance& p) {
	if (remap.output == ParticleRemapValue::Unknown) {
	    return;
	}

	remapStoreInitial (remap, p, remapInitialValue (remap, inputRange, outputRange, p));
    };
}

// WE 2.9 remap input 8: the particle in world space (the system's frame unless it simulates in the world) to the eye
float CParticle::distanceToCamera (const glm::vec3& position) const {
    const auto& scene = this->getScene ();
    const glm::vec3 eye = scene.getCamera ().isPerspective () ? scene.getCamera ().getEye () : scene.getFog ().eyeWorld;
    const glm::vec3 world = m_worldSpace ? position : glm::vec3 (m_frame * glm::vec4 (position, 1.0f));

    return glm::length (world - eye);
}

glm::vec3 CParticle::remapOperatorInput (const ParticleRemap& remap, const ParticleInstance& p) const {
    // scalars in x
    switch (remap.input) {
	case ParticleRemapValue::LifetimeFraction:
	    return { p.age / p.lifetime, 0.0f, 0.0f };
	case ParticleRemapValue::MaxLifetime:
	    return { p.lifetime, 0.0f, 0.0f };
	case ParticleRemapValue::Size:
	    return { p.size, 0.0f, 0.0f };
	case ParticleRemapValue::Opacity:
	    return { p.alpha, 0.0f, 0.0f };
	case ParticleRemapValue::Speed:
	    return { glm::length (p.velocity), 0.0f, 0.0f };
	case ParticleRemapValue::Rotation:
	    return { p.rotation.z, 0.0f, 0.0f };
	case ParticleRemapValue::AngularSpeed:
	    return { m_hasAngularVelocity ? p.angularVelocity.z : 0.0f, 0.0f, 0.0f };
	case ParticleRemapValue::DistanceToControlPoint:
	    return { glm::length (p.position - m_controlPoints[remap.inputControlPoint0].position), 0.0f, 0.0f };
	case ParticleRemapValue::DistanceToCamera:
	    return { this->distanceToCamera (p.position), 0.0f, 0.0f };
	case ParticleRemapValue::PositionBetweenTwoControlPoints:
	    {
		// the engine reads the output control points here, not the input ones
		const glm::vec3 first = m_controlPoints[remap.outputControlPoint0].position;
		const glm::vec3 line = m_controlPoints[remap.outputControlPoint1].position - first;
		const float lengthSquared = glm::dot (line, line);
		return { lengthSquared > 0.0f ? glm::dot (p.position - first, line) / lengthSquared : 0.0f, 0.0f,
			 0.0f };
	    }
	// runtime and particlesystemtime both read the renderer's scene clock here (+304)
	case ParticleRemapValue::Runtime:
	case ParticleRemapValue::ParticleSystemTime:
	    return { getScene ().getSceneClock (), 0.0f, 0.0f };
	case ParticleRemapValue::TimeOfDay:
	    return { dayFraction (), 0.0f, 0.0f };
	case ParticleRemapValue::LayerTime:
	    return { layerTime (), 0.0f, 0.0f };
	case ParticleRemapValue::Color:
	    return p.color;
	case ParticleRemapValue::Position:
	    return p.position;
	case ParticleRemapValue::Velocity:
	    return p.velocity;
	case ParticleRemapValue::ControlPoint:
	    return m_controlPoints[remap.inputControlPoint0].position;
	case ParticleRemapValue::DeltaToControlPoint:
	    return m_controlPoints[remap.inputControlPoint0].position - p.position;
	case ParticleRemapValue::DirectionToControlPoint:
	    {
		const glm::vec3 delta = m_controlPoints[remap.inputControlPoint0].position - p.position;
		const float length = glm::length (delta);
		return length > 0.0f ? delta / length : glm::vec3 (0.0f);
	    }
	case ParticleRemapValue::LayerOrigin:
	    return remapLayerOrigin ();
	default:
	    return glm::vec3 (0.0f);
    }
}

namespace {
glm::vec3 remappedValue (
    const ParticleRemap& remap, const glm::vec3& raw, const ParticleInstance& p, const glm::vec3& inputRange,
    const glm::vec3& outputRange, float fbmAmplitude, bool vectorInput, bool vectorOutput
) {
    glm::vec3 value;
    if (vectorInput) {
	value = (remapSelectComponent (raw, remap.inputComponent) - remap.inputRangeMin) / inputRange;
    } else {
	value = glm::vec3 ((raw.x - remap.inputRangeMin.x) / inputRange.x);
    }
    if ((remap.flags & 1) != 0) {
	value = glm::clamp (value, 0.0f, 1.0f);
    }

    // the y and z noise use the particle's random with a few bits flipped
    const int32_t seed = particleSeedBits (p);
    const int32_t seeds[3] = { seed, seed ^ 0x0B3924AD, seed ^ 0x493A8E83 };
    const int transformed = vectorOutput ? 3 : 1;
    for (int c = 0; c < transformed; c++) {
	value[c] = remapTransformOperator (
	    remap.transform, value[c], remap.transformInputScale, remap.transformOctaves, fbmAmplitude, seeds[c]
	);
	value[c] = outputRange[c] * value[c] + remap.outputRangeMin[c];
	if ((remap.flags & 2) != 0) {
	    value[c] = std::clamp (value[c], 0.0f, 1.0f);
	}
    }

    return value;
}
}

namespace {
void writeRemapped (
    ParticleInstance& p, const ParticleRemap& remap, const BlendWindow& blend, const glm::vec3& value,
    std::vector<ControlPointData>& controlPoints, bool hasAngularVelocity
) {
    const float weight = blendWeight (blend, p);
    const auto apply = [&remap, &blend, weight] (float current, float target) {
	const float result = remapApply (remap.operation, current, target);
	return blend.active ? (result - current) * weight + current : result;
    };
    // blended "remap" on all components gives every component the x value, like wallpaper64.exe's variant 39
    const auto applyVector
	= [&remap, &blend, &apply] (const glm::vec3& current, const glm::vec3& target, bool setQuirk) {
	      const bool useX = setQuirk && blend.active && remap.operation == ParticleRemapOperation::Remap;
	      return remapComponents (remap.outputComponent, apply, current, target, useX);
	  };

    switch (remap.output) {
	case ParticleRemapValue::MaxLifetime:
	    p.lifetime = apply (p.lifetime, value.x);
	    break;
	case ParticleRemapValue::Size:
	    p.size = apply (p.size, value.x);
	    break;
	case ParticleRemapValue::Opacity:
	    p.alpha = apply (p.alpha, value.x);
	    break;
	case ParticleRemapValue::Speed:
	    {
		const float speed = glm::length (p.velocity);
		const float target = apply (speed, value.x);
		p.velocity *= speed > 0.0f ? target / speed : target;
		break;
	    }
	case ParticleRemapValue::Rotation:
	    p.rotation.z = apply (p.rotation.z, value.x);
	    break;
	case ParticleRemapValue::AngularSpeed:
	    if (hasAngularVelocity) {
		p.angularVelocity.z = apply (p.angularVelocity.z, value.x);
	    }
	    break;
	case ParticleRemapValue::DistanceToControlPoint:
	    {
		const glm::vec3 point = controlPoints[remap.outputControlPoint0].position;
		const glm::vec3 offset = p.position - point;
		const float distance = glm::length (offset);
		const glm::vec3 direction = distance != 0.0f ? offset / distance : glm::vec3 (0.0f);
		p.position = point + direction * apply (distance, value.x);
		break;
	    }
	case ParticleRemapValue::PositionBetweenTwoControlPoints:
	    {
		const glm::vec3 first = controlPoints[remap.outputControlPoint0].position;
		const glm::vec3 line = controlPoints[remap.outputControlPoint1].position - first;
		const float length = glm::length (line);
		const glm::vec3 direction = length != 0.0f ? line / length : glm::vec3 (0.0f);
		const glm::vec3 relative = p.position - first;
		const float along = glm::dot (relative, direction);
		const glm::vec3 offset = relative - along * direction;
		const float fraction = apply (length != 0.0f ? along / length : 0.0f, value.x);
		p.position = (fraction * length) * direction + offset + first;
		break;
	    }
	case ParticleRemapValue::Color:
	    p.color = applyVector (p.color, value, true);
	    break;
	case ParticleRemapValue::Position:
	    p.position = applyVector (p.position, value, true);
	    break;
	case ParticleRemapValue::Velocity:
	    p.velocity = applyVector (p.velocity, value, true);
	    break;
	case ParticleRemapValue::ControlPoint:
	    {
		// written per particle, the last one wins
		auto& point = controlPoints[remap.outputControlPoint0];
		point.position = applyVector (point.position, value, false);
		break;
	    }
	case ParticleRemapValue::DeltaToControlPoint:
	    {
		const glm::vec3 point = controlPoints[remap.outputControlPoint0].position;
		p.position = point - applyVector (point - p.position, value, false);
		break;
	    }
	case ParticleRemapValue::DirectionToControlPoint:
	    {
		const glm::vec3 point = controlPoints[remap.outputControlPoint0].position;
		const glm::vec3 delta = point - p.position;
		const float distance = glm::length (delta);
		const glm::vec3 direction
		    = applyVector (distance > 0.0f ? delta / distance : glm::vec3 (0.0f), value, false);
		const float length = glm::length (direction);
		p.position = point - (length > 0.0f ? direction / length : glm::vec3 (0.0f)) * distance;
		break;
	    }
	default:
	    break;
    }
}
}

OperatorFunc CParticle::createRemapValueOperator (const RemapValueOperator& op) {
    const ParticleRemap remap = withUsefulOctaves (op.remap);
    const BlendWindow blend = makeBlendWindow (op.blend);
    const glm::vec3 inputRange = remapRange (remap.inputRangeMin, remap.inputRangeMax);
    const glm::vec3 outputRange = remap.outputRangeMax - remap.outputRangeMin;
    const float fbmAmplitude = hashedNoiseFbmNormalizer (remap.transformOctaves);

    // WE restores alpha or color when a remap writes them (system flags 0x10/8)
    if (remap.output == ParticleRemapValue::Opacity) {
	m_resetAlphaFromBase = true;
    } else if (remap.output == ParticleRemapValue::Color) {
	m_resetColorFromBase = true;
    }
    if (remap.transform == ParticleRemapTransform::SimplexNoise
	|| remap.transform == ParticleRemapTransform::FbmNoise) {
	m_usesParticleSeed = true;
    }

    // WE's operator type 19 and its blended variant 39, which moves every value only part of the way
    return
	[this, remap, blend, inputRange, outputRange, fbmAmplitude] (
	    std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float, float
	) {
	    if (remap.input == ParticleRemapValue::Unknown || remap.output == ParticleRemapValue::Unknown) {
		return;
	    }

	    const bool vectorInput = remapIsVector (remap.input);
	    const bool vectorOutput = remapIsVector (remap.output);

	    for (uint32_t i = 0; i < count; i++) {
		auto& p = particles[i];

		const glm::vec3 value = remappedValue (
		    remap, remapOperatorInput (remap, p), p, inputRange, outputRange, fbmAmplitude, vectorInput,
		    vectorOutput
		);

		writeRemapped (p, remap, blend, value, m_controlPoints, m_hasAngularVelocity);
	    }
	};
}

OperatorFunc CParticle::createCapVelocityOperator (const CapVelocityOperator& op) {
    DynamicValue* maxSpeedValue = op.maxSpeed ? op.maxSpeed->value.get () : nullptr;
    const BlendWindow blend = makeBlendWindow (op.blend);

    // WE's operator type 18 and its blended variant 38, maxspeed defaults
    return [this, maxSpeedValue, blend] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float,
	       float
	   ) {
	const float maxSpeed = maxSpeedValue != nullptr ? maxSpeedValue->getFloat ()
							: (getScene ().getCamera ().isPerspective () ? 1.0f : 100.0f);

	for (uint32_t i = 0; i < count; i++) {
	    auto& p = particles[i];
	    const float speed = glm::length (p.velocity);
	    if (speed == 0.0f) {
		continue;
	    }
	    const float ratio = maxSpeed / speed;
	    p.velocity *= blend.active ? std::min (0.0f, ratio - 1.0f) * blendWeight (blend, p) + 1.0f
				       : std::min (1.0f, ratio);
	}
    };
}

namespace {
struct BoidsParams {
    float separationThreshold;
    float neighborThreshold;
    float maxSpeed;
    float separationFactor;
    float alignmentFactor;
    float cohesionFactor;
    uint32_t flags;
};

// the velocity of the particle in a lane of a block after one step: pushed off the ones that are too near, turned
// towards the ones that are near enough, pulled to their middle; the neighbor blocks and lanes are compared the way
// the engine's four wide passes do
glm::vec3 boidVelocity (
    const ParticleInstance& self, const std::vector<ParticleInstance*>& slots, const std::vector<uint8_t>& alive,
    uint32_t block, int lane, uint32_t blocks, uint32_t stride, uint32_t frame, const BoidsParams& params
) {
    // the lane a neighbor block is compared on in each of the four passes (_mm_shuffle_ps 0, 147, 78, 57)
    static constexpr int lanes[4][4] = { { 0, 1, 2, 3 }, { 3, 0, 1, 2 }, { 2, 3, 0, 1 }, { 1, 2, 3, 0 } };
    float separationCount = 0.0f;
    float neighborCount = 0.0f;
    glm::vec3 separation (0.0f);
    glm::vec3 velocitySum (0.0f);
    glm::vec3 positionSum (0.0f);

    for (uint32_t other = (block * 4 + frame) % stride; other < blocks; other += stride) {
	// WE's alive mask (lifetime != 0) is taken from the neighbor block unshuffled, so it belongs to this lane's
	// slot there, not to the shuffled neighbor it gets applied to
	if (!alive[other * 4 + lane]) {
	    continue;
	}
	for (const auto& pass : lanes) {
	    const ParticleInstance* neighbor = slots[other * 4 + pass[lane]];
	    if (neighbor == nullptr) {
		continue;
	    }
	    const glm::vec3 delta = self.position - neighbor->position;
	    const float distanceSquared = glm::dot (delta, delta);
	    const float distance = std::sqrt (distanceSquared);

	    if (distanceSquared != 0.0f && distance < params.separationThreshold) {
		separationCount += 1.0f;
		separation += (params.separationThreshold / distance - 1.0f) * delta;
	    }
	    if (distance < params.neighborThreshold) {
		neighborCount += 1.0f;
		velocitySum += neighbor->velocity;
		positionSum += neighbor->position;
	    }
	}
    }

    const float separationWeight = separationCount != 0.0f ? params.separationFactor / separationCount : 0.0f;
    const float average = neighborCount != 0.0f ? 1.0f / neighborCount : 0.0f;
    const float alignment = neighborCount != 0.0f ? params.alignmentFactor : 0.0f;
    const float cohesion = neighborCount != 0.0f ? params.cohesionFactor : 0.0f;
    const glm::vec3 change = ((average * velocitySum - self.velocity) * alignment + separationWeight * separation)
	+ (average * positionSum - self.position) * cohesion;

    glm::vec3 velocity = self.velocity + change;
    if ((params.flags & 1) != 0) {
	const float speedSquared = glm::dot (velocity, velocity);
	if (std::max (glm::dot (self.velocity, self.velocity), params.maxSpeed * params.maxSpeed) < speedSquared) {
	    velocity *= params.maxSpeed / std::sqrt (speedSquared);
	}
    }

    return velocity;
}
}

OperatorFunc CParticle::createBoidsOperator (const BoidsOperator& op) {
    DynamicValue* separationThresholdValue = op.separationThreshold ? op.separationThreshold->value.get () : nullptr;
    DynamicValue* neighborThresholdValue = op.neighborThreshold ? op.neighborThreshold->value.get () : nullptr;
    DynamicValue* maxSpeedValue = op.maxSpeed ? op.maxSpeed->value.get () : nullptr;
    DynamicValue* separationFactorValue = op.separationFactor->value.get ();
    DynamicValue* alignmentFactorValue = op.alignmentFactor->value.get ();
    DynamicValue* cohesionFactorValue = op.cohesionFactor->value.get ();
    const uint32_t flags = op.flags;

    // defaults. The engine walks its pool four slots at a time and only
    // every stride-th block of them (and of their neighbors) per frame, rotating with the frame count, the forces
    // grow by the stride to make up for it
    return [this, separationThresholdValue, neighborThresholdValue, maxSpeedValue, separationFactorValue,
	    alignmentFactorValue, cohesionFactorValue, flags] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float,
	       float dt
	   ) {
	const bool flat = !getScene ().getCamera ().isPerspective ();

	// every pool slot below the high water mark takes part, a dead one with its last state (m_ghosts)
	const uint32_t blocks = (m_slotExtent + 3) / 4;
	auto& slots = m_boidSlots;
	auto& alive = m_boidAlive;
	slots.assign (static_cast<size_t> (blocks) * 4, nullptr);
	alive.assign (slots.size (), 0);
	for (uint32_t i = 0; i < count; i++) {
	    if (particles[i].slot < slots.size ()) {
		slots[particles[i].slot] = &particles[i];
		alive[particles[i].slot] = 1;
	    }
	}
	for (uint32_t slot = 0; slot < slots.size () && slot < m_ghostUsed.size (); slot++) {
	    if (slots[slot] == nullptr && m_ghostUsed[slot]) {
		slots[slot] = &m_ghosts[slot];
	    }
	}

	const uint32_t stride = m_slotExtent / 200 + 1;
	const float scaledDt = frameScaledDelta (dt);
	const BoidsParams params {
	    separationThresholdValue != nullptr ? separationThresholdValue->getFloat () : (flat ? 20.0f : 0.02f),
	    neighborThresholdValue != nullptr ? neighborThresholdValue->getFloat () : (flat ? 50.0f : 0.2f),
	    maxSpeedValue != nullptr ? maxSpeedValue->getFloat () : (flat ? 500.0f : 1.0f),
	    static_cast<float> (stride) * separationFactorValue->getFloat () * scaledDt,
	    static_cast<float> (stride) * alignmentFactorValue->getFloat () * scaledDt,
	    static_cast<float> (stride) * cohesionFactorValue->getFloat () * scaledDt,
	    flags,
	};
	const uint32_t frame = getScene ().getFrameCounter ();

	for (uint32_t block = frame % stride; block < blocks; block += stride) {
	    glm::vec3 results[4];

	    for (int lane = 0; lane < 4; lane++) {
		const ParticleInstance* self = slots[block * 4 + lane];
		if (self != nullptr) {
		    results[lane] = boidVelocity (*self, slots, alive, block, lane, blocks, stride, frame, params);
		}
	    }

	    for (int lane = 0; lane < 4; lane++) {
		if (ParticleInstance* target = slots[block * 4 + lane]) {
		    target->velocity = results[lane];
		}
	    }
	}
    };
}

OperatorFunc
CParticle::createMaintainDistanceToControlPointOperator (const MaintainDistanceToControlPointOperator& op) {
    const int controlPoint = op.controlPoint;
    DynamicValue* distanceValue = op.distance ? op.distance->value.get () : nullptr;
    DynamicValue* strengthValue = op.variableStrength->value.get ();
    const BlendWindow blend = makeBlendWindow (op.blend);

    // WE's operator type 11 and its blended variant 33, distance defaults
    return [this, controlPoint, distanceValue, strengthValue, blend] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>& points,
	       float, float dt
	   ) {
	const auto& point = points[controlPoint];
	const float distance = distanceValue != nullptr ? distanceValue->getFloat ()
							: (getScene ().getCamera ().isPerspective () ? 1.0f : 200.0f);
	const float variableStrength = strengthValue->getFloat ();
	const float strength = variableStrength == 0.0f ? 1.0f : std::clamp (variableStrength * dt, 0.0f, 1.0f);
	const glm::mat3 toPoint = glm::inverse (point.orientation);

	for (uint32_t i = 0; i < count; i++) {
	    auto& p = particles[i];
	    const glm::vec3 moved = p.position + point.movement;
	    const glm::vec3 offset = moved - point.position;
	    const float length = glm::length (toPoint * offset);
	    if (length == 0.0f) {
		p.position = moved;
		continue;
	    }
	    float pull = (distance / length - 1.0f) * strength;
	    pull *= blendWeight (blend, p);
	    p.position = pull * offset + moved;
	}
    };
}

OperatorFunc
CParticle::createMaintainDistanceBetweenControlPointsOperator (const MaintainDistanceBetweenControlPointsOperator& op) {
    const int start = op.controlPointStart;
    const int end = op.controlPointEnd;
    const BlendWindow blend = makeBlendWindow (op.blend);

    // WE's operator type 12 and its blended variant 34: whatever lay along the line between the two control points
    // last frame is moved to the same share of the line now
    return [start, end, blend] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>& points,
	       float, float
	   ) {
	const glm::vec3 first = points[start].position;
	const glm::vec3 previousFirst = first - points[start].movement;
	const glm::vec3 previousLast = points[end].position - points[end].movement;
	const glm::vec3 line = points[end].position - first;
	const glm::vec3 previousLine = previousLast - previousFirst;
	const float lengthSquared = glm::dot (line, line);
	const float previousLengthSquared = glm::dot (previousLine, previousLine);
	if (lengthSquared <= 1.4210855e-14f || previousLengthSquared <= 1.4210855e-14f) {
	    return;
	}

	const float length = std::sqrt (lengthSquared);
	const float previousLength = std::sqrt (previousLengthSquared);
	const glm::vec3 direction = line / length;
	const glm::vec3 previousDirection = previousLine / previousLength;
	const glm::vec3 shift = first - previousFirst;

	for (uint32_t i = 0; i < count; i++) {
	    auto& p = particles[i];
	    const float along = glm::dot (p.position - previousFirst, previousDirection);
	    const float scaled = std::clamp (along / previousLength, 0.0f, 1.0f) * length;
	    glm::vec3 change = (scaled * direction - along * previousDirection) + shift;
	    change *= blendWeight (blend, p);
	    p.position += change;
	}
    };
}

OperatorFunc
CParticle::createReduceMovementNearControlPointOperator (const ReduceMovementNearControlPointOperator& op) {
    const int controlPoint = op.controlPoint;
    DynamicValue* innerValue = op.distanceInner ? op.distanceInner->value.get () : nullptr;
    DynamicValue* outerValue = op.distanceOuter ? op.distanceOuter->value.get () : nullptr;
    DynamicValue* reductionInnerValue = op.reductionInner->value.get ();
    DynamicValue* reductionOuterValue = op.reductionOuter->value.get ();
    const BlendWindow blend = makeBlendWindow (op.blend);

    // WE's operator type 13 and its blended variant 35, distance defaults
    return [this, controlPoint, innerValue, outerValue, reductionInnerValue, reductionOuterValue, blend] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>& points,
	       float, float dt
	   ) {
	const bool flat = !getScene ().getCamera ().isPerspective ();
	const float inner = innerValue != nullptr ? innerValue->getFloat () : (flat ? 100.0f : 0.5f);
	const float outer = outerValue != nullptr ? outerValue->getFloat () : (flat ? 350.0f : 1.0f);
	const float reductionInner = reductionInnerValue->getFloat ();
	const float reductionOuter = reductionOuterValue->getFloat ();
	const float distanceScale = inner == outer ? 1.0f : 1.0f / (outer - inner);
	const float reductionRange = reductionInner == reductionOuter ? 1.0f : reductionOuter - reductionInner;
	const glm::vec3 center = points[controlPoint].position;

	for (uint32_t i = 0; i < count; i++) {
	    auto& p = particles[i];
	    const float distance = glm::length (p.position - center);
	    const float share = std::clamp ((distance - inner) * distanceScale, 0.0f, 1.0f);
	    float reduction = std::clamp ((share * reductionRange + reductionInner) * dt, 0.0f, 1.0f);
	    reduction *= blendWeight (blend, p);
	    p.velocity *= 1.0f - reduction;
	}
    };
}

namespace {
/** a capsule along the largest extent, as thick as the second largest */
void capsuleShape (const glm::vec3& extents, glm::vec3& axis, float& halfLength, glm::vec3& radius) {
    if (glm::dot (extents, extents) < 0.0099999998f) {
	axis = glm::vec3 (0.0f, 1.0f, 0.0f);
	halfLength = 0.0f;
	radius = glm::vec3 (0.0f);
	return;
    }

    float smallX = extents.x;
    float smallY = extents.y;
    float z = extents.z;
    float largeX, largeY;
    if (smallY * smallY <= smallX * smallX) {
	largeX = extents.x;
	largeY = 0.0f;
	smallX = 0.0f;
    } else {
	largeY = extents.y;
	largeX = 0.0f;
	smallY = 0.0f;
    }

    float secondX, secondZ, axisY;
    if (z * z <= largeX * largeX + largeY * largeY) {
	secondZ = extents.z;
	axisY = largeY;
	z = 0.0f;
	largeY = 0.0f;
	secondX = 0.0f;
    } else {
	secondX = largeX;
	secondZ = 0.0f;
	largeX = 0.0f;
	axisY = 0.0f;
    }

    if (secondX * secondX + largeY * largeY + secondZ * secondZ <= smallX * smallX + smallY * smallY) {
	secondZ = 0.0f;
	largeY = smallY;
	secondX = smallX;
    }

    const float length = largeX + axisY + z;
    axis = glm::vec3 (largeX, axisY, z) / length;
    halfLength = length - (largeY + secondX + secondZ);
    radius = glm::vec3 (secondX, largeY, secondZ);
}
}

glm::mat4 CParticle::worldToParticles () const { return m_worldSpace ? glm::mat4 (1.0f) : glm::inverse (m_frame); }

const CObject* CParticle::componentDependency (const char* type, int index) const {
    // the record naming the index-th component of that type
    for (const auto& cur : this->root ().m_particle.componentDependencies) {
	if (cur.type == type && cur.index == index) {
	    return getScene ().getObject (cur.id);
	}
    }
    return nullptr;
}

// the clock's fraction of the day, read once for a frame of the scene (a particle asks for it on its own spawn and
// every step, the local time is not cheap)
float CParticle::dayFraction () const {
    const uint32_t frame = getScene ().getFrameCounter ();

    if (m_dayFractionFrame != frame) {
	m_dayFractionFrame = frame;
	m_dayFraction = WallpaperEngine::Application::localDayFraction ();
    }

    return m_dayFraction;
}

std::vector<SphereCollision::Capsule> CParticle::collisionCapsules (int index) const {
    const CObject* target = this->componentDependency ("collisionmodel", index);
    if (target == nullptr) {
	return {};
    }

    // capsule frames are in WE's world
    const glm::mat4 toParticles = this->worldToParticles ();

    std::vector<SphereCollision::Capsule> capsules;
    const auto add = [&capsules, &toParticles] (const glm::mat4& frame, const glm::vec3& extents) {
	glm::vec3 axis, radius;
	float halfLength;
	capsuleShape (extents, axis, halfLength, radius);

	const glm::mat4 matrix = toParticles * frame;
	const glm::vec3 start = glm::vec3 (matrix * glm::vec4 (-halfLength * axis, 1.0f));
	const glm::vec3 end = glm::vec3 (matrix * glm::vec4 (halfLength * axis, 1.0f));
	const glm::vec3 direction = glm::mat3 (matrix) * axis;
	if (glm::dot (direction, direction) <= 0.0f) {
	    return;
	}
	capsules.push_back (
	    { .start = start,
	      .direction = glm::normalize (direction),
	      .length = glm::distance (start, end),
	      .radius = glm::length (glm::mat3 (matrix) * radius) }
	);
    };

    // puppets: a capsule per bone in bone space, following the pose
    if (target->is<CImage> ()) {
	const auto* image = target->as<CImage> ();
	if (!image->hasPuppetPose ()) {
	    return {};
	}
	const auto& bones = image->getPuppetBones ();
	for (int bone = 0; bone < static_cast<int> (bones.size ()); bone++) {
	    if (bones[bone].hasCapsule) {
		add (image->getPuppetBoneTransform (bone) * bones[bone].capsule, bones[bone].capsuleExtents);
	    }
	}
	return capsules;
    }

    // models: the same, one around the bounds (half their size on each axis) without bone boxes
    if (target->is<CMesh> ()) {
	const auto* mesh = target->as<CMesh> ();
	if (mesh->getRig ().hasModelBoxes ()) {
	    for (const auto& box : mesh->getRig ().modelBoxes (getScene ().objectWorldMatrix (mesh->getMesh ()))) {
		add (box.frame, box.extents);
	    }
	    return capsules;
	}
	const glm::vec3& low = mesh->getBoundsMin ();
	const glm::vec3& high = mesh->getBoundsMax ();
	if (!(high.x > low.x)) {
	    return {};
	}
	const glm::vec3 extents = (high - low) * 0.5f;
	add (
	    getScene ().objectWorldMatrix (mesh->getMesh ()) * glm::translate (glm::mat4 (1.0f), low + extents), extents
	);
    }

    return capsules;
}

namespace {
SphereCollision::Body bodyOf (const ParticleInstance& p) {
    return { .position = p.position, .velocity = p.velocity, .radius = std::fabs (p.size) * 0.5f };
}

void moveTo (ParticleInstance& p, const SphereCollision::Body& body) {
    p.position = body.position;
    p.velocity = body.velocity;

    if (body.dead) {
	p.age = p.lifetime;
    }
}
}

OperatorFunc CParticle::createCollisionModelOperator (const CollisionOperator& op) {
    const int index = m_collisionModels++;
    const ParticleCollisionBehavior behavior = op.behavior;
    DynamicValue* bounceValue = op.bounceFactor->value.get ();

    // bounce, slide, stop and delete behaviors: of the capsules a particle is inside the last one counts (the deepest
    // with flag 4), it is pushed out along the line from the capsule's segment. Unlike the other shapes flag 2 doesn't
    // stop the spin
    return
	[this, index, behavior, bounceValue, sized = (op.flags & 4) != 0] (
	    std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float, float
	) {
	    const std::vector<SphereCollision::Capsule> capsules = this->collisionCapsules (index);
	    if (capsules.empty ()) {
		return;
	    }
	    const float bounce = -1.0f - bounceValue->getFloat ();
	    // past 10000 particles only every n-th group of four takes its turn in a frame
	    const uint32_t turns = count / 10000 + 1;
	    const uint32_t turn = getScene ().getFrameCounter () % turns;

	    for (uint32_t i = 0; i < count; i++) {
		if (i / 4 % turns != turn) {
		    continue;
		}

		auto& p = particles[i];

		if (sized) {
		    std::optional<SphereCollision::Contact> contact;
		    SphereCollision::Body body = bodyOf (p);

		    for (const auto& capsule : capsules) {
			SphereCollision::touchCapsule (body, capsule, contact);
		    }
		    if (contact.has_value ()) {
			SphereCollision::respond (body, *contact, behavior, bounce);
			moveTo (p, body);
		    }
		    continue;
		}

		bool hit = false;
		glm::vec3 normal (0.0f);
		float depth = 0.0f;

		for (const auto& capsule : capsules) {
		    const float along
			= std::clamp (glm::dot (p.position - capsule.start, capsule.direction), 0.0f, capsule.length);
		    const glm::vec3 offset = p.position - (capsule.start + along * capsule.direction);
		    const float distanceSquared = glm::dot (offset, offset);
		    // on the segment itself the engine's normal would be NaN
		    if (distanceSquared < capsule.radius * capsule.radius && distanceSquared > 0.0f) {
			const float distance = std::sqrt (distanceSquared);
			hit = true;
			normal = offset / distance;
			depth = distance - capsule.radius;
		    }
		}

		if (!hit) {
		    continue;
		}
		if (behavior == ParticleCollisionBehavior::Delete) {
		    p.age = p.lifetime;
		    continue;
		}
		p.position -= depth * normal;
		const float velocity = glm::dot (p.velocity, normal);
		switch (behavior) {
		    case ParticleCollisionBehavior::Bounce:
			p.velocity += (velocity * bounce) * normal;
			break;
		    case ParticleCollisionBehavior::Slide:
			p.velocity -= velocity * normal;
			break;
		    default:
			p.velocity = glm::vec3 (0.0f);
			break;
		}
	    }
	};
}

namespace {
struct CollisionValues {
    DynamicValue* plane;
    DynamicValue* distance;
    DynamicValue* origin;
    DynamicValue* radius;
    DynamicValue* forward;
    DynamicValue* size;
};

struct CollisionSetup {
    const CollisionValues& values;
    bool flat;
    bool followPoint;
    const ControlPointData& point;
};

// pushes the particle back by depth along the normal, then the velocity rule, flag 2 also stops the spin
void collideParticle (
    ParticleCollisionBehavior behavior, float bounce, uint32_t flags, ParticleInstance& p, const glm::vec3& normal,
    float depth
) {
    if (behavior == ParticleCollisionBehavior::Delete) {
	p.age = p.lifetime;
    } else {
	p.position -= depth * normal;
	const float along = glm::dot (p.velocity, normal);
	switch (behavior) {
	    case ParticleCollisionBehavior::Bounce:
		p.velocity += (along * bounce) * normal;
		break;
	    case ParticleCollisionBehavior::Slide:
		p.velocity -= along * normal;
		break;
	    default:
		p.velocity = glm::vec3 (0.0f);
		break;
	}
    }
    if ((flags & 2) != 0) {
	p.angularVelocity = glm::vec3 (0.0f);
    }
}

std::pair<glm::vec3, float> planeOf (const CollisionSetup& setup) {
    glm::vec3 normal = glm::normalize (setup.values.plane->getVec3 ());
    float distance
	= setup.values.distance != nullptr ? setup.values.distance->getFloat () : (setup.flat ? -150.0f : 0.0f);
    if (setup.followPoint) {
	normal = setup.point.orientation * normal;
	distance = glm::dot (normal, setup.point.position);
    }
    return { normal, distance };
}

template <typename Collide>
void collideWithPlane (
    const CollisionSetup& setup, std::vector<ParticleInstance>& particles, uint32_t count, const Collide& collide
) {
    const auto [normal, distance] = planeOf (setup);
    for (uint32_t i = 0; i < count; i++) {
	const float along = glm::dot (particles[i].position, normal);
	if (along < distance) {
	    collide (particles[i], normal, along - distance);
	}
    }
}

std::pair<glm::vec3, float> sphereOf (const CollisionSetup& setup) {
    glm::vec3 center = setup.values.origin != nullptr
	? setup.values.origin->getVec3 ()
	: (setup.flat ? glm::vec3 (0.0f, -200.0f, 0.0f) : glm::vec3 (0.0f));
    const float radius
	= setup.values.radius != nullptr ? setup.values.radius->getFloat () : (setup.flat ? 50.0f : 1.0f);
    if (setup.followPoint) {
	center = setup.point.position;
    }
    return { center, radius };
}

template <typename Collide>
void collideWithSphere (
    const CollisionSetup& setup, std::vector<ParticleInstance>& particles, uint32_t count, const Collide& collide
) {
    const auto [center, radius] = sphereOf (setup);
    for (uint32_t i = 0; i < count; i++) {
	const glm::vec3 offset = particles[i].position - center;
	const float distanceSquared = glm::dot (offset, offset);
	// at the very center the engine's normal would be NaN
	if (distanceSquared < radius * radius && distanceSquared > 0.0f) {
	    const float distance = std::sqrt (distanceSquared);
	    collide (particles[i], offset / distance, distance - radius);
	}
    }
}

struct QuadFrame {
    glm::vec3 origin;
    glm::vec3 normal;
    glm::vec3 right;
    glm::vec3 up;
    glm::vec2 halfSize;
};

QuadFrame quadOf (const CollisionSetup& setup) {
    glm::vec3 origin = setup.values.origin != nullptr
	? setup.values.origin->getVec3 ()
	: (setup.flat ? glm::vec3 (0.0f, -150.0f, 0.0f) : glm::vec3 (0.0f));
    const glm::vec2 halfSize = (setup.values.size != nullptr ? setup.values.size->getVec2 ()
							     : (setup.flat ? glm::vec2 (200.0f) : glm::vec2 (1.0f)))
	* 0.5f;
    glm::vec3 normal = glm::normalize (setup.values.plane->getVec3 ());
    const glm::vec3 forward = glm::normalize (setup.values.forward->getVec3 ());
    glm::vec3 right = glm::normalize (glm::cross (normal, forward));
    glm::vec3 up = glm::normalize (glm::cross (right, normal));
    if (setup.followPoint) {
	origin = setup.point.position;
	normal = setup.point.orientation * normal;
	up = setup.point.orientation * up;
	right = setup.point.orientation * right;
    }
    return { origin, normal, right, up, halfSize };
}

template <typename Collide>
void collideWithQuad (
    const CollisionSetup& setup, std::vector<ParticleInstance>& particles, uint32_t count, const Collide& collide
) {
    const auto [origin, normal, right, up, halfSize] = quadOf (setup);
    // only particles crossing it from the front during this frame hit it
    for (uint32_t i = 0; i < count; i++) {
	auto& p = particles[i];
	const glm::vec3 offset = p.position - origin;
	const float along = glm::dot (offset, normal);
	if (glm::dot (p.previousPosition - origin, normal) > 0.0f && along <= 0.0f
	    && std::fabs (glm::dot (offset, up)) < halfSize.y && std::fabs (glm::dot (offset, right)) < halfSize.x) {
	    collide (p, normal, along * 1.05f);
	}
    }
}

// the scene's ortho size (0 for automatic/perspective) as a box from (0, 0), in the system's space (toLocal is the
// way there when the system is not in world space)
template <typename Collide>
void collideWithBounds (
    float width, float height, const glm::mat4* toLocal, std::vector<ParticleInstance>& particles, uint32_t count,
    const Collide& collide
) {
    glm::vec3 low (0.0f);
    glm::vec3 high (width, height, 0.0f);
    glm::vec3 normals[4] = { { 1, 0, 0 }, { 0, 1, 0 }, { -1, 0, 0 }, { 0, -1, 0 } };
    if (toLocal != nullptr) {
	for (auto& normal : normals) {
	    normal = glm::mat3 (*toLocal) * normal;
	}
	low = glm::vec3 (*toLocal * glm::vec4 (low, 1.0f));
	high = glm::vec3 (*toLocal * glm::vec4 (high, 1.0f));
    }
    const float distances[4] = { glm::dot (low, normals[0]), glm::dot (low, normals[1]), glm::dot (high, normals[2]),
				 glm::dot (high, normals[3]) };

    // the last side the particle is outside of is the one it hits
    for (uint32_t i = 0; i < count; i++) {
	auto& p = particles[i];
	int side = -1;
	for (int s = 0; s < 4; s++) {
	    if (glm::dot (p.position, normals[s]) < distances[s]) {
		side = s;
	    }
	}
	if (side >= 0) {
	    collide (p, normals[side], glm::dot (p.position, normals[side]) - distances[side]);
	}
    }
}
}

namespace {
// WE 2.9's flag 4: the particles collide with their size
void collideSized (
    const ParticleCollisionShape shape, const CollisionSetup& setup, const SphereCollision::Bounds& bounds,
    std::vector<ParticleInstance>& particles, const uint32_t count, const ParticleCollisionBehavior behavior,
    const float bounce, const uint32_t flags
) {
    std::optional<SphereCollision::Plane> plane;
    std::optional<std::array<glm::vec3, 4>> quad;
    std::pair<glm::vec3, float> sphere;

    if (shape == ParticleCollisionShape::Plane) {
	const auto [normal, distance] = planeOf (setup);
	plane = SphereCollision::Plane::from (normal, distance);
    } else if (shape == ParticleCollisionShape::Sphere) {
	sphere = sphereOf (setup);
    } else if (shape == ParticleCollisionShape::Quad) {
	const auto [origin, normal, right, up, halfSize] = quadOf (setup);
	quad = SphereCollision::quad (origin, normal, right, up, halfSize);
    }

    for (uint32_t i = 0; i < count; i++) {
	auto& p = particles[i];
	SphereCollision::Body body = bodyOf (p);

	if (shape == ParticleCollisionShape::Bounds) {
	    bounds.collide (body, behavior, bounce);
	    moveTo (p, body);
	    continue;
	}

	bool hit = false;

	if (quad.has_value ()) {
	    const glm::vec3& start = p.previousPosition;

	    if (const auto swept = ParticleMeshCollision::sweepSphere (*quad, start, p.position - start, body.radius);
		swept.has_value ()) {
		SphereCollision::respond (body, start, *swept, glm::mat3 (1.0f), behavior, bounce);
		hit = true;
	    }
	} else if (
	    const auto contact = plane.has_value () ? SphereCollision::touch (body, *plane)
		: shape == ParticleCollisionShape::Sphere
		? SphereCollision::touchSphere (body, sphere.first, sphere.second)
		: std::nullopt;
	    contact.has_value ()
	) {
	    SphereCollision::respond (body, *contact, behavior, bounce);
	    hit = true;
	}

	if (hit) {
	    moveTo (p, body);
	    if ((flags & 2) != 0) {
		p.angularVelocity = glm::vec3 (0.0f);
	    }
	}
    }
}
}

OperatorFunc CParticle::createStaticCollisionOperator (const CollisionOperator& op) {
    const int index = m_staticCollisionModels++;
    const ParticleCollisionBehavior behavior = op.behavior;
    const uint32_t flags = op.flags;
    const float precision = op.precision;
    DynamicValue* bounceValue = op.bounceFactor->value.get ();
    m_tracksPreviousPosition = true;

    // WE 2.9 (operator 28): each particle's step since it was last tested, in the model's space, against the model's
    // triangles. Without a precision every particle every frame from where the frame started; with one a slice of the
    // particles per frame (groups of four, at most 32 groups) so each is tested once in that many seconds, from where
    // its last test left it
    return [this, index, behavior, flags, precision, bounceValue, phase = 0.0f] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>&, float,
	       float dt
	   ) mutable {
	const CObject* target = this->componentDependency ("collisionmodelstatic", index);

	if (target == nullptr || !target->is<CMesh> () || count == 0) {
	    return;
	}

	const auto* mesh = target->as<CMesh> ();
	const ParticleMeshCollision& collision = mesh->staticCollision ();

	if (collision.size () == 0) {
	    return;
	}

	const bool sliced = precision > 0.0f;
	ParticleCollisionSlice slice;

	if (sliced) {
	    if (!(dt > 0.0f)) {
		return;
	    }

	    slice = ParticleCollisionSlice::next (phase, dt, precision, m_maxParticles);

	    // a frame without a slice still tests what a cursor attract moved
	    if (slice.period != 0 && slice.length == 0 && !this->anyAttractMoved ()) {
		return;
	    }
	}

	const glm::mat4 toModel = glm::inverse (getScene ().objectWorldMatrix (mesh->getMesh ()))
	    * glm::inverse (this->worldToParticles ());
	const ParticleMeshCollision::ModelSpace space (toModel);
	const glm::mat3 normalToParticles = glm::transpose (glm::mat3 (toModel));
	// WE pushes the particle back in the world: along P^-1 P^-T n for a normal n in the particles' space
	const glm::mat3 fromWorld (this->worldToParticles ());
	const glm::mat3 metric = fromWorld * glm::transpose (fromWorld);
	const bool mirrored = glm::determinant (glm::mat3 (toModel)) < 0.0f;
	const float bounce = -1.0f - bounceValue->getFloat ();

	for (uint32_t i = 0; i < count; i++) {
	    // outside the slice only what a cursor attract moved this frame (`sub_140233F30`'s second pass)
	    if (!slice.tests (i, this->attractMoved (i))) {
		continue;
	    }

	    auto& p = particles[i];
	    const glm::vec3 start = sliced ? p.checkedPosition : p.previousPosition;
	    const glm::vec3 step = p.position - start;

	    SphereCollision::Body body = bodyOf (p);
	    std::optional<ParticleMeshCollision::SphereHit> hit;

	    if ((flags & 4) != 0) {
		hit = collision.sweepSphere (start, step, body.radius, space);
	    } else if (
		const auto point = collision.intersect (
		    glm::vec3 (toModel * glm::vec4 (start, 1.0f)), glm::mat3 (toModel) * step, mirrored
		);
		point.has_value ()
	    ) {
		hit = { .t = point->t, .depth = 0.0f, .normal = normalToParticles * point->normal };
	    }

	    if (hit.has_value ()) {
		SphereCollision::respond (body, start, *hit, metric, behavior, bounce);
		moveTo (p, body);

		if ((flags & 2) != 0) {
		    p.angularVelocity = glm::vec3 (0.0f);
		}
	    }

	    p.checkedPosition = p.position;
	}
    };
}

bool CParticle::attractMoved (const uint32_t index) const {
    return m_markAttractMoves && m_attractMarkTime == g_Time && index / 4 < m_attractMoved.size ()
	&& (m_attractMoved[index / 4] & (1u << (index % 4))) != 0;
}

bool CParticle::anyAttractMoved () const {
    return m_markAttractMoves && m_attractMarkTime == g_Time
	&& std::any_of (m_attractMoved.begin (), m_attractMoved.end (), [] (const uint8_t bits) { return bits != 0; });
}

OperatorFunc CParticle::createCollisionOperator (const CollisionOperator& op) {
    if (op.shape == ParticleCollisionShape::Model) {
	return this->createCollisionModelOperator (op);
    }
    if (op.shape == ParticleCollisionShape::StaticModel) {
	return this->createStaticCollisionOperator (op);
    }
    // WE does nothing, collisionbox only exists in the file format
    if (op.shape == ParticleCollisionShape::Box) {
	return nullptr;
    }
    if (op.shape == ParticleCollisionShape::Quad) {
	m_tracksPreviousPosition = true;
    }

    const ParticleCollisionShape shape = op.shape;
    const ParticleCollisionBehavior behavior = op.behavior;
    const uint32_t flags = op.flags;
    const int controlPoint = op.controlPoint;
    DynamicValue* bounceValue = op.bounceFactor->value.get ();
    const CollisionValues values {
	.plane = op.plane->value.get (),
	.distance = op.distance ? op.distance->value.get () : nullptr,
	.origin = op.origin ? op.origin->value.get () : nullptr,
	.radius = op.radius ? op.radius->value.get () : nullptr,
	.forward = op.forward->value.get (),
	.size = op.size ? op.size->value.get () : nullptr,
    };

    // WE, 24 and 25 with the per behavior workers, defaults
    return [this, shape, behavior, flags, controlPoint, bounceValue, values] (
	       std::vector<ParticleInstance>& particles, uint32_t count, const std::vector<ControlPointData>& points,
	       float, float
	   ) {
	const bool flat = !getScene ().getCamera ().isPerspective ();
	const float bounce = -1.0f - bounceValue->getFloat ();
	const bool followPoint = (flags & 1) != 0;
	const auto& point = points[controlPoint];
	const CollisionSetup setup { values, flat, followPoint, point };
	const auto collide = [behavior, bounce, flags] (ParticleInstance& p, const glm::vec3& normal, float depth) {
	    collideParticle (behavior, bounce, flags, p, normal, depth);
	};

	if ((flags & 4) != 0) {
	    const auto& projection = getScene ().getScene ().camera.projection;
	    const SphereCollision::Bounds bounds (
		{ projection.width, projection.height }, m_worldSpace ? glm::mat4 (1.0f) : m_frame
	    );
	    collideSized (shape, setup, bounds, particles, count, behavior, bounce, flags);
	    return;
	}

	switch (shape) {
	    case ParticleCollisionShape::Plane:
		collideWithPlane (setup, particles, count, collide);
		break;
	    case ParticleCollisionShape::Sphere:
		collideWithSphere (setup, particles, count, collide);
		break;
	    case ParticleCollisionShape::Quad:
		collideWithQuad (setup, particles, count, collide);
		break;
	    case ParticleCollisionShape::Bounds:
		{
		    const auto& projection = getScene ().getScene ().camera.projection;
		    const glm::mat4 toLocal = m_worldSpace ? glm::mat4 (1.0f) : glm::inverse (m_frame);

		    collideWithBounds (
			static_cast<float> (projection.width), static_cast<float> (projection.height),
			m_worldSpace ? nullptr : &toLocal, particles, count, collide
		    );
		    break;
		}
	    default:
		break;
	}
    };
}
