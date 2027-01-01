#pragma once

#include <array>
#include <optional>

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Render/Objects/ParticleMeshCollision.h"

/**
 * WE 2.9's collision operators with flags & 4: a particle is a sphere of half its size instead of a point. Checked
 * against the original's kernels (`tools/wecompare/probes/collision_kernels.py`)
 */
namespace WallpaperEngine::Render::Objects::SphereCollision {
using Behavior = Data::Model::ParticleCollisionBehavior;

struct Body {
    glm::vec3 position {};
    glm::vec3 velocity {};
    float radius = 0.0f;
    bool dead = false;
};

struct Contact {
    /** away from the shape, unit length */
    glm::vec3 normal;
    /** how far the sphere is in, 0 or less */
    float depth;
};

struct Capsule {
    glm::vec3 start;
    glm::vec3 direction;
    float length;
    float radius;
};

/** the plane's normal and distance count in units of the normal's length; nullopt when that is 0 or not finite */
struct Plane {
    glm::vec3 normal;
    float distance;

    static std::optional<Plane> from (const glm::vec3& normal, float distance);
};

[[nodiscard]] std::optional<Contact> touch (const Body& body, const Plane& plane);
[[nodiscard]] std::optional<Contact> touchSphere (const Body& body, const glm::vec3& center, float radius);
/** keeps the deepest of the capsules the body touches in best, the later one of two alike */
void touchCapsule (const Body& body, const Capsule& capsule, std::optional<Contact>& best);
void respond (Body& body, const Contact& contact, Behavior behavior, float bounce);

/** the rectangle's corners around its origin, facing the normal; nullopt when it has no area */
[[nodiscard]] std::optional<std::array<glm::vec3, 4>> quad (
    const glm::vec3& origin, const glm::vec3& normal, const glm::vec3& right, const glm::vec3& up,
    const glm::vec2& halfSize
);
/** what a sphere that moved from previous to the body's position hit on the way; metric is the particles' space's */
void respond (
    Body& body, const glm::vec3& previous, const ParticleMeshCollision::SphereHit& hit, const glm::mat3& metric,
    Behavior behavior, float bounce
);

/** the walls at x = 0, y = 0, x = width and y = height of the world, one axis after the other */
class Bounds {
public:
    Bounds (const glm::vec2& size, const glm::mat4& toWorld);
    void collide (Body& body, Behavior behavior, float bounce) const;

private:
    struct Axis {
	glm::vec3 row;
	glm::vec3 back;
	float offset;
	float scale;
	float size;
    };

    std::array<Axis, 2> m_axes {};
    bool m_usable = false;
};
}
