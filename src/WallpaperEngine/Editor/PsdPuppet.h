#pragma once

#include "AutoWeights.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "PsdDocument.h"

// WE 2.9's import of a puppet drawn in Photoshop. The document has one group called "Rig"; every group in it is a joint
// with its child joints inside. A joint's painting is its other layers or a group "Artwork", a group "Appearances" has
// the drawings it can switch between. A painted layer whose name starts with "joint" marks where the joint is, without
// one it is guessed from where the painting meets the parent's
namespace WallpaperEngine::Editor::PsdPuppet {
struct Component {
    uint32_t id = 0;
    std::string name;
    int x = 0;
    int y = 0;
    TextureImage image;

    [[nodiscard]] uint8_t alpha (int column, int row) const {
	return image.rgba
	    [(static_cast<size_t> (row) * static_cast<size_t> (image.width) + static_cast<size_t> (column)) * 4 + 3];
    }
};

struct Limb {
    uint32_t id = 0;
    std::string name;
    size_t joint = 0;
    bool appearances = false;
    std::vector<size_t> joints;
    // the first one is the reference
    std::vector<Component> components;
};

struct Joint {
    uint32_t id = 0;
    std::string name;
    int parent = -1;
    int limb = -1;
    float x = 0.0f;
    float y = 0.0f;
};

struct Rig {
    int width = 0;
    int height = 0;
    // a parent comes before its children
    std::vector<Joint> joints;
    // the topmost first
    std::vector<Limb> limbs;
    std::vector<std::string> warnings;
};

Rig read (const PsdDocument& document);

struct Bone {
    uint32_t source = 0;
    std::string name;
    int parent = -1;
    // on the sheet, from its middle and upwards
    float x = 0.0f;
    float y = 0.0f;
    std::array<float, 2> shift {};
    int priority = 0;
    int priorityOffset = 0;
};

struct Puppet {
    TextureImage sheet;
    std::vector<Bone> bones;
    nlohmann::json groups = nlohmann::json::array ();
    // which layer of the document each group and drawing is: {"groups": {"<layer>": id}, "drawings": {..}}, and where
    // each painting lies: {"sheet": [width, height], "parts": {"<layer>": [document x, y, sheet x, y, width, height]}}
    nlohmann::json ids = nlohmann::json::object ();
    // the joints (positions in `bones`) of the painting at each pixel of the sheet: place in `owners` plus 1, 0 for
    // none
    std::vector<uint16_t> owner;
    std::vector<std::vector<size_t>> owners;
    // `weightislandhints`: the island under a point goes to a bone (positions in `bones`, points on the sheet from its
    // middle and upwards); Puppet Sheet Creation gives one per bone at its limb's anchor
    using Hint = AutoWeightHint;
    std::vector<Hint> hints;
    // Puppet Sheet Creation's "smooth joint weights"
    using JointBlend = AutoWeightJoint;
    std::vector<JointBlend> joints;

    [[nodiscard]] size_t at (int x, int y) const {
	return static_cast<size_t> (y) * static_cast<size_t> (sheet.width) + static_cast<size_t> (x);
    }
};

// packs the paintings onto one sheet, each under the joint it belongs to. `known` are the `ids` of an earlier import: a
// group and a drawing keep theirs, which the clips name
Puppet build (const Rig& rig, const nlohmann::json& known = nlohmann::json::object ());

// pixels without an owner take the nearest one's, up to `steps` away, with `colours` its colour too
void spreadOwners (Puppet& puppet, int steps, bool colours);

// `puppet.referencepose`: every bone moved by its shift. `angles` are the bones' turns in radians
nlohmann::json referencePose (
    const std::vector<std::array<float, 2>>& shifts, const std::vector<int>& parents, const std::vector<double>& angles
);

// the puppet's automatic weights; a sheet's (it has hints or joints) are WE 2.9's with them, `carried` the bones a
// sheet update keeps the old weights of (positions in the source's bones)
nlohmann::json
weights (const nlohmann::json& source, const Puppet& puppet, const std::vector<AutoWeightCarry>& carried = {});
}
