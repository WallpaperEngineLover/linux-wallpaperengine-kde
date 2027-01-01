#include "SweepTriangulation.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <numbers>
#include <utility>

using namespace WallpaperEngine::Editor;

namespace {
constexpr double EPSILON = 1e-12;

enum class Turn { Clockwise, CounterClockwise, Straight };

struct Edge;

struct Point {
    double x = 0, y = 0;
    int index = -1;
    std::vector<Edge*> edges;
};

struct Edge {
    Point *p, *q;
};

struct Triangle {
    std::array<bool, 3> constrained {}, delaunay {};
    std::array<Point*, 3> points {};
    std::array<Triangle*, 3> neighbours {};
    bool interior = false;

    [[nodiscard]] int indexOf (const Point* p) const {
	for (int i = 0; i < 3; i++) {
	    if (points[i] == p) {
		return i;
	    }
	}

	return -1;
    }

    [[nodiscard]] bool contains (const Point* p) const { return indexOf (p) >= 0; }

    [[nodiscard]] Point* clockwise (const Point* p) const {
	const int i = indexOf (p);

	return i < 0 ? nullptr : points[(i + 2) % 3];
    }

    [[nodiscard]] Point* counterClockwise (const Point* p) const {
	const int i = indexOf (p);

	return i < 0 ? nullptr : points[(i + 1) % 3];
    }

    [[nodiscard]] int edgeIndex (const Point* p, const Point* q) const {
	const int a = indexOf (p), b = indexOf (q);

	return a < 0 || b < 0 || a == b ? -1 : 3 - a - b;
    }

    void markEdge (const Point* p, const Point* q) {
	if (const int i = edgeIndex (p, q); i >= 0) {
	    constrained[i] = true;
	}
    }

    void link (Triangle& other) {
	for (int i = 0; i < 3; i++) {
	    const int there = other.edgeIndex (points[(i + 1) % 3], points[(i + 2) % 3]);

	    if (there >= 0) {
		neighbours[i] = &other;
		other.neighbours[there] = this;
		return;
	    }
	}
    }

    // turns the triangle about `opposite`: the point after it becomes the last one
    void turn (const Point* opposite, Point* fresh) {
	const int i = indexOf (opposite);
	Point* const kept = points[i];
	Point* const before = points[(i + 2) % 3];

	points[(i + 1) % 3] = kept;
	points[i] = before;
	points[(i + 2) % 3] = fresh;
    }
};

struct Node {
    Point* point = nullptr;
    Triangle* triangle = nullptr;
    Node *next = nullptr, *previous = nullptr;
};

Turn turnOf (const Point& a, const Point& b, const Point& c) {
    const double area = (a.x - c.x) * (b.y - c.y) - (a.y - c.y) * (b.x - c.x);

    if (std::fpclassify (area) == FP_ZERO) {
	return Turn::Straight;
    }

    return area > 0 ? Turn::CounterClockwise : Turn::Clockwise;
}

bool inScanArea (const Point& a, const Point& b, const Point& c, const Point& d) {
    if ((a.x - b.x) * (d.y - b.y) - (d.x - b.x) * (a.y - b.y) >= -EPSILON) {
	return false;
    }

    return (a.x - c.x) * (d.y - c.y) - (d.x - c.x) * (a.y - c.y) > EPSILON;
}

bool inCircle (const Point& a, const Point& b, const Point& c, const Point& d) {
    const double adx = a.x - d.x, ady = a.y - d.y, bdx = b.x - d.x, bdy = b.y - d.y;
    const double abd = adx * bdy - bdx * ady;

    if (abd <= 0) {
	return false;
    }

    const double cdx = c.x - d.x, cdy = c.y - d.y;
    const double cad = cdx * ady - adx * cdy;

    if (cad <= 0) {
	return false;
    }

    const double bcd = bdx * cdy - cdx * bdy;

    return (adx * adx + ady * ady) * bcd + (bdx * bdx + bdy * bdy) * cad + (cdx * cdx + cdy * cdy) * abd > 0;
}

double angleAt (const Point& origin, const Point& a, const Point& b) {
    const double ax = a.x - origin.x, ay = a.y - origin.y, bx = b.x - origin.x, by = b.y - origin.y;

    return std::atan2 (ax * by - ay * bx, ax * bx + ay * by);
}

class Sweep {
public:
    Sweep (const std::vector<std::array<double, 2>>& points, const std::vector<int>& ringEnds) {
	m_points.resize (points.size () + 2);

	for (size_t i = 0; i < points.size (); i++) {
	    m_points[i].x = points[i][0];
	    m_points[i].y = points[i][1];
	    m_points[i].index = static_cast<int> (i);
	}

	int start = 0;

	for (const int end : ringEnds) {
	    for (int i = start; i < end; i++) {
		Point *p = &m_points[i], *q = &m_points[i + 1 < end ? i + 1 : start];

		if (p->y > q->y || (p->y == q->y && p->x > q->x)) {
		    std::swap (p, q);
		}

		m_edges.push_back ({ p, q });
		q->edges.push_back (&m_edges.back ());
	    }

	    start = end;
	}

	for (size_t i = 0; i < points.size (); i++) {
	    m_order.push_back (&m_points[i]);
	}
    }

    bool run (std::vector<std::array<int, 3>>& triangles) {
	if (m_order.size () < 3) {
	    return false;
	}

	start ();

	for (size_t i = 1; i < m_order.size (); i++) {
	    Point* point = m_order[i];
	    Node* node = pointEvent (*point);

	    if (node == nullptr) {
		return false;
	    }

	    for (Edge* edge : point->edges) {
		if (!edgeEvent (*edge, *node)) {
		    return false;
		}
	    }
	}

	Node* second = m_nodes.front ().next;
	Triangle* triangle = second->triangle;
	const Point* point = second->point;

	while (triangle != nullptr && !triangle->constrained[(triangle->indexOf (point) + 1) % 3]) {
	    triangle = triangle->neighbours[(triangle->indexOf (point) + 2) % 3];
	}

	if (triangle == nullptr) {
	    return false;
	}

	collect (triangle, triangles);

	return !triangles.empty ();
    }

private:
    void start () {
	double maxX = m_order[0]->x, minX = maxX, maxY = m_order[0]->y, minY = maxY;

	for (const Point* p : m_order) {
	    maxX = std::fmax (p->x, maxX);
	    minX = std::fmin (p->x, minX);
	    maxY = std::fmax (p->y, maxY);
	    minY = std::fmin (p->y, minY);
	}

	const double side = (maxX - minX) * 0.3, below = minY - (maxY - minY) * 0.3;
	Point& left = m_points[m_points.size () - 2];
	Point& right = m_points.back ();

	left.x = minX - side;
	right.x = side + maxX;
	left.y = right.y = below;

	std::ranges::sort (m_order, [] (const Point* a, const Point* b) {
	    return a->y < b->y || (a->y == b->y && a->x < b->x);
	});

	Triangle& first = triangleOf (m_order[0], &left, &right);
	Node& head = m_nodes.emplace_back (Node { &left, &first });
	Node& middle = m_nodes.emplace_back (Node { m_order[0], &first });
	Node& tail = m_nodes.emplace_back (Node { &right });

	head.next = &middle;
	middle.next = &tail;
	middle.previous = &head;
	tail.previous = &middle;
	m_search = &head;
    }

    Triangle& triangleOf (Point* a, Point* b, Point* c) {
	Triangle& made = m_triangles.emplace_back ();

	made.points = { a, b, c };

	return made;
    }

    // the triangle on the front that holds `node`'s edge is remembered by its two outer points
    void meshClean (Triangle& triangle) {
	for (int i = 0; i < 3; i++) {
	    if (triangle.neighbours[i] != nullptr) {
		continue;
	    }

	    Node* node = locatePoint (triangle.clockwise (triangle.points[i]));

	    if (node != nullptr) {
		node->triangle = &triangle;
	    }
	}
    }

    Node* locatePoint (const Point* point) {
	const double x = point->x;
	Node* node = m_search;

	if (node == nullptr) {
	    return nullptr;
	}

	const double at = node->point->x;

	if (x == at) {
	    if (point != node->point) {
		if (node->previous != nullptr && point == node->previous->point) {
		    node = node->previous;
		} else if (node->next != nullptr && point == node->next->point) {
		    node = node->next;
		}
	    }
	} else if (x < at) {
	    while ((node = node->previous) != nullptr && point != node->point) { }
	} else {
	    while ((node = node->next) != nullptr && point != node->point) { }
	}

	if (node != nullptr) {
	    m_search = node;
	}

	return node;
    }

    Node* locate (double x) {
	Node* node = m_search;

	if (x < node->point->x) {
	    while ((node = node->previous) != nullptr) {
		if (x >= node->point->x) {
		    m_search = node;
		    return node;
		}
	    }
	} else {
	    while ((node = node->next) != nullptr) {
		if (x < node->point->x) {
		    m_search = node->previous;
		    return node->previous;
		}
	    }
	}

	return nullptr;
    }

    Node* pointEvent (Point& point) {
	Node* node = locate (point.x);

	if (node == nullptr || node->point == nullptr || node->next == nullptr || node->next->point == nullptr) {
	    return nullptr;
	}

	Triangle& triangle = triangleOf (&point, node->point, node->next->point);

	triangle.link (*node->triangle);

	Node& fresh = m_nodes.emplace_back (Node { &point });

	fresh.next = node->next;
	fresh.previous = node;
	node->next->previous = &fresh;
	node->next = &fresh;

	if (!legalize (triangle)) {
	    meshClean (triangle);
	}

	if (point.x <= node->point->x + EPSILON) {
	    fill (*node);
	}

	fillFront (fresh);

	return &fresh;
    }

    void fill (Node& node) {
	Triangle& triangle = triangleOf (node.previous->point, node.point, node.next->point);

	triangle.link (*node.previous->triangle);
	triangle.link (*node.triangle);
	node.previous->next = node.next;
	node.next->previous = node.previous;

	if (!legalize (triangle)) {
	    meshClean (triangle);
	}
    }

    static bool leaveHole (const Node& node) {
	constexpr double half = std::numbers::pi / 2;
	const Node *next = node.next, *previous = node.previous;
	const double angle = angleAt (*node.point, *next->point, *previous->point);

	if (angle <= half && angle >= -half) {
	    return false;
	}

	if (angle < 0) {
	    return true;
	}

	if (next->next != nullptr) {
	    const double after = angleAt (*node.point, *next->next->point, *previous->point);

	    if (after <= half && after >= 0) {
		return false;
	    }
	}

	if (previous->previous != nullptr) {
	    const double before = angleAt (*node.point, *next->point, *previous->previous->point);

	    if (before <= half && before >= 0) {
		return false;
	    }
	}

	return true;
    }

    void fillFront (Node& from) {
	for (Node* node = from.next; node != nullptr && node->next != nullptr && !leaveHole (*node);
	     node = node->next) {
	    fill (*node);
	}

	for (Node* node = from.previous; node != nullptr && node->previous != nullptr && !leaveHole (*node);
	     node = node->previous) {
	    fill (*node);
	}

	if (from.next != nullptr && from.next->next != nullptr) {
	    const Point &a = *from.point, &b = *from.next->next->point;

	    if (std::atan2 (a.y - b.y, a.x - b.x) < 3 * std::numbers::pi / 4) {
		fillBasin (from);
	    }
	}
    }

    void fillBasin (Node& from) {
	m_left = turnOf (*from.point, *from.next->point, *from.next->next->point) == Turn::CounterClockwise
	    ? from.next->next
	    : from.next;
	m_bottom = m_left;

	while (m_bottom->next != nullptr && m_bottom->point->y >= m_bottom->next->point->y) {
	    m_bottom = m_bottom->next;
	}

	if (m_bottom == m_left) {
	    return;
	}

	m_right = m_bottom;

	while (m_right->next != nullptr && m_right->point->y < m_right->next->point->y) {
	    m_right = m_right->next;
	}

	if (m_right == m_bottom) {
	    return;
	}

	m_width = m_right->point->x - m_left->point->x;
	m_leftHighest = m_left->point->y > m_right->point->y;

	Node* node = m_bottom;

	while (!shallow (*node)) {
	    fill (*node);

	    if (node->previous == m_left && node->next == m_right) {
		return;
	    }

	    if (node->previous == m_left) {
		if (turnOf (*node->point, *node->next->point, *node->next->next->point) == Turn::Clockwise) {
		    return;
		}

		node = node->next;
	    } else if (node->next == m_right) {
		if (turnOf (*node->point, *node->previous->point, *node->previous->previous->point)
		    == Turn::CounterClockwise) {
		    return;
		}

		node = node->previous;
	    } else {
		node = node->previous->point->y < node->next->point->y ? node->previous : node->next;
	    }
	}
    }

    [[nodiscard]] bool shallow (const Node& node) const {
	return m_width > (m_leftHighest ? m_left : m_right)->point->y - node.point->y;
    }

    bool edgeEvent (Edge& edge, Node& node) {
	m_edge = &edge;
	m_rightwards = edge.p->x > edge.q->x;

	if (markSide (*node.triangle, edge.p, edge.q)) {
	    return true;
	}

	if (m_rightwards) {
	    fillRight (edge, node);
	} else {
	    fillLeft (edge, node);
	}

	return edgeEvent (edge.p, edge.q, node.triangle, edge.q);
    }

    static bool markSide (Triangle& triangle, const Point* p, const Point* q) {
	const int index = triangle.edgeIndex (p, q);

	if (index < 0) {
	    return false;
	}

	triangle.constrained[index] = true;

	if (triangle.neighbours[index] != nullptr) {
	    triangle.neighbours[index]->markEdge (p, q);
	}

	return true;
    }

    void fillRight (const Edge& edge, Node& from) {
	Node* node = &from;

	while (node->next->point->x < edge.p->x) {
	    if (turnOf (*edge.q, *node->next->point, *edge.p) == Turn::CounterClockwise) {
		fillRightBelow (edge, *node);
	    } else {
		node = node->next;
	    }
	}
    }

    void fillRightBelow (const Edge& edge, Node& node) {
	while (node.point->x < edge.p->x) {
	    if (turnOf (*node.point, *node.next->point, *node.next->next->point) == Turn::CounterClockwise) {
		fillRightConcave (edge, node);
		return;
	    }

	    fillRightConvex (edge, node);
	}
    }

    void fillRightConcave (const Edge& edge, Node& node) {
	while (true) {
	    fill (*node.next);

	    if (node.next->point == edge.p || turnOf (*edge.q, *node.next->point, *edge.p) != Turn::CounterClockwise
		|| turnOf (*node.point, *node.next->point, *node.next->next->point) != Turn::CounterClockwise) {
		return;
	    }
	}
    }

    void fillRightConvex (const Edge& edge, Node& from) {
	for (Node* node = &from;; node = node->next) {
	    const Node& next = *node->next;

	    if (turnOf (*next.point, *next.next->point, *next.next->next->point) == Turn::CounterClockwise) {
		fillRightConcave (edge, *node->next);
		return;
	    }

	    if (turnOf (*edge.q, *next.next->point, *edge.p) != Turn::CounterClockwise) {
		return;
	    }
	}
    }

    void fillLeft (const Edge& edge, Node& from) {
	Node* node = &from;

	while (node->previous->point->x > edge.p->x) {
	    if (turnOf (*edge.q, *node->previous->point, *edge.p) == Turn::Clockwise) {
		fillLeftBelow (edge, *node);
	    } else {
		node = node->previous;
	    }
	}
    }

    void fillLeftBelow (const Edge& edge, Node& node) {
	while (node.point->x > edge.p->x) {
	    if (turnOf (*node.point, *node.previous->point, *node.previous->previous->point) == Turn::Clockwise) {
		fillLeftConcave (edge, node);
		return;
	    }

	    fillLeftConvex (edge, node);
	}
    }

    void fillLeftConcave (const Edge& edge, Node& node) {
	while (true) {
	    fill (*node.previous);

	    if (node.previous->point == edge.p || turnOf (*edge.q, *node.previous->point, *edge.p) != Turn::Clockwise
		|| turnOf (*node.point, *node.previous->point, *node.previous->previous->point) != Turn::Clockwise) {
		return;
	    }
	}
    }

    void fillLeftConvex (const Edge& edge, Node& from) {
	for (Node* node = &from;; node = node->previous) {
	    const Node& before = *node->previous;

	    if (turnOf (*before.point, *before.previous->point, *before.previous->previous->point) == Turn::Clockwise) {
		fillLeftConcave (edge, *node->previous);
		return;
	    }

	    if (turnOf (*edge.q, *before.previous->point, *edge.p) != Turn::Clockwise) {
		return;
	    }
	}
    }

    bool edgeEvent (Point* p, Point* q, Triangle* triangle, Point* point) {
	while (triangle != nullptr) {
	    if (markSide (*triangle, p, q)) {
		return true;
	    }

	    Point* side = triangle->counterClockwise (point);

	    if (side == nullptr) {
		return false;
	    }

	    const Turn first = turnOf (*q, *side, *p);
	    Turn second = Turn::Straight;

	    if (first != Turn::Straight) {
		side = triangle->clockwise (point);

		if (side == nullptr) {
		    return false;
		}

		second = turnOf (*q, *side, *p);
	    }

	    if (first == Turn::Straight || second == Turn::Straight) {
		if (!triangle->contains (q) || !triangle->contains (side)) {
		    return false;
		}

		triangle->markEdge (q, side);
		m_edge->q = side;
		triangle = triangle->neighbours[triangle->indexOf (point)];
		point = q = side;
		continue;
	    }

	    if (first != second) {
		return flipEdge (p, q, triangle, point);
	    }

	    const int at = triangle->indexOf (point);

	    triangle = triangle->neighbours[first == Turn::Clockwise ? (at + 2) % 3 : (at + 1) % 3];
	}

	return false;
    }

    bool flipEdge (Point* p, Point* q, Triangle* triangle, Point* point) {
	while (true) {
	    Triangle* other = triangle->neighbours[triangle->indexOf (point)];

	    if (other == nullptr) {
		return false;
	    }

	    Point* opposite = oppositePoint (*other, *triangle, point);
	    const Point* after = triangle->counterClockwise (point);
	    const Point* before = triangle->clockwise (point);

	    if (opposite == nullptr || after == nullptr || before == nullptr) {
		return false;
	    }

	    if (!inScanArea (*point, *after, *before, *opposite)) {
		Point* next = nextFlipPoint (*p, *q, *other, opposite);

		return next != nullptr && flipScan (p, q, *triangle, *other, next) && edgeEvent (p, q, triangle, point);
	    }

	    rotatePair (*triangle, point, *other, opposite);
	    meshClean (*triangle);
	    meshClean (*other);

	    if (point->x == q->x && point->y == q->y && opposite->x == p->x && opposite->y == p->y) {
		if (q->x == m_edge->q->x && q->y == m_edge->q->y && p->x == m_edge->p->x && p->y == m_edge->p->y) {
		    triangle->markEdge (p, q);
		    other->markEdge (p, q);
		    legalize (*triangle);
		    legalize (*other);
		}

		return true;
	    }

	    Triangle* done = triangle;

	    if (turnOf (*q, *opposite, *p) == Turn::CounterClockwise) {
		done = other;
	    } else {
		triangle = other;
	    }

	    settle (*done, point, opposite);
	}
    }

    void settle (Triangle& done, const Point* point, const Point* opposite) {
	const int edge = done.edgeIndex (point, opposite);

	if (edge >= 0) {
	    done.delaunay[edge] = true;
	}

	legalize (done);
	done.delaunay.fill (false);
    }

    static Point* oppositePoint (const Triangle& there, const Triangle& here, const Point* point) {
	return there.clockwise (here.clockwise (point));
    }

    static Point* nextFlipPoint (const Point& p, const Point& q, const Triangle& other, const Point* opposite) {
	switch (turnOf (q, *opposite, p)) {
	    case Turn::Clockwise:
		return other.counterClockwise (opposite);
	    case Turn::CounterClockwise:
		return other.clockwise (opposite);
	    default:
		return nullptr;
	}
    }

    bool flipScan (Point* p, Point* q, const Triangle& flip, Triangle& from, Point* point) {
	Triangle* triangle = &from;

	while (true) {
	    Triangle* other = triangle->neighbours[triangle->indexOf (point)];

	    if (other == nullptr) {
		return false;
	    }

	    Point* opposite = oppositePoint (*other, *triangle, point);
	    const Point *a = flip.counterClockwise (q), *b = flip.clockwise (q);

	    if (opposite == nullptr || a == nullptr || b == nullptr) {
		return false;
	    }

	    if (inScanArea (*q, *a, *b, *opposite)) {
		return flipEdge (q, opposite, other, opposite);
	    }

	    point = nextFlipPoint (*p, *q, *other, opposite);
	    triangle = other;

	    if (point == nullptr) {
		return false;
	    }
	}
    }

    bool legalize (Triangle& triangle) {
	for (int i = 0; i < 3; i++) {
	    Triangle* other = triangle.neighbours[i];

	    if (triangle.delaunay[i] || other == nullptr) {
		continue;
	    }

	    Point* p = triangle.points[i];
	    Point* opposite = oppositePoint (*other, triangle, p);
	    const int there = other->indexOf (opposite);

	    if (other->constrained[there] || other->delaunay[there]) {
		triangle.constrained[i] = other->constrained[there];
		continue;
	    }

	    const Point* after = triangle.counterClockwise (p);
	    const Point* before = triangle.clockwise (p);

	    if (opposite == nullptr || after == nullptr || before == nullptr
		|| !inCircle (*p, *after, *before, *opposite)) {
		continue;
	    }

	    triangle.delaunay[i] = true;
	    other->delaunay[there] = true;
	    rotatePair (triangle, p, *other, opposite);

	    if (!legalize (triangle)) {
		meshClean (triangle);
	    }

	    if (!legalize (*other)) {
		meshClean (*other);
	    }

	    triangle.delaunay[i] = false;
	    other->delaunay[there] = false;

	    return true;
	}

	return false;
    }

    static void rotatePair (Triangle& t, Point* p, Triangle& other, Point* opposite) {
	// the sides beside a point: 0 the one before it, 1 the one after it
	struct Sides {
	    std::array<Triangle*, 2> neighbours;
	    std::array<bool, 2> constrained, delaunay;
	};

	const auto sidesOf = [] (const Triangle& of, const Point* point) {
	    const int i = of.indexOf (point), before = (i + 1) % 3, after = (i + 2) % 3;

	    return Sides { { of.neighbours[before], of.neighbours[after] },
			   { of.constrained[before], of.constrained[after] },
			   { of.delaunay[before], of.delaunay[after] } };
	};
	const auto put = [] (Triangle& of, const Point* point, bool after, const Sides& sides) {
	    const int i = (of.indexOf (point) + (after ? 2 : 1)) % 3;

	    of.constrained[i] = sides.constrained[after ? 1 : 0];
	    of.delaunay[i] = sides.delaunay[after ? 1 : 0];
	};
	const Sides mine = sidesOf (t, p), theirs = sidesOf (other, opposite);

	t.turn (p, opposite);
	other.turn (opposite, p);

	put (other, p, true, mine);
	put (t, p, false, mine);
	put (t, opposite, true, theirs);
	put (other, opposite, false, theirs);

	t.neighbours.fill (nullptr);
	other.neighbours.fill (nullptr);

	for (int side = 0; side < 2; side++) {
	    if (mine.neighbours[side] != nullptr) {
		(side == 0 ? t : other).link (*mine.neighbours[side]);
	    }

	    if (theirs.neighbours[side] != nullptr) {
		(side == 0 ? other : t).link (*theirs.neighbours[side]);
	    }
	}

	t.link (other);
    }

    static void collect (Triangle* from, std::vector<std::array<int, 3>>& triangles) {
	std::vector<Triangle*> stack { from };

	while (!stack.empty ()) {
	    Triangle* triangle = stack.back ();

	    stack.pop_back ();

	    if (triangle == nullptr || triangle->interior) {
		continue;
	    }

	    triangle->interior = true;
	    triangles.push_back (
		{ triangle->points[0]->index, triangle->points[1]->index, triangle->points[2]->index }
	    );

	    for (int i = 0; i < 3; i++) {
		if (!triangle->constrained[i]) {
		    stack.push_back (triangle->neighbours[i]);
		}
	    }
	}
    }

    std::vector<Point> m_points;
    std::vector<Point*> m_order;
    std::deque<Edge> m_edges;
    std::deque<Triangle> m_triangles;
    std::deque<Node> m_nodes;
    Node* m_search = nullptr;
    Edge* m_edge = nullptr;
    bool m_rightwards = false;
    Node *m_left = nullptr, *m_bottom = nullptr, *m_right = nullptr;
    double m_width = 0;
    bool m_leftHighest = false;
};

// no ring may double back, lose its area or cross itself or another one
bool usable (const std::vector<std::array<double, 2>>& points, const std::vector<int>& ringEnds) {
    struct Side {
	int from, to;
	double left, right, top, bottom;
    };

    if (ringEnds.empty () || ringEnds.back () != static_cast<int> (points.size ())) {
	return false;
    }

    const auto cross = [&points] (int a, int b, int c) {
	const auto &p = points[a], &q = points[b], &r = points[c];

	return (r[1] - p[1]) * (q[0] - p[0]) - (q[1] - p[1]) * (r[0] - p[0]);
    };
    std::vector<Side> sides;
    int start = 0;

    for (const int end : ringEnds) {
	if (end < start + 3) {
	    return false;
	}

	double area = 0;

	for (int i = start; i < end; i++) {
	    const int next = i + 1 < end ? i + 1 : start, after = next + 1 < end ? next + 1 : start;
	    const auto &p = points[i], &q = points[next], &r = points[after], &origin = points[start];

	    if (cross (i, next, after) == 0 && (r[1] - q[1]) * (q[1] - p[1]) + (r[0] - q[0]) * (q[0] - p[0]) <= 0) {
		return false;
	    }

	    sides.push_back (
		{ i, next, std::min (p[0], q[0]), std::max (p[0], q[0]), std::min (p[1], q[1]), std::max (p[1], q[1]) }
	    );
	    area += (q[1] - origin[1]) * (p[0] - origin[0]) - (q[0] - origin[0]) * (p[1] - origin[1]);
	}

	if (area == 0) {
	    return false;
	}

	start = end;
    }

    std::ranges::sort (sides, {}, &Side::left);

    for (size_t i = 0; i < sides.size (); i++) {
	const Side& a = sides[i];

	for (size_t j = i + 1; j < sides.size () && a.right >= sides[j].left; j++) {
	    const Side& b = sides[j];

	    if (a.to != b.from && b.to != a.from && b.top <= a.bottom && a.top <= b.bottom
		&& cross (a.from, a.to, b.from) * cross (a.from, a.to, b.to) <= 0
		&& cross (b.from, b.to, a.from) * cross (b.from, b.to, a.to) <= 0) {
		return false;
	    }
	}
    }

    return true;
}
}

bool WallpaperEngine::Editor::sweepTriangulation (
    const std::vector<std::array<double, 2>>& points, const std::vector<int>& ringEnds,
    std::vector<std::array<int, 3>>& triangles
) {
    triangles.clear ();

    return usable (points, ringEnds) && Sweep (points, ringEnds).run (triangles);
}
