#include "PathText.h"

#include <algorithm>

#include "WallpaperEngine/Render/PathRibbon.h"

using namespace WallpaperEngine::Render;

std::vector<PathTextPlacement> WallpaperEngine::Render::placePathText (
    const PathCurve& curve, const Objects::TextLayoutResult& layout, const PathTextSettings& settings
) {
    std::vector<PathTextPlacement> placements (layout.pathGroups.size ());
    const auto& samples = curve.getSamples ();
    const float length = samples.empty () ? 0.0f : samples.back ().length;
    const bool closed = curve.getData ().closed;
    const float extent = layout.pathEnd - layout.pathStart;
    const PathRange range
	= pathFittedRange (length, closed, settings.progress, extent, settings.alignStart, settings.alignEnd);
    const bool shown = length > 0.0f
	&& (closed
	    || ((settings.alignStart || settings.progress > 0.0f) && (settings.alignEnd || settings.progress < 1.0f)));

    if (!shown) {
	return placements;
    }

    const float first = layout.pathStart - range.start;
    const float last = length - range.end + layout.pathEnd;

    for (size_t i = 0; i < placements.size (); i++) {
	const auto& group = layout.pathGroups[i];
	auto& placement = placements[i];

	if (group.end < group.start || (!closed && (group.start < first || group.end > last))) {
	    continue;
	}

	glm::vec3 position;
	glm::vec3 tangent;
	const float distance = (group.start + group.end) * 0.5f + range.start - layout.pathStart;

	curve.evaluate (distance / length, position, tangent);

	placement.visible = true;
	placement.position = glm::vec2 (position) + glm::vec2 (-tangent.y, tangent.x) * group.lineY;
	placement.direction = settings.turn ? glm::vec2 (tangent) : glm::vec2 (1.0f, 0.0f);
    }

    return placements;
}

glm::vec2 WallpaperEngine::Render::pathTextVertex (
    const Objects::TextPathGroup& group, const PathTextPlacement& placement, const glm::vec2& vertex, float lineOffset
) {
    if (!placement.visible) {
	return glm::vec2 (0.0f);
    }

    const float x = vertex.x - (group.start + group.end) * 0.5f;
    const float y = vertex.y - group.lineY + lineOffset;
    const glm::vec2 d = placement.direction;

    return placement.position + glm::vec2 (d.x * x - d.y * y, d.y * x + d.x * y);
}

glm::vec4 WallpaperEngine::Render::pathBounds (const PathCurve& curve) {
    const auto& points = curve.getData ().points;

    // WE: from the first point (zero without points) over every point, then over every curve sample
    if (points.empty ()) {
	return glm::vec4 (0.0f);
    }

    glm::vec4 bounds (
	points.front ().position.x, points.front ().position.y, points.front ().position.x, points.front ().position.y
    );
    const auto grow = [&bounds] (const glm::vec3& position) {
	bounds.x = std::min (position.x, bounds.x);
	bounds.y = std::min (position.y, bounds.y);
	bounds.z = std::max (position.x, bounds.z);
	bounds.w = std::max (position.y, bounds.w);
    };

    for (const auto& point : points) {
	grow (point.position);
    }

    for (const auto& sample : curve.getSamples ()) {
	grow (sample.position);
    }

    return bounds;
}
