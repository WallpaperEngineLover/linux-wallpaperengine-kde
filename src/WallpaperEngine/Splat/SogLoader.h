#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace WallpaperEngine::Splat {
struct DecodedImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
};

DecodedImage decodeWebP (const std::string& bytes);

struct SplatCloud {
    uint32_t count = 0;
    uint32_t textureWidth = 0;
    uint32_t textureHeight = 0;

    // xyz = center, w = the splat's RGBA8 color (r in the low byte) stored as a raw uint32 bit pattern
    std::vector<float> centerAndColor;
    std::vector<float> rotation;
    std::vector<float> scale;
};

using FileReader = std::function<std::string (const std::string& name)>;

SplatCloud loadSog (const std::string& meta, const FileReader& readFile);
}
