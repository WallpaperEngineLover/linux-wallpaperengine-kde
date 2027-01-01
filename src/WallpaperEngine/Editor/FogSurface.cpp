#include "FogSurface.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <limits>
#include <map>

namespace WallpaperEngine::Editor::FogSurface {
namespace {
    constexpr double Upwards = 0.25;

    double turn (const Point& a, const Point& b, const Point& c) {
	return (c.y - a.y) * (b.x - a.x) - (b.y - a.y) * (c.x - a.x);
    }

    double span (double x, double y) { return std::sqrt (x * x + y * y); }

    size_t at (int index) { return static_cast<size_t> (index); }

    // sides of one outline that lie on a side of another one, with the depth between them
    struct Contact {
	int face = -1;
	double step = 0.0;
    };

    uint32_t placeKey (const Point& point) {
	return (static_cast<uint32_t> (static_cast<int> (point.x)) << 16)
	    | static_cast<uint32_t> (static_cast<int> (point.y));
    }

    std::vector<Contact> contactsOf (const Surface& surface, const std::vector<int>& twins) {
	const auto& corners = surface.corners;
	const auto point = [&] (int side) -> const Point& { return surface.points[at (corners[at (side)])]; };
	std::vector<Contact> contacts (corners.size ());
	SidePairs pairs;

	for (int side = 0; side < static_cast<int> (corners.size ()); side++) {
	    if (twins[at (side)] >= 0) {
		continue;
	    }

	    const Point &from = point (side), &to = point (nextSide (side));
	    const int other = pairs.match (placeKey (from), placeKey (to), side);

	    if (other >= 0) {
		const double step
		    = std::fmax (std::fabs (to.z - point (other).z), std::fabs (from.z - point (nextSide (other)).z));

		contacts[at (side)] = { other / 3, step };
		contacts[at (other)] = { side / 3, step };
	    }
	}

	return contacts;
    }

    class Selection {
    public:
	Selection (
	    const Surface& surface, const std::vector<int>& twins, const std::vector<double>& up, double aspect
	) :
	    m_surface (surface), m_twins (twins), m_up (up), m_aspect (aspect),
	    m_contacts (contactsOf (surface, twins)) {
	    for (const double value : up) {
		ground.push_back (value >= Upwards);
	    }
	}

	void run () {
	    if (std::ranges::find (ground, true) == ground.end ()) {
		return;
	    }

	    std::vector<int> singles;

	    m_seen.assign (ground.size (), false);

	    for (int face = 0; face < static_cast<int> (ground.size ()); face++) {
		if (!ground[at (face)] && !m_seen[at (face)]) {
		    fillPatch (face, singles);
		}
	    }

	    for (const int face : singles) {
		if (!ground[at (face)] && belongs (face)) {
		    ground[at (face)] = true;
		}
	    }
	}

	std::vector<bool> ground;

    private:
	[[nodiscard]] const Point& point (int side) const {
	    return m_surface.points[at (m_surface.corners[at (side)])];
	}

	void fillPatch (int start, std::vector<int>& singles) {
	    std::vector<int> patch { start };
	    bool closed = true, several = false, stepped = false;
	    double nearest = 0.0, farthest = 255.0, along = 0.0, alongPicture = 0.0;
	    int around = -1;

	    m_seen[at (start)] = true;

	    for (size_t i = 0; i < patch.size (); i++) {
		for (int side = patch[i] * 3; side < patch[i] * 3 + 3; side++) {
		    const int twin = m_twins[at (side)];
		    int other = twin < 0 ? -1 : twin / 3;

		    if (other >= 0 && !ground[at (other)]) {
			if (!m_seen[at (other)]) {
			    m_seen[at (other)] = true;
			    patch.push_back (other);
			}
			continue;
		    }

		    if (!closed) {
			continue;
		    }

		    const Point &from = point (side), &to = point (nextSide (side));
		    const double length = span ((to.x - from.x) * m_aspect, to.y - from.y);

		    if (other < 0) {
			const Contact& contact = m_contacts[at (side)];

			if (contact.face >= 0 && contact.step <= 8.0 && m_up[at (contact.face)] >= Upwards) {
			    other = contact.face;
			    stepped = true;
			} else if (alongRim (from, to)) {
			    alongPicture += length;
			    continue;
			} else {
			    closed = false;
			    continue;
			}
		    }

		    along += length;
		    farthest = std::min ({ farthest, from.z, to.z });
		    nearest = std::max ({ nearest, from.z, to.z });
		    several = several || (around >= 0 && other != around);
		    around = around < 0 ? other : around;
		}
	    }

	    if (patch.size () == 1 && std::isfinite (m_up[at (start)])) {
		singles.push_back (start);
	    }

	    if (!closed || !several || alongPicture >= along) {
		return;
	    }

	    double upwards = 0.0;

	    for (const int face : patch) {
		const Point &a = point (face * 3), &b = point (face * 3 + 1), &c = point (face * 3 + 2);

		if (farthest - 4.0 > std::min ({ a.z, b.z, c.z }) || std::max ({ a.z, b.z, c.z }) > nearest + 4.0) {
		    return;
		}

		upwards += std::fabs (turn (a, b, c)) * m_up[at (face)];
	    }

	    if (!std::isfinite (upwards)) {
		return;
	    }

	    if ((stepped || upwards < 0.0)
		&& (patch.size () != 1 || alongPicture > 0.0 || !isSliver (m_surface, 3 * start, m_aspect))) {
		return;
	    }

	    for (const int face : patch) {
		ground[at (face)] = true;
	    }
	}

	[[nodiscard]] bool belongs (int face) const {
	    const int first = face * 3;

	    if (!(std::fabs (turn (point (first), point (first + 1), point (first + 2))) <= 429483.6225000001)) {
		return false;
	    }

	    int steps = 0;
	    double sum = 0.0, highest = 0.0;
	    bool level = true;

	    for (int side = first; side < first + 3; side++) {
		int other = m_twins[at (side)] < 0 ? -1 : m_twins[at (side)] / 3;

		if (other < 0) {
		    other = m_contacts[at (side)].face;

		    if (other < 0) {
			return false;
		    }

		    steps++;
		    highest = std::fmax (m_contacts[at (side)].step, highest);
		}

		if (!ground[at (other)]) {
		    return false;
		}

		sum += m_up[at (other)];
		level = level && m_up[at (other)] >= Upwards;
	    }

	    const bool flush = steps <= 1 && highest <= 12.0;
	    const bool nearly = level && m_up[at (face)] >= 0.225 && steps <= 2 && highest <= 28.0;

	    return (flush || nearly) && sum >= 1.5 && isSliver (m_surface, first, m_aspect);
	}

	const Surface& m_surface;
	const std::vector<int>& m_twins;
	const std::vector<double>& m_up;
	double m_aspect;
	std::vector<Contact> m_contacts;
	std::vector<bool> m_seen;
    };

    class Welding {
    public:
	Welding (Surface& surface, double aspect) :
	    m_points (surface.points), m_corners (surface.corners), m_aspect (aspect), m_sides (surface.points.size ()),
	    m_weights (surface.points.size (), 1) { }

	void run () {
	    for (size_t side = 0; side < m_corners.size (); side++) {
		m_sides[at (m_corners[side])].push_back (static_cast<int> (side));
	    }

	    std::vector<int> twins = neighbours (m_corners);

	    if (closeSeams (twins)) {
		twins = neighbours (m_corners);
	    }

	    std::vector<bool> border (m_points.size ());

	    for (int side = 0; side < static_cast<int> (m_corners.size ()); side++) {
		if (twins[at (side)] < 0) {
		    border[at (m_corners[at (nextSide (side))])] = true;
		    border[at (m_corners[at (side)])] = true;
		}
	    }

	    joinNear (border);
	}

    private:
	struct Wedge {
	    int from, to;
	    double turn;
	};

	[[nodiscard]] Wedge wedge (int side, const Point& tip) const {
	    const int from = m_corners[at (nextSide (side))], to = m_corners[at (lastSide (side))];

	    return { from, to, turn (tip, m_points[at (from)], m_points[at (to)]) };
	}

	// `goal` lies in the corner that a face has at `tip`
	[[nodiscard]] bool covers (const Wedge& wedge, const Point& tip, const Point& goal) const {
	    const Point &from = m_points[at (wedge.from)], &to = m_points[at (wedge.to)];

	    return ((goal.y - tip.y) * (from.x - tip.x) - (goal.x - tip.x) * (from.y - tip.y)) * wedge.turn > 0.0
		&& ((goal.y - to.y) * (tip.x - to.x) - (goal.x - to.x) * (tip.y - to.y)) * wedge.turn > 0.0;
	}

	[[nodiscard]] bool canMove (int point, int goal) const {
	    const Point &tip = m_points[at (point)], &end = m_points[at (goal)];

	    for (const int side : m_sides[at (point)]) {
		const Wedge own = wedge (side, tip);

		if (turn (end, m_points[at (own.from)], m_points[at (own.to)]) * own.turn <= 0.0) {
		    return false;
		}

		for (const int other : m_sides[at (goal)]) {
		    if (m_corners[at (nextSide (other))] == own.from || m_corners[at (lastSide (other))] == own.to) {
			return false;
		    }
		}

		if (covers (own, tip, end)) {
		    return false;
		}
	    }

	    return true;
	}

	[[nodiscard]] bool isFree (int point, int goal) const {
	    return std::ranges::none_of (m_sides[at (point)], [&] (int side) {
		return covers (wedge (side, m_points[at (point)]), m_points[at (point)], m_points[at (goal)]);
	    });
	}

	void join (int point, int into) {
	    m_weights[at (into)] += m_weights[at (point)];

	    double& depth = m_points[at (into)].z;

	    depth = (m_points[at (point)].z - depth) * m_weights[at (point)] / m_weights[at (into)] + depth;

	    for (const int side : m_sides[at (point)]) {
		m_corners[at (side)] = into;
		m_sides[at (into)].push_back (side);
	    }
	}

	bool joinPair (int a, int b) {
	    const int high = std::max (a, b), low = std::min (a, b);

	    if (a == b || !canMove (high, low)) {
		return false;
	    }

	    join (high, low);
	    return true;
	}

	bool closeSeams (const std::vector<int>& twins) {
	    SidePairs pairs;
	    bool any = false;

	    for (int side = 0; side < static_cast<int> (m_corners.size ()); side++) {
		if (twins[at (side)] >= 0) {
		    continue;
		}

		const int other = pairs.match (
		    placeKey (m_points[at (m_corners[at (side)])]),
		    placeKey (m_points[at (m_corners[at (nextSide (side))])]), side
		);

		if (other >= 0) {
		    any = joinPair (m_corners[at (side)], m_corners[at (nextSide (other))]) || any;
		    any = joinPair (m_corners[at (other)], m_corners[at (nextSide (side))]) || any;
		}
	    }

	    return any;
	}

	void joinNear (const std::vector<bool>& border) {
	    constexpr int64_t rows = 137;
	    constexpr double farthest = 241584.53765625;
	    std::unordered_map<int64_t, std::vector<int>> cells;

	    for (int point = 0; point < static_cast<int> (border.size ()); point++) {
		if (!border[at (point)]) {
		    continue;
		}

		const Point own = m_points[at (point)];
		const auto column = static_cast<int64_t> (std::floor (own.x * m_aspect / Reach));
		const auto row = static_cast<int64_t> (std::floor (own.y / Reach));
		double shortest = farthest;
		int best = -1;

		for (int down = -1; down <= 1; down++) {
		    for (int right = -1; right <= 1; right++) {
			const auto cell = cells.find (row + down + rows * (column + right));

			if (cell == cells.end ()) {
			    continue;
			}

			for (const int candidate : cell->second) {
			    const Point& other = m_points[at (candidate)];

			    if ((atEnd (own.x) && other.x != own.x) || (atEnd (own.y) && other.y != own.y)) {
				continue;
			    }

			    const double x = own.x * m_aspect - m_aspect * other.x, y = own.y - other.y;
			    const double length = y * y + x * x;

			    if (shortest >= length && canMove (point, candidate) && isFree (candidate, point)) {
				best = candidate;
				shortest = length;
			    }
			}
		    }
		}

		if (best < 0) {
		    cells[row + column * rows].push_back (point);
		} else {
		    join (point, best);
		}
	    }
	}

	std::vector<Point>& m_points;
	std::vector<int>& m_corners;
	double m_aspect;
	std::vector<std::vector<int>> m_sides;
	std::vector<int> m_weights;
    };

    class Bridging {
    public:
	Bridging (Surface& surface, double aspect) :
	    m_surface (surface), m_aspect (aspect),
	    m_spacing (std::fmax (std::fmax (1.0, aspect) * FullScale / 96.0, 983.025)),
	    m_columns (static_cast<int> (std::floor (FullScale / m_spacing)) + 3) {
	    const size_t cells
		= at (m_columns) * at (static_cast<int> (std::floor (aspect * FullScale / m_spacing)) + 3);

	    m_cells.resize (cells);
	    m_cellStamps.resize (cells);
	}

	void run () {
	    if (m_surface.corners.size () >= 3 * MostFaces) {
		return;
	    }

	    const std::vector<int> twins = neighbours (m_surface.corners);

	    for (int side = 0; side < static_cast<int> (twins.size ()); side++) {
		if (twins[at (side)] < 0) {
		    addBorder (side);
		}
	    }

	    std::vector<Gap> whole, partly;

	    for (size_t i = 0, count = m_lines.size (); i < count; i++) {
		findGaps (m_lines[i], whole, partly);
	    }

	    std::ranges::stable_sort (whole, {}, &Gap::width);

	    for (const Gap& gap : whole) {
		close (gap);
	    }

	    if (!partly.empty ()) {
		closeInside (partly);
	    }
	}

    private:
	struct Knot {
	    double t;
	    int point;
	};

	struct Line {
	    double x = 0.0, y = 0.0, dx = 0.0, dy = 0.0, length = 0.0, side = 0.0;
	    int stamp = 0;
	    int name = -1, from = -1, to = -1;
	    std::vector<Knot> knots;
	    std::vector<std::array<double, 2>> closed;
	};

	struct Gap {
	    Line *a, *b;
	    double low, high, offset, slope, width;
	};

	struct End {
	    Line* line;
	    double t, x, y;
	    int point;
	    bool isNew;
	};

	static uint32_t sideKey (int from, int to) {
	    return (static_cast<uint32_t> (from) << 16) | static_cast<uint32_t> (to);
	}

	static bool meet (const End& a, const End& b) {
	    return std::fabs (a.y - b.y) + std::fabs (a.x - b.x) < 0.000001;
	}

	template <typename Visit> void alongLine (const Line& line, const Visit& visit) const {
	    const int steps = std::max (
		1, static_cast<int> (std::ceil (2.0 * std::max (std::fabs (line.dy), std::fabs (line.dx)) / m_spacing))
	    );
	    int last = -1;

	    for (int i = 0; i <= steps; i++) {
		const int row = static_cast<int> (std::floor ((i * line.dy / steps + line.y) / m_spacing));
		const int column = static_cast<int> (std::floor ((i * line.dx / steps + line.x) / m_spacing));
		const int cell = m_columns * (column + 1) + row + 1;

		if (cell != last) {
		    visit (cell);
		}
		last = cell;
	    }
	}

	void addLine (Line line) {
	    Line& added = m_lines.emplace_back (std::move (line));

	    alongLine (added, [&] (int cell) { m_cells[at (cell)].push_back (&added); });
	}

	void addBorder (int side) {
	    const int from = m_surface.corners[at (side)], to = m_surface.corners[at (nextSide (side))];
	    const Point &a = m_surface.points[at (from)], &b = m_surface.points[at (to)];
	    const Point& c = m_surface.points[at (m_surface.corners[at (lastSide (side))])];
	    const double x = m_aspect * a.x, dy = b.y - a.y, dx = m_aspect * b.x - x;
	    const double length = std::sqrt (dy * dy + dx * dx);

	    if (length == 0.0) {
		return;
	    }

	    const double inside = (c.y - a.y) * dx - (m_aspect * c.x - x) * dy;

	    m_sides[sideKey (from, to)] = side;
	    addLine (
		{ x,
		  a.y,
		  dx,
		  dy,
		  length,
		  static_cast<double> ((inside > 0.0) - (inside < 0.0)),
		  0,
		  side,
		  from,
		  to,
		  { { 0.0, from }, { 1.0, to } },
		  {} }
	    );
	}

	void collect (const Line& line) {
	    m_stamp++;
	    m_near.clear ();
	    alongLine (line, [&] (int cell) {
		for (int right = -1; right <= 1; right++) {
		    for (int down = -1; down <= 1; down++) {
			const int around = cell + down + m_columns * right;

			if (around < 0 || at (around) >= m_cells.size () || m_cellStamps[at (around)] == m_stamp) {
			    continue;
			}

			m_cellStamps[at (around)] = m_stamp;

			for (Line* other : m_cells[at (around)]) {
			    if (other->stamp != m_stamp) {
				other->stamp = m_stamp;
				m_near.push_back (other);
			    }
			}
		    }
		}
	    });
	}

	void findGaps (Line& a, std::vector<Gap>& whole, std::vector<Gap>& partly) {
	    collect (a);

	    for (Line* near : m_near) {
		const Line& b = *near;

		if (b.name <= a.name || a.side != b.side) {
		    continue;
		}

		const double along = b.dy * a.dy + b.dx * a.dx;

		if (!(along <= a.length * -0.85 * b.length)) {
		    continue;
		}

		const double x = b.x - a.x, y = b.y - a.y;
		const double slope = along / (a.length * a.length);
		const double offset = (a.dy * y + a.dx * x) / (a.length * a.length);
		double high = std::fmin (offset, 1.0), low = std::fmax (slope + offset, 0.0);

		if (!(low < high)) {
		    continue;
		}

		const auto apart
		    = [&] (double t) { return ((b.dy * t + y) * a.dx - (b.dx * t + x) * a.dy) * -a.side / a.length; };
		const double atLow = apart (std::fmin ((low - offset) / slope, 1.0));
		const double atHigh = apart (std::fmax ((high - offset) / slope, 0.0));
		const double narrow = std::fmin (atHigh, atLow);
		double width = std::fmax (atHigh, atLow);

		if (!(narrow <= Reach && width >= -0.000001)) {
		    continue;
		}

		const bool cut = narrow < -0.000001 || width > Reach;

		if (cut) {
		    const double rate = (high - low) / (atHigh - atLow);
		    const double touching = low - rate * atLow, apartEnough = (Reach - atLow) * rate + low;

		    low = std::fmax (std::min (touching, apartEnough), low);
		    high = std::fmin (std::max (touching, apartEnough), high);
		    width = std::clamp (width, 0.0, Reach);
		}

		const double shared = high - low;

		if (shared > 0.000000001 && shared / -slope > 0.000000001 && width * 0.5 < shared * a.length) {
		    (cut ? partly : whole).push_back ({ &a, near, low, high, offset, slope, width });
		}
	    }
	}

	void closeInside (std::vector<Gap>& gaps) {
	    const std::vector<int> twins = neighbours (m_surface.corners);
	    std::vector<int> parts (m_surface.corners.size () / 3);

	    std::ranges::stable_sort (gaps, {}, &Gap::width);

	    for (const Gap& gap : gaps) {
		const int face = gap.a->name / 3;

		if (parts[at (face)] == 0) {
		    std::vector<int> part { face };

		    parts[at (face)] = face + 1;

		    for (size_t i = 0; i < part.size (); i++) {
			for (int side = 3 * part[i]; side < 3 * part[i] + 3; side++) {
			    const int other = twins[at (side)] < 0 ? -1 : twins[at (side)] / 3;

			    if (other >= 0 && parts[at (other)] == 0) {
				parts[at (other)] = face + 1;
				part.push_back (other);
			    }
			}
		    }
		}

		if (parts[at (face)] == parts[at (gap.b->name / 3)]) {
		    close (gap);
		}
	    }
	}

	void close (const Gap& gap) {
	    if (gap.a->closed.empty () && gap.b->closed.empty ()) {
		closePart (gap, gap.low, gap.high);
		return;
	    }

	    auto done = gap.a->closed;

	    for (const auto& [from, to] : gap.b->closed) {
		done.push_back ({ gap.slope * to + gap.offset, gap.slope * from + gap.offset });
	    }

	    std::ranges::sort (done);
	    done.push_back ({ gap.high, gap.high });

	    double from = gap.low;

	    for (const auto& [low, high] : done) {
		const double to = low > gap.high ? gap.high : low;

		if (to - from > 0.000000001 && (to - from) / -gap.slope > 0.000000001) {
		    closePart (gap, from, to);
		}

		from = std::fmax (high, from);

		if (from >= gap.high) {
		    break;
		}
	    }
	}

	static End endOn (Line& line, double t, bool loose) {
	    const double wanted = std::clamp (t, 0.0, 1.0);
	    double off = loose ? std::fmax (1.0 / line.length, 0.000000001) : 0.000000001;
	    End end { &line, wanted, 0.0, 0.0, -1, true };

	    for (const Knot& knot : line.knots) {
		if (off > std::fabs (knot.t - wanted)) {
		    off = std::fabs (knot.t - wanted);
		    end.t = knot.t;
		    end.point = knot.point;
		}
	    }

	    end.isNew = end.point < 0;
	    end.x = line.dx * end.t + line.x;
	    end.y = line.dy * end.t + line.y;

	    return end;
	}

	bool crosses (const Line& other, const std::array<End, 4>& ends, double side) const {
	    double from = 0.0, to = 1.0;

	    for (size_t i = 0; i < 4; i++) {
		const End &a = ends[i], &b = ends[(i + 1) % 4];
		const double x = b.x - a.x, y = b.y - a.y;

		if (!(std::fabs (y) + std::fabs (x) >= 0.000001)) {
		    continue;
		}

		const double along = (x * other.dy - y * other.dx) * side;
		const double inside = ((other.y - a.y) * x - (other.x - a.x) * y) * side - 0.000001;

		if (along > 0.0) {
		    from = std::fmax (-inside / along, from);
		} else if (along < 0.0) {
		    to = std::fmin (-inside / along, to);
		} else if (inside <= 0.0) {
		    return false;
		}

		if (from >= to) {
		    return false;
		}
	    }

	    return true;
	}

	void closePart (const Gap& gap, double low, double high) {
	    Line &a = *gap.a, &b = *gap.b;
	    const bool lowInside = low > gap.low + 0.000000001, highInside = gap.high - 0.000000001 > high;
	    const bool lowLoose = lowInside && gap.width > 0.000001, highLoose = highInside && gap.width > 0.000001;
	    std::array<End, 4> ends {
		endOn (a, high, highLoose),
		endOn (a, low, lowLoose),
		endOn (b, std::fmin ((low - gap.offset) / gap.slope, 1.0), lowLoose),
		endOn (b, std::fmax ((high - gap.offset) / gap.slope, 0.0), highLoose),
	    };

	    if (!(ends[1].t < ends[0].t && ends[3].t < ends[2].t)) {
		return;
	    }

	    int faces = 2, sharedNew = 0;

	    for (const size_t i : { 1, 3 }) {
		End &one = ends[i], &other = ends[(i + 1) % 4];
		const double x = one.x - other.x, y = one.y - other.y;

		if ((lowInside || highInside) && y * y + x * x > 241584.5376564916) {
		    return;
		}

		if (meet (one, other)) {
		    if (one.point >= 0 && other.point >= 0 && one.point != other.point) {
			return;
		    }

		    one.point = other.point = std::max (one.point, other.point);
		    faces--;
		    sharedNew += one.point < 0;
		}
	    }

	    const auto splits = static_cast<int> (std::ranges::count_if (ends, &End::isNew));
	    const auto unnamed
		= static_cast<int> (std::ranges::count_if (ends, [] (const End& end) { return end.point < 0; }));

	    if ((splits == 0 && faces == 0)
		|| faces + splits + static_cast<int> (m_surface.corners.size () / 3) > MostFaces
		|| static_cast<int> (m_surface.points.size ()) + unnamed - sharedNew > 0x10000) {
		return;
	    }

	    if (gap.width > 0.000001) {
		collect (a);

		for (const Line* other : m_near) {
		    if (other != &a && other != &b && crosses (*other, ends, a.side)) {
			return;
		    }
		}
	    }

	    for (const size_t i : { 1, 3 }) {
		End &one = ends[i], &other = ends[(i + 1) % 4];

		if (one.point < 0 && other.point < 0 && meet (one, other)) {
		    one.point = other.point = static_cast<int> (m_surface.points.size ());
		    m_surface.points.push_back ({ one.x / m_aspect, one.y, (depthOf (one) + depthOf (other)) * 0.5 });
		}
	    }

	    if (!std::ranges::all_of (ends, [this] (End& end) { return split (end); })) {
		return;
	    }

	    if (ends[1].point != ends[2].point) {
		addFace (ends[0].point, ends[1].point, ends[2].point);
	    }

	    if (ends[0].point != ends[3].point) {
		addFace (ends[0].point, ends[2].point, ends[3].point);
	    }

	    for (const size_t i : { 1, 3 }) {
		const End &one = ends[i], &other = ends[(i + 1) % 4];

		if (one.point != other.point) {
		    addLine ({ one.x, one.y, other.x - one.x, other.y - one.y, 0.0, 0.0, 0, -1, -1, -1, {}, {} });
		}
	    }

	    a.closed.push_back ({ ends[1].t, ends[0].t });
	    b.closed.push_back ({ ends[3].t, ends[2].t });
	}

	[[nodiscard]] double depthOf (const End& end) const {
	    return (1.0 - end.t) * m_surface.points[at (end.line->from)].z
		+ end.t * m_surface.points[at (end.line->to)].z;
	}

	void addFace (int a, int b, int c) { m_surface.corners.insert (m_surface.corners.end (), { a, b, c }); }

	bool split (End& end) {
	    if (!end.isNew) {
		return true;
	    }

	    auto& knots = end.line->knots;
	    const auto after = std::ranges::find_if (knots, [&end] (const Knot& knot) { return knot.t > end.t; });

	    if (after == knots.begin () || after == knots.end ()) {
		return false;
	    }

	    const int to = after->point, from = std::prev (after)->point;
	    const auto found = m_sides.find (sideKey (from, to));

	    if (found == m_sides.end ()) {
		return false;
	    }

	    const int side = found->second, far = m_surface.corners[at (lastSide (side))];

	    if (end.point < 0) {
		end.point = static_cast<int> (m_surface.points.size ());
		m_surface.points.push_back ({ end.x / m_aspect, end.y, depthOf (end) });
	    }

	    knots.insert (after, { end.t, end.point });
	    m_surface.corners[at (nextSide (side))] = end.point;

	    const int added = static_cast<int> (m_surface.corners.size ());

	    addFace (end.point, to, far);
	    m_sides.erase (found);
	    m_sides[sideKey (from, end.point)] = side;
	    m_sides[sideKey (end.point, to)] = added;

	    if (const auto moved = m_sides.find (sideKey (to, far)); moved != m_sides.end ()) {
		moved->second = added + 1;
	    }

	    return true;
	}

	Surface& m_surface;
	double m_aspect;
	double m_spacing;
	int m_columns;
	int m_stamp = 0;
	std::deque<Line> m_lines;
	std::vector<std::vector<Line*>> m_cells;
	std::vector<int> m_cellStamps;
	std::vector<Line*> m_near;
	std::unordered_map<uint32_t, int> m_sides;
    };

    class Trimming {
    public:
	Trimming (Surface& surface, std::vector<int>& twins, const Lens& lens) :
	    m_points (surface.points), m_corners (surface.corners), m_twins (twins), m_lens (lens),
	    m_aspect (lens.aspect ()), m_states (surface.corners.size ()), m_uses (surface.points.size ()) { }

	void run () {
	    traceOutlines ();

	    for (size_t i = 0; i < m_outline.size (); i++) {
		cutSpike (m_outline[i]);
	    }

	    cutNecks ();

	    for (const int side : m_outline) {
		if (m_states[at (side)] == Outer) {
		    pullCorner (side);
		}
	    }
	}

    private:
	enum State : int8_t { Hole = -1, Inside = 0, Outer = 1 };

	struct Neck {
	    std::vector<int> faces;
	    double area;
	    int first, last;
	};

	[[nodiscard]] const Point& point (int side) const { return m_points[at (m_corners[at (side)])]; }

	[[nodiscard]] int nextOnOutline (int side) const {
	    side = nextSide (side);

	    while (m_twins[at (side)] >= 0) {
		side = nextSide (m_twins[at (side)]);
	    }

	    return side;
	}

	[[nodiscard]] double lengthBetween (const Point& a, const Point& b) const {
	    return span ((b.x - a.x) * m_aspect, b.y - a.y);
	}

	void traceOutlines () {
	    for (int start = 0; start < static_cast<int> (m_corners.size ()); start++) {
		if (m_twins[at (start)] >= 0 || m_states[at (start)] != Inside) {
		    continue;
		}

		const Point first = point (start);
		std::vector<int> outline;
		double area = 0.0, inside = 0.0;
		int side = start;

		do {
		    const Point &from = point (side), &to = point (nextSide (side));

		    outline.push_back (side);
		    m_states[at (side)] = Hole;
		    m_uses[at (m_corners[at (side)])]++;
		    area += (from.x - first.x) * (to.y - first.y) - (to.x - first.x) * (from.y - first.y);

		    if (inside == 0.0) {
			const Point& far = point (lastSide (side));

			inside = (to.x - from.x) * (far.y - from.y) - (to.y - from.y) * (far.x - from.x);
		    }

		    side = nextOnOutline (side);
		} while (side != start);

		if (inside * area > 0.0 && std::fabs (area) >= SmallestArea) {
		    for (const int own : outline) {
			m_states[at (own)] = Outer;
			m_outline.push_back (own);
		    }
		}
	    }
	}

	[[nodiscard]] bool isPointed (const Point& a, const Point& tip, const Point& b) const {
	    const double ay = a.y - tip.y, by = b.y - tip.y;
	    const double ax = (a.x - tip.x) * m_aspect, bx = (b.x - tip.x) * m_aspect;

	    if (!((ay - by) * (ay - by) + (ax - bx) * (ax - bx) <= WidestSpike)) {
		return false;
	    }

	    return isAcute (ax, ay, bx, by);
	}

	static bool isAcute (double ax, double ay, double bx, double by) {
	    const double dot = by * ay + bx * ax;

	    return dot > 0.0 && dot * 4.0 * dot > (by * by + bx * bx) * (ay * ay + ax * ax);
	}

	void open (int side) {
	    const int other = m_twins[at (side)];

	    m_twins[at (other)] = -1;
	    m_twins[at (side)] = -1;
	    m_states[at (other)] = Outer;
	    m_outline.push_back (other);
	}

	void cutSpike (int side) {
	    if (m_states[at (side)] != Outer) {
		return;
	    }

	    if (m_states[at (nextSide (side))] != Outer) {
		side = lastSide (side);
	    }

	    const int second = nextSide (side), inner = nextSide (second), other = m_twins[at (inner)];

	    if (m_states[at (side)] != Outer || m_states[at (second)] != Outer || other < 0 || onRim (point (second))) {
		return;
	    }

	    if (!isPointed (point (side), point (second), point (inner))) {
		if (m_twins[at (nextSide (other))] < 0 && m_twins[at (lastSide (other))] < 0) {
		    return;
		}

		const Point a = m_lens.place (point (side)), b = m_lens.place (point (second));
		const Point c = m_lens.place (point (inner));

		if (!((c.x - a.x) * (b.z - a.z) < (b.x - a.x) * (c.z - a.z))) {
		    return;
		}
	    }

	    m_uses[at (m_corners[at (second)])]--;
	    m_corners[at (3 * (side / 3))] = -1;
	    m_states[at (second)] = Inside;
	    m_states[at (side)] = Inside;
	    open (inner);
	}

	void cutNecks () {
	    std::vector<bool> outer (m_points.size ());

	    for (const int side : m_outline) {
		if (m_states[at (side)] == Outer) {
		    outer[at (m_corners[at (side)])] = true;
		}
	    }

	    std::vector<Neck> necks;
	    std::vector<int> stamps (m_corners.size () / 3);
	    int stamp = 0;

	    for (int side = 0; side < static_cast<int> (m_corners.size ()); side++) {
		const int from = m_corners[at (side)], to = m_corners[at (nextSide (side))];

		if (m_twins[at (side)] < 0 || from < 0 || to < 0 || !outer[at (from)]
		    || !(lengthBetween (m_points[at (from)], m_points[at (to)]) <= WidestNeck)) {
		    continue;
		}

		if (outer[at (to)]) {
		    tryNeck (side, side, necks, stamps, stamp);
		} else if (m_uses[at (to)] == 0) {
		    const int first = nextSide (side);
		    int last = first;

		    do {
			if (const int end = m_corners[at (nextSide (last))]; end >= 0 && outer[at (end)]) {
			    tryNeck (side, last, necks, stamps, stamp);
			}

			if (m_twins[at (last)] < 0) {
			    break;
			}

			last = nextSide (m_twins[at (last)]);
		    } while (last != first);
		}
	    }

	    std::ranges::stable_sort (necks, std::greater<> {}, &Neck::area);

	    for (const Neck& neck : necks) {
		cutOff (neck);
	    }
	}

	void cutOff (const Neck& neck) {
	    if (m_twins[at (neck.first)] < 0 || m_twins[at (neck.last)] < 0
		|| std::ranges::any_of (neck.faces, [this] (int face) { return m_corners[at (3 * face)] < 0; })) {
		return;
	    }

	    for (const int face : neck.faces) {
		for (int side = 3 * face; side < 3 * face + 3; side++) {
		    if (m_states[at (side)] == Outer) {
			m_states[at (side)] = Inside;
			m_uses[at (m_corners[at (side)])]--;
		    }
		}

		m_corners[at (3 * face)] = -1;
	    }

	    for (const int side : { neck.first, neck.last }) {
		if (m_twins[at (side)] >= 0) {
		    m_uses[at (m_corners[at (m_twins[at (side)])])]++;
		    open (side);
		}
	    }
	}

	// what is behind the line over `first` (and `last`) is cut off when its outline is short but much longer than
	// that
	void tryNeck (int first, int last, std::vector<Neck>& necks, std::vector<int>& stamps, int& stamp) {
	    const int end = m_corners[at (nextSide (last))];

	    if (m_corners[at (first)] == end) {
		return;
	    }

	    const Point &a = point (first), &b = point (nextSide (first)), &goal = m_points[at (end)];
	    double width = lengthBetween (a, b);

	    if (first != last) {
		width = lengthBetween (point (last), goal) + width;

		const double by = b.y - a.y, bx = b.x - a.x, gx = goal.x - a.x, gy = goal.y - a.y;
		const double along = m_aspect * bx * (m_aspect * gx) + by * gy;

		if (width > WidestNeck || along <= 0.0 || along >= gy * gy + m_aspect * gx * (m_aspect * gx)
		    || m_aspect * std::fabs (by * gx - bx * gy) > span (m_aspect * gx, gy) * Reach / 3.0) {
		    return;
		}
	    }

	    const double inside = turn (a, b, point (lastSide (first)));

	    if (inside == 0.0) {
		return;
	    }

	    Neck neck { { first / 3 }, 0.0, first, last };
	    double outline = 0.0;
	    bool reached = false;

	    stamps[at (first / 3)] = ++stamp;

	    for (size_t i = 0; i < neck.faces.size (); i++) {
		const int start = 3 * neck.faces[i];

		neck.area += std::fabs (turn (point (start), point (start + 1), point (start + 2)));

		for (int side = start; side < start + 3; side++) {
		    const Point& own = point (side);

		    if (onRim (own) || lengthBetween (a, own) > LongestCut) {
			return;
		    }

		    reached = reached || side == last;

		    if (side == first || side == last) {
			continue;
		    }

		    if (const int other = m_twins[at (side)]; other >= 0) {
			if (other == first || other == last) {
			    return;
			}

			if (stamps[at (other / 3)] != stamp) {
			    if (neck.faces.size () == 64) {
				return;
			    }

			    stamps[at (other / 3)] = stamp;
			    neck.faces.push_back (other / 3);
			}
			continue;
		    }

		    if (m_states[at (side)] != Outer || turn (a, goal, own) * inside < 0.0) {
			return;
		    }

		    outline += lengthBetween (own, point (nextSide (side)));

		    if (outline > LongestCut) {
			return;
		    }
		}
	    }

	    if (reached && outline >= width * 1.9) {
		necks.push_back (std::move (neck));
	    }
	}

	void pullCorner (int side) {
	    const int own = nextOnOutline (side);
	    const int corner = m_corners[at (own)];
	    Point& tip = m_points[at (corner)];

	    if (m_uses[at (corner)] != 1 || onRim (tip)) {
		return;
	    }

	    const Point before = point (side), after = point (nextSide (own)), inner = point (lastSide (own));
	    const double ax = after.x - tip.x, ay = after.y - tip.y;
	    const double lineX = after.x - before.x, lineY = after.y - before.y;

	    if (!(((inner.y - tip.y) * ax - (inner.x - tip.x) * ay)
		      * (lineY * (tip.x - before.x) - (tip.y - before.y) * lineX)
		  > 0.0)) {
		return;
	    }

	    const double wideX = lineX * m_aspect;
	    const double along = ((tip.x - before.x) * m_aspect * wideX + (tip.y - before.y) * lineY)
		/ (lineY * lineY + wideX * wideX);
	    const double t = std::clamp (along, 0.0, 1.0);
	    const double moveX = lineX * t + before.x - tip.x, moveY = before.y + t * lineY - tip.y;
	    const double bx = (before.x - tip.x) * m_aspect, by = before.y - tip.y, wideAx = ax * m_aspect;
	    const bool blunt
		= (by - ay) * (by - ay) + (bx - wideAx) * (bx - wideAx) > WidestSpike || !isAcute (bx, by, wideAx, ay);
	    double share = blunt ? std::fmin (245.75625 / span (moveX * m_aspect, moveY), 0.5) : 0.9;

	    for (int around = own; around >= 0; around = m_twins[at (lastSide (around))]) {
		const Point &from = point (nextSide (around)), &to = point (lastSide (around));
		const double size = (from.x - tip.x) * (to.y - tip.y) - (to.x - tip.x) * (from.y - tip.y);

		if (size == 0.0) {
		    share = 0.0;
		    break;
		}

		const double shrink = (to.y - from.y) * moveX + (from.x - to.x) * moveY;

		if (shrink * size > 0.0) {
		    share = std::fmin (size * 0.9 / shrink, share);
		}
	    }

	    tip.x += share * moveX;
	    tip.y += share * moveY;
	    tip.z += ((after.z - before.z) * t + before.z - tip.z) * share;
	}

	static constexpr double SmallestArea = 42948362.25;
	static constexpr double WidestSpike = 2174260.83890625;
	static constexpr double WidestNeck = 2457.5625;
	static constexpr double LongestCut = 7864.2;

	std::vector<Point>& m_points;
	std::vector<int>& m_corners;
	std::vector<int>& m_twins;
	const Lens& m_lens;
	double m_aspect;
	std::vector<int8_t> m_states;
	std::vector<int> m_uses;
	std::vector<int> m_outline;
    };

    // Fills the holes by going through the picture from top to bottom: between two events nothing starts, ends or
    // crosses, so what is enclosed there is made of simple four sided pieces
    class Filling {
    public:
	Filling (Surface& surface, const std::vector<int>& border) : m_surface (surface), m_border (border) { }

	void run () {
	    if (m_surface.corners.size () >= 3 * MostFaces || !overlaps ()) {
		return;
	    }

	    collectLines ();

	    if (sweep ()) {
		fill ();
	    }
	}

    private:
	static constexpr double Tiny = 0.000001;
	static constexpr double Endless = std::numeric_limits<double>::infinity ();

	struct Line {
	    int side = 0, top = 0, bottom = 0, direction = 0;
	    double topY = 0.0, bottomY = 0.0, topX = 0.0, bottomX = 0.0, slope = 0.0;
	    double now = 0.0;
	    int piece = 0;

	    [[nodiscard]] double xAt (double y) const { return y == bottomY ? bottomX : (y - topY) * slope + topX; }
	};

	// between two lines, `parent` leads to the pieces it is connected with. The first one is the outside
	struct Piece {
	    int left = 0, right = 0, parent = 0;
	    double top = 0.0, bottom = 0.0;
	};

	struct Stretch {
	    double from, to;
	    int piece;
	};

	struct Knot {
	    double x = 0.0, y = 0.0, z = 0.0;
	    int point = -1;
	    int side = -1;
	    std::vector<int> splits {};
	    int stamp = -1;
	};

	struct Hole {
	    std::vector<int> pieces;
	    double area = 0.0;
	};

	[[nodiscard]] const Point& point (int side) const {
	    return m_surface.points[at (m_surface.corners[at (side)])];
	}

	[[nodiscard]] bool overlaps () const {
	    std::vector<double> starts, ends;

	    for (const int side : m_border) {
		const double a = point (side).x, b = point (nextSide (side)).x;

		if (a != b) {
		    starts.push_back (std::min (a, b));
		    ends.push_back (std::max (a, b));
		}
	    }

	    std::ranges::sort (starts);
	    std::ranges::sort (ends);

	    for (size_t i = 3; i < starts.size (); i++) {
		if (ends[i - 3] > starts[i]) {
		    return true;
		}
	    }

	    return false;
	}

	void collectLines () {
	    for (const int side : m_border) {
		const int a = m_surface.corners[at (side)], b = m_surface.corners[at (nextSide (side))];
		const Point &from = m_surface.points[at (a)], &to = m_surface.points[at (b)];

		if (m_inside == 0.0) {
		    m_inside = turn (from, to, point (lastSide (side)));
		}

		if (from.y == to.y) {
		    m_level.push_back (side);
		    continue;
		}

		const bool down = to.y > from.y;
		const Point &top = down ? from : to, &bottom = down ? to : from;

		m_events[top.y].push_back (static_cast<int> (m_lines.size ()));
		m_events.try_emplace (bottom.y);
		m_lines.push_back (
		    { side, down ? a : b, down ? b : a, down ? 1 : -1, top.y, bottom.y, top.x, bottom.x,
		      (to.x - from.x) / (to.y - from.y) }
		);
	    }
	}

	int rootOf (int piece) {
	    while (m_pieces[at (piece)].parent != piece) {
		int& parent = m_pieces[at (piece)].parent;

		parent = m_pieces[at (parent)].parent;
		piece = parent;
	    }

	    return piece;
	}

	void connect (int piece, double from, double to) {
	    while (m_first < m_above.size () && !(from + Tiny < m_above[m_first].to)) {
		m_first++;
	    }

	    for (size_t i = m_first; i < m_above.size () && !(to - Tiny <= m_above[i].from); i++) {
		if (std::fmin (m_above[i].to, to) - std::fmax (m_above[i].from, from) > Tiny) {
		    const int own = rootOf (piece), other = rootOf (m_above[i].piece);

		    if (own != 0) {
			m_pieces[at (own)].parent = other;
		    } else {
			m_pieces[at (other)].parent = 0;
		    }
		}
	    }
	}

	void addStretch (int left, int right, double y, double nextY) {
	    const auto lineAt = [this] (int line) -> Line& { return m_lines[at (line)]; };
	    const double from = left >= 0 ? lineAt (left).now : -Endless,
			 to = right >= 0 ? lineAt (right).now : Endless;
	    const double nextFrom = left >= 0 ? lineAt (left).xAt (nextY) : -Endless;
	    const double nextTo = right >= 0 ? lineAt (right).xAt (nextY) : Endless;

	    if (!(std::fmax (nextTo - nextFrom, to - from) > Tiny)) {
		return;
	    }

	    int piece = 0;

	    if (left >= 0 && right >= 0) {
		piece = lineAt (left).piece;

		if (piece == 0 || m_pieces[at (piece)].right != right || m_pieces[at (piece)].bottom != y) {
		    piece = static_cast<int> (m_pieces.size ());
		    m_pieces.push_back ({ left, right, piece, y, nextY });
		    lineAt (left).piece = piece;
		} else {
		    m_pieces[at (piece)].bottom = nextY;
		}
	    }

	    connect (piece, from, to);
	    m_below.push_back ({ nextFrom, nextTo, piece });
	}

	void order (std::vector<int>& active, double y) {
	    for (const int line : active) {
		m_lines[at (line)].now = m_lines[at (line)].xAt (y);
	    }

	    const auto now = [this] (int line) { return m_lines[at (line)].now; };

	    std::ranges::stable_sort (active, {}, now);

	    for (auto first = active.begin (); first != active.end ();) {
		const auto last = std::find_if (first + 1, active.end (), [&, x = now (*first)] (int line) {
		    return now (line) - x > Tiny;
		});

		std::stable_sort (first, last, [this] (int a, int b) {
		    return m_lines[at (a)].slope < m_lines[at (b)].slope;
		});
		first = last;
	    }
	}

	[[nodiscard]] double nextCrossing (const std::vector<int>& active, double y, double end) const {
	    double next = end;

	    for (size_t i = 1; i < active.size (); i++) {
		const Line &left = m_lines[at (active[i - 1])], &right = m_lines[at (active[i])];

		if (left.slope > right.slope && right.now - left.now > Tiny) {
		    next = std::fmin ((right.now - left.now) / (left.slope - right.slope) + y, next);
		}
	    }

	    return std::fmax (std::fabs (end), 1.0) * 8.881784197001252e-16 >= end - next ? end : next;
	}

	bool sweep () {
	    std::vector<int> active;
	    int64_t budget = 0x100000;

	    m_pieces.emplace_back ();
	    m_above.push_back ({ -Endless, Endless, 0 });

	    for (auto event = m_events.begin (); event != m_events.end () && std::next (event) != m_events.end ();
		 ++event) {
		double y = event->first;
		const double end = std::next (event)->first;

		std::erase_if (active, [&] (int line) { return y >= m_lines[at (line)].bottomY; });
		active.insert (active.end (), event->second.begin (), event->second.end ());

		while (y < end) {
		    budget -= static_cast<int64_t> (active.size ());

		    if (budget < 0) {
			return false;
		    }

		    order (active, y);

		    const double next = nextCrossing (active, y, end);

		    if (y >= next || m_pieces.size () > 2 * MostFaces + 1) {
			return false;
		    }

		    int winding = 0, left = -1;

		    m_below.clear ();
		    m_first = 0;

		    for (const int line : active) {
			if (winding == 0) {
			    addStretch (left, line, y, next);
			}

			winding += m_lines[at (line)].direction;

			if (winding == 0) {
			    left = line;
			}
		    }

		    addStretch (left, -1, y, next);
		    std::swap (m_above, m_below);
		    y = next;
		}
	    }

	    for (const Stretch& stretch : m_above) {
		if (stretch.to - stretch.from > Tiny) {
		    m_pieces[at (rootOf (stretch.piece))].parent = 0;
		}
	    }

	    return true;
	}

	[[nodiscard]] Knot knotOn (const Line& line, double y) const {
	    Knot knot { line.xAt (y), y, 0.0 };
	    const double top = m_surface.points[at (line.top)].z, bottom = m_surface.points[at (line.bottom)].z;

	    if (y == line.topY || y == line.bottomY) {
		knot.point = y == line.topY ? line.top : line.bottom;
		knot.z = m_surface.points[at (knot.point)].z;
	    } else {
		knot.side = line.side;
		knot.z = (y - line.topY) / (line.bottomY - line.topY) * (bottom - top) + top;
	    }

	    return knot;
	}

	std::vector<Hole> collectHoles () {
	    std::vector<int> places (m_pieces.size (), -1);
	    std::vector<Hole> holes;

	    for (int i = 1; i < static_cast<int> (m_pieces.size ()); i++) {
		const int root = rootOf (i);

		if (root == 0) {
		    continue;
		}

		if (places[at (root)] < 0) {
		    places[at (root)] = static_cast<int> (holes.size ());
		    holes.emplace_back ();
		}

		const Piece& piece = m_pieces[at (i)];
		Hole& hole = holes[at (places[at (root)])];

		hole.pieces.push_back (i);

		for (const double y : { piece.top, piece.bottom }) {
		    const Knot left = knotOn (m_lines[at (piece.left)], y),
			       right = knotOn (m_lines[at (piece.right)], y);

		    hole.area += (piece.bottom - piece.top) * (right.x - left.x);
		    m_rows[y].push_back (left);
		    m_rows[y].push_back (right);
		}
	    }

	    return holes;
	}

	static void joinKnots (std::vector<Knot>& row) {
	    std::vector<Knot> joined;

	    std::ranges::stable_sort (row, {}, &Knot::x);

	    for (size_t first = 0; first < row.size ();) {
		size_t last = first + 1, best = first;

		for (; last < row.size () && !(row[last].x - row[first].x > Tiny); last++) {
		    if (row[last].z > row[best].z || (row[last].z == row[best].z && row[last].point >= 0)) {
			best = last;
		    }
		}

		Knot knot = row[best];

		for (; first < last; first++) {
		    const int side = row[first].side;

		    if (side >= 0 && std::fabs (row[first].z - knot.z) <= Tiny
			&& std::ranges::find (knot.splits, side) == knot.splits.end ()) {
			knot.splits.push_back (side);
		    }
		}

		joined.push_back (std::move (knot));
	    }

	    row = std::move (joined);
	}

	void addLevelSides () {
	    for (const int side : m_level) {
		if (const auto row = m_rows.find (point (side).y); row != m_rows.end ()) {
		    for (const int end : { side, nextSide (side) }) {
			const Point& place = point (end);

			row->second.push_back ({ place.x, place.y, place.z, m_surface.corners[at (end)] });
		    }
		}
	    }

	    for (auto& [y, row] : m_rows) {
		joinKnots (row);
	    }

	    for (const int side : m_level) {
		const auto row = m_rows.find (point (side).y);
		const Point &a = point (side), &b = point (nextSide (side));

		if (row == m_rows.end () || a.x == b.x) {
		    continue;
		}

		for (Knot& knot : row->second) {
		    if (knot.x >= std::min (a.x, b.x) + Tiny && knot.x <= std::max (a.x, b.x) - Tiny
			&& std::fabs ((b.z - a.z) * ((knot.x - a.x) / (b.x - a.x)) + a.z - knot.z) <= Tiny) {
			knot.splits.push_back (side);
		    }
		}
	    }
	}

	[[nodiscard]] std::vector<Knot*> knotsAcross (const Piece& piece, double y) {
	    const double from = m_lines[at (piece.left)].xAt (y) - Tiny, to = m_lines[at (piece.right)].xAt (y) + Tiny;
	    std::vector<Knot*> across;

	    for (Knot& knot : m_rows[y]) {
		if (knot.x >= from && knot.x <= to) {
		    across.push_back (&knot);
		}
	    }

	    return across;
	}

	void fill () {
	    std::vector<Hole> holes = collectHoles ();

	    if (holes.empty ()) {
		return;
	    }

	    addLevelSides ();
	    std::ranges::stable_sort (holes, std::greater<> {}, &Hole::area);

	    size_t splits = 0;

	    for (size_t i = 0; i < holes.size (); i++) {
		splits += fillHole (holes[i], static_cast<int> (i) + 1, splits);
	    }

	    splitFaces ();
	}

	size_t fillHole (const Hole& hole, int stamp, size_t before) {
	    std::vector<Knot*> corners, fresh;
	    size_t splits = 0;

	    const auto addFace = [&] (Knot* a, Knot* b, Knot* c) {
		if (m_inside > 0.0) {
		    std::swap (b, c);
		}

		for (Knot* knot : { a, b, c }) {
		    corners.push_back (knot);

		    if (knot->stamp != stamp) {
			knot->stamp = stamp;
			fresh.push_back (knot);
			splits += knot->splits.size ();
		    }
		}
	    };

	    for (const int index : hole.pieces) {
		const Piece& piece = m_pieces[at (index)];
		const std::vector<Knot*> top = knotsAcross (piece, piece.top),
					 bottom = knotsAcross (piece, piece.bottom);

		if (top.empty () || bottom.empty ()) {
		    return 0;
		}

		for (size_t i = 1; i < top.size (); i++) {
		    addFace (top[i - 1], bottom.front (), top[i]);
		}

		for (size_t i = 1; i < bottom.size (); i++) {
		    addFace (top.back (), bottom[i - 1], bottom[i]);
		}
	    }

	    if (corners.size () + 3 * (splits + before) + m_surface.corners.size () > 3 * MostFaces) {
		return 0;
	    }

	    for (Knot* knot : fresh) {
		if (knot->point < 0) {
		    knot->point = static_cast<int> (m_surface.points.size ());
		    m_surface.points.push_back ({ knot->x, knot->y, knot->z });
		}

		for (const int side : knot->splits) {
		    const int face = 3 * (side / 3);

		    m_splits[side].push_back (knot->point);

		    if (std::ranges::find (m_split, face) == m_split.end ()) {
			m_split.push_back (face);
		    }
		}
		knot->splits.clear ();
	    }

	    for (const Knot* knot : corners) {
		m_surface.corners.push_back (knot->point);
	    }

	    return splits;
	}

	void splitFaces () {
	    auto& corners = m_surface.corners;

	    for (auto& [side, points] : m_splits) {
		const Point from = point (side), to = point (nextSide (side));

		std::ranges::stable_sort (points, [&, x = to.x - from.x, y = to.y - from.y] (int one, int other) {
		    const Point &a = m_surface.points[at (one)], &b = m_surface.points[at (other)];

		    return (a.x - b.x) * x + (a.y - b.y) * y < 0.0;
		});
	    }

	    const auto addFace = [&corners] (int a, int b, int c) { corners.insert (corners.end (), { a, b, c }); };

	    for (const int face : m_split) {
		int side = face;

		while (!m_splits.contains (side)) {
		    side++;
		}

		const int second = nextSide (side), third = nextSide (second);
		const int a = corners[at (side)], b = corners[at (second)], c = corners[at (third)];
		const std::vector<int>& points = m_splits[side];
		int last = c;

		for (const int own : m_splits[third]) {
		    addFace (points.front (), last, own);
		    last = own;
		}

		corners[at (face)] = points.front ();
		corners[at (face) + 1] = last;
		corners[at (face) + 2] = a;

		for (size_t i = 1; i < points.size (); i++) {
		    addFace (points[i - 1], points[i], c);
		}

		last = b;

		for (const int own : m_splits[second]) {
		    addFace (points.back (), last, own);
		    last = own;
		}

		addFace (points.back (), last, c);
	    }
	}

	Surface& m_surface;
	const std::vector<int>& m_border;
	double m_inside = 0.0;
	std::vector<Line> m_lines;
	std::vector<int> m_level;
	std::map<double, std::vector<int>> m_events;
	std::vector<Piece> m_pieces;
	std::vector<Stretch> m_above, m_below;
	size_t m_first = 0;
	std::map<double, std::vector<Knot>> m_rows;
	std::map<int, std::vector<int>> m_splits;
	std::vector<int> m_split;
    };
}

Point Lens::place (const Point& sample) const {
    const double nearness = std::fmax (12.0, distance) / (sample.z / 255.0 + 1.0) / distance;

    return { (sample.x / FullScale * width - width * 0.5) * nearness + width * 0.5,
	     (height * 0.5 - sample.y / FullScale * height) * nearness + height * 0.5,
	     -distance * nearness + distance };
}

int SidePairs::match (uint32_t from, uint32_t to, int side) {
    const auto key = [] (uint32_t a, uint32_t b) { return static_cast<uint64_t> (a) << 32 | b; };

    if (const auto found = m_open.find (key (from, to)); found != m_open.end ()) {
	const int other = found->second;

	m_open.erase (found);
	return other;
    }

    m_open[key (to, from)] = side;
    return -1;
}

std::vector<int> neighbours (const std::vector<int>& corners) {
    std::vector<int> twins (corners.size (), -1);
    SidePairs pairs;

    for (int side = 0; side < static_cast<int> (corners.size ()); side++) {
	const int other = pairs.match (
	    static_cast<uint32_t> (corners[at (side)]), static_cast<uint32_t> (corners[at (nextSide (side))]), side
	);

	if (other >= 0) {
	    twins[at (side)] = other;
	    twins[at (other)] = side;
	}
    }

    return twins;
}

bool isSliver (const Surface& surface, int firstSide, double aspect) {
    const auto point
	= [&surface] (int side) -> const Point& { return surface.points[at (surface.corners[at (side)])]; };
    double longest = 0.0;
    int side = firstSide;

    for (int own = firstSide; own < firstSide + 3; own++) {
	const Point &from = point (own), &to = point (nextSide (own));
	const double y = to.y - from.y, x = (to.x - from.x) * aspect;
	const double length = y * y + x * x;

	if (length > longest) {
	    longest = length;
	    side = own;
	}
    }

    if (longest == 0.0) {
	return false;
    }

    const Point &a = point (side), &b = point (nextSide (side)), &c = point (lastSide (side));
    const double by = b.y - a.y, bx = (b.x - a.x) * aspect, cy = c.y - a.y, cx = (c.x - a.x) * aspect;
    const double area = std::fabs (cy * bx - cx * by);

    return area > 0.0 && std::sqrt (longest) * Reach >= area
	&& std::fabs (c.z - ((cy * by + cx * bx) / longest * (b.z - a.z) + a.z)) <= 4.0;
}

Surface groundOf (const Surface& surface, const Lens& lens, std::vector<bool>& touches) {
    std::vector<Point> places;
    std::vector<double> up;
    std::vector<bool> turned;

    places.reserve (surface.points.size ());
    for (const Point& point : surface.points) {
	places.push_back (lens.place (point));
    }

    for (size_t face = 0; face + 2 < surface.corners.size (); face += 3) {
	const Point& a = places[at (surface.corners[face])];
	const Point& b = places[at (surface.corners[face + 1])];
	const Point& c = places[at (surface.corners[face + 2])];
	const double bx = b.x - a.x, by = b.y - a.y, bz = b.z - a.z, cx = c.x - a.x, cy = c.y - a.y, cz = c.z - a.z;
	const double y = bz * cx - bx * cz, z = bx * cy - by * cx, x = by * cz - bz * cy;
	const double facing = y * (lens.height * 0.5 - a.y) + (lens.width * 0.5 - a.x) * x + (lens.distance - a.z) * z;

	turned.push_back (facing < 0.0);
	up.push_back (
	    facing == 0.0 ? std::numeric_limits<double>::quiet_NaN ()
			  : (facing < 0.0 ? -y : y) / std::sqrt (y * y + x * x + z * z)
	);
    }

    const std::vector<int> twins = neighbours (surface.corners);
    Selection selection (surface, twins, up, lens.aspect ());
    Surface made { surface.points, {} };

    selection.run ();
    touches.clear ();

    for (size_t face = 0; face < up.size (); face++) {
	if (selection.ground[face]) {
	    const size_t first = 3 * face, second = turned[face] ? 2 : 1;

	    for (const size_t corner : { first, first + second, first + 3 - second }) {
		made.corners.push_back (surface.corners[corner]);
	    }

	    touches.push_back (twins[first] >= 0 || twins[first + 1] >= 0 || twins[first + 2] >= 0);
	}
    }

    return made;
}

void weld (Surface& surface, double aspect) { Welding (surface, aspect).run (); }

void bridge (Surface& surface, double aspect) { Bridging (surface, aspect).run (); }

void tidy (Surface& surface, const std::vector<bool>& touches, const Lens& lens) {
    std::vector<int> twins = neighbours (surface.corners);

    Trimming (surface, twins, lens).run ();

    const size_t faces = surface.corners.size () / 3;
    std::vector<bool> seen (faces);

    for (size_t start = 0; start < faces; start++) {
	if (seen[start] || surface.corners[3 * start] < 0) {
	    continue;
	}

	std::vector<size_t> part { start };
	double area = 0.0;

	seen[start] = true;

	for (size_t i = 0; i < part.size (); i++) {
	    const size_t first = 3 * part[i];

	    area += std::fabs (turn (
		surface.points[at (surface.corners[first])], surface.points[at (surface.corners[first + 1])],
		surface.points[at (surface.corners[first + 2])]
	    ));

	    for (size_t side = first; side < first + 3; side++) {
		if (twins[side] >= 0 && !seen[at (twins[side] / 3)]) {
		    seen[at (twins[side] / 3)] = true;
		    part.push_back (at (twins[side] / 3));
		}
	    }
	}

	if (area < 42948362.25 || (part.size () == 1 && start < touches.size () && touches[start])) {
	    for (const size_t face : part) {
		surface.corners[3 * face] = -1;
	    }
	}
    }

    std::vector<int> kept, border;

    for (size_t face = 0; face < surface.corners.size (); face += 3) {
	for (size_t side = face; side < face + 3 && surface.corners[face] >= 0; side++) {
	    if (twins[side] < 0) {
		border.push_back (static_cast<int> (kept.size ()));
	    }
	    kept.push_back (surface.corners[side]);
	}
    }

    surface.corners = std::move (kept);
    Filling (surface, border).run ();
}
}
