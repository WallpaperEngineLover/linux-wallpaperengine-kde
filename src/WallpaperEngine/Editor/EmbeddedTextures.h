#pragma once

#include <optional>
#include <string>
#include <vector>

#include "AssimpScene.h"

namespace WallpaperEngine::Editor {
// WE 2.9's model import (wallpaperui `sub_180360A90`): a material's texture path "*N" is scene texture N, else the
// embedded texture whose file name (after the last slash) equals the path's, compared exactly
std::optional<size_t>
embeddedTextureFor (const std::vector<Assimp::EmbeddedTexture>& textures, const std::string& path);

// the file the import writes an embedded picture to (`sub_1803537E0`): "embedded_<index>" ("embedded_normal_<index>"
// for a normal map) and the extension FreeImage gives the picture's format (from its bytes, else from the file name's
// extension); nothing for a format the editor does not import (its list: png tga jpeg jpg jfif bmp psd ico gif dds tif
// tiff)
std::optional<std::string> embeddedTextureName (const Assimp::EmbeddedTexture& texture, size_t index, bool normal);
}
