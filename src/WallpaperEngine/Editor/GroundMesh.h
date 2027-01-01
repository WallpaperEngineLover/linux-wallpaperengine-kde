#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "TextureCompiler.h"

// Triangles over a depth map (its red channel) as Wallpaper Engine 2.9 makes them for the quick effects: the picture is
// cut into regions along the edges of the depth, their outlines are simplified and triangulated, and points are added
// where the triangles are too far from the depth
namespace WallpaperEngine::Editor::GroundMesh {
struct Mesh {
    // x and y of the picture as 0 - 65535, depth as 0 - 255
    std::vector<std::array<int, 3>> samples;
    std::vector<std::array<uint16_t, 3>> triangles;
};

// Curtain: triangles also close the gaps between regions, and depth counts as perspective. Sheet: neither, and small
// specks are left out
enum class Kind { Curtain, Sheet };

// only pixels above `threshold` are covered. False when the depth has too many outlines for `mostTriangles`
bool fromDepth (const TextureImage& depth, int threshold, int mostTriangles, Kind kind, Mesh& mesh);

// rain and snow do not land on anything as far away as this
constexpr int WeatherThreshold = 8;

// what rain and snow fall on; a 32 x 32 grid with finer parts at the edges when fromDepth does not get there
Mesh forWeather (const TextureImage& depth);

std::string asScript (const Mesh& mesh);
}
