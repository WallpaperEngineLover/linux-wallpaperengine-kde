#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "WallpaperEngine/Editor/ImageOps.h"

namespace WallpaperEngine::Editor::ExrFile {
// a one channel float OpenEXR file ("Y", rows from the top, ZIP compression, 16 rows a block), as FreeImage writes a
// FIT_FLOAT picture with EXR_FLOAT | EXR_ZIP: the character sheet depth maps of Wallpaper Engine 2.9
std::vector<uint8_t> encode (const ImageOps::Field& plane);

// reads a scanline file with one FLOAT or HALF channel (the first one when there are more), NO, ZIPS or ZIP
// compression; nullopt for anything else
std::optional<ImageOps::Field> decode (const std::vector<uint8_t>& bytes);
}
