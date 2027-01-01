#include "SheetDepth.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace WallpaperEngine::Editor {
using namespace ImageOps;

namespace SheetDepthDetail {
    Field nearestFill (const Gray& known, const Field& values, Field& distance) {
	Gray unknown (known.width, known.height, 1, 255);

	for (size_t i = 0; i < known.at.size (); i++) {
	    if (known.at[i] != 0) {
		unknown.at[i] = 0;
	    }
	}

	Plane<int32_t> labels;

	distance = distanceLabelled (unknown, labels);

	int32_t most = 0;

	for (const int32_t label : labels.at) {
	    most = std::max (most, label);
	}

	std::vector<float> table (static_cast<size_t> (most) + 1, 0.0f);

	for (size_t i = 0; i < known.at.size (); i++) {
	    if (known.at[i] != 0 && labels.at[i] > 0) {
		table[static_cast<size_t> (labels.at[i])] = values.at[i];
	    }
	}

	Field made (known.width, known.height);

	for (size_t i = 0; i < made.at.size (); i++) {
	    made.at[i] = table[static_cast<size_t> (std::max (labels.at[i], 0))];
	}

	return made;
    }

    namespace {
	float bilinear (const Field& level, int x, int y, int scale) {
	    const float fx = static_cast<float> (x) / static_cast<float> (scale);
	    const float fy = static_cast<float> (y) / static_cast<float> (scale);
	    const int ix = std::min (static_cast<int> (fx), level.width - 1);
	    const int iy = std::min (static_cast<int> (fy), level.height - 1);
	    const int ix1 = std::min (ix + 1, level.width - 1);
	    const int iy1 = std::min (iy + 1, level.height - 1);
	    const float ax = fx - static_cast<float> (ix);
	    const float ay = fy - static_cast<float> (iy);
	    const float top = (1.0f - ax) * level (ix, iy) + ax * level (ix1, iy);
	    const float bottom = (1.0f - ax) * level (ix, iy1) + ax * level (ix1, iy1);

	    return (1.0f - ay) * top + bottom * ay;
	}

	float reach (float distance) { return std::max ((distance - 1.0f) * 0.5f, 0.0f); }
    }

    Field smooth (const Gray& unknown, const Field& distance, const Field& filled) {
	Plane<int32_t> labels;
	const int count = components (unknown, labels);
	Field out = filled;
	const int width = unknown.width, height = unknown.height;

	struct Extent {
	    float most;
	    int left, top, right, bottom;
	};

	// found in one go: a picture of lace has thousands of holes
	std::vector<Extent> extents (static_cast<size_t> (count), { -1.0f, width, height, -1, -1 });

	for (int y = 0; y < height; y++) {
	    for (int x = 0; x < width; x++) {
		Extent& extent = extents[static_cast<size_t> (labels (x, y))];

		extent.most = std::max (extent.most, distance (x, y));
		extent.left = std::min (extent.left, x);
		extent.right = std::max (extent.right, x);
		extent.top = std::min (extent.top, y);
		extent.bottom = std::max (extent.bottom, y);
	    }
	}

	for (int label = 1; label < count; label++) {
	    const auto [most, left, top, right, bottom] = extents[static_cast<size_t> (label)];

	    if (right < 0) {
		continue;
	    }

	    const float region = reach (most);
	    const int pad = std::max (1, static_cast<int> (std::ceil (region * 3.0f)));
	    const int x0 = std::max (left - pad, 0), y0 = std::max (top - pad, 0);
	    const int x1 = std::min (right + 1 + pad, width), y1 = std::min (bottom + 1 + pad, height);
	    const Rect box { x0, y0, x1 - x0, y1 - y0 };
	    // the pyramid is built from the fill as it came in, the writes go to the output
	    std::vector<Field> levels { cut (filled, box) };
	    std::vector<float> radii { 0.0f };
	    std::vector<int> scales { 1 };
	    float sum = 0.0f;
	    int scale = 1;

	    while (levels.size () < 14) {
		const Field& last = levels.back ();

		if (std::min (last.width, last.height) <= 1 || region <= radii.back ()) {
		    break;
		}

		levels.push_back (pyrDown (last));
		sum += static_cast<float> (scale * scale);
		scale *= 2;
		radii.push_back (std::sqrt (sum));
		scales.push_back (scale);
	    }

	    Field roi = cut (out, box);

	    for (int y = 0; y < box.height; y++) {
		for (int x = 0; x < box.width; x++) {
		    if (labels (box.x + x, box.y + y) != label) {
			continue;
		    }

		    const float r = reach (distance (box.x + x, box.y + y));
		    size_t i = 1;

		    while (i < radii.size () && r > radii[i]) {
			i++;
		    }

		    if (i >= radii.size ()) {
			roi (x, y) = bilinear (levels.back (), x, y, scales.back ());

			continue;
		    }

		    const float span = radii[i] - radii[i - 1];
		    float t = span <= 1.1920929e-07f ? 0.0f : (r - radii[i - 1]) / span;

		    t = std::clamp (t, 0.0f, 1.0f);

		    const float a = bilinear (levels[i - 1], x, y, scales[i - 1]);
		    const float b = bilinear (levels[i], x, y, scales[i]);

		    roi (x, y) = (1.0f - t) * a + b * t;
		}
	    }

	    const Field blurred = gaussian5 (roi);

	    for (int y = 0; y < box.height; y++) {
		for (int x = 0; x < box.width; x++) {
		    if (labels (box.x + x, box.y + y) != label) {
			continue;
		    }

		    const float w = std::min (reach (distance (box.x + x, box.y + y)), 1.0f);
		    const float k = (3.0f - (w + w)) * (w * w);

		    roi (x, y) = (1.0f - k) * roi (x, y) + k * blurred (x, y);
		}
	    }

	    paste (out, roi, box.x, box.y);
	}

	return out;
    }
}

namespace {
    int radiusOf (int width, int height, int times) {
	const float scaled = static_cast<float> (std::min (width, height) * times) / 518.0f;

	return std::max (1, static_cast<int> (std::nearbyint (scaled)));
    }

    Gray alphaPart (const TextureImage& image, int x, int y, int width, int height) {
	Gray made (width, height);

	for (int row = 0; row < height; row++) {
	    for (int column = 0; column < width; column++) {
		made (column, row) = image.rgba[(static_cast<size_t> (y + row) * image.width + x + column) * 4 + 3];
	    }
	}

	return made;
    }

    bool any (const Gray& mask) {
	return std::any_of (mask.at.begin (), mask.at.end (), [] (uint8_t v) { return v != 0; });
    }
}

std::optional<Field> sheetDepth (const SheetDepthInput& input, std::string* error) {
    const int width = input.width, height = input.height;
    const int sheetWidth = input.sheet.width, sheetHeight = input.sheet.height;

    if (width <= 0 || height <= 0 || input.sourceDepth.width != width || input.sourceDepth.height != height
	|| sheetWidth <= 0 || sheetHeight <= 0) {
	fail (error, "Failed loading character sheet depth data.");

	return std::nullopt;
    }

    std::map<std::string, const SheetDepthImage*> images;

    for (const auto& image : input.images) {
	if (image.id.empty () || images.count (image.id) != 0) {
	    fail (error, "Invalid character sheet depth component data.");

	    return std::nullopt;
	}

	images[image.id] = &image;
    }

    Field out (sheetWidth, sheetHeight);
    Gray covered (sheetWidth, sheetHeight);
    const int fillRadius = radiusOf (width, height, 10);
    const int rimRadius = radiusOf (width, height, 2);

    for (const auto& p : input.placements) {
	const auto found = images.find (p.id);

	if (found == images.end () || p.source.width <= 0 || p.source.height <= 0
	    || p.source.width != p.destination.width || p.source.height != p.destination.height) {
	    fail (error, "Invalid character sheet depth placement data.");

	    return std::nullopt;
	}

	const SheetDepthImage& record = *found->second;

	if (record.image.width != width || record.image.height != height) {
	    fail (error, "Failed loading a character sheet depth component.");

	    return std::nullopt;
	}

	const int lowX = std::min (p.source.x, p.destination.x), lowY = std::min (p.source.y, p.destination.y);
	const int ox = lowX < 0 ? -lowX : 0, oy = lowY < 0 ? -lowY : 0;
	const int cw = std::min ({ p.source.width - ox, width - p.source.x - ox, sheetWidth - p.destination.x - ox });
	const int ch
	    = std::min ({ p.source.height - oy, height - p.source.y - oy, sheetHeight - p.destination.y - oy });

	if (cw <= 0 || ch <= 0) {
	    continue;
	}

	const int sx = p.source.x + ox, sy = p.source.y + oy;
	Gray component = alphaPart (record.image, sx, sy, cw, ch);

	for (auto& v : component.at) {
	    v = v > 0 ? 255 : 0;
	}

	Gray fill (cw, ch);

	for (const auto& mask : record.fills) {
	    if (mask.width != width || mask.height != height) {
		fail (error, "Failed loading a character sheet depth fill mask.");

		return std::nullopt;
	    }

	    const Gray part = alphaPart (mask, sx, sy, cw, ch);

	    for (size_t i = 0; i < fill.at.size (); i++) {
		fill.at[i] = static_cast<uint8_t> (std::min (255, fill.at[i] + part.at[i]));
	    }
	}

	Field depth = cut (input.sourceDepth, { sx, sy, cw, ch });

	for (auto& v : fill.at) {
	    v = v > 0 ? 255 : 0;
	}

	if (any (fill)) {
	    fill = erode (dilate (fill, ellipse (3)), ellipse (3));

	    Gray grown = dilate (
		[&] {
		    Gray inside = fill;

		    for (size_t i = 0; i < inside.at.size (); i++) {
			inside.at[i] &= component.at[i];
		    }

		    return inside;
		}(),
		ellipse (2 * fillRadius + 1)
	    );
	    Gray known (cw, ch);

	    for (size_t i = 0; i < grown.at.size (); i++) {
		grown.at[i] &= component.at[i];
		known.at[i] = static_cast<uint8_t> (~grown.at[i] & component.at[i]);
	    }

	    if (any (known)) {
		Field distance;
		const Field nearest = SheetDepthDetail::nearestFill (known, depth, distance);
		const Field smoothed = SheetDepthDetail::smooth (grown, distance, nearest);

		for (size_t i = 0; i < depth.at.size (); i++) {
		    if (grown.at[i] != 0) {
			depth.at[i] = smoothed.at[i];
		    }
		}
	    }
	}

	const int dx = p.destination.x + ox, dy = p.destination.y + oy;

	for (int y = 0; y < ch; y++) {
	    for (int x = 0; x < cw; x++) {
		if (component (x, y) != 0) {
		    out (dx + x, dy + y) = depth (x, y);
		    covered (dx + x, dy + y) = 255;
		}
	    }
	}
    }

    for (int y = 0; y < sheetHeight; y++) {
	for (int x = 0; x < sheetWidth; x++) {
	    if (input.sheet.rgba[(static_cast<size_t> (y) * sheetWidth + x) * 4 + 3] > 0 && covered (x, y) == 0) {
		fail (error, "The character sheet depth data does not match the packed sheet.");

		return std::nullopt;
	    }
	}
    }

    Gray eroded = erode (covered, ellipse (2 * rimRadius + 1));
    Plane<int32_t> labels;
    const int count = components (covered, labels);
    const Field inside = distance3 (covered);
    std::vector<bool> seen (static_cast<size_t> (count), false);
    std::vector<float> best (static_cast<size_t> (count), -1.0f);
    std::vector<std::pair<int, int>> where (static_cast<size_t> (count), { 0, 0 });

    for (int y = 0; y < sheetHeight; y++) {
	for (int x = 0; x < sheetWidth; x++) {
	    const int label = labels (x, y);

	    if (label <= 0) {
		continue;
	    }

	    if (eroded (x, y) != 0) {
		seen[static_cast<size_t> (label)] = true;
	    }

	    if (inside (x, y) > best[static_cast<size_t> (label)]) {
		best[static_cast<size_t> (label)] = inside (x, y);
		where[static_cast<size_t> (label)] = { x, y };
	    }
	}
    }

    for (int label = 1; label < count; label++) {
	if (!seen[static_cast<size_t> (label)]) {
	    eroded (where[static_cast<size_t> (label)].first, where[static_cast<size_t> (label)].second) = 255;
	}
    }

    if (!any (eroded)) {
	fail (error, "The character sheet depth map does not contain any visible pixels.");

	return std::nullopt;
    }

    Gray unknown (sheetWidth, sheetHeight);

    for (size_t i = 0; i < unknown.at.size (); i++) {
	unknown.at[i] = static_cast<uint8_t> (~eroded.at[i]);
    }

    Field distance;
    Field nearest = SheetDepthDetail::nearestFill (eroded, out, distance);

    if (any (unknown)) {
	nearest = SheetDepthDetail::smooth (unknown, distance, nearest);
    }

    return nearest;
}
}
