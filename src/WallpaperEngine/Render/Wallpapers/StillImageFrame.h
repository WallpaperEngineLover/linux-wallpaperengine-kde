#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace WallpaperEngine::Render::Wallpapers::StillImageFrame {
/** x0, y0, x1, y1 in pixels, y counted from the bottom row like a Windows DIB */
struct Rect {
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;

    bool operator== (const Rect&) const = default;
};

struct Placement {
    Rect source;
    Rect destination;
};

/**
 * WE's layout of a picture in a window: mode 0 cover, 1 fit, 2 stretch, 3 center, 4 free; alignment is
 * { x, y, zoom, position } as fractions (the properties / 100). Integer rectangles like the original, so a fit picture
 * may be a pixel or two wider than its exact aspect
 */
Placement place (
    int windowWidth, int windowHeight, int pictureWidth, int pictureHeight, int mode,
    const std::array<float, 4>& alignment
);

/**
 * The whole window as WE paints a picture wallpaper: rows bottom up, 4 bytes a pixel in the picture's channel order,
 * alpha 255. The background is filled with `fill` first; `pictureBottomUp` is the decoded picture with its rows
 * already turned bottom up
 */
std::vector<uint8_t> paint (
    const std::vector<uint8_t>& pictureBottomUp, int pictureWidth, int pictureHeight, int windowWidth, int windowHeight,
    int mode, const std::array<float, 4>& alignment, const std::array<uint8_t, 3>& fill
);

/**
 * WE's picture loader (FreeImage, no PNG_IGNOREGAMMA) applies a PNG's gAMA chunk: the file gamma * 100000, 0 when
 * there is none or an sRGB chunk says it is sRGB. (EXIF orientation is decodeImageRGBA's already.)
 */
uint32_t pngFileGamma (const std::string& file);
/** libpng's 8 bit gamma table for a file gamma against FreeImage's screen gamma of 2.2, colour channels only */
void correctGamma (std::vector<uint8_t>& pixels, uint32_t fileGamma);

void scale (const uint8_t* source, int sourceStride, const Rect& from, uint8_t* out, int outStride, const Rect& to);
}
