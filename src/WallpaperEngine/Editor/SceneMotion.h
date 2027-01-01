#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace WallpaperEngine::Editor {
// whether anything in a scene moves, what the original asks about before a wallpaper goes to the Workshop: a script or
// an animation, a particle layer, an effect, a clip, a moving camera or a picture with frames. `moving` answers that
// for the picture of an image layer (its model file)
bool sceneMoves (
    const nlohmann::json& scene, const nlohmann::json& project,
    const std::function<bool (const std::string& model)>& moving
);
// a .tex with frames or a video in it
bool textureMoves (const std::vector<uint8_t>& tex);
}
