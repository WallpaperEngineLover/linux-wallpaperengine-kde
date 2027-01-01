#pragma once

#include <array>
#include <vector>

#include <glm/glm.hpp>

namespace WallpaperEngine::Editor::PuppetMath {
// The arithmetic resourcecompiler64 does with its own float code, as the puppet compiler ports it (PuppetCompiler.cpp),
// shared with the model compiler of skeletal FBX files

// whether a clip's nine floats a bone and frame fit a model file, which counts its bytes in 32 bits
inline bool fitsModelFile (double frames, size_t bones) {
    return (frames + 1.0) * static_cast<double> (bones) * 36.0 < 4294967296.0;
}

// matrix times matrix, every column summed from the left
glm::mat4 multiply (const glm::mat4& a, const glm::mat4& b);

glm::mat4 inverse (const glm::mat4& matrix);

// matrix times vector, the four column terms added in pairs
glm::vec4 transform (const glm::mat4& m, const glm::vec4& v);

// the closed form Euler matrix (z, y, x) of three angles; the memory of the result (glm's column major
// order) is the 16 floats the compiler writes, its translation row is `origin`
glm::mat4 eulerMatrix (const glm::vec3& angles, const glm::vec3& origin);

// the compiler's Euler angles (x, y, z) of a rotation, 9 floats column by column (glm's layout), through the Windows
// runtime's sin, cos and atan2
std::array<float, 3> eulerOf (const std::array<float, 9>& m);

// the same of a 4 x 4 matrix's rotation part
inline std::array<float, 3> eulerOf (const glm::mat4& m) {
    return eulerOf ({ m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2], m[2][0], m[2][1], m[2][2] });
}

// A key of an animated component: a cubic Bezier with the handles the compiler's editor keys have (backX -0.5 and
// frontX 0.5 by default)
struct Key {
    int frame = 0;
    float value = 0.0f;
    bool step = false;
    float backX = -0.5f, backY = 0.0f, frontX = 0.5f, frontY = 0.0f;
    bool backEnabled = true, frontEnabled = true;
};

std::vector<float> sample (const std::vector<Key>& keys, int length);
}
