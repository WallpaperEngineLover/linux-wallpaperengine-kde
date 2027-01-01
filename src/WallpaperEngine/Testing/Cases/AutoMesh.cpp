#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "WallpaperEngine/Data/Utils/Fnv1a.h"
#include "WallpaperEngine/Editor/AutoMesh.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"

using namespace WallpaperEngine::Editor;
using nlohmann::json;
namespace P = WallpaperEngine::Editor::AutoMeshParts;

namespace {
struct Picture {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> alpha;
};

Picture shape (const std::string& name) {
    Picture picture;

    if (name == "lshape") {
	picture.width = 96;
	picture.height = 80;
	picture.alpha.assign (96 * 80, 0);

	for (int y = 0; y < 80; y++) {
	    for (int x = 0; x < 96; x++) {
		const bool upright = x >= 8 && x <= 40 && y >= 8 && y <= 72;
		const bool foot = x >= 8 && x <= 88 && y >= 50 && y <= 72;

		picture.alpha[static_cast<size_t> (y) * 96 + x] = upright || foot ? 255 : 0;
	    }
	}

	return picture;
    }

    picture.width = picture.height = 128;
    picture.alpha.assign (128 * 128, 0);

    for (int y = 0; y < 128; y++) {
	for (int x = 0; x < 128; x++) {
	    const int d = (x - 64) * (x - 64) + (y - 64) * (y - 64);
	    uint8_t value = 0;

	    if (name == "disc") {
		value = d < 50 * 50 ? 255 : 0;
	    } else if (name == "ring") {
		value = d < 50 * 50 && d >= 20 * 20 ? 255 : 0;
	    } else if (name == "soft") {
		value = static_cast<uint8_t> (
		    std::clamp (255.0 * (50.0 - std::sqrt (static_cast<double> (d))) / 6.0, 0.0, 255.0)
		);
	    } else if (name == "two") {
		const bool left = (x - 36) * (x - 36) + (y - 64) * (y - 64) < 24 * 24;
		const bool right = (x - 96) * (x - 96) + (y - 64) * (y - 64) < 20 * 20;

		value = left || right ? 255 : 0;
	    }

	    picture.alpha[static_cast<size_t> (y) * 128 + x] = value >= 8 ? 255 : 0;
	}
    }

    return picture;
}

uint64_t fnv1a (const std::vector<uint8_t>& bytes) {
    return WallpaperEngine::Data::Utils::fnv1a (
	std::string_view (reinterpret_cast<const char*> (bytes.data ()), bytes.size ())
    );
}

struct Golden {
    const char* name;
    const char* shape;
    int subdivision;
    int padding;
    bool holes;
    size_t size;
    uint64_t hash;
};

// what resourcecompiler64.exe wrote for a one bone puppet without vertices (tools/wecompare/probes/compile_automesh.py)
const Golden GOLDEN[] = {
    { "disc_s0_p0", "disc", 0, 0, false, 1716, 0xdb162ae8b1b3a741ULL },
    { "disc_s2_p4", "disc", 2, 4, false, 8418, 0xbb375e3c49992303ULL },
    { "ring_s0_p4_h", "ring", 0, 4, true, 2322, 0x3a44e6055b2ba0baULL },
    { "ring_s2_p0_h", "ring", 2, 0, true, 13680, 0x916b95e094c35665ULL },
    { "soft_s0_p4", "soft", 0, 4, false, 1446, 0x18bb388145f3756eULL },
    { "soft_s2_p4", "soft", 2, 4, false, 7866, 0xd9201199e9ff436eULL },
    { "lshape_s0_p4", "lshape", 0, 4, false, 1394, 0x23c123f84698c474ULL },
    { "lshape_s2_p0", "lshape", 2, 0, false, 4634, 0xd19953afd234974fULL },
    { "two_s2_p0_h", "two", 2, 0, true, 4997, 0xf7047618653fd12aULL },
    { "two_s0_p4", "two", 0, 4, false, 1433, 0x68706be07fd9d0b8ULL },
};
}

TEST_CASE ("an automatic mesh is the mdl the real compiler writes", "[editor]") {
    for (const auto& golden : GOLDEN) {
	INFO (golden.name);

	const Picture picture = shape (golden.shape);
	const json source
	    = { { "version", "PUED0003" },
		{ "puppet",
		  { { "texture", std::string ("materials/") + golden.shape },
		    { "material", golden.shape },
		    { "bones",
		      json::array (
			  { { { "name", "root" }, { "origin", "0 0 0" }, { "angles", "0 0 0" }, { "parent", -1 } } }
		      ) },
		    { "subdivision", golden.subdivision },
		    { "padding", golden.padding },
		    { "holes", golden.holes } } } };
	const PuppetPicture view { picture.width, picture.height, picture.alpha.data () };
	const auto mdl = compilePuppet (source, &view);

	CHECK (mdl.size () == golden.size);
	CHECK (fnv1a (mdl) == golden.hash);
    }
}

namespace {
struct SourceGolden {
    const char* name;
    const char* shape;
    const char* source;
    size_t size;
    uint64_t hash;
};

// extrusion depths and weight samples (what resourcecompiler64.exe wrote, tools/wecompare/probes/compile_automesh.py's
// sources), with the capsules it fits to the bones that carry vertices (w2, w4 and w6) next to the default ones it
// keeps for the others
const SourceGolden SOURCE_GOLDEN[] = {
    { "x1_three", "disc",
      R"JSON({"version":"PUED0003","puppet":{"bones":[{"name":"root","id":0,"origin":"0 0 0","angles":"0 0 0","parent":-1}],"subdivision":0,"holes":false,"extrusion":true,"depth":{"values":["-20 0 10","40 0 -10","0 30 0"]},"texture":"materials/disc","material":"disc"}})JSON",
      1716, 0xeab83cd978474b64ULL },
    { "x2_five_neg", "disc",
      R"JSON({"version":"PUED0003","puppet":{"bones":[{"name":"root","id":0,"origin":"0 0 0","angles":"0 0 0","parent":-1}],"subdivision":1,"holes":false,"extrusion":true,"depth":{"values":["-30 20 5","30 20 8","0 -40 -6","10 10 3","-10 -10 0"]},"texture":"materials/disc","material":"disc"}})JSON",
      3036, 0x1980d03d181a23c7ULL },
    { "x3_scales", "disc",
      R"JSON({"version":"PUED0003","puppet":{"bones":[{"name":"root","id":0,"origin":"0 0 0","angles":"0 0 0","parent":-1}],"subdivision":0,"holes":false,"extrusion":true,"extrusionscale":2.0,"depth":{"extrusionscale":4,"values":["-34.5 -35.5 7","0 0 12","20 20 4"]},"texture":"materials/disc","material":"disc"}})JSON",
      1716, 0xa8e210a5ffb25e00ULL },
    { "x4_noscale_exact", "disc",
      R"JSON({"version":"PUED0003","puppet":{"bones":[{"name":"root","id":0,"origin":"0 0 0","angles":"0 0 0","parent":-1}],"subdivision":0,"holes":false,"extrusion":true,"depth":{"values":["-34.5 -35.5 7","0 0 12"]},"texture":"materials/disc","material":"disc"}})JSON",
      1716, 0x313df6ed398d3321ULL },
    { "x5_lshape", "lshape",
      R"JSON({"version":"PUED0003","puppet":{"bones":[{"name":"root","id":0,"origin":"0 0 0","angles":"0 0 0","parent":-1}],"subdivision":1,"padding":2,"extrusion":true,"depth":{"values":["-30 0 10","30 10 -4","0 -20 6"]},"texture":"materials/lshape","material":"lshape"}})JSON",
      2480, 0x75b766a788f68a91ULL },
    { "x7_smooth", "disc",
      R"JSON({"version":"PUED0003","puppet":{"bones":[{"name":"root","id":0,"origin":"0 0 0","angles":"0 0 0","parent":-1}],"subdivision":0,"holes":false,"extrusion":true,"extrusionsmoothing":3,"depth":{"values":["-20 0 10","40 0 -10"]},"texture":"materials/disc","material":"disc"}})JSON",
      1716, 0x0a1716d44beb4351ULL },
    { "w1_two", "disc",
      R"JSON({"version":"PUED0003","puppet":{"bones":[{"name":"root","id":0,"origin":"0 0 0","angles":"0 0 0","parent":-1},{"name":"arm","id":1,"origin":"30 0 0","angles":"0 0 0","parent":0}],"subdivision":0,"holes":false,"weights":[{"indices":"0 1 0 0","localpos":"-30 0 0","weights":"0.7 0.3 0 0"},{"indices":"1 0 0 0","localpos":"30 0 0","weights":"1 0 0 0"}],"texture":"materials/disc","material":"disc"},"skinning":true})JSON",
      2897, 0xd483d60bbef0f89aULL },
    { "w2_three", "disc",
      R"JSON({"version":"PUED0003","puppet":{"bones":[{"name":"root","id":0,"origin":"0 0 0","angles":"0 0 0","parent":-1},{"name":"arm","id":1,"origin":"30 0 0","angles":"0 0 0","parent":0}],"subdivision":1,"holes":false,"weights":[{"indices":"0 1 0 0","localpos":"-30 0 0","weights":"0.7 0.3 0 0"},{"indices":"1 0 0 0","localpos":"30 0 0","weights":"1 0 0 0"},{"indices":"1 0 0 0","localpos":"0 -30 0","weights":"0.6 0.4 0 0"}],"texture":"materials/disc","material":"disc"},"skinning":true})JSON",
      4921, 0x3fb808f0cb84c21cULL },
    { "w4_ext",
      "disc", R"JSON({"version":"PUED0003","puppet":{"bones":[{"name":"root","id":0,"origin":"0 0 0","angles":"0 0 0","parent":-1},{"name":"arm","id":1,"origin":"30 0 0","angles":"0 0 0","parent":0}],"subdivision":0,"holes":false,"weights":[{"indices":"0 1 0 0","localpos":"-30 0 0","weights":"0.7 0.3 0 0"},{"indices":"1 0 0 0","localpos":"30 0 0","weights":"1 0 0 0"},{"indices":"1 0 0 0","localpos":"0 -30 0","weights":"0.6 0.4 0 0"}],"extrusion":true,"depth":{"values":["-20 0 10","40 0 -10"]},"texture":"materials/disc","material":"disc"},"skinning":true})JSON",
      2897, 0xddf9d9aa1437f4cbULL },
    { "w6_unknownid", "disc",
      R"JSON({"version":"PUED0003","puppet":{"bones":[{"name":"root","id":0,"origin":"0 0 0","angles":"0 0 0","parent":-1},{"name":"arm","id":1,"origin":"30 0 0","angles":"0 0 0","parent":0}],"subdivision":0,"holes":false,"weights":[{"indices":"7 1 0 0","localpos":"0 0 0","weights":"0.5 0.5 0 0"}],"texture":"materials/disc","material":"disc"},"skinning":true})JSON",
      2897, 0xbe11341cb627dd96ULL },
    { "w3_noskin", "disc",
      R"JSON({"version":"PUED0003","puppet":{"bones":[{"name":"root","id":0,"origin":"0 0 0","angles":"0 0 0","parent":-1},{"name":"arm","id":1,"origin":"30 0 0","angles":"0 0 0","parent":0}],"subdivision":0,"holes":false,"weights":[{"indices":"0 1 0 0","localpos":"-30 0 0","weights":"0.7 0.3 0 0"},{"indices":"1 0 0 0","localpos":"30 0 0","weights":"1 0 0 0"}],"texture":"materials/disc","material":"disc"}})JSON",
      2001, 0xd4dd681d0eafb0adULL },
    { "w5_skin_noweights", "disc",
      R"JSON({"version":"PUED0003","puppet":{"bones":[{"name":"root","id":0,"origin":"0 0 0","angles":"0 0 0","parent":-1},{"name":"arm","id":1,"origin":"30 0 0","angles":"0 0 0","parent":0}],"subdivision":0,"holes":false,"texture":"materials/disc","material":"disc"},"skinning":true})JSON",
      1797, 0x0d5084494acd6482ULL },
};
}

TEST_CASE ("extrusion depths and weight samples of an automatic mesh are the real compiler's", "[editor]") {
    for (const auto& golden : SOURCE_GOLDEN) {
	INFO (golden.name);

	const Picture picture = shape (golden.shape);
	const PuppetPicture view { picture.width, picture.height, picture.alpha.data () };
	const auto mdl = compilePuppet (json::parse (golden.source), &view);

	CHECK (mdl.size () == golden.size);
	CHECK (fnv1a (mdl) == golden.hash);
    }
}

TEST_CASE ("an automatic mesh needs the picture and refuses what does not belong to it", "[editor]") {
    const json bones
	= json::array ({ { { "name", "root" }, { "origin", "0 0 0" }, { "angles", "0 0 0" }, { "parent", -1 } } });
    const json plain = { { "version", "PUED0003" },
			 { "puppet", { { "texture", "materials/x" }, { "material", "x" }, { "bones", bones } } } };
    const Picture empty = [] {
	Picture picture;

	picture.width = picture.height = 16;
	picture.alpha.assign (256, 7);

	return picture;
    }();
    const PuppetPicture view { empty.width, empty.height, empty.alpha.data () };

    CHECK_THROWS_WITH (compilePuppet (plain), Catch::Matchers::ContainsSubstring ("needs the picture"));
    CHECK_THROWS_WITH (compilePuppet (plain, &view), Catch::Matchers::ContainsSubstring ("alpha of 8 or more"));

    json withShapes = plain;

    withShapes["puppet"]["blendshapes"] = json::array ();
    CHECK_THROWS_WITH (compilePuppet (withShapes, &view), Catch::Matchers::ContainsSubstring ("no blend shapes"));

    // vertices without faces (or empty lists) are an automatic mesh too, like WE's compiler
    json half = plain;

    half["puppet"]["vertices"] = json::array ({ { { "id", 1 }, { "position", "0 0 0" } } });
    CHECK_THROWS_WITH (compilePuppet (half, &view), Catch::Matchers::ContainsSubstring ("alpha of 8 or more"));
}

TEST_CASE ("the ported OpenCV parts do what OpenCV does on small inputs", "[editor]") {
    std::vector<uint8_t> plane (25, 0);

    plane[12] = 255;

    const auto blurred = P::gaussianBlur (plane, 5, 5, 3);

    CHECK (blurred[12] == 64);
    CHECK (blurred[11] == 32);
    CHECK (blurred[6] == 16);
    CHECK (blurred[0] == 0);

    std::vector<uint8_t> mask (10 * 10, 0);

    for (int y = 2; y < 8; y++) {
	for (int x = 2; x < 8; x++) {
	    mask[static_cast<size_t> (y) * 10 + x] = 255;
	}
    }

    auto contours = P::findContours (mask, 10, 10, true);

    REQUIRE (contours.size () == 1);
    CHECK (contours[0].points.size () == 4);
    CHECK (contours[0].parent == -1);

    for (int y = 4; y < 6; y++) {
	for (int x = 4; x < 6; x++) {
	    mask[static_cast<size_t> (y) * 10 + x] = 0;
	}
    }

    contours = P::findContours (mask, 10, 10, true);
    REQUIRE (contours.size () == 2);
    CHECK (contours[0].child == 1);
    CHECK (contours[1].parent == 0);
    CHECK (P::findContours (mask, 10, 10, false).size () == 1);

    const auto simplified = P::approxPolyDP ({ { 0, 0 }, { 5, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } }, 2.0);

    CHECK (simplified.size () == 4);

    const std::vector<P::PointF> square { { 0, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } };

    CHECK (P::pointPolygonTest (square, { 5, 5 }) == 1);
    CHECK (P::pointPolygonTest (square, { 10, 5 }) == 0);
    CHECK (P::pointPolygonTest (square, { 15, 5 }) == -1);

    P::Subdiv subdiv ({ -100, -100, 300, 300 });

    for (const P::PointF& p : { P::PointF { 0, 0 }, P::PointF { 10, 0 }, P::PointF { 10, 10 }, P::PointF { 0, 10 } }) {
	subdiv.insert (p);
    }

    CHECK (subdiv.triangleList ().size () == 2);

    const auto edges = subdiv.edgeList ();
    const auto inside = std::count_if (edges.begin (), edges.end (), [] (const auto& e) {
	return e[0] >= 0 && e[0] <= 10 && e[1] >= 0 && e[1] <= 10 && e[2] >= 0 && e[2] <= 10 && e[3] >= 0 && e[3] <= 10;
    });

    CHECK (inside == 5);
}
