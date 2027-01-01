#pragma once

#include <cstdint>
#include <vector>

#include <array>
#include <nlohmann/json.hpp>

#include "AutoWeights.h"

namespace WallpaperEngine::Editor {
// The part of resourcecompiler64's `-mdl` (WE 2.9.50) for puppet sources (PUED0003, PUED0002 is taken too) that is
// understood well enough to write:
// skeleton, a mesh the editor already made (vertices, indices and weights with `"skinning": true`, faces,
// facepriorities) and the material name. Output is MDLV0026 + MDLS0004, byte for byte what the real compiler writes for
// these. A puppet without `vertices` and `faces` gets the automatic mesh of the picture's alpha (`subdivision`,
// `padding`, `holes`; see AutoMesh.h), which needs the picture. Everything else the format knows (clipping masks,
// attachments, extrusion) is refused with a message
struct PuppetPicture {
    int width = 0;
    int height = 0;
    const uint8_t* alpha = nullptr;
};

// a clipping mask's picture (`materials/<texture>.png` of the project): 4 bytes per pixel, red first, top row first
struct MaskPicture {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
};

using PuppetMasks = std::map<std::string, MaskPicture>;

// `masks` has to hold the pictures of the clipping masks the source names (a mask whose picture is missing makes no
// clipping record, as in the real compiler when its file cannot be read)
std::vector<uint8_t> compilePuppet (
    const nlohmann::json& written, const PuppetPicture* picture = nullptr, const PuppetMasks* masks = nullptr
);

// What the wallpaper editor writes as `puppet.weights` when a skeleton is confirmed (AutoWeights.h): one sample per
// vertex of the automatic mesh, `localpos` the vertex in the mesh's frame, `indices` the ids of the four heaviest bones
// and `weights` their weights. The bones come from the source's `puppet.bones` (`origin` is the joint in the mesh's
// frame, `parent` a position in the list, `id` the number the samples name; without ids the position is used)
nlohmann::json automaticPuppetWeights (const nlohmann::json& source, const PuppetPicture& picture);

// the same with a puppet sheet's `weightislandhints` and joint blends (bones by their position in the source's list)
nlohmann::json automaticPuppetWeights (
    const nlohmann::json& source, const PuppetPicture& picture, const std::vector<AutoWeightHint>& hints,
    const std::vector<AutoWeightJoint>& joints, const std::vector<AutoWeightCarry>& carried = {}
);
// the automatic weights' problem for a probe: {"points", "faces", "bones": [x, y, parent], "weights": [b0..b3, w0..w3]}
nlohmann::json automaticWeightCase (const nlohmann::json& source, const PuppetPicture& picture);

// The editor's "Smooth all Weights" and "Normalize all Weights" on the source's `puppet.weights` (same shape as above,
// one sample per vertex of the automatic mesh): the new samples for every vertex
nlohmann::json smoothPuppetWeights (const nlohmann::json& source, const PuppetPicture& picture);
nlohmann::json normalizePuppetWeights (const nlohmann::json& source, const PuppetPicture& picture);

// "Lock Geometry for Vertex Editing": the source of an automatic puppet (with its `puppet.weights`) turned into the
// fixed mesh the editor writes: `vertices` (id from 1, position, uvs, indices, weights, offset, vertexisland), `faces`
// (vertex positions, in the order of the compiled index buffer), `vertexislands` (the connected pieces, ids from 9),
// `vertexuniqueid` and nulls for what the editor has nothing for. compilePuppet takes the result; the editor's own
// compile of a locked puppet is reproduced byte for byte
nlohmann::json lockedPuppetSource (const nlohmann::json& source, const PuppetPicture& picture);

// Clipping masks of the editor's Puppet Warp (the flow of `assignPuppetClippingMask` / `paintPuppetClippingMask`): a
// locked puppet's vertex islands (the connected pieces) each name one mask, a mask is a picture
// (`materials/<texture>.png` of the project, red above 5 marks where it clips, see `compilePuppet`'s `masks`) with the
// `invert` and `hidemaskgeometry` switches. `masks[k]` gets the id k + 1 (the compiler wants numeric non zero ids),
// `islands[i]` belongs to the i-th entry of `vertexislands` (`mask` the position in `masks`, -1 for none, `additive`
// the clipping mask blend mode)
struct ClippingMaskSpec {
    std::string texture;
    bool invert = false;
    bool hideGeometry = false;
};

struct IslandClipping {
    int mask = -1;
    bool additive = false;

    bool operator== (const IslandClipping&) const = default;
};

nlohmann::json clippingMaskedSource (
    nlohmann::json locked, const std::vector<ClippingMaskSpec>& masks, const std::vector<IslandClipping>& islands
);

size_t vertexIslandCount (const nlohmann::json& locked);

// the physics of a bone of a PUED0002 source in the units of WE 2.9
nlohmann::json constraintsFromBefore29 (nlohmann::json constraints);

// "Unlock Geometry" (genericSceneAction unlockPuppetWarpGeometry): the puppet's `vertices`, `faces`,
// `blendshapes`, `expressions` and `vertexislands` are dropped so the mesh is generated again; everything else stays
nlohmann::json unlockedPuppetSource (nlohmann::json source);

struct PuppetGeometry {
    std::vector<std::array<float, 2>> points;
    std::vector<std::array<uint32_t, 3>> faces;
};

// the mesh the weights are for, without them
PuppetGeometry puppetGeometry (const nlohmann::json& source, const PuppetPicture& picture);

class PuppetWeightEditor {
public:
    enum class Brush { Add, Subtract, Smooth };

    PuppetWeightEditor (const nlohmann::json& source, const PuppetPicture& picture);

    [[nodiscard]] const std::vector<std::array<float, 2>>& points () const { return m_points; }
    [[nodiscard]] const std::vector<std::array<uint32_t, 3>>& faces () const { return m_faces; }
    [[nodiscard]] size_t boneCount () const { return m_bones.size (); }
    [[nodiscard]] float weightOf (size_t vertex, size_t bone) const;

    void reset ();
    void smoothAll ();
    void dab (Brush kind, int bone, const WeightBrush& brush);
    [[nodiscard]] nlohmann::json samples () const;

private:
    std::vector<std::array<float, 2>> m_points;
    std::vector<std::array<uint32_t, 3>> m_faces;
    std::vector<AutoWeightBone> m_bones;
    std::vector<int> m_ids;
    std::vector<std::array<float, 2>> m_measured;
    std::vector<std::array<uint64_t, 2>> m_drawings;
    std::vector<AutoWeight> m_weights;
};

// What WE 2.9 measures of a model bone for its constraint tail (`tp`): the skin's tip (the mean of the bone's farthest
// skinned vertices in its own frame, see SkeletalModel), else its children (count, the farthest one's distance and
// direction in the bone's frame), else for a bone without children the size of its vertex box, else the length of its
// own offset from the parent
struct ModelBoneReach {
    std::array<float, 3> skinTip { 0, 0, 0 };
    size_t children = 0;
    float longest = 0.0f;
    std::array<float, 3> childOffset { 0, 0, 0 };
    float boxReach = 0.0f;
    bool hasParent = false;
    float parentOffset = 0.0f;
};

// The text the compiler keeps for a bone of a model (an FBX with the json `constraints`): the bone's config with the
// physics defaults a bone always gets (the nulls, `tm` and `tp`, as the puppet compiler makes them without the puppet
// only parts, `tp` by WE 2.9's model rules); the text is empty when `config` is not a json object
std::string modelBoneConstraints (const std::string& config, const ModelBoneReach& reach);
}
