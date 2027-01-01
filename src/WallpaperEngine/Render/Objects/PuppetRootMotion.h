#pragma once

#include <cstdint>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace WallpaperEngine::Render::Objects {
/** The root bone of a clip with root motion (MDLA flags & 0x1F800) at its first and last frame */
struct PuppetRootMotionFrames {
    glm::mat4 first { 1.0f };
    glm::mat4 last { 1.0f };
    glm::mat3 inverseFirst { 1.0f };
};

/** How far a model's clips carried it, in the model's own space, and the clips' root motion flags: 0x800 / 0x1000 /
 *  0x2000 move along x / y / z, 0x8000 turns */
struct PuppetRootMotionSum {
    uint32_t flags = 0;
    glm::vec3 offset { 0.0f };
    float yaw = 0.0f;

    void add (const PuppetRootMotionSum& other, float weight = 1.0f);
};

/** The root bone's way between two poses of a clip (WE 2.9.72 `sub_140314A10`). laps counts the clip's ends passed in
 *  between, negative ones backwards: each edge is measured on its own and the whole laps in the middle are added */
[[nodiscard]] PuppetRootMotionSum measurePuppetRootMotion (
    uint32_t flags, const PuppetRootMotionFrames& frames, const glm::mat4& from, const glm::mat4& to, float laps,
    float weight
);

/** Takes the root motion out of a pose (WE 2.9.72 `sub_140314330`, `sub_1403006B0`): the root bone goes back to the
 *  first frame by weight, in the model's axes when it hangs from a parent */
struct PuppetRootPull {
    uint32_t flags = 0;
    glm::vec3 offset { 0.0f };
    glm::mat3 turn { 1.0f };

    /** parent is the rotation and place of the bone's parent in the pose, parentScale its scale */
    void apply (const glm::mat4& parent, float parentScale, glm::vec3& position, glm::quat& orientation) const;
};

[[nodiscard]] PuppetRootPull
pullPuppetRoot (uint32_t flags, const PuppetRootMotionFrames& frames, const glm::mat4& current, float weight);

// the object's angles turned by yaw about world y: added to y while x and z are about zero, else through the rotation
// matrix
[[nodiscard]] glm::vec3 turnPuppetRootMotion (const glm::vec3& angles, float yaw);
}
