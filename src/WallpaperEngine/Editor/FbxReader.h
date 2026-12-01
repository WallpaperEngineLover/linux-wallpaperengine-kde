#pragma once

#include <string>

namespace WallpaperEngine::Editor {
// An .fbx file (binary or ASCII, the formats Assimp reads, which resourcecompiler64 uses for the 3D import) as the
// Wavefront text the compiler's .obj path understands: the vertices of every mesh moved by its node's transform
// (checked against the real compiler: translation, scaling, rotation, pre rotation are all baked in), normals and
// texture coordinates per face corner, a material per polygon named as the file names it, and in `mtl` the diffuse
// texture of each material. Throws for a file that is not an FBX or has no polygons
std::string fbxToObj (const std::string& fbx, std::string& mtl);
}
