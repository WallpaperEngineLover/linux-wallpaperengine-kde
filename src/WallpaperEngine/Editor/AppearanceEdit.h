#pragma once

#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "PuppetAppearances.h"

// What the original's Appearances window does to `puppet.appearancegroups`: groups of drawings made from selected
// shapes of the picture. Shapes are named by their number on the sheet (its label, from 1)
namespace WallpaperEngine::Editor::AppearanceEdit {
using nlohmann::json;
using PuppetAppearances::Sheet;

// a clip's keys name groups and drawings by id: new ones get none up to `used`, which removed ones may have had
int addGroup (
    json& groups, const std::vector<uint32_t>& shapes, const Sheet& sheet, const std::string& name,
    const std::string& referenceName, uint64_t used = 0
);
int addAppearance (
    json& groups, size_t group, const std::vector<uint32_t>& shapes, const Sheet& sheet, const std::string& name,
    uint64_t used = 0
);
uint64_t highestId (const json& groups);
void replaceShapes (json& appearance, const std::vector<uint32_t>& shapes, const Sheet& sheet);
// the reference and the last one stay
bool removeAppearance (json& group, size_t appearance);

std::vector<uint32_t> shapesOf (const json& appearance, const Sheet& sheet);

// how far the drawing is moved off the reference's corner, in pixels to the right and down
std::array<double, 2> alignment (const json& group, const json& appearance, const Sheet& sheet);
void align (const json& group, json& appearance, const Sheet& sheet, double x, double y);

std::set<uint64_t> unresolved (const json& groups, const Sheet& sheet);

bool marginReached (const json& group, const Sheet& sheet, int padding);

std::string problem (const json& groups, const Sheet& sheet);

json selectionsFor (const json& selections, const json& groups);
}
