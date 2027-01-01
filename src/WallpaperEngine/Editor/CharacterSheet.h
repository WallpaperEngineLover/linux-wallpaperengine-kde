#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "WallpaperEngine/Editor/TextureCompiler.h"

namespace WallpaperEngine::Editor {
// The character sheet packer of Wallpaper Engine 2.9 (Puppet Sheet Creation and the PSD puppet import): every
// picture is cut to its visible pixels, given a transparent border and a halo, and the halos are packed into one
// texture. All of it follows the original editor, including its quirks:
// - border `(int) (max ((w + h) >> 1) * 0.0625f)` within 16 and 100, from the pictures' full sizes;
// - the cut is max - min wide and high over the pixels with alpha above 0 (the last visible column and row fall
//   off); the loader paints the colours of the pixels with alpha 0 or 1 first (64 x 64 Telea, see bleedTransparent);
// - the halo is the alpha above 1, filled to its convex hull (findContours + convexHull + fillPoly), dilated by an
//   ellipse of the border's size, or for a picture over 512 on both sides grown at a sixteenth of the size and added;
// - larger halo first (insertion sort below 33 pictures), the first one at 0 0, the others at the first free spot
//   with x outer and y inner, both inclusive; no spot grows the sheet at the bottom by the picture's height when
//   `w + W > h + H`, else at the right by its width; the placement after a growth cuts the whole sheet to its visible
//   pixels and pads it again (same rules, no hull), which moves every placement;
// - placements are clipped to the final sheet. A reservation (PSD appearances) makes the picture's halo the whole
//   union of its padded picture and the reserved rectangle, and turns the re-cutting off.
struct SheetRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool operator== (const SheetRect&) const = default;
};

struct SheetSource {
    std::string id;
    TextureImage image;
    int offsetX = 0;
    int offsetY = 0;
    // the reserved part of the source, in the same coordinates; width or height <= 0: none
    SheetRect reservation;
    std::optional<std::array<float, 2>> pivot;
    // the anchor: the visible pixel nearest to the alpha's centroid (Puppet Sheet Creation asks for it)
    bool anchor = false;
};

inline bool fail (std::string* error, const char* message) {
    if (error != nullptr) {
	*error = message;
    }

    return false;
}

struct SheetPlacement {
    std::string id;
    SheetRect source;
    SheetRect destination;
    std::optional<std::array<float, 2>> pivot;
    std::optional<std::array<float, 4>> anchor;
};

// the layout of an existing locked sheet: placements by id stay where they were
struct LockedSheet {
    int width = 0;
    int height = 0;
    std::vector<SheetPlacement> placements;
};

struct CharacterSheet {
    TextureImage image;
    std::vector<SheetPlacement> placements;
    int border = 0;
};

int sheetBorder (const std::vector<TextureImage>& pictures);

// packs the pictures; nullopt with WE's message in `error` when it refuses
std::optional<CharacterSheet>
packSheet (std::vector<SheetSource> sources, std::string* error = nullptr, const LockedSheet* locked = nullptr);

// WE's picture loader paints the colours of the pixels with alpha 0 or 1 from a 64 x 64 copy painted over (Telea,
// radius 8) where its alpha is 8 or less, scaled back up, on FreeImage's bottom-up rows
void bleedTransparent (TextureImage& image);

namespace SheetDetail {
    // the pixels a picture keeps after the cut (alpha above 0, max - min wide and high), and where the cut starts
    struct Cut {
	TextureImage image;
	int x = 0;
	int y = 0;
    };
    Cut cutVisible (const TextureImage& image);

    std::vector<uint8_t> halo (const TextureImage& padded, int border, bool hull);
}
}
