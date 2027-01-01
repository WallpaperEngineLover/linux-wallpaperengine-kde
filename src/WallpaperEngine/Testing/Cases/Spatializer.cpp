#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <vector>

#include "WallpaperEngine/Audio/Spatializer.h"

using namespace WallpaperEngine::Audio;
using Catch::Matchers::WithinAbs;

// Live WE 2.9.74 under Wine (tools/wecompare sound captures, 440 Hz at amplitude 0.5, master 0.5): RMS per speaker
// mono 0.1768 / 0.1768, two channel wav 0.0884 / 0.0884 (a tone on the left channel only stays left), mp3 stereo at
// full level; a spatialized mono sound at the scene's left edge (WE's listener space position -0.4327 0 0.9015,
// minimum distance 0.1, rolloff 1) 0.0127 / 0.0050, at a quarter (-0.2334 0 0.9724) 0.0109 / 0.0068, in the middle
// 0.0088 / 0.0088
namespace {
float rms (float gain) { return 0.5f * 0.5f * gain * 0.70710678f; }
}

TEST_CASE ("WE 2.9 places sounds on two speakers like miniaudio's spatializer", "[audio][spatializer]") {
    CHECK (layoutGain (1, false) == 1.0f);
    CHECK (layoutGain (2, false) == 0.5f);
    CHECK (layoutGain (2, true) == 1.0f);
    CHECK_THAT (rms (layoutGain (1, false)), WithinAbs (0.1768, 1e-4));
    CHECK_THAT (rms (layoutGain (2, false)), WithinAbs (0.0884, 1e-4));

    const glm::vec2 still = spatialGains (glm::vec3 (0.0f), 1.0f, 1.0f);

    CHECK (still.x == 1.0f);
    CHECK (still.y == 1.0f);

    const glm::vec2 left = spatialGains ({ -0.432731f, 0.0f, 0.901523f }, 0.1f, 1.0f);

    CHECK_THAT (rms (left.x), WithinAbs (0.0127, 1e-4));
    CHECK_THAT (rms (left.y), WithinAbs (0.0050, 1e-4));

    const glm::vec2 quarter = spatialGains ({ -0.233373f, 0.0f, 0.972387f }, 0.1f, 1.0f);

    CHECK_THAT (rms (quarter.x), WithinAbs (0.0109, 1e-4));
    CHECK_THAT (rms (quarter.y), WithinAbs (0.0068, 1e-4));

    const glm::vec2 middle = spatialGains ({ 0.0f, 0.0f, 1.0f }, 0.1f, 1.0f);

    CHECK_THAT (rms (middle.x), WithinAbs (0.0088, 1e-4));
    CHECK (middle.x == middle.y);

    // a speaker never drops below a fifth of the distance gain, and the gain never rises above 1
    const glm::vec2 hardLeft = spatialGains ({ -3.0f, 0.0f, 0.0f }, 1.0f, 1.0f);

    CHECK_THAT (hardLeft.x, WithinAbs (1.0f / 3.0f, 1e-6));
    CHECK_THAT (hardLeft.y, WithinAbs (0.2f / 3.0f, 1e-6));
    CHECK (spatialGains ({ 0.0f, 0.0f, 0.5f }, 1.0f, 1.0f).x == 0.5f);
    CHECK (spatialGains ({ 0.0f, 0.0f, 99999.0f }, 0.1f, 1.0f).x < 1e-6f);

    // 0 / 0: miniaudio's clamp takes the upper end for what is no number, one such gain would silence every sound
    CHECK (spatialGains (glm::vec3 (0.0f), 0.0f, 1.0f) == glm::vec2 (1.0f));
    CHECK (spatialGains ({ 0.0f, 0.0f, 5.0f }, 0.0f, 0.0f) == glm::vec2 (0.5f));
    CHECK (spatialGains (glm::vec3 (std::nanf ("")), 1.0f, 1.0f).x < 1e-6f);
}

// miniaudio 0.11.22's own ma_gainer (2 channels, 384 frames, SSE2) fed the same calls: gains 0.2 / 0.05 at master 0.7,
// 0.04 / 0.3 from the fourth chunk, master 0.35 from the tenth
TEST_CASE ("WE 2.9's speaker gains glide like miniaudio's gainer, chunk by chunk", "[audio][spatializer]") {
    const auto run = [] (int frames) {
	SpatialGainer gainer (48000);
	glm::vec2 target (0.2f, 0.05f);
	float master = 0.7f;
	std::vector<glm::vec2> out;

	for (int chunk = 0; chunk < 16; chunk++) {
	    if (chunk == 3) {
		target = glm::vec2 (0.04f, 0.3f);
	    }

	    if (chunk == 9) {
		master = 0.35f;
	    }

	    gainer.begin (target, master, frames);

	    for (int i = 0; i < frames; i++) {
		out.push_back (gainer.next ());
	    }
	}

	return out;
    };
    const auto check = [] (glm::vec2 gain, float left, float right) {
	CHECK_THAT (gain.x, WithinAbs (left, 1e-9));
	CHECK_THAT (gain.y, WithinAbs (right, 1e-9));
    };

    SECTION ("64 frame chunks: the first gains at once, then pairs of frames and a jump at every chunk") {
	const auto out = run (64);

	check (out[0], 0.140000001f, 0.0350000001f);
	check (out[191], 0.139999986f, 0.0350000076f);
	check (out[192], 0.139999986f, 0.0350000076f);
	check (out[193], 0.139708325f, 0.0354557373f);
	check (out[194], 0.139708325f, 0.0354557373f);
	check (out[195], 0.139416665f, 0.0359114669f);
	check (out[255], 0.130666852f, 0.0495833568f);
	check (out[256], 0.121333323f, 0.06416668f);
	check (out[257], 0.121090271f, 0.064546451f);
	check (out[575], 0.0692594722f, 0.145532236f);
	check (out[576], 0.0327542797f, 0.0756964311f);
	check (out[577], 0.0327054411f, 0.0757727399f);
	check (out[1023], 0.0197573807f, 0.0960040763f);
    }

    SECTION ("an odd chunk's last frame keeps the chunk's first gain") {
	const auto out = run (37);

	check (out[110], 0.139999986f, 0.0350000076f);
	check (out[147], 0.139999986f, 0.0350000076f);
	check (out[148], 0.129208326f, 0.0518619865f);
	check (out[149], 0.12894477f, 0.0522738025f);
	check (out[591], 0.030602254f, 0.079058975f);
    }
}

// measured with one tone per channel in live WE 2.9.74
TEST_CASE ("Files of many channels keep their front, back and side pairs", "[audio][spatializer]") {
    const auto left = [] (const int channels, const bool wav) {
	const auto matrix = downmixMatrix (channels, wav);
	return std::vector<double> (matrix.begin (), matrix.begin () + channels);
    };

    CHECK (left (3, true) == std::vector<double> { 0.5, 0.0, 0.0 });
    CHECK (left (4, true) == std::vector<double> { 0.5, 0.0, 0.0, 0.0 });
    CHECK (left (4, false) == std::vector<double> { 0.5, 0.0, 0.5, 0.0 });
    CHECK (left (6, true) == std::vector<double> { 0.5, 0.0, 0.0, 0.0, 1.0, 0.0 });
    CHECK (left (6, false) == std::vector<double> { 0.5, 0.0, 0.0, 0.0, 0.5, 0.0 });
    CHECK (left (8, true) == std::vector<double> { 0.5, 0.0, 0.0, 0.0, 0.5, 0.0, 1.0, 0.0 });

    const auto matrix = downmixMatrix (6, true);
    CHECK (
	std::vector<double> (matrix.begin () + 6, matrix.end ()) == std::vector<double> { 0.0, 0.5, 0.0, 0.0, 0.0, 1.0 }
    );
}
