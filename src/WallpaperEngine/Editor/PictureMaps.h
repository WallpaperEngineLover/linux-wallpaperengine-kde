#pragma once

#include <array>
#include <filesystem>
#include <set>

#include "ImageOps.h"
#include "TextureCompiler.h"

// What the Quick Effects need to know about a picture, read out of it with the models of Wallpaper Engine's assets the
// way its resourcecompiler64 does (-generateDepthMap, -generateSegmentation). All of them throw when ONNX Runtime or a
// model is missing
namespace WallpaperEngine::Editor::PictureMaps {
bool available (const std::filesystem::path& assets);

struct DepthOptions {
    float outline = 2.0f;
    bool contrast = true;
    bool invert = false;
};

// grey: white is near
TextureImage
depthMap (const std::filesystem::path& assets, const TextureImage& picture, const DepthOptions& options = {});

// the depth as wallpaperui keeps it for a character sheet (source_depth.exr): no outline, 0 far .. 1 near
ImageOps::Field depthField (const std::filesystem::path& assets, const TextureImage& picture);

// grey: white where the picture shows one of the classes (numbers of ADE20K), soft at the edges by `feather` of the
// height and weaker towards the top. Empty when there is nothing of them
TextureImage classMask (
    const std::filesystem::path& assets, const TextureImage& picture, const std::set<int>& classes, float feather,
    float topStrength
);

struct Sky {
    TextureImage mask;
    TextureImage texture;
    // x, y, width, height in the picture
    std::array<int, 4> bounds {};
};

// `erosion`: how much of the sky's edge is painted anew, of the picture's height. An empty mask without a sky
Sky sky (const std::filesystem::path& assets, const TextureImage& picture, const std::set<int>& classes, float erosion);
}
