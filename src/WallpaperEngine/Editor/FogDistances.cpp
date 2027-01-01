#include "FogSurface.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace WallpaperEngine::Editor::FogSurface {
namespace {
    constexpr float Unreached = std::numeric_limits<float>::max ();
    constexpr int Open = -1;
    constexpr int PictureEnd = -2;

    size_t at (int index) { return static_cast<size_t> (index); }

    double distance (const Point& a, const Point& b) {
	return std::sqrt ((a.y - b.y) * (a.y - b.y) + (a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z));
    }

    double distance (const Point& point, const Point& a, const Point& b) {
	const double lineX = b.x - a.x, lineY = b.y - a.y, lineZ = b.z - a.z;
	const double x = point.x - a.x, y = point.y - a.y, z = point.z - a.z;
	const double length = lineX * lineX + lineY * lineY + lineZ * lineZ;
	const double t = length > 0.0 ? std::clamp ((x * lineX + y * lineY + z * lineZ) / length, 0.0, 1.0) : 0.0;
	const double offX = x - lineX * t, offY = y - lineY * t, offZ = z - lineZ * t;

	return std::sqrt (offY * offY + offX * offX + offZ * offZ);
    }

    Point weighted (const Point& a, const Point& b, const Point& c, double second, double third) {
	return { a.x + second * (b.x - a.x) + third * (c.x - a.x), a.y + second * (b.y - a.y) + third * (c.y - a.y),
		 a.z + second * (b.z - a.z) + third * (c.z - a.z) };
    }

    // 1803D15A0
    class Middles {
    public:
	Middles (
	    Surface& surface, std::vector<Point>& places, const std::vector<int>& twins, std::vector<float>& away,
	    const Lens& lens
	) : m_surface (surface), m_places (places), m_twins (twins), m_away (away), m_lens (lens) { }

	void run (int mostFaces) {
	    std::vector<Middle> middles;
	    int wanted = 0;

	    for (int side = 0; side < static_cast<int> (m_twins.size ()); side++) {
		if (const Middle middle = middleOf (side); middle.away > 0.0) {
		    middles.push_back (middle);
		    wanted += facesFor (middle);
		}
	    }

	    if (middles.empty ()) {
		return;
	    }

	    if (wanted > mostFaces) {
		std::ranges::stable_sort (middles, std::greater<> {}, &Middle::away);
	    }

	    m_splits.assign (m_twins.size (), -1);

	    int added = 0;

	    for (const Middle& middle : middles) {
		if (added + facesFor (middle) > mostFaces) {
		    continue;
		}

		added += facesFor (middle);
		m_splits[at (middle.side)] = static_cast<int> (m_places.size ());

		if (const int twin = m_twins[at (middle.side)]; twin >= 0) {
		    m_splits[at (twin)] = static_cast<int> (m_places.size ());
		}

		m_surface.points.push_back (middle.sample);
		m_places.push_back (middle.place);
		m_away.push_back (static_cast<float> (middle.away));
	    }

	    if (added > 0) {
		splitFaces ();
	    }
	}

    private:
	struct Middle {
	    int side = -1;
	    Point sample, place;
	    double away = 0.0;
	};

	[[nodiscard]] int corner (int side) const { return m_surface.corners[at (side)]; }

	[[nodiscard]] int facesFor (const Middle& middle) const {
	    return m_twins[at (middle.side)] == PictureEnd ? 1 : 2;
	}

	[[nodiscard]] Middle middleOf (int side) const {
	    const int first = corner (side), second = corner (nextSide (side)), third = corner (lastSide (side));
	    const int twin = m_twins[at (side)];
	    const Point &a = m_places[at (first)], &b = m_places[at (second)], &c = m_places[at (third)];
	    double weightB = 0.5, weightC = 0.0;

	    if (side % 3 == 0 && twin == Open && m_twins[at (side + 1)] == Open && m_twins[at (side + 2)] == Open) {
		const double around = distance (c, a) + distance (b, c) + distance (a, b);

		if (around == 0.0) {
		    return {};
		}

		weightB = distance (c, a) / around;
		weightC = distance (a, b) / around;
	    } else if (
		(twin != PictureEnd && twin < side) || m_away[at (first)] != 0.0f || m_away[at (second)] != 0.0f
	    ) {
		return {};
	    }

	    Middle made { side, {}, weighted (a, b, c, weightB, weightC) };

	    made.away = distance (made.place, a);

	    for (const int own : { side, twin }) {
		for (int near = own < 0 ? 0 : 3 * (own / 3), end = own < 0 ? 0 : near + 3; near < end; near++) {
		    if (m_twins[at (near)] == Open) {
			const Point &from = m_places[at (corner (near))], &to = m_places[at (corner (nextSide (near)))];

			made.away = std::fmin (distance (made.place, from, to), made.away);
		    }
		}
	    }

	    const double off = m_lens.distance - made.place.z;

	    made.sample = weighted (
		m_surface.points[at (first)], m_surface.points[at (second)], m_surface.points[at (third)],
		(m_lens.distance - b.z) * weightB / off, (m_lens.distance - c.z) * weightC / off
	    );

	    return made;
	}

	void splitFaces () {
	    std::vector<int> made;
	    const auto addFace = [&made] (int a, int b, int c) { made.insert (made.end (), { a, b, c }); };

	    for (int face = 0; face < static_cast<int> (m_surface.corners.size ()); face += 3) {
		const int a = corner (face), b = corner (face + 1), c = corner (face + 2);
		const int first = m_splits[at (face)], second = m_splits[at (face + 1)],
			  third = m_splits[at (face + 2)];

		if (first >= 0 && m_twins[at (face)] == Open) {
		    addFace (a, b, first);
		    addFace (b, c, first);
		    addFace (c, a, first);
		} else if (first >= 0 && second >= 0 && third >= 0) {
		    addFace (a, first, third);
		    addFace (b, second, first);
		    addFace (c, third, second);
		    addFace (first, second, third);
		} else if (first < 0 && second < 0 && third < 0) {
		    addFace (a, b, c);
		} else {
		    const int side = shortestSplit (face), middle = m_splits[at (side)];

		    for (const int other : { nextSide (side), lastSide (side) }) {
			const int from = corner (other), to = corner (nextSide (other)), split = m_splits[at (other)];

			if (split >= 0) {
			    addFace (middle, from, split);
			    addFace (middle, split, to);
			} else {
			    addFace (middle, from, to);
			}
		    }
		}
	    }

	    m_surface.corners = std::move (made);
	}

	[[nodiscard]] int shortestSplit (int face) const {
	    double shortest = std::numeric_limits<double>::max ();
	    int best = face;

	    for (int side = face; side < face + 3; side++) {
		if (const int split = m_splits[at (side)]; split >= 0) {
		    const double length = distance (m_places[at (split)], m_places[at (corner (lastSide (side)))]);

		    if (shortest > length) {
			shortest = length;
			best = side;
		    }
		}
	    }

	    return best;
	}

	Surface& m_surface;
	std::vector<Point>& m_places;
	const std::vector<int>& m_twins;
	std::vector<float>& m_away;
	const Lens& m_lens;
	std::vector<int> m_splits;
    };
}

std::vector<float> endDistances (Surface& surface, const Lens& lens) {
    std::vector<float> away (surface.points.size (), Unreached);
    std::vector<int> twins = neighbours (surface.corners);
    std::vector<Point> places;
    bool any = false;

    places.reserve (surface.points.size ());
    for (const Point& point : surface.points) {
	places.push_back (lens.place (point));
    }

    for (int side = 0; side < static_cast<int> (twins.size ()); side++) {
	if (twins[at (side)] >= 0) {
	    continue;
	}

	const int from = surface.corners[at (side)], to = surface.corners[at (nextSide (side))];

	if (alongRim (surface.points[at (from)], surface.points[at (to)])) {
	    twins[at (side)] = PictureEnd;
	    continue;
	}

	const int far = surface.corners[at (lastSide (side))];
	const double height = distance (places[at (far)], places[at (from)], places[at (to)]);

	any = true;
	away[at (to)] = 0.0f;
	away[at (from)] = 0.0f;
	away[at (far)] = std::fmin (static_cast<float> (height), away[at (far)]);
    }

    if (!any) {
	return away;
    }

    if (const int left = MostFaces - static_cast<int> (surface.corners.size () / 3); left > 0) {
	Middles (surface, places, twins, away, lens).run (left);
    }

    std::vector<std::vector<int>> sides (surface.points.size ());
    std::priority_queue<std::pair<float, int>, std::vector<std::pair<float, int>>, std::greater<>> queue;

    for (int side = 0; side < static_cast<int> (surface.corners.size ()); side++) {
	sides[at (surface.corners[at (side)])].push_back (side);
    }

    for (int point = 0; point < static_cast<int> (away.size ()); point++) {
	if (away[at (point)] < Unreached) {
	    queue.emplace (away[at (point)], point);
	}
    }

    while (!queue.empty ()) {
	const auto [length, from] = queue.top ();

	queue.pop ();

	if (length != away[at (from)]) {
	    continue;
	}

	const auto walk = [&, start = from, before = length] (int to) {
	    const float total = static_cast<float> (distance (places[at (to)], places[at (start)])) + before;

	    if (away[at (to)] > total) {
		away[at (to)] = total;
		queue.emplace (total, to);
	    }
	};

	for (const int side : sides[at (from)]) {
	    const int last = surface.corners[at (lastSide (side))];

	    walk (surface.corners[at (nextSide (side))]);

	    if (alongRim (surface.points[at (from)], surface.points[at (last)])) {
		walk (last);
	    }
	}
    }

    return away;
}
}
