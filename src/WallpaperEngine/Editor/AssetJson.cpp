#include "AssetJson.h"

#include "WallpaperEngine/Data/JSON.h"

namespace WallpaperEngine::Editor {
nlohmann::json parseAssetJson (const std::string& text) {
    // the engine's own loader strips them; its result is the same JSON in the engine's flavour of the type
    return nlohmann::json::parse (Data::JSON::JSON::parseAsset (text).dump ());
}

nlohmann::json parseAssetJson (const std::span<const uint8_t> bytes) {
    return parseAssetJson (std::string (bytes.begin (), bytes.end ()));
}
}
