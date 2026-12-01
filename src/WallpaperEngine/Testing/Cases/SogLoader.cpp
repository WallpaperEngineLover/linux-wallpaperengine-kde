#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <map>
#include <stdexcept>
#include <string>

#include "SogFixture.h"
#include "WallpaperEngine/Splat/SogLoader.h"

using Catch::Approx;
using namespace WallpaperEngine::Splat;

namespace {
std::string fileOf (const std::string& name) {
    using namespace SogFixture;

    if (name == "means_l.webp") {
	return { reinterpret_cast<const char*> (means_l_webp), means_l_webp_size };
    }

    if (name == "means_u.webp") {
	return { reinterpret_cast<const char*> (means_u_webp), means_u_webp_size };
    }

    if (name == "quats.webp") {
	return { reinterpret_cast<const char*> (quats_webp), quats_webp_size };
    }

    if (name == "scales.webp") {
	return { reinterpret_cast<const char*> (scales_webp), scales_webp_size };
    }

    if (name == "sh0.webp") {
	return { reinterpret_cast<const char*> (sh0_webp), sh0_webp_size };
    }

    throw std::runtime_error ("no file " + name);
}
}

TEST_CASE ("a SOG of four splats loads the centers and scales its format asks for", "[splat]") {
    const SplatCloud cloud = loadSog (SogFixture::meta, fileOf);

    REQUIRE (cloud.count == 4);
    REQUIRE (cloud.textureWidth == 2);
    REQUIRE (cloud.textureHeight == 2);
    REQUIRE (cloud.centerAndColor.size () == 16);
    REQUIRE (cloud.scale.size () == 16);

    for (size_t splat = 0; splat < 4; splat++) {
	for (size_t axis = 0; axis < 3; axis++) {
	    CHECK (
		cloud.centerAndColor[splat * 4 + axis] == Approx (SogFixture::centers[splat * 3 + axis]).epsilon (1e-5)
	    );
	    CHECK (cloud.scale[splat * 4 + axis] == Approx (SogFixture::scales[splat * 3 + axis]).epsilon (1e-5));
	}

	const float* rotation = &cloud.rotation[splat * 4];

	CHECK (
	    std::sqrt (
		rotation[0] * rotation[0] + rotation[1] * rotation[1] + rotation[2] * rotation[2]
		+ rotation[3] * rotation[3]
	    )
	    == Approx (1.0f).epsilon (1e-4)
	);
    }
}

TEST_CASE ("a SOG with a missing picture is refused", "[splat]") {
    const auto without = [] (const std::string& name) {
	if (name == "quats.webp") {
	    throw std::runtime_error ("missing");
	}

	return fileOf (name);
    };

    CHECK_THROWS (loadSog (SogFixture::meta, without));
}
