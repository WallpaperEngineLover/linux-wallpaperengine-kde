#pragma once

#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

#include "WallpaperEngine/Data/Model/Object.h"

namespace WallpaperEngine::Render::Objects::ParticleDetail {
enum class RendererKind { Sprite, SpriteTrail, Rope, RopeTrail };

struct RendererPlan {
    RendererKind kind = RendererKind::Sprite;
    int subdivision = 0;
    /** the entry itself: orientation, and what only its kind reads */
    Data::Model::ParticleRenderer source;
};

/** What the renderer list of a particle file turns into: WE draws every entry whose name it knows, in the file's order.
 *  The rope settings belong to the system, the last renderer that has them counts */
struct RenderersPlan {
    std::vector<RendererPlan> renderers;
    float uvScale = 1.0f;
    bool ropeScrolling = false;
    bool ropeSmoothing = false;
    bool trailScrolling = false;
    /** ropetrail: the points of a particle's history and the seconds it spans, 0 points without one */
    int trailSegments = 0;
    float trailLength = 1.0f;

    [[nodiscard]] bool has (RendererKind kind) const {
	return std::ranges::any_of (renderers, [kind] (const RendererPlan& plan) { return plan.kind == kind; });
    }

    [[nodiscard]] bool hasSprites () const { return has (RendererKind::Sprite) || has (RendererKind::SpriteTrail); }
};

inline RenderersPlan planRenderers (const std::vector<Data::Model::ParticleRenderer>& renderers) {
    constexpr std::array<std::string_view, 4> names { "sprite", "spritetrail", "rope", "ropetrail" };
    RenderersPlan plan;

    for (const auto& renderer : renderers) {
	const auto kind = std::ranges::find (names, renderer.name);

	if (kind == names.end ()) {
	    continue;
	}

	RendererPlan& entry = plan.renderers.emplace_back ();

	entry.kind = static_cast<RendererKind> (kind - names.begin ());
	entry.source = renderer;

	if (entry.kind != RendererKind::Rope && entry.kind != RendererKind::RopeTrail) {
	    continue;
	}

	entry.subdivision = std::clamp (static_cast<int> (renderer.subdivision), 0, 32);

	if (renderer.uvScale != 0.0f) {
	    plan.uvScale = renderer.uvScale;
	}

	if (entry.kind == RendererKind::Rope) {
	    plan.ropeScrolling |= renderer.uvScrolling;
	    plan.ropeSmoothing |= !renderer.uvScrolling && renderer.uvSmoothing;
	} else {
	    plan.trailScrolling |= renderer.uvScrolling;
	    plan.trailSegments = std::clamp (static_cast<int> (renderer.segments), 2, 32);
	    plan.trailLength = std::max (renderer.length, 0.001f);
	}
    }

    return plan;
}
}
