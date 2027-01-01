#pragma once

#include <optional>
#include <string>
#include <vector>

#include "WallpaperEngine/Editor/TextureCompiler.h"

namespace WallpaperEngine::Editor {
// Texture channels of a puppet: pictures of the puppet's size that replace parts of it, drawn
// through the `puppettexturechannels` shader with a weight per channel. The editor (`finishTextureChannelEditing`,
// wallpaperui) finds the rectangles where a channel's picture differs from the base picture, packs
// those pieces into one atlas picture (`<name>_channelmap.png`) and records for every piece an element of the puppet
// source's `texturechannels[].channels[].elements`.

struct ChannelRect {
    int x0 = 0;
    int y0 = 0;
    // exclusive
    int x1 = 0;
    int y1 = 0;
};

// the rectangles of a channel picture that differ from the base picture: a pixel differs when a
// colour component is 2 or more away or the alpha differs (two transparent pixels are the same), the first such pixel
// of a row scan not inside a rectangle found before starts a rectangle that grows while a differing pixel touches the
// row below, the column to the right or the column to the left of it (corners included). Empty when the pictures differ
// in size.
std::vector<ChannelRect> channelCrops (const TextureImage& base, const TextureImage& channel);

struct ChannelElement {
    // the piece lies transposed in the atlas
    bool flipped = false;
    // in the puppet's picture space with y up (posy0 is the top edge of the piece: height - y0 of its rectangle)
    float posX0 = 0, posY0 = 0, posX1 = 0, posY1 = 0;
    // in the atlas, y up like the file (uvy0 = 1 - top / atlas height)
    float uvX0 = 0, uvY0 = 0, uvX1 = 0, uvY1 = 0;
};

struct ChannelAtlas {
    TextureImage image;
    std::vector<std::vector<ChannelElement>> elements;
};

// the atlas of the channels' pieces. Without `alphaWriting` the pixels of a piece that equal the base picture's colour
// become transparent (the original does this for a channel whose material turns alpha writing off); the packing is our
// own shelf packer, not the original's rectpack2D (any packing draws the same). Nothing (and `error` set) when a
// channel has another size than the base picture or the pieces do not fit in 8192 x 8192.
std::optional<ChannelAtlas> buildChannelAtlas (
    const TextureImage& base, const std::vector<TextureImage>& channels, bool alphaWriting, std::string* error = nullptr
);

TextureImage channelPicture (
    const TextureImage& base, const TextureImage& atlas, const std::vector<ChannelElement>& elements, bool alphaWriting
);
}
