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

// `encoded` holds the bytes of a level that is a file no picture decoder reads (a video), else the pixels are in
// `rgba`; nothing for a file that is not a texture or a format without a decoder (float and 16 bit formats, video). An
// animated texture gives its first sheet with all the frames on it. A texture of two channels is shown as the grey of
// its first; `channels` keeps both, in red and green, for pixels that are changed or go into a texture again
std::optional<TexturePicture> previewTexture (const std::vector<uint8_t>& tex, bool channels = false);

// The picture a puppet on an animated texture is cut from: one frame large, every pixel from the frame that covers it
// most. Nothing for a texture with fewer than two frames; throws like the original's compiler when a frame reaches
// outside its sheet
std::optional<TextureImage> mergedFrames (const std::vector<uint8_t>& tex);

// what is left of `image` in the texture `options` make of it (block compression changes the soft edges). The original
// cuts a puppet's mesh and shapes from its compiled sheet
TextureImage compiledPicture (const TextureImage& image, TextureOptions options);

struct TextureInfo {
    int width = 0;
    int height = 0;
    int paddedWidth = 0;
    int paddedHeight = 0;
    int mipmaps = 0;
    bool clampUvs = false;
    bool clampU = false;
    bool clampV = false;
    bool mirrorU = false;
    bool mirrorV = false;
    bool pointFilter = false;
    bool animated = false;
    int frameWidth = 0;
    int frameHeight = 0;
    TextureEncoding encoding = TextureEncoding::Rgba8888;
    bool writable = false;
};

std::optional<TextureInfo> describeTexture (const std::vector<uint8_t>& tex);

TextureOptions optionsOf (const TextureInfo& info);
}
