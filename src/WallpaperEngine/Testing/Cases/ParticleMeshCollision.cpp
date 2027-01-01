#include "WallpaperEngine/Render/Objects/ParticleMeshCollision.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>

using WallpaperEngine::Render::Objects::ParticleCollisionSlice;
using WallpaperEngine::Render::Objects::ParticleMeshCollision;

namespace {
// a floor at y = 0 facing up (e1 x e2 = +y) and one at y = -1
std::vector<glm::vec3> floors () {
    return {
	{ -1.0f, 0.0f, -1.0f },  { -1.0f, 0.0f, 1.0f },  { 1.0f, 0.0f, -1.0f },
	{ -1.0f, -1.0f, -1.0f }, { -1.0f, -1.0f, 1.0f }, { 1.0f, -1.0f, -1.0f },
    };
}
}

TEST_CASE ("collisionmodelstatic hits the nearest face a step enters from the front") {
    const ParticleMeshCollision mesh (floors ());

    REQUIRE (mesh.size () == 2);

    const auto down = mesh.intersect ({ -0.5f, 1.0f, -0.5f }, { 0.0f, -4.0f, 0.0f }, false);
    REQUIRE (down.has_value ());
    CHECK (down->t == Catch::Approx (0.25f));
    CHECK (down->normal.y > 0.0f);

    CHECK_FALSE (mesh.intersect ({ -0.5f, -2.0f, -0.5f }, { 0.0f, 4.0f, 0.0f }, false).has_value ());
    // a mirrored model turns them around: the step up now enters the lower floor first, normal down
    const auto up = mesh.intersect ({ -0.5f, -2.0f, -0.5f }, { 0.0f, 4.0f, 0.0f }, true);
    REQUIRE (up.has_value ());
    CHECK (up->t == Catch::Approx (0.25f));
    CHECK (up->normal.y < 0.0f);

    CHECK_FALSE (mesh.intersect ({ -0.5f, 1.0f, -0.5f }, { 0.0f, -0.5f, 0.0f }, false).has_value ());
    CHECK_FALSE (mesh.intersect ({ 0.9f, 1.0f, 0.9f }, { 0.0f, -4.0f, 0.0f }, false).has_value ());
}

TEST_CASE ("collisionmodelstatic leaves out faces without area") {
    const ParticleMeshCollision mesh ({ { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 2.0f, 0.0f, 0.0f } });

    CHECK (mesh.size () == 0);
    CHECK_FALSE (mesh.intersect ({ 0.5f, 1.0f, 0.0f }, { 0.0f, -2.0f, 0.0f }, false).has_value ());
}

TEST_CASE ("collisionmodelstatic flags 4 sweeps a sphere against faces, edges and what it already overlaps") {
    const ParticleMeshCollision mesh (floors ());
    const glm::mat4 identity (1.0f);

    const auto face = mesh.sweepSphere ({ -0.5f, 1.0f, -0.5f }, { 0.0f, -4.0f, 0.0f }, 0.5f, identity);
    REQUIRE (face.has_value ());
    CHECK (face->t == Catch::Approx (0.125f));
    CHECK (face->depth == 0.0f);
    CHECK (face->normal.y == Catch::Approx (1.0f));

    const auto overlap = mesh.sweepSphere ({ -0.5f, 0.3f, -0.5f }, { 0.0f, -0.1f, 0.0f }, 0.5f, identity);
    REQUIRE (overlap.has_value ());
    CHECK (overlap->t == 0.0f);
    CHECK (overlap->depth == Catch::Approx (0.2f));

    // beside the long edge (x + z = 0): the sphere comes down on the edge, the normal points from it to the centre
    const auto edge = mesh.sweepSphere ({ 0.3f, 1.0f, 0.3f }, { 0.0f, -4.0f, 0.0f }, 0.5f, identity);
    REQUIRE (edge.has_value ());
    CHECK (edge->t == Catch::Approx ((1.0f - std::sqrt (0.07f)) / 4.0f).margin (1e-5));
    CHECK (edge->normal.x == Catch::Approx (0.3f).margin (1e-5));
    CHECK (edge->normal.y == Catch::Approx (std::sqrt (0.07f)).margin (1e-5));

    CHECK_FALSE (mesh.sweepSphere ({ 0.3f, 1.0f, 0.3f }, { 0.0f, -4.0f, 0.0f }, 0.0f, identity).has_value ());
    // the model scaled by 2 towards the particles: the floor is at the same height, the sphere twice as big in model
    // space but the same in particle space
    const auto scaled
	= mesh.sweepSphere ({ -0.5f, 1.0f, -0.5f }, { 0.0f, -4.0f, 0.0f }, 0.5f, glm::mat4 (glm::mat3 (2.0f)));
    REQUIRE (scaled.has_value ());
    CHECK (scaled->t == Catch::Approx (0.125f));
}

TEST_CASE ("collisionprecision slices test groups of four, cursor moved particles out of turn") {
    float phase = 0.0f;

    auto slice = ParticleCollisionSlice::next (phase, 0.1f, 0.5f, 1);
    CHECK (slice.period == 4);
    CHECK (slice.length == 0);
    CHECK_FALSE (slice.tests (0, false));
    CHECK (slice.tests (0, true));

    for (int frame = 0; frame < 3; frame++) {
	slice = ParticleCollisionSlice::next (phase, 0.1f, 0.5f, 1);
	CHECK (slice.length == 0);
    }

    slice = ParticleCollisionSlice::next (phase, 0.1f, 0.5f, 1);
    CHECK (slice.length == 4);
    CHECK (slice.tests (0, false));
    CHECK (phase == Catch::Approx (0.0f).margin (1e-6));

    // 1000 particles: 32 groups over a period of 128, a quarter of the way on tests groups 0..7
    phase = 0.0f;
    slice = ParticleCollisionSlice::next (phase, 0.125f, 0.5f, 1000);
    CHECK (slice.period == 128);
    CHECK (slice.first == 0);
    CHECK (slice.length == 32);
    CHECK (slice.tests (31, false));
    CHECK_FALSE (slice.tests (32, false));
    CHECK (slice.tests (128 + 5, false));
    CHECK (slice.tests (64, true));

    phase = 0.7f;
    slice = ParticleCollisionSlice::next (phase, 0.5f, 0.5f, 1000);
    CHECK (slice.period == 0);
    CHECK (phase == 0.0f);
    CHECK (slice.tests (999, false));
}

TEST_CASE ("The parts of a model appearance that isn't selected are not hit", "[particles]") {
    const std::vector<uint32_t> parts { 0, 1 };
    ParticleMeshCollision mesh (floors (), parts);
    const glm::vec3 start (-0.5f, 1.0f, -0.5f);
    const glm::vec3 step (0.0f, -4.0f, 0.0f);
    const auto both = mesh.intersect (start, step, false);
    REQUIRE (both.has_value ());

    mesh.hideParts ({ true, true });
    CHECK_FALSE (mesh.intersect (start, step, false).has_value ());
    CHECK_FALSE (mesh.sweepSphere (start, step, 0.1f, glm::mat4 (1.0f)).has_value ());

    mesh.hideParts ({ true, false });
    const auto second = mesh.intersect (start, step, false);
    mesh.hideParts ({ false, true });
    const auto first = mesh.intersect (start, step, false);
    REQUIRE (first.has_value ());
    REQUIRE (second.has_value ());
    CHECK (first->t != second->t);
    CHECK (std::min (first->t, second->t) == both->t);
}
