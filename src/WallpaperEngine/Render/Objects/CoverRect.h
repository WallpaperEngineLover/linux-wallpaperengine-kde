#pragma once

#include <glm/glm.hpp>

namespace WallpaperEngine::Render::Objects {
inline glm::vec4 coverRect (float textureAspect, float layerAspect, const glm::vec2& uvScale) {
    const glm::vec2 cover = textureAspect > layerAspect ? glm::vec2 (layerAspect / textureAspect, 1.0f)
							: glm::vec2 (1.0f, textureAspect / layerAspect);

    return glm::vec4 (
	0.5f * (1.0f - cover.x) * uvScale.x, 0.5f * (1.0f - cover.y) * uvScale.y, 0.5f * (1.0f + cover.x) * uvScale.x,
	0.5f * (1.0f + cover.y) * uvScale.y
    );
}
}
