#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Render/TextureWrap.h"

using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Data::Assets;

TEST_CASE ("WE 2.9 texture address modes per axis") {
    CHECK (textureWrapS (0) == GL_REPEAT);
    CHECK (textureWrapT (0) == GL_REPEAT);
    CHECK (textureWrapS (TextureFlags_ClampU) == GL_CLAMP_TO_EDGE);
    CHECK (textureWrapT (TextureFlags_ClampU) == GL_REPEAT);
    CHECK (textureWrapS (TextureFlags_ClampV) == GL_REPEAT);
    CHECK (textureWrapT (TextureFlags_ClampV) == GL_CLAMP_TO_EDGE);
    CHECK (textureWrapS (TextureFlags_MirrorU) == GL_MIRRORED_REPEAT);
    CHECK (textureWrapT (TextureFlags_MirrorU) == GL_REPEAT);
    CHECK (textureWrapT (TextureFlags_MirrorV) == GL_MIRRORED_REPEAT);
    // clampuvs wins over a mirror flag, as in the compiler and WE's sampler
    CHECK (textureWrapS (TextureFlags_ClampUVs | TextureFlags_MirrorU) == GL_CLAMP_TO_EDGE);
    CHECK (textureWrapT (TextureFlags_ClampUVs | TextureFlags_MirrorV) == GL_CLAMP_TO_EDGE);
    CHECK ((TextureFlags_All & 0x780u) == 0x780u);
}
