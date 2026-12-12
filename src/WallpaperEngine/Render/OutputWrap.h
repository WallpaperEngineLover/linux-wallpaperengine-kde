#pragma once

#include <algorithm>
#include <cstdint>

#include "WallpaperEngine/Data/Assets/Texture.h"

namespace WallpaperEngine::Render {
// what the output shows where a wallpaper's frame does not reach (--clamp): its edge pixels, the corner colour or the
// frame again. The GL output quad, the CPU screenshot and the dma-buf export all go by this
enum class OutputWrap { Edge, Border, Repeat };

inline OutputWrap outputWrapOf (const uint32_t clampFlags) {
    if ((clampFlags & Data::Assets::TextureFlags_ClampUVs) != 0) {
	return OutputWrap::Edge;
    }

    return (clampFlags & Data::Assets::TextureFlags_ClampUVsBorder) != 0 ? OutputWrap::Border : OutputWrap::Repeat;
}

// a texture coordinate past the frame on that axis shows the corner colour
inline bool showsBorder (const double coordinate, const OutputWrap wrap) {
    return wrap == OutputWrap::Border && (coordinate < 0.0 || coordinate > 1.0);
}

// the texel a read past the frame takes: the frame again or its nearest edge
inline int wrappedTexel (const int index, const int size, const OutputWrap wrap) {
    return wrap == OutputWrap::Repeat ? ((index % size) + size) % size : std::clamp (index, 0, size - 1);
}
}
