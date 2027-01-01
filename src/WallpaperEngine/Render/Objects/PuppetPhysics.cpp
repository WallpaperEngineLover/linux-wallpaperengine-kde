#include "PuppetPhysics.h"

#include "PuppetBoneJson.h"
#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Maths.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <glm/gtc/constants.hpp>
#include <limits>

using JSON = WallpaperEngine::Data::JSON::JSON;

// Ported from wallpaper64.exe 2.9.72 (its step is a rewrite of the 2.8 one). The math keeps WE's row-vector convention:
// a 3x3 is three rows, points transform as v * M, and quaternions are w, x, y, z.

namespace WallpaperEngine::Render::Objects {
namespace {
    constexpr float kDegToRad = Maths::DEG_TO_RAD;
    constexpr float kPi = glm::pi<float> ();
    constexpr float kTwoPi = glm::two_pi<float> ();

    struct Rows {
	glm::vec3 r[3];
    };

    // w, x, y, z in the vec4's x, y, z, w
    using Quat = glm::vec4;

    const Quat kIdentity { 1.0f, 0.0f, 0.0f, 0.0f };

    glm::vec3 mulRow (const glm::vec3& v, const Rows& m) { return v.x * m.r[0] + v.y * m.r[1] + v.z * m.r[2]; }

    Quat multiply (const Quat& a, const Quat& b) {
	return {
	    b.x * a.x - b.y * a.y - b.z * a.z - b.w * a.w,
	    b.y * a.x + a.y * b.x + b.w * a.z - a.w * b.z,
	    b.z * a.x + a.z * b.x + a.w * b.y - b.w * a.y,
	    b.w * a.x + a.w * b.x + b.z * a.y - a.z * b.y,
	};
    }

    Quat slerp (const Quat& a, Quat b, float t) {
	float cosine = glm::dot (a, b);

	if (cosine < 0.0f) {
	    b = -b;
	    cosine = -cosine;
	}

	if (cosine > 0.99999988f) {
	    return a * (1.0f - t) + b * t;
	}

	const float angle = std::acos (cosine);
	const float sine = std::sin (angle);

	return (a * std::sin ((1.0f - t) * angle) + b * std::sin (angle * t)) / sine;
    }

    Quat normalize (const Quat& q) {
	const float length = std::sqrt (glm::dot (q, q));
	return length > 0.0f ? q * (1.0f / length) : kIdentity;
    }

    // the shortest rotation taking direction `from` onto `to`
    Quat rotationArc (const glm::vec3& from, const glm::vec3& to) {
	const float cosine = glm::dot (from, to);

	if (cosine >= 0.99999988f) {
	    return kIdentity;
	}

	if (cosine < -0.99999988f) {
	    glm::vec3 axis (-from.y, from.x, 0.0f);

	    if (glm::dot (axis, axis) < 0.00000011920929f) {
		axis = glm::vec3 (0.0f, -from.z, from.y);
	    }

	    axis *= 1.0f / std::sqrt (glm::dot (axis, axis));
	    return { std::cos (1.5707964f), axis.x, axis.y, axis.z };
	}

	const float s = std::sqrt ((cosine + 1.0f) + (cosine + 1.0f));
	const glm::vec3 axis = glm::cross (from, to) * (1.0f / s);

	return { s * 0.5f, axis.x, axis.y, axis.z };
    }

    // quaternion of the Euler angles, as built inline all over
    Quat fromEuler (const glm::vec3& angles) {
	const glm::vec3 half = angles * 0.5f;
	const float c1 = std::cos (half.x), s1 = std::sin (half.x);
	const float c2 = std::cos (half.y), s2 = std::sin (half.y);
	const float c3 = std::cos (half.z), s3 = std::sin (half.z);

	return {
	    s2 * s1 * s3 + c2 * c1 * c3,
	    c2 * s1 * c3 - s2 * c1 * s3,
	    c2 * s1 * s3 + s2 * c1 * c3,
	    c2 * c1 * s3 - s2 * s1 * c3,
	};
    }

    Rows eulerRows (const glm::vec3& angles) {
	const float cx = std::cos (angles.x), sx = std::sin (angles.x);
	const float cy = std::cos (angles.y), sy = std::sin (angles.y);
	const float cz = std::cos (angles.z), sz = std::sin (angles.z);

	return { {
	    { cy * cz, cy * sz, -sy },
	    { sy * cz * sx - cx * sz, sy * sz * sx + cx * cz, sx * cy },
	    { cx * cz * sy + sx * sz, cx * sz * sy - sx * cz, cx * cy },
	} };
    }

    Rows quatRows (const Quat& q) {
	const float w = q.x, x = q.y, y = q.z, z = q.w;

	return { {
	    { 1.0f - 2.0f * (z * z + y * y), 2.0f * (z * w + x * y), 2.0f * (x * z - y * w) },
	    { 2.0f * (x * y - z * w), 1.0f - 2.0f * (z * z + x * x), 2.0f * (x * w + y * z) },
	    { 2.0f * (y * w + x * z), 2.0f * (y * z - x * w), 1.0f - 2.0f * (y * y + x * x) },
	} };
    }

    glm::vec3 eulerFromRows (const Rows& n) {
	const float z = std::atan2 (n.r[0].y, n.r[0].x);
	const float y = std::atan2 (-n.r[0].z, std::sqrt (n.r[2].z * n.r[2].z + n.r[1].z * n.r[1].z));
	const float sz = std::sin (z), cz = std::cos (z);
	const float x = std::atan2 (sz * n.r[2].x - cz * n.r[2].y, cz * n.r[1].y - sz * n.r[1].x);

	return { x, y, z };
    }

    glm::vec3 parseVector (const std::string& text) {
	glm::vec3 result (0.0f);
	const char* cursor = text.c_str ();

	for (int i = 0; i < 3 && *cursor != '\0'; i++) {
	    char* end = nullptr;
	    result[i] = std::strtof (cursor, &end);

	    if (end == cursor) {
		break;
	    }

	    cursor = end;
	}

	return result;
    }
}

PuppetBonePhysics PuppetBonePhysics::parse (const std::string& text) {
    PuppetBonePhysics result;
    const BoneJsonReader bone (text);

    if (!bone) {
	return result;
    }

    const JSON& json = bone.json ();
    const auto isTrue = [&bone] (const char* key) { return bone.flag (key); };
    const auto number = [&bone] (const char* key, float& out) { bone.number (key, out); };
    const auto vector = [&json] (const char* key, glm::vec3& out) {
	const auto it = json.find (key);
	if (it != json.end () && it->is_string ()) {
	    out = parseVector (it->get<std::string> ());
	    return true;
	}
	return false;
    };

    uint32_t flags = 0;
    flags |= isTrue ("ik") ? InverseKinematics : 0;
    flags |= isTrue ("r") ? Rotation : 0;
    flags |= isTrue ("t") ? Translation : 0;
    flags |= isTrue ("se") ? Simulate : 0;
    flags |= isTrue ("re") ? SimulateRigid : 0;

    if ((flags & (Simulate | SimulateRigid)) == 0 || (flags & (Rotation | Translation)) == 0) {
	return result;
    }

    flags |= isTrue ("ge") ? Gravity : 0;
    vector ("gd", result.gravityDirection);
    number ("m", result.mass);
    number ("tf", result.translationFriction);
    number ("rs", result.rotationStiffness);
    number ("ts", result.translationStiffness);
    number ("rf", result.rotationFriction);
    vector ("tp", result.target);
    number ("tm", result.maxTranslation);

    float inertia = 0.0f;
    if (json.contains ("ri") && json["ri"].is_number ()) {
	number ("ri", inertia);
	result.rotationInertia = 1.0f - inertia / 100.0f;
    }
    if (json.contains ("ti") && json["ti"].is_number ()) {
	number ("ti", inertia);
	result.translationInertia = 1.0f - inertia / 100.0f;
    }

    if (isTrue ("la")) {
	flags |= AngleLimits;
	vector ("lamin", result.angleMin);
	vector ("lamax", result.angleMax);
    }

    if (isTrue ("lt")) {
	flags |= TotalAngleLimit;
	number ("ltmax", result.maxAngle);
    }

    // axis locks only count when all three keys are there, an axis set to false is locked
    const auto locks = [&json, &flags] (const char* x, const char* y, const char* z, uint32_t firstFlag) {
	const char* keys[] = { x, y, z };
	for (const char* key : keys) {
	    if (!json.contains (key) || !json[key].is_boolean ()) {
		return;
	    }
	}
	for (int i = 0; i < 3; i++) {
	    if (!json[keys[i]].get<bool> ()) {
		flags |= firstFlag << i;
	    }
	}
    };
    locks ("rax", "ray", "raz", LockRotationX);
    locks ("tax", "tay", "taz", LockTranslationX);

    result.flags = flags;
    return result;
}

void PuppetBonePhysics::convertFromBefore29 () {
    if ((this->flags & Rotation) == 0) {
	return;
    }

    if (this->flags & SimulateRigid) {
	if (this->flags & Gravity) {
	    if ((this->flags & Translation) == 0) {
		this->mass *= this->rotationInertia * 6.0f;
	    }

	    this->rotationFriction *= 2.0f / 3.0f;
	}

	this->rotationInertia *= 0.5f;
    } else if (this->flags & Simulate) {
	this->rotationInertia *= 0.7f;
	this->rotationStiffness *= 0.75f;
    }
}

namespace {
    constexpr float FRAME_RATE = 60.0f;
    constexpr float LONGEST_STEP = 1.0f / 15.0f;

    bool sees (const glm::vec3& v) { return glm::dot (v, v) > std::numeric_limits<float>::min (); }

    Quat conjugate (const Quat& q) { return { q.x, -q.y, -q.z, -q.w }; }

    // a flattened bone would have no inverse
    glm::mat3 invertible (glm::mat3 m) {
	const auto usable = [] (const glm::mat3& n) {
	    const float determinant = glm::determinant (n);
	    const float lengths = glm::dot (n[0], n[0]) * glm::dot (n[1], n[1]) * glm::dot (n[2], n[2]);
	    return std::isfinite (determinant) && std::isfinite (lengths)
		&& determinant * determinant > lengths * 1e-8f;
	};

	if (usable (m)) {
	    return m;
	}

	const float longest = std::max ({ glm::dot (m[0], m[0]), glm::dot (m[1], m[1]), glm::dot (m[2], m[2]) });
	const float nudge = std::isfinite (longest) ? std::max (std::sqrt (longest) * 1e-4f, 1e-4f) : 1e-4f;

	m += glm::mat3 (nudge);
	return usable (m) ? m : glm::mat3 (nudge);
    }

    float wrapped (float angle) {
	return angle >= 0.0f ? std::fmod (angle + kPi, kTwoPi) - kPi : std::fmod (angle - kPi, kTwoPi) + kPi;
    }

    class BoneStep {
    public:
	BoneStep (const PuppetBonePhysics& physics, PuppetBonePhysicsState& state, float dt) :
	    m_physics (physics), m_state (state), m_dt (std::min (dt, LONGEST_STEP)),
	    m_rigid (physics.flags & PuppetBonePhysics::SimulateRigid) {
	    for (int axis = 0; axis < 3; axis++) {
		m_free[axis] = physics.flags & (PuppetBonePhysics::LockRotationX << axis) ? 0.0f : 1.0f;
	    }
	    m_oneAxis = glm::dot (m_free, m_free) == 1.0f;
	    m_hinge = m_oneAxis && (physics.flags & PuppetBonePhysics::AngleLimits);
	}

	void translate (const Rows& current, const glm::vec3& moved, float objectScale) {
	    const uint32_t flags = m_physics.flags;
	    glm::vec3 velocity = m_state.velocity;
	    glm::vec3 offset = m_state.offset - (moved + m_state.offset) * m_physics.translationInertia;

	    if (flags & PuppetBonePhysics::Gravity) {
		velocity += m_physics.gravityDirection * (m_dt * m_physics.mass * 1000.0f);
	    }

	    glm::vec3 middle = velocity;
	    if (!m_rigid && m_physics.translationStiffness > 0.0f) {
		// the spring solved at the middle of the step, stable for any stiffness
		const float half = m_dt * 0.5f;
		const float pull = m_physics.translationStiffness * half;
		const float damp = 1.0f / (pull * half + 1.0f);

		middle = damp * velocity - pull * damp * offset;
		velocity = middle * 2.0f - velocity;
	    }
	    offset += m_dt * middle;

	    this->lockTranslation (current, offset, velocity);

	    const float limit = objectScale * m_physics.maxTranslation;
	    const float distance = glm::dot (offset, offset);
	    if (limit > 0.0f && distance > 0.0f && distance >= limit * limit) {
		const glm::vec3 outwards = offset / std::sqrt (distance);

		offset = limit * outwards;
		velocity -= std::max (glm::dot (outwards, velocity), 0.0f) * outwards;
	    }

	    m_state.offset = offset;
	    m_state.velocity = velocity - std::min (m_dt * m_physics.translationFriction, 1.0f) * velocity;
	}

	// previous: last frame's target seen from this frame's bone, gravity: in bone space
	void rotate (const glm::vec3& previous, const glm::vec3& gravity) {
	    Quat& velocity = m_state.angularVelocity;
	    const float frames = m_dt * FRAME_RATE;
	    const float frameFriction = std::min (m_physics.rotationFriction / FRAME_RATE, 1.0f);
	    float friction = frameFriction * frames;
	    float steps = frames;

	    if (frames != 1.0f && frameFriction > 0.00000011920929f) {
		friction = 1.0f - std::pow (1.0f - frameFriction, frames);
		steps = friction / frameFriction;
	    }

	    this->follow (previous);
	    this->limitAngles ();
	    this->fall (gravity);

	    if (m_hinge) {
		const Quat turning (velocity.x, glm::vec3 (velocity.y, velocity.z, velocity.w) * m_free);
		velocity = glm::dot (turning, turning) > 1.4210855e-14f ? normalize (turning) : kIdentity;
	    }

	    if (!m_rigid) {
		velocity = multiply (
		    slerp (
			kIdentity, conjugate (fromEuler (m_state.angles)),
			std::min (m_physics.rotationStiffness * kDegToRad * m_dt, 1.0f)
		    ),
		    velocity
		);
	    }

	    if (m_physics.flags & PuppetBonePhysics::TotalAngleLimit) {
		this->limitVelocity ();
	    }

	    const glm::vec3 before = m_state.angles;
	    this->turn (velocity, steps);

	    // what a limit or a lock took away is no longer moving either
	    auto stopped = this->limitAngles ();
	    if (m_physics.flags & PuppetBonePhysics::AngleLimits) {
		for (int axis = 0; axis < 3; axis++) {
		    const float angle = m_state.angles[axis];
		    stopped[axis] = stopped[axis]
			|| (angle != before[axis]
			    && (angle == m_physics.angleMin[axis] || angle == m_physics.angleMax[axis]));
		}
	    }

	    if (glm::any (stopped) && steps > 0.0f) {
		const Quat left = multiply (
		    fromEuler (m_state.angles), conjugate (fromEuler (glm::mix (before, m_state.angles, stopped)))
		);
		velocity = slerp (kIdentity, left, 1.0f / steps);
	    }

	    velocity = slerp (velocity, kIdentity, friction);
	}

    private:
	void lockTranslation (const Rows& current, glm::vec3& offset, glm::vec3& velocity) const {
	    const bool x = m_physics.flags & PuppetBonePhysics::LockTranslationX;
	    const bool y = m_physics.flags & PuppetBonePhysics::LockTranslationY;
	    const bool z = m_physics.flags & PuppetBonePhysics::LockTranslationZ;

	    switch (x + y + z) {
		case 1:
		    {
			const glm::vec3 normal = glm::cross (current.r[z ? 1 : 2], current.r[x ? 1 : 0]);
			const float length = glm::dot (normal, normal);

			offset -= glm::dot (offset, normal) / length * normal;
			velocity -= glm::dot (velocity, normal) / length * normal;
			break;
		    }
		case 2:
		    {
			const glm::vec3 direction = glm::normalize (current.r[!x ? 0 : !y ? 1 : 2]);

			offset = glm::dot (offset, direction) * direction;
			velocity = glm::dot (velocity, direction) * direction;
			break;
		    }
		case 3:
		    offset = velocity = glm::vec3 (0.0f);
		    break;
		default:
		    break;
	    }
	}

	// inertia: the target stays behind where it was
	void follow (const glm::vec3& previous) {
	    const glm::vec3 target = mulRow (m_physics.target, eulerRows (m_state.angles));

	    if (!m_oneAxis) {
		if (sees (target) && sees (previous)) {
		    this->turn (
			rotationArc (glm::normalize (target), glm::normalize (previous)), m_physics.rotationInertia
		    );
		}
		return;
	    }

	    const auto flat = [this] (const glm::vec3& v) { return v * (glm::vec3 (1.0f) - m_free); };
	    const auto tooShort = [&flat] (const glm::vec3& v) {
		return glm::dot (flat (v), flat (v))
		    <= std::max (glm::dot (v, v) * 1.4210855e-14f, std::numeric_limits<float>::min ());
	    };

	    if (tooShort (target) || tooShort (previous)) {
		return;
	    }

	    const float sine = glm::dot (m_free, glm::cross (flat (target), flat (previous)));
	    const float cosine = glm::dot (flat (target), flat (previous));
	    const float angle = sine == 0.0f && cosine < 0.0f ? kPi : std::atan2 (sine, cosine);

	    m_state.angles += m_free * (angle * m_physics.rotationInertia);
	}

	void fall (const glm::vec3& gravity) {
	    if (!(m_physics.flags & PuppetBonePhysics::Gravity) || !sees (m_physics.target)) {
		return;
	    }

	    const glm::vec3 target = mulRow (m_physics.target, eulerRows (m_state.angles));
	    const glm::vec3 direction = glm::normalize (target);
	    const glm::vec3 pulled = target - (gravity - glm::dot (direction, gravity) * direction);

	    if (sees (pulled) && sees (target)) {
		m_state.angularVelocity = multiply (
		    slerp (kIdentity, rotationArc (glm::normalize (pulled), direction), m_dt), m_state.angularVelocity
		);
	    }
	}

	void turn (const Quat& rotation, float amount) {
	    if (m_hinge) {
		const float sine = glm::dot (m_free, glm::vec3 (rotation.y, rotation.z, rotation.w));
		const float half = std::atan2 (rotation.x < 0.0f ? -sine : sine, std::abs (rotation.x));

		m_state.angles += m_free * (half * 2.0f * amount);
		return;
	    }

	    const Rows angles = eulerRows (m_state.angles);
	    const Rows step = quatRows (slerp (kIdentity, rotation, amount));

	    m_state.angles = eulerFromRows (
		{ { mulRow (angles.r[0], step), mulRow (angles.r[1], step), mulRow (angles.r[2], step) } }
	    );
	}

	glm::bvec3 limitAngles () {
	    constexpr uint32_t locks = PuppetBonePhysics::LockRotationX | PuppetBonePhysics::LockRotationY
		| PuppetBonePhysics::LockRotationZ;
	    const uint32_t flags = m_physics.flags;
	    glm::vec3& angles = m_state.angles;

	    if (m_rigid && (flags & (locks | PuppetBonePhysics::AngleLimits)) == 0) {
		return glm::bvec3 (false);
	    }

	    // only y free: past a quarter turn the same pose reads as x and z turned half around
	    if ((flags & locks) == (PuppetBonePhysics::LockRotationX | PuppetBonePhysics::LockRotationZ)
		&& std::abs (angles.x) > glm::half_pi<float> () && std::abs (angles.z) > glm::half_pi<float> ()) {
		angles = { wrapped (angles.x + kPi), wrapped (kPi - angles.y), wrapped (angles.z + kPi) };
	    }

	    for (int axis = 0; !m_rigid && !m_hinge && axis < 3; axis++) {
		if (m_free[axis] != 0.0f) {
		    angles[axis] = wrapped (angles[axis]);
		}
	    }

	    const glm::vec3 wanted = angles;
	    if (flags & PuppetBonePhysics::AngleLimits) {
		angles = glm::min (glm::max (angles, m_physics.angleMin), m_physics.angleMax);
	    }
	    for (int axis = 0; axis < 3; axis++) {
		if (m_free[axis] == 0.0f) {
		    angles[axis] = 0.0f;
		}
	    }

	    return glm::notEqual (wanted, angles);
	}

	void limitVelocity () {
	    Quat& velocity = m_state.angularVelocity;

	    if (m_physics.maxAngle < 180.0f) {
		velocity.x = std::copysign (std::max (std::abs (velocity.x), 0.00000011920929f), velocity.x);
		const float limit
		    = std::tan (std::max (m_physics.maxAngle, 0.0f) * kDegToRad * 0.5f) * std::abs (velocity.x);

		for (int i = 1; i < 4; i++) {
		    velocity[i] = std::max (std::min (velocity[i], limit), -limit);
		}
	    }

	    velocity = normalize (velocity);
	}

	const PuppetBonePhysics& m_physics;
	PuppetBonePhysicsState& m_state;
	float m_dt;
	bool m_rigid;
	bool m_oneAxis = false;
	// one free axis between angle limits: turns are counted around it instead of wrapping
	bool m_hinge = false;
	glm::vec3 m_free { 1.0f };
    };
}

glm::mat4 stepPuppetBonePhysics (
    const PuppetBonePhysics& physics, PuppetBonePhysicsState& state, const glm::mat4& world,
    const glm::mat4& previousWorld, float dt, float objectScale
) {
    const glm::mat3 axes = invertible (glm::mat3 (world));
    const glm::mat3 inverse = glm::inverse (axes);
    const glm::vec3 moved = glm::vec3 (world[3]) - glm::vec3 (previousWorld[3]);
    BoneStep step (physics, state, dt);

    if (physics.flags & PuppetBonePhysics::Translation) {
	step.translate ({ { axes[0], axes[1], axes[2] } }, moved, objectScale);
    }

    const glm::vec3 offset = inverse * state.offset;

    if (physics.flags & PuppetBonePhysics::Rotation) {
	const glm::vec3 previousTarget = invertible (glm::mat3 (previousWorld)) * physics.target - moved;

	step.rotate (inverse * previousTarget - offset, inverse * physics.gravityDirection * physics.mass);
    }

    const Rows rotation = eulerRows (state.angles);

    return {
	glm::vec4 (rotation.r[0], 0.0f),
	glm::vec4 (rotation.r[1], 0.0f),
	glm::vec4 (rotation.r[2], 0.0f),
	glm::vec4 (offset, 1.0f),
    };
}

glm::vec4 puppetSlerp (const glm::vec4& a, const glm::vec4& b, float t) { return slerp (a, b, t); }

glm::vec4 puppetRotationArc (const glm::vec3& from, const glm::vec3& to) { return rotationArc (from, to); }

glm::mat3 puppetQuatRows (const glm::vec4& q) {
    const Rows rows = quatRows (q);
    return { rows.r[0], rows.r[1], rows.r[2] };
}

void applyPuppetBoneImpulse (
    PuppetBonePhysicsState& state, const glm::vec3& directional, const glm::vec3& angularDegrees
) {
    state.velocity += directional;
    state.angularVelocity = multiply (state.angularVelocity, fromEuler (angularDegrees * kDegToRad));
}
}
