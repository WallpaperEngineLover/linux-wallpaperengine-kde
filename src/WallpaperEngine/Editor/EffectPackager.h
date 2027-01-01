#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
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
// `key` is what the scene stores it under (the material name, what a shader's uniform is found by), `label` its name
// for the user, a translation key mostly
struct Constant {
    size_t pass = 0;
    std::string key;
    std::string label;
    std::string glslType;
    nlohmann::json defaultValue;
    bool color = false;
    // "attachmentproject": a position that can follow an attachment, with the constant its angle goes to, if any
    bool attachable = false;
    std::string attachmentAngle;
    bool hasRange = false;
    double minimum = 0.0;
    double maximum = 0.0;
};

// a file by its package path, nothing when there is none
using Reader = std::function<std::optional<std::string> (const std::string& path)>;

std::vector<Constant> constants (const Reader& read, const std::string& file);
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
    // `painttexturescale`: a new mask is the layer's picture divided by it, 0 without one
    int textureScale = 0;
};

std::vector<MaskSlot> maskSlots (const Reader& read, const std::string& file);
std::vector<MaskSlot> maskSlots (const std::filesystem::path& assets, const std::string& name);

// every texture slot with a label, the ones to paint and the others (`mode` is empty then)
std::vector<MaskSlot> textureSlots (const Reader& read, const std::string& file);

// the blend modes of pictures: the end of their label (ui_editor_blending_<name>) and the number a shader knows
const std::vector<std::pair<std::string, int>>& pictureBlendModes ();

// an option of a pass, from the shaders' "// [COMBO] {...}" lines with a "material" name, in the
// order they are offered (off and on when the line has none)
struct Combo {
    size_t pass = 0;
    std::string key;
    std::string label;
    int defaultValue = 0;
    std::vector<std::pair<std::string, int>> options;
};

std::vector<Combo> combos (const Reader& read, const std::string& file);

Reader assetReader (const std::filesystem::path& assets, const std::string& file);

// the size of a new mask for a picture of that size (2.9.74 wallpaperui `sub_180251180`): half of it, a quarter above
// 4096, small ones and those of a slot with a `textureScale` have their own
std::pair<int, int> maskSize (int width, int height, int textureScale);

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

Effect makeEffectFile (const std::filesystem::path& assets, const std::string& file);
Preset makePresetFolder (const std::filesystem::path& assets, const std::string& inside, size_t variant);

// a file as the project gets it: a picture with a .tex-json becomes the .tex
void addFile (
    const std::filesystem::path& source, const std::string& path, std::map<std::string, std::vector<uint8_t>>& files
);
}
