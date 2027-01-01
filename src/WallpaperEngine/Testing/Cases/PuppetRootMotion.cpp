#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include "WallpaperEngine/Render/Objects/PuppetRootMotion.h"

using namespace WallpaperEngine::Render::Objects;
using Catch::Approx;

namespace {
constexpr uint32_t MovesX = 0x800;
constexpr uint32_t Turns = 0x8000;

glm::mat4 at (float x) { return glm::translate (glm::mat4 (1.0f), { x, 0.0f, 0.0f }); }

glm::mat4 turned (float degrees) {
    return glm::rotate (glm::mat4 (1.0f), glm::radians (degrees), glm::vec3 (0.0f, 1.0f, 0.0f));
}

PuppetRootMotionFrames walk () { return { .first = at (1.0f), .last = at (4.0f) }; }
}

TEST_CASE ("Root motion of a step without a lap is the plain way, backwards too", "[puppet][rootmotion]") {
    const auto frames = walk ();

    CHECK (measurePuppetRootMotion (MovesX, frames, at (2.0f), at (3.0f), 0.0f, 1.0f).offset.x == Approx (1.0f));
    CHECK (measurePuppetRootMotion (MovesX, frames, at (3.0f), at (2.0f), 0.0f, 0.5f).offset.x == Approx (-0.5f));
    CHECK (measurePuppetRootMotion (0x1000, frames, at (2.0f), at (3.0f), 0.0f, 1.0f).offset.x == 0.0f);
}

TEST_CASE ("Root motion over the end of a clip counts both edges and the laps between", "[puppet][rootmotion]") {
    const auto frames = walk ();

    CHECK (measurePuppetRootMotion (MovesX, frames, at (3.5f), at (1.5f), 1.0f, 1.0f).offset.x == Approx (1.0f));
    CHECK (measurePuppetRootMotion (MovesX, frames, at (3.5f), at (1.5f), 3.0f, 1.0f).offset.x == Approx (7.0f));
    CHECK (measurePuppetRootMotion (MovesX, frames, at (1.5f), at (3.5f), -1.0f, 1.0f).offset.x == Approx (-1.0f));
    CHECK (measurePuppetRootMotion (MovesX, frames, at (1.5f), at (3.5f), -2.0f, 1.0f).offset.x == Approx (-4.0f));
}

TEST_CASE ("Root motion turns up to half a circle in one step", "[puppet][rootmotion]") {
    const PuppetRootMotionFrames frames;
    const auto yaw = [&] (float from, float to) {
	return glm::degrees (measurePuppetRootMotion (Turns, frames, turned (from), turned (to), 0.0f, 1.0f).yaw);
    };

    CHECK (yaw (10.0f, 40.0f) == Approx (30.0f));
    CHECK (yaw (0.0f, 120.0f) == Approx (120.0f));
    CHECK (yaw (0.0f, -150.0f) == Approx (-150.0f));
}

TEST_CASE ("The root goes back to the first frame by the clip's weight", "[puppet][rootmotion]") {
    const auto frames = walk ();
    glm::vec3 position (3.0f, 5.0f, 0.0f);
    glm::quat orientation (1.0f, 0.0f, 0.0f, 0.0f);

    pullPuppetRoot (MovesX, frames, at (3.0f), 0.5f).apply (glm::mat4 (1.0f), 1.0f, position, orientation);
    CHECK (position.x == Approx (2.0f));
    CHECK (position.y == 5.0f);

    // under a parent turned by 90 degrees about z and twice the size, the model's x is the bone's -y
    const glm::mat4 parent = glm::rotate (glm::mat4 (1.0f), glm::radians (90.0f), glm::vec3 (0.0f, 0.0f, 1.0f));
    position = glm::vec3 (0.0f);
    pullPuppetRoot (MovesX, frames, at (3.0f), 1.0f).apply (parent, 2.0f, position, orientation);
    CHECK (position.x == Approx (0.0f).margin (1e-6));
    CHECK (position.y == Approx (1.0f));

    const PuppetRootMotionFrames still;
    orientation = glm::quat_cast (glm::mat3 (turned (60.0f)));
    position = glm::vec3 (0.0f);
    pullPuppetRoot (Turns, still, turned (60.0f), 1.0f).apply (glm::mat4 (1.0f), 1.0f, position, orientation);
    CHECK (std::abs (orientation.w) == Approx (1.0f));
}
