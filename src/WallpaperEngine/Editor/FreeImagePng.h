#pragma once

#include <cstdint>
#include <vector>

#include "WallpaperEngine/Editor/TextureCompiler.h"

namespace WallpaperEngine::Editor {
struct PngSave {
    // the red channel alone, with all five row filters and zlib's default strategy as FreeImage does below 16 bits
    bool grey = false;
    // PNG_Z_BEST_SPEED, deflate level 1
    bool fast = false;
};

// A PNG file as FreeImage 3.18 saves a 32 bit picture with PNG_DEFAULT (its libpng 1.6 and zlib 1.2.11): RGB when
// every alpha is 255, else RGBA, 8 bits, a pHYs of 72 dpi, rows filtered with None, Sub or Paeth (libpng's smallest sum
// of absolute values), deflated at level 6 with Z_FILTERED and libpng's window for small images, IDAT chunks of 8192
// bytes. `image` is top row first.
std::vector<uint8_t> freeImagePng (const TextureImage& image, PngSave save = {});
}
