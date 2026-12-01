#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include <glm/vec3.hpp>

#include "CParticle.h"
#include "WallpaperEngine/Maths.h"

namespace WallpaperEngine::Render::Objects::ParticleDetail {
/** A blend window as sub_1401C2A40 stores it, active only when it changes anything (the loader's blended tags) */
struct BlendWindow {
    float inStart;
    float inScale;
    float outEnd;
    float outScale;
    bool active;
};

inline BlendWindow makeBlendWindow (const ParticleBlendWindow& window) {
    const float inStart = std::min (window.inStart, window.inEnd - 0.0001f);
    const float outEnd = window.outEnd <= window.outStart + 0.0001f ? window.outStart + 0.0001f : window.outEnd;
    const float inLength = window.inEnd - inStart;
    const float outLength = outEnd - window.outStart;
    const bool active = (window.inEnd > 0.01f || window.outStart < 0.99f)
	&& (window.outStart - window.inEnd > 0.01f || inLength > 0.01f || outLength > 0.01f);

    return { inStart, 1.0f / inLength, outEnd, 1.0f / outLength, active };
}

/** What the renderer list of a particle file turns into: the first renderer picks rope / ropetrail / spritetrail, a
 * sprite system that lists a spritetrail as well gets the extra trail pass */
struct RendererPlan {
    bool rope = false;
    bool trail = false;
    int ropeSubdivision = 4;
    int ropeSegments = 4;
    float ropeUVScale = 1.0f;
    bool ropeUVScrolling = false;
    float trailLength = 0.05f;
    float trailMaxLength = 10.0f;
    float trailMinLength = 0.0f;
    bool fadeAlpha = false;
    bool fadeSize = false;
    bool extraTrailPass = false;
    float extraTrailLength = 0.05f;
    float extraTrailMaxLength = 10.0f;
    float extraTrailMinLength = 0.0f;
};

inline RendererPlan planRenderers (const std::vector<ParticleRenderer>& renderers) {
    RendererPlan plan;

    if (renderers.empty ()) {
	return plan;
    }

    const auto& renderer = renderers[0];

    if (renderer.name == "rope" || renderer.name == "ropetrail") {
	plan.rope = true;
	plan.ropeSubdivision = std::clamp (static_cast<int> (renderer.subdivision), 0, 32);
	plan.ropeUVScale = renderer.uvScale;
	plan.ropeUVScrolling = renderer.uvScrolling;

	if (renderer.name == "ropetrail") {
	    // clamps from wallpaper64.exe sub_1401C5490
	    plan.trail = true;
	    plan.trailLength = std::max (renderer.length, 0.001f);
	    plan.ropeSegments = std::clamp (static_cast<int> (renderer.segments), 2, 32);
	    plan.fadeAlpha = renderer.fadeAlpha;
	    plan.fadeSize = renderer.fadeSize;
	}
    } else if (renderer.name == "spritetrail") {
	plan.trail = true;
	plan.trailLength = renderer.length;
	plan.trailMaxLength = renderer.maxLength;
	plan.trailMinLength = renderer.minLength;
    } else {
	for (size_t i = 1; i < renderers.size (); i++) {
	    if (renderers[i].name == "spritetrail") {
		plan.extraTrailPass = true;
		plan.extraTrailLength = renderers[i].length;
		plan.extraTrailMaxLength = renderers[i].maxLength;
		plan.extraTrailMinLength = renderers[i].minLength;
		break;
	    }
	}
    }

    return plan;
}

/** How many particles the pool holds: what the file asks for (a default when it asks for none), capped by the engine's
 *  particle limit and by the vertex floats it may allocate */
inline uint32_t poolSize (uint32_t asked, size_t floatsPerParticle) {
    const uint32_t requested = asked > 0 ? asked : DEFAULT_MAX_PARTICLES;

    return static_cast<uint32_t> (std::min<size_t> ({ requested, MAX_PARTICLES,
						      MAX_VERTEX_FLOATS / std::max<size_t> (floatsPerParticle, 1) }));
}

/** sub_14022A530 */
inline float blendWeight (const BlendWindow& window, const ParticleInstance& p) {
    const float life = p.age / p.lifetime;
    return std::clamp ((window.outEnd - life) * window.outScale, 0.0f, 1.0f)
	* std::clamp ((life - window.inStart) * window.inScale, 0.0f, 1.0f);
}

/** sub_1401D15A0 cases 0xB/0xC: a color moved in HSV by the override color's distance to the reference */
inline glm::vec3 shiftColor (const glm::vec3& rgb, const glm::vec3& shift) {
    const glm::vec3 hsv = WallpaperEngine::Maths::rgbToHsv (rgb);
    const float hue = shift.x + hsv.x;
    return WallpaperEngine::Maths::hsvToRgb (
	glm::vec3 (
	    hue - std::floor (hue), std::clamp (shift.y + hsv.y, 0.0f, 1.0f), std::clamp (shift.z + hsv.z, 0.0f, 1.0f)
	)
    );
}
}
