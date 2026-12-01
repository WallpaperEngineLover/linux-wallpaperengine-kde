#include "WeTransitions.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <glm/gtc/constants.hpp>
#include <limits>
#include <string>

#include <glm/common.hpp>
#include <glm/geometric.hpp>

namespace WallpaperEngine::Render::WeTransition {
namespace {
    constexpr std::array<const char*, Count> NAMES = {
	"fade",           "mosaic",
	"diffuse",        "slide-horizontal",
	"slide-vertical", "fade-horizontal",
	"fade-vertical",  "cloud-blend",
	"burnt-paper",    "circular-blend",
	"zipper",         "door",
	"lines",          "zoom",
	"drip-vertical",  "pixelate",
	"bricks",         "paint",
	"fade-to-black",  "twister",
	"black-hole",     "crt",
	"radial-wipe",    "glass-shatter",
	"bullets",        "ice",
	"boilover",
    };

    const char* name (const int id) { return id >= 0 && id < Count ? NAMES[static_cast<size_t> (id)] : "none"; }

    bool isWeLabel (const std::string& value) { return value.starts_with ("we-"); }
}

std::string withEffect (const char* source, const int id) {
    std::string text = source;
    const auto newline = text.find ('\n');

    text.insert (newline + 1, "#define FADEEFFECT " + std::to_string (id) + "\n");
    return text;
}

std::string label (const int id) { return std::string ("we-") + name (id); }

bool isRandomLabel (const std::string& value) { return value == "we-random"; }

std::optional<int> parse (const std::string& value) {
    if (!isWeLabel (value)) {
	return std::nullopt;
    }

    const std::string rest = value.substr (3);

    for (int id = 0; id < Count; id++) {
	if (rest == NAMES[static_cast<size_t> (id)]) {
	    return id;
	}
    }

    if (!rest.empty () && rest.size () <= 2
	&& std::all_of (rest.begin (), rest.end (), [] (char c) { return c >= '0' && c <= '9'; })) {
	const int id = std::atoi (rest.c_str ());

	if (id < Count) {
	    return id;
	}
    }

    return std::nullopt;
}

double totalSeconds (const int durationMs) { return LeadInSeconds + std::max (durationMs, 1) / 1000.0; }

float progress (const double elapsedSeconds, const int durationMs) {
    const double seconds = std::max (durationMs, 1) * 0.001;

    return static_cast<float> (std::clamp ((elapsedSeconds - LeadInSeconds) / seconds, 0.0, 1.0));
}

namespace {
    // a number from a config file that does not fit an int saturates, casting it is undefined
    int saturatedInt (const nlohmann::json& number) {
	const double value = number.get<double> ();

	if (value != value) {
	    return 0;
	}

	return static_cast<int> (std::clamp (value, -2147483648.0, 2147483647.0));
    }

    int saturatedInt (const std::string& text) {
	const long value = std::strtol (text.c_str (), nullptr, 10);

	return static_cast<int> (
	    std::clamp<long> (value, std::numeric_limits<int>::min (), std::numeric_limits<int>::max ())
	);
    }
}

Choice parseChoice (const std::optional<nlohmann::json>& transition, const std::optional<nlohmann::json>& pool) {
    Choice choice;

    if (!transition.has_value ()) {
	return choice;
    }

    if (transition->is_boolean ()) {
	choice.id = transition->get<bool> () ? 0 : Choice::Held;
    } else if (transition->is_number ()) {
	// a negative id is no transition, not one of the negative codes of Choice (-3 would be "random")
	choice.id = std::max<int> (saturatedInt (*transition), Choice::Off);
    } else if (transition->is_string ()) {
	const auto text = transition->get<std::string> ();

	if (text == "none") {
	    choice.id = Choice::Off;
	} else if (text == "random") {
	    choice.id = Choice::Random;

	    if (pool.has_value () && pool->is_array ()) {
		for (const auto& entry : *pool) {
		    if (entry.is_string ()) {
			choice.pool.push_back (saturatedInt (entry.get<std::string> ()));
		    } else if (entry.is_number ()) {
			choice.pool.push_back (saturatedInt (entry));
		    }
		}
	    }
	} else {
	    choice.id = std::max<int> (saturatedInt (text), Choice::Off);
	}
    }

    return choice;
}

int pick (const Choice& choice, const int rand15) {
    if (choice.id < 0 && choice.id != Choice::Random) {
	return -1;
    }

    const double fraction = std::clamp (rand15, 0, 32767) / 32767.0;
    int id = choice.id;

    if (choice.id == Choice::Random) {
	const int count = choice.pool.empty () ? Count : static_cast<int> (choice.pool.size ());
	const auto index = static_cast<size_t> (std::min (count - 1, static_cast<int> (std::floor (fraction * count))));

	id = choice.pool.empty () ? static_cast<int> (index) : choice.pool[index];
    }

    return std::clamp (id, 0, Count - 1);
}

namespace {
    struct Corner {
	glm::vec2 at;
	bool boxEdge; // the edge from this corner to the next lies on the bounds, not on a bisector
    };

    std::vector<Corner>
    clipToBisector (const std::vector<Corner>& polygon, const glm::vec2& site, const glm::vec2& other) {
	const glm::vec2 middle = (site + other) * 0.5f;
	const glm::vec2 normal = other - site;
	const auto inside = [&] (const glm::vec2& p) { return glm::dot (p - middle, normal); };
	std::vector<Corner> clipped;

	for (size_t k = 0; k < polygon.size (); k++) {
	    const Corner a = polygon[k];
	    const glm::vec2 b = polygon[(k + 1) % polygon.size ()].at;
	    const float da = inside (a.at);
	    const float db = inside (b);

	    if (da <= 0.0f) {
		// a corner that leaves on the bisector starts the new edge along it
		clipped.push_back ({ a.at, a.boxEdge && !(da == 0.0f && db > 0.0f) });
	    }

	    if (da < 0.0f && db > 0.0f) {
		clipped.push_back ({ a.at + (b - a.at) * (da / (da - db)), false });
	    } else if (da > 0.0f && db < 0.0f) {
		clipped.push_back ({ a.at + (b - a.at) * (da / (da - db)), a.boxEdge });
	    }
	}

	return clipped;
    }

    // jc_voronoi lists the edges shared with a neighbour by the angle of their middle about the site, counter clockwise
    // from the x axis, and puts the stretches of the bounds between them (checked against cloneextensions64.dll); the
    // list starts at the neighbour edge with the smallest angle
    std::vector<glm::vec2> cornersFromFirstNeighbour (const std::vector<Corner>& polygon, const glm::vec2& site) {
	const size_t count = polygon.size ();
	size_t first = count;
	float smallest = 0.0f;

	for (size_t k = 0; k < count; k++) {
	    if (polygon[k].boxEdge) {
		continue;
	    }

	    const glm::vec2 end = polygon[(k + 1) % count].at;
	    glm::vec2 toMiddle = (polygon[k].at + end) * 0.5f - site;
	    float angle = std::atan2 (toMiddle.y, toMiddle.x);

	    if (angle < 0.0f) {
		angle += glm::two_pi<float> ();
	    }

	    if (first == count || angle < smallest) {
		first = k;
		smallest = angle;
	    }
	}

	std::vector<glm::vec2> corners;

	corners.reserve (count);

	for (size_t k = 0; k < count; k++) {
	    corners.push_back (polygon[((first == count ? 0 : first) + k) % count].at);
	}

	return corners;
    }
}

std::vector<std::vector<glm::vec2>> voronoiCells (const std::vector<glm::vec2>& sites) {
    std::vector<std::vector<glm::vec2>> cells;

    cells.reserve (sites.size ());

    for (size_t i = 0; i < sites.size (); i++) {
	std::vector<Corner> polygon = {
	    { { -1.0f, -1.0f }, true }, { { 1.0f, -1.0f }, true }, { { 1.0f, 1.0f }, true }, { { -1.0f, 1.0f }, true }
	};

	for (size_t j = 0; j < sites.size () && !polygon.empty (); j++) {
	    if (i != j) {
		polygon = clipToBisector (polygon, sites[i], sites[j]);
	    }
	}

	cells.push_back (cornersFromFirstNeighbour (polygon, sites[i]));
    }

    return cells;
}

std::vector<VoronoiFacet> voronoiFacets (const std::vector<glm::vec2>& sites) {
    auto cells = voronoiCells (sites);
    std::vector<VoronoiFacet> facets;

    facets.reserve (sites.size ());

    for (size_t i = 0; i < sites.size (); i++) {
	facets.push_back ({ sites[i], std::move (cells[i]) });
    }

    std::stable_sort (facets.begin (), facets.end (), [] (const VoronoiFacet& a, const VoronoiFacet& b) {
	return a.site.y != b.site.y ? a.site.y < b.site.y : a.site.x < b.site.x;
    });

    return facets;
}

std::vector<float> glassShatterMesh (const float aspect, const std::function<int ()>& rand15) {
    const int wanted = static_cast<int> ((static_cast<float> (rand15 ()) / 32767.0f) * 11.0f + 35.0f);
    const int count = std::clamp (wanted, 35, 45);
    std::vector<glm::vec2> sites;

    for (int i = 0; i < count; i++) {
	const float first = static_cast<float> (rand15 ()) / 32767.0f;
	const float second = static_cast<float> (rand15 ()) / 32767.0f;

	sites.emplace_back (second + second - 1.0f, first + first - 1.0f);
    }

    std::vector<float> mesh;

    for (const auto& [site, corners] : voronoiFacets (sites)) {
	const size_t m = corners.size ();

	if (m < 3) {
	    continue;
	}

	glm::vec2 low (3.4028235e38f), high (-3.4028235e38f);

	for (const auto& corner : corners) {
	    low = glm::min (low, corner);
	    high = glm::max (high, corner);
	}

	const glm::vec2 middle = (high - low) * 0.5f + low;
	const auto vertex = [&] (const glm::vec2& at, const float z, const glm::vec3& normal) {
	    mesh.insert (
		mesh.end (),
		{ aspect * at.x, at.y, z, at.x * 0.5f + 0.5f, 0.5f - at.y * 0.5f, middle.x * aspect, middle.y, -0.003f,
		  normal.x, normal.y, normal.z }
	    );
	};

	for (size_t k = 1; k + 1 < m; k++) {
	    vertex (corners[0], 0.0f, { 0.0f, 0.0f, 1.0f });
	    vertex (corners[k + 1], 0.0f, { 0.0f, 0.0f, 1.0f });
	    vertex (corners[k], 0.0f, { 0.0f, 0.0f, 1.0f });
	    vertex (corners[0], -0.006f, { 0.0f, 0.0f, -1.0f });
	    vertex (corners[k], -0.006f, { 0.0f, 0.0f, -1.0f });
	    vertex (corners[k + 1], -0.006f, { 0.0f, 0.0f, -1.0f });
	}

	for (size_t i = 0; i < m; i++) {
	    const glm::vec2 a = corners[i];
	    const glm::vec2 b = corners[(i + 1) % m];
	    const glm::vec2 raw (a.y - b.y, -(a.x - b.x));
	    const float length = std::sqrt (raw.x * raw.x + raw.y * raw.y);
	    // an edge of no length (two sites on the same spot) has no side to face, zero instead of NaN
	    const float scale = length > 0.0f ? 1.0f / length : 0.0f;
	    const glm::vec3 normal (raw.x * scale, raw.y * scale, 0.0f);

	    vertex (a, 0.0f, normal);
	    vertex (b, -0.006f, normal);
	    vertex (a, -0.006f, normal);
	    vertex (a, 0.0f, normal);
	    vertex (b, 0.0f, normal);
	    vertex (b, -0.006f, normal);
	}
    }

    return mesh;
}

std::array<float, 16> glassShatterViewProjection (const float aspect) {
    // sub_140058770: a perspective camera of 90 degrees (near 0.1, far 100) two units in front of the plane of the
    // picture, with a view that doubles x and y, so that the shards at z = 0 land exactly where the old frame was
    constexpr float nearPlane = 0.1f;
    constexpr float farPlane = 100.0f;
    constexpr float depth = farPlane / (farPlane - nearPlane);
    const float xScale = 1.0f / aspect;

    return {
	2.0f * xScale, 0.0f, 0.0f, 0.0f, 0.0f,
	2.0f,          0.0f, 0.0f, 0.0f, 0.0f,
	depth,         1.0f, 0.0f, 0.0f, (2.0f - nearPlane) * depth,
	2.0f,
    };
}
}
