#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace WallpaperEngine::Editor {
using Vec3 = std::array<float, 3>;

// a 4x4 matrix as glm and the original keep it: column major, element (column, row) at [column * 4 + row]
struct Mat4 {
    std::array<float, 16> v = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };

    float& at (int column, int row) { return v[static_cast<size_t> (column) * 4 + row]; }
    [[nodiscard]] float at (int column, int row) const { return v[static_cast<size_t> (column) * 4 + row]; }
    [[nodiscard]] Vec3 column (int index) const { return { at (index, 0), at (index, 1), at (index, 2) }; }
};

Mat4 operator* (const Mat4& left, const Mat4& right);
Mat4 inverse (const Mat4& matrix);
// glm::rotate: the matrix times a rotation of `angle` radians about the normalised axis
Mat4 rotate (const Mat4& matrix, float angle, const Vec3& axis);
Vec3 transformPoint (const Mat4& matrix, const Vec3& point);

/** The 3D view of the puppet editor's displacement paint (wallpaperui.exe 2.8.42): the original does not move a
 *  camera, it turns the layer's model. `view` is the 4x4 at the puppet model's +2220, identity whenever an edit mode
 *  is entered and for Reset Camera (`resetPuppetWarpPivot`); the model matrix of the mesh is the layer's matrix times
 *  it. */
struct PuppetView {
    Mat4 view;
    // the editor camera's forward / right / up (the scene object's +352 / +364 / +376): a 2D scene looks along -z
    Vec3 forward = { 0, 0, -1 };
    Vec3 right = { 1, 0, 0 };
    Vec3 up = { 0, 1, 0 };
    // the layer's height (the model's +948): a pan of the whole picture height moves the model by this much
    float layerHeight = 1000.0f;

    // a 3D scene's camera in the layer's space (its plane is z = 0); without one the view has no perspective
    std::optional<Vec3> eye;

    // takes over the camera of a 3D scene for a layer with the matrix `layer`; one behind or in the layer's plane is
    // not taken
    void lookFrom (const Mat4& layer, const Vec3& cameraEye, const Vec3& cameraCentre, const Vec3& cameraUp);
    // A turned or raised point as the camera sees it on the layer's plane, so the flat picture stays where it is. z
    // grows towards the camera and runs evenly along a triangle; empty for a point the camera has behind it
    [[nodiscard]] std::optional<Vec3> seen (const Vec3& point) const;
    // the point a place on the plane and a z from `seen` came from
    [[nodiscard]] Vec3 unseen (const Vec3& place) const;

    void reset () { view = Mat4 (); }
    [[nodiscard]] bool turned () const;

    // Alt + left or middle drag: `dx`, `dy` are the pointer's move as a fraction of the viewport
    // times two (the original sends (now - before) / size * 2), in radians
    void orbit (float dx, float dy, const Mat4& model);
    // Alt + right drag: the model slides in the plane across the camera
    void pan (float dx, float dy, const Mat4& model);
};

std::vector<Vec3>
worldPositions (const Mat4& model, const std::vector<std::array<float, 2>>& positions, const std::vector<float>& depth);

std::vector<Vec3> vertexNormals (
    const std::vector<std::array<float, 2>>& positions, const std::vector<float>& depth,
    const std::vector<std::array<uint32_t, 3>>& faces
);

// the brightness of the editor's Show shading (assets shaders/editor/meshviewportshading.frag, checked against the real
// editor's picture 2026-11-27: a face looking at the viewer is 0.847 grey) for a vertex normal already turned by the
// view, +z towards the viewer: light = dot (normal, normalize (0.707, 0.707, 0.707)) * 0.5 + 0.5 and the grey is light
// ^ 0.7; the overlay's alpha is the paint panel's mask opacity (default 50 %)
float shadingGrey (const Vec3& viewNormal);

// the nearest triangle (smallest z toward the camera at +z) a ray straight down -z at (x, y) hits, and the hit point
std::optional<Vec3>
pickMesh (const std::vector<Vec3>& world, const std::vector<std::array<uint32_t, 3>>& faces, float x, float y);
}
