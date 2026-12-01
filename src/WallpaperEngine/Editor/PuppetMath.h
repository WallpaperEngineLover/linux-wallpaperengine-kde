#pragma once

#include <array>
#include <vector>

#include <glm/glm.hpp>

namespace WallpaperEngine::Editor::PuppetMath {
// The arithmetic resourcecompiler64 does with its own float code, as the puppet compiler ports it (PuppetCompiler.cpp),
// shared with the model compiler of skeletal FBX files

// matrix times matrix, every column summed from the left
glm::mat4 multiply (const glm::mat4& a, const glm::mat4& b);

// the 4 x 4 inverse
glm::mat4 inverse (const glm::mat4& matrix);

// matrix times vector, the four column terms added in pairs
glm::vec4 transform (const glm::mat4& m, const glm::vec4& v);

// the closed form Euler matrix (z, y, x) of three angles; the memory of the result (glm's column major
// order) is the 16 floats the compiler writes, its translation row is `origin`
glm::mat4 eulerMatrix (const glm::vec3& angles, const glm::vec3& origin);

// A key of an animated component: a cubic Bezier with the handles the compiler's editor keys have (backX -0.5 and
// frontX 0.5 by default)
struct Key {
    int frame = 0;
    float value = 0.0f;
    bool step = false;
    float backX = -0.5f, backY = 0.0f, frontX = 0.5f, frontY = 0.0f;
};

std::vector<float> sample (const std::vector<Key>& keys, int length);
}
