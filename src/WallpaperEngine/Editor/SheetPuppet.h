#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "WallpaperEngine/Editor/CharacterSheet.h"
#include "WallpaperEngine/Editor/PsdPuppet.h"

namespace WallpaperEngine::Editor {
// The puppet a 2.9 Puppet Sheet makes (wallpaperui `sub_18029A330` for a new sheet): a root bone at the body's anchor
// and a bone at the pivot of every limb that has one, each on the sheet at its packed pivot and moved back to where
// the pivot was on the source picture by the reference pose. A limb without a pivot moves with the nearest limb above
// it that has a bone, the body with the root. The sheet point of uv (u, v) is (w u - w / 2, h / 2 - h v), the source
// point the same with the source picture's size.
// Smooth joint weights: the seam where the limb ends inside its parent (the parent inside it for a background limb),
// near the pivot, becomes segments along which the limb's vertices take the parent bone's weight (`sub_1801A5660`,
// `sub_1801CC570`). Not like the original: the base weights are the limb's bone alone (WE's generator spreads them
// before), a limb's island is the pixels the packer gave it, and "outside" is the pivot outside the limb's picture
// (WE tests the mesh's triangles).
// Draw order as WE writes it: no `priority`, a background limb gets the `priorityoffset` that puts it 100 under its
// parent (draw key = place in the list * 100 + the offsets up the chain). `weightislandhints` put every bone on the
// island at its limb's anchor (the root on the body's).
struct SheetLimb {
    std::string id;
    // "" for the body (`sheet_body`)
    std::string parent;
    std::string name;
    // where the limb turns, in the source picture's uv (rows from the top)
    std::optional<std::array<float, 2>> pivot;
    bool background = false;
    bool smoothJointWeights = true;
};

// a sheet update (wallpaperui `sub_18029A330`): where every limb's picture (by limb id) lay on the old sheet and lies
// on the new one; corners and points are from a sheet's middle, upwards
struct SheetMove {
    std::array<float, 2> oldCorner {};
    std::array<float, 2> newCorner {};
    int margin = 2;
    std::map<std::string, std::pair<SheetRect, SheetRect>> limbs;
    // the mesh is locked: every limb kept its place from the top left, the sheet only grew to the right and downwards
    bool locked = false;
    // where the limbs the old sheet did not have lie on the new one
    std::vector<SheetRect> added;

    // a point of the old sheet near the limb's old picture, on its new one; nullopt for one farther than the margin
    [[nodiscard]] std::optional<std::array<float, 2>> moved (const std::string& limb, float x, float y) const;
};

// wallpaperui `sub_1801A5660`: the seam pixels of the overlap of child and parent near the pivot, one segment each.
// `pivot` in source pixels, `origin` the sheet's top left from its middle, `padding` the puppet's
std::optional<PsdPuppet::Puppet::JointBlend> sheetJoint (
    const TextureImage& sheet, const SheetPlacement& child, const SheetPlacement& parent, std::array<float, 2> pivot,
    int sourceWidth, int sourceHeight, std::array<float, 2> origin, int padding, bool background
);

// the number of a limb id `sheet_limb_<n>` (or the older `limb_<n>`); nullopt for the body or another id
std::optional<uint32_t> sheetLimbNumber (const std::string& id);

// `sheet` is what packSheet made from sources whose ids are the limb ids, with the anchors on and every limb's pivot
// given to its picture. nullopt with WE's message when something is missing
// `padding` the puppet's (a new puppet's is 7)
std::optional<PsdPuppet::Puppet> sheetPuppet (
    const std::vector<SheetLimb>& limbs, const CharacterSheet& sheet, int sourceWidth, int sourceHeight,
    std::string* error = nullptr, int padding = 7
);
}
