#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include "WallpaperEngine/Render/Objects/SpriteLayer.h"

using namespace WallpaperEngine::Render::Objects;
using Catch::Approx;

namespace {
bool near (const glm::vec4& a, const glm::vec4& b) {
    return glm::all (glm::lessThan (glm::abs (a - b), glm::vec4 (1e-5f)));
}

SpriteView frontView () {
    SpriteView view;
    view.eye = { 0.0f, 0.0f, 10.0f };
    view.view = glm::lookAt (view.eye, glm::vec3 (0.0f), glm::vec3 (0.0f, 1.0f, 0.0f));
    return view;
}
}

TEST_CASE ("WE 2.9 sprites face the camera, size on both axes, the texture's aspect on the second") {
    const SpriteTransformInput input { .size = 2.0f, .aspect = 0.5f };
    const glm::mat4 world = glm::translate (glm::mat4 (1.0f), glm::vec3 (1.0f, 2.0f, 3.0f));
    const glm::mat4 m = spriteTransform (input, world, frontView (), false);

    CHECK (near (m[0], { 2.0f, 0.0f, 0.0f, 0.0f }));
    CHECK (near (m[1], { 0.0f, 1.0f, 0.0f, 0.0f }));
    CHECK (near (m[2], { 0.0f, 0.0f, -1.0f, 0.0f }));
    CHECK (near (m[3], { 1.0f, 2.0f, 3.0f, 1.0f }));
}

TEST_CASE ("WE 2.9 sprite roll is in degrees, counter-clockwise, and the occlusion test variant skips it") {
    const SpriteTransformInput input { .rotation = 90.0f };
    const glm::mat4 rolled = spriteTransform (input, glm::mat4 (1.0f), frontView (), false);

    CHECK (near (rolled[0], { 0.0f, 1.0f, 0.0f, 0.0f }));
    CHECK (near (rolled[1], { -1.0f, 0.0f, 0.0f, 0.0f }));

    const glm::mat4 test = spriteTransform (input, glm::mat4 (1.0f), frontView (), true);

    CHECK (near (test[0], { 1.0f, 0.0f, 0.0f, 0.0f }));
}

TEST_CASE ("WE 2.9 sprites take the object's scale and flip with a mirrored object") {
    const glm::mat4 world = glm::scale (glm::mat4 (1.0f), glm::vec3 (-2.0f, 3.0f, 1.0f));
    const glm::mat4 m = spriteTransform ({}, world, frontView (), false);

    CHECK (near (m[0], { -2.0f, 0.0f, 0.0f, 0.0f }));
    CHECK (near (m[1], { 0.0f, 3.0f, 0.0f, 0.0f }));
}

TEST_CASE ("WE 2.9 axis sprites turn around their axis towards the eye") {
    SpriteTransformInput input { .orientation = 1, .axis = { 0.0f, 1.0f, 0.0f } };
    SpriteView view = frontView ();
    view.eye = { 10.0f, 5.0f, 0.0f };
    const glm::mat4 m = spriteTransform (input, glm::mat4 (1.0f), view, false);

    CHECK (near (m[1], { 0.0f, 1.0f, 0.0f, 0.0f }));
    CHECK (near (m[2], { -1.0f, 0.0f, 0.0f, 0.0f }));
    CHECK (near (m[0], { 0.0f, 0.0f, -1.0f, 0.0f }));
}

TEST_CASE ("WE 2.9 sprite occlusion fade: integer samples per pixel against the expected area") {
    CHECK (spriteOcclusionFade (2000, 2, 1000.0f, 0.5f, 1.0f) == Approx (0.512f));
    CHECK (spriteOcclusionFade (4000, 2, 1000.0f, 0.5f, 1.0f) == Approx (1.0f));
    CHECK (spriteOcclusionFade (3, 2, 1000.0f, 0.5f, 1.0f) == Approx (0.0f));
    CHECK (spriteOcclusionDistanceScale (2.0f, 1.0f, { 0.0f, 0.0f, 6.0f }, frontView ()) == Approx (2.0f));
    CHECK (spriteOcclusionDistanceScale (2.0f, 0.0f, { 0.0f, 0.0f, 6.0f }, frontView ()) == Approx (0.0f));
}
