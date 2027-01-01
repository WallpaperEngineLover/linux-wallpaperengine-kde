#pragma once

#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "WallpaperEngine/Render/Objects/TextLayout.h"
#include "WallpaperEngine/Render/PathCurve.h"

namespace WallpaperEngine::Render {
struct PathTextSettings {
    float progress = 1.0f;
    bool alignStart = true;
    bool alignEnd = true;
    bool turn = true;

    bool operator== (const PathTextSettings&) const = default;
};

struct PathTextPlacement {
    glm::vec2 position { 0.0f };
    glm::vec2 direction { 1.0f, 0.0f };
    bool visible = false;

    bool operator== (const PathTextPlacement&) const = default;
};

/** WE 2.9's text along a path: the text's extent slides along the path like a fitted image, every group sits at its
 * centre's distance; on an open path groups past either end are hidden */
std::vector<PathTextPlacement>
placePathText (const PathCurve& curve, const Objects::TextLayoutResult& layout, const PathTextSettings& settings);

glm::vec2 pathTextVertex (
    const Objects::TextPathGroup& group, const PathTextPlacement& placement, const glm::vec2& vertex, float lineOffset
);

/** the path's extent in x and y (min x, min y, max x, max y) */
glm::vec4 pathBounds (const PathCurve& curve);
} // namespace WallpaperEngine::Render
