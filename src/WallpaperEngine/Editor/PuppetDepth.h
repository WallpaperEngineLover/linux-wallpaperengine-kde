#pragma once

#include <array>
#include <vector>

#include <nlohmann/json.hpp>

#include "PuppetView.h"

namespace WallpaperEngine::Editor {
enum class DepthBrushType { Raise, Lower, Flatten, Smooth };

struct DepthBrush {
    // the dab's centre and the vertices are in the same plane (the mesh's centred y-up space), the distance is measured
    // after the scale
    float x = 0, y = 0;
    float scaleX = 1, scaleY = 1;
    float size = 40, hardness = 0.5f, opacity = 1.0f;
    // the layer picture's width plus height: a full strength dab moves a vertex by 0.05 * 0.015 of it
    float extent = 1000;
};

/**
 * One dab of the Paint Depth brush of the puppet warp editor's 3D extrusion (wallpaperui.exe 2.8.42 sub_1402A9D50,
 * editor notes section 90; read from the decompile): every vertex within size / 2 * (2 - hardness) of the centre gets
 * the smoothstep of its distance (1 inside size / 2 * hardness, 0 at the outer edge) times the opacity, and
 *  - Raise adds, Lower takes away `extent * 0.05 * 0.015` times that,
 *  - Flatten moves the depth toward 0 by that much, never past it,
 *  - Smooth moves the depth toward the smoothstep weighted average of the vertices in range by that weight (all read
 * before any is written). The editor runs a dab for every mouse event of a stroke. Smudge, the fifth type, drags the
 * vertices with the pointer in the 3D view and is not ported
 */
void paintDepthDab (
    std::vector<float>& depth, const std::vector<std::array<float, 2>>& positions, DepthBrushType type,
    const DepthBrush& brush
);

/**
 * The Smudge brush, the fifth type (the 3D branch of wallpaperui `sub_1402A9D50`): while the pointer moves, every
 * vertex whose 3D position (`world`, the mesh through the view's model matrix) is within size / 2 * (2 - hardness) of
 * `point` (the brush's 3D point: the mesh under the pointer, else the pointer on the picture plane) follows the pointer
 * by `worldDelta`, the pointer's move in the view carried back into the mesh's space with the transposed model matrix
 * (`sub_1402AA830`), by the smoothstep of its distance times the opacity times 0.00003 * (width + height)
 * (`brush.extent`); `x`, `y` and `depth` all move. The distance is taken after `brush.scaleX` (the screen pixels one
 * world unit takes, 1 in the original's scene units). The editor skips a move shorter than 0.1 units and the first
 * event of a stroke, which only remembers the point
 */
void smudgeDepthDab (
    std::vector<std::array<float, 2>>& positions, std::vector<float>& depth, const std::vector<Vec3>& world,
    const Mat4& model, const Vec3& point, const Vec3& worldDelta, const DepthBrush& brush
);

/**
 * The puppet source's `depth` (wallpaperui sub_140303560): `values` has one "x y depth" string per vertex (five
 * decimals, the vertex's position in the mesh space and its depth) and `extrusionscale` is the Extrusion scale of the
 * Geometry group. The compiler reads it with `extrusion: true` and lifts its automatic mesh by it
 */
nlohmann::json depthSamples (
    const std::vector<std::array<float, 2>>& positions, const std::vector<float>& depth, double extrusionScale
);

/**
 * A locked mesh (Lock Geometry for Vertex Editing, what clipping masks on islands need) cannot take `extrusion`: the
 * compiler ignores it for a puppet with its own vertices (checked against resourcecompiler64 2026-11-27). The editor's
 * lock
 * (`sub_14030CDA0`) therefore writes each vertex's depth into its `offset` ("0 0 depth", the compiler adds the offset
 * to the position) and the position as "x y 0" with the x, y the vertex has then (a Smudge moves them). This does the
 * same for the vertices of `locked` (`lockedPuppetSource`): the vertex standing at `points[i]` gets `depth[i]` and,
 * when `moved` has one entry per point, the place `moved[i]`. A vertex that stands at no point keeps what it has.
 */
nlohmann::json lockedWithDepth (
    nlohmann::json locked, const std::vector<std::array<float, 2>>& points, const std::vector<float>& depth,
    const std::vector<std::array<float, 2>>& moved
);

// the editor's Export depth (wallpaperui sub_1401CD6A0 + the scanline filler sub_14022B330, checked against a picture
// the real editor wrote: 99.7 % of the covered pixels identical, the rest one level off, the covered pixels exactly the
// same): the mesh's depth drawn as a grey picture of the layer's size (top row first). Every triangle is filled with
// the grey level of its corners' depth (5 % of width + height is white, below 0 black), the corners cut to whole
// pixels, a row at a time along the top-to-bottom edge; a pixel left empty takes the one below to its left when that is
// lit, every vertex marks its own pixel. `covered` (optional) gets the pixels that were drawn: the original's file is
// transparent everywhere else
std::vector<uint8_t> depthToGrey (
    const std::vector<std::array<float, 2>>& positions, const std::vector<std::array<uint32_t, 3>>& faces,
    const std::vector<float>& depth, int width, int height, std::vector<bool>* covered = nullptr
);

// the editor's Import depth for a grey picture (wallpaperui sub_1401CD400): a vertex takes the grey at its place,
// value * (width + height) * 0.05 / 255 with the mesh space shifted by half the picture and y flipped
std::vector<float> depthFromGrey (
    const std::vector<std::array<float, 2>>& positions, const std::vector<uint8_t>& grey, int width, int height
);
}
