#pragma once

#include <optional>
#include <string>
#include <vector>

#include "WallpaperEngine/Editor/CharacterSheet.h"
#include "WallpaperEngine/Editor/ImageOps.h"

namespace WallpaperEngine::Editor {
// The depth map of a character sheet (Wallpaper Engine 2.9's `<sheet>_depth.exr`): the source picture's depth cut out
// for every placement, re-estimated where a limb's depth fill masks say the picture shows something else, then the
// rim of every opaque island smoothed outwards over the whole sheet. Follows wallpaperui 2.9.74:
// - a placement copies the source depth under its picture's alpha (alpha above 0);
// - fill masks (their alpha added) closed by a 3 x 3 ellipse, kept inside the alpha, grown by an ellipse of radius
//   max (1, round (min (w, h) * 10 / 518)); that region takes the depth of the nearest pixel outside it, smoothed;
// - the covered sheet is eroded by radius max (1, round (min (w, h) * 2 / 518)) (an island that vanishes keeps the
//   pixel farthest inside it), and everything outside the eroded part is filled and smoothed the same way;
// - "smoothed": per 8-connected region, a Gaussian pyramid of the nearest fill (up to 14 levels, until the region's
//   reach) sampled by each pixel's distance to the known pixels, then eased into a 5 x 5 blur.
struct SheetDepthImage {
    std::string id;
    TextureImage image;
    std::vector<TextureImage> fills;
};

struct SheetDepthInput {
    // the source picture's size and its depth (0 far .. 1 near)
    int width = 0;
    int height = 0;
    ImageOps::Field sourceDepth;
    TextureImage sheet;
    std::vector<SheetDepthImage> images;
    std::vector<SheetPlacement> placements;
};

std::optional<ImageOps::Field> sheetDepth (const SheetDepthInput& input, std::string* error = nullptr);

namespace SheetDepthDetail {
    // every pixel takes the value of its nearest known pixel (5 x 5 chamfer); `distance` gets the distance to it
    ImageOps::Field nearestFill (const ImageOps::Gray& known, const ImageOps::Field& values, ImageOps::Field& distance);

    // re-estimates the pixels of `unknown` in `filled` (the nearest fill) from a pyramid, by their distance
    ImageOps::Field
    smooth (const ImageOps::Gray& unknown, const ImageOps::Field& distance, const ImageOps::Field& filled);
}
}
