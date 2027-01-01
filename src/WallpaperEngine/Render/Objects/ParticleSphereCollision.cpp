#include "ParticleSphereCollision.h"

#include <algorithm>
#include <cmath>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_access.hpp>
#include <glm/matrix.hpp>

namespace WallpaperEngine::Render::Objects::SphereCollision {
std::optional<Plane> Plane::from (const glm::vec3& normal, const float distance) {
    const float length = glm::length (normal);

    if (!(length > 0.0f) || !std::isfinite (length)) {
	return std::nullopt;
    }

    const float scale = 1.0f / length;
    return Plane { .normal = normal * scale, .distance = distance * scale };
}

std::optional<Contact> touch (const Body& body, const Plane& plane) {
    const float limit = body.radius + plane.distance;
    const float along = glm::dot (body.position, plane.normal);

    // one that only touches counts while it moves in
    if (along < limit || (along == limit && glm::dot (body.velocity, plane.normal) < 0.0f)) {
	return Contact { .normal = plane.normal, .depth = along - limit };
    }

    return std::nullopt;
}

std::optional<Contact> touchSphere (const Body& body, const glm::vec3& center, const float radius) {
    const float limit = body.radius + std::fabs (radius);
    const glm::vec3 offset = body.position - center;
    const float square = glm::dot (offset, offset);
    const float distance = std::sqrt (square);
    glm::vec3 normal (1.0f, 0.0f, 0.0f);

    if (distance > 0.0f) {
	normal = offset / distance;
    } else if (const float speed = glm::length (body.velocity); speed > 0.0f) {
	normal = -body.velocity / speed;
    }

    if (square < limit * limit || (square == limit * limit && glm::dot (body.velocity, normal) < 0.0f)) {
	return Contact { .normal = normal, .depth = distance - limit };
    }

    return std::nullopt;
}

void touchCapsule (const Body& body, const Capsule& capsule, std::optional<Contact>& best) {
    const bool point = !(capsule.length > 0.0f);

    if (point && !(capsule.radius > 0.0f)) {
	return;
    }

    const glm::vec3 direction = point ? glm::vec3 (1.0f, 0.0f, 0.0f) : capsule.direction;
    const float along = std::clamp (glm::dot (body.position - capsule.start, direction), 0.0f, capsule.length);
    const glm::vec3 offset = body.position - (capsule.start + along * direction);
    const float limit = capsule.radius + body.radius;
    const float square = glm::dot (offset, offset);
    const float distance = std::sqrt (square);
    glm::vec3 normal;

    if (distance > 0.0f) {
	normal = offset / distance;
    } else if (std::fabs (direction.x) <= std::fabs (direction.z)) {
	normal = glm::normalize (glm::vec3 (0.0f, -direction.z, direction.y));
    } else {
	normal = glm::normalize (glm::vec3 (-direction.y, direction.x, 0.0f));
    }

    if (square > limit * limit || (square == limit * limit && !(glm::dot (body.velocity, normal) < 0.0f))) {
	return;
    }

    if (const float depth = distance - limit; depth <= (best.has_value () ? best->depth : 0.0f)) {
	best = Contact { .normal = normal, .depth = depth };
    }
}

void respond (Body& body, const Contact& contact, const Behavior behavior, const float bounce) {
    if (behavior == Behavior::Delete) {
	body.dead = true;
	return;
    }

    const float into = std::min (glm::dot (body.velocity, contact.normal), 0.0f);
    body.position -= contact.depth * contact.normal;

    switch (behavior) {
	case Behavior::Bounce:
	    body.velocity += bounce * into * contact.normal;
	    break;
	case Behavior::Slide:
	    body.velocity -= into * contact.normal;
	    break;
	default:
	    body.velocity = glm::vec3 (0.0f);
	    break;
    }
}

std::optional<std::array<glm::vec3, 4>> quad (
    const glm::vec3& origin, const glm::vec3& normal, const glm::vec3& right, const glm::vec3& up,
    const glm::vec2& halfSize
) {
    const glm::vec3 across = glm::cross (up, normal);
    const float determinant = glm::dot (across, right);

    if (determinant == 0.0f || !std::isfinite (determinant) || !(halfSize.x > 0.0f) || !(halfSize.y > 0.0f)) {
	return std::nullopt;
    }

    const glm::vec3 a = across * (halfSize.x / determinant);
    const glm::vec3 b = glm::cross (normal, right) * (halfSize.y / std::fabs (determinant));

    return std::array { origin - a - b, origin + a - b, origin + a + b, origin - a + b };
}

void respond (
    Body& body, const glm::vec3& previous, const ParticleMeshCollision::SphereHit& hit, const glm::mat3& metric,
    const Behavior behavior, const float bounce
) {
    const glm::vec3 step = body.position - previous;

    // the normal need not be unit length, every use divides by its square in the metric of the particles' space
    const glm::vec3& normal = hit.normal;
    const glm::vec3 turned = metric * normal;
    const float turnedSquare = glm::dot (normal, turned);
    const glm::vec3 scaled = turnedSquare > 0.0f ? turned / turnedSquare : glm::vec3 (0.0f);

    if (behavior == Behavior::Stop || behavior == Behavior::Delete) {
	body.position = previous + hit.t * step + hit.depth * normal;

	if (behavior == Behavior::Stop) {
	    body.velocity = glm::vec3 (0.0f);
	} else {
	    body.dead = true;
	}

	return;
    }

    const float push
	= std::min (glm::dot (normal, step) * (1.0f - hit.t) - hit.depth * glm::dot (normal, normal), 0.0f);
    const float into = std::min (glm::dot (normal, body.velocity), 0.0f);

    body.position -= scaled * push;
    body.velocity += scaled * (behavior == Behavior::Bounce ? into * bounce : -into);
}

Bounds::Bounds (const glm::vec2& size, const glm::mat4& toWorld) {
    const glm::mat3 linear (toWorld);
    const float determinant = glm::determinant (linear);

    if (determinant == 0.0f || !std::isfinite (determinant)) {
	return;
    }

    const glm::mat3 inverse = glm::inverse (linear);

    for (int axis = 0; axis < 2; axis++) {
	const glm::vec3 row = glm::row (linear, axis);
	m_axes[axis] = { .row = row,
			 .back = inverse[axis],
			 .offset = toWorld[3][axis],
			 .scale = glm::length (row),
			 .size = size[axis] };
    }

    m_usable = true;
}

void Bounds::collide (Body& body, const Behavior behavior, const float bounce) const {
    if (!m_usable) {
	return;
    }

    for (const auto& axis : m_axes) {
	const float half = axis.size * 0.5f;
	const float reach = body.radius * axis.scale;
	const float margin = std::min (reach, half);
	const float place = glm::dot (axis.row, body.position) + axis.offset;
	const float inside = std::max (margin, std::min (place, axis.size - margin));
	const float speed = glm::dot (axis.row, body.velocity);
	const bool into = (speed > 0.0f && place >= axis.size - margin) || (speed < 0.0f && place <= margin);
	const bool tooBig = reach > half;

	if (!into && !tooBig && inside == place) {
	    continue;
	}

	if (behavior == Behavior::Delete) {
	    body.dead = true;
	    return;
	}

	body.position -= (place - inside) * axis.back;

	if (behavior == Behavior::Stop) {
	    body.velocity = glm::vec3 (0.0f);
	    continue;
	}

	if (into) {
	    body.velocity += (behavior == Behavior::Bounce ? speed * bounce : -speed) * axis.back;
	}

	if (tooBig) {
	    body.velocity -= glm::dot (axis.row, body.velocity) * axis.back;
	}
    }
}
}
