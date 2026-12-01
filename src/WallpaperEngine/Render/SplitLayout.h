#pragma once

#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "WallpaperEngine/Application/ApplicationContext.h"

namespace WallpaperEngine::Render {
[[nodiscard]] std::vector<glm::ivec4> splitSlotRects (
    const glm::ivec2& size, const std::vector<float>& aspects,
    Application::ApplicationContext::SplitScreen::Layout layout, bool yUp
);
}
