#include "GroundMesh.h"
#include "ImageOps.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdlib>
#include <map>
#include <numeric>
#include <set>
#include <unordered_map>
#include <unordered_set>

#include "AutoMesh.h"
#include "SweepTriangulation.h"

using namespace WallpaperEngine::Editor;
using namespace WallpaperEngine::Editor::GroundMesh;

using AutoMeshParts::Point;

namespace {
using Ring = std::vector<Point>;

struct Regions {
    Kind kind = Kind::Curtain;
    int width = 0, height = 0;
    std::vector<uint8_t> depth;
    std::vector<uint8_t> smooth;
    std::vector<int> labels;
    // the outer ring of every region, then its holes. The points are the corners of the pixels
    std::vector<std::vector<Ring>> outlines;

    [[nodiscard]] int nodeOf (const Point& p) const { return p.x + p.y * (width + 1); }

    // the depth of the region's pixels around a corner, -1 when there are none
    [[nodiscard]] int depthAt (int label, const Point& p) const {
	int sum = 0, count = 0;

	for (int y = std::max (p.y - 1, 0); y <= std::min (p.y, height - 1); y++) {
	    for (int x = std::max (p.x - 1, 0); x <= std::min (p.x, width - 1); x++) {
		if (labels[x + y * width] == label) {
		    sum += smooth[x + y * width];
		    count++;
		}
	    }
	}

	return count == 0 ? -1 : (sum + count / 2) / count;
    }
};

struct Plane {
    int width, height;
    std::vector<float> values;

    [[nodiscard]] float at (float x, float y) const {
	const float cx = std::min (std::max (x, 0.0f), static_cast<float> (width - 1));
	const float cy = std::min (std::max (y, 0.0f), static_cast<float> (height - 1));
	const int x0 = static_cast<int> (cx), y0 = static_cast<int> (cy);
	const int x1 = std::min (x0 + 1, width - 1), y1 = std::min (y0 + 1, height - 1);
	const float fx = cx - static_cast<float> (x0), fy = cy - static_cast<float> (y0);
	const float *upper = &values[static_cast<size_t> (y0) * width],
		    *lower = &values[static_cast<size_t> (y1) * width];
	const float top = (upper[x1] - upper[x0]) * fx + upper[x0];

	return ((lower[x1] - lower[x0]) * fx + lower[x0] - top) * fy + top;
    }
};

// cv::GaussianBlur of floats, border replicated. The sums are those of its AVX2 code: fused for whole blocks of
// columns, plain for the rest of a row
Plane blurred (const Plane& source, double sigma) {
    constexpr int block = 4;
    const int width = source.width, height = source.height, fused = width / block * block;
    const int size = static_cast<int> (std::lrint (sigma * 8 + 1)) | 1, half = size / 2;
    std::vector<double> weights (size);
    std::vector<float> kernel, rows (source.values.size ()), result (source.values.size ());
    const auto add = [fused] (int x, float value, float weight, float sum) {
	return x < fused ? std::fma (value, weight, sum) : value * weight + sum;
    };

    for (int i = 0; i < size; i++) {
	weights[i] = std::exp (-0.5 / (sigma * sigma) * (i - half) * (i - half));
    }

    const double total = std::accumulate (weights.begin (), weights.end (), 0.0);

    for (const double weight : weights) {
	kernel.push_back (static_cast<float> (weight / total));
    }

    for (int y = 0; y < height; y++) {
	const float* row = &source.values[static_cast<size_t> (y) * width];

	for (int x = 0; x < width; x++) {
	    float sum = row[std::max (x - half, 0)] * kernel[0];

	    for (int k = 1; k < size; k++) {
		sum = add (x, row[std::clamp (x - half + k, 0, width - 1)], kernel[k], sum);
	    }

	    rows[x + static_cast<size_t> (y) * width] = sum;
	}
    }

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    const auto at
		= [&] (int row) { return rows[x + static_cast<size_t> (std::clamp (row, 0, height - 1)) * width]; };
	    float sum = at (y) * kernel[half];

	    for (int k = 1; k <= half; k++) {
		sum = add (x, at (y + k) + at (y - k), kernel[half + k], sum);
	    }

	    result[x + static_cast<size_t> (y) * width] = sum;
	}
    }

    return { width, height, std::move (result) };
}

// cv::bilateralFilter of bytes: 5 pixels wide, colour 8, space 1.5, border reflected
std::vector<uint8_t> evened (const std::vector<uint8_t>& source, int width, int height) {
    constexpr int radius = 2;
    std::array<float, 256> colour {};
    std::vector<uint8_t> result (source.size ());

    for (int i = 0; i < 256; i++) {
	colour[i] = static_cast<float> (std::exp (i * i * (-0.5 / (8.0 * 8.0))));
    }

    std::array<std::array<float, 2 * radius + 1>, 2 * radius + 1> near {};

    for (int dy = -radius; dy <= radius; dy++) {
	for (int dx = -radius; dx <= radius; dx++) {
	    near[dy + radius][dx + radius] = static_cast<float> (std::exp ((dx * dx + dy * dy) * (-0.5 / (1.5 * 1.5))));
	}
    }

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    const int centre = source[x + y * width];
	    float sum = 0, weights = 0;

	    for (int dy = -radius; dy <= radius; dy++) {
		for (int dx = -radius; dx <= radius; dx++) {
		    if (dx * dx + dy * dy > radius * radius) {
			continue;
		    }

		    const int value
			= source[ImageOps::reflect101 (x + dx, width) + ImageOps::reflect101 (y + dy, height) * width];
		    const float weight = near[dy + radius][dx + radius] * colour[std::abs (value - centre)];

		    sum += static_cast<float> (value) * weight;
		    weights += weight;
		}
	    }

	    result[x + y * width] = static_cast<uint8_t> (std::lrint (sum / weights));
	}
    }

    return result;
}

void shrink (const TextureImage& picture, int longest, Regions& regions) {
    const auto width = static_cast<uint64_t> (picture.width), height = static_cast<uint64_t> (picture.height);
    const double factor = static_cast<double> (longest) / static_cast<double> (std::max (width, height));

    regions.width = std::max (static_cast<int> (std::lround (static_cast<double> (width) * factor)), 1);
    regions.height = std::max (static_cast<int> (std::lround (static_cast<double> (height) * factor)), 1);
    regions.depth.clear ();

    for (int y = 0; y < regions.height; y++) {
	const uint64_t row = height * (2 * y + 1) / (2 * regions.height);

	for (int x = 0; x < regions.width; x++) {
	    regions.depth.push_back (picture.rgba[(row * width + width * (2 * x + 1) / (2 * regions.width)) * 4]);
	}
    }
}

// how sure it is that the depth breaks between two neighbours, 0 - 2
struct Breaks {
    std::vector<std::array<uint8_t, 2>> values;

    Breaks (const Regions& regions, int threshold) :
	values (regions.depth.size ()), m_regions (regions), m_threshold (threshold),
	m_soft (blurred (
	    { regions.width, regions.height, std::vector<float> (regions.depth.begin (), regions.depth.end ()) }, 0.85
	)),
	m_band (blurred (m_soft, 1.8)) {
	for (size_t i = 0; i < m_soft.values.size (); i++) {
	    m_band.values[i] = m_soft.values[i] - m_band.values[i];
	}

	for (int y = 0; y < regions.height; y++) {
	    for (int x = 0; x < regions.width; x++) {
		auto& [right, down] = values[x + y * regions.width];

		right = x + 1 < regions.width ? between (x, y, 1, 0) : 0;
		down = y + 1 < regions.height ? between (x, y, 0, 1) : 0;
	    }
	}
    }

private:
    [[nodiscard]] bool covered (float x, float y) const {
	const int px = std::clamp (static_cast<int> (std::lround (x)), 0, m_regions.width - 1);
	const int py = std::clamp (static_cast<int> (std::lround (y)), 0, m_regions.height - 1);

	return m_regions.depth[px + py * m_regions.width] > m_threshold;
    }

    [[nodiscard]] uint8_t between (int px, int py, int right, int down) const {
	const int here = px + py * m_regions.width, there = here + right + down * m_regions.width;

	if (m_regions.depth[here] <= m_threshold || m_regions.depth[there] <= m_threshold) {
	    return 0;
	}

	const float a = m_band.values[here], b = m_band.values[there];

	if ((a > 0) == (b > 0)) {
	    return 0;
	}

	const float t = a / (a - b);
	const float x = static_cast<float> (right) * t + static_cast<float> (px);
	const float y = static_cast<float> (down) * t + static_cast<float> (py);
	const float gx = (m_soft.at (x + 1, y) - m_soft.at (x - 1, y)) * 0.5f;
	const float gy = (m_soft.at (x, y + 1) - m_soft.at (x, y - 1)) * 0.5f;
	const float slope = std::sqrt (gy * gy + gx * gx);

	if (slope < 2.5f) {
	    return 0;
	}

	const float dx = gx / slope, dy = gy / slope;

	if (m_band.at (x - dx, y - dy) >= m_band.at (x + dx, y + dy)) {
	    return 0;
	}

	if (!covered (dx * -2.5f + x, dy * -2.5f + y) || !covered (dx * 2.5f + x, dy * 2.5f + y)) {
	    return 0;
	}

	const float low = m_soft.at (x - dx * 2.5f, y - dy * 2.5f), high = m_soft.at (x + dx * 2.5f, y + dy * 2.5f);
	const float rise = high - low;
	const float beside = std::max (
	    { 0.0f, low - m_soft.at (x - dx * 4.5f, y - dy * 4.5f), m_soft.at (dx * 4.5f + x, dy * 4.5f + y) - high }
	);
	const float sure = std::min ({ slope / 2.5f, rise / 12.0f, (rise - beside * 2.5f) / 9.0f });

	return static_cast<uint8_t> (std::clamp (sure, 0.0f, 2.0f));
    }

    const Regions& m_regions;
    int m_threshold;
    Plane m_soft;
    Plane m_band;
};

// joins neighbours, the most alike first, but never two regions with a break between them
bool findRegions (
    Regions& regions, const std::vector<uint8_t>& even, const Breaks& breaks, int threshold, int limit, int most
) {
    const int width = regions.width, total = static_cast<int> (regions.depth.size ());
    std::vector<std::vector<std::pair<int, int>>> pairs (256);
    std::unordered_map<int, std::unordered_set<int>> apart;
    int separated = 0;

    for (int i = 0; i < total; i++) {
	if (regions.depth[i] <= threshold) {
	    continue;
	}

	for (int side = 0; side < 2; side++) {
	    const int other = side == 0 ? i + 1 : i + width;

	    if ((side == 0 ? i % width + 1 >= width : other >= total) || regions.depth[other] <= threshold) {
		continue;
	    }

	    if (breaks.values[i][side] < limit) {
		pairs[std::abs (even[i] - even[other])].emplace_back (i, other);
	    } else {
		apart[i].insert (other);
		apart[other].insert (i);
		separated++;
	    }
	}
    }

    if (separated > 12 * most) {
	return false;
    }

    // the parent of a pixel, or how many pixels its region has as a negative number
    std::vector<int> parents (total, -1);
    const auto rootOf = [&parents] (int i) {
	while (parents[i] >= 0) {
	    if (parents[parents[i]] >= 0) {
		parents[i] = parents[parents[i]];
	    }

	    i = parents[i];
	}

	return i;
    };

    for (const auto& bucket : pairs) {
	for (const auto& [first, second] : bucket) {
	    int a = rootOf (first), b = rootOf (second);

	    if (a == b) {
		continue;
	    }

	    if (parents[a] > parents[b]) {
		std::swap (a, b);
	    }

	    if (const auto found = apart.find (b); found != apart.end ()) {
		if (found->second.contains (a)) {
		    continue;
		}

		const std::unordered_set<int> moved = std::move (found->second);

		apart.erase (found);
		for (const int other : moved) {
		    apart[other].erase (b);
		    apart[other].insert (a);
		    apart[a].insert (other);
		}
	    }

	    parents[a] += parents[b];
	    parents[b] = a;
	}
    }

    const int smallest = regions.kind == Kind::Sheet ? (total + 999) / 1000 : 1;
    std::vector<int> numbers (total, -1);
    int count = 0;

    regions.labels.assign (total, -1);

    for (int i = 0; i < total; i++) {
	if (regions.depth[i] <= threshold) {
	    continue;
	}

	const int root = rootOf (i);

	if (-parents[root] < smallest) {
	    continue;
	}

	if (numbers[root] < 0) {
	    if (count >= most) {
		return false;
	    }

	    numbers[root] = count++;
	}

	regions.labels[i] = numbers[root];
    }

    regions.outlines.assign (count, {});

    return true;
}

// the corners of the pixels: the regions of the four pixels around each and which of the four sides are an outline
struct Corner {
    std::array<int, 4> around { -1, -1, -1, -1 };
    uint8_t sides = 0, used = 0;
    bool fixed = false;
};

struct Loop {
    int label;
    std::vector<int> path;
    std::vector<int> fixed;
};

bool traceLoops (const Regions& regions, int most, std::vector<Corner>& corners, std::vector<Loop>& loops) {
    const int width = regions.width, height = regions.height, across = width + 1;
    const std::array steps { 1, across, -1, -across };
    const auto labelAt = [&] (int x, int y) {
	return x < 0 || y < 0 || x >= width || y >= height ? -1 : regions.labels[x + y * width];
    };

    corners.assign (static_cast<size_t> (across) * (height + 1), {});

    for (int y = 0; y <= height; y++) {
	for (int x = 0; x <= width; x++) {
	    Corner& corner = corners[x + y * across];
	    int changes = 0;

	    corner.around = { labelAt (x, y), labelAt (x - 1, y), labelAt (x - 1, y - 1), labelAt (x, y - 1) };

	    for (int k = 0; k < 4; k++) {
		if (corner.around[k] != corner.around[(k + 3) % 4]) {
		    changes++;
		    corner.sides |= corner.around[k] >= 0 ? 1 << k : 0;
		}
	    }

	    corner.fixed = changes > 2 || ((x == 0 || x == width) && (y == 0 || y == height));
	}
    }

    for (int start = 0; start < static_cast<int> (corners.size ()); start++) {
	for (int k = 0; k < 4; k++) {
	    if ((corners[start].sides & ~corners[start].used & 1 << k) == 0) {
		continue;
	    }

	    if (static_cast<int> (loops.size ()) >= most) {
		return false;
	    }

	    Loop loop { corners[start].around[k], {}, {} };
	    int at = start, direction = k;

	    do {
		corners[at].used |= 1 << direction;

		if (corners[at].fixed) {
		    loop.fixed.push_back (static_cast<int> (loop.path.size ()));
		}

		loop.path.push_back (at);
		at += steps[direction];
		direction = (direction + 1) % 4;

		for (int turn = 0;
		     (corners[at].sides & 1 << direction) == 0 || corners[at].around[direction] != loop.label; turn++) {
		    if (turn == 4) {
			return false;
		    }

		    direction = (direction + 3) % 4;
		}
	    } while (at != start || direction != k);

	    const auto placeOf = [&] (int i) { return Point { loop.path[i] % across, loop.path[i] / across }; };
	    const int length = static_cast<int> (loop.path.size ());

	    if (loop.fixed.empty ()) {
		loop.fixed.push_back (static_cast<int> (std::ranges::min_element (loop.path) - loop.path.begin ()));
	    }

	    while (loop.fixed.size () < 3) {
		const Point a = placeOf (loop.fixed.front ()), b = placeOf (loop.fixed.back ());
		int64_t farthest = 0;
		int best = -1;

		for (int i = 0; i < length; i++) {
		    const Point p = placeOf (i);
		    const int64_t dx = p.x - a.x, dy = p.y - a.y;
		    const int64_t away
			= loop.fixed.size () == 1 ? dx * dx + dy * dy : std::abs ((b.x - a.x) * dy - (b.y - a.y) * dx);

		    if (away > farthest || (away > 0 && away == farthest && loop.path[i] < loop.path[best])) {
			farthest = away;
			best = i;
		    }
		}

		if (best < 0) {
		    return false;
		}

		loop.fixed.push_back (best);
	    }

	    for (const int i : loop.fixed) {
		corners[loop.path[i]].fixed = true;
	    }

	    loops.push_back (std::move (loop));
	}
    }

    for (Loop& loop : loops) {
	loop.fixed.clear ();

	for (size_t i = 0; i < loop.path.size (); i++) {
	    if (corners[loop.path[i]].fixed) {
		loop.fixed.push_back (static_cast<int> (i));
	    }
	}
    }

    return true;
}

// the pixels beside an outline carry some of the other side's depth: they go on as the region behind them does
void sharpenRims (Regions& regions) {
    const int width = regions.width, height = regions.height;
    const auto move = [&] (int at, int target, int step) {
	const int depth = regions.depth[at], change = target - depth;

	if (step * change > 0 && std::abs (change) > std::abs (depth - regions.smooth[at])) {
	    regions.smooth[at] = static_cast<uint8_t> (target);
	}
    };
    const auto sharpen = [&] (int at, int inwards, int room) {
	const int next = at + inwards, third = next + inwards, fourth = third + inwards;
	const auto& labels = regions.labels;

	if (room < 3 || labels[at] != labels[next] || labels[at] != labels[third] || labels[at] != labels[fourth]) {
	    return;
	}

	const int first = regions.depth[at], second = regions.depth[next], base = regions.depth[third];
	const int slope = regions.depth[fourth] - base, step = first - regions.depth[at - inwards];

	move (at, std::clamp (base - 2 * slope, std::min (first, base), std::max (first, base)), step);
	move (next, std::clamp (base - slope, std::min (second, base), std::max (second, base)), step);
    };

    regions.smooth = regions.depth;

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    const int at = x + y * width, label = regions.labels[at];

	    if (label < 0) {
		continue;
	    }

	    if (x + 1 < width && regions.labels[at + 1] >= 0 && regions.labels[at + 1] != label) {
		sharpen (at, -1, x);
		sharpen (at + 1, 1, width - x - 2);
	    }

	    if (y + 1 < height && regions.labels[at + width] >= 0 && regions.labels[at + width] != label) {
		sharpen (at, -width, y);
		sharpen (at + width, width, height - 2 - y);
	    }
	}
    }
}

// a piece of an outline between two fixed corners. The region on the other side gets the same points
void simplify (
    const Regions& regions, Ring piece, int neighbour, int label, double epsilon, std::unordered_map<int, Ring>& shared,
    Ring& outline
) {
    const bool closed = piece.front ().x == piece.back ().x && piece.front ().y == piece.back ().y;
    const bool backwards = closed ? regions.nodeOf (piece[1]) > regions.nodeOf (piece[piece.size () - 2])
				  : regions.nodeOf (piece.front ()) > regions.nodeOf (piece.back ());

    if (backwards) {
	std::ranges::reverse (piece);
    }

    const auto append = [&] (const Ring& points) {
	if (backwards) {
	    outline.insert (outline.end (), points.rbegin (), points.rend () - 1);
	} else {
	    outline.insert (outline.end (), points.begin (), points.end () - 1);
	}
    };
    const int dx = piece[1].x - piece[0].x, dy = piece[1].y - piece[0].y;
    const int key = (dx > 0 ? 0 : dy > 0 ? 1 : dx < 0 ? 2 : 3) + 4 * regions.nodeOf (piece[0]);

    if (const auto found = shared.find (key); found != shared.end ()) {
	append (found->second);
	shared.erase (found);
	return;
    }

    std::vector<bool> stays (piece.size ());
    size_t next = 0;

    for (const Point& kept : AutoMeshParts::approxPolyDP (piece, epsilon, false)) {
	const auto at = std::find_if (piece.begin () + static_cast<std::ptrdiff_t> (next), piece.end (), [&] (auto& p) {
	    return p.x == kept.x && p.y == kept.y;
	});

	if (at != piece.end ()) {
	    next = static_cast<size_t> (at - piece.begin ());
	    stays[next++] = true;
	} else {
	    next = piece.size ();
	}
    }

    for (const int side : { neighbour, label }) {
	if (side < 0) {
	    continue;
	}

	Ring profile;

	for (size_t i = 0; i < piece.size (); i++) {
	    profile.push_back ({ static_cast<int> (4 * i), regions.depthAt (side, piece[i]) });
	}

	for (const Point& kept : AutoMeshParts::approxPolyDP (profile, std::max (epsilon * 5.0, 4.0), false)) {
	    stays[kept.x / 4] = true;
	}
    }

    stays.front () = stays.back () = true;

    Ring kept;

    for (size_t i = 0; i < piece.size (); i++) {
	if (stays[i]) {
	    kept.push_back (piece[i]);
	}
    }

    append (kept);

    if (neighbour >= 0) {
	shared.emplace (key, std::move (kept));
    }
}

bool simplifyOutlines (
    Regions& regions, const std::vector<Corner>& corners, const std::vector<Loop>& loops, double epsilon, int most
) {
    const int across = regions.width + 1, count = static_cast<int> (regions.outlines.size ());
    std::unordered_map<int, Ring> shared;
    std::vector<bool> outer (count);
    int64_t total = -2LL * count;

    for (auto& rings : regions.outlines) {
	rings.clear ();
    }

    for (const Loop& loop : loops) {
	const int length = static_cast<int> (loop.path.size ());
	Ring outline;

	for (size_t f = 0; f < loop.fixed.size (); f++) {
	    const int from = loop.fixed[f], to = loop.fixed[(f + 1) % loop.fixed.size ()];
	    const int step = loop.path[(from + 1) % length] - loop.path[from];
	    const int direction = step == 1 ? 0 : step == across ? 1 : step == -1 ? 2 : 3;
	    const int neighbour = corners[loop.path[from]].around[(direction + 3) % 4];
	    Ring piece;

	    for (int i = from;; i = (i + 1) % length) {
		piece.push_back ({ loop.path[i] % across, loop.path[i] / across });

		if (i == to) {
		    break;
		}
	    }

	    const size_t before = outline.size ();

	    simplify (regions, std::move (piece), neighbour, loop.label, epsilon, shared, outline);

	    const auto added = static_cast<int64_t> (outline.size () - before);

	    total += added;

	    if (regions.kind == Kind::Curtain && neighbour >= 0 && neighbour < loop.label) {
		total += 2 * added;
	    }
	}

	int area = 0;

	for (size_t i = 0; i < outline.size (); i++) {
	    const Point &p = outline[i], &q = outline[(i + 1) % outline.size ()];

	    area += p.x * q.y - q.x * p.y;
	}

	auto& rings = regions.outlines[loop.label];

	if (area == 0 || (area > 0 && outer[loop.label])) {
	    return false;
	}

	if (area > 0) {
	    outer[loop.label] = true;
	    rings.insert (rings.begin (), std::move (outline));
	} else {
	    rings.push_back (std::move (outline));
	    total += 2;
	}

	if (total > most) {
	    return false;
	}
    }

    return shared.empty () && std::ranges::all_of (outer, [] (bool has) { return has; });
}

// the simplified outlines may meet in their points, but nowhere else
bool separate (const Regions& regions) {
    struct Side {
	Point from, to;

	auto operator<=> (const Side& other) const {
	    return std::tie (from.x, from.y, to.x, to.y)
		<=> std::tie (other.from.x, other.from.y, other.to.x, other.to.y);
	}
	bool operator== (const Side& other) const { return (*this <=> other) == 0; }
    };

    std::vector<Side> sides;

    for (const auto& rings : regions.outlines) {
	std::set<std::pair<int, int>> points;

	for (size_t r = 0; r < rings.size (); r++) {
	    const Ring& ring = rings[r];

	    if (r > 0) {
		std::vector<AutoMeshParts::PointF> outer;

		for (const Point& p : rings[0]) {
		    outer.push_back ({ static_cast<float> (p.x), static_cast<float> (p.y) });
		}

		if (AutoMeshParts::pointPolygonTest (
			outer, { static_cast<float> (ring[0].x), static_cast<float> (ring[0].y) }
		    )
		    < 0) {
		    return false;
		}
	    }

	    for (size_t i = 0; i < ring.size (); i++) {
		Point p = ring[i], q = ring[(i + 1) % ring.size ()];

		if (!points.emplace (p.x, p.y).second) {
		    return false;
		}

		if (std::tie (q.x, q.y) < std::tie (p.x, p.y)) {
		    std::swap (p, q);
		}

		sides.push_back ({ p, q });
	    }
	}
    }

    std::ranges::sort (sides);
    sides.erase (std::ranges::unique (sides).begin (), sides.end ());

    const auto cross = [] (const Point& a, const Point& b, const Point& p) {
	const int64_t value
	    = static_cast<int64_t> (b.x - a.x) * (p.y - a.y) - static_cast<int64_t> (b.y - a.y) * (p.x - a.x);

	return value > 0 ? 1 : value < 0 ? -1 : 0;
    };
    const auto same = [] (const Point& a, const Point& b) { return a.x == b.x && a.y == b.y; };

    for (size_t i = 0; i < sides.size (); i++) {
	const Side& a = sides[i];
	const auto [aLow, aHigh] = std::minmax (a.from.y, a.to.y);

	for (size_t j = i + 1; j < sides.size () && sides[j].from.x <= a.to.x; j++) {
	    const Side& b = sides[j];
	    const auto [bLow, bHigh] = std::minmax (b.from.y, b.to.y);

	    if (bLow > aHigh || aLow > bHigh) {
		continue;
	    }

	    const int first = cross (a.from, a.to, b.from), second = cross (a.from, a.to, b.to);
	    const int third = cross (b.from, b.to, a.from), fourth = cross (b.from, b.to, a.to);

	    if (first * second > 0 || third * fourth > 0) {
		continue;
	    }

	    const bool meet = same (a.from, b.from) || same (a.from, b.to) || same (a.to, b.from) || same (a.to, b.to);

	    if (!meet) {
		return false;
	    }

	    // two sides on one line that start or end together lie on each other
	    if (first == 0 && second == 0 && !same (a.to, b.from) && !same (b.to, a.from)) {
		return false;
	    }
	}
    }

    return true;
}

bool outline (Regions& regions, int most, double scale) {
    std::vector<Corner> corners;
    std::vector<Loop> loops;

    if (!traceLoops (regions, most, corners, loops)) {
	return false;
    }

    sharpenRims (regions);

    return std::ranges::any_of (std::array { 1.0, 1.5 * scale, 3.0 * scale, 0.4 }, [&] (double epsilon) {
	return simplifyOutlines (regions, corners, loops, epsilon, most) && separate (regions);
    });
}

void carryOver (const Regions& coarse, int threshold, Regions& fine) {
    const int width = fine.width, height = fine.height, total = width * height;
    std::vector<int> wanted (total, -1);

    fine.kind = coarse.kind;
    fine.labels.assign (total, 0);
    fine.outlines.assign (coarse.outlines.size (), {});

    for (int y = 0; y < height; y++) {
	const double fy = coarse.height * (y + 0.5) / height - 0.5;
	const int top = std::max (static_cast<int> (std::floor (fy)), 0);
	const int bottom = std::min (static_cast<int> (std::ceil (fy)), coarse.height - 1);

	for (int x = 0; x < width; x++) {
	    const int at = x + y * width;
	    const double fx = coarse.width * (x + 0.5) / width - 0.5;
	    const int label = coarse.labels[static_cast<int> (fx + 0.5) + coarse.width * static_cast<int> (fy + 0.5)];

	    fine.labels[at] = label;

	    if (fine.depth[at] <= threshold) {
		continue;
	    }

	    const int left = std::max (static_cast<int> (std::floor (fx)), 0);
	    const int right = std::min (static_cast<int> (std::ceil (fx)), coarse.width - 1);
	    const auto labelAt = [&] (int cx, int cy) { return coarse.labels[cx + cy * coarse.width]; };

	    if (labelAt (left, top) == label && labelAt (right, top) == label && labelAt (left, bottom) == label
		&& labelAt (right, bottom) == label) {
		wanted[at] = label;
		continue;
	    }

	    double nearest = 512.0;

	    for (int cy = top; cy <= bottom; cy++) {
		for (int cx = left; cx <= right; cx++) {
		    const int from = cx + cy * coarse.width;

		    if (coarse.labels[from] < 0 && (coarse.kind != Kind::Sheet || coarse.depth[from] <= threshold)) {
			continue;
		    }

		    const double away = std::abs (coarse.smooth[from] - fine.depth[at])
			+ ((fx - cx) * (fx - cx) + (fy - cy) * (fy - cy)) * 4.0;

		    if (nearest > away) {
			wanted[at] = coarse.labels[from];
			nearest = away;
		    }
		}
	    }
	}
    }

    // a pixel changes over as long as neither region falls apart
    const auto joins = [&] (int at) {
	static constexpr std::array<std::array<int, 2>, 8> ring {
	    { { -1, -1 }, { 0, -1 }, { 1, -1 }, { 1, 0 }, { 1, 1 }, { 0, 1 }, { -1, 1 }, { -1, 0 } }
	};
	const int x = at % width, y = at / width, from = fine.labels[at], to = wanted[at];
	std::array<int, 8> around {};
	bool besideFrom = false, besideTo = false;
	int changes = 0;

	for (size_t i = 0; i < ring.size (); i++) {
	    const int nx = x + ring[i][0], ny = y + ring[i][1];

	    around[i] = nx < 0 || ny < 0 || nx >= width || ny >= height ? -1 : fine.labels[nx + ny * width];

	    if (around[i] != from && around[i] != to) {
		return false;
	    }

	    if (i % 2 == 1) {
		besideFrom |= around[i] == from;
		besideTo |= around[i] == to;
	    }
	}

	for (size_t i = 0; i < ring.size (); i++) {
	    changes += around[i] != around[(i + 1) % ring.size ()];
	}

	return besideFrom && besideTo && changes == 2;
    };

    for (const bool forwards : { true, false }) {
	for (int i = 0; i < total; i++) {
	    const int at = forwards ? i : total - 1 - i;

	    if (fine.labels[at] != wanted[at] && joins (at)) {
		fine.labels[at] = wanted[at];
	    }
	}
    }

    for (int i = 0; i < total; i++) {
	if (fine.labels[i] >= 0 && fine.labels[i] != wanted[i]) {
	    const int x = static_cast<int> ((i % width + 0.5) * coarse.width / width);
	    const int y = static_cast<int> ((i / width + 0.5) * coarse.height / height);

	    fine.depth[i] = coarse.smooth[x + y * coarse.width];
	}
    }
}

struct Vertex {
    // twice the place in pixels
    int x, y, z;
};

int64_t crossOf (const Vertex& a, const Vertex& b, const Vertex& p) {
    return static_cast<int64_t> (b.x - a.x) * (p.y - a.y) - static_cast<int64_t> (p.x - a.x) * (b.y - a.y);
}

// below zero when p lies in the circle through a clockwise triangle
bool inCircle (const Vertex& a, const Vertex& b, const Vertex& c, const Vertex& p) {
    const int64_t ax = a.x - p.x, ay = a.y - p.y, bx = b.x - p.x, by = b.y - p.y, cx = c.x - p.x, cy = c.y - p.y;

    return (ax * ax + ay * ay) * (bx * cy - by * cx) + (bx * bx + by * by) * (cx * ay - cy * ax)
	+ (cx * cx + cy * cy) * (by * ax - bx * ay)
	< 0;
}

struct Face {
    std::array<int, 3> corners;
    int label;
    Vertex worst {};
    double error = 0;
};

class Triangulation {
public:
    Triangulation (const Regions& regions, int threshold, int most) :
	m_regions (regions), m_farthest (255.0 + (254 - threshold) * 0.5), m_most (most) { }

    bool build () {
	for (size_t label = 0; label < m_regions.outlines.size (); label++) {
	    if (!addRegion (static_cast<int> (label))) {
		return false;
	    }
	}

	if (m_regions.kind == Kind::Curtain && !closeGaps ()) {
	    return false;
	}

	flip ();
	refine ();

	return true;
    }

    void write (Mesh& mesh) const {
	const int width = 2 * m_regions.width, height = 2 * m_regions.height;

	mesh = {};

	for (const Vertex& v : m_vertices) {
	    mesh.samples.push_back ({ (0xFFFF * v.x + width / 2) / width, (0xFFFF * v.y + height / 2) / height, v.z });
	}

	for (const Face& face : m_faces) {
	    mesh.triangles.push_back (
		{ static_cast<uint16_t> (face.corners[0]), static_cast<uint16_t> (face.corners[1]),
		  static_cast<uint16_t> (face.corners[2]) }
	    );
	}

	for (const auto& wall : m_walls) {
	    auto& triangle = mesh.triangles.emplace_back ();

	    for (int i = 0; i < 3; i++) {
		triangle[i] = static_cast<uint16_t> (mesh.samples.size ());
		mesh.samples.push_back (std::array (mesh.samples[wall[i]]));
	    }
	}
    }

private:
    static uint32_t keyOf (int from, int to) { return static_cast<uint32_t> (from) << 16 | static_cast<uint32_t> (to); }

    [[nodiscard]] int faceAt (int from, int to) const {
	const auto found = m_sides.find (keyOf (from, to));

	return found == m_sides.end () ? -1 : found->second;
    }

    void put (int index, int label, int a, int b, int c) {
	const Face face { { a, b, c }, label };

	if (index == static_cast<int> (m_faces.size ())) {
	    m_faces.push_back (face);
	} else {
	    m_faces[index] = face;
	}

	m_sides[keyOf (a, b)] = index;
	m_sides[keyOf (b, c)] = index;
	m_sides[keyOf (c, a)] = index;
    }

    void forget (int index) {
	const auto& corners = m_faces[index].corners;

	for (int i = 0; i < 3; i++) {
	    m_sides.erase (keyOf (corners[i], corners[(i + 1) % 3]));
	}
    }

    static int thirdOf (const Face& face, int a, int b) {
	for (const int corner : face.corners) {
	    if (corner != a && corner != b) {
		return corner;
	    }
	}

	return -1;
    }

    bool addRegion (int label) {
	const auto& rings = m_regions.outlines[label];
	const int firstVertex = static_cast<int> (m_vertices.size ()), firstFace = static_cast<int> (m_faces.size ());
	const size_t firstRim = m_rims.size ();
	std::vector<std::array<double, 2>> points;
	std::vector<int> ends;

	if (rings.empty ()) {
	    return false;
	}

	const int count = std::accumulate (rings.begin (), rings.end (), 0, [] (int sum, const Ring& ring) {
	    return sum + static_cast<int> (ring.size ());
	});
	const int needed = count + 2 * static_cast<int> (rings.size ()) - 4;

	if (needed <= 0 || firstFace + needed > m_most || firstVertex + count > 0xFFFF) {
	    return false;
	}

	for (const Ring& ring : rings) {
	    const int start = static_cast<int> (m_vertices.size ()), length = static_cast<int> (ring.size ());

	    for (const Point& p : ring) {
		const int depth = m_regions.depthAt (label, p);

		if (depth < 0) {
		    return false;
		}

		m_vertices.push_back ({ 2 * p.x, 2 * p.y, depth });
		points.push_back ({ static_cast<double> (p.x), static_cast<double> (p.y) });
	    }

	    ends.push_back (static_cast<int> (points.size ()));

	    for (int i = 0; i < length; i++) {
		m_rims.push_back ({ start + i, start + (i + 1) % length });
	    }
	}

	std::vector<std::array<int, 3>> triangles;

	if (!sweepTriangulation (points, ends, triangles)) {
	    return false;
	}

	for (auto [a, b, c] : triangles) {
	    a += firstVertex;
	    b += firstVertex;
	    c += firstVertex;

	    const int64_t turn = crossOf (m_vertices[a], m_vertices[b], m_vertices[c]);

	    if (turn != 0) {
		put (static_cast<int> (m_faces.size ()), label, a, turn > 0 ? c : b, turn > 0 ? b : c);
	    }
	}

	for (int i = 0; i < count && static_cast<int> (m_faces.size ()) < firstFace + needed; i++) {
	    takeIn (firstFace, firstVertex + i);
	}

	for (size_t i = firstRim; i < m_rims.size (); i++) {
	    auto& [from, to] = m_rims[i];

	    if (faceAt (from, to) < 0) {
		std::swap (from, to);
	    }

	    if (faceAt (from, to) < 0 || faceAt (to, from) >= 0) {
		return false;
	    }
	}

	return static_cast<int> (m_faces.size ()) == firstFace + needed;
    }

    void takeIn (int firstFace, int point) {
	const Vertex p = m_vertices[point];

	for (int f = firstFace; f < static_cast<int> (m_faces.size ()); f++) {
	    const Face face = m_faces[f];

	    for (int i = 0; i < 3; i++) {
		const int a = face.corners[i], b = face.corners[(i + 1) % 3], c = face.corners[(i + 2) % 3];
		const Vertex &from = m_vertices[a], &to = m_vertices[b];

		if (crossOf (from, to, p) != 0 || faceAt (b, a) >= 0
		    || static_cast<int64_t> (p.y - from.y) * (p.y - to.y)
			    + static_cast<int64_t> (p.x - from.x) * (p.x - to.x)
			>= 0) {
		    continue;
		}

		forget (f);
		put (f, face.label, a, point, c);
		put (static_cast<int> (m_faces.size ()), face.label, point, b, c);
		break;
	    }
	}
    }

    int splitSide (int from, int to, const Vertex& at) {
	const int index = faceAt (from, to), fresh = static_cast<int> (m_vertices.size ());
	const Face face = m_faces[index];
	const int third = thirdOf (face, from, to);

	m_vertices.push_back (at);
	forget (index);
	put (index, face.label, from, fresh, third);
	put (static_cast<int> (m_faces.size ()), face.label, fresh, to, third);

	return fresh;
    }

    // upright triangles where two regions lie at different depths
    bool closeGaps () {
	std::map<std::pair<int, int>, std::array<int, 2>> waiting;
	const auto nodeOf = [this] (int vertex) {
	    return m_vertices[vertex].x / 2 + (m_regions.width + 1) * (m_vertices[vertex].y / 2);
	};
	const auto size = [this] { return static_cast<int> (m_walls.size () + m_faces.size ()); };

	for (const auto& [a, b] : m_rims) {
	    const auto [found, first] = waiting.try_emplace (std::minmax (nodeOf (a), nodeOf (b)), std::array { a, b });

	    if (first) {
		continue;
	    }

	    auto& [c, d] = found->second;

	    if (c < 0 || nodeOf (a) != nodeOf (d) || nodeOf (b) != nodeOf (c)) {
		return false;
	    }

	    const Vertex start = m_vertices[c], end = m_vertices[d];
	    const int atStart = start.z - m_vertices[b].z, atEnd = end.z - m_vertices[a].z;

	    if (atStart * atEnd >= 0) {
		if (atStart != 0) {
		    m_walls.push_back ({ d, c, b });
		}

		if (atEnd != 0) {
		    m_walls.push_back ({ d, b, a });
		}
	    } else {
		if (size () + 4 > m_most) {
		    return false;
		}

		const int dx = end.x - start.x, dy = end.y - start.y, parts = std::gcd (dx, dy);
		const int crossing = static_cast<int> (
		    std::round (static_cast<double> (parts) * atStart / static_cast<double> (atStart - atEnd))
		);
		const int part = std::min (std::max (crossing, 1), parts - 1);
		const double depth = (end.z - start.z - (atEnd - atStart) * 0.5) * (static_cast<double> (part) / parts)
		    + (start.z - atStart * 0.5);
		const Vertex middle { start.x + part * (dx / parts), start.y + part * (dy / parts),
				      static_cast<int> (std::round (depth)) };
		const int fresh = splitSide (c, d, middle);

		splitSide (a, b, middle);
		m_walls.push_back ({ fresh, c, b });
		m_walls.push_back ({ d, fresh, a });
	    }

	    c = -1;
	}

	return size () <= m_most;
    }

    void flip () {
	for (int round = 0; round < 32; round++) {
	    bool changed = false;

	    for (int f = 0; f < static_cast<int> (m_faces.size ()); f++) {
		changed |= flipOne (f);
	    }

	    if (!changed) {
		return;
	    }
	}
    }

    bool flipOne (int f) {
	const Face face = m_faces[f];

	for (int i = 0; i < 3; i++) {
	    const int from = face.corners[i], to = face.corners[(i + 1) % 3], opposite = face.corners[(i + 2) % 3];
	    const int other = faceAt (to, from);

	    if (other <= f) {
		continue;
	    }

	    const int far = thirdOf (m_faces[other], to, from);
	    const Vertex &o = m_vertices[opposite], &d = m_vertices[far];

	    if (crossOf (o, m_vertices[from], d) >= 0 || crossOf (o, d, m_vertices[to]) >= 0
		|| !inCircle (
		    m_vertices[face.corners[0]], m_vertices[face.corners[1]], m_vertices[face.corners[2]], d
		)) {
		continue;
	    }

	    forget (f);
	    forget (other);
	    put (f, face.label, opposite, from, far);
	    put (other, face.label, opposite, far, to);

	    return true;
	}

	return false;
    }

    // how far the depth is from the triangle: straight for sheets, else as it looks in perspective
    void measure (Face& face) const {
	const auto& [ai, bi, ci] = face.corners;
	const Vertex &a = m_vertices[ai], &b = m_vertices[bi], &c = m_vertices[ci];
	const std::array sides { std::pair { &a, &b }, std::pair { &b, &c }, std::pair { &c, &a } };
	const auto area = static_cast<double> (crossOf (a, b, c));
	const bool perspective = m_regions.kind == Kind::Curtain;
	const auto weightOf = [&] (const Vertex& v) { return perspective ? 1.0 / (m_farthest - v.z) : v.z / area; };
	const double weightA = weightOf (a), weightB = weightOf (b), weightC = weightOf (c);
	const bool openAB = faceAt (bi, ai) < 0, openBC = faceAt (ci, bi) < 0, openCA = faceAt (ai, ci) < 0;
	const int lowest = std::max ({ a.y, b.y, c.y });

	face.error = 0;

	for (int row = std::min ({ a.y, b.y, c.y }) / 2; row < m_regions.height && 2 * row + 1 <= lowest; row++) {
	    const int y = 2 * row + 1;
	    double left = 2 * m_regions.width, right = 0;

	    for (const auto& [p, q] : sides) {
		if (y < std::min (p->y, q->y) || y > std::max (p->y, q->y)) {
		    continue;
		}

		if (p->y == q->y) {
		    left = std::min<double> (left, std::min (p->x, q->x));
		    right = std::max<double> (right, std::max (p->x, q->x));
		} else {
		    const double x = static_cast<double> (q->x - p->x) * (y - p->y) / (q->y - p->y) + p->x;

		    left = std::min (left, x);
		    right = std::max (right, x);
		}
	    }

	    const int last = std::min (static_cast<int> (std::floor ((right - 1) * 0.5)), m_regions.width - 1);

	    for (int column = std::max (static_cast<int> (std::ceil ((left - 1) * 0.5)), 0); column <= last; column++) {
		const int at = column + row * m_regions.width;

		if (m_regions.labels[at] != face.label) {
		    continue;
		}

		const Vertex pixel { 2 * column + 1, y, m_regions.smooth[at] };
		const int64_t bc = crossOf (b, c, pixel), ca = crossOf (c, a, pixel), ab = crossOf (a, b, pixel);

		if (bc > 0 || ca > 0 || ab > 0 || (bc == 0 && (openBC || ca == 0 || ab == 0))
		    || (ca == 0 && (openCA || ab == 0)) || (ab == 0 && openAB)) {
		    continue;
		}

		const double sum = static_cast<double> (ca) * weightB + static_cast<double> (bc) * weightA
		    + static_cast<double> (ab) * weightC;
		const double error = std::abs ((perspective ? m_farthest - area / sum : sum) - pixel.z);

		if (error > face.error) {
		    face.error = error;
		    face.worst = pixel;
		}
	    }
	}
    }

    void refine () {
	const double limit = m_regions.kind == Kind::Sheet ? 2.0 : 4.0;

	for (Face& face : m_faces) {
	    measure (face);
	}

	while (static_cast<int> (m_faces.size () + m_walls.size ()) + 2 <= m_most) {
	    const auto worst = std::ranges::max_element (m_faces, {}, &Face::error);

	    if (worst == m_faces.end () || worst->error <= limit) {
		return;
	    }

	    const int index = static_cast<int> (worst - m_faces.begin ());

	    if (!insert (index)) {
		m_faces[index].error = 0;
	    }
	}
    }

    // the worst pixel of a triangle becomes a point: the triangles whose circle it lies in are made anew around it
    bool insert (int index) {
	const Vertex p = m_faces[index].worst;
	const int label = m_faces[index].label;
	std::vector<int> cavity { index };
	std::set<int> inside { index };
	std::set<int> seen (m_faces[index].corners.begin (), m_faces[index].corners.end ());

	for (int i = 0; i < 3; i++) {
	    const int from = m_faces[index].corners[i], to = m_faces[index].corners[(i + 1) % 3];

	    if (crossOf (m_vertices[from], m_vertices[to], p) != 0) {
		continue;
	    }

	    const int other = faceAt (to, from);

	    if (other < 0) {
		return false;
	    }

	    inside.insert (other);
	    cavity.push_back (other);
	    seen.insert (m_faces[other].corners.begin (), m_faces[other].corners.end ());
	    break;
	}

	for (size_t next = 0; next < cavity.size (); next++) {
	    const auto corners = m_faces[cavity[next]].corners;

	    for (int i = 0; i < 3; i++) {
		const int from = corners[i], to = corners[(i + 1) % 3], other = faceAt (to, from);

		if (other < 0 || inside.contains (other)) {
		    continue;
		}

		const auto& there = m_faces[other].corners;
		const int far = thirdOf (m_faces[other], from, to);

		if (seen.contains (far) || crossOf (m_vertices[from], m_vertices[far], p) >= 0
		    || crossOf (m_vertices[far], m_vertices[to], p) >= 0
		    || !inCircle (m_vertices[there[0]], m_vertices[there[1]], m_vertices[there[2]], p)) {
		    continue;
		}

		inside.insert (other);
		seen.insert (far);
		cavity.push_back (other);
	    }
	}

	std::vector<std::array<int, 2>> rim;

	for (const int f : cavity) {
	    const auto& corners = m_faces[f].corners;

	    for (int i = 0; i < 3; i++) {
		const int from = corners[i], to = corners[(i + 1) % 3], other = faceAt (to, from);

		if (other >= 0 && inside.contains (other)) {
		    continue;
		}

		if (crossOf (m_vertices[from], m_vertices[to], p) >= 0) {
		    return false;
		}

		rim.push_back ({ from, to });
	    }
	}

	if (rim.size () != cavity.size () + 2) {
	    return false;
	}

	for (const int f : cavity) {
	    forget (f);
	}

	const int fresh = static_cast<int> (m_vertices.size ());

	m_vertices.push_back (p);

	for (size_t i = 0; i < rim.size (); i++) {
	    if (i == cavity.size ()) {
		cavity.push_back (static_cast<int> (m_faces.size ()));
	    }

	    put (cavity[i], label, rim[i][0], rim[i][1], fresh);
	}

	for (const int f : cavity) {
	    measure (m_faces[f]);
	}

	return true;
    }

    const Regions& m_regions;
    double m_farthest;
    int m_most;
    std::vector<Vertex> m_vertices;
    std::vector<Face> m_faces;
    std::unordered_map<uint32_t, int> m_sides;
    std::vector<std::array<int, 2>> m_rims;
    std::vector<std::array<int, 3>> m_walls;
};

// 33 x 33 points, halved triangles: a half is halved again where the depth bends or breaks
Mesh coarseGrid (const TextureImage& depth) {
    constexpr int cells = 32, points = cells + 1, parents = 2048;
    constexpr int ground = WeatherThreshold, breakAt = 48;
    std::array<int, points * points> heights {};
    std::vector<std::array<int, 3>> halves (2 * parents);
    std::bitset<points * points> split;
    std::array<int, points * points> shared {};
    std::vector<int> stack { 2, 3 };
    Mesh mesh;

    for (int y = 0; y < points; y++) {
	for (int x = 0; x < points; x++) {
	    const int px = std::min (depth.width * x / cells, depth.width - 1);
	    const int py = std::min (depth.height * y / cells, depth.height - 1);

	    heights[x + y * points] = depth.rgba[(static_cast<size_t> (py) * depth.width + px) * 4];
	}
    }

    halves[2] = { 0, points * points - 1, cells };
    halves[3] = { points * points - 1, 0, cells * points };

    for (int i = 2; i < parents; i++) {
	const auto [a, b, c] = halves[i];

	halves[2 * i] = { c, a, (a + b) / 2 };
	halves[2 * i + 1] = { b, c, (a + b) / 2 };
    }

    for (int i = parents - 1; i >= 2; i--) {
	const auto [a, b, c] = halves[i];
	const int middle = (a + b) / 2, height = heights[middle];
	const auto [low, high] = std::minmax ({ heights[a], heights[b], heights[c] });

	if ((std::min (low, height) <= ground && std::max (high, height) > ground)
	    || std::abs (2 * height - heights[a] - heights[b]) > ground || high - low > breakAt
	    || (i < parents / 2 && (split[(a + c) / 2] || split[(b + c) / 2]))) {
	    split.set (middle);
	}
    }

    shared.fill (-1);

    while (!stack.empty ()) {
	const int i = stack.back ();
	const auto corners = halves[i];

	stack.pop_back ();

	if (i < parents && split[(corners[0] + corners[1]) / 2]) {
	    stack.push_back (2 * i);
	    stack.push_back (2 * i + 1);
	    continue;
	}

	const auto [low, high] = std::minmax ({ heights[corners[0]], heights[corners[1]], heights[corners[2]] });

	if (low <= ground) {
	    continue;
	}

	auto& triangle = mesh.triangles.emplace_back ();

	for (int k = 0; k < 3; k++) {
	    const int corner = corners[k];
	    int index = high - low > breakAt ? -1 : shared[corner];

	    if (index < 0) {
		index = static_cast<int> (mesh.samples.size ());
		mesh.samples.push_back (
		    { (0xFFFF * (corner % points) + cells / 2) / cells,
		      (0xFFFF * (corner / points) + cells / 2) / cells, heights[corner] }
		);

		if (high - low <= breakAt) {
		    shared[corner] = index;
		}
	    }

	    triangle[k] = static_cast<uint16_t> (index);
	}
    }

    return mesh;
}
}

bool GroundMesh::fromDepth (const TextureImage& depth, int threshold, int mostTriangles, Kind kind, Mesh& mesh) {
    constexpr int finest = 512, coarsest = 32;

    if (depth.width <= 0 || depth.height <= 0) {
	return false;
    }

    const int target = std::min (std::max (depth.width, depth.height), finest);

    for (int level = target;; level /= 2) {
	Regions base;

	base.kind = kind;
	shrink (depth, level, base);

	const std::vector<uint8_t> even = evened (base.depth, base.width, base.height);
	const Breaks breaks (base, threshold);

	for (const int limit : { 1, 2 }) {
	    if (!findRegions (base, even, breaks, threshold, limit, mostTriangles)
		|| !outline (base, mostTriangles, 1.0)) {
		continue;
	    }

	    std::vector<Regions> levels { base };

	    for (int size = level; size < target;) {
		Regions fine;

		size = std::min (2 * size, target);
		shrink (depth, size, fine);
		carryOver (levels.back (), threshold, fine);

		if (!outline (fine, mostTriangles, static_cast<double> (size) / level)) {
		    break;
		}

		levels.push_back (std::move (fine));
	    }

	    for (; !levels.empty (); levels.pop_back ()) {
		Triangulation triangulation (levels.back (), threshold, mostTriangles);

		if (triangulation.build ()) {
		    triangulation.write (mesh);
		    return true;
		}
	    }
	}

	if (level <= coarsest) {
	    return false;
	}
    }
}

Mesh GroundMesh::forWeather (const TextureImage& depth) {
    constexpr int mostTriangles = 2048;
    Mesh mesh;

    return fromDepth (depth, WeatherThreshold, mostTriangles, Kind::Curtain, mesh) ? mesh : coarseGrid (depth);
}

std::string WallpaperEngine::Editor::GroundMesh::asScript (const Mesh& mesh) {
    std::string text = "const samples = [";
    const auto append = [&text] (const auto& groups) {
	for (const auto& group : groups) {
	    for (const auto number : group) {
		text += std::to_string (number) + ",";
	    }
	}

	if (text.back () == ',') {
	    text.pop_back ();
	}
    };

    append (mesh.samples);
    text += "];\nconst triangles = [";
    append (mesh.triangles);

    return text + "];\n";
}
