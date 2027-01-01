#include "WallpaperEngine/Render/Objects/CParticleDetail.h"

#undef CHECK

#include <algorithm>
#include <limits>
#include <random>
#include <vector>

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

TEST_CASE ("A renderer with an unknown name is left out") {
    CHECK (planRenderers ({}).renderers.empty ());
    CHECK (planRenderers ({ renderer ("nothing") }).renderers.empty ());

    const RenderersPlan plan = planRenderers ({ renderer ("nothing"), renderer ("spritetrail") });

    REQUIRE (plan.renderers.size () == 1);
    CHECK (plan.renderers[0].kind == RendererKind::SpriteTrail);
}

TEST_CASE ("A ropetrail renderer clamps its segments, subdivision and length") {
    ParticleRenderer rope = renderer ("ropetrail");

    rope.segments = 1.0f;
    rope.subdivision = 99.0f;
    rope.length = 0.0f;
    rope.uvScale = 2.5f;
    rope.uvScrolling = true;

    RenderersPlan plan = planRenderers ({ rope });

    CHECK (plan.renderers[0].kind == RendererKind::RopeTrail);
    CHECK (plan.renderers[0].subdivision == 32);
    CHECK (plan.trailSegments == 2);
    CHECK (plan.trailLength == 0.001f);
    CHECK (plan.trailScrolling);
    CHECK_FALSE (plan.ropeScrolling);
    CHECK (plan.uvScale == 2.5f);

    rope.segments = 500.0f;
    rope.subdivision = -3.0f;
    rope.uvScale = 0.0f;
    plan = planRenderers ({ rope });

    CHECK (plan.trailSegments == 32);
    CHECK (plan.renderers[0].subdivision == 0);
    CHECK (plan.uvScale == 1.0f);
}

TEST_CASE ("A plain rope renderer keeps no history") {
    ParticleRenderer rope = renderer ("rope");

    rope.subdivision = 6.0f;
    rope.segments = 20.0f;
    rope.length = 7.0f;

    const RenderersPlan plan = planRenderers ({ rope });

    CHECK (plan.renderers[0].kind == RendererKind::Rope);
    CHECK (plan.renderers[0].subdivision == 6);
    CHECK (plan.trailSegments == 0);
}

TEST_CASE ("Every renderer of a particle file draws, in the file's order") {
    ParticleRenderer trail = renderer ("ropetrail");

    trail.segments = 6.0f;
    trail.length = 0.5f;

    const RenderersPlan plan
	= planRenderers ({ renderer ("sprite"), renderer ("spritetrail"), trail, renderer ("rope") });

    REQUIRE (plan.renderers.size () == 4);
    CHECK (plan.renderers[0].kind == RendererKind::Sprite);
    CHECK (plan.renderers[1].kind == RendererKind::SpriteTrail);
    CHECK (plan.renderers[2].kind == RendererKind::RopeTrail);
    CHECK (plan.renderers[3].kind == RendererKind::Rope);
    CHECK (plan.hasSprites ());
    CHECK (plan.trailSegments == 6);
    CHECK (plan.trailLength == 0.5f);
    CHECK_FALSE (planRenderers ({ renderer ("rope") }).hasSprites ());
}

TEST_CASE ("The particle pool is capped by the particle limit and the vertex budget") {
    CHECK (poolSize (0, 100) == DEFAULT_MAX_PARTICLES);
    CHECK (poolSize (250, 100) == 250);
    CHECK (poolSize (5000000, 4) == MAX_PARTICLES);
    CHECK (poolSize (1000000, 1000) == MAX_VERTEX_FLOATS / 1000);
    CHECK (poolSize (10, 0) == 10);
}

TEST_CASE ("Gravity with a speed limit stops adding at the limit along its direction") {
    const glm::vec3 gravity (0.0f, -600.0f, 0.0f);

    glm::vec3 velocity = limitedGravity (glm::vec3 (80.0f, 0.0f, 0.0f), gravity, 0.1f, 150.0f, false);
    CHECK (velocity.x == 80.0f);
    CHECK (velocity.y == -60.0f);

    velocity = limitedGravity (glm::vec3 (80.0f, -120.0f, 0.0f), gravity, 0.1f, 150.0f, false);
    CHECK (velocity.y == -150.0f);

    velocity = limitedGravity (glm::vec3 (0.0f, -200.0f, 0.0f), gravity, 0.1f, 150.0f, false);
    CHECK (velocity.y == -200.0f);

    velocity = limitedGravity (glm::vec3 (500.0f, 0.0f, 0.0f), gravity, 0.1f, 150.0f, false);
    CHECK (velocity.y == -60.0f);
}

TEST_CASE ("Movement flag 2 leaves particles at rest where they are") {
    const glm::vec3 gravity (0.0f, -600.0f, 0.0f);
    const float none = std::numeric_limits<float>::max ();

    CHECK (limitedGravity (glm::vec3 (0.0f), gravity, 0.1f, none, true) == glm::vec3 (0.0f));
    CHECK (limitedGravity (glm::vec3 (1.0f, 0.0f, 0.0f), gravity, 0.1f, none, true).y == -60.0f);
    CHECK (limitedGravity (glm::vec3 (0.0f), gravity, 0.1f, none, false).y == -60.0f);
    CHECK (limitedGravity (glm::vec3 (0.0f), glm::vec3 (0.0f), 0.1f, 5.0f, false) == glm::vec3 (0.0f));
}

TEST_CASE ("Only a rope renderer smooths its UVs, and not while it scrolls") {
    ParticleRenderer rope = renderer ("rope");
    rope.uvSmoothing = true;
    CHECK (planRenderers ({ rope }).ropeSmoothing);

    rope.uvScrolling = true;
    CHECK (planRenderers ({ rope }).ropeScrolling);
    CHECK_FALSE (planRenderers ({ rope }).ropeSmoothing);

    ParticleRenderer trail = renderer ("ropetrail");
    trail.uvSmoothing = true;
    CHECK_FALSE (planRenderers ({ trail }).ropeSmoothing);
}

TEST_CASE ("A rope's UV length follows WE 2.9's rate x lifetime rule") {
    const RopeUV plain = ropeUVLayout (false, false, 10.0f, 2.0f, 20, 7, 0.3f, 60);
    CHECK (plain.length == 20.0f);
    CHECK (plain.offset == 0.0f);

    const RopeUV scrolling = ropeUVLayout (true, false, 10.0f, 2.0f, 12, 7, 0.3f, 60);
    CHECK (scrolling.length == 19.0f);
    CHECK (scrolling.offset == 7.0f);

    CHECK (ropeUVLayout (true, false, 0.0f, 0.0f, 12, 7, 0.3f, 60).length == -1.0f);

    const RopeUV smoothing = ropeUVLayout (false, true, 10.0f, 2.0f, 19, 0, 1.95f, 60);
    CHECK (smoothing.length == 19.0f);
    CHECK (std::abs (smoothing.offset - (0.5f - 1.0f)) < 1e-5f);
    CHECK (ropeUVLayout (false, true, 10.0f, 2.0f, 19, 0, 0.1f, 60).offset == 0.0f);

    const RopeUV filling = ropeUVLayout (false, true, 10.0f, 2.0f, 12, 0, 1.95f, 60);
    CHECK (filling.length == 12.0f);
    CHECK (filling.offset == 0.0f);

    CHECK (ropeUVLayout (true, false, 40.0f, 2.0f, 30, 0, 0.3f, 15).length == 29.0f);
    CHECK (ropeUVLayout (true, false, 40.0f, 2.0f, 80, 0, 0.3f, 15).length == 79.0f);
}

TEST_CASE ("Particle operators run in two half steps up to 20 fps") {
    CHECK_FALSE (runsHalfSteps (0));
    CHECK (runsHalfSteps (1));
    CHECK (runsHalfSteps (20));
    CHECK_FALSE (runsHalfSteps (21));
}

TEST_CASE ("The particle near fade plane reaches 1 at 0.05 in front of the eye like WE 2.9's") {
    const auto fade = [] (const glm::mat4& projection, float viewZ) {
	return glm::dot (projection * glm::vec4 (3.0f, -2.0f, viewZ, 1.0f), particleNearFadePlane (projection));
    };

    const glm::mat4 perspective = glm::perspective (glm::radians (50.0f), 16.0f / 9.0f, 0.01f, 10000.0f);
    CHECK (std::abs (fade (perspective, -0.05f) - 1.0f) < 1e-3f);
    CHECK (fade (perspective, -10.0f) > 1.0f);
    CHECK (std::abs (fade (perspective, -0.01f)) < 1e-3f);
    CHECK (std::abs (fade (perspective, -0.03f) - 0.5f) < 1e-3f);

    // a 2D scene's layers sit on the eye plane, the fade must not hide them
    const glm::mat4 ortho = glm::ortho (0.0f, 1920.0f, 0.0f, 1080.0f, 0.01f, 10000.0f);
    CHECK (fade (ortho, 0.0f) > 0.99f);
    CHECK (fade (ortho, -500.0f) > 0.99f);
}

TEST_CASE ("A nearly grey color takes the override's hue instead of a moved one") {
    const glm::vec3 shift (0.25f, 0.4f, 0.0f);
    const glm::vec3 grey = WallpaperEngine::Maths::rgbToHsv (shiftColor (glm::vec3 (0.5f), shift, 0.6f));
    CHECK (std::abs (grey.x - 0.6f) < 1e-3f);
    CHECK (std::abs (grey.y - 0.4f) < 1e-3f);

    const glm::vec3 red = WallpaperEngine::Maths::rgbToHsv (shiftColor (glm::vec3 (0.5f, 0.25f, 0.25f), shift, 0.6f));
    CHECK (std::abs (red.x - 0.25f) < 1e-3f);
}

TEST_CASE ("A pixel in several bone capsules takes the bone of the nearest pixel in only one") {
    struct Pixel {
	int16_t x = 0;
	int16_t y = 0;
	uint8_t bone = 0xFF;
    };

    std::mt19937 random (7);
    const auto below = [&random] (const int end) { return static_cast<int> (random () % static_cast<uint32_t> (end)); };

    for (int round = 0; round < 60; round++) {
	const int width = 1 + below (24);
	const int height = 1 + below (24);
	const int step = 1 + below (4);
	std::vector<Pixel> pixels;
	std::vector<bool> overlapped;

	for (int x = 0; x < width; x++) {
	    for (int y = 0; y < height; y++) {
		if (below (4) == 0) {
		    continue;
		}

		pixels.push_back (
		    { static_cast<int16_t> ((x - width / 2) * step), static_cast<int16_t> ((y - height / 2) * step),
		      static_cast<uint8_t> (below (200)) }
		);
		overlapped.push_back (below (10) < round % 11);
	    }
	}

	std::vector<Pixel> wanted = pixels;

	for (size_t m = 0; m < pixels.size (); m++) {
	    if (!overlapped[m]) {
		continue;
	    }

	    float best = std::numeric_limits<float>::max ();
	    wanted[m].bone = 0xFF;

	    for (size_t n = 0; n < pixels.size (); n++) {
		const auto dx = static_cast<float> (pixels[n].x - pixels[m].x);
		const auto dy = static_cast<float> (pixels[n].y - pixels[m].y);

		if (!overlapped[n] && best > dx * dx + dy * dy) {
		    best = dx * dx + dy * dy;
		    wanted[m].bone = pixels[n].bone;
		}
	    }
	}

	resolveOverlappedPixels (pixels, overlapped);
	CHECK (std::ranges::equal (pixels, wanted, {}, &Pixel::bone, &Pixel::bone));
    }
}
