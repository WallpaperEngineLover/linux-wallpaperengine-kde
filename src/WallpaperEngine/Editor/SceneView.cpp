#include "SceneView.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/matrix.hpp>

namespace WallpaperEngine::Editor::SceneView {
namespace {
    constexpr double TURN = -0.007;
    constexpr double ROLL = -0.01;
    constexpr double EQUALLY_NEAR = 0.001;
    constexpr double PARALLEL = 1e-9;

    glm::dvec3 rotated (const glm::dvec3& vector, double angle, const glm::dvec3& axis) {
	return glm::dvec3 (glm::rotate (glm::dmat4 (1.0), angle, axis) * glm::dvec4 (vector, 0.0));
    }

    bool before (const Hit& left, const Hit& right) {
	if (left.around != right.around) {
	    return right.around;
	}

	return std::abs (left.distance - right.distance) >= EQUALLY_NEAR && left.distance < right.distance;
    }
}

Camera turned (const Camera& camera, double x, double y) {
    const glm::dvec3 up (0.0, 1.0, 0.0);
    const double distance = glm::distance (camera.eye, camera.centre);

    if (!(distance > 0.0)) {
	return camera;
    }

    const glm::dvec3 forward = rotated ((camera.centre - camera.eye) / distance, x * TURN, up);
    glm::dvec3 right = glm::cross (forward, up);

    right.y = 0.0;

    if (!(glm::length (right) > 0.0)) {
	return camera;
    }

    const double steep = glm::degrees (std::acos (std::clamp (forward.y, -1.0, 1.0)));
    const double wanted = steep - glm::degrees (y * TURN);
    const double lift = glm::radians (steep - std::clamp (wanted, 1.0, 179.0));
    const glm::dvec3 tilted = rotated (forward, lift, glm::normalize (right));
    const glm::dvec3 level = forward - up * glm::dot (forward, up);
    const bool turnedOver = glm::dot (level, level) > 0.0 && glm::dot (level, tilted) <= 0.0;

    return { camera.eye, camera.eye + (turnedOver ? forward : tilted) * distance, up };
}

Camera rolled (const Camera& camera, double x) {
    const glm::dvec3 forward = camera.centre - camera.eye;

    if (!(glm::length (forward) > 0.0)) {
	return camera;
    }

    return { camera.eye, camera.centre, rotated (camera.up, x * ROLL, glm::normalize (forward)) };
}

std::vector<Hit> hitBoxes (const Ray& ray, const std::vector<Box>& boxes) {
    std::vector<Hit> hits;

    for (const Box& box : boxes) {
	if (std::abs (glm::determinant (box.place)) < std::numeric_limits<double>::min ()) {
	    continue;
	}

	const glm::dmat4 back = glm::inverse (box.place);
	const glm::dvec3 from (back * glm::dvec4 (ray.from, 1.0));
	const glm::dvec3 along (back * glm::dvec4 (ray.along, 0.0));
	double enter = -std::numeric_limits<double>::infinity ();
	double leave = std::numeric_limits<double>::infinity ();

	for (int axis = 0; axis < 3; axis++) {
	    if (std::abs (along[axis]) < std::numeric_limits<double>::min ()) {
		if (from[axis] < box.low[axis] || from[axis] > box.high[axis]) {
		    leave = -std::numeric_limits<double>::infinity ();
		}

		continue;
	    }

	    const double first = (box.low[axis] - from[axis]) / along[axis];
	    const double second = (box.high[axis] - from[axis]) / along[axis];

	    enter = std::max (enter, std::min (first, second));
	    leave = std::min (leave, std::max (first, second));
	}

	if (leave >= 0.0 && enter <= leave) {
	    hits.push_back ({ box.id, std::max (enter, 0.0), enter < 0.0 });
	}
    }

    return hits;
}

std::vector<int> clickOrder (std::vector<Hit> hits) {
    std::vector<int> layers;

    std::reverse (hits.begin (), hits.end ());

    // the rule has a tolerance, which is no order std::sort could take
    for (size_t i = 1; i < hits.size (); i++) {
	for (size_t at = i; at > 0 && before (hits[at], hits[at - 1]); at--) {
	    std::swap (hits[at], hits[at - 1]);
	}
    }

    layers.reserve (hits.size ());

    for (const Hit& hit : hits) {
	layers.push_back (hit.id);
    }

    return layers;
}

void Steps::start (int selected) {
    m_taken.clear ();

    if (selected >= 0) {
	m_taken.insert (selected);
    }
}

int Steps::next (const std::vector<int>& layers, int selected) {
    if (layers.empty ()) {
	return -1;
    }

    auto found = std::find_if (layers.begin (), layers.end (), [this] (int id) { return !m_taken.contains (id); });

    if (found == layers.end ()) {
	m_taken.clear ();
	found = std::find_if (layers.begin (), layers.end (), [selected] (int id) { return id != selected; });
    }

    const int id = found != layers.end () ? *found : layers.front ();

    m_taken.insert (id);

    return id;
}

std::optional<double> alongAxis (const Ray& ray, const glm::dvec3& origin, const glm::dvec3& axis) {
    const glm::dvec3 apart = ray.from - origin;
    const double a = glm::dot (axis, axis);
    const double b = glm::dot (axis, ray.along);
    const double c = glm::dot (ray.along, ray.along);
    const double size = a * c - b * b;

    if (size <= PARALLEL * a * c) {
	return std::nullopt;
    }

    return (c * glm::dot (axis, apart) - b * glm::dot (ray.along, apart)) / size;
}

std::pair<glm::dvec3, glm::dvec3> acrossAxis (const glm::dvec3& axis) {
    const glm::dvec3 other = std::abs (axis.y) < 0.9 * glm::length (axis) ? glm::dvec3 (0, 1, 0) : glm::dvec3 (0, 0, 1);
    const glm::dvec3 first = glm::normalize (glm::cross (other, axis));

    return { first, glm::normalize (glm::cross (axis, first)) };
}

std::optional<double> aroundAxis (const Ray& ray, const glm::dvec3& origin, const glm::dvec3& axis) {
    const double facing = glm::dot (ray.along, axis);

    if (std::abs (facing) <= PARALLEL * glm::length (ray.along) * glm::length (axis)) {
	return std::nullopt;
    }

    const double distance = glm::dot (origin - ray.from, axis) / facing;
    const auto [first, second] = acrossAxis (axis);
    const glm::dvec3 at = ray.from + ray.along * distance - origin;

    return distance > 0.0 ? std::optional (std::atan2 (glm::dot (at, second), glm::dot (at, first))) : std::nullopt;
}
}
