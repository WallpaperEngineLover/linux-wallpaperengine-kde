#include "WallpaperEngine/Render/Objects/PuppetPhysics.h"
#include "WallpaperEngine/Data/JSON.h"

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>

using namespace WallpaperEngine::Render::Objects;
using WallpaperEngine::Data::JSON::JSON;

namespace {
// the probe's script calls resetBonePhysicsSimulation here
constexpr size_t RESET_FRAME = 44;

glm::mat4 layerMatrix (const glm::vec3& origin, const glm::vec3& degrees) {
    glm::mat4 result = glm::translate (glm::mat4 (1.0f), origin);

    result = glm::rotate (result, glm::radians (degrees.z), glm::vec3 (0.0f, 0.0f, 1.0f));
    result = glm::rotate (result, glm::radians (degrees.y), glm::vec3 (0.0f, 1.0f, 0.0f));
    return glm::rotate (result, glm::radians (degrees.x), glm::vec3 (1.0f, 0.0f, 0.0f));
}

constexpr const char* SHARED
    = R"({"gd":"0 -1 0","ge":false,"ik":false,"lt":false,"ltmax":100,"m":20,"r":true,"rax":false,"ray":false,"raz":true,"re":false,"rf":20,"ri":30,"rs":200,"s":60,"se":true,"t":false,"tax":true,"tay":true,"taz":false,"tf":20,"ti":30,"tm":200.0,"tp":"60 0 0","ts":200,"la":false,"lamax":"0 0 0.6","lamin":"0 0 -0.6"})";

constexpr float STEPS[]
    = { 0.0707546f, 0.0708454f, 0.0707393f, 0.0712876f, 0.0711222f, 0.070891f,  0.070949f,  0.0708529f,
	0.0717147f, 0.0716646f, 0.0717186f, 0.0716964f, 0.0716967f, 0.0727565f, 0.0666827f, 0.0658425f,
	0.0667495f, 0.066738f,  0.0659531f, 0.0667465f, 0.0659344f, 0.0667603f, 0.0667326f, 0.0666745f,
	0.0667569f, 0.0668549f, 0.066705f,  0.0671066f, 0.0667861f, 0.0657675f, 0.0660142f, 0.0668125f,
	0.0658587f, 0.066643f,  0.0667288f, 0.0667332f, 0.0667333f, 0.0669392f, 0.0668721f, 0.0668194f,
	0.0667283f, 0.0667296f, 0.0667565f, 0.0678051f, 0.0658485f, 0.0658594f, 0.0668368f, 0.0658465f,
	0.0660597f, 0.0668156f, 0.0668215f, 0.0667811f, 0.0667573f, 0.0667871f, 0.066739f,  0.066755f };

struct Recorded {
    const char* name;
    size_t bone;
    const char* changes;
    // x axis and origin of the bone after frames 15, 43 and 55
    glm::vec4 poses[3];
};

const Recorded RECORDED[] = {
    { "hinge",
      1,
      R"({"la":true,"lamax":"0 0 0.2","lamin":"0 0 -0.3"})",
      { { 0.758606f, 0.651549f, 957.609f, 529.093f },
	{ -0.0170258f, -0.991734f, 860.501f, 619.063f },
	{ -0.0890904f, -0.991549f, 864.971f, 618.479f } } },
    { "three axes limited",
      3,
      R"({"la":true,"lamax":"0.25 0.25 0.25","lamin":"-0.3 -0.3 -0.3","rax":true,"ray":true})",
      { { 0.758606f, 0.651549f, 972.93f, 541.949f },
	{ -0.0164828f, -0.991648f, 860.226f, 599.225f },
	{ -0.0566935f, -0.993746f, 863.238f, 598.642f } } },
    { "gravity",
      4,
      R"({"ge":true,"m":60,"rs":50})",
      { { 0.893726f, -0.448613f, 980.591f, 548.377f },
	{ 0.00303396f, -0.992525f, 860.088f, 589.306f },
	{ -0.0898433f, -0.991467f, 862.371f, 588.724f } } },
    { "rigid gravity",
      5,
      R"({"ge":true,"re":true,"rf":5,"se":false})",
      { { -0.0907656f, -0.995872f, 988.251f, 554.805f },
	{ -0.0957167f, -0.984501f, 859.951f, 579.387f },
	{ -0.231105f, -0.96544f, 861.505f, 578.806f } } },
    { "total limit",
      7,
      R"({"lt":true,"ltmax":3,"rf":2,"rs":600})",
      { { 0.788469f, 0.615074f, 1003.57f, 567.66f },
	{ -0.13606f, -0.978217f, 859.675f, 559.549f },
	{ -0.034724f, -0.995873f, 859.771f, 558.97f } } },
    { "moves far",
      11,
      R"({"r":false,"t":true,"tf":2,"ti":5,"tm":25.0,"ts":900})",
      { { 0.766044f, 0.642788f, 1026.24f, 573.229f },
	{ -0.0137528f, -0.991893f, 857.476f, 515.454f },
	{ -0.0866652f, -0.991808f, 850.879f, 511.24f } } },
    { "moves on x",
      14,
      R"({"r":false,"t":true,"tay":false})",
      { { 0.766044f, 0.642788f, 1052.53f, 608.737f },
	{ -0.0137528f, -0.991893f, 858.752f, 492.941f },
	{ -0.0866652f, -0.991808f, 854.172f, 494.89f } } },
    { "moves and turns",
      15,
      R"({"ge":true,"m":10,"t":true})",
      { { 0.791415f, 0.611279f, 1062.79f, 512.127f },
	{ 0.0114406f, -0.99273f, 872.933f, 386.097f },
	{ 0.0702724f, -0.995538f, 869.631f, 387.19f } } },
};

// the bones of tools/wecompare/probes/bone_physics.py: one behind the other below a resting root
class Replay {
public:
    Replay (const std::string& physics, size_t index, bool before29 = false) :
	m_physics (PuppetBonePhysics::parse (physics)),
	m_bone (
	    glm::translate (glm::mat4 (1.0f), glm::vec3 (static_cast<float> (index + 1) * 10.0f - 80.0f, 10.0f, 0.0f))
	) {
	if (before29) {
	    m_physics.convertFromBefore29 ();
	}
    }

    const glm::mat4& step (const glm::mat4& layer, float dt) {
	const glm::mat4 world = layer * m_bone;

	// the first frame already falls, from where the bone is
	m_scene = world * stepPuppetBonePhysics (m_physics, m_state, world, m_started ? m_scene : world, dt, 1.0f);
	m_started = true;
	return m_scene;
    }

    void reset () { m_state = {}; }

private:
    PuppetBonePhysics m_physics;
    PuppetBonePhysicsState m_state;
    glm::mat4 m_bone;
    glm::mat4 m_scene { 1.0f };
    bool m_started = false;
};
}

// LWE_BONE_PHYSICS_STEPS=<steps.json of bone_physics.py collect>: the largest difference to live WE per constraint
TEST_CASE ("Bone physics replays a recording of live WE", "[.bonephysics]") {
    const char* path = std::getenv ("LWE_BONE_PHYSICS_STEPS");
    REQUIRE (path != nullptr);
    const JSON recording = JSON::parse (std::ifstream (path));
    const auto& frames = recording["frames"];
    const auto vec
	= [] (const JSON& v) { return glm::vec3 (v[0].get<float> (), v[1].get<float> (), v[2].get<float> ()); };

    for (size_t bone = 0; bone < recording["physics"].size (); bone++) {
	Replay replay (recording["physics"][bone].get<std::string> (), bone, recording.value ("version", 26) < 26);
	float turned = 0.0f, moved = 0.0f;
	size_t first = 0;

	for (size_t i = 0; i + 1 < frames.size (); i++) {
	    const auto& frame = frames[i];
	    if (i == RESET_FRAME) {
		replay.reset ();
	    }
	    const glm::mat4 ours = replay.step (
		layerMatrix (vec (frame["origin"]), vec (frame["angles"])), frames[i + 1]["dt"].get<float> ()
	    );
	    const auto& we = frames[i + 1]["bones"][bone];

	    for (int k = 0; k < 9; k++) {
		const float difference = std::abs (ours[k / 3 + (k >= 6)][k % 3] - we[k].get<float> ());
		(k < 6 ? turned : moved) = std::max (k < 6 ? turned : moved, difference);
		if (first == 0 && difference > (k < 6 ? 0.002f : 0.05f)) {
		    first = i;
		}
	    }
	}

	std::cout << recording["names"][bone].get<std::string> () << ": axes " << turned << ", origin " << moved
		  << (first ? ", differs from frame " + std::to_string (first) : "") << "\n";
    }
}

// the same probe as an MDLV0023 file (bone_physics.py make --old) follows live WE with these numbers only
TEST_CASE ("Bone physics of models from before WE 2.9 is converted", "[puppet]") {
    const auto converted = [] (const char* changes) {
	JSON physics = JSON::parse (R"({"r":true,"se":true,"re":false,"ri":30,"rs":200,"rf":20,"m":50,"gd":"0 -1 0"})");
	physics.update (JSON::parse (changes));
	auto result = PuppetBonePhysics::parse (physics.dump ());
	result.convertFromBefore29 ();
	return result;
    };

    const auto spring = converted ("{}");
    CHECK (spring.rotationInertia == Catch::Approx (0.49f));
    CHECK (spring.rotationStiffness == Catch::Approx (150.0f));
    CHECK (spring.rotationFriction == Catch::Approx (20.0f));

    const auto rigid = converted (R"({"re":true})");
    CHECK (rigid.rotationInertia == Catch::Approx (0.35f));
    CHECK (rigid.rotationStiffness == Catch::Approx (200.0f));
    CHECK (rigid.rotationFriction == Catch::Approx (20.0f));
    CHECK (rigid.mass == Catch::Approx (50.0f));

    const auto hanging = converted (R"({"re":true,"ge":true})");
    CHECK (hanging.mass == Catch::Approx (210.0f));
    CHECK (hanging.rotationFriction == Catch::Approx (13.333333f));
    CHECK (converted (R"({"re":true,"ge":true,"t":true})").mass == Catch::Approx (50.0f));

    CHECK (converted (R"({"r":false,"t":true})").rotationInertia == Catch::Approx (0.7f));
}

// live WE 2.9.72: the layer is thrown, turned and tilted, the bones hang on it with one constraint each
TEST_CASE ("Bone physics follows WE 2.9 step by step", "[puppet]") {
    for (const auto& recorded : RECORDED) {
	JSON physics = JSON::parse (SHARED);
	physics.update (JSON::parse (recorded.changes));
	Replay replay (physics.dump (), recorded.bone);

	for (size_t i = 0; i < std::size (STEPS); i++) {
	    if (i == RESET_FRAME) {
		replay.reset ();
	    }

	    const auto n = static_cast<float> (i);
	    const float turn = i < 2 ? 0.0f
		: i < 16             ? 40.0f
		: i < 30             ? 40.0f - (n - 16.0f) * 6.0f
				     : -70.0f + 25.0f * std::sin (n);
	    const float tilt = i < 36 ? 0.0f : 15.0f * std::sin (n * 0.7f);
	    const float x = i < 8 ? 900.0f : i < 22 ? 1010.0f : i < 40 ? 1010.0f - (n - 22.0f) * 9.0f : 850.0f;
	    const glm::mat4 pose = replay.step (
		layerMatrix ({ x, i < 12 ? 500.0f : 560.0f, 0.0f }, { tilt, tilt * 0.5f, turn }), STEPS[i]
	    );

	    const size_t checks[] = { 15, 43, 55 };
	    const auto* found = std::ranges::find (checks, i);
	    if (found == std::end (checks)) {
		continue;
	    }

	    const glm::vec4& expected = recorded.poses[found - checks];
	    INFO (recorded.name << " frame " << i);
	    CHECK (pose[0].x == Catch::Approx (expected.x).margin (1e-4));
	    CHECK (pose[0].y == Catch::Approx (expected.y).margin (1e-4));
	    CHECK (pose[3].x == Catch::Approx (expected.z).margin (0.02));
	    CHECK (pose[3].y == Catch::Approx (expected.w).margin (0.02));
	}
    }
}
