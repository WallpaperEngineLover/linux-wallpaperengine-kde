#include "PuppetSplice.h"

#include <cmath>
#include <map>
#include <sstream>
#include <vector>

#include "AssetJson.h"

using nlohmann::json;

namespace WallpaperEngine::Editor::PuppetSplice {
namespace {
    struct Vec {
	float x = 0.0f;
	float y = 0.0f;
    };

    float dot (Vec a, Vec b) { return a.x * b.x + a.y * b.y; }
    Vec sum (Vec a, Vec b) { return { a.x + b.x, a.y + b.y }; }

    Vec unit (Vec a) {
	const float inverse = 1.0f / std::sqrt (dot (a, a));

	return { a.x * inverse, a.y * inverse };
    }

    // a quarter turn clockwise
    Vec side (Vec a) { return { a.y, -a.x }; }

    Vec vectorOf (const json& vertex, const char* key) {
	std::istringstream text (stringField (vertex, key));
	Vec at;

	text.imbue (std::locale::classic ());
	text >> at.x >> at.y;

	return at;
    }

    // the compiler cuts the mesh with its points moved by hand
    Vec positionOf (const json& vertex) { return sum (vectorOf (vertex, "position"), vectorOf (vertex, "offset")); }

    std::vector<int64_t> idsIn (const json& vertex, const char* key) {
	std::vector<int64_t> ids;

	if (const auto found = vertex.find (key); found != vertex.end () && found->is_array ()) {
	    for (const json& id : *found) {
		if (id.is_number_integer ()) {
		    ids.push_back (id.get<int64_t> ());
		}
	    }
	}

	return ids;
    }

    std::vector<Vec> clockwise (const std::vector<Vec>& cuts) {
	std::map<float, Vec> turned { { 1.0f, cuts[0] } };

	for (size_t k = 1; k < cuts.size (); k++) {
	    const float toward = dot (cuts[0], cuts[k]) * 0.5f + 0.5f;
	    const float across = dot (side (cuts[0]), cuts[k]);

	    turned[static_cast<float> ((across > 0.0f) - (across < 0.0f)) * toward] = cuts[k];
	}

	std::vector<Vec> order { cuts[0] };

	for (auto at = std::next (turned.rbegin ()); at != turned.rend (); ++at) {
	    order.push_back (at->second);
	}

	return order;
    }

    std::vector<Vec> sectors (const std::vector<Vec>& cuts) {
	std::vector<Vec> middles;

	for (size_t k = 0; k < cuts.size (); k++) {
	    const Vec across = side (cuts[k]);
	    Vec middle = sum (cuts[k], cuts[(k + 1) % cuts.size ()]);

	    if (dot (middle, middle) < 0.001f || dot (across, middle) <= 0.0f) {
		middle = across;
	    }

	    middles.push_back (unit (middle));
	}

	return middles;
    }
}

json opened (json puppet, std::vector<size_t>* origins) {
    if (origins != nullptr) {
	origins->clear ();
    }

    if (listField (puppet, "spliceedges").empty () || listField (puppet, "vertices").empty ()
	|| listField (puppet, "faces").empty ()) {
	return puppet;
    }

    json& vertices = puppet["vertices"];
    json& faces = puppet["faces"];
    const size_t count = vertices.size ();
    std::vector<Vec> points;
    std::map<int64_t, size_t> place;
    std::map<size_t, size_t> origin;
    std::vector<json> copies;

    for (size_t v = 0; v < count; v++) {
	points.push_back (positionOf (vertices[v]));
	place.emplace (numberField<int64_t> (vertices[v], "id", static_cast<int64_t> (v)), v);
	origin[v] = v;
    }

    for (size_t v = 0; v < count; v++) {
	const std::vector<int64_t> beside = idsIn (vertices[v], "adjacentvertexids");
	const std::vector<int64_t> twins = idsIn (vertices[v], "duplicatedvertices");

	vertices[v].erase ("adjacentvertexids");
	vertices[v].erase ("duplicatedvertices");

	if (beside.empty () || twins.empty ()) {
	    continue;
	}

	const size_t before = copies.size ();

	for (const int64_t id : twins) {
	    // the real compiler files a copy under its number among the copies, not under its place in the mesh: the
	    // faces at the first points are measured from the wrong corner then, and its files show it
	    origin[copies.size ()] = v;
	    copies.push_back (vertices[v]);

	    if (origins != nullptr) {
		origins->push_back (v);
	    }

	    copies.back ()["id"] = id;
	}

	std::vector<Vec> cuts;

	for (const int64_t id : beside) {
	    const auto found = place.find (id);

	    if (found == place.end ()) {
		break;
	    }

	    const Vec end = points[found->second];

	    cuts.push_back (unit ({ end.x - points[v].x, end.y - points[v].y }));
	}

	if (cuts.size () != beside.size () || twins.size () != beside.size () - 1) {
	    continue;
	}

	const std::vector<Vec> middles = sectors (clockwise (cuts));

	for (json& face : faces) {
	    if (!face.is_array () || face.size () != 3) {
		continue;
	    }

	    int corner = -1;

	    for (int k = 0; k < 3; k++) {
		if (face[static_cast<size_t> (k)] == v) {
		    corner = k;
		}
	    }

	    if (corner < 0) {
		continue;
	    }

	    Vec middle = points[v];

	    for (int k = 0; k < 3; k++) {
		if (k != corner) {
		    middle = sum (middle, points[origin[face[static_cast<size_t> (k)].get<size_t> ()]]);
		}
	    }

	    const Vec toward = unit ({ middle.x / 3.0f - points[v].x, middle.y / 3.0f - points[v].y });
	    std::map<float, size_t> nearest;

	    for (size_t k = 0; k < middles.size (); k++) {
		nearest[dot (middles[k], toward)] = k;
	    }

	    if (const size_t sector = nearest.rbegin ()->second; sector > 0) {
		face[static_cast<size_t> (corner)] = count + before + sector - 1;
	    }
	}
    }

    for (json& copy : copies) {
	vertices.push_back (std::move (copy));
    }

    for (const char* key : { "spliceedges", "duplicatedvertices" }) {
	puppet.erase (key);
    }

    return puppet;
}
}
