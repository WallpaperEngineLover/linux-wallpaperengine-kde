#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <tuple>
#include <vector>

#include <glm/vec3.hpp>

#include "CParticle.h"
#include "WallpaperEngine/Maths.h"

namespace WallpaperEngine::Render::Objects::ParticleDetail {
/** A blend window as WE stores it, active only when it changes anything (the loader's blended tags) */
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

/** WE runs the operators twice at half the step when the fps setting is 1..20 */
inline bool runsHalfSteps (int frameRate) { return frameRate >= 1 && frameRate <= 20; }

/** A rope's UV length and the offset of its first segment (before the uvscale). `rate` and `lifetime` are the first
 * emitter rate times the count override and the first lifetimerandom mean times the lifetime override, 0 for
 * ropetrail. Plain: the particle count. uvscrolling:
 * rate x lifetime - 1, shifted by the dead particles. uvsmoothing, once the rope holds rate x lifetime - 1 particles:
 * the same length, the start shifted by clamp((lifetime - age of the first particle) x rate, 0, 1) - 1. While a rope is
 * not full the rate is capped at the fps setting */
struct RopeUV {
    float length;
    float offset;
};

inline RopeUV ropeUVLayout (
    bool scrolling, bool smoothing, float rate, float lifetime, uint32_t count, uint32_t deaths, float firstAge,
    int frameRate
) {
    if (rate * lifetime > static_cast<float> (count)) {
	rate = std::min (static_cast<float> (frameRate), rate);
    }
    const float expected = rate * lifetime;

    if (scrolling) {
	return { expected - 1.0f, static_cast<float> (deaths) };
    }

    if (smoothing && expected > 0.0f && count > 0 && static_cast<float> (count) >= expected - 1.0f) {
	return { expected - 1.0f, std::clamp ((lifetime - firstAge) * rate, 0.0f, 1.0f) - 1.0f };
    }

    return { static_cast<float> (count), 0.0f };
}

inline glm::vec4 particleNearFadePlane (const glm::mat4& projection) {
    // 2.9's g_ParticleNearFadePlane: the geometry shader rope / trail paths multiply alpha by smoothstep(0, 1,
    // dot(clip position, plane)), 1 at 0.05 units in front of the eye. WE draws with reversed depth and takes
    // w - z, which is (z + w) / 2 on GL's depth. Its 2D camera is far in front of the layers, so the fade is always
    // 1 there; here they sit on the eye plane
    if (projection[2][3] == 0.0f) {
	return { 0.0f, 0.0f, 0.0f, 1.0f };
    }

    const glm::vec4 q = projection * glm::vec4 (0.0f, 0.0f, -0.05f, 1.0f);
    const glm::vec4 plane (0.0f, 0.0f, 0.5f, 0.5f);
    const float scale = std::max (0.000001f, plane.z * q.z + plane.w * q.w);

    return plane / scale;
}

/** How many particles the pool holds: what the file asks for (a default when it asks for none), capped by the engine's
 *  particle limit and by the vertex floats it may allocate */
inline uint32_t poolSize (uint32_t asked, size_t floatsPerParticle) {
    const uint32_t requested = asked > 0 ? asked : DEFAULT_MAX_PARTICLES;

    return static_cast<uint32_t> (std::min<size_t> ({ requested, MAX_PARTICLES,
						      MAX_VERTEX_FLOATS / std::max<size_t> (floatsPerParticle, 1) }));
}

/** an instance override that is not there leaves the value as it is */
inline float factorOf (const DynamicValue* value) { return value != nullptr ? value->getFloat () : 1.0f; }

inline float blendWeight (const BlendWindow& window, const ParticleInstance& p) {
    if (!window.active) {
	return 1.0f;
    }

    const float life = p.age / p.lifetime;
    return std::clamp ((window.outEnd - life) * window.outScale, 0.0f, 1.0f)
	* std::clamp ((life - window.inStart) * window.inScale, 0.0f, 1.0f);
}

/**
 * WE 2.9 movement with gravityspeedlimit or flag 2: the velocity after this frame's gravity, before drag. Gravity adds
 * along its direction only until the velocity along it reaches the limit, and with restingStays a particle at rest
 * gets none
 */
inline glm::vec3
limitedGravity (const glm::vec3& velocity, const glm::vec3& gravity, float dt, float limit, bool restingStays) {
    const float strength = glm::length (gravity);
    const glm::vec3 direction = strength > 0.0f ? gravity / strength : gravity;
    if (restingStays && velocity == glm::vec3 (0.0f)) {
	return velocity;
    }

    return velocity + direction * std::min (strength * dt, std::max (0.0f, limit - glm::dot (velocity, direction)));
}

/** A layerimage emitter's pixels that lie in several bone capsules take the bone of the nearest pixel that lies in one,
 *  the first of equally near ones. Column by column outwards from the pixel: a big puppet has some hundred thousand */
template <class Pixels> void resolveOverlappedPixels (Pixels& pixels, const std::vector<bool>& overlapped) {
    struct Column {
	int x;
	size_t first;
	size_t end;
    };
    std::vector<size_t> settled;
    std::vector<Column> columns;

    for (size_t n = 0; n < pixels.size (); n++) {
	if (!overlapped[n]) {
	    settled.push_back (n);
	}
    }

    std::ranges::sort (settled, [&pixels] (const size_t a, const size_t b) {
	return std::tuple (pixels[a].x, pixels[a].y, a) < std::tuple (pixels[b].x, pixels[b].y, b);
    });

    for (size_t at = 0; at < settled.size (); at++) {
	if (const int x = pixels[settled[at]].x; columns.empty () || columns.back ().x != x) {
	    columns.push_back ({ x, at, at });
	}

	columns.back ().end = at + 1;
    }

    const auto below = [&pixels] (const size_t n, const int y) { return pixels[n].y < y; };

    for (size_t m = 0; m < pixels.size (); m++) {
	if (!overlapped[m]) {
	    continue;
	}

	const int x = pixels[m].x;
	const int y = pixels[m].y;
	int64_t best = std::numeric_limits<int64_t>::max ();
	size_t nearest = pixels.size ();

	const auto look = [&] (const Column& column) {
	    const auto first = settled.begin () + static_cast<std::ptrdiff_t> (column.first);
	    const auto end = settled.begin () + static_cast<std::ptrdiff_t> (column.end);
	    const auto from = std::lower_bound (first, end, y, below);
	    const auto offer = [&] (const size_t n) {
		const int64_t dx = pixels[n].x - x;
		const int64_t dy = pixels[n].y - y;
		const int64_t squared = dx * dx + dy * dy;

		if (squared < best || (squared == best && n < nearest)) {
		    best = squared;
		    nearest = n;
		}
	    };

	    if (from != end) {
		offer (*from);
	    }

	    if (from != first) {
		offer (*std::lower_bound (first, from, static_cast<int> (pixels[*std::prev (from)].y), below));
	    }
	};
	const auto near = [&best, x] (const Column& column) {
	    const int64_t dx = column.x - x;
	    return dx * dx <= best;
	};
	const auto start = std::ranges::lower_bound (columns, x, {}, &Column::x);
	auto right = start;
	auto left = start;

	while (true) {
	    const bool goRight = right != columns.end () && near (*right);
	    const bool goLeft = left != columns.begin () && near (*std::prev (left));

	    if (goRight) {
		look (*right++);
	    }

	    if (goLeft) {
		look (*--left);
	    }

	    if (!goRight && !goLeft) {
		break;
	    }
	}

	pixels[m].bone = nearest < pixels.size () ? pixels[nearest].bone : 0xFF;
    }
}

/** WE: a color moved in HSV by the override color's distance to the reference. A nearly grey one has no hue to move, it
 *  takes the override's (2.9) */
inline glm::vec3 shiftColor (const glm::vec3& rgb, const glm::vec3& shift, const float overrideHue) {
    const glm::vec3 hsv = WallpaperEngine::Maths::rgbToHsv (rgb);
    const float hue = hsv.y >= 0.0099999998f ? shift.x + hsv.x : overrideHue;
    return WallpaperEngine::Maths::hsvToRgb (
	glm::vec3 (
	    hue - std::floor (hue), std::clamp (shift.y + hsv.y, 0.0f, 1.0f), std::clamp (shift.z + hsv.z, 0.0f, 1.0f)
	)
    );
}
}
