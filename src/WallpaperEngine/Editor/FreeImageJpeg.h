#pragma once

#include <cstdint>
#include <vector>

#include "WallpaperEngine/Editor/TextureCompiler.h"

namespace WallpaperEngine::Editor {
// A JPEG file as FreeImage 3.18 saves a 24 bit picture with the texture compiler's flags (quality 100, 4:2:0,
// optimized Huffman tables, baseline: no markers) through IJG libjpeg 10. `image` is top row first, alpha dropped.
std::vector<uint8_t> freeImageJpeg (const TextureImage& image);
}
