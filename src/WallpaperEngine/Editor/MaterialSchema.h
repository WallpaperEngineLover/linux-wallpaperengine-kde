#pragma once

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace WallpaperEngine::Editor::MaterialSchema {
// What the editor's material form offers for a shader, read from the annotations in the shader's two source files:
//   // [COMBO] {"material":"ui_editor_properties_lighting","combo":"LIGHTING","default":1,"require":{"LIGHTING":1}}
//   uniform sampler2D g_Texture0; // {"material":"albedo","label":"ui_editor_properties_albedo","default":"util/white"}
//   uniform float g_Metallic; //
//   {"material":"metallic","label":"ui_editor_properties_metallic","default":0,"range":[0,1],"group":"ui_editor_properties_material"}
struct Combo {
    std::string name;
    std::string label;
    int defaultValue = 0;
    std::vector<std::pair<std::string, int>> options;
    nlohmann::json require = nlohmann::json::object ();
};

struct Texture {
    int slot = 0;
    std::string label;
    std::string defaultTexture;
    std::string combo;
    std::vector<std::pair<std::string, std::string>> components;
    nlohmann::json require = nlohmann::json::object ();
    bool hidden = false;
};

struct Constant {
    std::string uniform;
    std::string key;
    std::string label;
    std::string glslType;
    nlohmann::json defaultValue;
    bool hasRange = false;
    double minimum = 0.0;
    double maximum = 1.0;
    std::string group;
    nlohmann::json require = nlohmann::json::object ();
    bool hidden = false;
};

struct Schema {
    std::vector<Combo> combos;
    std::vector<Texture> textures;
    std::vector<Constant> constants;
};

Schema describe (const std::filesystem::path& assets, const std::string& shader);

// the uniforms (and macros that stand for them) the shader's two files reach with these combo values: `#if` / `#ifdef`
// / `#else` blocks and
// `#include`d headers are followed, so a constant that is only read under REFLECTION or HDR is not in the set while
// that combo is off. This is how the editor's form leaves out the constants of options that are off; `combos` holds
// every combo's value, the unset ones at their default
std::set<std::string>
usedUniforms (const std::filesystem::path& assets, const std::string& shader, const std::map<std::string, int>& combos);

bool satisfied (const nlohmann::json& require, const std::map<std::string, int>& values);

std::vector<std::vector<std::pair<std::string, std::string>>> blendingsOf (const std::string& shader);

// Only blending that keeps the depth of what it draws can write it
bool writesDepth (const std::string& blending);

// Whether the form has the shadow switches; a billboard4 that is a sprite never casts one
bool castsShadow (const std::string& shader, const std::map<std::string, int>& values);

std::string blankMaterial (const std::string& shader = "generic4");
}
