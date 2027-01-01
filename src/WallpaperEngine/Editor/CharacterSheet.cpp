#include "CharacterSheet.h"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <map>

#include "WallpaperEngine/Editor/ImageOps.h"

namespace WallpaperEngine::Editor {
using namespace ImageOps;

namespace {
    struct Point {
	int x = 0;
	int y = 0;

	bool operator< (const Point& other) const { return x != other.x ? x < other.x : y < other.y; }
    };

    long long cross (const Point& o, const Point& a, const Point& b) {
	return static_cast<long long> (a.x - o.x) * (b.y - o.y) - static_cast<long long> (a.y - o.y) * (b.x - o.x);
    }

    // the strict corners of the hull (collinear points dropped, as Sklansky's scan in cv::convexHull does)
    std::vector<Point> hullOf (std::vector<Point> points) {
	std::sort (points.begin (), points.end ());
	points.erase (
	    std::unique (
		points.begin (), points.end (), [] (const Point& a, const Point& b) { return a.x == b.x && a.y == b.y; }
	    ),
	    points.end ()
	);

	if (points.size () < 3) {
	    return points;
	}

	std::vector<Point> hull (points.size () * 2);
	size_t k = 0;

	for (const auto& p : points) {
	    while (k >= 2 && cross (hull[k - 2], hull[k - 1], p) <= 0) {
		k--;
	    }

	    hull[k++] = p;
	}

	for (size_t i = points.size () - 1, lower = k + 1; i > 0; i--) {
	    while (k >= lower && cross (hull[k - 2], hull[k - 1], points[i - 1]) <= 0) {
		k--;
	    }

	    hull[k++] = points[i - 1];
	}

	hull.resize (k - 1);

	return hull;
    }

    // cv::LineIterator (8 connected, left to right) as Line draws the outline of a polygon
    void line (std::vector<uint8_t>& mask, int width, Point a, Point b) {
	int dx = b.x - a.x, dy = b.y - a.y;

	if (dx < 0) {
	    dx = -dx;
	    dy = -dy;
	    a = b;
	}

	int stepX = 1, stepY = 1;

	if (dy < 0) {
	    dy = -dy;
	    stepY = -1;
	}

	const bool vertical = dy > dx;

	if (vertical) {
	    std::swap (dx, dy);
	    std::swap (stepX, stepY);
	}

	int err = dx - (dy + dy);
	const int plusDelta = dx + dx, minusDelta = -(dy + dy);
	int minusShift = stepX, plusShift = 0, minusStep = 0, plusStep = stepY;

	if (vertical) {
	    std::swap (plusStep, plusShift);
	    std::swap (minusStep, minusShift);
	}

	Point p = a;

	for (int i = 0; i <= dx; i++) {
	    mask[static_cast<size_t> (p.y) * width + p.x] = 255;

	    const int take = err < 0 ? -1 : 0;

	    err += minusDelta + (plusDelta & take);
	    p.x += minusShift + (plusShift & take);
	    p.y += minusStep + (plusStep & take);
	}
    }

    constexpr int XyShift = 16;

    // CollectPolyEdges of OpenCV 4.4 for one polygon, lineType 0, shift 0
    void fillPoly (Gray& mask, const std::vector<Point>& polygon) {
	std::vector<ImageOps::PolyEdge> edges;
	const size_t count = polygon.size ();
	Point last = polygon[count - 1];

	for (size_t i = 0; i < count; i++) {
	    const Point next = polygon[i];

	    line (mask.at, mask.width, last, next);

	    if (last.y != next.y) {
		ImageOps::PolyEdge edge;
		const int64_t x0 = static_cast<int64_t> (last.x) << XyShift;
		const int64_t x1 = static_cast<int64_t> (next.x) << XyShift;

		if (last.y < next.y) {
		    edge.y0 = last.y;
		    edge.y1 = next.y;
		    edge.x = x0;
		} else {
		    edge.y0 = next.y;
		    edge.y1 = last.y;
		    edge.x = x1;
		}

		edge.dx = (x1 - x0) / (next.y - last.y);
		edges.push_back (edge);
	    }

	    last = next;
	}

	ImageOps::fillEdges (mask, edges, 255);
    }

    Gray alphaOf (const TextureImage& image) {
	Gray alpha (image.width, image.height);

	for (size_t i = 0; i < alpha.at.size (); i++) {
	    alpha.at[i] = image.rgba[i * 4 + 3];
	}

	return alpha;
    }

    TextureImage padImage (const TextureImage& image, int top, int bottom, int left, int right) {
	TextureImage made { image.width + left + right, image.height + top + bottom, {} };

	made.rgba.assign (static_cast<size_t> (made.width) * made.height * 4, 0);

	for (int y = 0; y < image.height; y++) {
	    std::copy_n (
		image.rgba.begin () + static_cast<size_t> (y) * image.width * 4, static_cast<size_t> (image.width) * 4,
		made.rgba.begin () + ((static_cast<size_t> (y) + top) * made.width + left) * 4
	    );
	}

	return made;
    }

    struct Component {
	size_t index = 0;
	std::string id;
	TextureImage colour;
	Gray alpha;
	Gray mask;
	SheetRect visible;
	SheetRect source;
	std::optional<std::array<float, 2>> pivot;
	std::optional<std::array<float, 4>> anchor;
    };

    struct Record {
	std::string id;
	SheetRect source;
	SheetRect destination;
	std::optional<std::array<float, 2>> pivot;
	std::optional<std::array<float, 4>> anchor;
    };

    Record recordOf (const Component& c, int x, int y) {
	Record r { c.id, c.source, { x, y, c.mask.width, c.mask.height }, std::nullopt, std::nullopt };

	if (c.pivot) {
	    r.pivot = std::array<float, 2> { static_cast<float> (x) + (*c.pivot)[0],
					     static_cast<float> (y) + (*c.pivot)[1] };
	}

	if (c.anchor) {
	    r.anchor = std::array<float, 4> { (*c.anchor)[0], (*c.anchor)[1], static_cast<float> (x) + (*c.anchor)[2],
					      static_cast<float> (y) + (*c.anchor)[3] };
	}

	return r;
    }

    // the visible pixel nearest to the alpha's centroid (cv::moments of the alpha as a binary image)
    std::optional<std::pair<int, int>> anchorPixel (const Gray& alpha, const SheetRect& area) {
	double m00 = 0.0, m10 = 0.0, m01 = 0.0;

	for (int y = 0; y < alpha.height; y++) {
	    for (int x = 0; x < alpha.width; x++) {
		if (alpha (x, y) != 0) {
		    m00 += 1.0;
		    m10 += x;
		    m01 += y;
		}
	    }
	}

	if (m00 <= 0.0) {
	    return std::nullopt;
	}

	const auto cy = static_cast<float> (m01 / m00);
	const auto cx = static_cast<float> (m10 / m00);
	float best = 3.4028235e38F;
	std::optional<std::pair<int, int>> found;

	for (int y = area.y; y < area.y + area.height; y++) {
	    for (int x = area.x; x < area.x + area.width; x++) {
		if (alpha (x, y) == 0) {
		    continue;
		}

		const float dy = static_cast<float> (y) - cy;
		const float dx = static_cast<float> (x) - cx;
		const float d = dy * dy + dx * dx;

		if (best > d) {
		    best = d;
		    found = std::make_pair (x, y);
		}
	    }
	}

	return found;
    }

    struct Run {
	int first;
	int last;
    };

    std::vector<std::vector<Run>> columnRuns (const Gray& mask) {
	std::vector<std::vector<Run>> columns (static_cast<size_t> (mask.width));

	for (int y = 0; y < mask.height; y++) {
	    const uint8_t* row = mask.row (y);

	    for (int x = 0; x < mask.width; x++) {
		if (row[x] == 0) {
		    continue;
		}

		auto& runs = columns[static_cast<size_t> (x)];

		if (!runs.empty () && runs.back ().last == y - 1) {
		    runs.back ().last = y;
		} else {
		    runs.push_back ({ y, y });
		}
	    }
	}

	return columns;
    }

    // the first free place, column by column from the left and from the top in each. A run in the way blocks every
    // place down to its own end, those are skipped at once
    std::optional<std::pair<int, int>> freeSpot (const Gray& occupancy, const Gray& mask) {
	const auto taken = columnRuns (occupancy), own = columnRuns (mask);
	const int spanX = occupancy.width - mask.width, spanY = occupancy.height - mask.height;

	for (int x = 0; x <= spanX; x++) {
	    int y = 0;

	    for (bool moved = true; moved && y <= spanY;) {
		moved = false;

		for (size_t dx = 0; dx < own.size () && y <= spanY; dx++) {
		    const auto& column = taken[static_cast<size_t> (x) + dx];

		    for (const Run& run : own[dx]) {
			for (auto hit = std::ranges::lower_bound (column, y + run.first, {}, &Run::last);
			     hit != column.end () && hit->first <= y + run.last; ++hit) {
			    y = hit->last + 1 - run.first;
			    moved = true;
			}
		    }
		}
	    }

	    if (y <= spanY) {
		return std::pair { x, y };
	    }
	}

	return std::nullopt;
    }

    void stamp (TextureImage& sheet, Gray& occupancy, const Component& c, int x, int y) {
	for (int dy = 0; dy < c.mask.height; dy++) {
	    for (int dx = 0; dx < c.mask.width; dx++) {
		const uint8_t m = c.mask (dx, dy);

		if (m == 0) {
		    continue;
		}

		occupancy (x + dx, y + dy) = m;
		std::copy_n (
		    c.colour.rgba.begin () + (static_cast<size_t> (dy) * c.colour.width + dx) * 4, 4,
		    sheet.rgba.begin () + ((static_cast<size_t> (y) + dy) * sheet.width + x + dx) * 4
		);
	    }
	}
    }

    void grow (TextureImage& sheet, Gray& occupancy, int bottom, int right) {
	sheet = padImage (sheet, 0, bottom, 0, right);
	occupancy = padConstant (occupancy, 0, bottom, 0, right, 0);
    }

    bool packFree (
	std::vector<Component>& parts, int border, bool reserved, TextureImage& sheet, std::vector<Record>& records
    ) {
	// MSVC's std::sort is an insertion sort below 33 elements: a stable sort, larger halo first
	std::stable_sort (parts.begin (), parts.end (), [] (const Component& a, const Component& b) {
	    return a.mask.width * a.mask.height > b.mask.width * b.mask.height;
	});

	sheet = parts[0].colour;

	Gray occupancy = parts[0].mask;
	bool grown = false;

	records.push_back (recordOf (parts[0], 0, 0));

	for (size_t n = 1; n < parts.size ();) {
	    const Component& c = parts[n];
	    const auto spot = freeSpot (occupancy, c.mask);

	    if (!spot) {
		if (c.mask.width + occupancy.width > c.mask.height + occupancy.height) {
		    grow (sheet, occupancy, c.mask.height, 0);
		} else {
		    grow (sheet, occupancy, 0, c.mask.width);
		}

		grown = true;

		continue;
	    }

	    stamp (sheet, occupancy, c, spot->first, spot->second);
	    records.push_back (recordOf (c, spot->first, spot->second));

	    if (grown) {
		grown = false;

		if (!reserved) {
		    const auto cut = SheetDetail::cutVisible (sheet);

		    if (cut.image.width <= 0 || cut.image.height <= 0) {
			return false;
		    }

		    sheet = padImage (cut.image, border, border, border, border);

		    const auto halo = SheetDetail::halo (sheet, border, false);

		    occupancy = Gray (sheet.width, sheet.height);
		    occupancy.at = halo;

		    const int dx = border - cut.x, dy = border - cut.y;

		    for (auto& r : records) {
			r.destination.x += dx;
			r.destination.y += dy;

			if (r.pivot) {
			    (*r.pivot)[0] = static_cast<float> (dx) + (*r.pivot)[0];
			    (*r.pivot)[1] = static_cast<float> (dy) + (*r.pivot)[1];
			}

			if (r.anchor) {
			    (*r.anchor)[2] = static_cast<float> (dx) + (*r.anchor)[2];
			    (*r.anchor)[3] = static_cast<float> (dy) + (*r.anchor)[3];
			}
		    }
		}
	    }

	    n++;
	}

	return true;
    }

    bool packLocked (
	const std::vector<Component>& parts, const LockedSheet& locked, TextureImage& sheet,
	std::vector<Record>& records, std::string* error
    ) {
	if (locked.width <= 0 || locked.height <= 0) {
	    return fail (error, "Invalid locked character sheet dimensions.");
	}

	std::map<std::string, const SheetPlacement*> known;

	for (const auto& p : locked.placements) {
	    if (p.id.empty () || known.count (p.id) != 0 || p.source.width <= 0 || p.source.height <= 0
		|| p.destination.width != p.source.width || p.destination.height != p.source.height) {
		return fail (error, "Invalid locked character sheet placement metadata.");
	    }

	    known[p.id] = &p;
	}

	int64_t width = locked.width, height = locked.height;
	std::vector<std::pair<const Component*, std::pair<int, int>>> spots;
	std::vector<const Component*> loose;

	for (const auto& c : parts) {
	    const auto found = known.find (c.id);

	    if (found == known.end ()) {
		loose.push_back (&c);

		continue;
	    }

	    const SheetPlacement& p = *found->second;
	    const int64_t x = static_cast<int64_t> (p.destination.x) + c.source.x - p.source.x;
	    const int64_t y = static_cast<int64_t> (p.destination.y) + c.source.y - p.source.y;

	    if (x + c.visible.x < 0 || y + c.visible.y < 0) {
		return fail (error, "The locked character sheet cannot grow left or upward.");
	    }

	    const int64_t right = x + c.visible.x + c.visible.width, bottom = y + c.visible.y + c.visible.height;

	    if (x < INT_MIN || y < INT_MIN || x > INT_MAX - c.mask.width || y > INT_MAX - c.mask.height
		|| right > INT_MAX || bottom > INT_MAX) {
		return fail (error, "The locked character sheet exceeds the supported image size.");
	    }

	    spots.push_back ({ &c, { static_cast<int> (x), static_cast<int> (y) } });
	    width = std::max (width, right);
	    height = std::max (height, bottom);
	}

	const int64_t columnHeight = height;
	int64_t x = width, y = 0, columnWidth = 0;

	for (const Component* c : loose) {
	    if (y > 0 && y + c->mask.height > columnHeight) {
		x += columnWidth;
		y = 0;
		columnWidth = 0;
	    }

	    const int64_t right = x + c->visible.x + c->visible.width, bottom = y + c->visible.y + c->visible.height;

	    if (x > INT_MAX - c->mask.width || y > INT_MAX - c->mask.height || right > INT_MAX || bottom > INT_MAX) {
		return fail (error, "The locked character sheet exceeds the supported image size.");
	    }

	    spots.push_back ({ c, { static_cast<int> (x), static_cast<int> (y) } });
	    width = std::max (width, right);
	    height = std::max (height, bottom);
	    y += c->mask.height;
	    columnWidth = std::max<int64_t> (columnWidth, c->mask.width);
	}

	sheet = TextureImage { static_cast<int> (width), static_cast<int> (height), {} };
	sheet.rgba.assign (static_cast<size_t> (width) * static_cast<size_t> (height) * 4, 0);

	for (const auto& [c, at] : spots) {
	    const int x0 = std::max (at.first, 0), y0 = std::max (at.second, 0);
	    const int x1 = std::min (at.first + c->mask.width, sheet.width);
	    const int y1 = std::min (at.second + c->mask.height, sheet.height);

	    if (x1 <= x0 || y1 <= y0) {
		return fail (error, "A locked character sheet component is outside the sheet bounds.");
	    }

	    for (int sy = y0; sy < y1; sy++) {
		for (int sx = x0; sx < x1; sx++) {
		    const int cx = sx - at.first, cy = sy - at.second;

		    if (c->alpha (cx, cy) != 0) {
			std::copy_n (
			    c->colour.rgba.begin () + (static_cast<size_t> (cy) * c->colour.width + cx) * 4, 4,
			    sheet.rgba.begin () + (static_cast<size_t> (sy) * sheet.width + sx) * 4
			);
		    }
		}
	    }

	    records.push_back (recordOf (*c, at.first, at.second));
	}

	return true;
    }
}

int sheetBorder (const std::vector<TextureImage>& pictures) {
    unsigned widest = 0;

    for (const auto& picture : pictures) {
	widest
	    = std::max (widest, (static_cast<unsigned> (picture.width) + static_cast<unsigned> (picture.height)) >> 1);
    }

    const int border = static_cast<int> (static_cast<float> (widest) * 0.0625F);

    return border >= 100 ? 100 : (border < 16 ? 16 : border);
}

void bleedTransparent (TextureImage& image) {
    const int width = image.width, height = image.height;
    Plane<uint8_t> colours (width, height, 3);
    Gray alpha (width, height);

    for (int y = 0; y < height; y++) {
	const uint8_t* line = &image.rgba[static_cast<size_t> (height - 1 - y) * width * 4];

	for (int x = 0; x < width; x++) {
	    for (int c = 0; c < 3; c++) {
		colours (x, y, c) = line[x * 4 + c];
	    }

	    alpha (x, y) = line[x * 4 + 3];
	}
    }

    constexpr int Small = 64;
    const Gray smallAlpha = resizeLinear (alpha, Small, Small);
    Gray holes (Small, Small);

    for (size_t i = 0; i < holes.at.size (); i++) {
	holes.at[i] = smallAlpha.at[i] > 8 ? 0 : 255;
    }

    const Plane<uint8_t> filled
	= resizeLinear (inpaintTelea (resizeLinear (colours, Small, Small), holes, 8.0), width, height);

    for (int y = 0; y < height; y++) {
	uint8_t* line = &image.rgba[static_cast<size_t> (height - 1 - y) * width * 4];

	for (int x = 0; x < width; x++) {
	    if (line[x * 4 + 3] > 1) {
		continue;
	    }

	    for (int c = 0; c < 3; c++) {
		line[x * 4 + c] = filled (x, y, c);
	    }
	}
    }
}

namespace SheetDetail {
    Cut cutVisible (const TextureImage& image) {
	int left = image.width, top = image.height, right = 0, bottom = 0;

	for (int y = 0; y < image.height; y++) {
	    for (int x = 0; x < image.width; x++) {
		if (image.rgba[(static_cast<size_t> (y) * image.width + x) * 4 + 3] != 0) {
		    left = std::min (left, x);
		    top = std::min (top, y);
		    right = std::max (right, x);
		    bottom = std::max (bottom, y);
		}
	    }
	}

	const int width = right - left, height = bottom - top;

	if (width < 0 || height < 0) {
	    return { image, 0, 0 };
	}

	Cut cut { TextureImage { width, height, {} }, left, top };

	cut.image.rgba.resize (static_cast<size_t> (width) * height * 4);

	for (int y = 0; y < height; y++) {
	    std::copy_n (
		image.rgba.begin () + ((static_cast<size_t> (y) + top) * image.width + left) * 4,
		static_cast<size_t> (width) * 4, cut.image.rgba.begin () + static_cast<size_t> (y) * width * 4
	    );
	}

	return cut;
    }

    // cv::fillPoly (lineType 0, shift 0) of the convex hull of the non-zero pixels, as the original runs it
    void fillHull (Gray& mask) {
	std::vector<Point> points;

	for (int y = 0; y < mask.height; y++) {
	    int first = -1, last = -1;

	    for (int x = 0; x < mask.width; x++) {
		if (mask (x, y) != 0) {
		    first = first < 0 ? x : first;
		    last = x;
		}
	    }

	    if (first >= 0) {
		points.push_back ({ first, y });
		points.push_back ({ last, y });
	    }
	}

	const auto hull = hullOf (std::move (points));

	if (hull.size () > 2) {
	    fillPoly (mask, hull);
	}
    }

    std::vector<uint8_t> halo (const TextureImage& padded, int border, bool hull) {
	const int cols = padded.width, rows = padded.height;
	Gray mask (cols, rows);

	for (size_t i = 0; i < mask.at.size (); i++) {
	    mask.at[i] = padded.rgba[i * 4 + 3] > 1 ? 255 : 0;
	}

	if (hull) {
	    fillHull (mask);
	}

	if ((cols <= 512 && (rows <= 512 || cols < 16)) || rows < 16) {
	    return dilate (mask, ellipse (border)).at;
	}

	const Gray coarse = dilate (resizeLinear (mask, cols / 16, rows / 16), ellipse (border / 16));
	const Gray back = resizeLinear (coarse, cols, rows);

	for (size_t i = 0; i < mask.at.size (); i++) {
	    mask.at[i] = static_cast<uint8_t> (std::min (255, mask.at[i] + back.at[i]));
	}

	return mask.at;
    }
}

std::optional<CharacterSheet>
packSheet (std::vector<SheetSource> sources, std::string* error, const LockedSheet* locked) {
    std::vector<TextureImage> pictures;

    for (const auto& source : sources) {
	if (source.image.width > 0 && source.image.height > 0) {
	    pictures.push_back (source.image);
	}
    }

    if (sources.empty ()) {
	fail (error, "No character sheet components were provided.");

	return std::nullopt;
    }

    const int border = sheetBorder (pictures);
    std::vector<Component> parts;
    bool reserved = false;

    for (size_t n = 0; n < sources.size (); n++) {
	SheetSource& source = sources[n];

	if (source.image.width <= 0 || source.image.height <= 0
	    || source.image.rgba.size () != static_cast<size_t> (source.image.width) * source.image.height * 4) {
	    fail (error, "Failed loading a character sheet component.");

	    return std::nullopt;
	}

	const int fullWidth = source.image.width, fullHeight = source.image.height;

	bleedTransparent (source.image);

	auto cut = SheetDetail::cutVisible (source.image);

	if (cut.image.width <= 0 || cut.image.height <= 0) {
	    fail (error, "A character sheet component does not contain any visible pixels.");

	    return std::nullopt;
	}

	Component c;

	c.index = n;
	c.id = source.id;
	c.colour = padImage (cut.image, border, border, border, border);
	c.alpha = alphaOf (c.colour);
	c.mask = Gray (c.colour.width, c.colour.height);
	c.mask.at = SheetDetail::halo (c.colour, border, true);

	int cutX = cut.x, cutY = cut.y;
	std::optional<SheetRect> reservedPart;

	if (source.reservation.width > 0 && source.reservation.height > 0) {
	    const int64_t left = static_cast<int64_t> (cut.x) + source.offsetX - border;
	    const int64_t top = static_cast<int64_t> (cut.y) + source.offsetY - border;
	    const int64_t reservedLeft = static_cast<int64_t> (source.reservation.x) - border;
	    const int64_t reservedTop = static_cast<int64_t> (source.reservation.y) - border;
	    const int64_t x0 = std::min (left, reservedLeft), y0 = std::min (top, reservedTop);
	    const int64_t x1 = std::max (reservedLeft + 2 * border + source.reservation.width, left + c.colour.width);
	    const int64_t y1 = std::max (reservedTop + 2 * border + source.reservation.height, top + c.colour.height);

	    if (x1 - x0 > 0x8000 || y1 - y0 > 0x8000 || (x1 - x0) * (y1 - y0) > 0x4000000) {
		fail (error, "The appearance reservation exceeds the supported character sheet size.");

		return std::nullopt;
	    }

	    const int padTop = static_cast<int> (top - y0), padLeft = static_cast<int> (left - x0);
	    const int padBottom = static_cast<int> (y1 - top - c.colour.height);
	    const int padRight = static_cast<int> (x1 - left - c.colour.width);

	    c.colour = padImage (c.colour, padTop, padBottom, padLeft, padRight);
	    c.alpha = padConstant (c.alpha, padTop, padBottom, padLeft, padRight, 0);
	    c.mask = Gray (c.colour.width, c.colour.height, 1, 255);
	    cutX -= padLeft;
	    cutY -= padTop;
	    reserved = true;
	    reservedPart = SheetRect { static_cast<int> (source.reservation.x - x0),
				       static_cast<int> (source.reservation.y - y0), source.reservation.width,
				       source.reservation.height };
	}

	const Rect seen = bounds (c.alpha);

	if (seen.width <= 0 || seen.height <= 0) {
	    fail (error, "A character sheet component does not contain any visible pixels.");

	    return std::nullopt;
	}

	c.visible = { seen.x, seen.y, seen.width, seen.height };

	if (reservedPart) {
	    const int x0 = std::min (c.visible.x, reservedPart->x), y0 = std::min (c.visible.y, reservedPart->y);
	    const int x1 = std::max (c.visible.x + c.visible.width, reservedPart->x + reservedPart->width);
	    const int y1 = std::max (c.visible.y + c.visible.height, reservedPart->y + reservedPart->height);

	    c.visible = { x0, y0, x1 - x0, y1 - y0 };
	}

	const int64_t sourceX = static_cast<int64_t> (cutX) + source.offsetX - border;
	const int64_t sourceY = static_cast<int64_t> (cutY) + source.offsetY - border;

	if (sourceX < INT_MIN || sourceY < INT_MIN || sourceX > INT_MAX - c.colour.width
	    || sourceY > INT_MAX - c.colour.height) {
	    fail (error, "A character sheet component exceeds the supported source coordinates.");

	    return std::nullopt;
	}

	c.source = { static_cast<int> (sourceX), static_cast<int> (sourceY), c.colour.width, c.colour.height };

	if (source.anchor) {
	    if (const auto pixel = anchorPixel (c.alpha, c.visible)) {
		const auto [x, y] = *pixel;

		c.anchor = std::array<float, 4> {
		    (static_cast<float> (cutX + x - border) + 0.5F) / static_cast<float> (fullWidth),
		    (static_cast<float> (cutY + y - border) + 0.5F) / static_cast<float> (fullHeight),
		    static_cast<float> (x) + 0.5F,
		    static_cast<float> (y) + 0.5F,
		};
	    }
	}

	if (source.pivot) {
	    c.pivot = std::array<float, 2> {
		static_cast<float> (fullWidth) * (*source.pivot)[0] - static_cast<float> (cutX)
		    + static_cast<float> (border),
		static_cast<float> (fullHeight) * (*source.pivot)[1] - static_cast<float> (cutY)
		    + static_cast<float> (border),
	    };
	}

	parts.push_back (std::move (c));
    }

    TextureImage sheet;
    std::vector<Record> records;

    if (locked != nullptr) {
	if (!packLocked (parts, *locked, sheet, records, error)) {
	    return std::nullopt;
	}
    } else if (!packFree (parts, border, reserved, sheet, records)) {
	fail (error, "Failed to pack texture sheet.");

	return std::nullopt;
    }

    CharacterSheet made;

    made.border = border;

    for (const auto& r : records) {
	const int x0 = std::max (r.destination.x, 0), y0 = std::max (r.destination.y, 0);
	const int width = std::min (r.destination.x + r.destination.width, sheet.width) - x0;
	const int height = std::min (r.destination.y + r.destination.height, sheet.height) - y0;

	if (width <= 0 || height <= 0) {
	    fail (error, "A character sheet component is outside the final sheet bounds.");

	    return std::nullopt;
	}

	SheetPlacement p;

	p.id = r.id;
	p.source = { r.source.x + x0 - r.destination.x, r.source.y + y0 - r.destination.y, width, height };
	p.destination = { x0, y0, width, height };

	if (r.pivot) {
	    p.pivot = std::array<float, 2> { (*r.pivot)[0] / static_cast<float> (sheet.width),
					     (*r.pivot)[1] / static_cast<float> (sheet.height) };
	}

	if (r.anchor) {
	    p.anchor = std::array<float, 4> { (*r.anchor)[0], (*r.anchor)[1],
					      (*r.anchor)[2] / static_cast<float> (sheet.width),
					      (*r.anchor)[3] / static_cast<float> (sheet.height) };
	}

	made.placements.push_back (std::move (p));
    }

    made.image = std::move (sheet);

    return made;
}
}
