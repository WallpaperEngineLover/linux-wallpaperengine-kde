#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "TextureCompiler.h"

// What the reactive fog lies on: the parts of the depth map's triangles that look up, joined, cleaned and triangulated
// anew as in Wallpaper Engine 2.9 (see FogSurface.h)
namespace WallpaperEngine::Editor::FogGround {
struct Mesh {
    // x and y of the picture as 0 - 65535, depth as 0 - 255
    std::vector<std::array<double, 3>> samples;
    std::vector<std::array<uint16_t, 3>> triangles;
    std::vector<uint16_t> sliverFaces;
    // how far every sample is from where the ground ends, in pixels of the scene; the picture's border is no end
    std::vector<float> edgeDistances;
};

// empty when nothing in the picture looks like ground. `fieldOfView` in degrees
Mesh mesh (const TextureImage& depth, int width, int height, double fieldOfView);

std::string asScript (const Mesh& mesh);

// red: the unevenness of the picture, green: what is light and dark on the ground, both around 128 (FogRelief.cpp)
TextureImage relief (const TextureImage& picture, const Mesh& ground);
}
