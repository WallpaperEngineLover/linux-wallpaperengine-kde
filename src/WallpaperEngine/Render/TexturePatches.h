#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "WallpaperEngine/Data/Assets/Texture.h"
#include "WallpaperEngine/Data/Model/Types.h"

namespace WallpaperEngine::Render::TexturePatches {
struct TextureCondition {
    std::string name;
    std::optional<std::string> wanted;
};

std::optional<TextureCondition> parseTextureCondition (const std::string& json);
size_t patchSize (uint32_t format, uint32_t flags, const Data::Assets::MipmapPatch& patch);
size_t patchWriteEnd (uint32_t format, uint32_t flags, const Data::Assets::MipmapPatch& patch, uint32_t targetWidth);
void blit (
    uint32_t format, uint32_t flags, const Data::Assets::MipmapPatch& patch, const unsigned char* source,
    unsigned char* target, uint32_t targetWidth
);
void apply (Data::Assets::Texture& texture, const Data::Model::Project& project);
bool conditionHolds (const std::string& json, const Data::Model::Project& project);
}
