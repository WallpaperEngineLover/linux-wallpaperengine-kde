#include "PuppetDepth.h"

#include "ObjectTemplates.h"

#include "AssetJson.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

namespace WallpaperEngine::Editor {
namespace {
    float falloff (const std::array<float, 2>& at, const DepthBrush& brush) {
	const float soft = (1.0f - brush.hardness) * (brush.size * 0.5f);
	const float outer = brush.size * 0.5f + soft;
	const float dx = (at[0] - brush.x) * brush.scaleX;
	const float dy = (at[1] - brush.y) * brush.scaleY;
	const float squared = dy * dy + dx * dx;

	if (squared > outer * outer) {
	    return -1.0f;
	}

	const float distance = std::sqrt (squared);
	const float t = std::min (
	    1.0f, std::max (0.0f, (brush.size * 0.5f - (distance - soft)) / ((distance + soft) - (distance - soft)))
	);

	return (3.0f - (t + t)) * (t * t);
    }
}

void smudgeDepthDab (
    std::vector<std::array<float, 2>>& positions, std::vector<float>& depth, const std::vector<Vec3>& world,
    const Mat4& model, const Vec3& point, const Vec3& worldDelta, const DepthBrush& brush
) {
    const size_t count = std::min ({ depth.size (), positions.size (), world.size () });
    float local[3];

    for (int axis = 0; axis < 3; axis++) {
	local[axis] = model.at (axis, 0) * worldDelta[0] + model.at (axis, 1) * worldDelta[1]
	    + model.at (axis, 2) * worldDelta[2];
    }

    const float unit = brush.extent * 0.000029999999f;
    const float soft = (1.0f - brush.hardness) * (brush.size * 0.5f);
    const float outer = brush.size * 0.5f + soft;

    for (size_t v = 0; v < count; v++) {
	const float dx = (world[v][0] - point[0]) * brush.scaleX;
	const float dy = (world[v][1] - point[1]) * brush.scaleX;
	const float dz = (world[v][2] - point[2]) * brush.scaleX;
	const float squared = dx * dx + dy * dy + dz * dz;

	if (squared > outer * outer) {
	    continue;
	}

	const float distance = std::sqrt (squared);
	const float t = std::min (
	    1.0f, std::max (0.0f, (brush.size * 0.5f - (distance - soft)) / ((distance + soft) - (distance - soft)))
	);
	const float step = (3.0f - (t + t)) * (t * t) * brush.opacity * unit;

	positions[v][0] += local[0] * step;
	positions[v][1] += local[1] * step;
	depth[v] += local[2] * step;
    }
}

void paintDepthDab (
    std::vector<float>& depth, const std::vector<std::array<float, 2>>& positions, DepthBrushType type,
    const DepthBrush& brush
) {
    const size_t count = std::min (depth.size (), positions.size ());

    if (type == DepthBrushType::Smooth) {
	float sum = 0.0f;
	float weight = 0.0f;

	for (size_t v = 0; v < count; v++) {
	    if (const float f = falloff (positions[v], brush); f >= 0.0f) {
		sum += f * depth[v];
		weight += f;
	    }
	}

	if (!(weight > 0.00000011920929f)) {
	    return;
	}

	const float average = sum / weight;

	for (size_t v = 0; v < count; v++) {
	    if (const float f = falloff (positions[v], brush); f >= 0.0f) {
		depth[v] = (average - depth[v]) * (f * brush.opacity) + depth[v];
	    }
	}

	return;
    }

    const float unit = brush.extent * 0.050000001f * 0.015f;

    for (size_t v = 0; v < count; v++) {
	const float f = falloff (positions[v], brush);

	if (f < 0.0f) {
	    continue;
	}

	const float step = f * brush.opacity * unit;

	if (type == DepthBrushType::Flatten) {
	    if (depth[v] > 0.0f) {
		depth[v] -= std::min (depth[v], step);
	    } else if (depth[v] < 0.0f) {
		depth[v] += std::min (-depth[v], step);
	    }
	} else {
	    depth[v] += type == DepthBrushType::Lower ? -step : step;
	}
    }
}

nlohmann::json depthSamples (
    const std::vector<std::array<float, 2>>& positions, const std::vector<float>& depth, double extrusionScale
) {
    nlohmann::json values = nlohmann::json::array ();

    for (size_t v = 0; v < positions.size (); v++) {
	values.push_back (
	    ObjectTemplates::vector3 (positions[v][0], positions[v][1], v < depth.size () ? depth[v] : 0.0f)
	);
    }

    return { { "values", values }, { "extrusionscale", extrusionScale } };
}

nlohmann::json lockedWithDepth (
    nlohmann::json locked, const std::vector<std::array<float, 2>>& points, const std::vector<float>& depth,
    const std::vector<std::array<float, 2>>& moved
) {
    if (!locked.contains ("puppet") || !locked["puppet"].is_object () || !locked["puppet"].contains ("vertices")
	|| !locked["puppet"]["vertices"].is_array ()) {
	return locked;
    }

    std::map<std::pair<long, long>, size_t> byPlace;

    for (size_t i = 0; i < points.size (); i++) {
	byPlace.emplace (
	    std::pair<long, long> { std::lround (points[i][0] * 1000.0f), std::lround (points[i][1] * 1000.0f) }, i
	);
    }

    for (auto& vertex : locked["puppet"]["vertices"]) {
	float x = 0, y = 0, z = 0;

	if (!hasString (vertex, "position")
	    || std::sscanf (vertex["position"].get<std::string> ().c_str (), "%f %f %f", &x, &y, &z) != 3) {
	    continue;
	}

	const auto found = byPlace.find ({ std::lround (x * 1000.0f), std::lround (y * 1000.0f) });

	if (found == byPlace.end () || found->second >= depth.size ()) {
	    continue;
	}

	const size_t i = found->second;

	if (moved.size () == points.size ()) {
	    x = moved[i][0];
	    y = moved[i][1];
	}

	vertex["position"] = ObjectTemplates::vector3 (x, y, 0.0f);
	vertex["offset"] = ObjectTemplates::vector3 (0.0f, 0.0f, depth[i]);
    }

    return locked;
}

std::vector<float> depthFromGrey (
    const std::vector<std::array<float, 2>>& positions, const std::vector<uint8_t>& grey, int width, int height
) {
    std::vector<float> depth (positions.size (), 0.0f);

    if (width <= 0 || height <= 0 || grey.size () < static_cast<size_t> (width) * static_cast<size_t> (height)) {
	return depth;
    }

    for (size_t v = 0; v < positions.size (); v++) {
	const int x = static_cast<int> (std::floor (positions[v][0] + width * 0.5f));
	const int y = static_cast<int> (std::floor (height * 0.5f - positions[v][1]));

	if (x < 0 || y < 0 || x >= width || y >= height) {
	    continue;
	}

	depth[v]
	    = static_cast<float> (grey[static_cast<size_t> (y) * static_cast<size_t> (width) + static_cast<size_t> (x)])
	    * static_cast<float> (width + height) * 0.05f / 255.0f;
    }

    return depth;
}

namespace {
    struct GreyCorner {
	int x, y;
	float level;
    };

    // the editor's buffer: row 0 is the bottom of the picture (the mesh's +y side); the file is written flipped
    struct GreyCanvas {
	int width;
	int height;
	std::vector<uint8_t> buffer;
	std::vector<bool> drawn;

	GreyCanvas (int width, int height) :
	    width (width), height (height),
	    buffer (static_cast<size_t> (std::max (width, 0)) * static_cast<size_t> (std::max (height, 0)), 0),
	    drawn (buffer.size (), false) { }

	void put (int x, int y, float level) {
	    if (x < 0 || y < 0 || x >= width || y >= height) {
		return;
	    }

	    const size_t at = static_cast<size_t> (y) * static_cast<size_t> (width) + static_cast<size_t> (x);

	    buffer[at] = static_cast<uint8_t> (std::min (255.0f, std::floor (level * 255.0f + 0.5f)));
	    drawn[at] = true;
	}

	// the scanline fill of wallpaperui sub_14022B330: the edge from the top to the bottom corner against the two
	// others, a row at a time, the position along each edge accumulating 1 / its height; the corners are sorted by
	// y
	void fillTriangle (const GreyCorner (&c)[3]) {
	    const auto longHeight = static_cast<float> (c[2].y - c[0].y);

	    for (int part = 0; part < 2; part++) {
		const GreyCorner& from = c[part];
		const GreyCorner& to = c[part + 1];
		const auto shortHeight = static_cast<float> (to.y - from.y);

		if (shortHeight == 0.0f) {
		    continue;
		}

		float along = static_cast<float> (from.y - c[0].y) / longHeight;
		float alongShort = 0.0f;

		for (int y = from.y; y < to.y; y++) {
		    int xl = c[0].x + static_cast<int> (along * static_cast<float> (c[2].x - c[0].x));
		    float levelL = c[0].level + along * (c[2].level - c[0].level);
		    int xs = from.x + static_cast<int> (alongShort * static_cast<float> (to.x - from.x));
		    float levelS = from.level + alongShort * (to.level - from.level);

		    along += 1.0f / longHeight;
		    alongShort += 1.0f / shortHeight;

		    if (xl > xs) {
			std::swap (xl, xs);
			std::swap (levelL, levelS);
		    }

		    if (xs == xl) {
			continue;
		    }

		    const float step = 1.0f / static_cast<float> (xs - xl);
		    float t = 0.0f;

		    for (int x = xl; x < xs; x++) {
			put (x, y, levelL + t * (levelS - levelL));
			t += step;
		    }
		}
	    }
	}

	// a pixel that stayed empty takes the one below it to the left (the next row's pixel i - 1)
	void fillGaps () {
	    for (int y = 0; y + 1 < height; y++) {
		for (int x = width - 1; x > 0; x--) {
		    const size_t here = static_cast<size_t> (y) * static_cast<size_t> (width) + static_cast<size_t> (x);
		    const size_t below = here + static_cast<size_t> (width) - 1;

		    if (buffer[below] != 0 && buffer[here] == 0) {
			buffer[here] = buffer[below];
			drawn[here] = drawn[below];
		    }
		}
	    }
	}
    };

    // the grey level of a depth: 5 % of the picture's size is white
    float greyLevel (float depth, float scale) {
	return std::clamp (std::isfinite (depth) ? depth / scale : 0.0f, 0.0f, 1.0f);
    }

    void drawDepth (
	GreyCanvas& canvas, const std::vector<std::array<float, 2>>& positions,
	const std::vector<std::array<uint32_t, 3>>& faces, const std::vector<float>& depth
    ) {
	const float scale = static_cast<float> (canvas.width + canvas.height) * 0.050000001f;
	const float halfWidth = static_cast<float> (canvas.width) * 0.5f;
	const float halfHeight = static_cast<float> (canvas.height) * 0.5f;

	// a corner far off the picture (or not a number) is pulled to the picture's surroundings: the cut to int stays
	// defined
	const float limit = static_cast<float> (std::max (canvas.width, canvas.height)) * 3.0f;
	const auto cut = [limit] (float value) {
	    return static_cast<int> (std::isfinite (value) ? std::clamp (value, -limit, limit) : 0.0f);
	};

	for (const auto& face : faces) {
	    if (face[0] >= positions.size () || face[1] >= positions.size () || face[2] >= positions.size ()
		|| face[0] >= depth.size () || face[1] >= depth.size () || face[2] >= depth.size ()) {
		continue;
	    }

	    GreyCorner c[3];

	    for (int k = 0; k < 3; k++) {
		const size_t vertex = face[static_cast<size_t> (k)];

		c[k] = { cut (halfWidth + positions[vertex][0]), cut (halfHeight + positions[vertex][1]),
			 greyLevel (depth[vertex], scale) };
	    }

	    std::sort (c, c + 3, [] (const GreyCorner& a, const GreyCorner& b) { return a.y < b.y; });

	    if (c[2].y != c[0].y) {
		canvas.fillTriangle (c);
	    }
	}

	canvas.fillGaps ();

	for (size_t v = 0; v < positions.size () && v < depth.size (); v++) {
	    canvas.put (
		cut (halfWidth + positions[v][0]), cut (halfHeight + positions[v][1]), greyLevel (depth[v], scale)
	    );
	}
    }
}

std::vector<uint8_t> depthToGrey (
    const std::vector<std::array<float, 2>>& positions, const std::vector<std::array<uint32_t, 3>>& faces,
    const std::vector<float>& depth, const int width, const int height, std::vector<bool>* covered
) {
    GreyCanvas canvas (width, height);

    if (width > 0 && height > 0) {
	drawDepth (canvas, positions, faces, depth);
    }

    const size_t pixels = canvas.buffer.size ();
    std::vector<uint8_t> grey (pixels, 0);

    if (covered != nullptr) {
	covered->assign (pixels, false);
    }

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    const size_t from
		= static_cast<size_t> (height - 1 - y) * static_cast<size_t> (width) + static_cast<size_t> (x);
	    const size_t to = static_cast<size_t> (y) * static_cast<size_t> (width) + static_cast<size_t> (x);

	    grey[to] = canvas.buffer[from];

	    if (covered != nullptr) {
		(*covered)[to] = canvas.drawn[from];
	    }
	}
    }

    return grey;
}
}
