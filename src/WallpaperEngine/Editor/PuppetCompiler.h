#pragma once

#include <cstdint>
#include <vector>

#include <array>
#include <nlohmann/json.hpp>

#include "AutoWeights.h"

namespace WallpaperEngine::Editor {
// The part of resourcecompiler64's `-mdl` for puppet sources (PUED0002) that is understood well enough to write:
// skeleton, a mesh the editor already made (vertices, indices and weights with `"skinning": true`, faces,
// facepriorities) and the material name. Output is MDLV0023 + MDLS0004, byte for byte what the real compiler writes for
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
};

nlohmann::json clippingMaskedSource (
    nlohmann::json locked, const std::vector<ClippingMaskSpec>& masks, const std::vector<IslandClipping>& islands
);

size_t vertexIslandCount (const nlohmann::json& locked);

// "Unlock Geometry" (genericSceneAction unlockPuppetWarpGeometry, `sub_1401D1790`): the puppet's `vertices`, `faces`,
// `blendshapes`, `expressions` and `vertexislands` are dropped so the mesh is generated again; everything else stays
nlohmann::json unlockedPuppetSource (nlohmann::json source);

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
    std::vector<AutoWeight> m_weights;
};

// The text the compiler keeps for a bone of a model (an FBX with the json `constraints`): the bone's config with the
// physics defaults a bone always gets (the nulls, `tm`, and `tp` from the direction to its farthest child,
// `childOffset`, as the puppet compiler makes them without the puppet only parts). `carry` is the compiler's state over
// the bones; the text is empty when `config` is not a json object
std::string modelBoneConstraints (
    const std::string& config, const std::array<float, 3>* childOffset, float longest, bool several,
    std::array<float, 3>& carry
);
}
