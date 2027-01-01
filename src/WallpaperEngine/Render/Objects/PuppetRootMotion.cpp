#include "PuppetRootMotion.h"

#include <cmath>
#include <glm/gtc/constants.hpp>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/euler_angles.hpp>
#undef GLM_ENABLE_EXPERIMENTAL

using namespace WallpaperEngine::Render::Objects;

namespace {
// a turn about y only: the third column flattened onto the ground as forward, y up, right = up x forward
glm::mat3 yawFrame (const glm::mat3& rotation) {
    const glm::vec3& column = rotation[2];
    const float inverseLength = 1.0f / std::sqrt (column.x * column.x + 0.0f + column.z * column.z);
    const glm::vec3 forward (column.x * inverseLength, inverseLength * 0.0f, column.z * inverseLength);

    return {
	glm::vec3 (forward.z - forward.y * 0.0f, forward.x * 0.0f - forward.z * 0.0f, forward.y * 0.0f - forward.x),
	glm::vec3 (0.0f, 1.0f, 0.0f), forward
    };
}

PuppetRootMotionSum between (
    const uint32_t flags, const PuppetRootMotionFrames& frames, const glm::mat4& from, const glm::mat4& to,
    const float weight
) {
    if (weight == 0.0f) {
	return {};
    }

    PuppetRootMotionSum way { .flags = flags };
    const glm::mat3 fromYaw = yawFrame (glm::mat3 (from) * frames.inverseFirst);
    const glm::mat3 toYaw = yawFrame (glm::mat3 (to) * frames.inverseFirst);

    if ((flags & 0x3800) != 0) {
	const glm::vec3 back = -glm::vec3 (frames.first[3]);
	const glm::vec3 delta = glm::vec3 (to[3]) - glm::vec3 (from[3]) + (toYaw * back - fromYaw * back);
	const glm::vec3 moved = glm::transpose (toYaw) * delta;

	way.offset = glm::vec3 (
			 (flags & 0x800) != 0 ? moved.x : 0.0f, (flags & 0x1000) != 0 ? moved.y : 0.0f,
			 (flags & 0x2000) != 0 ? moved.z : 0.0f
		     )
	    * weight;
    }

    if ((flags & 0x8000) != 0) {
	const glm::vec3& a = fromYaw[2];
	const glm::vec3& b = toYaw[2];

	way.yaw = std::atan2 (b.x * a.z - b.z * a.x, a.x * b.x + b.z * a.z) * weight;
    }

    return way;
}
}

void PuppetRootMotionSum::add (const PuppetRootMotionSum& other, const float weight) {
    this->flags |= other.flags;
    this->offset += other.offset * weight;
    this->yaw += other.yaw * weight;
}

PuppetRootMotionSum WallpaperEngine::Render::Objects::measurePuppetRootMotion (
    const uint32_t flags, const PuppetRootMotionFrames& frames, const glm::mat4& from, const glm::mat4& to,
    const float laps, const float weight
) {
    if (laps == 0.0f) {
	return between (flags, frames, from, to, weight);
    }

    const glm::mat4& start = laps < 0.0f ? frames.last : frames.first;
    const glm::mat4& end = laps < 0.0f ? frames.first : frames.last;
    PuppetRootMotionSum way = between (flags, frames, from, end, weight);

    way.add (between (flags, frames, start, to, weight));

    if (const float whole = std::fabs (laps); whole > 1.0f) {
	way.add (between (flags, frames, start, end, (whole - 1.0f) * weight));
    }

    return way;
}

PuppetRootPull WallpaperEngine::Render::Objects::pullPuppetRoot (
    const uint32_t flags, const PuppetRootMotionFrames& frames, const glm::mat4& current, const float weight
) {
    const glm::vec3 offset = (glm::vec3 (frames.first[3]) - glm::vec3 (current[3])) * weight;
    PuppetRootPull pull { .flags = flags,
			  .offset = { (flags & 0x800) != 0 ? offset.x : 0.0f, (flags & 0x1000) != 0 ? offset.y : 0.0f,
				      (flags & 0x2000) != 0 ? offset.z : 0.0f },
			  .turn = glm::transpose (yawFrame (glm::mat3 (current) * frames.inverseFirst)) };

    if (weight != 1.0f) {
	const glm::quat turn = glm::quat_cast (pull.turn);
	const float share = turn.w < 0.0f ? -weight : weight;
	const glm::quat part (turn.w * share + (1.0f - weight), turn.x * share, turn.y * share, turn.z * share);

	pull.turn = glm::length (part) > 0.0f ? glm::mat3_cast (glm::normalize (part)) : glm::mat3 (1.0f);
    }

    return pull;
}

void PuppetRootPull::apply (
    const glm::mat4& parent, const float parentScale, glm::vec3& position, glm::quat& orientation
) const {
    if (parentScale == 0.0f) {
	return;
    }

    const glm::mat3 axes (parent);
    const glm::mat3 inverse = glm::transpose (axes);
    const glm::vec3 place (parent[3]);

    // a root that turns without moving on the ground is turned about the model's origin
    if ((this->flags & 0xA800) == 0x8000) {
	const glm::vec3 model = this->turn * (axes * position * parentScale + place + this->offset);
	position = inverse * (model - place) / parentScale;
    } else {
	position += inverse * this->offset / parentScale;
    }

    if ((this->flags & 0x8000) != 0) {
	orientation = glm::quat_cast (inverse * this->turn * axes) * orientation;
    }
}

glm::vec3 WallpaperEngine::Render::Objects::turnPuppetRootMotion (const glm::vec3& angles, const float yaw) {
    if (std::abs (angles.z) + std::abs (angles.x) < 0.0001f) {
	return { angles.x, std::fmod (yaw + angles.y, glm::two_pi<float> ()), angles.z };
    }

    const glm::mat4 turned = glm::rotate (glm::eulerAngleZYX (angles.z, angles.y, angles.x), yaw, glm::vec3 (0, 1, 0));
    glm::vec3 result;

    glm::extractEulerAngleZYX (turned, result.z, result.y, result.x);
    return result;
}
