#pragma once

#include <vector>

#include <glm/vec3.hpp>

namespace WallpaperEngine::Editor {
// the corners of a model file's triangles, three each, of the meshes it shows by default; none for a file that cannot
// be read
std::vector<glm::vec3> modelCorners (const std::vector<char>& mdl);

// where an asset that is dropped into a 3D scene goes: the nearest face of a model (`corners` in the scene) along the
// view, from either side, 50 units away at most and without one
glm::dvec3 dropPlace (const glm::dvec3& eye, const glm::dvec3& direction, const std::vector<glm::dvec3>& corners);
}
