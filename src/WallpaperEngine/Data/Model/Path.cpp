#include "Path.h"

#include <memory>

#include "DynamicValue.h"

#include <glm/common.hpp>
#include <glm/vector_relational.hpp>

namespace WallpaperEngine::Data::Model {
bool storablePathValue (const glm::vec3& value) {
    return glm::all (glm::lessThanEqual (glm::abs (value), glm::vec3 (100000000.0f)));
}

std::shared_ptr<const PathData> movedPath (const PathData& path, const std::vector<PathValue>& values) {
    std::shared_ptr<PathData> moved;

    for (const auto& value : values) {
	const glm::vec3 now = value.value->value->getVec3 ();

	if (value.point >= path.points.size () || path.points[value.point].*value.part == now
	    || !storablePathValue (now)) {
	    continue;
	}

	if (moved == nullptr) {
	    moved = std::make_shared<PathData> (path);
	}

	PathPoint& point = moved->points[value.point];

	point.*value.part = now;

	if (point.mode == 1) {
	    point.incoming = -point.outgoing;
	}
    }

    return moved;
}
}
