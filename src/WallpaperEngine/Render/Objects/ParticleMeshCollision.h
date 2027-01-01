#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace WallpaperEngine::Render::Objects {
/**
 * Which particles a collisionmodelstatic with a precision tests this frame: groups of four, at most 32 groups, so each
 * is tested once in `precision` seconds. A precision at or below the frame time tests all (period 0)
 */
struct ParticleCollisionSlice {
    uint32_t first = 0;
    uint32_t length = 0;
    uint32_t period = 0;

    static ParticleCollisionSlice next (float& phase, float dt, float precision, uint32_t maxParticles);
    /** a particle the cursor attract moved this frame (ops 51 / 52) is tested out of turn */
    [[nodiscard]] bool tests (uint32_t index, bool cursorMoved) const;
};

/**
 * What a WE 2.9 collisionmodelstatic particle operator hits: the model's triangles in its own space, in a bounding
 * volume tree. A particle's step is a segment that hits the nearest triangle it enters from the front (or the back
 * with a mirrored model), like WE's triangle test: edges e1 = v1 - v0, e2 = v2 - v0, 2^-21 of slack on the barycentric
 * bounds and on t, t kept to 0..1, the face normal e1 x e2 (unnormalized, negated when mirrored)
 */
class ParticleMeshCollision {
public:
    struct Triangle {
	glm::vec3 v0;
	glm::vec3 e1;
	glm::vec3 e2;
	glm::vec3 normal;
	uint32_t part = 0;
    };

    struct Hit {
	float t;
	glm::vec3 normal;
    };

    /** three corners and optionally a part number per triangle; degenerate ones (no area) are left out like WE does */
    explicit ParticleMeshCollision (const std::vector<glm::vec3>& corners, std::span<const uint32_t> parts = {});

    /** parts whose triangles nothing hits for now: the meshes of a model appearance that isn't selected */
    void hideParts (std::vector<bool> hidden) { this->m_hidden = std::move (hidden); }

    [[nodiscard]] std::optional<Hit> intersect (const glm::vec3& start, const glm::vec3& step, bool mirrored) const;

    struct ModelSpace {
	ModelSpace (const glm::mat4& toModel) :
	    toModel (toModel), linear (toModel), toParticles (glm::inverse (toModel)),
	    stretch (
		std::sqrt (
		    glm::dot (linear[0], linear[0]) + glm::dot (linear[1], linear[1]) + glm::dot (linear[2], linear[2])
		)
	    ) { }

	glm::mat4 toModel;
	glm::mat3 linear;
	glm::mat4 toParticles;
	float stretch;
    };

    struct SphereHit {
	float t;
	/** how far the sphere already reached into the face at t = 0 (0 for a hit while moving) */
	float depth;
	/** away from the face, in particle space; not unit length for a moving hit on an edge or corner */
	glm::vec3 normal;
    };

    /**
     * WE 2.9's flags & 4 variant (`sub_1402AFB10` .. `sub_1402B31B0`): a sphere of `radius` moving by `step` from
     * `start` (particle space) against the triangles taken to particle space by `toParticles`. Faces, edges as
     * cylinders and corners as spheres; a sphere that already overlaps a face, edge or corner while moving towards it
     * is reported at t = 0 with the overlap as depth
     */
    [[nodiscard]] std::optional<SphereHit>
    sweepSphere (const glm::vec3& start, const glm::vec3& step, float radius, const ModelSpace& space) const;
    [[nodiscard]] static std::optional<SphereHit>
    sweepSphere (std::span<const glm::vec3> face, const glm::vec3& start, const glm::vec3& step, float radius);
    [[nodiscard]] size_t size () const { return this->m_triangles.size (); }

private:
    struct Node {
	glm::vec3 low;
	glm::vec3 high;
	/** leaf: first triangle and count; inner: right child at first, count 0 */
	uint32_t first = 0;
	uint32_t count = 0;
    };

    uint32_t build (uint32_t first, uint32_t count);
    /** the shown triangles of the boxes, grown by `reach`, that the segment touches */
    template <typename Visit>
    void eachNear (const glm::vec3& start, const glm::vec3& step, float reach, const Visit& visit) const;
    [[nodiscard]] bool isHidden (const Triangle& triangle) const {
	return triangle.part < this->m_hidden.size () && this->m_hidden[triangle.part];
    }

    std::vector<Triangle> m_triangles;
    std::vector<Node> m_nodes;
    std::vector<bool> m_hidden;
};
}
