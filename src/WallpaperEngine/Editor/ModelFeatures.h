#pragma once

#include <array>
#include <map>
#include <string>

#include <nlohmann/json.hpp>

namespace WallpaperEngine::Editor {
// WE 2.9's model features file: `<model>.features.json` next to an imported model (schema raymap.engine_features.v1).
// Materials are matched by their `obj_material` name and by their base texture's `exported_png`, textures by their
// `exported_png`; names compare as the lower case file name
struct MaterialFeatures {
    bool alphaBlending = false;
    bool lightBlending = false;
    bool alphaTesting = false;
    bool twoSided = false;
    bool scroll = false;
    std::array<float, 2> scrollSpeed {};
    bool fog = false;
    std::array<float, 4> fogColor {};
    // blend_near, blend_far, near, far
    std::array<float, 4> fogParams {};
};

struct TextureFeatures {
    bool binaryAlpha = false;
    bool clampU = false;
    bool clampV = false;
    bool mirrorU = false;
    bool mirrorV = false;
};

class ModelFeatures {
public:
    // throws std::runtime_error with the original's message for a root that is no object or a wrong schema
    static ModelFeatures parse (const std::string& text);

    [[nodiscard]] MaterialFeatures material (const std::string& name, const std::string& textureFile) const;
    [[nodiscard]] TextureFeatures texture (const std::string& file) const;
    [[nodiscard]] bool empty () const { return m_byName.empty () && m_byTexture.empty () && m_textures.empty (); }

    static void apply (const MaterialFeatures& features, nlohmann::json& pass, nlohmann::json& constants);

    static std::string keyOf (const std::string& path);

private:
    std::map<std::string, MaterialFeatures> m_byName;
    std::map<std::string, MaterialFeatures> m_byTexture;
    std::map<std::string, TextureFeatures> m_textures;
};
}
