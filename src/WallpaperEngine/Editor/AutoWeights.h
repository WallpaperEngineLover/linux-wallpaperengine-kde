#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace WallpaperEngine::Editor {
struct AutoWeightBone {
    float x = 0, y = 0;
    // position of the parent in the bone list, -1 for a root
    int parent = -1;
};

struct AutoWeight {
    // positions in the bone list, the heaviest first; slots without weight have a weight of 0
    std::array<int, 4> bones = { 0, 0, 0, 0 };
    std::array<float, 4> weights = { 0, 0, 0, 0 };
};

/**
 * The bone weights the wallpaper editor gives a mesh when its skeleton is confirmed (wallpaperui.exe 2.8.42
 * sub_14031F550, editor notes section 83): vertices near a bone's segment to a child joint, and the corners of the
 * triangle that holds a joint, start with that bone; the weight spreads to the nearest weighted neighbour, round by
 * round, where a straight walk over the mesh can reach the bone; then every vertex mixes in the weights of its
 * neighbours within 5 % of the bounding box diagonal and keeps the four heaviest bones. Checked against the real editor
 * on a set of meshes and skeletons (probes/skin_oracle.py, skin_proto.py): all vertices equal to 5 decimals.
 */
std::vector<AutoWeight> automaticWeights (
    const std::vector<std::array<float, 2>>& points, const std::vector<std::array<uint32_t, 3>>& triangles,
    const std::vector<AutoWeightBone>& bones
);

// "Smooth all Weights" of the editor's weights window: the blend step of automaticWeights applied to the given weights
// (the result of pressing it once equals the editor's to 5 decimals, and twice in a row too)
std::vector<AutoWeight> smoothWeights (
    const std::vector<std::array<float, 2>>& points, const std::vector<std::array<uint32_t, 3>>& triangles,
    const std::vector<AutoWeightBone>& bones, const std::vector<AutoWeight>& current
);

// "Normalize all Weights" (the normalizePuppetWarpWeights case of wallpaperui's genericSceneAction handler): every
// vertex's four weights divided by their sum, a vertex without weight becomes (1, 0, 0, 0); not run against the editor,
// read from the decompile
std::vector<AutoWeight> normalizedWeights (const std::vector<AutoWeight>& current);

// The weights window's brush (wallpaperui.exe 2.8.42, sub_1402A81B0 for the dab and sub_1402A96E0 for one vertex,
// editor notes section 86; read from the decompile, the Add type also seen in the editor), the same for every vertex
// the brush touches: the weight of `bone` moves toward `target` by `strength` and the other three scale to keep the sum
// at 1 (`normalise`). A vertex that does not carry the bone takes a slot with weight 0, else the lightest one. A
// negative target is the editor's own formula for taking weight away (it is not what the Subtract brush calls)
void setVertexWeight (AutoWeight& vertex, int bone, float target, float strength, bool normalise = true);

struct WeightBrush {
    // the dab's centre and the vertices are in the same plane, the distance is measured after the scale (the viewport's
    // zoom)
    float x = 0, y = 0;
    float scaleX = 1, scaleY = 1;
    float size = 40, hardness = 0.5f, opacity = 1.0f, amount = 1.0f;
};

// one dab of the Add type: every vertex within size / 2 * (2 - hardness) of the centre moves its weight of `bone`
// toward the amount by a smoothstep of its distance (1 inside size / 2 * hardness, 0 at the outer edge) times the
// opacity. The editor runs a dab for every mouse event of a stroke, so the weights of a stroke build up
void paintAddDab (
    std::vector<AutoWeight>& weights, const std::vector<std::array<float, 2>>& positions, int bone,
    const WeightBrush& brush
);

// one dab of the Subtract type: for a vertex in range that carries another bone with weight the painted bone's weight
// goes down by the same smoothstep (`setVertexWeight` with the negative amount: w - (1 - w) * strength, so a full
// weight falls slowly at first); a vertex that carries only the painted bone keeps its weights. Checked against the
// editor: a stroke of 13 dabs over 230 vertices equals the real weights on every vertex (all slots, 1e-4)
void paintSubtractDab (
    std::vector<AutoWeight>& weights, const std::vector<std::array<float, 2>>& positions, int bone,
    const WeightBrush& brush
);

// one dab of the Smooth type: the vertices in range (their z is taken as 0) are blended with each other. The four bones
// with the largest sum of strength * weight over the vertices in range are the only ones that count; every vertex in
// range collects the weights of the other vertices in range of those bones, each weighted by 1 - distance / outer
// radius, and moves its own weights toward those sums by strength * 0.025 (strength = the smoothstep of its distance to
// the centre times the opacity), then the four weights are divided by their sum. All weights of the dab are read before
// any is written. A stroke of 13 dabs over 230 vertices equals the real weights on every vertex (checked against the
// editor)
void paintSmoothDab (
    std::vector<AutoWeight>& weights, const std::vector<std::array<float, 2>>& positions, const WeightBrush& brush
);
}
