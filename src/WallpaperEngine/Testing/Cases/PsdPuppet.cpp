#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cmath>
#include <set>
#include <sstream>

#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PsdPuppet.h"
#include "WallpaperEngine/Testing/PsdFixture.h"

using Catch::Approx;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::MessageMatches;
using nlohmann::json;
using namespace WallpaperEngine::Editor;
using WallpaperEngine::Testing::PsdFixture;

namespace {
PsdPuppet::Rig rigOf (const PsdFixture& fixture) { return PsdPuppet::read (PsdDocument::read (fixture.bytes ())); }

template <typename Fill> PsdFixture single (const Fill& fill) {
    PsdFixture made (100, 100);

    made.begin ();
    made.begin ();
    fill (made);
    made.end ("Body", 2);
    made.end ("Rig", 1);

    return made;
}

std::array<uint8_t, 4> pixelOf (const TextureImage& image, int x, int y) {
    const auto at = (static_cast<size_t> (y) * image.width + x) * 4;

    return { image.rgba[at], image.rgba[at + 1], image.rgba[at + 2], image.rgba[at + 3] };
}
}

TEST_CASE ("the layers of a psd", "[editor]") {
    for (const int compression : { 0, 1 }) {
	PsdFixture fixture (300, 60);

	CAPTURE (compression);
	fixture.paint (
	    "under", 5, { -10, 4, 200, 30 }, { 1, 2, 3, 128 }, { .visible = false, .compression = compression }
	);
	fixture.begin ();
	fixture.paint ("in", 6, { 0, 0, 2, 2 }, { 9, 9, 9, 255 }, { .compression = compression });
	fixture.end ("group", 7);

	const auto document = PsdDocument::read (fixture.bytes ());

	CHECK (document.width == 300);
	REQUIRE (document.top.size () == 2);

	const auto& group = document.layers[document.top[0]];
	const auto& under = document.layers[document.top[1]];

	CHECK (group.group);
	CHECK (group.name == "group");
	REQUIRE (group.children.size () == 1);
	CHECK (document.layers[group.children[0]].name == "in");
	CHECK (under.id == 5u);
	CHECK_FALSE (under.visible);
	CHECK (under.left == -10);

	const auto image = document.pixels (under);

	CHECK (image.width == 210);
	CHECK (pixelOf (image, 209, 25) == std::array<uint8_t, 4> { 1, 2, 3, 128 });
    }
}

TEST_CASE ("a psd layer name in an old code page is still text", "[editor]") {
    PsdFixture fixture (20, 20);

    fixture.paint ("T\x90te", 5, { 0, 0, 2, 2 }, { 9, 9, 9, 255 });
    fixture.paint ("T\xc3\xaate", 6, { 0, 0, 2, 2 }, { 9, 9, 9, 255 });

    const auto document = PsdDocument::read (fixture.bytes ());

    CHECK (document.layers[0].name == "T\xef\xbf\xbdte");
    CHECK (document.layers[1].name == "T\xc3\xaate");
}

TEST_CASE ("a damaged psd is refused and never read past its end", "[editor]") {
    const auto whole = PsdFixture::character ().bytes ();

    for (size_t length = 0; length + 2 < whole.size (); length += 7) {
	CAPTURE (length);

	CHECK_THROWS ([&] {
	    const auto document
		= PsdDocument::read ({ whole.begin (), whole.begin () + static_cast<std::ptrdiff_t> (length) });

	    PsdPuppet::read (document);
	}());
    }

    for (size_t at = 26; at < whole.size (); at += 3) {
	auto changed = whole;

	changed[at] ^= 0xff;

	try {
	    PsdPuppet::read (PsdDocument::read (changed));
	} catch (const std::runtime_error&) { }
    }
}

TEST_CASE ("the rig of a psd", "[editor]") {
    const auto rig = rigOf (PsdFixture::character ());

    REQUIRE (rig.joints.size () == 4);
    CHECK (rig.joints[0].name == "Body");
    CHECK (rig.joints[0].x == 100.0f);
    CHECK (rig.joints[0].y == 195.0f);
    CHECK (rig.joints[1].name == "Head");
    // where the face covers the shirt
    CHECK (rig.joints[1].x == 100.0f);
    CHECK (rig.joints[1].y == 92.5f);
    CHECK (rig.joints[2].parent == 1);
    CHECK (rig.joints[3].name == "Arm");
    REQUIRE (rig.limbs.size () == 4);
    CHECK (rig.limbs[0].name == "Eyes");
    CHECK (rig.limbs[0].appearances);
    CHECK (rig.limbs[0].components[0].name == "open");
    CHECK (rig.limbs[3].name == "Arm");
    CHECK (rig.warnings.empty ());
}

TEST_CASE ("what a psd puppet may not have", "[editor]") {
    const auto refuses = [] (const PsdFixture& fixture, const char* why) {
	CHECK_THROWS_MATCHES (rigOf (fixture), std::runtime_error, MessageMatches (ContainsSubstring (why)));
    };
    constexpr std::array<uint8_t, 4> red { 255, 0, 0, 255 };
    constexpr std::array box { 10, 10, 20, 20 };

    refuses (single ([&] (auto& to) { to.paint ("a", 3, box, red, { .blend = "mul " }); }), "Normal blending");
    refuses (single ([&] (auto& to) { to.paint ("a", 3, box, red, { .extraKey = "TySh" }); }), "Smart Objects");
    refuses (single ([&] (auto& to) { to.paint ("a", 3, box, red, { .extraKey = "vmsk" }); }), "rasterized");
    refuses (single ([&] (auto& to) { to.paint ("a", 3, box, { 1, 1, 1, 0 }); }), "artwork is empty");
    refuses (single ([&] (auto& to) { to.paint ("a", 3, box, red, { .visible = false }); }), "artwork is empty");
    refuses (single ([&] (auto& to) { to.paint ("joint", 3, box, red); }), "contains no artwork");
    refuses (
	single ([&] (auto& to) {
	    to.paint ("a", 3, box, red);
	    to.begin ();
	    to.end ("tail", 4);
	}),
	"needs a direct painted marker"
    );
    refuses (
	single ([&] (auto& to) {
	    to.paint ("a", 3, box, red);
	    to.begin ();
	    to.paint ("b", 5, box, red);
	    to.end ("tail", 4);
	    to.paint ("c", 6, box, red);
	}),
	"split around a child"
    );
    refuses (
	single ([&] (auto& to) {
	    to.paint ("a", 3, box, red);
	    to.begin ();
	    to.paint ("b", 5, box, red);
	    to.end ("Appearances", 4);
	}),
	"cannot contain shared painting"
    );

    PsdFixture none (10, 10);

    none.paint ("a", 3, { 0, 0, 5, 5 }, red);
    refuses (none, "no Rig group");
}

TEST_CASE ("the layers of a joint become one picture", "[editor]") {
    const auto rig = rigOf (single ([] (auto& to) {
	to.paint ("under", 3, { 10, 10, 30, 30 }, { 200, 0, 0, 255 });
	to.paint ("over", 4, { 20, 20, 40, 40 }, { 0, 100, 0, 255 }, { .opacity = 128 });
	to.paint ("hidden", 5, { 0, 0, 90, 90 }, { 0, 0, 0, 255 }, { .visible = false });
    }));
    const auto& part = rig.limbs[0].components[0];

    CHECK (part.x == 10);
    CHECK (part.image.width == 30);
    CHECK (pixelOf (part.image, 5, 5) == std::array<uint8_t, 4> { 200, 0, 0, 255 });
    CHECK (pixelOf (part.image, 15, 15) == std::array<uint8_t, 4> { 100, 50, 0, 255 });
    CHECK (pixelOf (part.image, 25, 25) == std::array<uint8_t, 4> { 0, 100, 0, 128 });
    CHECK (pixelOf (part.image, 25, 5)[3] == 0);

    CHECK (PsdPuppet::build (rig).bones.size () == 2);
}

TEST_CASE ("the sheet of a psd puppet", "[editor]") {
    const auto rig = rigOf (PsdFixture::character ());
    const auto puppet = PsdPuppet::build (rig);

    REQUIRE (puppet.bones.size () == 4);

    for (size_t i = 0; i < puppet.bones.size (); i++) {
	const auto& bone = puppet.bones[i];

	CAPTURE (bone.name);
	CHECK (bone.x + bone.shift[0] == Approx (rig.joints[i].x - 100.0f));
	CHECK (bone.y + bone.shift[1] == Approx (120.0f - rig.joints[i].y));
    }

    CHECK (puppet.bones[2].priority > puppet.bones[1].priority);
    CHECK (puppet.bones[3].priority < puppet.bones[0].priority);
    REQUIRE (puppet.groups.size () == 1);

    const json& group = puppet.groups[0];

    CHECK (group["type"] == "mesh");
    CHECK (group["reference"] == group["appearances"][0]["id"]);
    CHECK (group["appearances"][0]["offset"] == "0 0");
    REQUIRE (group["appearances"].size () == 2);
    CHECK (group["appearances"][1]["shapes"].size () == 1);
    CHECK (
	PsdPuppet::build (rig, { { "groups", { { "31", 40 } } }, { "drawings", { { "32", 41 } } } }).groups[0]["id"]
	== 40
    );

    std::vector<std::pair<float, float>> joints;
    std::vector<int> parents;

    for (const auto& bone : puppet.bones) {
	joints.emplace_back (bone.x, bone.y);
	parents.push_back (bone.parent);
    }

    json source = ObjectTemplates::skeletonPuppet (joints, parents, 1, 0.0, 0);

    source["puppet"]["appearancegroups"] = puppet.groups;

    const json weights = PsdPuppet::weights (source, puppet);
    std::set<std::string> used;

    for (const auto& sample : weights) {
	used.insert (sample["indices"].get<std::string> ());
	CHECK (sample["weights"] == "1.00000 0.00000 0.00000 0.00000");
    }

    CHECK (used == std::set<std::string> { "0 0 0 0", "1 0 0 0", "2 0 0 0", "3 0 0 0" });
}

TEST_CASE ("the reference pose moves bones against their parents", "[editor]") {
    const json pose
	= PsdPuppet::referencePose ({ { 10, 0 }, { 10, 0 }, { 10, 5 } }, { -1, 0, 1 }, { 0, 0, std::acos (0.0) });

    REQUIRE (pose.size () == 2);
    CHECK (pose[0]["transform"] == "1 0 0 0 0 1 0 0 0 0 1 0 10 0 0 1");
    CHECK (pose[1]["id"] == 2);

    std::istringstream numbers (pose[1]["transform"].get<std::string> ());
    std::array<double, 16> read {};

    for (double& value : read) {
	numbers >> value;
    }

    CHECK (read[12] == Approx (5.0));
    CHECK (read[13] == Approx (0.0).margin (1e-9));
}

TEST_CASE ("a psd that nests its groups without end is refused", "[editor]") {
    const auto nested = [] (uint32_t groups) {
	PsdFixture file (32, 32);

	for (uint32_t i = 0; i < groups; i++) {
	    file.begin ();
	}

	file.paint ("paint", 1, { 4, 4, 8, 8 }, { 1, 2, 3, 255 });

	for (uint32_t i = 0; i < groups; i++) {
	    file.end ("group", i + 2);
	}

	return PsdDocument::read (file.bytes ());
    };

    CHECK (nested (100).layers.size () == 101);
    CHECK_THROWS_WITH (nested (15000), "The PSD nests its layer groups too deep.");
}
