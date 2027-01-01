#include "PuppetMesh.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <optional>

#include "AssetJson.h"
#include "ObjectTemplates.h"
#include "PuppetCompiler.h"

using nlohmann::json;

namespace WallpaperEngine::Editor::PuppetMesh {
namespace {
    using Point = std::array<float, 2>;

    // the original stops checking above this many pixels
    constexpr int64_t MOST_PIXELS = 16777216;

    Edge edgeOf (uint32_t a, uint32_t b) { return { std::min (a, b), std::max (a, b) }; }

    double cross (const Point& a, const Point& b, const Point& c) {
	return (double (b[0]) - a[0]) * (double (c[1]) - a[1]) - (double (b[1]) - a[1]) * (double (c[0]) - a[0]);
    }

    double areaOf (const Mesh& mesh, const Face& face) {
	double area = 0.0;

	for (size_t k = 1; k + 1 < face.size (); k++) {
	    area += cross (mesh.points[face[0]], mesh.points[face[k]], mesh.points[face[k + 1]]);
	}

	return area / 2.0;
    }

    double turnOf (const Mesh& mesh) {
	double turn = 0.0;

	for (const Face& face : mesh.faces) {
	    turn += areaOf (mesh, face);
	}

	return turn < 0.0 ? -1.0 : 1.0;
    }

    void dropSpikes (Face& face) {
	for (size_t k = 0; k < face.size () && face.size () > 2;) {
	    const size_t next = (k + 1) % face.size (), after = (k + 2) % face.size ();

	    if (face[k] == face[next]) {
		face.erase (face.begin () + static_cast<std::ptrdiff_t> (next));
		k = 0;
	    } else if (face[k] == face[after]) {
		face.erase (face.begin () + static_cast<std::ptrdiff_t> (std::max (next, after)));
		face.erase (face.begin () + static_cast<std::ptrdiff_t> (std::min (next, after)));
		k = 0;
	    } else {
		k++;
	    }
	}
    }

    std::map<Edge, std::vector<size_t>> facesOfEdges (const Mesh& mesh) {
	std::map<Edge, std::vector<size_t>> owners;

	for (size_t f = 0; f < mesh.faces.size (); f++) {
	    const Face& face = mesh.faces[f];

	    for (size_t k = 0; k < face.size (); k++) {
		owners[edgeOf (face[k], face[(k + 1) % face.size ()])].push_back (f);
	    }
	}

	return owners;
    }

    void compact (Mesh& mesh) {
	std::erase_if (mesh.faces, [] (const Face& face) { return face.size () < 3; });

	std::vector<bool> used (mesh.points.size (), false);

	for (const Face& face : mesh.faces) {
	    for (const uint32_t point : face) {
		used[point] = true;
	    }
	}

	std::vector<uint32_t> place (mesh.points.size (), 0);
	uint32_t next = 0;

	for (size_t i = 0; i < mesh.points.size (); i++) {
	    if (used[i]) {
		mesh.points[next] = mesh.points[i];
		mesh.ids[next] = mesh.ids[i];
		place[i] = next++;
	    }
	}

	mesh.points.resize (next);
	mesh.ids.resize (next);

	for (Face& face : mesh.faces) {
	    for (uint32_t& point : face) {
		point = place[point];
	    }
	}
    }

    std::vector<Face> outlinesAround (const std::vector<Face>& around, uint32_t point) {
	std::vector<Face> paths;

	for (const Face& face : around) {
	    const auto at = static_cast<size_t> (std::ranges::find (face, point) - face.begin ());
	    Face path;

	    for (size_t k = 1; k < face.size (); k++) {
		path.push_back (face[(at + k) % face.size ()]);
	    }

	    paths.push_back (std::move (path));
	}

	for (bool joined = true; joined;) {
	    joined = false;

	    for (size_t a = 0; a < paths.size () && !joined; a++) {
		for (size_t b = 0; b < paths.size () && !joined; b++) {
		    if (a != b && paths[a].back () == paths[b].front ()) {
			paths[a].insert (paths[a].end (), paths[b].begin () + 1, paths[b].end ());
			paths.erase (paths.begin () + static_cast<std::ptrdiff_t> (b));
			joined = true;
		    }
		}
	    }
	}

	for (Face& path : paths) {
	    // a face around a hole touches the point twice
	    std::erase (path, point);

	    if (path.size () > 1 && path.front () == path.back ()) {
		path.pop_back ();
	    }

	    dropSpikes (path);
	}

	return paths;
    }

    void removePoint (Mesh& mesh, uint32_t point, double turn) {
	std::vector<Face> around, rest;

	for (Face& face : mesh.faces) {
	    (std::ranges::find (face, point) != face.end () ? around : rest).push_back (std::move (face));
	}

	for (Face& outline : outlinesAround (around, point)) {
	    // at a corner the outline can bulge the other way, there was no mesh then
	    if (outline.size () > 2 && areaOf (mesh, outline) * turn > 0.0) {
		rest.push_back (std::move (outline));
	    }
	}

	mesh.faces = std::move (rest);
    }

    std::set<uint32_t> piecesWith (const Mesh& mesh, const std::set<uint32_t>& selected) {
	const auto [piece, count] = pieces (mesh);
	std::set<int> chosen;
	std::set<uint32_t> points;

	for (const uint32_t point : selected) {
	    if (point < piece.size ()) {
		chosen.insert (piece[point]);
	    }
	}

	for (uint32_t i = 0; i < mesh.points.size (); i++) {
	    if (chosen.empty () || chosen.contains (piece[i])) {
		points.insert (i);
	    }
	}

	return points;
    }

    bool inside (const Point& a, const Point& b, const Point& c, const Point& p) {
	const double ab = cross (a, b, p), bc = cross (b, c, p), ca = cross (c, a, p);

	return (ab >= 0 && bc >= 0 && ca >= 0) || (ab <= 0 && bc <= 0 && ca <= 0);
    }

    bool segmentsCross (const Point& a, const Point& b, const Point& c, const Point& d) {
	return cross (a, b, c) * cross (a, b, d) < 0.0 && cross (c, d, a) * cross (c, d, b) < 0.0;
    }

    bool crossesItself (const Mesh& mesh, const Face& face) {
	const size_t count = face.size ();

	for (size_t a = 0; a < count; a++) {
	    for (size_t b = a + 1; b < count; b++) {
		if (segmentsCross (
			mesh.points[face[a]], mesh.points[face[(a + 1) % count]], mesh.points[face[b]],
			mesh.points[face[(b + 1) % count]]
		    )) {
		    return true;
		}
	    }
	}

	return false;
    }

    // cuts off one corner after the other, the one with the widest smallest side first
    void triangulate (const Mesh& mesh, Face face, std::vector<std::array<uint32_t, 3>>& out) {
	const double turn = areaOf (mesh, face) < 0.0 ? -1.0 : 1.0;

	while (face.size () > 3) {
	    size_t best = face.size ();
	    double quality = -1.0;

	    for (size_t k = 0; k < face.size (); k++) {
		const uint32_t before = face[(k + face.size () - 1) % face.size ()],
			       after = face[(k + 1) % face.size ()];
		const Point &a = mesh.points[before], &b = mesh.points[face[k]], &c = mesh.points[after];
		const double area = cross (a, b, c) * turn;
		const bool free = std::ranges::none_of (face, [&] (uint32_t other) {
		    return other != before && other != face[k] && other != after
			&& inside (a, b, c, mesh.points[other]);
		});

		if (area > 0.0 && free) {
		    const auto side = [] (const Point& p, const Point& q) {
			return std::pow (double (p[0]) - q[0], 2) + std::pow (double (p[1]) - q[1], 2);
		    };
		    const double shape = area / (side (a, b) + side (b, c) + side (c, a));

		    if (shape > quality) {
			quality = shape;
			best = k;
		    }
		}
	    }

	    if (best == face.size ()) {
		best = 1;
	    }

	    out.push_back (
		{ face[(best + face.size () - 1) % face.size ()], face[best], face[(best + 1) % face.size ()] }
	    );
	    face.erase (face.begin () + static_cast<std::ptrdiff_t> (best));
	}

	if (face.size () == 3) {
	    out.push_back ({ face[0], face[1], face[2] });
	}
    }

    // the mesh painted on a grid of 4 x 4 points per pixel of the picture
    class Raster {
    public:
	Raster (int x, int y, int right, int bottom) :
	    m_x (x), m_y (y), m_width (std::max (0, right - x)), m_height (std::max (0, bottom - y)),
	    m_covered (static_cast<size_t> (m_width) * static_cast<size_t> (m_height), 0) { }

	// corners in pixels of the picture, y downwards
	void fill (const std::array<Point, 3>& corner) {
	    const auto [left, right] = std::minmax ({ corner[0][0], corner[1][0], corner[2][0] });
	    const auto [top, bottom] = std::minmax ({ corner[0][1], corner[1][1], corner[2][1] });

	    for (int y = std::max (m_y, int (std::floor (top)));
		 y < std::min (m_y + m_height, int (std::ceil (bottom))); y++) {
		for (int x = std::max (m_x, int (std::floor (left)));
		     x < std::min (m_x + m_width, int (std::ceil (right))); x++) {
		    uint16_t& covered = m_covered[index (x, y)];

		    for (int s = 0; s < 16 && covered != 0xFFFF; s++) {
			const Point at { float (x) + (float (s % 4) + 0.5f) / 4.0f,
					 float (y) + (float (s / 4) + 0.5f) / 4.0f };

			if (inside (corner[0], corner[1], corner[2], at)) {
			    covered |= static_cast<uint16_t> (1u << s);
			}
		    }
		}
	    }
	}

	// the original lets up to 16 of 255 of a pixel show
	[[nodiscard]] bool covers (int x, int y) const {
	    if (x < m_x || y < m_y || x >= m_x + m_width || y >= m_y + m_height) {
		return false;
	    }

	    return std::popcount (m_covered[index (x, y)]) >= 15;
	}

    private:
	[[nodiscard]] size_t index (int x, int y) const {
	    return static_cast<size_t> (y - m_y) * static_cast<size_t> (m_width) + static_cast<size_t> (x - m_x);
	}

	int m_x, m_y, m_width, m_height;
	std::vector<uint16_t> m_covered;
    };

    struct Box {
	float x = INFINITY, y = INFINITY, right = -INFINITY, bottom = -INFINITY;

	void add (float px, float py) {
	    x = std::min (x, px);
	    y = std::min (y, py);
	    right = std::max (right, px);
	    bottom = std::max (bottom, py);
	}

	[[nodiscard]] bool empty () const { return right < x; }
    };

    Point pixelOf (const Point& point, const PuppetAppearances::Sheet& sheet) {
	return { point[0] + float (sheet.width) / 2.0f, float (sheet.height) / 2.0f - point[1] };
    }

    std::set<int> islandsIn (const json& holder) {
	std::set<int> islands;

	for (const json& id : holder.value ("vertexislands", json::array ())) {
	    if (id.is_number_integer ()) {
		islands.insert (id.get<int> ());
	    }
	}

	return islands;
    }

    std::set<uint32_t> labelsOf (const json& appearance, const PuppetAppearances::Sheet& sheet) {
	std::set<uint32_t> labels;

	for (const json& shape : appearance.value ("shapes", json::array ())) {
	    if (const uint32_t label = PuppetAppearances::find (shape, sheet); label != 0) {
		labels.insert (label);
	    }
	}

	return labels;
    }

    Point offsetOf (const json& appearance) {
	Point offset {};

	if (hasString (appearance, "offset")) {
	    std::sscanf (appearance["offset"].get<std::string> ().c_str (), "%f %f", &offset[0], &offset[1]);
	}

	return offset;
    }

    using Corners = std::vector<std::array<Point, 3>>;

    Corners cornersOf (const Mesh& mesh, const std::set<int>& islands, const PuppetAppearances::Sheet& sheet) {
	const std::vector<int> piece = pieces (mesh).first;
	Corners corners;

	for (const auto& face : triangles (mesh)) {
	    if (islands.contains (FIRST_ISLAND + piece[face[0]])) {
		corners.push_back (
		    { pixelOf (mesh.points[face[0]], sheet), pixelOf (mesh.points[face[1]], sheet),
		      pixelOf (mesh.points[face[2]], sheet) }
		);
	    }
	}

	return corners;
    }

    std::vector<std::set<uint32_t>> shapesUnder (const Mesh& mesh, const PuppetAppearances::Sheet& sheet) {
	const auto [piece, count] = pieces (mesh);
	std::vector<std::set<uint32_t>> shapes (static_cast<size_t> (count));

	for (const auto& face : triangles (mesh)) {
	    const std::array<Point, 3> corner { pixelOf (mesh.points[face[0]], sheet),
						pixelOf (mesh.points[face[1]], sheet),
						pixelOf (mesh.points[face[2]], sheet) };
	    Box box;

	    for (const Point& point : corner) {
		box.add (point[0], point[1]);
	    }

	    uint32_t last = 0;

	    for (int y = std::max (0, int (box.y)); y < std::min (sheet.height, int (std::ceil (box.bottom))); y++) {
		for (int x = std::max (0, int (box.x)); x < std::min (sheet.width, int (std::ceil (box.right))); x++) {
		    const uint32_t label
			= sheet.labels[static_cast<size_t> (y) * static_cast<size_t> (sheet.width) + size_t (x)];

		    if (label != 0 && label != last
			&& inside (corner[0], corner[1], corner[2], { float (x) + 0.5f, float (y) + 0.5f })) {
			shapes[static_cast<size_t> (piece[face[0]])].insert (label);
			last = label;
		    }
		}
	    }
	}

	return shapes;
    }

    bool overlaps (const std::set<uint32_t>& a, const std::set<uint32_t>& b) {
	return std::ranges::any_of (a, [&b] (uint32_t label) { return b.contains (label); });
    }

    // a group with one mesh owns the pieces on its reference, the ones on nothing but other drawings are only where
    // those come from. With separate meshes a piece belongs to the drawing it lies on
    void
    assignIslands (json& group, const std::vector<std::set<uint32_t>>& under, const PuppetAppearances::Sheet& sheet) {
	const bool separate = stringField (group, "type") == "mesh";

	if (!separate && group.contains (PICKED)) {
	    return;
	}

	group["vertexislands"] = json::array ();
	group["sourceislands"] = json::array ();

	std::set<uint32_t> reference, others;

	for (json& appearance : group["appearances"]) {
	    const std::set<uint32_t> labels = labelsOf (appearance, sheet);

	    appearance["vertexislands"] = json::array ();

	    for (size_t k = 0; separate && k < under.size (); k++) {
		if (overlaps (under[k], labels)) {
		    appearance["vertexislands"].push_back (FIRST_ISLAND + static_cast<int> (k));
		}
	    }

	    (appearance["id"] == group["reference"] ? reference : others).insert (labels.begin (), labels.end ());
	}

	for (size_t k = 0; !separate && k < under.size (); k++) {
	    if (overlaps (under[k], reference)) {
		group["vertexislands"].push_back (FIRST_ISLAND + static_cast<int> (k));
	    } else if (overlaps (under[k], others)) {
		group["sourceislands"].push_back (FIRST_ISLAND + static_cast<int> (k));
	    }
	}
    }
}

Mesh lock (const json& source, const PuppetPicture& picture) {
    auto [points, faces] = puppetGeometry (source, picture);
    Mesh mesh;

    mesh.points = std::move (points);
    mesh.ids.resize (mesh.points.size ());
    std::iota (mesh.ids.begin (), mesh.ids.end (), 1);

    for (const auto& face : faces) {
	mesh.faces.emplace_back (face.begin (), face.end ());
    }

    return mesh;
}

json write (const Mesh& mesh) {
    if (mesh.empty ()) {
	return nullptr;
    }

    return { { "points", mesh.points }, { "ids", mesh.ids }, { "faces", mesh.faces } };
}

Mesh read (const json& node) {
    if (!node.is_object ()) {
	return {};
    }

    Mesh mesh;

    try {
	mesh.points = node.at ("points").get<std::vector<std::array<float, 2>>> ();
	mesh.ids = node.at ("ids").get<std::vector<int>> ();
	mesh.faces = node.at ("faces").get<std::vector<Face>> ();
    } catch (const json::exception&) {
	return {};
    }

    const std::set<int> ids (mesh.ids.begin (), mesh.ids.end ());
    const bool whole = ids.size () == mesh.points.size () && mesh.ids.size () == mesh.points.size ()
	&& std::ranges::all_of (mesh.faces, [&mesh] (const Face& face) {
			   return face.size () >= 3 && std::ranges::all_of (face, [&mesh] (uint32_t point) {
				      return point < mesh.points.size ();
				  });
		       });

    return whole ? mesh : Mesh {};
}

std::vector<Edge> edges (const Mesh& mesh) {
    std::vector<Edge> list;

    for (const auto& [edge, faces] : facesOfEdges (mesh)) {
	list.push_back (edge);
    }

    return list;
}

std::set<uint32_t> borderPoints (const Mesh& mesh) {
    std::set<uint32_t> border;

    for (const auto& [edge, faces] : facesOfEdges (mesh)) {
	if (faces.size () == 1) {
	    border.insert ({ edge.first, edge.second });
	}
    }

    return border;
}

void removePoints (Mesh& mesh, const std::set<uint32_t>& points) {
    const double turn = turnOf (mesh);

    for (const uint32_t point : points) {
	removePoint (mesh, point, turn);
    }

    compact (mesh);
}

void removeEdges (Mesh& mesh, const std::vector<Edge>& removed) {
    for (const auto& [a, b] : removed) {
	std::vector<size_t> faces;

	for (size_t f = 0; f < mesh.faces.size (); f++) {
	    const Face& face = mesh.faces[f];

	    for (size_t k = 0; k < face.size (); k++) {
		if (edgeOf (face[k], face[(k + 1) % face.size ()]) == edgeOf (a, b)) {
		    faces.push_back (f);
		}
	    }
	}

	if (faces.empty ()) {
	    continue;
	}

	// one face on both sides goes around something: without the edge it had a hole, which no polygon has
	if (faces.size () == 2 && faces[0] == faces[1]) {
	    continue;
	}

	if (faces.size () == 2) {
	    const auto from = [&mesh] (size_t f, uint32_t start, uint32_t end) {
		Face face = mesh.faces[f];
		size_t at = 0;

		while (edgeOf (face[at], face[(at + 1) % face.size ()]) != edgeOf (start, end)) {
		    at++;
		}

		size_t first = (at + 1) % face.size ();

		// the way round that does not use the edge itself
		if (face[at] == start) {
		    std::ranges::reverse (face);
		    first = face.size () - 1 - at;
		}

		std::ranges::rotate (face, face.begin () + static_cast<std::ptrdiff_t> (first));

		return face;
	    };
	    Face merged = from (faces[0], a, b);
	    const Face other = from (faces[1], b, a);

	    // both run from one end to the other, so one closes what the other opens
	    merged.insert (merged.end (), other.begin () + 1, other.end () - 1);
	    dropSpikes (merged);

	    if (areaOf (mesh, merged) * areaOf (mesh, mesh.faces[faces[0]]) < 0.0) {
		std::ranges::reverse (merged);
	    }

	    mesh.faces[faces[0]] = std::move (merged);
	    mesh.faces.erase (mesh.faces.begin () + static_cast<std::ptrdiff_t> (faces[1]));
	} else {
	    mesh.faces.erase (mesh.faces.begin () + static_cast<std::ptrdiff_t> (faces[0]));
	}
    }

    compact (mesh);
}

void removeFaces (Mesh& mesh, const std::set<size_t>& faces) {
    for (auto at = faces.rbegin (); at != faces.rend (); ++at) {
	if (*at < mesh.faces.size ()) {
	    mesh.faces.erase (mesh.faces.begin () + static_cast<std::ptrdiff_t> (*at));
	}
    }

    compact (mesh);
}

void removeInnerPoints (Mesh& mesh, const std::set<uint32_t>& selected) {
    std::set<uint32_t> inner = piecesWith (mesh, selected);

    for (const uint32_t point : borderPoints (mesh)) {
	inner.erase (point);
    }

    removePoints (mesh, inner);
}

void reducePoints (Mesh& mesh, const std::set<uint32_t>& selected) {
    if (mesh.points.size () < 5) {
	return;
    }

    std::vector<double> length (mesh.points.size (), 0.0);
    std::vector<int> count (mesh.points.size (), 0);

    for (const auto& [a, b] : edges (mesh)) {
	const double along = std::hypot (
	    double (mesh.points[a][0]) - mesh.points[b][0], double (mesh.points[a][1]) - mesh.points[b][1]
	);

	for (const uint32_t end : { a, b }) {
	    length[end] += along;
	    count[end]++;
	}
    }

    const std::set<uint32_t> border = borderPoints (mesh);
    std::vector<std::pair<double, uint32_t>> order;

    // the outline matters more than what is inside
    for (const uint32_t point : piecesWith (mesh, selected)) {
	order.emplace_back (length[point] / std::max (1, count[point]) * (border.contains (point) ? 2.0 : 1.0), point);
    }

    std::ranges::stable_sort (order, {}, &std::pair<double, uint32_t>::first);

    std::set<uint32_t> shortest;

    for (size_t k = 0; k < order.size () && k < std::max<size_t> (2, order.size () / 10); k++) {
	shortest.insert (order[k].second);
    }

    removePoints (mesh, shortest);
}

void openEdges (Mesh& mesh, const std::vector<Edge>& opened) {
    std::set<Edge> cut;
    std::set<uint32_t> ends;

    for (const auto& [a, b] : opened) {
	cut.insert (edgeOf (a, b));
	ends.insert ({ a, b });
    }

    const auto owners = facesOfEdges (mesh);
    int nextId = mesh.ids.empty () ? 1 : *std::ranges::max_element (mesh.ids) + 1;
    std::vector<Face> result = mesh.faces;

    for (const uint32_t point : ends) {
	std::vector<size_t> around;

	for (size_t f = 0; f < mesh.faces.size (); f++) {
	    if (std::ranges::find (mesh.faces[f], point) != mesh.faces[f].end ()) {
		around.push_back (f);
	    }
	}

	std::map<size_t, size_t> fan;

	for (const size_t f : around) {
	    fan[f] = f;
	}

	const auto root = [&fan] (size_t f) {
	    while (fan[f] != f) {
		f = fan[f];
	    }

	    return f;
	};

	std::optional<size_t> outside;

	// faces that still share an edge at this point keep sharing the point, and so do the ones along the border:
	// like in the original a point opens between two cuts, not between a cut and the border
	for (const auto& [edge, faces] : owners) {
	    if (edge.first != point && edge.second != point) {
		continue;
	    }

	    if (faces.size () == 1) {
		fan[root (faces[0])] = root (outside.value_or (faces[0]));
		outside = faces[0];
	    } else if (!cut.contains (edge)) {
		for (size_t k = 1; k < faces.size (); k++) {
		    fan[root (faces[k])] = root (faces[0]);
		}
	    }
	}

	std::map<size_t, uint32_t> copies;

	for (const size_t f : around) {
	    const size_t group = root (f);

	    if (!copies.contains (group)) {
		if (copies.empty ()) {
		    copies[group] = point;
		} else {
		    copies[group] = static_cast<uint32_t> (mesh.points.size ());
		    mesh.points.push_back (std::array<float, 2> (mesh.points[point]));
		    mesh.ids.push_back (nextId++);
		}
	    }

	    std::ranges::replace (result[f], point, copies[group]);
	}
    }

    mesh.faces = std::move (result);
}

bool addFace (Mesh& mesh, Face face) {
    const std::set<uint32_t> distinct (face.begin (), face.end ());

    if (face.size () < 3 || distinct.size () != face.size () || *distinct.rbegin () >= mesh.points.size ()
	|| crossesItself (mesh, face) || areaOf (mesh, face) == 0.0) {
	return false;
    }

    const auto owners = facesOfEdges (mesh);

    for (size_t k = 0; k < face.size (); k++) {
	const auto found = owners.find (edgeOf (face[k], face[(k + 1) % face.size ()]));

	if (found != owners.end () && found->second.size () > 1) {
	    return false;
	}
    }

    if (areaOf (mesh, face) * turnOf (mesh) < 0.0) {
	std::ranges::reverse (face);
    }

    mesh.faces.push_back (std::move (face));

    return true;
}

uint32_t addPoint (Mesh& mesh, std::array<float, 2> at) {
    mesh.ids.push_back (mesh.ids.empty () ? 1 : *std::ranges::max_element (mesh.ids) + 1);
    mesh.points.push_back (at);

    return static_cast<uint32_t> (mesh.points.size () - 1);
}

std::vector<std::array<uint32_t, 3>> triangles (const Mesh& mesh) {
    std::vector<std::array<uint32_t, 3>> list;

    for (const Face& face : mesh.faces) {
	triangulate (mesh, face, list);
    }

    return list;
}

std::pair<std::vector<int>, int> pieces (const Mesh& mesh) {
    std::vector<uint32_t> parent (mesh.points.size ());

    std::iota (parent.begin (), parent.end (), 0u);

    const auto root = [&parent] (uint32_t at) {
	while (parent[at] != at) {
	    at = parent[at] = parent[parent[at]];
	}

	return at;
    };

    for (const Face& face : mesh.faces) {
	for (const uint32_t point : face) {
	    parent[root (point)] = root (face[0]);
	}
    }

    std::map<uint32_t, int> number;
    std::vector<int> piece;

    piece.reserve (parent.size ());
    for (uint32_t i = 0; i < parent.size (); i++) {
	piece.push_back (number.try_emplace (root (i), static_cast<int> (number.size ())).first->second);
    }

    return { std::move (piece), static_cast<int> (number.size ()) };
}

namespace {
    json islandsOver (
	json groups, const Mesh& mesh, const std::vector<std::set<uint32_t>>& under,
	const PuppetAppearances::Sheet& sheet
    ) {
	const auto [piece, count] = pieces (mesh);

	for (json& group : groups) {
	    assignIslands (group, under, sheet);

	    if (!group.contains (PICKED)) {
		continue;
	    }

	    std::set<int> taken;

	    for (const char* list : { "vertexislands", "sourceislands" }) {
		std::set<int> named, islands;

		for (const json& id : listField (group[PICKED], list)) {
		    if (id.is_number_integer ()) {
			named.insert (id.get<int> ());
		    }
		}

		// a new face can join a piece of each list, a piece can not be in both
		for (size_t i = 0; i < piece.size (); i++) {
		    if (named.contains (mesh.ids[i]) && !taken.contains (FIRST_ISLAND + piece[i])) {
			islands.insert (FIRST_ISLAND + piece[i]);
		    }
		}

		if (stringField (group, "type") != "mesh") {
		    group[list] = islands;
		}

		taken.merge (islands);
	    }
	}

	return groups;
    }
}

json withIslands (json groups, const Mesh& mesh, const PuppetAppearances::Sheet& sheet) {
    return groups.empty () ? groups : islandsOver (std::move (groups), mesh, shapesUnder (mesh, sheet), sheet);
}

std::string islandProblem (const json& groups, const Mesh& mesh, const PuppetAppearances::Sheet& sheet) {
    if (mesh.empty () || !groups.is_array ()) {
	return {};
    }

    const auto under = shapesUnder (mesh, sheet);

    for (const json& group : islandsOver (groups, mesh, under, sheet)) {
	if (stringField (group, "type") != "mesh") {
	    if (group["vertexislands"].empty ()) {
		return "Assign the existing geometry to each appearance part.";
	    }

	    continue;
	}

	for (const json& appearance : group["appearances"]) {
	    const std::set<uint32_t> selected = labelsOf (appearance, sheet);
	    std::set<uint32_t> covered;

	    for (const auto& shapes : under) {
		if (!overlaps (shapes, selected)) {
		    continue;
		}

		if (!std::ranges::includes (selected, shapes)) {
		    return "A geometry island covers selected and unselected drawings. Select all its drawings or "
			   "split "
			   "its geometry.";
		}

		covered.insert (shapes.begin (), shapes.end ());
	    }

	    if (covered.empty () || covered != selected) {
		return "An appearance needs independent geometry for every selected drawing. Add its mesh in Edit "
		       "geometry.";
	    }
	}
    }

    return {};
}

void pickIslands (json& group, const std::set<int>& shared, const std::set<int>& source, const Mesh& mesh) {
    const auto [piece, count] = pieces (mesh);
    json picked = { { "vertexislands", json::array () }, { "sourceislands", json::array () } };

    for (size_t i = 0; i < piece.size (); i++) {
	const int island = FIRST_ISLAND + piece[i];

	if (shared.contains (island)) {
	    picked["vertexislands"].push_back (mesh.ids[i]);
	} else if (source.contains (island)) {
	    picked["sourceislands"].push_back (mesh.ids[i]);
	}
    }

    group[PICKED] = std::move (picked);
}

std::vector<size_t> nearestPoints (const std::vector<Point>& old, const std::vector<Point>& points) {
    std::vector<size_t> nearest;

    for (const auto& [x, y] : points) {
	const auto away = [x, y] (const Point& point) { return std::hypot (point[0] - x, point[1] - y); };

	nearest.push_back (static_cast<size_t> (std::ranges::min_element (old, {}, away) - old.begin ()));
    }

    return nearest;
}

json applied (json source, const Mesh& mesh, const PuppetPicture& picture) {
    json& puppet = source["puppet"];
    const auto [piece, count] = pieces (mesh);
    json vertices = json::array (), islands = json::array ();

    for (size_t i = 0; i < mesh.points.size (); i++) {
	const auto [x, y] = mesh.points[i];

	vertices.push_back (
	    { { "id", mesh.ids[i] },
	      { "position", ObjectTemplates::compactVector3 (x, y, 0.0f) },
	      { "offset", "0 0 0" },
	      { "uvs",
		ObjectTemplates::compactVector2 (
		    x / static_cast<float> (picture.width) + 0.5f, 0.5f - y / static_cast<float> (picture.height)
		) },
	      { "vertexisland", FIRST_ISLAND + piece[i] } }
	);
    }

    for (int k = 0; k < count; k++) {
	islands.push_back ({ { "clippingmaskid", 0 }, { "id", FIRST_ISLAND + k }, { "name", "" } });
    }

    puppet["vertices"] = std::move (vertices);
    puppet["faces"] = triangles (mesh);
    puppet["vertexislands"] = std::move (islands);
    puppet["vertexuniqueid"] = *std::ranges::max_element (mesh.ids);

    if (puppet.contains ("appearancegroups") && puppet["appearancegroups"].is_array ()) {
	puppet["appearancegroups"]
	    = withIslands (std::move (puppet["appearancegroups"]), mesh, PuppetAppearances::shapesOf (picture));

	for (json& group : puppet["appearancegroups"]) {
	    group.erase (PICKED);
	}
    }

    const json samples = PuppetWeightEditor (source, picture).samples ();

    for (size_t i = 0; i < samples.size (); i++) {
	puppet["vertices"][i]["indices"] = samples[i]["indices"];
	puppet["vertices"][i]["weights"] = samples[i]["weights"];
    }

    puppet["weights"] = samples;

    return source;
}

Coverage coverageOf (const json& group, const Mesh& mesh, const PuppetAppearances::Sheet& sheet, int padding) {
    const bool separate = stringField (group, "type") == "mesh";
    const Corners shared = separate ? Corners {} : cornersOf (mesh, islandsIn (group), sheet);
    Coverage result;

    for (const json& appearance : group.value ("appearances", json::array ())) {
	const Corners corners = separate ? cornersOf (mesh, islandsIn (appearance), sheet) : shared;
	const std::set<uint32_t> labels = labelsOf (appearance, sheet);
	const Point offset = separate ? Point {} : offsetOf (appearance);
	Box box, artwork;

	for (const uint32_t label : labels) {
	    const auto& shape = sheet.shapes[label - 1];

	    artwork.add (float (shape.x), float (shape.y));
	    artwork.add (float (shape.x + shape.width), float (shape.y + shape.height));
	}

	for (const auto& face : corners) {
	    for (const Point& point : face) {
		box.add (point[0] + offset[0], point[1] + offset[1]);
	    }
	}

	if (artwork.empty ()) {
	    continue;
	}

	const float margin = box.empty () ? static_cast<float> (padding) + 1.0f : 1.0f;

	if (box.empty ()) {
	    box = artwork;
	}

	int left = int (std::floor (box.x - margin)), top = int (std::floor (box.y - margin));
	int right = int (std::ceil (box.right + margin)), bottom = int (std::ceil (box.bottom + margin));

	result.unsafe = result.unsafe || left < 0 || top < 0 || right > sheet.width || bottom > sheet.height;
	left = std::max (0, left);
	top = std::max (0, top);
	right = std::min (sheet.width, right);
	bottom = std::min (sheet.height, bottom);

	if (int64_t { right - left } * (bottom - top) > MOST_PIXELS) {
	    result.unverified = true;
	    continue;
	}

	const auto labelAt = [&sheet] (int x, int y) {
	    return sheet.labels[static_cast<size_t> (y) * static_cast<size_t> (sheet.width) + static_cast<size_t> (x)];
	};

	for (int y = top; y < bottom && !result.unsafe; y++) {
	    for (int x = left; x < right && !result.unsafe; x++) {
		result.unsafe = labelAt (x, y) != 0 && !labels.contains (labelAt (x, y));
	    }
	}

	if (corners.empty ()) {
	    continue;
	}

	Raster raster (int (artwork.x), int (artwork.y), int (artwork.right), int (artwork.bottom));

	for (auto face : corners) {
	    for (Point& point : face) {
		point = { point[0] + offset[0], point[1] + offset[1] };
	    }

	    raster.fill (face);
	}

	for (int y = int (artwork.y); y < int (artwork.bottom) && !result.overflow; y++) {
	    for (int x = int (artwork.x); x < int (artwork.right) && !result.overflow; x++) {
		result.overflow = labels.contains (labelAt (x, y)) && !raster.covers (x, y);
	    }
	}
    }

    return result;
}
}
