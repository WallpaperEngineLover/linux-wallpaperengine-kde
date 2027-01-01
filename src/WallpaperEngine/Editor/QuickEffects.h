#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "PictureMaps.h"
#include "TextureCompiler.h"

// WE 2.9's Quick Effects: a picture becomes a scene of its own with effects of a catalogue on it
// (assets/quickeffects/quickeffects.json), each with its sliders among the wallpaper's properties
namespace WallpaperEngine::Editor::QuickEffects {
struct Effect {
    std::string id;
    std::string text;
    bool needsDepth = false;
    bool needsWater = false;
    bool needsSky = false;
    // works without the depth map too, the particles then fall through the picture
    bool usesDepth = false;
};

std::vector<Effect> catalogue (const std::filesystem::path& assets);

struct Maps {
    // grey: white is near
    std::optional<TextureImage> depth;
    // grey: white is water
    std::optional<TextureImage> water;
    std::optional<PictureMaps::Sky> sky;
};

// the maps the effects want and `given` does not have, made with the catalogue's settings. Throws when the picture
// shows no water or sky, or without ONNX Runtime (PictureMaps::available)
Maps makeMaps (
    const std::filesystem::path& assets, const TextureImage& picture, const std::vector<std::string>& effects,
    Maps given = {}
);

struct Project {
    nlohmann::json scene;
    nlohmann::json project;
    std::map<std::string, std::vector<uint8_t>> files;
};

// `pictureFile`: the file the picture was read from, kept next to its texture (a PNG is made without one)
Project build (
    const std::filesystem::path& assets, const std::string& title, const TextureImage& picture,
    const std::vector<std::string>& effects, const Maps& maps, const std::vector<uint8_t>& pictureFile = {}
);

// a value of the scene by the catalogue's paths ("baselayer.effect.passes[0].constantshadervalues.sens"): `effect`
// picks the objects and effects made for it; nullptr when a part is missing, the last one is made with `create`
nlohmann::json* resolve (nlohmann::json& scene, const std::string& effect, const std::string& path, bool create);
}
