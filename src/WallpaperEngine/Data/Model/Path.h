#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <glm/vec3.hpp>

#include "UserSetting.h"

namespace WallpaperEngine::Data::Model {
/** A point of a WE 2.9 path object: Bezier handles relative to the position */
struct PathPoint {
    glm::vec3 position { 0.0f };
    glm::vec3 incoming { 0.0f };
    glm::vec3 outgoing { 0.0f };
    /** 0 automatic handles, 1 mirrored, 2 free, 3 corner */
    int mode = 0;
    uint64_t id = 0;
};

struct PathData {
    bool closed = false;
    std::vector<PathPoint> points;
};

struct PathValue {
    size_t point = 0;
    glm::vec3 PathPoint::* part = &PathPoint::position;
    std::string key;
    UserSettingUniquePtr value;
};

/** false for a value the original does not take: the point stays where it was */
[[nodiscard]] bool storablePathValue (const glm::vec3& value);
/** the path with the values as they are now, nothing when none changed */
std::shared_ptr<const PathData> movedPath (const PathData& path, const std::vector<PathValue>& values);
}
