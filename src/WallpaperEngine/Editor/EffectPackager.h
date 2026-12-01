#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// Effects as the editor puts them into a scene. An effect lives in Wallpaper Engine's assets folder as
// `effects/<name>/effect.json` with its materials and shaders next to it (`effects/<name>/materials/...`,
// `effects/<name>/shaders/...`); a scene carries what the effect needs in its own package:
// `effects/<name>/effect.json`, and the files of its "dependencies" list at their package paths
// (materials/effects/x.json, shaders/effects/x.frag), pictures converted to .tex with the options of their .tex-json.
namespace WallpaperEngine::Editor::EffectPackager {
struct Effect {
    nlohmann::json entry;
    std::map<std::string, std::vector<uint8_t>> files;
};

std::vector<std::string> listEffects (const std::filesystem::path& assets);

// A constant a pass of an effect takes in the scene's `constantshadervalues`: an annotated uniform of the pass's
// shaders,
//   uniform float g_Amp; //
//   {"material":"strength","label":"ui_editor_properties_strength","default":0.1,"range":[0.01, 0.5]}
// `key` is what the scene stores it under (the label, the material name when there is no label)
struct Constant {
    size_t pass = 0;
    std::string key;
    std::string label;
    std::string glslType;
    nlohmann::json defaultValue;
    bool hasRange = false;
    double minimum = 0.0;
    double maximum = 0.0;
};

std::vector<Constant> constants (const std::filesystem::path& assets, const std::string& name);

// A texture slot of a pass that the editor lets the user paint (`"mode"` in the annotation of the sampler:
// `opacitymask`, `rgbmask`, `flowmask`, `depth`):
//   uniform sampler2D g_Texture1; //
//   {"label":"ui_editor_properties_opacity_mask","mode":"opacitymask","default":"util/white"}
// the scene stores the painted texture in the pass's `textures` array at index `slot`
struct MaskSlot {
    size_t pass = 0;
    size_t slot = 0;
    std::string label;
    std::string mode;
    std::string defaultTexture;
};

std::vector<MaskSlot> maskSlots (const std::filesystem::path& assets, const std::string& name);

// the mask texture of a painted picture: `masks/<effect>_mask_<40 hex digits>` is the library's naming; the
// texture is 1024 x 1024 RGBA8888, no mipmaps, clamped (the library's masks are 1024 square, `ARGB8888`)
constexpr int MASK_TEXTURE_SIZE = 1024;

// Presets: `<assets>/presets/<name>/preset.json` lists variants, each with the objects it adds to a scene and the
// files they need (inside the preset's folder: particle files, their materials). A variant is named after its
// preview folder ("preview_beams" -> "beams").
struct PresetVariant {
    std::string preset;
    size_t variant = 0;
    std::string label;
    std::string titleKey;
    std::string labelKey;
    std::string descriptionKey;
    std::string previewFolder;
};

struct Preset {
    std::vector<nlohmann::json> objects;
    std::map<std::string, std::vector<uint8_t>> files;
};

std::vector<PresetVariant> listPresetVariants (const std::filesystem::path& assets);

// throws std::runtime_error when the preset or variant does not exist or a file it lists is missing
Preset makePreset (const std::filesystem::path& assets, const std::string& name, size_t variant);

// throws std::runtime_error when the effect does not exist or a dependency cannot be read or converted
Effect makeEffect (const std::filesystem::path& assets, const std::string& name);
}
