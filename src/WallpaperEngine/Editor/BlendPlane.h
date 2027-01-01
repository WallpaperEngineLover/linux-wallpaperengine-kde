#pragma once

#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

// Where the samples of a blend animation sit and how they are dragged, the rules of the original's Model Editor
// (scripts.js 2.9.74, modelblendanimationeditor). Values are floats there
namespace WallpaperEngine::Editor {
struct BlendRange {
    double minimum = 0.0;
    double maximum = 1.0;

    [[nodiscard]] double share (double value) const;
    [[nodiscard]] double at (double share) const;
};

using BlendPlace = std::pair<double, double>;

// a range the wrong way round is turned, an empty one is 1 wide; no parameter at all is 0 .. 1
BlendRange blendRange (const nlohmann::json& parameter);
double blendDefault (const nlohmann::json& parameter);

// a dragged value: near zero it sticks there, with `grid` it goes to quarters inside the range
double blendSnap (double value, const BlendRange& range, bool grid);

// where a new sample goes: the defaults, then the ends of the range, then the widest gap or the next place on a grid
double freeThreshold (const nlohmann::json& parameter, const std::vector<double>& taken);
BlendPlace freeBlendPlace (
    const nlohmann::json& parameterX, const nlohmann::json& parameterY, const std::vector<BlendPlace>& taken
);
}
