#include "ParticleMeshCollision.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>

#include <glm/geometric.hpp>
#include <glm/mat3x3.hpp>
#include <glm/matrix.hpp>

using namespace WallpaperEngine::Render::Objects;

namespace {
constexpr float SLACK = 4.76837158203125e-07f;
constexpr uint32_t LEAF_SIZE = 4;

glm::vec3 lowOf (const ParticleMeshCollision::Triangle& triangle) {
    return glm::min (triangle.v0, glm::min (triangle.v0 + triangle.e1, triangle.v0 + triangle.e2));
}

glm::vec3 highOf (const ParticleMeshCollision::Triangle& triangle) {
    return glm::max (triangle.v0, glm::max (triangle.v0 + triangle.e1, triangle.v0 + triangle.e2));
}

bool segmentTouchesBox (const glm::vec3& start, const glm::vec3& step, const glm::vec3& low, const glm::vec3& high) {
    float enter = 0.0f;
    float leave = 1.0f;

    for (int axis = 0; axis < 3; axis++) {
	if (std::fabs (step[axis]) < 1e-20f) {
	    if (start[axis] < low[axis] || start[axis] > high[axis]) {
		return false;
	    }
	    continue;
	}

	float a = (low[axis] - start[axis]) / step[axis];
	float b = (high[axis] - start[axis]) / step[axis];

	if (a > b) {
	    std::swap (a, b);
	}

	enter = std::max (enter, a);
	leave = std::min (leave, b);

	if (enter > leave) {
	    return false;
	}
    }

    return true;
}

constexpr float TIGHT = 9.5367431640625e-07f;

// WE's point in triangle test on the plane (`sub_1402B29E0`): inside every edge up to a slack that grows with the
// distances
bool insideFace (const std::span<const glm::vec3> corners, const glm::vec3& normal, const glm::vec3& point) {
    for (size_t i = 0; i < corners.size (); i++) {
	const glm::vec3 edge = corners[(i + 1) % corners.size ()] - corners[i];
	const glm::vec3 inward = glm::cross (normal, edge);
	const glm::vec3 offset = point - corners[i];
	const float slack = TIGHT * glm::dot (glm::abs (inward), glm::abs (offset));

	if (glm::dot (inward, offset) < -slack) {
	    return false;
	}
    }

    return true;
}

// `sub_1402AC8A0`: when a point moving by `step` from `offset` (relative to the centre of a sphere or the axis of a
// cylinder, both cut down to what is across the axis) first comes within `radius2`; only from outside and moving in
std::optional<float>
firstContact (const glm::vec3& offset, const glm::vec3& step, float radius2, float reach2, float latest) {
    const float distance2 = glm::dot (offset, offset);
    const float outside = distance2 - radius2;

    if (!(distance2 <= reach2) || !(outside >= 0.0f)) {
	return std::nullopt;
    }

    const float closing = glm::dot (step, offset);

    if (!(closing < 0.0f)) {
	return std::nullopt;
    }

    const float scaled = glm::dot (step, step) * radius2;
    const glm::vec3 across = glm::cross (step, offset);
    const float discriminant = scaled - glm::dot (across, across);

    if (!(std::fabs (discriminant) <= std::numeric_limits<float>::max ()) || discriminant < -TIGHT * scaled) {
	return std::nullopt;
    }

    const float t = outside / (-closing + std::sqrt (std::max (discriminant, 0.0f)));

    if (!(t <= latest)) {
	return std::nullopt;
    }

    return t;
}
}

ParticleMeshCollision::ParticleMeshCollision (
    const std::vector<glm::vec3>& corners, const std::span<const uint32_t> parts
) {
    for (size_t i = 0; i + 2 < corners.size (); i += 3) {
	const glm::vec3 e1 = corners[i + 1] - corners[i];
	const glm::vec3 e2 = corners[i + 2] - corners[i];
	const glm::vec3 normal = glm::cross (e1, e2);

	if (normal == glm::vec3 (0.0f)) {
	    continue;
	}

	this->m_triangles.push_back ({ corners[i], e1, e2, normal, i / 3 < parts.size () ? parts[i / 3] : 0 });
    }

    if (!this->m_triangles.empty ()) {
	this->m_nodes.reserve (this->m_triangles.size () * 2 / LEAF_SIZE + 2);
	this->build (0, static_cast<uint32_t> (this->m_triangles.size ()));
    }
}

uint32_t ParticleMeshCollision::build (const uint32_t first, const uint32_t count) {
    const auto index = static_cast<uint32_t> (this->m_nodes.size ());
    this->m_nodes.push_back ({});

    glm::vec3 low (std::numeric_limits<float>::max ());
    glm::vec3 high (std::numeric_limits<float>::lowest ());
    glm::vec3 centreLow = low;
    glm::vec3 centreHigh = high;

    for (uint32_t i = first; i < first + count; i++) {
	const glm::vec3 triangleLow = lowOf (this->m_triangles[i]);
	const glm::vec3 triangleHigh = highOf (this->m_triangles[i]);
	const glm::vec3 centre = (triangleLow + triangleHigh) * 0.5f;

	low = glm::min (low, triangleLow);
	high = glm::max (high, triangleHigh);
	centreLow = glm::min (centreLow, centre);
	centreHigh = glm::max (centreHigh, centre);
    }

    // a little room, so a segment along a face still reaches it
    const glm::vec3 margin = glm::max (glm::abs (low), glm::abs (high)) * SLACK * 4.0f + glm::vec3 (SLACK);
    this->m_nodes[index].low = low - margin;
    this->m_nodes[index].high = high + margin;

    if (count <= LEAF_SIZE) {
	this->m_nodes[index].first = first;
	this->m_nodes[index].count = count;
	return index;
    }

    const glm::vec3 extent = centreHigh - centreLow;
    const int axis = extent.x >= extent.y && extent.x >= extent.z ? 0 : (extent.y >= extent.z ? 1 : 2);
    const uint32_t middle = first + count / 2;

    std::vector<std::pair<float, Triangle>> keyed;
    keyed.reserve (count);

    for (uint32_t i = first; i < first + count; i++) {
	const auto& triangle = this->m_triangles[i];
	keyed.emplace_back (lowOf (triangle)[axis] + highOf (triangle)[axis], triangle);
    }

    std::nth_element (keyed.begin (), keyed.begin () + count / 2, keyed.end (), [] (const auto& a, const auto& b) {
	return a.first < b.first;
    });

    for (uint32_t i = 0; i < count; i++) {
	this->m_triangles[first + i] = keyed[i].second;
    }

    this->build (first, middle - first);
    const uint32_t right = this->build (middle, first + count - middle);
    this->m_nodes[index].first = right;
    this->m_nodes[index].count = 0;
    return index;
}

namespace {
// the tree is split in the middle, so it is at most 32 deep and one node waits per level
struct NodeStack {
    std::array<uint32_t, 64> nodes { 0 };
    size_t count = 1;

    void push (const uint32_t node) { this->nodes[this->count++] = node; }
    uint32_t pop () { return this->nodes[--this->count]; }
};
}

template <typename Visit>
void ParticleMeshCollision::eachNear (
    const glm::vec3& start, const glm::vec3& step, const float reach, const Visit& visit
) const {
    NodeStack stack;

    while (stack.count > 0) {
	const uint32_t index = stack.pop ();
	const Node& node = this->m_nodes[index];

	if (!segmentTouchesBox (start, step, node.low - reach, node.high + reach)) {
	    continue;
	}

	if (node.count == 0) {
	    stack.push (index + 1);
	    stack.push (node.first);
	    continue;
	}

	for (uint32_t i = node.first; i < node.first + node.count; i++) {
	    const Triangle& triangle = this->m_triangles[i];

	    if (!this->isHidden (triangle)) {
		visit (triangle);
	    }
	}
    }
}

std::optional<ParticleMeshCollision::Hit>
ParticleMeshCollision::intersect (const glm::vec3& start, const glm::vec3& step, const bool mirrored) const {
    if (this->m_nodes.empty () || step == glm::vec3 (0.0f)) {
	return std::nullopt;
    }

    std::optional<Hit> best;
    float bestT = 1.0f;

    this->eachNear (start, step, 0.0f, [&] (const Triangle& triangle) {
	// a mirrored model swaps the edges, which turns the face around
	const glm::vec3& edgeA = mirrored ? triangle.e1 : triangle.e2;
	const glm::vec3& edgeB = mirrored ? triangle.e2 : triangle.e1;
	const glm::vec3 p = glm::cross (step, edgeA);
	const float determinant = glm::dot (p, edgeB);

	if (!(determinant > 0.0f) || !std::isfinite (determinant)) {
	    return;
	}

	const glm::vec3 offset = start - triangle.v0;
	const float u = glm::dot (offset, p);
	const float slack = determinant * SLACK;

	if (u < -slack || u > determinant + slack) {
	    return;
	}

	const glm::vec3 q = glm::cross (offset, edgeB);
	const float v = glm::dot (step, q);

	if (v < -slack || u + v > determinant + slack) {
	    return;
	}

	const float raw = glm::dot (edgeA, q) / determinant;

	if (raw < -SLACK || raw > 1.0f + SLACK) {
	    return;
	}

	const float t = std::clamp (raw, 0.0f, 1.0f);

	if (t <= bestT) {
	    bestT = t;
	    best = Hit { t, mirrored ? -triangle.normal : triangle.normal };
	}
    });

    return best;
}

namespace {
void sweepFace (
    const std::span<const glm::vec3> corners, const glm::vec3& start, const glm::vec3& step, const float radius,
    ParticleMeshCollision::SphereHit& best, bool& found
) {
    const float radius2 = radius * radius;
    const float step2 = glm::dot (step, step);
    const glm::vec3 face = glm::cross (corners[1] - corners[0], corners[2] - corners[0]);
    const float area = glm::length (face);

    if (!(area > 0.0f) || !std::isfinite (area)) {
	return;
    }

    const glm::vec3 normal = face / area;
    const glm::vec3 offset = start - corners[0];
    const float distance = glm::dot (normal, offset);
    const float rate = glm::dot (normal, step);

    // only from the front, and only when the sphere can reach the plane before the best hit so far
    if (!(distance >= 0.0f) || std::min (0.0f, rate * best.t) + distance > radius) {
	return;
    }

    // touching the plane and moving along it: nothing
    const float touchBand
	= std::min ((glm::dot (glm::abs (normal), glm::abs (offset)) + radius) * TIGHT, 0.01f * radius);

    if (std::fabs (distance - radius) <= touchBand && rate * rate <= step2 * 1.1920928955078125e-07f
	&& std::fabs (rate) <= (glm::dot (glm::abs (normal), glm::abs (step)) + radius) * TIGHT) {
	return;
    }

    const bool band = distance <= radius;

    if (band) {
	if (insideFace (corners, normal, start - distance * normal)) {
	    const float depth = radius - distance;

	    if (rate <= 0.0f && (depth != 0.0f || rate != 0.0f) && (best.t != 0.0f || best.depth < depth)) {
		best = { 0.0f, depth, normal };
		found = true;
	    }

	    return;
	}
    } else if (rate < 0.0f) {
	const float t = (radius - distance) / rate;

	if (t <= best.t && insideFace (corners, normal, start + t * step - radius * normal)) {
	    best = { t, 0.0f, normal };
	    found = true;
	    return;
	}
    }

    const bool moving = radius > 0.0f && step2 > 0.0f;

    if (!band && !moving) {
	return;
    }

    float closest2 = std::numeric_limits<float>::max ();
    glm::vec3 closestOffset (0.0f);
    float latest = best.t;
    const float reach2 = 4.0f * (latest * step2 * latest + radius2);
    std::optional<glm::vec3> movingNormal;

    for (size_t e = 0; e < corners.size (); e++) {
	const glm::vec3 edge = corners[(e + 1) % corners.size ()] - corners[e];
	const float length2 = glm::dot (edge, edge);
	const float inverse = length2 > 0.0f ? 1.0f / length2 : 0.0f;
	const glm::vec3 relative = start - corners[e];
	const float along = glm::dot (edge, relative) * inverse;

	if (band) {
	    const float clamped = std::clamp (along, 0.0f, 1.0f);
	    const glm::vec3 apart = relative - clamped * edge;
	    const float apart2 = glm::dot (apart, apart);

	    if (apart2 < closest2) {
		closest2 = apart2;
		closestOffset = apart;
	    }
	}

	if (!moving || !(radius2 < closest2)) {
	    continue;
	}

	const float alongRate = glm::dot (edge, step) * inverse;
	const float alongEnd = along + latest * alongRate;

	if (std::min (along, alongEnd) <= 1.0f && std::max (along, alongEnd) >= 0.0f) {
	    const auto side = firstContact (relative - along * edge, step - alongRate * edge, radius2, reach2, latest);

	    if (side) {
		const float at = along + *side * alongRate;

		if (distance + *side * rate >= 0.0f && at <= 1.0f && at >= 0.0f) {
		    latest = *side;
		    movingNormal = relative + *side * step - at * edge;
		}
	    }
	}

	const auto corner = firstContact (relative, step, radius2, reach2, latest);

	if (corner && distance + *corner * rate >= 0.0f) {
	    latest = *corner;
	    movingNormal = relative + *corner * step;
	}
    }

    if (band && closest2 <= radius2) {
	const float apart = std::sqrt (closest2);
	const float depth = radius - apart;
	const glm::vec3 away = apart > 0.0f ? closestOffset / apart : normal;
	const float towards = glm::dot (away, step);

	if (towards <= 0.0f && (depth != 0.0f || towards != 0.0f) && (best.t != 0.0f || best.depth < depth)) {
	    best = { 0.0f, depth, away };
	    found = true;
	}

	return;
    }

    if (movingNormal) {
	best = { latest, 0.0f, *movingNormal };
	found = true;
    }
}
}

std::optional<ParticleMeshCollision::SphereHit> ParticleMeshCollision::sweepSphere (
    const std::span<const glm::vec3> face, const glm::vec3& start, const glm::vec3& step, const float radius
) {
    SphereHit best { 1.0f, 0.0f, glm::vec3 (0.0f) };
    bool found = false;
    sweepFace (face, start, step, radius, best, found);
    return found ? std::optional (best) : std::nullopt;
}

std::optional<ParticleMeshCollision::SphereHit> ParticleMeshCollision::sweepSphere (
    const glm::vec3& start, const glm::vec3& step, const float radius, const ModelSpace& space
) const {
    if (this->m_nodes.empty () || step == glm::vec3 (0.0f) || !(radius >= 0.0f)) {
	return std::nullopt;
    }

    // the model space boxes grow by the radius taken to model space at its longest
    const float reach = radius * space.stretch;
    const glm::vec3 modelStart = glm::vec3 (space.toModel * glm::vec4 (start, 1.0f));
    const glm::vec3 modelStep = space.linear * step;

    SphereHit best { 1.0f, 0.0f, glm::vec3 (0.0f) };
    bool found = false;

    this->eachNear (modelStart, modelStep, reach, [&] (const Triangle& triangle) {
	const glm::vec3 corners[3] = { glm::vec3 (space.toParticles * glm::vec4 (triangle.v0, 1.0f)),
				       glm::vec3 (space.toParticles * glm::vec4 (triangle.v0 + triangle.e1, 1.0f)),
				       glm::vec3 (space.toParticles * glm::vec4 (triangle.v0 + triangle.e2, 1.0f)) };

	sweepFace (corners, start, step, radius, best, found);
    });

    if (!found) {
	return std::nullopt;
    }

    return best;
}

ParticleCollisionSlice
ParticleCollisionSlice::next (float& phase, const float dt, const float precision, const uint32_t maxParticles) {
    ParticleCollisionSlice slice;

    if (!(precision > dt)) {
	phase = 0.0f;
	return slice;
    }

    // WE's particle arrays hold whole groups of four
    const uint32_t capacity = (maxParticles + 3u) & ~3u;
    const uint32_t groups = std::min<uint32_t> (capacity >> 2, 32);
    slice.period = groups == 32 ? 128 : capacity;
    const float previous = phase;
    float next = dt / precision + previous;
    const bool wrapped = next >= 1.0f;

    if (wrapped) {
	next -= 1.0f;
    }

    phase = next;
    const auto start = static_cast<int> (static_cast<float> (groups) * previous);
    const int end = static_cast<int> (static_cast<float> (groups) * next) + (wrapped ? static_cast<int> (groups) : 0);
    slice.first = 4 * static_cast<uint32_t> (start);
    slice.length = 4 * static_cast<uint32_t> (std::max (0, end - start));
    return slice;
}

bool ParticleCollisionSlice::tests (const uint32_t index, const bool cursorMoved) const {
    if (this->period == 0 || cursorMoved) {
	return true;
    }

    return this->length != 0 && (index + this->period - this->first % this->period) % this->period < this->length;
}
