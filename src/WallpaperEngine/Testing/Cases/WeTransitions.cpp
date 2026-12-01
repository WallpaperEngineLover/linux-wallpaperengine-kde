#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>

#include <glm/geometric.hpp>

#include "WallpaperEngine/Render/Transition.h"
#include "WallpaperEngine/Render/WeTransitions.h"

using Catch::Approx;
using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Render::WeTransition;

TEST_CASE ("WE's 27 transitions are named, parsed and timed like wallpaper64.exe does") {
    CHECK (label (0) == "we-fade");
    CHECK (label (16) == "we-bricks");
    CHECK (label (23) == "we-glass-shatter");
    CHECK (label (26) == "we-boilover");

    std::set<std::string> seen;

    for (int id = 0; id < Count; id++) {
	CHECK (parse (label (id)) == id);
	CHECK (parse ("we-" + std::to_string (id)) == id);
	seen.insert (label (id));
    }

    CHECK (seen.size () == 27);
    CHECK (isRandomLabel ("we-random"));
    CHECK_FALSE (parse ("we-random").has_value ());
    CHECK (parseTransition ("we-random") == TransitionKind::We);
    CHECK_FALSE (parse ("we-27").has_value ());
    CHECK_FALSE (parse ("we-nothing").has_value ());
    CHECK_FALSE (parse ("fade").has_value ());
    CHECK (parseTransition ("we-ice") == TransitionKind::We);
    CHECK (parseTransition ("fade") == TransitionKind::Fade);
    CHECK_FALSE (parseTransition ("we-27").has_value ());

    CHECK (progress (0.0, 500) == 0.0f);
    CHECK (progress (0.1, 500) == 0.0f);
    CHECK (progress (0.35, 500) == Approx (0.5f));
    CHECK (progress (0.6, 500) == Approx (1.0f));
    CHECK (progress (9.0, 500) == 1.0f);
    CHECK (totalSeconds (500) == Approx (0.6));
}

TEST_CASE ("A playlist's transition setting becomes one of the 27 the way wallpaper64.exe reads it") {
    using nlohmann::json;
    const auto none = std::optional<json> ();

    CHECK (parseChoice (none, none).id == Choice::Off);
    CHECK (parseChoice (json (true), none).id == 0);
    CHECK (parseChoice (json (false), none).id == Choice::Held);
    CHECK (parseChoice (json ("none"), none).id == Choice::Off);
    CHECK (parseChoice (json ("17"), none).id == 17);
    CHECK (parseChoice (json (4), none).id == 4);

    const auto pooled = parseChoice (json ("random"), json::array ({ "3", "12", "23" }));

    CHECK (pooled.id == Choice::Random);
    CHECK (pooled.pool == std::vector<int> { 3, 12, 23 });

    CHECK (pick (pooled, 0) == 3);
    CHECK (pick (pooled, 16000) == 12);
    CHECK (pick (pooled, 32767) == 23);
    CHECK (pick (parseChoice (json ("random"), none), 0) == 0);
    CHECK (pick (parseChoice (json ("random"), none), 32767) == 26);
    CHECK (pick (parseChoice (json ("random"), none), 16384) == 13);

    CHECK (pick (parseChoice (json (99), none), 5) == 26);
    CHECK (pick (parseChoice (json (-9), none), 5) == -1);
    CHECK (pick (parseChoice (json (-3), none), 5) == -1);
    CHECK (pick (parseChoice (json ("-3"), none), 5) == -1);
    CHECK (pick (parseChoice (json ("none"), none), 5) == -1);
    CHECK (pick (parseChoice (json (false), none), 5) == -1);

    CHECK (pick (parseChoice (json (1e20), none), 5) == 26);
    CHECK (pick (parseChoice (json (-1e20), none), 5) == -1);
    CHECK (pick (parseChoice (json ("99999999999999999999"), none), 5) == 26);
    CHECK (pick (parseChoice (json ("-99999999999999999999"), none), 5) == -1);

    const std::string shader = withEffect ("#version 330\nvoid main () { }\n", 12);

    CHECK (shader == "#version 330\n#define FADEEFFECT 12\nvoid main () { }\n");
}

TEST_CASE ("The glass shatter mesh cuts the screen into prisms with two caps and side quads") {
    const auto cells = voronoiCells ({ { -0.5f, 0.0f }, { 0.5f, 0.0f } });

    REQUIRE (cells.size () == 2);

    for (const auto& cell : cells) {
	CHECK (cell.size () == 4);
    }

    float area = 0.0f;

    for (const auto& cell : cells) {
	float twice = 0.0f;

	for (size_t i = 0; i < cell.size (); i++) {
	    const auto a = cell[i];
	    const auto b = cell[(i + 1) % cell.size ()];

	    twice += a.x * b.y - b.x * a.y;
	}

	CHECK (twice > 0.0f);
	area += twice * 0.5f;
    }

    CHECK (area == Approx (4.0f));

    std::mt19937 generator (7);
    const auto mesh = glassShatterMesh (16.0f / 9.0f, [&] { return static_cast<int> (generator () % 32768u); });

    REQUIRE (mesh.size () % ShardVertexFloats == 0);

    const size_t vertices = mesh.size () / ShardVertexFloats;

    CHECK (vertices % 6 == 0);
    CHECK (vertices > 35 * 6 * 2);

    for (size_t i = 0; i < vertices; i++) {
	const float* v = &mesh[i * ShardVertexFloats];

	CHECK ((v[2] == 0.0f || v[2] == Approx (-0.006f)));
	CHECK (v[7] == Approx (-0.003f));
	CHECK (v[3] == Approx (v[0] / (16.0f / 9.0f) * 0.5f + 0.5f));
	CHECK (v[4] == Approx (0.5f - v[1] * 0.5f));
	CHECK (std::sqrt (v[8] * v[8] + v[9] * v[9] + v[10] * v[10]) == Approx (1.0f));
    }

    // the shards at z = 0 land exactly on the old frame: x' = 2x / aspect / (z + 2) with x already scaled by the aspect
    const auto matrix = glassShatterViewProjection (16.0f / 9.0f);
    const float x = 0.7f * (16.0f / 9.0f);
    const float w = 0.0f * matrix[11] + 0.0f * matrix[7] + 0.0f * matrix[3] + matrix[15];

    CHECK (x * matrix[0] / w == Approx (0.7f));
    CHECK (0.3f * matrix[5] / w == Approx (0.3f));
}

TEST_CASE (
    "The glass shatter cells, their order and first corner equal CreateVoronoiFacets of the original", "[.realvoronoi]"
) {
    const char* directory = std::getenv ("LWE_VORONOI_DIR");

    if (directory == nullptr) {
	SKIP ("LWE_VORONOI_DIR holds the cases of tools/wecompare/probes/voronoi/make_cases.py");
    }

    int cases = 0;
    int facets = 0;
    int differing = 0;

    for (const auto& entry : std::filesystem::directory_iterator (directory)) {
	if (entry.path ().extension () != ".sites") {
	    continue;
	}

	std::ifstream sitesFile (entry.path ());
	std::ifstream outFile (std::filesystem::path (entry.path ()).replace_extension (".out"));
	int count = 0;

	sitesFile >> count;
	REQUIRE (count > 0);

	std::vector<glm::vec2> sites (static_cast<size_t> (count));

	for (auto& site : sites) {
	    sitesFile >> site.x >> site.y;
	}

	std::string word;
	int result = -1;
	int facetCount = 0;

	outFile >> word >> result >> word >> facetCount;
	REQUIRE (result == 0);

	const auto ours = voronoiFacets (sites);

	REQUIRE (ours.size () == sites.size ());
	CHECK (facetCount == count);
	cases++;

	for (int f = 0; f < facetCount; f++) {
	    glm::vec2 site;
	    int corners = 0;

	    outFile >> word >> word >> word >> site.x >> site.y >> word >> corners;

	    std::vector<glm::vec2> theirs (static_cast<size_t> (corners));

	    for (auto& corner : theirs) {
		outFile >> corner.x >> corner.y;
	    }

	    REQUIRE (static_cast<size_t> (f) < ours.size ());
	    CHECK (ours[static_cast<size_t> (f)].site == site);

	    const auto& mine = ours[static_cast<size_t> (f)].corners;
	    const auto same = [&] {
		if (mine.size () != theirs.size ()) {
		    return false;
		}

		for (size_t k = 0; k < mine.size (); k++) {
		    if (glm::distance (mine[k], theirs[k]) >= 2e-4f) {
			return false;
		    }
		}

		return true;
	    };

	    facets++;

	    if (!same ()) {
		differing++;
		UNSCOPED_INFO (
		    entry.path ().filename ().string () << " site " << site.x << " " << site.y << ": ours "
							<< mine.size () << " corners, the original's " << corners
		);
	    }
	}
    }

    REQUIRE (cases > 0);
    INFO (cases << " cases, " << facets << " facets");
    CHECK (differing == 0);
}

TEST_CASE ("The facets come in the order of jc_voronoi, sites by y and then x") {
    const auto facets = voronoiFacets ({ { 0.5f, 0.5f }, { -0.5f, 0.5f }, { 0.0f, -0.5f } });

    REQUIRE (facets.size () == 3);
    CHECK (facets[0].site == glm::vec2 (0.0f, -0.5f));
    CHECK (facets[1].site == glm::vec2 (-0.5f, 0.5f));
    CHECK (facets[2].site == glm::vec2 (0.5f, 0.5f));

    for (const auto& facet : facets) {
	CHECK (facet.corners.size () >= 3);
    }
}
