#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace WallpaperEngine::Editor::PanelSchema {
enum class Kind { Group, Number, Integer, Slider, IntegerSlider, Vector, Angles, Color, Bool, Flag, Select, Colors };

struct Row {
    Kind kind = Kind::Number;
    std::string key;
    std::string label;
    double low = 0.0;
    double high = 1.0;
    // the end of the slider in a 2D scene, whose units are pixels
    double highFlat = 1.0;
    double step = 0.0;
    uint32_t bit = 0;
    std::vector<std::pair<nlohmann::json, std::string>> options;
    std::string condition;
    std::string lock;
};

// The rows the original's panels (WE 2.9) show, in their order. The particle window: `section` is "renderer",
// "emitter", "initializer", "operator", "children", "controlpoint" or "general" (no name for the last three). The
// Properties of a layer: "layer" with "light", "text", "sound", "camera", "path", "sprite", "sort", "follow" (follow a
// path) or "deform" (bend along a path). Empty for a name it does not know.
const std::vector<Row>& rowsOf (const std::string& section, const std::string& name);

// `flat`: in a 2D scene
const nlohmann::json& defaultsOf (const std::string& section, const std::string& name, bool flat = false);

bool shown (const Row& row, const nlohmann::json& values);

bool locked (const Row& row, const nlohmann::json& values);

std::vector<std::string> namesOf (const std::string& section);
}
