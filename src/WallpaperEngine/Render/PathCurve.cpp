#include "PathCurve.h"

#include <algorithm>
#include <cmath>

#include <glm/geometric.hpp>

using namespace WallpaperEngine::Render;
using WallpaperEngine::Data::Model::PathData;
using WallpaperEngine::Data::Model::PathPoint;

namespace {
constexpr float EPSILON = 1.1920929e-7f;

float lengthSquared (const glm::vec3& v) { return glm::dot (v, v); }

bool finite (const glm::vec3& v) { return std::isfinite (v.x) && std::isfinite (v.y) && std::isfinite (v.z); }

// the Bezier's derivative, where it vanishes the line across the two points around it, the chord after that
glm::vec3 derivative (float t, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d) {
    const float u = 1.0f - t;
    const glm::vec3 result = (b - a) * ((u * 3.0f) * u) + (c - b) * ((u * 6.0f) * t) + (d - c) * ((t * 3.0f) * t);

    if (lengthSquared (result) > EPSILON) {
	return result;
    }

    const glm::vec3 leg = t >= 0.5f ? d - b : c - a;

    return lengthSquared (leg) <= EPSILON ? d - a : leg;
}

float segmentDistanceSquared (const glm::vec3& p, const glm::vec3& a, const glm::vec3& b) {
    const glm::vec3 ab = b - a;
    const float abLength = lengthSquared (ab);
    const float t = abLength <= EPSILON ? 0.0f : std::min (1.0f, std::max (0.0f, glm::dot (p - a, ab) / abLength));

    return lengthSquared (p - (a + ab * t));
}

bool alongChord (const glm::vec3& tangent, const glm::vec3& chord, float tolerance) {
    if (glm::dot (tangent, chord) < 0.0f) {
	return false;
    }

    return lengthSquared (chord) * lengthSquared (tangent) * tolerance >= lengthSquared (glm::cross (tangent, chord));
}

// the direction between two legs, each weighted by the other's length
glm::vec3 blendDirection (const glm::vec3& before, float beforeLength, const glm::vec3& after, float afterLength) {
    if (beforeLength > EPSILON) {
	if (afterLength <= EPSILON) {
	    return before * (1.0f / beforeLength);
	}

	const float first = afterLength / ((beforeLength + afterLength) * beforeLength);
	const float second = beforeLength / ((beforeLength + afterLength) * afterLength);
	const glm::vec3 sum = before * first + after * second;
	const float length = std::sqrt (lengthSquared (sum));

	return length <= EPSILON ? glm::vec3 (0.0f) : sum * (1.0f / length);
    }

    return afterLength <= EPSILON ? glm::vec3 (0.0f) : after * (1.0f / afterLength);
}

glm::vec3 reflected (const glm::vec3& direction, const glm::vec3& unitLeg) {
    const glm::vec3 flipped = -direction;
    const float along = glm::dot (flipped, unitLeg);

    return flipped - unitLeg * (along + along);
}

void automaticHandles (PathPoint& point, const PathPoint* previous, const PathPoint* next, const PathPoint* beyond) {
    glm::vec3 toPrevious (0.0f);

    if (previous != nullptr) {
	toPrevious = point.position - previous->position;
    } else if (next != nullptr) {
	toPrevious = next->position - point.position;
    }

    const glm::vec3 toNext = next != nullptr ? next->position - point.position : toPrevious;
    const float previousLength = std::sqrt (lengthSquared (toPrevious));
    const float nextLength = std::sqrt (lengthSquared (toNext));
    glm::vec3 direction;

    if (previous != nullptr || beyond == nullptr || nextLength <= EPSILON) {
	if (previous == nullptr || next != nullptr || beyond == nullptr || previousLength <= EPSILON) {
	    direction = blendDirection (toPrevious, previousLength, toNext, nextLength);
	} else {
	    const glm::vec3 leg = previous->position - beyond->position;

	    direction = reflected (
		blendDirection (leg, std::sqrt (lengthSquared (leg)), toPrevious, previousLength),
		toPrevious / previousLength
	    );
	}
    } else {
	const glm::vec3 leg = beyond->position - next->position;

	direction = reflected (
	    blendDirection (toNext, nextLength, leg, std::sqrt (lengthSquared (leg))), toNext / nextLength
	);
    }

    const auto scale = [&direction] (const glm::vec3& leg, float length) {
	const float turn = std::min (1.0f, std::max (0.0f, glm::dot (direction, leg) / std::max (EPSILON, length)));

	return length / ((turn + 1.0f) * 1.5f);
    };

    point.incoming = -direction * scale (toPrevious, previousLength);
    point.outgoing = direction * scale (toNext, nextLength);
}
}

void PathCurve::resolveHandles (PathData& data) {
    auto& points = data.points;
    const size_t count = points.size ();

    for (size_t index = 0; index < count; index++) {
	auto& point = points[index];

	if (point.mode == 3) {
	    point.incoming = point.outgoing = glm::vec3 (0.0f);
	    continue;
	}

	if (point.mode == 1) {
	    point.incoming = -point.outgoing;
	    continue;
	}

	if (point.mode != 0) {
	    continue;
	}

	const PathPoint* previous = index > 0 ? &points[index - 1]
	    : data.closed && count > 1        ? &points[count - 1]
					      : nullptr;
	const PathPoint* next = index + 1 < count ? &points[index + 1]
	    : data.closed && count > 1            ? &points[0]
						  : nullptr;
	const PathPoint* beyond = nullptr;

	// an open path's two ends look one point further for their direction
	if (!data.closed && count > 2) {
	    if (index == 0) {
		beyond = &points[2];
	    } else if (index + 1 == count) {
		beyond = &points[index - 2];
	    }
	}

	automaticHandles (point, previous, next, beyond);
    }
}

PathCurve::PathCurve (PathData data, const int quality) : m_data (std::move (data)) {
    resolveHandles (this->m_data);

    const auto& points = this->m_data.points;

    if (points.empty ()) {
	return;
    }

    const size_t segments = points.size () > 1 ? points.size () - (this->m_data.closed ? 0 : 1) : 0;
    int depth = 10;

    for (int candidate = 0; candidate < 10; candidate++) {
	if (((1u << (candidate + 1)) + 1) * segments >= 0x10001) {
	    depth = candidate;
	    break;
	}
    }

    const int level = std::clamp (quality, 0, 2);
    const auto steps = static_cast<float> (1 << (2 - level));
    const float distanceTolerance = steps * steps * 0.0625f;
    const float tangentTolerance = steps * steps * 0.0024999999f;
    const auto controls = [&points] (size_t index, size_t following) {
	return std::make_pair (
	    points[index].position + points[index].outgoing, points[following].position + points[following].incoming
	);
    };

    glm::vec3 firstTangent (1.0f, 0.0f, 0.0f);

    if (segments > 0) {
	const auto [b, c] = controls (0, 1);
	firstTangent = derivative (0.0f, points[0].position, b, c, points[1].position);
    }

    this->append (points[0].position, firstTangent);

    for (size_t index = 0; index < segments; index++) {
	const size_t following = (index + 1) % points.size ();
	const auto [b, c] = controls (index, following);
	const glm::vec3& a = points[index].position;
	const glm::vec3& d = points[following].position;

	if (index > 0) {
	    this->append (a, derivative (0.0f, a, b, c, d));
	}

	this->subdivide (a, b, c, d, depth, distanceTolerance, tangentTolerance);
    }
}

// halve the segment until its handles lie near the chord and both end tangents follow it
void PathCurve::subdivide (
    const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d, int depth, float distanceTolerance,
    float tangentTolerance
) {
    bool flat = depth == 0;

    if (!flat && distanceTolerance >= segmentDistanceSquared (b, a, d)
	&& distanceTolerance >= segmentDistanceSquared (c, a, d)) {
	const glm::vec3 chord = d - a;

	flat = alongChord (derivative (0.0f, a, b, c, d), chord, tangentTolerance)
	    && alongChord (derivative (1.0f, a, b, c, d), chord, tangentTolerance);
    }

    if (flat) {
	this->append (d, derivative (1.0f, a, b, c, d));
	return;
    }

    const glm::vec3 ab = (a + b) * 0.5f;
    const glm::vec3 bc = (b + c) * 0.5f;
    const glm::vec3 cd = (c + d) * 0.5f;
    const glm::vec3 abc = (ab + bc) * 0.5f;
    const glm::vec3 bcd = (bc + cd) * 0.5f;
    const glm::vec3 middle = (abc + bcd) * 0.5f;

    this->subdivide (a, ab, abc, middle, depth - 1, distanceTolerance, tangentTolerance);
    this->subdivide (middle, bcd, cd, d, depth - 1, distanceTolerance, tangentTolerance);
}

// finite points only, the length runs on, a tangent that is no direction takes the step or the last one
void PathCurve::append (const glm::vec3& position, const glm::vec3& tangent) {
    if (!finite (position)) {
	return;
    }

    float length = 0.0f;

    if (!this->m_samples.empty ()) {
	length
	    = std::sqrt (lengthSquared (position - this->m_samples.back ().position)) + this->m_samples.back ().length;
    }

    if (!std::isfinite (length)) {
	return;
    }

    glm::vec3 direction = tangent;
    float size = lengthSquared (direction);

    if (!std::isfinite (size) || size <= EPSILON) {
	direction
	    = this->m_samples.empty () ? glm::vec3 (1.0f, 0.0f, 0.0f) : position - this->m_samples.back ().position;
	size = lengthSquared (direction);

	if (size <= EPSILON) {
	    direction = this->m_samples.empty () ? glm::vec3 (1.0f, 0.0f, 0.0f) : this->m_samples.back ().tangent;
	    size = lengthSquared (direction);
	}
    }

    this->m_samples.push_back ({ position, direction / std::sqrt (size), length });
}

uint64_t PathCurve::nextSerial () {
    static uint64_t last = 0;

    return ++last;
}

bool PathCurve::evaluate (float progress, glm::vec3& position, glm::vec3& tangent) const {
    position = glm::vec3 (0.0f);
    tangent = glm::vec3 (1.0f, 0.0f, 0.0f);

    if (this->m_samples.empty ()) {
	return false;
    }

    if (!std::isfinite (progress)) {
	progress = 0.0f;
    }

    progress = this->m_data.closed ? progress - std::floor (progress) : std::min (1.0f, std::max (0.0f, progress));

    const float distance = progress * this->m_samples.back ().length;
    const auto after = std::ranges::lower_bound (this->m_samples, distance, {}, &Sample::length);

    if (after == this->m_samples.begin () || after == this->m_samples.end ()) {
	const auto& sample = after == this->m_samples.end () ? this->m_samples.back () : *after;

	position = sample.position;
	tangent = sample.tangent;
	return true;
    }

    const auto& before = *(after - 1);
    const float span = after->length - before.length;
    const float t = span <= EPSILON ? 0.0f : (distance - before.length) / span;
    const glm::vec3 blended = before.tangent * (1.0f - t) + after->tangent * t;

    position = before.position * (1.0f - t) + after->position * t;
    tangent = lengthSquared (blended) <= EPSILON ? after->tangent : blended / std::sqrt (lengthSquared (blended));
    return true;
}
