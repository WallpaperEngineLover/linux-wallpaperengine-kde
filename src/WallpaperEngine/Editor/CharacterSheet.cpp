#include "CharacterSheet.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace WallpaperEngine::Editor {
namespace {
    using IntPoint = std::pair<int, int>;

    std::vector<IntPoint> rowExtremes (const std::vector<uint8_t>& mask, int width, int height) {
	std::vector<IntPoint> points;

	for (int y = 0; y < height; y++) {
	    int first = -1;
	    int last = -1;

	    for (int x = 0; x < width; x++) {
		if (mask[static_cast<size_t> (y) * width + x] != 0) {
		    first = first < 0 ? x : first;
		    last = x;
		}
	    }

	    if (first >= 0) {
		points.emplace_back (first, y);

		if (last != first) {
		    points.emplace_back (last, y);
		}
	    }
	}

	return points;
    }

    long long crossOf (const IntPoint& o, const IntPoint& a, const IntPoint& b) {
	return static_cast<long long> (a.first - o.first) * (b.second - o.second)
	    - static_cast<long long> (a.second - o.second) * (b.first - o.first);
    }

    std::vector<IntPoint> monotoneChain (const std::vector<IntPoint>& points) {
	std::vector<IntPoint> hull (points.size () * 2);
	size_t count = 0;

	for (const auto& point : points) {
	    while (count >= 2 && crossOf (hull[count - 2], hull[count - 1], point) <= 0) {
		count--;
	    }

	    hull[count++] = point;
	}

	for (size_t i = points.size () - 1, lowerSize = count + 1; i > 0; i--) {
	    while (count >= lowerSize && crossOf (hull[count - 2], hull[count - 1], points[i - 1]) <= 0) {
		count--;
	    }

	    hull[count++] = points[i - 1];
	}

	hull.resize (count - 1);

	return hull;
    }

    void fillRow (std::vector<uint8_t>& mask, const std::vector<IntPoint>& hull, int width, int y) {
	double low = std::numeric_limits<double>::max ();
	double high = std::numeric_limits<double>::lowest ();

	for (size_t i = 0; i < hull.size (); i++) {
	    const auto& a = hull[i];
	    const auto& b = hull[(i + 1) % hull.size ()];

	    if (!((a.second <= y && b.second >= y) || (b.second <= y && a.second >= y))) {
		continue;
	    }

	    if (a.second == b.second) {
		low = std::min<double> (low, std::min (a.first, b.first));
		high = std::max<double> (high, std::max (a.first, b.first));
	    } else {
		const double x
		    = a.first + static_cast<double> (b.first - a.first) * (y - a.second) / (b.second - a.second);

		low = std::min (low, x);
		high = std::max (high, x);
	    }
	}

	if (low > high) {
	    return;
	}

	for (int x = std::max (0, static_cast<int> (std::ceil (low - 1e-9)));
	     x <= std::min (width - 1, static_cast<int> (std::floor (high + 1e-9))); x++) {
	    mask[static_cast<size_t> (y) * width + x] = 255;
	}
    }

    // the silhouette's convex hull filled into the mask (Andrew's monotone chain over the pixel centres)
    void fillHull (std::vector<uint8_t>& mask, int width, int height) {
	auto points = rowExtremes (mask, width, height);

	if (points.size () < 3) {
	    return;
	}

	std::sort (points.begin (), points.end ());

	const auto hull = monotoneChain (points);

	for (int y = 0; y < height; y++) {
	    fillRow (mask, hull, width, y);
	}
    }

    // OpenCV's getStructuringElement (MORPH_ELLIPSE) of a square size: the horizontal run of every kernel row, as
    // offsets
    // from the anchor (the middle cell)
    std::vector<std::pair<int, std::pair<int, int>>> ellipseRuns (int size) {
	std::vector<std::pair<int, std::pair<int, int>>> runs;
	const int r = size / 2;
	const int c = r;
	const double inverse = r != 0 ? 1.0 / (static_cast<double> (r) * r) : 0.0;

	for (int i = 0; i < size; i++) {
	    const int dy = i - r;

	    if (std::abs (dy) > r) {
		continue;
	    }

	    const int dx
		= static_cast<int> (std::lrint (c * std::sqrt (static_cast<double> (r * r - dy * dy) * inverse)));
	    const int first = std::max (c - dx, 0);
	    const int last = std::min (c + dx + 1, size);

	    runs.push_back ({ dy, { first - c, last - 1 - c } });
	}

	return runs;
    }

    std::vector<uint8_t> dilateEllipse (const std::vector<uint8_t>& mask, int width, int height, int size) {
	std::vector<uint8_t> out (mask.size (), 0);
	std::vector<int> prefix (static_cast<size_t> (width) + 1);
	const auto runs = ellipseRuns (size);

	for (int from = 0; from < height; from++) {
	    prefix[0] = 0;

	    for (int x = 0; x < width; x++) {
		prefix[static_cast<size_t> (x) + 1]
		    = prefix[static_cast<size_t> (x)] + (mask[static_cast<size_t> (from) * width + x] != 0 ? 1 : 0);
	    }

	    for (const auto& [dy, run] : runs) {
		const int y = from - dy;

		if (y < 0 || y >= height) {
		    continue;
		}

		for (int x = 0; x < width; x++) {
		    const int low = std::clamp (x + run.first, 0, width);
		    const int high = std::clamp (x + run.second + 1, 0, width);

		    if (high > low && prefix[static_cast<size_t> (high)] - prefix[static_cast<size_t> (low)] > 0) {
			out[static_cast<size_t> (y) * width + x] = 255;
		    }
		}
	    }
	}

	return out;
    }

    // OpenCV's linear resize taps of one axis: for every destination index the first source index, and whether the
    // second one (the next) counts (its weight survives the 11 bit fixed point rounding)
    struct Tap {
	int first = 0;
	bool second = false;
	bool firstCounts = true;
    };

    std::vector<Tap> linearTaps (int from, int to) {
	std::vector<Tap> taps (static_cast<size_t> (to));
	const double scale = static_cast<double> (from) / to;

	for (int i = 0; i < to; i++) {
	    double position = (i + 0.5) * scale - 0.5;
	    int base = static_cast<int> (std::floor (position));
	    double weight = position - base;

	    if (base < 0) {
		base = 0;
		weight = 0.0;
	    } else if (base >= from - 1) {
		base = from - 1;
		weight = 0.0;
	    }

	    taps[static_cast<size_t> (i)]
		= { base, weight * 255.0 >= 0.5 && base + 1 < from, (1.0 - weight) * 255.0 >= 0.5 };
	}

	return taps;
    }

    // a binary mask through cv::resize (INTER_LINEAR): a destination pixel is set when one of the pixels it blends is
    std::vector<uint8_t>
    resizeBinary (const std::vector<uint8_t>& mask, int width, int height, int toWidth, int toHeight) {
	const auto columns = linearTaps (width, toWidth);
	const auto rows = linearTaps (height, toHeight);
	std::vector<uint8_t> out (static_cast<size_t> (toWidth) * toHeight, 0);

	for (int y = 0; y < toHeight; y++) {
	    const Tap& row = rows[static_cast<size_t> (y)];

	    for (int x = 0; x < toWidth; x++) {
		const Tap& column = columns[static_cast<size_t> (x)];
		bool set = false;

		for (int dy = 0; dy < 2 && !set; dy++) {
		    if ((dy == 0 && !row.firstCounts) || (dy == 1 && !row.second)) {
			continue;
		    }

		    for (int dx = 0; dx < 2; dx++) {
			if ((dx == 0 && !column.firstCounts) || (dx == 1 && !column.second)) {
			    continue;
			}

			// a blend of the two rows has weight in both only when both counted
			if (mask[(static_cast<size_t> (row.first) + dy) * width + column.first + dx] != 0) {
			    set = true;

			    break;
			}
		    }
		}

		out[static_cast<size_t> (y) * toWidth + x] = set ? 255 : 0;
	    }
	}

	return out;
    }

    bool occupied (const std::vector<uint8_t>& grid, int width, int x, int y) {
	return grid[static_cast<size_t> (y) * width + x] != 0;
    }

    void grow (CharacterSheet& sheet, std::vector<uint8_t>& occupancy, int addWidth, int addHeight) {
	TextureImage& image = sheet.image;
	const int width = image.width + addWidth;
	const int height = image.height + addHeight;
	std::vector<uint8_t> colour (static_cast<size_t> (width) * height * 4, 0);
	std::vector<uint8_t> grid (static_cast<size_t> (width) * height, 0);

	for (int y = 0; y < image.height; y++) {
	    std::copy_n (
		image.rgba.begin () + static_cast<size_t> (y) * image.width * 4, static_cast<size_t> (image.width) * 4,
		colour.begin () + static_cast<size_t> (y) * width * 4
	    );
	    std::copy_n (
		occupancy.begin () + static_cast<size_t> (y) * image.width, image.width,
		grid.begin () + static_cast<size_t> (y) * width
	    );
	}

	image.width = width;
	image.height = height;
	image.rgba = std::move (colour);
	occupancy = std::move (grid);
    }

    struct Spot {
	int x;
	int y;
    };

    std::vector<size_t> largestFirst (const std::vector<PaddedLimb>& limbs) {
	std::vector<size_t> order (limbs.size ());

	std::iota (order.begin (), order.end (), size_t { 0 });
	std::stable_sort (order.begin (), order.end (), [&limbs] (size_t a, size_t b) {
	    return static_cast<long long> (limbs[a].colour.width) * limbs[a].colour.height
		> static_cast<long long> (limbs[b].colour.width) * limbs[b].colour.height;
	});

	return order;
    }

    std::optional<Spot>
    firstHit (const PaddedLimb& limb, const std::vector<uint8_t>& occupancy, int sheetWidth, Spot at) {
	const int lw = limb.colour.width;
	const int lh = limb.colour.height;

	for (int dy = 0; dy < lh; dy++) {
	    for (int dx = 0; dx < lw; dx++) {
		if (limb.mask[static_cast<size_t> (dy) * lw + dx] != 0
		    && occupied (occupancy, sheetWidth, at.x + dx, at.y + dy)) {
		    return Spot { dx, dy };
		}
	    }
	}

	return std::nullopt;
    }

    std::optional<Spot>
    findSpot (const PaddedLimb& limb, const CharacterSheet& sheet, const std::vector<uint8_t>& occupancy) {
	const int sw = sheet.image.width;
	const int sh = sheet.image.height;
	const int lw = limb.colour.width;
	const int lh = limb.colour.height;

	for (int x = 0; x < sw - lw; x++) {
	    int y = 0;

	    while (y < sh - lh) {
		const auto hit = firstHit (limb, occupancy, sw, { x, y });

		if (!hit) {
		    return Spot { x, y };
		}

		y++;

		while (y < sh - lh && occupied (occupancy, sw, x + hit->x, y + hit->y)) {
		    y++;
		}
	    }
	}

	return std::nullopt;
    }

    void stamp (const PaddedLimb& limb, CharacterSheet& sheet, std::vector<uint8_t>& occupancy, Spot at) {
	const int lw = limb.colour.width;
	const int lh = limb.colour.height;
	const int sw = sheet.image.width;

	for (int dy = 0; dy < lh; dy++) {
	    for (int dx = 0; dx < lw; dx++) {
		const size_t from = static_cast<size_t> (dy) * lw + dx;

		// cv::copyTo with the limb's mask: the halo's transparent pixels go over the sheet too
		if (limb.mask[from] != 0) {
		    const size_t to = (static_cast<size_t> (at.y) + dy) * sw + at.x + dx;

		    occupancy[to] = 255;
		    std::copy_n (limb.colour.rgba.begin () + from * 4, 4, sheet.image.rgba.begin () + to * 4);
		}
	    }
	}
    }

    void place (const PaddedLimb& limb, size_t index, CharacterSheet& sheet, std::vector<uint8_t>& occupancy) {
	const int lw = limb.colour.width;
	const int lh = limb.colour.height;

	for (;;) {
	    if (const auto spot = findSpot (limb, sheet, occupancy)) {
		stamp (limb, sheet, occupancy, *spot);
		sheet.placements.push_back ({ spot->x, spot->y, lw, lh, index });

		return;
	    }

	    if (lw + sheet.image.width > lh + sheet.image.height) {
		grow (sheet, occupancy, 0, lh);
	    } else {
		grow (sheet, occupancy, lw, 0);
	    }
	}
    }
}

int sheetBorder (const std::vector<TextureImage>& limbs) {
    int largest = 0;

    for (const auto& limb : limbs) {
	largest = std::max (largest, (limb.width + limb.height) >> 1);
    }

    return static_cast<int> (std::clamp (static_cast<int> (static_cast<float> (largest) * 0.125F), 30, 200));
}

PaddedLimb padLimb (const TextureImage& limb, int border, bool hull) {
    PaddedLimb out;
    const int width = limb.width + border * 2;
    const int height = limb.height + border * 2;

    out.colour = { width, height, std::vector<uint8_t> (static_cast<size_t> (width) * height * 4, 0) };

    std::vector<uint8_t> silhouette (static_cast<size_t> (width) * height, 0);

    for (int y = 0; y < limb.height; y++) {
	for (int x = 0; x < limb.width; x++) {
	    const size_t from = (static_cast<size_t> (y) * limb.width + x) * 4;
	    const size_t to = ((static_cast<size_t> (y) + border) * width + x + border);

	    std::copy_n (limb.rgba.begin () + from, 4, out.colour.rgba.begin () + to * 4);
	    // cv::threshold (alpha, 1, 255, BINARY)
	    silhouette[to] = limb.rgba[from + 3] > 1 ? 255 : 0;
	}
    }

    if (hull) {
	fillHull (silhouette, width, height);
    }

    // a coarse pass at a sixteenth of the size (dilated by border / 16 there, blown up again and added), then the
    // elliptical dilation of the border's size at full size
    if (std::min (width, height) >= 16) {
	const int coarseWidth = width / 16;
	const int coarseHeight = height / 16;

	if (coarseWidth > 0 && coarseHeight > 0) {
	    auto coarse = resizeBinary (silhouette, width, height, coarseWidth, coarseHeight);

	    coarse = dilateEllipse (coarse, coarseWidth, coarseHeight, std::max (1, border / 16));

	    const auto blown = resizeBinary (coarse, coarseWidth, coarseHeight, width, height);

	    for (size_t i = 0; i < silhouette.size (); i++) {
		if (blown[i] != 0) {
		    silhouette[i] = 255;
		}
	    }
	}
    }

    out.mask = dilateEllipse (silhouette, width, height, std::max (1, border));

    return out;
}

CharacterSheet packSheet (const std::vector<PaddedLimb>& limbs) {
    CharacterSheet sheet;

    if (limbs.empty ()) {
	return sheet;
    }

    const auto order = largestFirst (limbs);
    const PaddedLimb& first = limbs[order[0]];

    sheet.image = first.colour;
    sheet.placements.push_back ({ 0, 0, first.colour.width, first.colour.height, order[0] });

    std::vector<uint8_t> occupancy = first.mask;

    for (size_t n = 1; n < order.size (); n++) {
	place (limbs[order[n]], order[n], sheet, occupancy);
    }

    return sheet;
}

std::optional<CharacterSheet> makeCharacterSheet (const std::vector<TextureImage>& limbs) {
    if (limbs.empty ()) {
	return std::nullopt;
    }

    for (const auto& limb : limbs) {
	if (limb.width <= 0 || limb.height <= 0
	    || limb.rgba.size () != static_cast<size_t> (limb.width) * limb.height * 4) {
	    return std::nullopt;
	}
    }

    const int border = sheetBorder (limbs);
    std::vector<PaddedLimb> padded;

    padded.reserve (limbs.size ());
    for (const auto& limb : limbs) {
	padded.push_back (padLimb (limb, border));
    }

    return packSheet (padded);
}
}
