#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "WallpaperEngine/Editor/TextureCompiler.h"

namespace WallpaperEngine::Editor {
struct TexturePicture {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
    std::vector<uint8_t> encoded;
};

// nothing for a file that is not a texture or a format without a decoder (float and 16 bit formats, BC7, video,
// animated sheets are the first frame)
std::optional<TexturePicture> previewTexture (const std::vector<uint8_t>& tex);

struct TextureInfo {
    int width = 0;
    int height = 0;
    int paddedWidth = 0;
    int paddedHeight = 0;
    int mipmaps = 0;
    bool clampUvs = false;
    bool pointFilter = false;
    bool animated = false;
    TextureEncoding encoding = TextureEncoding::Rgba8888;
    bool writable = false;
};

std::optional<TextureInfo> describeTexture (const std::vector<uint8_t>& tex);
}
