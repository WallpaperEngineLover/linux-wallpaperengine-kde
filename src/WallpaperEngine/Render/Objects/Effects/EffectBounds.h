#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include <glm/vec2.hpp>

// --effect-bounds: an effect pass whose shader leaves the picture alone where its opacity mask is zero only has to
// draw where the mask isn't. The table names the shaders that do (by the digest of their files, a wallpaper can ship
// its own shaders/effects/shake.frag), which mask slot gates them and how far they sample from a neighbour.
namespace WallpaperEngine::Render::Objects::Effects::EffectBounds {

enum class Reach {
    /** the mask is read where the pixel is, a zero there leaves the pixel as it was */
    None,
    /** shake: the mask is read g_Amp^2 away (times the flow map, which is at most 1.004) */
    ShakeAmplitude,
};

struct Rule {
    uint64_t vertex;
    uint64_t fragment;
    int maskSlot;
    Reach reach;
    const char* zeroCombo;
};

[[nodiscard]] const Rule* findRule (uint64_t vertexDigest, uint64_t fragmentDigest);

struct TileMap {
    int tile = 0;
    int tilesX = 0;
    int tilesY = 0;
    std::vector<uint8_t> occupied;

    [[nodiscard]] bool empty () const;
};

/** `tile` texels square, red channel of the mask, row by row, width * height bytes. A short buffer counts as all set */
[[nodiscard]] TileMap scanMask (std::span<const uint8_t> red, int width, int height, int tile = 32);

struct Rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

[[nodiscard]] std::vector<Rect> regionsFor (const TileMap& map, glm::vec2 maskSize, float reach, glm::ivec2 target);

[[nodiscard]] float reachOf (Reach reach, float amplitude);
}
