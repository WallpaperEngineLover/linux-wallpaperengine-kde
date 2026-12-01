#include "WallpaperEngine/Render/Objects/CParticleDetail.h"

#undef CHECK

#include <catch2/catch_test_macros.hpp>

using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Render::Objects;
using namespace WallpaperEngine::Render::Objects::ParticleDetail;

namespace {
ParticleRenderer renderer (const char* name) {
    ParticleRenderer out;

    out.name = name;

    return out;
}
}

TEST_CASE ("A particle file without renderers keeps the sprite defaults") {
    const RendererPlan plan = planRenderers ({});

    CHECK_FALSE (plan.rope);
    CHECK_FALSE (plan.trail);
    CHECK_FALSE (plan.extraTrailPass);
    CHECK (plan.ropeSegments == 4);
    CHECK (plan.trailMaxLength == 10.0f);
}

TEST_CASE ("A ropetrail renderer clamps its segments, subdivision and length") {
    ParticleRenderer rope = renderer ("ropetrail");

    rope.segments = 1.0f;
    rope.subdivision = 99.0f;
    rope.length = 0.0f;
    rope.uvScale = 2.5f;
    rope.uvScrolling = true;
    rope.fadeAlpha = true;

    RendererPlan plan = planRenderers ({ rope });

    CHECK (plan.rope);
    CHECK (plan.trail);
    CHECK (plan.ropeSegments == 2);
    CHECK (plan.ropeSubdivision == 32);
    CHECK (plan.trailLength == 0.001f);
    CHECK (plan.ropeUVScale == 2.5f);
    CHECK (plan.ropeUVScrolling);
    CHECK (plan.fadeAlpha);
    CHECK_FALSE (plan.fadeSize);

    rope.segments = 500.0f;
    rope.subdivision = -3.0f;
    plan = planRenderers ({ rope });

    CHECK (plan.ropeSegments == 32);
    CHECK (plan.ropeSubdivision == 0);
}

TEST_CASE ("A plain rope renderer is no trail and leaves the trail length alone") {
    ParticleRenderer rope = renderer ("rope");

    rope.subdivision = 6.0f;
    rope.segments = 20.0f;
    rope.length = 7.0f;

    const RendererPlan plan = planRenderers ({ rope });

    CHECK (plan.rope);
    CHECK_FALSE (plan.trail);
    CHECK (plan.ropeSubdivision == 6);
    CHECK (plan.ropeSegments == 4);
    CHECK (plan.trailLength == 0.05f);
}

TEST_CASE ("A spritetrail first renderer takes its lengths as they are") {
    ParticleRenderer trail = renderer ("spritetrail");

    trail.length = 0.0f;
    trail.maxLength = 3.0f;
    trail.minLength = 1.0f;

    const RendererPlan plan = planRenderers ({ trail });

    CHECK (plan.trail);
    CHECK_FALSE (plan.rope);
    CHECK_FALSE (plan.extraTrailPass);
    CHECK (plan.trailLength == 0.0f);
    CHECK (plan.trailMaxLength == 3.0f);
    CHECK (plan.trailMinLength == 1.0f);
}

TEST_CASE ("A sprite system listing a spritetrail renderer later draws the trail pass too") {
    ParticleRenderer extra = renderer ("spritetrail");

    extra.length = 1.5f;
    extra.maxLength = 20.0f;
    extra.minLength = 0.25f;

    ParticleRenderer later = renderer ("spritetrail");

    later.length = 9.0f;

    const RendererPlan plan = planRenderers ({ renderer ("sprite"), extra, later });

    CHECK_FALSE (plan.trail);
    CHECK_FALSE (plan.rope);
    CHECK (plan.extraTrailPass);
    CHECK (plan.extraTrailLength == 1.5f);
    CHECK (plan.extraTrailMaxLength == 20.0f);
    CHECK (plan.extraTrailMinLength == 0.25f);
    CHECK_FALSE (planRenderers ({ renderer ("sprite"), renderer ("rope") }).extraTrailPass);
}

TEST_CASE ("A rope first renderer ignores a spritetrail after it") {
    const RendererPlan plan = planRenderers ({ renderer ("rope"), renderer ("spritetrail") });

    CHECK (plan.rope);
    CHECK_FALSE (plan.extraTrailPass);
}

TEST_CASE ("The particle pool is capped by the particle limit and the vertex budget") {
    CHECK (poolSize (0, 100) == DEFAULT_MAX_PARTICLES);
    CHECK (poolSize (250, 100) == 250);
    CHECK (poolSize (5000000, 4) == MAX_PARTICLES);
    CHECK (poolSize (1000000, 1000) == MAX_VERTEX_FLOATS / 1000);
    CHECK (poolSize (10, 0) == 10);
}
