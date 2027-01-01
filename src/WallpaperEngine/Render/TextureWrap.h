#pragma once

#include <GL/glew.h>
#include <cstdint>

#include "WallpaperEngine/Data/Assets/Texture.h"

namespace WallpaperEngine::Render {
/** WE 2.9's sampler: an axis clamps with clampuvs or its own clamp flag, else mirrors with its mirror flag, else
 *  repeats */
[[nodiscard]] inline GLint textureWrap (const uint32_t flags, const uint32_t clamp, const uint32_t mirror) {
    if (flags & (Data::Assets::TextureFlags_ClampUVs | clamp)) {
	return GL_CLAMP_TO_EDGE;
    }

    return (flags & mirror) ? GL_MIRRORED_REPEAT : GL_REPEAT;
}

[[nodiscard]] inline GLint textureWrapS (const uint32_t flags) {
    return textureWrap (flags, Data::Assets::TextureFlags_ClampU, Data::Assets::TextureFlags_MirrorU);
}

[[nodiscard]] inline GLint textureWrapT (const uint32_t flags) {
    return textureWrap (flags, Data::Assets::TextureFlags_ClampV, Data::Assets::TextureFlags_MirrorV);
}
}
