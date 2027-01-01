#pragma once

#include <cstdint>
#include <vector>

#include "WallpaperEngine/Editor/TextureCompiler.h"

namespace WallpaperEngine::Editor {
// Foreground Separation of the editor's Image Editing menu: the user marks a few pixels as foreground and background,
// the rest is decided from the colours (a colour mixture model of each side, as in GrabCut, and a relaxation that
// follows the edges of the picture), and the layer is split into the picture without the foreground and a layer of the
// foreground alone. The original's window does the same job with its own algorithm; its settings (mask tolerance,
// quality level, fill gaps, smoothing) are the ones named here.
enum class SeparationMark : uint8_t { None = 0, Foreground = 1, Background = 2 };

struct SeparationSettings {
    // 0 to 100, 50 is neutral: higher takes more of the uncertain pixels into the foreground, lower fewer
    int tolerance = 50;
    // 1 to 5: more rounds of refitting the colour models and a finer working size; slower
    int quality = 3;
    // 0 to 100: closes holes and gaps of the mask
    int fillGaps = 0;
    // 0 to 100: softens the edge of the mask
    int smoothing = 0;
};

struct SeparationMask {
    int width = 0;
    int height = 0;
    // width * height, 0 background to 255 foreground
    std::vector<uint8_t> alpha;
};

// marks as the original keeps them in a picture: foreground white, background black, nothing elsewhere
TextureImage pictureOfMarks (const std::vector<uint8_t>& marks, int width, int height);
std::vector<uint8_t> marksOfPicture (const TextureImage& picture);

// `marks` has one SeparationMark per pixel of the image (empty = none); without a foreground mark the mask is empty
SeparationMask separateForeground (
    const TextureImage& image, const std::vector<uint8_t>& marks, const SeparationSettings& settings = {}
);

TextureImage foregroundOf (const TextureImage& image, const SeparationMask& mask);

TextureImage backgroundWithout (const TextureImage& image, const SeparationMask& mask, bool transparent);
}
