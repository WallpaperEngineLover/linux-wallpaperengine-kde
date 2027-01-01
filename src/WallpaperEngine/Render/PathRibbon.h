#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include <glm/glm.hpp>

#include "PathCurve.h"

namespace WallpaperEngine::Render {
struct PathRange {
    float start;
    float end;
};

/** the part of the path a fitted length covers, sliding from the start to the end with the progress */
PathRange pathFittedRange (float pathLength, bool closed, float progress, float length, bool alignStart, bool alignEnd);

/** WE 2.9's path deformed image: two vertices per path sample across the ribbon */
struct PathRibbonVertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec4 tangent;
    glm::vec2 texCoord;
    /** x: the distance along the path, the shader drops what lies before 0 or past the reveal */
    glm::vec2 pathDistance;
};

/** pathdeformorientation 1 in a perspective scene: the ribbon turns its face to the eye */
struct PathRibbonFacing {
    glm::mat4 world;
    glm::vec3 eye;

    bool operator== (const PathRibbonFacing&) const = default;
};

struct PathRibbonSettings {
    int mode = 0;
    float progress = 1.0f;
    bool alignStart = true;
    bool alignEnd = true;
    /** the image's height and width stand in for a width or length of 0 or less */
    float width = 0.0f;
    float length = 0.0f;
    float feather = 0.0f;
    std::optional<PathRibbonFacing> facing;

    bool operator== (const PathRibbonSettings&) const = default;
};

struct PathRibbon {
    std::vector<PathRibbonVertex> vertices;
    std::vector<uint32_t> indices;
    /** g_PathDeformationReveal */
    glm::vec2 reveal { -1.0f, 0.0f };

    /** texture coordinate of the nearest triangle under the cursor, parts the shader drops don't count */
    [[nodiscard]] std::optional<glm::vec2> pick (const glm::mat4& mvp, const glm::vec2& ndc) const;
};

/** empty when the path has no length to lay the image on or the ribbon has no size */
[[nodiscard]] PathRibbon
buildPathRibbon (const PathCurve& curve, const PathRibbonSettings& settings, const glm::vec2& imageSize);
}
