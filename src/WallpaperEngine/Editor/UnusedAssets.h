#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace WallpaperEngine::Editor {
// The files of a project folder that nothing uses (the original's Clean Project): starting from scene.json and
// project.json, every string of a JSON or shader file that names a file of the folder (as it is, or as a texture,
// material, model, particle, script or shader of the folder: a material's `textures` are paths below `materials/`
// without the extension, its `shader` is a name below `shaders/`) makes that file used and is read in turn.
// project.json, scene.json, pictures at the top level and generated shader caches are never listed. The paths are
// relative with `/`, sorted.
std::vector<std::string> unusedAssets (const std::filesystem::path& folder);

// The files of the folder that the given JSON texts name and, in turn, the files those name (the same rules as above,
// started from `texts` instead of scene.json; `files` are seed files by their path). Paths relative with `/`, sorted.
// What a layer needs when it is shared on its own.
std::vector<std::string> assetsUsedBy (
    const std::filesystem::path& folder, const std::vector<std::string>& texts,
    const std::vector<std::string>& files = {}
);
}
