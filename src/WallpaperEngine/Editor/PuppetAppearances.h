#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "AutoMesh.h"

namespace WallpaperEngine::Editor {
struct PuppetPicture;
}

// WE 2.9's puppet appearances (`puppet.appearancegroups`): the drawings a part of the puppet can switch between, each a
// set of shapes (the connected pieces of the artwork) anywhere on the picture. A "uv" group has one mesh, that every
// drawing is put on; in a "mesh" group every drawing has its own
namespace WallpaperEngine::Editor::PuppetAppearances {
struct Shape {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    // pixels of the shape, what finds it again when the picture changed
    std::vector<std::array<int, 2>> anchors;
};

struct Sheet {
    int width = 0;
    int height = 0;
    // top row first: 0 for no shape, else its place in `shapes` plus 1
    std::vector<uint32_t> labels;
    std::vector<Shape> shapes;
};

struct Option {
    uint64_t id = 0;
    std::string name;
    float x = 0.0f;
    float y = 0.0f;
    std::vector<uint32_t> labels;
};

struct Group {
    uint64_t id = 0;
    std::string name;
    bool mesh = false;
    uint16_t choice = 0;
    uint16_t reference = 0;
    std::vector<Option> options;
};

struct Owner {
    int group = -1;
    int option = -1;

    bool operator== (const Owner&) const = default;
};

struct Groups {
    std::vector<Group> list;
    std::map<uint64_t, Owner> owners;
    // islands whose faces only cover artwork other islands show
    std::set<uint64_t> sourceOnly;

    [[nodiscard]] bool hasMeshGroup () const;
    // what moves a vertex of the owner from where its drawing lies to where the reference does (y upwards)
    [[nodiscard]] std::array<float, 2> moveOf (const Owner& owner) const;
};

// the connected pieces (8 neighbours) of the pixels with an alpha above 8 (`picture` as sheetAlpha makes it)
Sheet shapesOf (const PuppetPicture& picture);

nlohmann::json describe (const Shape& shape);

// the shape {anchors, bounds} means, 0 when there is none or more than one
uint32_t find (const nlohmann::json& shape, const Sheet& sheet);

Groups read (const nlohmann::json& groups, const Sheet& sheet);

struct Triangle {
    AutoMeshTriangle points {};
    Owner owner;
};

std::vector<Triangle>
automaticMesh (const PuppetPicture& picture, const AutoMeshOptions& options, const Groups& groups, const Sheet& sheet);

struct Selection {
    uint32_t group = 0;
    std::vector<uint16_t> options;
};

std::vector<Selection> readSelections (const nlohmann::json& list, const Groups& groups, uint32_t samples);
}
