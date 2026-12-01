#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "WallpaperEngine/Editor/TextureCompiler.h"

namespace WallpaperEngine::Editor {
// Character Sheet Creation (Puppet Sheet Creation) of the editor's Image Editing menu: the limbs of a character, each a
// picture with its own alpha, are padded, given a halo and packed into one texture that a puppet is made from
// (`finishCharacterSheetCreation`, wallpaperui `sub_1400DF2D0`, editor notes 33 and 55).
//
// All of it read from the decompile (editor notes 33 and 55, and the third pass of 2026-11-25 over the disassembly):
// border `(int) (0.125f * max ((w + h) >> 1))` within 30 and 200; every limb padded in place with zeros, its alpha
// thresholded at 1, optionally replaced by its convex hull (`fillPoly`), then grown by a sixteenth size pass (resized
// linearly, dilated by border / 16, resized back and added) and an elliptical dilation of the border's size
// (`getStructuringElement` MORPH_ELLIPSE); the limbs are sorted by the area of that padded mask, largest first
// (the sort's comparator is `area > area`); the first limb starts the sheet; the others are tried column by column
// (x outer, y inner, both below `sheet - limb`), a limb goes where its mask meets no occupied pixel, and its pixels
// are copied through its own mask (the halo's zero pixels included); no position means the sheet grows at the
// bottom by the limb's height when `lw + sw > lh + sh`, else at the right by the limb's width. The sort's
// instability for more than 32 limbs and the exact interpolation of the first (downward) resize are not modelled.

// pixels added around every limb: 1/8 of the largest limb's mean side, within 30 and 200
int sheetBorder (const std::vector<TextureImage>& limbs);

struct PaddedLimb {
    TextureImage colour;
    std::vector<uint8_t> mask;
};

// the picture padded by `border` transparent pixels and the mask of its silhouette (alpha above 1, optionally the
// convex hull) grown as described above; the halo's colour stays zero
PaddedLimb padLimb (const TextureImage& limb, int border, bool hull = true);

struct SheetPlacement {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    size_t limb = 0;
};

struct CharacterSheet {
    TextureImage image;
    std::vector<SheetPlacement> placements;
};

// packs padded limbs: sorted by the area of their mask (largest first), the first one starts the sheet, every other
// one goes to the first position (columns from the left, then rows from the top) where its mask meets no occupied
// pixel, and when there is none the sheet and its occupancy grow by the limb's height at the bottom or its width at
// the right and the limb is tried again
CharacterSheet packSheet (const std::vector<PaddedLimb>& limbs);

std::optional<CharacterSheet> makeCharacterSheet (const std::vector<TextureImage>& limbs);
}
