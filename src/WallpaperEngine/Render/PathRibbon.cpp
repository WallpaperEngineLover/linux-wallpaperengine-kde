#include "PathRibbon.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

using namespace WallpaperEngine::Render;

PathRange WallpaperEngine::Render::pathFittedRange (
    float pathLength, bool closed, float progress, float length, bool alignStart, bool alignEnd
) {
    const float p = std::min (1.0f, std::max (0.0f, progress));

    if (closed) {
	const float end = p != 1.0f ? p * pathLength : 0.0f;
	return { end - length, end };
    }

    const float firstEnd = alignStart ? length : 0.0f;
    const float firstStart = alignStart ? 0.0f : -length;
    const float lastStart = alignEnd ? pathLength - length : pathLength;
    const float lastEnd = alignEnd ? pathLength : pathLength + length;

    return { (1.0f - p) * firstStart + lastStart * p, (1.0f - p) * firstEnd + lastEnd * p };
}

namespace {
class Builder {
public:
    Builder (PathRibbon& ribbon, float width, bool looped, float start, const std::optional<PathRibbonFacing>& facing) :
	m_ribbon (ribbon), m_width (width), m_looped (looped), m_start (start), m_facing (facing) {
	if (facing.has_value ()) {
	    const glm::mat3 world (facing->world);
	    const float determinant = glm::determinant (world);

	    this->m_toObject = glm::inverse (world);
	    this->m_sign = determinant >= 0.0f ? 1.0f : -1.0f;
	}
    }

    // the sample's two edges, the first at +half width; facing the eye the side is across the view
    void add (float distance, float u, const glm::vec3& position, const glm::vec3& tangent) {
	glm::vec3 side (-tangent.y, tangent.x, 0.0f);
	glm::vec3 normal (0.0f, 0.0f, 1.0f);
	const float stored = this->m_looped ? distance - this->m_start : distance;

	if (this->m_facing.has_value ()) {
	    const glm::mat4& world = this->m_facing->world;
	    const glm::vec3 along = glm::normalize (glm::mat3 (world) * tangent);
	    const glm::vec3 toEye = this->m_facing->eye - glm::vec3 (world * glm::vec4 (position, 1.0f));
	    glm::vec3 across = glm::cross (toEye, along);

	    if (glm::dot (across, across) < std::max (glm::dot (toEye, toEye) * 1e-12f, 1e-12f)) {
		const glm::vec3 up = std::abs (along.y) >= 0.999f ? glm::vec3 (0, 0, 1) : glm::vec3 (0, 1, 0);
		across = glm::cross (up, along);
	    }

	    side = glm::normalize (this->m_toObject * across);
	    normal = glm::normalize (glm::cross (tangent, side)) * this->m_sign;
	}

	for (int edge = 0; edge < 2; edge++) {
	    const float offset = (edge == 0 ? 0.5f : -0.5f) * this->m_width;

	    this->m_ribbon.vertices.push_back (
		{
		    .position = position + side * offset,
		    .normal = normal,
		    .tangent = glm::vec4 (tangent, this->m_sign),
		    .texCoord = glm::vec2 (u, static_cast<float> (edge)),
		    .pathDistance = glm::vec2 (stored, 0.0f),
		}
	    );
	}
    }

private:
    PathRibbon& m_ribbon;
    float m_width;
    bool m_looped;
    float m_start;
    const std::optional<PathRibbonFacing>& m_facing;
    glm::mat3 m_toObject { 1.0f };
    float m_sign = 1.0f;
};
}

PathRibbon WallpaperEngine::Render::buildPathRibbon (
    const PathCurve& curve, const PathRibbonSettings& settings, const glm::vec2& imageSize
) {
    PathRibbon ribbon;
    const auto& samples = curve.getSamples ();
    const float pathLength = samples.empty () ? 0.0f : samples.back ().length;
    const bool closed = curve.getData ().closed;
    const bool looped = settings.mode == 0 && closed && pathLength > 0.0f;
    const float width = settings.width > 0.0f ? std::min (100000000.0f, settings.width) : imageSize.y;
    float length = settings.length > 0.0f ? std::min (100000000.0f, settings.length) : imageSize.x;

    if (looped) {
	length = std::min (pathLength, length);
    }

    if (width <= 0.0f || length <= 0.0f || samples.empty ()
	|| (settings.facing.has_value () && glm::determinant (glm::mat3 (settings.facing->world)) == 0.0f)) {
	return ribbon;
    }

    PathRange range { 0.0f, pathLength };

    if (settings.mode == 0) {
	range = pathFittedRange (pathLength, closed, settings.progress, length, settings.alignStart, settings.alignEnd);
    } else if (settings.mode != 2) {
	range.end = std::min (1.0f, std::max (0.0f, settings.progress)) * pathLength;
    }

    const float span = range.end - range.start;
    Builder builder (ribbon, width, looped, range.start, settings.facing);
    glm::vec3 position;
    glm::vec3 tangent;
    const auto at = [&] (float distance) {
	curve.evaluate (pathLength > 0.0f ? distance / pathLength : 0.0f, position, tangent);
    };

    at (range.start);
    builder.add (range.start, 0.0f, position, tangent);

    if (!looped && range.start < 0.0f && range.end > 0.0f) {
	at (0.0f);
	builder.add (0.0f, -range.start / span, position, tangent);
    }

    // the samples inside the range, a looped range that starts before 0 takes the lap before too
    const auto walk = [&] (float offset) {
	const float from = looped ? range.start : std::max (0.0f, range.start);
	auto sample = std::ranges::upper_bound (samples, from - offset, {}, &PathCurve::Sample::length);

	for (; sample != samples.end () && offset + sample->length < range.end; ++sample) {
	    const float distance = offset + sample->length;
	    builder.add (distance, (distance - range.start) / span, sample->position, sample->tangent);
	}
    };

    if (looped && range.start < 0.0f) {
	walk (-pathLength);
    }

    walk (0.0f);
    at (range.end);
    builder.add (range.end, 1.0f, position, tangent);

    for (uint32_t first = 0; first + 3 < ribbon.vertices.size (); first += 2) {
	for (const uint32_t index : { 0u, 1u, 2u, 2u, 1u, 3u }) {
	    ribbon.indices.push_back (first + index);
	}
    }

    if (settings.mode == 2) {
	const float feather = std::max (0.0f, settings.feather);
	const float p = std::min (1.0f, std::max (0.0f, settings.progress));

	ribbon.reveal = glm::vec2 (
	    std::min (pathLength, p * (feather + pathLength)), std::min ((1.0f - p) * (feather + pathLength), feather)
	);
    }

    return ribbon;
}

std::optional<glm::vec2> PathRibbon::pick (const glm::mat4& mvp, const glm::vec2& ndc) const {
    const float limit = this->reveal.x >= 0.0f ? this->reveal.x : std::numeric_limits<float>::max ();
    float nearest = std::numeric_limits<float>::max ();
    std::optional<glm::vec2> found;

    for (size_t first = 0; first + 2 < this->indices.size (); first += 3) {
	const std::array corners {
	    &this->vertices[this->indices[first]],
	    &this->vertices[this->indices[first + 1]],
	    &this->vertices[this->indices[first + 2]],
	};
	glm::vec3 x;
	glm::vec3 y;
	glm::vec3 w;

	for (int corner = 0; corner < 3; corner++) {
	    const glm::vec4 clip = mvp * glm::vec4 (corners[corner]->position, 1.0f);
	    x[corner] = clip.x - ndc.x * clip.w;
	    y[corner] = clip.y - ndc.y * clip.w;
	    w[corner] = clip.w;
	}

	glm::vec3 share = glm::cross (x, y);
	const float sum = share.x + share.y + share.z;

	if (sum == 0.0f) {
	    continue;
	}

	share /= sum;
	const float depth = glm::dot (share, w);

	if (share.x < 0.0f || share.y < 0.0f || share.z < 0.0f || depth <= 0.0f || depth >= nearest) {
	    continue;
	}

	const float along = share.x * corners[0]->pathDistance.x + share.y * corners[1]->pathDistance.x
	    + share.z * corners[2]->pathDistance.x;

	if (along >= 0.0f && along <= limit) {
	    nearest = depth;
	    found = share.x * corners[0]->texCoord + share.y * corners[1]->texCoord + share.z * corners[2]->texCoord;
	}
    }

    return found;
}
