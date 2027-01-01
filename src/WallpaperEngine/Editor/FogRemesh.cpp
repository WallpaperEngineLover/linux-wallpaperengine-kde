#include "FogSurface.h"
#include "SweepTriangulation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <optional>

namespace WallpaperEngine::Editor::FogSurface {
namespace {
    using Flat = std::array<double, 2>;

    size_t at (int index) { return static_cast<size_t> (index); }

    Point between (const Point& a, const Point& b, double t) {
	return { (b.x - a.x) * t + a.x, (b.y - a.y) * t + a.y, (b.z - a.z) * t + a.z };
    }

    double squaredDistance (const Point& a, const Point& b) {
	return (a.y - b.y) * (a.y - b.y) + (a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z);
    }

    double squaredDistance (const Point& point, const Point& a, const Point& b) {
	const Point line { b.x - a.x, b.y - a.y, b.z - a.z };
	const double length = line.y * line.y + line.x * line.x + line.z * line.z;
	double t = 0.0;

	if (length > 0.0) {
	    const double along = (point.y - a.y) * line.y + (point.x - a.x) * line.x + (point.z - a.z) * line.z;

	    t = std::clamp (along / length, 0.0, 1.0);
	}

	return squaredDistance (point, { a.x + line.x * t, a.y + line.y * t, a.z + line.z * t });
    }

    struct OnLine {
	double squared, t;
    };

    OnLine nearestOn (const Flat& point, const Flat& a, const Flat& b) {
	const double x = b[0] - a[0], y = b[1] - a[1], length = x * x + y * y;
	double t = 0.0;

	if (length > 0.0) {
	    t = std::clamp (((point[0] - a[0]) * x + (point[1] - a[1]) * y) / length, 0.0, 1.0);
	}

	const double offX = point[0] - (a[0] + x * t), offY = point[1] - (a[1] + y * t);

	return { offX * offX + offY * offY, t };
    }

    template <typename Corner> bool isInside (int count, const Corner& corner, double x, double y) {
	bool inside = false;

	for (int i = 0, last = count - 1; i < count; last = i++) {
	    const Flat a = corner (last), b = corner (i);

	    if ((a[1] > y) != (b[1] > y) && (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]) + a[0] > x) {
		inside = !inside;
	    }
	}

	return inside;
    }

    bool isSimple (const std::vector<Flat>& ring) {
	const int count = static_cast<int> (ring.size ());
	const auto corner = [&ring, count] (int i) -> const Flat& { return ring[at (i % count)]; };
	const auto low = [&corner] (int i) { return std::min (corner (i)[0], corner (i + 1)[0]); };
	const auto turn = [] (const Flat& a, const Flat& b, const Flat& c) {
	    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
	};
	std::vector<int> order (ring.size ());

	std::iota (order.begin (), order.end (), 0);
	std::ranges::sort (order, {}, low);

	for (size_t i = 0; i < order.size (); i++) {
	    const int own = order[i], next = (own + 1) % count;
	    const Flat &a = corner (own), &b = corner (next), &c = corner (next + 1);
	    const double x = b[0] - a[0], y = b[1] - a[1], nextX = c[0] - b[0], nextY = c[1] - b[1];

	    if (a == b || (x * nextY - y * nextX == 0.0 && y * nextY + x * nextX <= 0.0)) {
		return false;
	    }

	    for (size_t j = i + 1; j < order.size () && std::max (a[0], b[0]) >= low (order[j]); j++) {
		const int other = order[j];

		if (other == next || (other + 1) % count == own) {
		    continue;
		}

		const Flat &p = corner (other), &q = corner (other + 1);

		if (std::min (p[1], q[1]) <= std::max (a[1], b[1]) && std::min (a[1], b[1]) <= std::max (p[1], q[1])
		    && turn (a, b, q) * turn (a, b, p) <= 0.0 && turn (p, q, b) * turn (p, q, a) <= 0.0) {
		    return false;
		}
	    }
	}

	return true;
    }

    // 1803EF180: triangles over `samples`, whose first `ring` points are the outline, short in the scene (`places`)
    class Triangulation {
    public:
	Triangulation (const std::vector<Point>& places, int ring, const std::vector<Point>& samples) :
	    m_places (places), m_samples (samples), m_ring (ring) { }

	std::optional<std::vector<int>> run (int mostFaces) {
	    const int count = static_cast<int> (m_samples.size ());
	    const int faces = 2 * count - m_ring - 2;

	    if (m_places.size () != m_samples.size () || m_ring < 3 || m_ring > count || count > 0xffff
		|| faces > mostFaces || !coverRing ()) {
		return std::nullopt;
	    }

	    m_twins = neighbours (m_corners);
	    m_flips = faces << 6;

	    std::vector<bool> used (at (count));

	    for (const int corner : m_corners) {
		used[at (corner)] = true;
	    }

	    const auto wanted = static_cast<size_t> (3 * (std::ranges::count (used, true) - 2));

	    for (int round = 0; m_corners.size () < wanted; round++) {
		if (round == 32 || !splitAtCorners ()) {
		    return std::nullopt;
		}

		m_twins = neighbours (m_corners);
	    }

	    for (int side = 0; side < static_cast<int> (m_corners.size ()); side++) {
		if (m_twins[at (side)] > side) {
		    m_queue.push_back (side);
		}
	    }

	    flipSides ();

	    int face = 0;

	    for (int point = 0; point < count; point++) {
		if ((point >= m_ring || !used[at (point)]) && !insert (point, point < m_ring, face)) {
		    return std::nullopt;
		}
	    }

	    if (m_corners.size () != at (3 * faces) || !hasWholeRing ()) {
		return std::nullopt;
	    }

	    return std::move (m_corners);
	}

    private:
	static int turn (const Point& a, const Point& b, const Point& c) {
	    const double y = b.y - a.y, x = b.x - a.x;
	    const double area = (c.y - a.y) * x - (c.x - a.x) * y;
	    const double least = (std::fabs (y) + std::fabs (x)) * 0.00000001;

	    return area > least ? 1 : -least <= area ? 0 : -1;
	}

	[[nodiscard]] const Point& sample (int point) const { return m_samples[at (point)]; }
	[[nodiscard]] int corner (int side) const { return m_corners[at (side)]; }

	void addFace (int a, int b, int c) { m_corners.insert (m_corners.end (), { a, b, c }); }

	bool coverRing () {
	    std::vector<Flat> ring;
	    std::vector<int> names;

	    for (int i = 0; i < m_ring; i++) {
		const Point &last = sample ((i + m_ring - 1) % m_ring), &own = sample (i),
			    &next = sample ((i + 1) % m_ring);

		if (turn (last, next, own) != 0) {
		    ring.push_back ({ own.x, own.y });
		    names.push_back (i);
		}
	    }

	    std::vector<std::array<int, 3>> faces;

	    if (!sweepTriangulation (ring, { static_cast<int> (ring.size ()) }, faces)) {
		return false;
	    }

	    for (const auto& face : faces) {
		const int first = names[at (face[0])], second = names[at (face[1])], third = names[at (face[2])];
		const Point &a = sample (first), &b = sample (second), &c = sample (third);
		const double area = (c.y - a.y) * (b.x - a.x) - (b.y - a.y) * (c.x - a.x);

		if (area > 0.0) {
		    addFace (first, third, second);
		} else if (area != 0.0) {
		    addFace (first, second, third);
		}
	    }

	    return !m_corners.empty () && m_corners.size () <= at (3 * (m_ring - 2));
	}

	bool splitAtCorners () {
	    const int count = static_cast<int> (m_corners.size ());
	    std::vector<int> heads (m_samples.size (), -1), following (m_corners.size ());
	    std::vector<bool> done (m_corners.size () / 3);

	    for (int side = 0; side < count; side++) {
		if (m_twins[at (side)] < 0) {
		    int& head = heads[at (corner (nextSide (side)))];

		    following[at (side)] = head;
		    head = side;
		}
	    }

	    for (int side = 0; side < count; side++) {
		if (m_twins[at (side)] >= 0 || done[at (side / 3)]) {
		    continue;
		}

		const int to = corner (nextSide (side)), far = corner (lastSide (side));
		const Point &a = sample (corner (side)), &b = sample (to), &c = sample (far);

		for (int other = heads[at (corner (side))]; other >= 0; other = following[at (other)]) {
		    const int middle = corner (other);
		    const Point& d = sample (middle);

		    if (done[at (other / 3)] || !((d.y - b.y) * (d.y - a.y) + (d.x - b.x) * (d.x - a.x) < 0.0)
			|| turn (a, b, d) != 0 || !((d.x - a.x) * (c.y - a.y) - (d.y - a.y) * (c.x - a.x) < 0.0)
			|| !((b.x - d.x) * (c.y - d.y) - (b.y - d.y) * (c.x - d.x) < 0.0)) {
			continue;
		    }

		    m_corners[at (nextSide (side))] = middle;
		    addFace (middle, to, far);
		    done[at (side / 3)] = true;
		    break;
		}
	    }

	    return static_cast<int> (m_corners.size ()) > count;
	}

	void set (int side, int point, int twin) {
	    m_corners[at (side)] = point;
	    m_twins[at (side)] = twin;

	    if (twin >= 0) {
		m_twins[at (twin)] = side;
	    }
	}

	// 1803EE720: two faces get their other diagonal when that one is shorter
	void flipSides () {
	    while (!m_queue.empty () && m_flips > 0) {
		const int side = m_queue.back (), other = m_twins[at (side)];

		m_queue.pop_back ();

		if (other < 0) {
		    continue;
		}

		const int from = corner (side), to = corner (other);
		const int far = corner (lastSide (side)), beyond = corner (lastSide (other));

		if (!(squaredDistance (m_places[at (beyond)], m_places[at (far)])
		      < squaredDistance (m_places[at (to)], m_places[at (from)]) * 0.999999999999)
		    || turn (sample (far), sample (from), sample (beyond)) >= 0
		    || turn (sample (far), sample (beyond), sample (to)) >= 0) {
		    continue;
		}

		const int first = 3 * (side / 3), second = 3 * (other / 3);
		const int afterSide = m_twins[at (nextSide (side))], beforeSide = m_twins[at (lastSide (side))];
		const int afterOther = m_twins[at (nextSide (other))], beforeOther = m_twins[at (lastSide (other))];

		set (first, far, beforeSide);
		set (first + 1, from, afterOther);
		set (first + 2, beyond, second);
		set (second, far, first + 2);
		set (second + 1, beyond, beforeOther);
		set (second + 2, to, afterSide);
		m_queue.insert (m_queue.end (), { first, first + 1, second + 1, second + 2 });
		m_flips--;
	    }

	    m_queue.clear ();
	}

	[[nodiscard]] int sideOf (int side, int point) const {
	    return turn (sample (corner (side)), sample (corner (nextSide (side))), sample (point));
	}

	// 1803EEB10: walks towards the point from the face it was in last
	[[nodiscard]] int faceAt (int point, int face) const {
	    for (int step = 0; step < 64; step++) {
		int side = face;

		while (side < face + 3 && sideOf (side, point) <= 0) {
		    side++;
		}

		if (side == face + 3) {
		    return face;
		}

		if (m_twins[at (side)] < 0) {
		    break;
		}

		face = 3 * (m_twins[at (side)] / 3);
	    }

	    for (face = 0; face < static_cast<int> (m_corners.size ()); face += 3) {
		if (sideOf (face, point) <= 0 && sideOf (face + 1, point) <= 0 && sideOf (face + 2, point) <= 0) {
		    return face;
		}
	    }

	    return -1;
	}

	bool insert (int point, bool onRing, int& face) {
	    face = faceAt (point, face);

	    if (face < 0) {
		return false;
	    }

	    const int added = static_cast<int> (m_corners.size ());
	    std::vector<int> around { face, face + 1, face + 2 }, faces { face, added, added + 3 };

	    for (int side = face; side < face + 3; side++) {
		if (sideOf (side, point) != 0) {
		    continue;
		}

		const int other = m_twins[at (side)];

		around = { nextSide (side), lastSide (side) };
		faces = { face, added };

		if (other >= 0) {
		    around.insert (around.end (), { nextSide (other), lastSide (other) });
		    faces = { face, 3 * (other / 3), added, added + 3 };
		}
		break;
	    }

	    const size_t count = around.size ();

	    if (onRing != (count == 2)) {
		return false;
	    }

	    struct Side {
		int from, to, twin;
	    };

	    std::vector<Side> sides;
	    const Point& own = sample (point);

	    for (const int side : around) {
		const Side made { corner (side), corner (nextSide (side)), m_twins[at (side)] };
		const Point &a = sample (made.from), &b = sample (made.to);

		if ((b.x - a.x) * (own.y - a.y) - (b.y - a.y) * (own.x - a.x) >= 0.0) {
		    return false;
		}
		sides.push_back (made);
	    }

	    m_corners.resize (at (added + (onRing ? 3 : 6)));
	    m_twins.resize (m_corners.size ());

	    for (size_t i = 0; i < count; i++) {
		const int next = onRing && i + 1 == count ? -1 : faces[(i + 1) % count] + 2;
		const int last = onRing && i == 0 ? -1 : faces[(i + count - 1) % count] + 1;

		set (faces[i], sides[i].from, sides[i].twin);
		set (faces[i] + 1, sides[i].to, next);
		set (faces[i] + 2, point, last);
		m_queue.push_back (faces[i]);
	    }

	    flipSides ();
	    return true;
	}

	[[nodiscard]] bool hasWholeRing () const {
	    std::vector<bool> seen (at (m_ring));

	    for (int side = 0; side < static_cast<int> (m_corners.size ()); side++) {
		if (m_twins[at (side)] >= 0) {
		    continue;
		}

		const auto [low, high] = std::minmax ({ corner (side), corner (nextSide (side)) });

		if (high >= m_ring || (high - low != 1 && high - low != m_ring - 1)) {
		    return false;
		}

		const int place = high - low == 1 ? low : m_ring - 1;

		if (seen[at (place)]) {
		    return false;
		}
		seen[at (place)] = true;
	    }

	    return std::ranges::find (seen, false) == seen.end ();
	}

	const std::vector<Point>& m_places;
	const std::vector<Point>& m_samples;
	int m_ring;
	int m_flips = 0;
	std::vector<int> m_corners;
	std::vector<int> m_twins;
	std::vector<int> m_queue;
    };

    class Patch {
    public:
	Patch (
	    const Surface& surface, const Lens& lens, const std::vector<int>& faces, const std::vector<bool>& shared,
	    const std::vector<Flat>& centres
	) : m_lens (lens) {
	    std::vector<int> locals (surface.points.size (), -1);

	    for (const int face : faces) {
		for (int side = 3 * face; side < 3 * face + 3; side++) {
		    const int point = surface.corners[at (side)];
		    int& local = locals[at (point)];

		    if (local < 0) {
			local = static_cast<int> (m_names.size ());
			m_names.push_back (point);
			m_samples.push_back (surface.points[at (point)]);
			m_places.push_back (lens.place (m_samples.back ()));
			m_shared.push_back (shared[at (point)]);
		    }
		    m_corners.push_back (local);
		}
	    }

	    if (!flatten () || !findOutline (centres)) {
		m_area = 0.0;
	    }
	}

	[[nodiscard]] double area () const { return m_area; }

	// 1803EFA60: the corners of the new faces, nothing when they do not come out right
	std::vector<int> remesh (double spacing, int mostFaces, std::vector<Point>& points) const {
	    double size = std::min (std::max (spacing * 0.7, m_meanSide), spacing * 1.3);

	    for (int attempt = 0; attempt < 3; attempt++, size *= 1.4) {
		Net net;

		if (!layOutline (net, size, mostFaces) || !layInside (net, size, mostFaces)) {
		    continue;
		}

		auto corners = Triangulation (net.places, net.ring, net.samples).run (mostFaces);

		if (!corners) {
		    continue;
		}

		for (size_t i = 0; i < net.names.size (); i++) {
		    if (net.names[i] < 0) {
			net.names[i] = static_cast<int> (points.size ());
			points.push_back (net.samples[i]);
		    }
		}

		for (int& corner : *corners) {
		    corner = net.names[at (corner)];
		}

		return std::move (*corners);
	    }

	    return {};
	}

    private:
	struct Net {
	    std::vector<Flat> flat;
	    std::vector<Point> places;
	    std::vector<Point> samples;
	    std::vector<int> names;
	    int ring = 0;
	};

	bool collectRings (std::vector<std::vector<int>>& rings) const {
	    const std::vector<int> twins = neighbours (m_corners);
	    std::vector<bool> seen (m_corners.size ());

	    for (int start = 0; start < static_cast<int> (m_corners.size ()); start++) {
		if (twins[at (start)] >= 0 || seen[at (start)]) {
		    continue;
		}

		std::map<Flat, size_t> places;
		std::vector<int> ring;
		const auto placeOf
		    = [this] (int point) { return Flat { m_samples[at (point)].x, m_samples[at (point)].y }; };

		for (int side = start;;) {
		    const int point = m_corners[at (side)];

		    if (const auto [found, added] = places.try_emplace (placeOf (point), ring.size ()); added) {
			ring.push_back (point);
		    } else {
			const size_t first = found->second;

			if (std::fabs (m_samples[at (ring[first])].z - m_samples[at (point)].z) > 0.000001) {
			    return false;
			}

			if (ring.size () - first >= 3) {
			    rings.emplace_back (ring.begin () + static_cast<ptrdiff_t> (first), ring.end ());
			}

			while (ring.size () > first + 1) {
			    places.erase (placeOf (ring.back ()));
			    ring.pop_back ();
			}
		    }

		    if (seen[at (side)]) {
			break;
		    }

		    seen[at (side)] = true;
		    side = nextSide (side);

		    while (twins[at (side)] >= 0) {
			side = nextSide (twins[at (side)]);
		    }
		}
	    }

	    return !rings.empty ();
	}

	[[nodiscard]] bool isInRing (const std::vector<int>& ring, double x, double y) const {
	    return isInside (
		static_cast<int> (ring.size ()),
		[&] (int i) {
		    const Point& corner = m_samples[at (ring[at (i)])];

		    return Flat { corner.x, corner.y };
		},
		x, y
	    );
	}

	// 1803E9B20: the biggest ring is the outline, holes that belong to nothing else are filled
	bool findOutline (const std::vector<Flat>& centres) {
	    std::vector<std::vector<int>> rings;

	    if (!collectRings (rings)) {
		return false;
	    }

	    std::vector<double> areas;
	    size_t biggest = 0;

	    for (const auto& ring : rings) {
		const Point& first = m_samples[at (ring[0])];
		double area = 0.0;

		for (size_t i = 0; i < ring.size (); i++) {
		    const Point &a = m_samples[at (ring[i])], &b = m_samples[at (ring[(i + 1) % ring.size ()])];

		    area = area + (b.y - first.y) * (a.x - first.x) - (a.y - first.y) * (b.x - first.x);
		}

		areas.push_back (area);
		biggest = std::fabs (area) > std::fabs (areas[biggest]) ? areas.size () - 1 : biggest;
	    }

	    m_outline = rings[biggest];

	    if (areas[biggest] > 0.0) {
		std::ranges::reverse (m_outline);
	    }

	    std::vector<Flat> ring;
	    double length = 0.0;

	    for (size_t i = 0; i < m_outline.size (); i++) {
		const Point& sample = m_samples[at (m_outline[i])];

		ring.push_back ({ sample.x, sample.y });
		length += std::sqrt (
		    squaredDistance (m_places[at (m_outline[i])], m_places[at (m_outline[(i + 1) % m_outline.size ()])])
		);
	    }

	    if (!isSimple (ring)) {
		return false;
	    }

	    m_meanSide = length / static_cast<double> (m_outline.size ());

	    for (size_t i = 0; i < rings.size (); i++) {
		if (i == biggest) {
		    continue;
		}

		const Point& first = m_samples[at (rings[i][0])];

		if (areas[i] > 0.0 && isInRing (m_outline, first.x, first.y)) {
		    if (!fillHole (rings[i], centres)) {
			return false;
		    }
		} else if (std::fabs (areas[i]) * m_lens.width * m_lens.height > 8589672450.0) {
		    return false;
		}
	    }

	    return true;
	}

	bool fillHole (std::vector<int>& ring, const std::vector<Flat>& centres) {
	    if (std::ranges::all_of (ring, [this] (int point) { return m_shared[at (point)]; })
		|| (centres.size () > 1 && std::ranges::any_of (centres, [&] (const Flat& centre) {
			return isInRing (ring, centre[0], centre[1]);
		    }))) {
		return false;
	    }

	    std::ranges::reverse (ring);

	    std::vector<Point> places, samples;

	    for (const int point : ring) {
		places.push_back (m_places[at (point)]);
		samples.push_back (m_samples[at (point)]);
	    }

	    const int count = static_cast<int> (ring.size ());
	    const auto corners = Triangulation (places, count, samples).run (count - 2);

	    if (!corners) {
		return false;
	    }

	    for (const int corner : *corners) {
		m_corners.push_back (ring[at (corner)]);
	    }

	    return true;
	}

	// 1803E9060
	bool flatten () {
	    Point sum, centre;
	    double weight = 0.0;

	    const auto normal = [this] (size_t face) {
		const Point& a = m_places[at (m_corners[face])];
		const Point& b = m_places[at (m_corners[face + 1])];
		const Point& c = m_places[at (m_corners[face + 2])];
		const double bx = b.x - a.x, by = b.y - a.y, bz = b.z - a.z;
		const double cx = c.x - a.x, cy = c.y - a.y, cz = c.z - a.z;

		return Point { by * cz - bz * cy, bz * cx - bx * cz, bx * cy - by * cx };
	    };

	    for (size_t face = 0; face < m_corners.size (); face += 3) {
		const Point own = normal (face);
		const double length = std::sqrt (own.y * own.y + own.x * own.x + own.z * own.z);

		if (length * 0.25 > own.y || length == 0.0) {
		    continue;
		}

		const Point& a = m_places[at (m_corners[face])];
		const Point& b = m_places[at (m_corners[face + 1])];
		const Point& c = m_places[at (m_corners[face + 2])];

		sum = { sum.x + own.x, sum.y + own.y, sum.z + own.z };
		weight += length;
		centre.x += (b.x + a.x + c.x) * length;
		centre.y += (b.y + a.y + c.y) * length;
		centre.z += (b.z + a.z + c.z) * length;
	    }

	    if (weight <= 0.0 || std::isinf (weight)) {
		return false;
	    }

	    const double unit = 1.0 / std::sqrt (sum.y * sum.y + sum.x * sum.x + sum.z * sum.z);

	    m_normal = { unit * sum.x, unit * sum.y, unit * sum.z };
	    m_centre = { centre.x / (weight * 3.0), centre.y / (weight * 3.0), centre.z / (weight * 3.0) };

	    const bool sideways = std::fabs (m_normal.x) >= 0.9;
	    const double helpX = sideways ? 0.0 : 1.0, helpZ = sideways ? 1.0 : 0.0;
	    const double along = m_normal.y * 0.0 + m_normal.x * helpX + m_normal.z * helpZ;
	    const Point right { helpX - along * m_normal.x, 0.0 - m_normal.y * along, helpZ - m_normal.z * along };
	    const double shrink = 1.0 / std::sqrt (right.y * right.y + right.x * right.x + right.z * right.z);

	    m_right = { shrink * right.x, shrink * right.y, shrink * right.z };
	    m_up = { m_normal.y * m_right.z - m_normal.z * m_right.y, m_normal.z * m_right.x - m_right.z * m_normal.x,
		     m_right.y * m_normal.x - m_normal.y * m_right.x };

	    for (const Point& place : m_places) {
		const Point off { place.x - m_centre.x, place.y - m_centre.y, place.z - m_centre.z };
		const auto dot
		    = [&off] (const Point& axis) { return off.y * axis.y + off.x * axis.x + off.z * axis.z; };

		m_flat.push_back ({ dot (m_right), dot (m_up) });
		m_heights.push_back (dot (m_normal));
	    }

	    m_low = m_high = m_flat[0];

	    for (const Flat& flat : m_flat) {
		for (const size_t axis : { 0, 1 }) {
		    m_low[axis] = std::min (m_low[axis], flat[axis]);
		    m_high[axis] = std::max (m_high[axis], flat[axis]);
		}
	    }

	    m_fixed.resize (m_flat.size ());

	    for (size_t face = 0; face < m_corners.size (); face += 3) {
		const Flat& a = m_flat[at (m_corners[face])];
		const Flat& b = m_flat[at (m_corners[face + 1])];
		const Flat& c = m_flat[at (m_corners[face + 2])];
		const double area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
		const Point own = normal (face);

		m_area += std::fabs (area) * 0.5;

		if (std::sqrt (own.y * own.y + own.x * own.x + own.z * own.z) * 0.00000001 >= area) {
		    for (size_t corner = face; corner < face + 3; corner++) {
			m_fixed[at (m_corners[corner])] = true;
		    }
		}
	    }

	    return m_area > 0.0;
	}

	[[nodiscard]] int outlinePoint (int index) const { return m_outline[at (index) % m_outline.size ()]; }

	// the corners that the outline keeps: where it bends, and what other patches use
	[[nodiscard]] std::vector<int> outlineCorners (double size) const {
	    const int count = static_cast<int> (m_outline.size ());
	    std::vector<int> corners { 0 };
	    double longest = 0.0;
	    int farthest = 0;

	    for (int i = 0; i < count; i++) {
		const int point = m_outline[at (i)];
		const Flat &own = m_flat[at (point)], &first = m_flat[at (m_outline[0])];
		const double y = own[1] - first[1], x = own[0] - first[0], length = y * y + x * x;

		if (length > longest) {
		    longest = length;
		    farthest = i;
		}

		if (i > 0 && (m_shared[at (point)] || m_fixed[at (point)])) {
		    corners.push_back (i);
		}
	    }

	    corners.insert (corners.end (), { farthest, count });
	    std::ranges::sort (corners);
	    corners.erase (std::ranges::unique (corners).begin (), corners.end ());

	    std::vector<std::array<int, 2>> open;
	    const auto onScreen = [this] (int index) {
		const Point& sample = m_samples[at (outlinePoint (index))];

		return Flat { m_lens.width / FullScale * sample.x, m_lens.height / FullScale * sample.y };
	    };

	    for (size_t i = 1; i < corners.size (); i++) {
		open.push_back ({ corners[i - 1], corners[i] });
	    }

	    while (!open.empty ()) {
		const auto [from, to] = open.back ();
		const int a = outlinePoint (from), b = outlinePoint (to);
		const double low = m_heights[at (a)], rise = m_heights[at (b)] - low;
		double most = 1.0;
		int best = -1;

		open.pop_back ();

		for (int i = from + 1; i < to; i++) {
		    const int point = outlinePoint (i);
		    const OnLine screen = nearestOn (onScreen (i), onScreen (from), onScreen (to));
		    const OnLine flat = nearestOn (m_flat[at (point)], m_flat[at (a)], m_flat[at (b)]);
		    const double height = m_heights[at (point)] - (rise * flat.t + low);
		    const double off = std::fmax (
			(height * height + flat.squared) / (size * 0.04000000000000001 * size), screen.squared * 0.25
		    );

		    if (off > most) {
			most = off;
			best = i;
		    }
		}

		if (best >= 0) {
		    corners.push_back (best);
		    open.push_back ({ from, best });
		    open.push_back ({ best, to });
		}
	    }

	    std::ranges::sort (corners);
	    return corners;
	}

	// 1803EADD0: the outline with sides of about `size`
	bool layOutline (Net& net, double size, int mostFaces) const {
	    const int count = static_cast<int> (m_outline.size ());

	    if (count == 0 || !(size > 0.0) || std::isinf (size) || mostFaces <= 0) {
		return false;
	    }

	    std::vector<double> lengths { 0.0 };

	    for (int i = 0; i < count; i++) {
		lengths.push_back (
		    std::sqrt (squaredDistance (m_places[at (outlinePoint (i + 1))], m_places[at (outlinePoint (i))]))
		    + lengths.back ()
		);
	    }

	    const std::vector<int> corners = outlineCorners (size);

	    for (size_t i = 1; i < corners.size (); i++) {
		const int from = corners[i - 1], to = corners[i];
		const double length = lengths[at (to)] - lengths[at (from)];
		int parts = 1;

		if (to != from + 1 || !m_shared[at (outlinePoint (from))] || !m_shared[at (outlinePoint (to))]) {
		    if (length / size > mostFaces + 2.0) {
			return false;
		    }

		    if (length / size > 1.3) {
			parts = std::max (2, static_cast<int> (std::round (length / size)));
		    }
		}

		if (parts + static_cast<int> (net.flat.size ()) > mostFaces + 2) {
		    return false;
		}

		for (int part = 0; part < parts; part++) {
		    const double goal = static_cast<double> (part) / parts * length + lengths[at (from)];

		    int side = from;

		    while (side + 1 < to && !(goal < lengths[at (side + 1)])) {
			side++;
		    }

		    const int a = outlinePoint (side), b = outlinePoint (side + 1);
		    const double t = (goal - lengths[at (side)]) / (lengths[at (side + 1)] - lengths[at (side)]);
		    const Flat &flatA = m_flat[at (a)], &flatB = m_flat[at (b)];
		    const Point &farA = m_places[at (a)], &farB = m_places[at (b)];

		    net.flat.push_back ({ flatA[0] + (flatB[0] - flatA[0]) * t, flatA[1] + (flatB[1] - flatA[1]) * t });
		    net.places.push_back (between (farA, farB, t));
		    net.names.push_back (t == 0.0 ? m_names[at (a)] : -1);
		    net.samples.push_back (between (
			m_samples[at (a)], m_samples[at (b)],
			(m_lens.distance - farB.z) * t / (m_lens.distance - net.places.back ().z)
		    ));
		}
	    }

	    net.ring = static_cast<int> (net.flat.size ());
	    return net.ring >= 3;
	}

	// 1803ED110: a point inside the outline that keeps its distance to the others
	class Placing {
	public:
	    Placing (const Patch& patch, Net& net, double size, int mostFaces) :
		m_patch (patch), m_net (net), m_size (size), m_mostFaces (mostFaces),
		m_rows (at (std::min (net.ring, 128))) {
		const Lens& lens = patch.m_lens;
		const auto count = static_cast<double> (m_rows.size ());
		const double margin = std::fmin (
		    (lens.distance / lens.height + 0.5)
			* (size * 0.5 * FullScale / (std::fmax (12.0, lens.distance) * 0.5)),
		    FullScale
		);

		for (int i = 0; i < net.ring; i++) {
		    const double a = net.samples[at (i)].y, b = net.samples[at ((i + 1) % net.ring)].y;
		    const size_t last = row (count * (margin + std::max (a, b)) / FullScale);

		    for (size_t own = row (count * (std::min (a, b) - margin) / FullScale); own <= last; own++) {
			m_rows[own].push_back (i);
		    }

		    m_cells[cellOf (net.flat[at (i)])].push_back (i);
		}
	    }

	    bool add (const Flat& flat, const Point& place, int name, double least) {
		const Point sample = name < 0 ? m_patch.sampleAt (place) : m_patch.m_samples[at (name)];

		if (!isFree (sample, place, least * least)) {
		    return true;
		}

		const auto [column, line] = cellOf (flat);
		const double same = m_size * 0.000000000001 * m_size;

		for (int down = line - 1; down <= line + 1; down++) {
		    for (int right = column - 1; right <= column + 1; right++) {
			const auto cell = m_cells.find ({ right, down });

			if (cell == m_cells.end ()) {
			    continue;
			}

			for (const int other : cell->second) {
			    const Flat& near = m_net.flat[at (other)];
			    const double off
				= (near[1] - flat[1]) * (near[1] - flat[1]) + (near[0] - flat[0]) * (near[0] - flat[0]);

			    if (squaredDistance (m_net.places[at (other)], place)
				< (same <= off ? least * least : same)) {
				return true;
			    }
			}
		    }
		}

		const int count = static_cast<int> (m_net.flat.size ());

		if (2 * count - m_net.ring > m_mostFaces) {
		    return false;
		}

		m_cells[{ column, line }].push_back (count);
		m_net.flat.push_back (flat);
		m_net.places.push_back (place);
		m_net.samples.push_back (sample);
		m_net.names.push_back (name < 0 ? -1 : m_patch.m_names[at (name)]);
		return true;
	    }

	private:
	    [[nodiscard]] size_t row (double value) const {
		return at (std::clamp (static_cast<int> (value), 0, static_cast<int> (m_rows.size ()) - 1));
	    }

	    [[nodiscard]] std::pair<int, int> cellOf (const Flat& flat) const {
		return { static_cast<int> (std::floor ((flat[0] - m_patch.m_low[0]) / m_size)),
			 static_cast<int> (std::floor ((flat[1] - m_patch.m_low[1]) / m_size)) };
	    }

	    [[nodiscard]] bool isFree (const Point& sample, const Point& place, double least) const {
		const auto rows = static_cast<double> (m_rows.size ());
		bool inside = false;

		for (const int side : m_rows[row (rows * sample.y / FullScale)]) {
		    const int end = (side + 1) % m_net.ring;
		    const Point &a = m_net.samples[at (side)], &b = m_net.samples[at (end)];
		    const double y = sample.y - a.y, dy = b.y - a.y, dx = b.x - a.x;

		    if ((a.y > sample.y) != (b.y > sample.y) && y * dx / dy + a.x > sample.x) {
			inside = !inside;
		    }

		    if (nearestOn ({ sample.x, sample.y }, { a.x, a.y }, { b.x, b.y }).squared < 0.0000000001
			|| least > squaredDistance (place, m_net.places[at (side)], m_net.places[at (end)])) {
			return false;
		    }
		}

		return inside;
	    }

	    const Patch& m_patch;
	    Net& m_net;
	    double m_size;
	    int m_mostFaces;
	    std::vector<std::vector<int>> m_rows;
	    std::map<std::pair<int, int>, std::vector<int>> m_cells;
	};

	[[nodiscard]] Point sampleAt (const Point& place) const {
	    const double off = place.z - m_lens.distance, nearness = -m_lens.distance / off;
	    const double x = (place.x - m_lens.width * 0.5) * nearness / m_lens.width;
	    const double y = (place.y - m_lens.height * 0.5) * nearness / m_lens.height;
	    const double z = (-std::fmax (12.0, m_lens.distance) / off - 1.0) * 255.0;

	    return { std::clamp ((x + 0.5) * FullScale, 0.0, FullScale),
		     std::clamp ((0.5 - y) * FullScale, 0.0, FullScale), std::clamp (z, 0.0, 255.0) };
	}

	// 1803EC080: fixed points, then rows of even triangles over every face
	bool layInside (Net& net, double size, int mostFaces) const {
	    std::vector<Flat> ring;

	    ring.reserve (net.samples.size ());
	    for (const Point& sample : net.samples) {
		ring.push_back ({ sample.x, sample.y });
	    }

	    const int most = ((mostFaces + static_cast<int> (m_corners.size () / 3)) << 8) + 256;
	    const double rowHeight = std::sqrt (0.75) * size;

	    if (!isSimple (ring) || !((m_high[0] - m_low[0]) / size < most)
		|| !((m_high[1] - m_low[1]) / rowHeight < most)) {
		return false;
	    }

	    Placing placing (*this, net, size, mostFaces);

	    for (int point = 0; point < static_cast<int> (m_flat.size ()); point++) {
		if (m_fixed[at (point)] && !placing.add (m_flat[at (point)], m_places[at (point)], point, size * 0.2)) {
		    return false;
		}
	    }

	    int tries = 0;

	    for (size_t face = 0; face < m_corners.size (); face += 3) {
		if (!layFace (placing, face, size, rowHeight, most, tries)) {
		    return false;
		}
	    }

	    return true;
	}

	bool layFace (Placing& placing, size_t face, double size, double rowHeight, int most, int& tries) const {
	    const std::array corners { at (m_corners[face]), at (m_corners[face + 1]), at (m_corners[face + 2]) };
	    const Flat &a = m_flat[corners[0]], &b = m_flat[corners[1]], &c = m_flat[corners[2]];
	    const double bu = b[0] - a[0], bv = b[1] - a[1], cu = c[0] - a[0], cv = c[1] - a[1];
	    const double area = cv * bu - cu * bv;

	    if (!(size * 0.00000000000001 * size <= std::fabs (area))) {
		return true;
	    }

	    const auto [low, high] = std::minmax ({ a[1], b[1], c[1] });
	    const int first = static_cast<int> (std::ceil ((low - m_low[1]) / rowHeight - 0.5));
	    const int last = static_cast<int> (std::floor ((high - m_low[1]) / rowHeight - 0.5));

	    tries += std::max (0, last - first + 1);

	    if (tries > most) {
		return false;
	    }

	    for (int row = first; row <= last; row++) {
		const double v = (row + 0.5) * rowHeight + m_low[1];
		double from = std::numeric_limits<double>::max (), to = -from;

		for (size_t i = 0; i < 3; i++) {
		    const Flat &p = m_flat[corners[i]], &q = m_flat[corners[(i + 1) % 3]];

		    if (p[1] != q[1] && std::min (p[1], q[1]) <= v && v <= std::max (p[1], q[1])) {
			const double u = (v - p[1]) * (q[0] - p[0]) / (q[1] - p[1]) + p[0];

			from = std::fmin (u, from);
			to = std::fmax (u, to);
		    }
		}

		if (!(from <= to)) {
		    continue;
		}

		const double shift = (row % 2) * 0.5 * size + m_low[0];
		const int start = static_cast<int> (std::ceil ((from - shift) / size - 0.0000000001));
		const int end = static_cast<int> (std::floor ((to - shift) / size + 0.0000000001));

		tries += std::max (0, end - start + 1);

		if (tries > most) {
		    return false;
		}

		for (int column = start; column <= end; column++) {
		    const double u = column * size + shift, down = v - a[1];
		    const double second = ((u - a[0]) * cv - down * cu) / area;
		    const double third = (down * bu - (u - a[0]) * bv) / area;

		    if (!(second >= -0.000000001 && third >= -0.000000001 && third + second <= 1.000000001)) {
			continue;
		    }

		    const double base = m_heights[corners[0]];
		    const double height
			= (m_heights[corners[1]] - base) * second + base + (m_heights[corners[2]] - base) * third;
		    const Point place { u * m_right.x + m_centre.x + v * m_up.x + height * m_normal.x,
					u * m_right.y + m_centre.y + v * m_up.y + height * m_normal.y,
					u * m_right.z + m_centre.z + v * m_up.z + height * m_normal.z };

		    if (!placing.add ({ u, v }, place, -1, size * 0.5)) {
			return false;
		    }
		}
	    }

	    return true;
	}

	const Lens& m_lens;
	std::vector<int> m_names;
	std::vector<Point> m_samples;
	std::vector<Point> m_places;
	std::vector<bool> m_shared;
	std::vector<int> m_corners;
	std::vector<int> m_outline;
	double m_meanSide = 0.0;
	double m_area = 0.0;
	Point m_normal, m_centre, m_right, m_up;
	std::vector<Flat> m_flat;
	std::vector<double> m_heights;
	Flat m_low {}, m_high {};
	std::vector<bool> m_fixed;
    };

    std::vector<std::vector<int>> partsOf (const std::vector<int>& corners) {
	const std::vector<int> twins = neighbours (corners);
	std::vector<bool> seen (corners.size () / 3);
	std::vector<std::vector<int>> parts;

	for (int start = 0; start < static_cast<int> (seen.size ()); start++) {
	    if (seen[at (start)]) {
		continue;
	    }

	    std::vector<int> part { start };

	    seen[at (start)] = true;

	    for (size_t i = 0; i < part.size (); i++) {
		for (int side = 3 * part[i]; side < 3 * part[i] + 3; side++) {
		    const int other = twins[at (side)] < 0 ? -1 : twins[at (side)] / 3;

		    if (other >= 0 && !seen[at (other)]) {
			seen[at (other)] = true;
			part.push_back (other);
		    }
		}
	    }

	    parts.push_back (std::move (part));
	}

	return parts;
    }
}

void remesh (Surface& surface, const Lens& lens) {
    const int faces = static_cast<int> (surface.corners.size () / 3);

    if (faces == 0) {
	return;
    }

    const std::vector<std::vector<int>> parts = partsOf (surface.corners);
    std::vector<int> owners (surface.points.size (), -1);
    std::vector<bool> shared (surface.points.size ());
    std::vector<Flat> centres;

    for (int part = 0; part < static_cast<int> (parts.size ()); part++) {
	for (const int face : parts[at (part)]) {
	    for (int side = 3 * face; side < 3 * face + 3; side++) {
		int& owner = owners[at (surface.corners[at (side)])];

		if (owner >= 0 && owner != part) {
		    shared[at (surface.corners[at (side)])] = true;
		}
		owner = part;
	    }
	}

	const size_t first = at (3 * parts[at (part)][0]);
	const Point& a = surface.points[at (surface.corners[first])];
	const Point& b = surface.points[at (surface.corners[first + 1])];
	const Point& c = surface.points[at (surface.corners[first + 2])];

	centres.push_back ({ (b.x + a.x + c.x) / 3.0, (b.y + a.y + c.y) / 3.0 });
    }

    std::vector<Patch> patches;
    double area = 0.0;

    for (const auto& part : parts) {
	area += patches.emplace_back (surface, lens, part, shared, centres).area ();
    }

    if (!(area > 0.0)) {
	return;
    }

    const double evenly = std::sqrt (3.0) * 0.25;
    const double spacing = std::fmax (
	std::min (std::sqrt (area / (faces * evenly)), lens.height / 40.0),
	std::sqrt (area / (evenly * 0.75 * MostFaces))
    );
    int budget = MostFaces - faces;
    std::vector<int> corners;

    for (size_t i = 0; i < parts.size (); i++) {
	const int own = static_cast<int> (parts[i].size ());
	const double size = patches[i].area ();
	std::vector<int> made;

	if (size > 0.0) {
	    const double left = std::fmax (area, size);

	    area -= size;
	    made = patches[i].remesh (spacing, own + static_cast<int> (size / left * budget), surface.points);
	}

	if (made.empty ()) {
	    for (const int face : parts[i]) {
		const auto first = surface.corners.begin () + 3 * face;

		corners.insert (corners.end (), first, first + 3);
	    }
	} else {
	    corners.insert (corners.end (), made.begin (), made.end ());
	    budget += own - static_cast<int> (made.size () / 3);
	}
    }

    surface.corners = std::move (corners);
}
}
