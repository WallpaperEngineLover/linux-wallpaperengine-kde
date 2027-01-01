#include "AnimationGraphWriter.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

#include <nlohmann/json.hpp>

#include "AssetJson.h"
#include "ByteOut.h"

using json = nlohmann::json;

namespace WallpaperEngine::Editor {
namespace {
    constexpr double epsilon = 1.0e-12;

    using Points = std::vector<std::array<double, 2>>;
    using Triangle = std::array<uint32_t, 3>;

    [[noreturn]] void refuse (const std::string& why) { throw std::runtime_error ("animation graph: " + why); }

    // ids are whole numbers or strings of digits without a leading zero
    std::optional<uint64_t> idOf (const json& value) {
	if (!value.is_string ()) {
	    return wholeNumber (value);
	}

	const auto& text = value.get_ref<const std::string&> ();

	if (text.empty () || text[0] == '0'
	    || !std::ranges::all_of (text, [] (char c) { return c >= '0' && c <= '9'; })) {
	    return std::nullopt;
	}

	uint64_t result = 0;

	for (const char c : text) {
	    const auto digit = static_cast<uint64_t> (c - '0');

	    if (result > (UINT64_MAX - digit) / 10) {
		return std::nullopt;
	    }

	    result = result * 10 + digit;
	}

	return result;
    }

    uint64_t requireId (const json& object) {
	const auto id = object.contains ("id") ? idOf (object["id"]) : std::nullopt;

	if (!id.has_value () || *id == 0) {
	    refuse ("bad id");
	}

	return *id;
    }

    // names lose the white space around them in a model json and stay as they are in an .osmodel; an empty one is none
    std::string nameOf (const json& object, NameStyle style) {
	if (!object.is_object () || !object.contains ("name") || !object["name"].is_string ()) {
	    return {};
	}

	const auto& text = object["name"].get_ref<const std::string&> ();

	if (style == NameStyle::AsWritten) {
	    return text;
	}

	constexpr const char* space = " \t\n\v\f\r";
	const size_t first = text.find_first_not_of (space);

	return first == std::string::npos ? std::string ()
					  : text.substr (first, text.find_last_not_of (space) - first + 1);
    }

    std::string requireName (const json& object, NameStyle style) {
	std::string name = nameOf (object, style);

	if (name.empty ()) {
	    refuse ("no name");
	}

	return name;
    }

    // every entry of a list that shares its id or its name with another one is refused, not only the later one
    class Repeated {
    public:
	Repeated (const json& list, NameStyle style) {
	    for (const json& entry : list) {
		if (!entry.is_object ()) {
		    continue;
		}

		if (const auto id = entry.contains ("id") ? idOf (entry["id"]) : std::nullopt; id.value_or (0) != 0) {
		    m_ids[*id]++;
		}

		if (std::string name = nameOf (entry, style); !name.empty ()) {
		    m_names[std::move (name)]++;
		}
	    }
	}

	void check (uint64_t id, const std::string& name) const {
	    if (m_ids.at (id) != 1 || m_names.at (name) != 1) {
		refuse ("an id or a name twice");
	    }
	}

    private:
	std::map<uint64_t, int> m_ids;
	std::map<std::string, int> m_names;
    };

    void requireKey (const json& object, const char* key) {
	if (!object.contains (key)) {
	    refuse (std::string ("no ") + key);
	}
    }

    struct Source {
	float duration = 0.0f;
	std::set<std::string> markers;
    };

    float floatField (const json& object, const char* key, float fallback = 0.0f) {
	if (!object.contains (key)) {
	    return fallback;
	}

	if (!object[key].is_number ()) {
	    refuse (std::string ("bad ") + key);
	}

	return object[key].get<float> ();
    }

    float offsetField (const json& object, const char* key) {
	return object.contains (key) && object[key].is_null () ? 0.0f : floatField (object, key);
    }

    uint32_t uintField (const json& object, const char* key) {
	if (!object.contains (key)) {
	    return 0;
	}

	const auto value = object[key].is_number () ? idOf (object[key]) : std::nullopt;

	if (!value.has_value () || *value > UINT32_MAX) {
	    refuse (std::string ("bad ") + key);
	}

	return static_cast<uint32_t> (*value);
    }

    template <typename Index> int32_t indexOf (const Index& index, uint64_t id) {
	const auto found = index.find (id);
	return found == index.end () ? -1 : static_cast<int32_t> (found->second);
    }

    void put64 (std::vector<uint8_t>& out, uint64_t value) {
	put32 (out, static_cast<uint32_t> (value));
	put32 (out, static_cast<uint32_t> (value >> 32));
    }

    struct Parameter {
	uint64_t id;
	std::string name;
	float defaultValue, minimum, maximum;
    };

    struct Sample {
	uint32_t clip;
	float x, y;
    };

    // the compiler's helpers in the flip pass, with its float / double mix kept: triangle quality 4 sqrt (3) area /
    // the squared edge lengths, the smaller / larger area of two triangles, the squared distance of a point to a
    // segment
    float quality (const Points& p, const Triangle& t) {
	const auto& a = p[t[0]];
	const auto& b = p[t[1]];
	const auto& c = p[t[2]];
	const double abx = b[0] - a[0];
	const double bcx = c[0] - b[0];
	const double aby = b[1] - a[1];
	const double bcy = c[1] - b[1];
	const double cax = a[0] - c[0];
	const double cay = a[1] - c[1];
	const auto abxf = static_cast<float> (abx);
	const auto abyf = static_cast<float> (aby);
	const float lengths = (static_cast<float> (bcy * bcy) + static_cast<float> (bcx * bcx))
	    + (abyf * abyf + abxf * abxf) + (static_cast<float> (cay * cay) + static_cast<float> (cax * cax));

	if (!(lengths > 0.0f)) {
	    return 0.0f;
	}

	const auto area = static_cast<float> (std::fabs ((c[1] - a[1]) * abx - (c[0] - a[0]) * aby));
	const auto half = static_cast<float> (area * 0.5);
	return static_cast<float> (half * 6.9282031) / lengths;
    }

    double cross (const Points& p, uint32_t a, uint32_t b, uint32_t c) {
	return (p[c][1] - p[a][1]) * (p[b][0] - p[a][0]) - (p[b][1] - p[a][1]) * (p[c][0] - p[a][0]);
    }

    float areaRatio (const Points& p, const Triangle& first, const Triangle& second) {
	const double one = std::fabs (cross (p, first[0], first[1], first[2])) * 0.5;
	const float two = static_cast<float> (std::fabs (cross (p, second[0], second[1], second[2]))) * 0.5f;
	const float larger = std::fmax (two, static_cast<float> (one));

	if (larger <= 0.0f) {
	    return 0.0f;
	}

	return std::fmin (two, static_cast<float> (one)) / larger;
    }

    float segmentDistance (
	const std::array<double, 2>& point, const std::array<double, 2>& a, const std::array<double, 2>& b
    ) {
	const double dx = b[0] - a[0];
	const double dy = b[1] - a[1];
	const float length = static_cast<float> (dy * dy) + static_cast<float> (dx * dx);

	if (length > 0.0f) {
	    const auto py = static_cast<float> (point[1] - a[1]);
	    const double px = point[0] - a[0];
	    float t = std::fmin ((static_cast<float> (py * dy) + static_cast<float> (px * dx)) / length, 1.0f);

	    if (!(t >= 0.0f)) {
		t = 0.0f;
	    }

	    const float ry = py - static_cast<float> (t * dy);
	    const auto rx = static_cast<float> (px - static_cast<float> (t * dx));
	    return ry * ry + rx * rx;
	}

	const auto ry = static_cast<float> (a[1] - point[1]);
	const double rx = a[0] - point[0];
	return ry * ry + static_cast<float> (rx * rx);
    }

    std::optional<Triangle> oriented (const Points& p, uint32_t a, uint32_t b, uint32_t c) {
	const double turn = cross (p, a, b, c);

	if (std::fabs (turn) <= epsilon) {
	    return std::nullopt;
	}

	return turn > 0.0 ? Triangle { a, b, c } : Triangle { a, c, b };
    }

    using EdgeKey = std::pair<uint32_t, uint32_t>;

    EdgeKey edgeOf (uint32_t a, uint32_t b) { return { std::min (a, b), std::max (a, b) }; }

    // Bowyer-Watson in the input order inside the triangle (-16, -1), (0.5, 16), (17, -1)
    std::optional<std::vector<Triangle>> bowyerWatson (Points& p, uint32_t count) {
	p.push_back ({ -16.0, -1.0 });
	p.push_back ({ 0.5, 16.0 });
	p.push_back ({ 17.0, -1.0 });

	std::vector<Triangle> triangles { { count, count + 1, count + 2 } };

	for (uint32_t index = 0; index < count; index++) {
	    const auto& point = p[index];
	    std::vector<bool> bad (triangles.size (), false);
	    std::map<EdgeKey, uint32_t> edges;

	    for (size_t k = 0; k < triangles.size (); k++) {
		const auto& t = triangles[k];
		const auto& a = p[t[0]];
		const auto& b = p[t[1]];
		const auto& c = p[t[2]];
		const double ax = a[0] - point[0];
		const double ay = a[1] - point[1];
		const double bx = b[0] - point[0];
		const double by = b[1] - point[1];
		const double cx = c[0] - point[0];
		const double cy = c[1] - point[1];
		const double inCircle = (cy * bx - cx * by) * (ay * ay + ax * ax)
		    - (by * by + bx * bx) * (cy * ax - cx * ay) + (cy * cy + cx * cx) * (by * ax - bx * ay);
		const double orientation = (c[1] - a[1]) * (b[0] - a[0]) - (b[1] - a[1]) * (c[0] - a[0]);
		const bool outside = orientation <= 0.0 ? inCircle > epsilon : inCircle < -epsilon;

		if (!outside) {
		    bad[k] = true;
		    edges[edgeOf (t[0], t[1])]++;
		    edges[edgeOf (t[1], t[2])]++;
		    edges[edgeOf (t[0], t[2])]++;
		}
	    }

	    std::vector<Triangle> next;

	    for (size_t k = 0; k < triangles.size (); k++) {
		if (!bad[k]) {
		    next.push_back (triangles[k]);
		}
	    }

	    bool added = false;

	    for (const auto& [edge, uses] : edges) {
		if (uses != 1) {
		    continue;
		}

		const auto& e0 = p[edge.first];
		const auto& e1 = p[edge.second];
		const double side = (point[1] - e0[1]) * (e1[0] - e0[0]) - (e1[1] - e0[1]) * (point[0] - e0[0]);

		if (std::fabs (side) > epsilon) {
		    next.push_back (
			side < 0.0 ? Triangle { edge.second, edge.first, index }
				   : Triangle { edge.first, edge.second, index }
		    );
		    added = true;
		}
	    }

	    if (!added) {
		return std::nullopt;
	    }

	    triangles = std::move (next);
	}

	std::vector<Triangle> kept;

	for (const auto& t : triangles) {
	    if (t[0] < count && t[1] < count && t[2] < count) {
		kept.push_back (t);
	    }
	}

	p.resize (count);
	return kept;
    }

    void flipTowardsSeed (const Points& p, uint32_t seed, std::vector<Triangle>& triangles) {
	if (seed >= p.size ()) {
	    return;
	}

	const auto& origin = p[seed];

	while (true) {
	    struct EdgeUse {
		std::array<uint32_t, 2> triangles { 0, 0 };
		uint32_t count = 0;
	    };
	    std::map<EdgeKey, EdgeUse> edges;

	    for (uint32_t k = 0; k < triangles.size (); k++) {
		for (int corner = 0; corner < 3; corner++) {
		    auto& use = edges[edgeOf (triangles[k][corner], triangles[k][(corner + 1) % 3])];

		    if (use.count < 2) {
			use.triangles[use.count] = k;
		    }

		    use.count++;
		}
	    }

	    struct Flip {
		Triangle first, second;
		uint32_t firstIndex, secondIndex;
		float gain, quality, area;
		bool touchesSeed;
		uint32_t low, high;
	    };
	    std::optional<Flip> best;

	    for (const auto& [edge, use] : edges) {
		if (use.count != 2 || edge.first == seed || edge.second == seed) {
		    continue;
		}

		const auto opposite = [&edge] (const Triangle& t) -> int64_t {
		    for (const uint32_t corner : t) {
			if (corner != edge.first && corner != edge.second) {
			    return corner;
			}
		    }

		    return -1;
		};
		const Triangle& t0 = triangles[use.triangles[0]];
		const Triangle& t1 = triangles[use.triangles[1]];
		const int64_t o0 = opposite (t0);
		const int64_t o1 = opposite (t1);

		if (o0 == -1 || o1 == -1 || o0 == o1) {
		    continue;
		}

		const auto a = static_cast<uint32_t> (o0);
		const auto b = static_cast<uint32_t> (o1);
		const auto& e0 = p[edge.first];
		const auto& e1 = p[edge.second];
		const auto& pa = p[a];
		const auto& pb = p[b];
		const double ey = e1[1] - e0[1];
		const double ex = e1[0] - e0[0];
		const double aby = pb[1] - pa[1];
		const double sideA = (pa[1] - e0[1]) * ex - ey * (pa[0] - e0[0]);
		const double sideB = (pb[1] - e0[1]) * ex - ey * (pb[0] - e0[0]);
		const double side0 = (e0[1] - pa[1]) * (pb[0] - pa[0]) - aby * (e0[0] - pa[0]);
		const double side1 = (e1[1] - pa[1]) * (pb[0] - pa[0]) - aby * (e1[0] - pa[0]);
		const bool apart = (sideA > epsilon && sideB < -epsilon) || (sideB > epsilon && sideA < -epsilon);
		const bool crossing = (side0 > epsilon && side1 < -epsilon) || (side1 > epsilon && side0 < -epsilon);

		if (!apart || !crossing) {
		    continue;
		}

		const auto first = oriented (p, a, b, edge.first);
		const auto second = oriented (p, b, a, edge.second);

		if (!first.has_value () || !second.has_value ()) {
		    continue;
		}

		const float before = std::min (quality (p, t0), quality (p, t1));
		const float after = quality (p, quality (p, *first) <= quality (p, *second) ? *first : *second);

		if (static_cast<float> (before * 0.80000001f) > static_cast<float> (after + epsilon)) {
		    continue;
		}

		const float area = areaRatio (p, *first, *second);

		if (static_cast<float> (areaRatio (p, t0, t1) * 0.5f) > static_cast<float> (area + epsilon)) {
		    continue;
		}

		const uint32_t low = std::min (a, b);
		const uint32_t high = std::max (a, b);
		const float was = segmentDistance (origin, e0, e1);
		const float now = segmentDistance (origin, p[low], p[high]);

		if (static_cast<float> (now + epsilon) >= was) {
		    continue;
		}

		const Flip flip { *first,
				  *second,
				  use.triangles[0],
				  use.triangles[1],
				  was - now,
				  after,
				  area,
				  low == seed || high == seed,
				  low,
				  high };
		bool take = !best.has_value ();

		if (!take) {
		    if (flip.touchesSeed != best->touchesSeed) {
			take = flip.touchesSeed;
		    } else if (flip.gain > static_cast<float> (best->gain + epsilon)) {
			take = true;
		    } else if (best->gain > static_cast<float> (flip.gain + epsilon)) {
			take = false;
		    } else if (flip.quality > static_cast<float> (best->quality + epsilon)) {
			take = true;
		    } else if (best->quality > static_cast<float> (flip.quality + epsilon)) {
			take = false;
		    } else if (flip.area > static_cast<float> (best->area + epsilon)) {
			take = true;
		    } else if (best->area > static_cast<float> (flip.area + epsilon)) {
			take = false;
		    } else {
			take = std::tie (flip.low, flip.high) < std::tie (best->low, best->high);
		    }
		}

		if (take) {
		    best = flip;
		}
	    }

	    if (!best.has_value ()) {
		return;
	    }

	    triangles[best->firstIndex] = best->first;
	    triangles[best->secondIndex] = best->second;
	}
    }

    std::vector<std::array<uint32_t, 2>> outlineOf (const Points& p) {
	std::vector<uint32_t> order (p.size ());

	for (uint32_t i = 0; i < order.size (); i++) {
	    order[i] = i;
	}

	std::ranges::sort (order, [&p] (uint32_t a, uint32_t b) {
	    return std::tie (p[a][0], p[a][1], a) < std::tie (p[b][0], p[b][1], b);
	});

	std::vector<uint32_t> hull;

	for (const uint32_t index : order) {
	    while (hull.size () >= 2 && cross (p, hull[hull.size () - 2], hull.back (), index) <= epsilon) {
		hull.pop_back ();
	    }

	    hull.push_back (index);
	}

	const size_t lower = hull.size ();

	for (size_t k = order.size () - 1; k-- > 0;) {
	    while (hull.size () > lower && cross (p, hull[hull.size () - 2], hull.back (), order[k]) <= epsilon) {
		hull.pop_back ();
	    }

	    hull.push_back (order[k]);
	}

	if (!hull.empty ()) {
	    hull.pop_back ();
	}

	std::vector<std::array<uint32_t, 2>> outline;

	if (hull.size () < 3) {
	    return outline;
	}

	for (size_t i = 0; i < hull.size (); i++) {
	    const auto& a = p[hull[i]];
	    const auto& b = p[hull[(i + 1) % hull.size ()]];
	    const double dx = b[0] - a[0];
	    const double dy = b[1] - a[1];
	    std::vector<std::pair<double, uint32_t>> along;

	    for (uint32_t j = 0; j < p.size (); j++) {
		const double py = p[j][1] - a[1];
		const double px = p[j][0] - a[0];

		if (std::fabs (py * dx - dy * px) <= epsilon) {
		    const double t = (py * dy + px * dx) / (dy * dy + dx * dx);

		    if (t >= -epsilon && t <= 1.000000000001) {
			along.emplace_back (t, j);
		    }
		}
	    }

	    std::ranges::sort (along);

	    for (size_t k = 1; k < along.size (); k++) {
		outline.push_back ({ along[k - 1].second, along[k].second });
	    }
	}

	return outline;
    }

    Parameter readParameter (const json& entry) {
	if (!entry.is_object ()) {
	    refuse ("a parameter is not an object");
	}

	for (const char* key : { "default", "minimum", "maximum" }) {
	    requireKey (entry, key);
	}

	Parameter parameter { requireId (entry), requireName (entry, NameStyle::Trimmed), floatField (entry, "default"),
			      floatField (entry, "minimum"), floatField (entry, "maximum") };

	if (!(parameter.minimum < parameter.maximum) || !std::isfinite (parameter.minimum)
	    || !std::isfinite (parameter.maximum) || !(parameter.defaultValue >= parameter.minimum)
	    || !(parameter.defaultValue <= parameter.maximum)) {
	    refuse ("parameter range");
	}

	return parameter;
    }

    // the compiler drops a machine, parameter or blend animation it refuses and keeps the others; what refers to a
    // dropped one is refused in turn
    template <typename Write> uint32_t writeKept (std::vector<uint8_t>& out, const json& list, const Write& write) {
	const size_t countAt = out.size ();
	uint32_t kept = 0;

	put32 (out, 0);

	for (const json& entry : list) {
	    std::vector<uint8_t> item;

	    try {
		write (item, entry, kept);
	    } catch (const std::runtime_error&) {
		continue;
	    }

	    out.insert (out.end (), item.begin (), item.end ());
	    kept++;
	}

	out[countAt] = static_cast<uint8_t> (kept);
	out[countAt + 1] = static_cast<uint8_t> (kept >> 8);
	out[countAt + 2] = static_cast<uint8_t> (kept >> 16);
	out[countAt + 3] = static_cast<uint8_t> (kept >> 24);
	return kept;
    }

    // the clip of the sample at the first input sample's position, which stands for the blend's length and markers
    uint32_t writeBlend (
	std::vector<uint8_t>& out, const json& entry, const std::map<uint64_t, uint32_t>& clips,
	const std::map<uint64_t, uint32_t>& parameterIndex, const std::vector<Parameter>& parameters
    ) {
	if (!entry.is_object ()) {
	    refuse ("a blend animation is not an object");
	}

	const uint64_t id = requireId (entry);
	const std::string name = requireName (entry, NameStyle::Trimmed);

	requireKey (entry, "type");

	const uint32_t type = uintField (entry, "type");
	const json& ids = listField (entry, "parameters");

	if (type > 1 || ids.size () != type + 1) {
	    refuse ("blend animation type or parameters");
	}

	std::array<int32_t, 2> axes { -1, -1 };

	for (size_t axis = 0; axis < ids.size (); axis++) {
	    const auto parameterId = idOf (ids[axis]);
	    axes[axis] = parameterId.has_value () ? indexOf (parameterIndex, *parameterId) : -1;

	    if (axes[axis] < 0) {
		refuse ("unknown blend parameter");
	    }
	}

	if (type == 1 && axes[0] == axes[1]) {
	    refuse ("both blend axes on one parameter");
	}

	std::vector<Sample> samples;

	for (const json& sample : listField (entry, "samples")) {
	    const auto animation
		= sample.is_object () && sample.contains ("animation") ? idOf (sample["animation"]) : std::nullopt;
	    const int32_t clip = animation.has_value () ? indexOf (clips, *animation) : -1;

	    if (clip < 0) {
		refuse ("unknown blend sample animation");
	    }

	    for (const char* key : type == 0 ? std::vector { "threshold" } : std::vector { "x", "y" }) {
		requireKey (sample, key);
	    }

	    const float x = floatField (sample, type == 0 ? "threshold" : "x");
	    const float y = type == 0 ? 0.0f : floatField (sample, "y");

	    if (!std::isfinite (x) || !std::isfinite (y)) {
		refuse ("blend sample position");
	    }

	    samples.push_back ({ static_cast<uint32_t> (clip), x, y });
	}

	if (samples.empty () || (type == 1 && samples.size () < 3)) {
	    refuse ("too few blend samples");
	}

	const Sample first = samples.front ();

	std::ranges::sort (samples, [] (const Sample& a, const Sample& b) {
	    return std::tie (a.x, a.y, a.clip) < std::tie (b.x, b.y, b.clip);
	});

	uint32_t reference = 0;

	for (uint32_t i = 0; i < samples.size (); i++) {
	    if (i > 0 && samples[i - 1].x == samples[i].x && (type == 0 || samples[i - 1].y == samples[i].y)) {
		refuse ("two blend samples at one place");
	    }

	    if (samples[i].x == first.x && samples[i].y == first.y) {
		reference = i;
	    }
	}

	const Parameter& px = parameters[static_cast<size_t> (axes[0])];

	for (const Sample& sample : samples) {
	    if (px.minimum > sample.x || sample.x > px.maximum) {
		refuse ("blend sample outside its parameter's range");
	    }

	    if (type == 1) {
		const Parameter& py = parameters[static_cast<size_t> (axes[1])];

		if (py.minimum > sample.y || sample.y > py.maximum) {
		    refuse ("blend sample outside its parameter's range");
		}
	    }
	}

	BlendTriangulation shape;

	if (type == 1) {
	    const Parameter& py = parameters[static_cast<size_t> (axes[1])];
	    const float rangeX = px.maximum - px.minimum;
	    const float rangeY = py.maximum - py.minimum;
	    Points points;

	    for (const Sample& sample : samples) {
		points.push_back ({ (sample.x - px.minimum) / rangeX, (sample.y - py.minimum) / rangeY });
	    }

	    // the compiler keeps x in double and rounds y to float
	    const double defaultX = static_cast<double> (px.defaultValue - px.minimum) / static_cast<double> (rangeX);
	    const auto defaultY = static_cast<float> (static_cast<double> (py.defaultValue - py.minimum) / rangeY);
	    uint32_t seed = 0;
	    float nearest = 0.0f;

	    for (uint32_t i = 0; i < points.size (); i++) {
		const double dx = points[i][0] - defaultX;
		const double dy = points[i][1] - defaultY;
		const float distance = static_cast<float> (dy * dy) + static_cast<float> (dx * dx);

		if (i == 0 || nearest > distance) {
		    nearest = distance;
		    seed = i;
		}
	    }

	    auto built = triangulateBlend (points, seed);

	    if (!built.has_value () || built->triangles.empty () || built->outline.size () < 3) {
		refuse ("blend samples that make no triangles");
	    }

	    shape = std::move (*built);
	}

	put64 (out, id);
	putText (out, name);
	put32 (out, type);
	put32 (out, static_cast<uint32_t> (axes[0]));
	put32 (out, static_cast<uint32_t> (axes[1]));
	put32 (out, static_cast<uint32_t> (samples.size ()));
	put32 (out, reference);
	put32 (out, static_cast<uint32_t> (shape.triangles.size ()));
	put32 (out, static_cast<uint32_t> (shape.outline.size ()));

	for (const Sample& sample : samples) {
	    put32 (out, sample.clip);
	    putFloat (out, sample.x);
	    putFloat (out, sample.y);
	}

	for (const auto& triangle : shape.triangles) {
	    for (const uint32_t corner : triangle) {
		put32 (out, corner);
	    }
	}

	for (const auto& edge : shape.outline) {
	    put32 (out, edge[0]);
	    put32 (out, edge[1]);
	}

	return samples[reference].clip;
    }

    void writeMachine (
	std::vector<uint8_t>& out, const json& machine, const std::map<uint64_t, uint32_t>& clips,
	const std::map<uint64_t, uint32_t>& blends, const std::vector<Source>& clipSources,
	const std::vector<Source>& blendSources, NameStyle style
    ) {
	if (!machine.is_object ()) {
	    refuse ("a state machine is not an object");
	}

	const std::string machineName = requireName (machine, style);
	const json& targets = listField (machine, "targets");
	const json& states = listField (machine, "states");
	const json& transitions = listField (machine, "transitions");

	if (targets.empty () || states.empty () || !machine.contains ("transitions")
	    || !machine["transitions"].is_array ()) {
	    refuse ("a state machine without targets, states or transitions");
	}

	const Repeated repeatedTargets (targets, style);
	const Repeated repeatedStates (states, style);

	std::map<uint64_t, uint32_t> targetIndex;
	std::map<uint64_t, uint32_t> stateIndex;

	for (uint32_t i = 0; i < targets.size (); i++) {
	    const uint64_t id = requireId (targets[i]);

	    repeatedTargets.check (id, requireName (targets[i], style));
	    targetIndex[id] = i;
	}

	for (uint32_t i = 0; i < states.size (); i++) {
	    const uint64_t id = requireId (states[i]);

	    repeatedStates.check (id, requireName (states[i], style));
	    stateIndex[id] = i;
	}

	const auto lookup = [] (const std::map<uint64_t, uint32_t>& index, const json& object, const char* key) {
	    const auto id = object.contains (key) ? idOf (object[key]) : std::nullopt;
	    const int32_t found = id.has_value () ? indexOf (index, *id) : -1;

	    if (found < 0) {
		refuse (std::string ("unknown ") + key);
	    }

	    return found;
	};

	struct Transition {
	    uint64_t id;
	    uint32_t target, destination, flags;
	    float blend, weight, destinationOffset, exitOffset;
	    std::string marker;
	};

	// a transition with several sources is written once per source state, a state's transitions in the order of
	// (target, id); an automatic one (no target) has a single source
	std::vector<std::vector<Transition>> perState (states.size ());
	std::set<uint64_t> transitionIds;

	for (const json& transition : transitions) {
	    if (!transition.is_object ()) {
		refuse ("a transition is not an object");
	    }

	    for (const char* key : { "target", "blendduration", "weight", "flags" }) {
		requireKey (transition, key);
	    }

	    if (transition.contains ("exitmarker") && !transition["exitmarker"].is_null ()
		&& !transition["exitmarker"].is_string ()) {
		refuse ("exit marker");
	    }

	    // an .osmodel's automatic successors are numbered by the reader and may share a transition's id
	    if (!transitionIds.insert (requireId (transition)).second && style == NameStyle::Trimmed) {
		refuse ("a transition id twice");
	    }

	    const json& sources = listField (transition, "sources");
	    const bool automatic = transition["target"].is_null ();

	    if (sources.empty () || (automatic && sources.size () != 1)) {
		refuse ("transition sources");
	    }

	    Transition out { requireId (transition),
			     automatic ? UINT32_MAX
				       : static_cast<uint32_t> (lookup (targetIndex, transition, "target")),
			     static_cast<uint32_t> (lookup (stateIndex, transition, "destination")),
			     uintField (transition, "flags"),
			     floatField (transition, "blendduration"),
			     floatField (transition, "weight", 1.0f),
			     offsetField (transition, "destinationoffset"),
			     offsetField (transition, "exitoffset"),
			     stringField (transition, "exitmarker") };
	    const uint32_t flags = out.flags;
	    const uint32_t timing = flags & 0x1F;
	    const uint32_t start = flags & 0xF00;
	    const auto oneBit = [] (uint32_t bits) { return (bits & (bits - 1)) == 0; };

	    if (!std::isfinite (out.blend) || out.blend < 0.0f || !std::isfinite (out.weight) || out.weight <= 0.0f
		|| (flags & 0xFFFFE000) != 0 || !oneBit (timing) || !oneBit (flags & 0xE0) || !oneBit (start)
		|| (automatic && (flags & 0x101F) != 0) || !std::isfinite (out.destinationOffset)
		|| (start == 0x100 && out.destinationOffset < 0.0f)
		|| (start == 0x200 && (out.destinationOffset < 0.0f || out.destinationOffset > 1.0f))
		|| !std::isfinite (out.exitOffset) || (timing == 8 && out.marker.empty ())
		|| (timing == 16 && out.exitOffset < 0.0f)) {
		refuse ("transition settings");
	    }

	    for (const json& source : sources) {
		const auto id = idOf (source);
		const int32_t state = id.has_value () ? indexOf (stateIndex, *id) : -1;

		if (state < 0) {
		    refuse ("unknown transition source");
		}

		perState[static_cast<size_t> (state)].push_back (out);
	    }
	}

	for (auto& list : perState) {
	    std::ranges::sort (list, [] (const Transition& a, const Transition& b) {
		return std::tie (a.target, a.id) < std::tie (b.target, b.id);
	    });

	    for (size_t k = 1; k < list.size (); k++) {
		if (list[k - 1].target == list[k].target && list[k - 1].id == list[k].id) {
		    refuse ("a transition twice from one state");
		}
	    }
	}

	size_t transitionCount = 0;

	for (const auto& list : perState) {
	    transitionCount += list.size ();
	}

	if (transitionCount > UINT16_MAX) {
	    refuse ("too many transitions");
	}

	put64 (out, requireId (machine));
	putText (out, machineName);
	put32 (out, static_cast<uint32_t> (lookup (targetIndex, machine, "defaulttarget")));
	put32 (out, static_cast<uint32_t> (targets.size ()));
	put32 (out, static_cast<uint32_t> (states.size ()));
	put16 (out, static_cast<uint16_t> (transitionCount));

	for (const json& target : targets) {
	    put64 (out, requireId (target));
	    putText (out, requireName (target, style));
	    put32 (out, static_cast<uint32_t> (lookup (stateIndex, target, "entrystate")));
	}

	uint32_t firstTransition = 0;
	uint32_t firstEvent = 0;
	std::vector<std::string> events;
	std::vector<const Source*> sources;

	for (size_t i = 0; i < states.size (); i++) {
	    const json& state = states[i];

	    // the transitions belong to the machine here: a state written like an .osmodel's is refused
	    // (resourcecompiler64 2.9.74 state reader, lowercase keys)
	    if (state.contains ("transitions") || state.contains ("automaticsuccessor")
		|| state.contains ("automaticblendduration")) {
		refuse ("state with its own transitions");
	    }

	    for (const char* key : { "playbackrate", "minimumadditionalrepetitions", "maximumadditionalrepetitions" }) {
		requireKey (state, key);
	    }

	    for (const char* key : { "entryevents", "exitevents" }) {
		if (!state.contains (key) || !state[key].is_array ()) {
		    refuse (std::string ("no ") + key);
		}
	    }

	    const uint32_t flags = uintField (state, "flags");
	    const float rate = floatField (state, "playbackrate");
	    const uint32_t fewest = uintField (state, "minimumadditionalrepetitions");
	    const uint32_t most = uintField (state, "maximumadditionalrepetitions");

	    if ((flags & ~3u) != 0 || !std::isfinite (rate) || rate <= 0.0f || fewest > most) {
		refuse ("state settings");
	    }

	    const int32_t source = lookup ((flags & 2) != 0 ? blends : clips, state, "source");

	    sources.push_back (&((flags & 2) != 0 ? blendSources : clipSources)[static_cast<size_t> (source)]);

	    const json& entry = listField (state, "entryevents");
	    const json& exit = listField (state, "exitevents");

	    if (entry.size () > UINT8_MAX || exit.size () > UINT8_MAX
		|| events.size () + entry.size () + exit.size () > UINT16_MAX) {
		refuse ("too many state events");
	    }

	    put64 (out, requireId (state));
	    putText (out, requireName (state, style));
	    put32 (out, static_cast<uint32_t> (source));
	    putFloat (out, rate);
	    put32 (out, fewest);
	    put32 (out, most);
	    put32 (out, flags);
	    put16 (out, static_cast<uint16_t> (firstTransition));
	    put16 (out, static_cast<uint16_t> (perState[i].size ()));
	    put16 (out, static_cast<uint16_t> (firstEvent));
	    out.push_back (static_cast<uint8_t> (entry.size ()));
	    out.push_back (static_cast<uint8_t> (exit.size ()));

	    for (const auto& [lifecycle, list] : { std::pair ("enter", &entry), std::pair ("exit", &exit) }) {
		for (const json& event : *list) {
		    events.push_back (
			json { { "lifecycle", lifecycle },
			       { "name", requireName (event, style) },
			       { "state", requireName (state, style) },
			       { "statemachine", machineName } }
			    .dump ()
		    );
		}
	    }

	    firstTransition += static_cast<uint32_t> (perState[i].size ());
	    firstEvent += static_cast<uint32_t> (entry.size () + exit.size ());
	}

	for (size_t i = 0; i < perState.size (); i++) {
	    for (const Transition& transition : perState[i]) {
		const Source& from = *sources[i];
		const Source& to = *sources[transition.destination];
		const uint32_t timing = transition.flags & 0x1F;
		const auto shared = [&to] (const std::string& marker) { return to.markers.contains (marker); };

		if ((timing == 4 && std::ranges::none_of (from.markers, shared))
		    || (timing == 8 && !from.markers.contains (transition.marker))
		    || (timing == 16 && !(from.duration >= transition.exitOffset))) {
		    refuse ("a transition's exit is not in its source");
		}

		put64 (out, transition.id);
		put32 (out, transition.target);
		put32 (out, transition.destination);
		putFloat (out, transition.blend);
		putFloat (out, transition.weight);
		put32 (out, transition.flags);
		putFloat (out, transition.destinationOffset);
		putFloat (out, transition.exitOffset);
		putText (out, transition.marker);
	    }
	}

	for (const std::string& event : events) {
	    putText (out, event);
	}
    }
}

std::optional<BlendTriangulation> triangulateBlend (std::vector<std::array<double, 2>> points, uint32_t seed) {
    const auto count = static_cast<uint32_t> (points.size ());
    auto triangles = bowyerWatson (points, count);

    if (!triangles.has_value ()) {
	return std::nullopt;
    }

    flipTowardsSeed (points, seed, *triangles);

    std::vector<bool> used (count, false);

    // every triangle starts at its smallest corner, the turn kept
    for (auto& t : *triangles) {
	if (t[2] < std::min (t[0], t[1])) {
	    t = { t[2], t[0], t[1] };
	} else if (t[1] < t[0]) {
	    t = { t[1], t[2], t[0] };
	}

	for (const uint32_t corner : t) {
	    used[corner] = true;
	}
    }

    std::ranges::sort (*triangles);
    triangles->erase (std::unique (triangles->begin (), triangles->end ()), triangles->end ());

    if (triangles->empty () || std::ranges::find (used, false) != used.end ()) {
	return std::nullopt;
    }

    return BlendTriangulation { std::move (*triangles), outlineOf (points) };
}

std::set<std::string> markerNames (const GraphClip& clip) {
    const float duration = static_cast<float> (clip.length) / clip.fps;
    std::set<std::string> out;

    for (const auto& [time, payload] : clip.events) {
	const json event = json::parse (payload, nullptr, false);

	if (time >= 0.0f && time <= duration && event.is_object () && event.contains ("type")
	    && event["type"].is_number () && event["type"] == 1 && !stringField (event, "name").empty ()) {
	    out.insert (stringField (event, "name"));
	}
    }

    return out;
}

std::vector<uint8_t>
writeAnimationGraph (const std::string& editorJson, const std::vector<GraphClip>& clips, NameStyle style) {
    const json editor = json::parse (editorJson, nullptr, false);

    // no machines, parameters or blend animations: three empty counts
    if (!editor.is_object ()) {
	return std::vector<uint8_t> (12, 0);
    }

    std::vector<uint8_t> out;

    std::map<uint64_t, uint32_t> clipIndex;
    std::vector<Source> clipSources;
    // one clip without an id of its own or without a length costs the model all of its machines
    bool usable = true;

    for (uint32_t i = 0; i < clips.size (); i++) {
	const GraphClip& clip = clips[i];
	Source source { static_cast<float> (clip.length) / clip.fps, markerNames (clip) };

	usable = clipIndex.emplace (clip.id, i).second && clip.id != 0 && std::isfinite (clip.fps) && clip.fps > 0.0f
	    && std::isfinite (source.duration) && usable;

	clipSources.push_back (std::move (source));
    }

    std::vector<Parameter> parameters;
    std::map<uint64_t, uint32_t> parameterIndex;
    std::vector<uint8_t> parameterBytes;
    const json& parameterList = listField (editor, "blendanimationparameters");
    const Repeated repeatedParameters (parameterList, NameStyle::Trimmed);

    writeKept (parameterBytes, parameterList, [&] (auto& item, const json& entry, uint32_t index) {
	Parameter parameter = readParameter (entry);

	repeatedParameters.check (parameter.id, parameter.name);
	parameterIndex.emplace (parameter.id, index);

	put64 (item, parameter.id);
	putText (item, parameter.name);
	putFloat (item, parameter.defaultValue);
	putFloat (item, parameter.minimum);
	putFloat (item, parameter.maximum);
	parameters.push_back (std::move (parameter));
    });

    std::map<uint64_t, uint32_t> blendIndex;
    std::vector<uint8_t> blendBytes;
    std::vector<Source> blendSources;
    const json& blendList = listField (editor, "blendanimations");
    const Repeated repeatedBlends (blendList, NameStyle::Trimmed);

    writeKept (blendBytes, blendList, [&] (auto& item, const json& entry, uint32_t index) {
	const uint32_t reference = writeBlend (item, entry, clipIndex, parameterIndex, parameters);
	const uint64_t id = requireId (entry);

	repeatedBlends.check (id, requireName (entry, NameStyle::Trimmed));
	blendIndex.emplace (id, index);
	blendSources.push_back (clipSources[reference]);
    });

    const json noMachines = json::array ();
    const json& machineList = usable ? listField (editor, "animationstatemachines") : noMachines;
    const Repeated repeatedMachines (machineList, style);

    writeKept (out, machineList, [&] (auto& item, const json& entry, uint32_t) {
	writeMachine (item, entry, clipIndex, blendIndex, clipSources, blendSources, style);
	repeatedMachines.check (requireId (entry), requireName (entry, style));
    });

    out.insert (out.end (), parameterBytes.begin (), parameterBytes.end ());
    out.insert (out.end (), blendBytes.begin (), blendBytes.end ());
    return out;
}
}
