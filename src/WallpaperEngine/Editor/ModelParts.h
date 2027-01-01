#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "ModelCompiler.h"

namespace WallpaperEngine::Editor::Parts {
// the number `finish` gives a vertex no face uses, which is dropped
constexpr uint32_t UNUSED_VERTEX = 0xFFFFFFFFu;

// The steps of the compiler's vertex pipeline (ModelCompiler.cpp) for models that do not come from an .obj text: a face
// of `ids` (vertices with 12 floats each: position, normal, tangent slots, texture coordinates at 10 and 11) is
// triangulated like Assimp's TriangulateProcess (`last` is the NGONEncoder's state per mesh, 0xFFFFFFFF at the start)
std::vector<std::array<uint32_t, 3>>
triangulate (const std::vector<uint32_t>& ids, const std::vector<float>& vertices, uint32_t& last);

void finish (
    ObjMesh& mesh, const std::vector<bool>& flat, const std::vector<bool>& textured, std::vector<uint32_t>* remap,
    std::vector<std::array<float, 3>>* bitangents, bool normalizeOutput = true
);

// a vector times the reciprocal of its length, the rounding the original uses here
void normalizeReciprocal (float* v);
}
