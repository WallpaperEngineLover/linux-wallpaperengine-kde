#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "WallpaperEngine/Render/Objects/PuppetRig.h"

using WallpaperEngine::Render::Objects::PuppetAnimationClip;
using WallpaperEngine::Render::Objects::puppetDuration;
using WallpaperEngine::Render::Objects::puppetFrameTime;

// WE stores frameCount / fps and 1 / fps; live WE reports 11 for a 330 frame clip at 30 fps, the frame count
// times the frame time is 11.000000953674316
TEST_CASE ("A clip's duration is its frame count over its fps") {
    PuppetAnimationClip clip;
    clip.fps = 30.0f;
    clip.frameCount = 330;

    CHECK (puppetDuration (clip) == 11.0f);
    CHECK (puppetFrameTime (clip) == static_cast<float> (1.0 / 30.0));
    CHECK (
	static_cast<double> (static_cast<float> (1.0 / static_cast<double> (puppetFrameTime (clip))))
	== 29.999998092651367
    );
}

namespace {
using WallpaperEngine::Render::Objects::PuppetActiveAnimation;
using WallpaperEngine::Render::Objects::stepPuppetClock;

// a 10 frame clip at 10 fps: duration 1, events at 0, 0.5 and on the end frame
PuppetActiveAnimation clockWithEvents (uint32_t flags) {
    PuppetActiveAnimation clock;

    clock.clip.fps = 10.0f;
    clock.clip.frameCount = 10;
    clock.clip.events = { { 0.0f, "start" }, { 0.5f, "middle" }, { 10.0f * puppetFrameTime (clock.clip), "end" } };
    clock.flags = flags;
    return clock;
}

std::vector<std::string> step (PuppetActiveAnimation& clock, float delta) {
    std::vector<std::string> fired;

    stepPuppetClock (clock, puppetFrameTime (clock.clip), puppetDuration (clock.clip), delta, &fired);
    return fired;
}
}

TEST_CASE ("A looping clip fires its last frame event when it wraps") {
    auto clock = clockWithEvents (0);

    clock.time = 0.8f;
    CHECK (step (clock, 0.3f) == std::vector<std::string> { "end", "start" });
    CHECK (clock.time == std::fmod (1.1f, 1.0f));
    CHECK (step (clock, 0.5f) == std::vector<std::string> { "middle" });
}

TEST_CASE ("A step over several loops fires the events of every lap") {
    auto clock = clockWithEvents (0);

    clock.time = 0.25f;

    const auto fired = step (clock, 2.5f);

    CHECK (fired == std::vector<std::string> { "middle", "end", "start", "middle", "end", "start", "middle" });
    CHECK (clock.time == std::fmod (2.75f, 1.0f));
}

TEST_CASE ("A step over millions of loops ends after a bounded number of laps") {
    auto clock = clockWithEvents (0);

    CHECK (step (clock, 1e12f).size () <= 3 * 257);
    CHECK (clock.time >= 0.0f);
    CHECK (clock.time <= 1.0f);
}

TEST_CASE ("A single clip stops on its end and fires the end event") {
    auto clock = clockWithEvents (2);

    clock.time = 0.9f;

    const auto fired = step (clock, 0.5f);

    CHECK (fired == std::vector<std::string> { "end" });
    CHECK (clock.time == 1.0f);
    CHECK ((clock.flags & 0x40000000) != 0);
    CHECK (step (clock, 0.5f).empty ());
}

TEST_CASE ("A mirrored clip turns at its end once and plays back") {
    auto clock = clockWithEvents (1);

    clock.time = 0.9f;
    CHECK (step (clock, 0.2f) == std::vector<std::string> { "end" });
    CHECK ((clock.flags & 0x80000000) != 0);
    CHECK (std::fabs (clock.time - 0.9f) < 1e-6f);

    clock.time = 0.6f;
    CHECK (step (clock, 0.2f) == std::vector<std::string> { "middle" });
}

TEST_CASE ("Events passed backwards come from the latest time down") {
    auto clock = clockWithEvents (2);

    clock.time = 1.0f;
    clock.flags |= 0x80000000;
    CHECK (step (clock, 0.6f) == std::vector<std::string> { "end", "middle" });
}

TEST_CASE ("A paused or empty step does nothing") {
    auto clock = clockWithEvents (0x20000000);

    clock.time = 0.4f;
    CHECK (step (clock, 0.3f).empty ());
    CHECK (clock.time == 0.4f);

    clock.flags = 0;
    CHECK (step (clock, 0.0f).empty ());
}

// cases recorded from WE's machine code by tools/wecompare/probes/clock_kernels.py
TEST_CASE ("The clip clock on a file of recorded steps", "[.clockkernels]") {
    const char* path = std::getenv ("LWE_CLOCK_CASES");
    REQUIRE (path != nullptr);
    std::ifstream file (path);
    int cases = 0, wrong = 0;
    std::string report;

    for (std::string line; std::getline (file, line); cases++) {
	std::istringstream parts (line);
	std::string input, marks, output, after, names;
	std::getline (parts, input, '|');
	std::getline (parts, marks, '|');
	std::getline (parts, output, '|');
	std::getline (parts, after, '|');
	std::getline (parts, names);

	PuppetActiveAnimation clock;
	float delta = 0.0f;
	std::istringstream (input) >> clock.clip.fps >> clock.clip.frameCount >> clock.flags >> clock.time >> delta;

	std::istringstream times (marks);
	for (float time; times >> time;) {
	    clock.clip.events.push_back ({ time, std::to_string (clock.clip.events.size ()) });
	}

	std::vector<std::string> fired;
	const auto ours
	    = stepPuppetClock (clock, puppetFrameTime (clock.clip), puppetDuration (clock.clip), delta, &fired);
	std::ostringstream told;
	told.precision (9);
	told << ours.from << ' ' << ours.to << ' ' << ours.delta << ' ' << ours.wholeLaps << ' ' << ours.laps << ' '
	     << ours.done << " | " << clock.time << ' ' << clock.flags << " |";
	for (const auto& name : fired) {
	    told << ' ' << name;
	}

	// the numbers again, so that -0 and 0 or a trailing space make no difference
	std::istringstream theirs (output + after), mine (told.str ());
	std::string bar;
	bool same = true;
	for (int index = 0; index < 8; index++) {
	    double expected = 0.0, value = 0.0;
	    theirs >> expected;
	    if (index == 6) {
		mine >> bar;
	    }
	    mine >> value;
	    same = same && expected == value;
	}
	mine >> bar;
	std::istringstream theirNames (names);
	for (std::string expected, name; same && (theirNames >> expected || !expected.empty ());) {
	    same = static_cast<bool> (mine >> name) && name == expected;
	    expected.clear ();
	}
	std::string rest;
	same = same && !(mine >> rest);

	if (!same && ++wrong <= 20) {
	    report += line + "\n    ours " + told.str () + "\n";
	}
    }

    INFO (report);
    CAPTURE (cases, wrong);
    CHECK (cases > 0);
    CHECK (wrong == 0);
}
