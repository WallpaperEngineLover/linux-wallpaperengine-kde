#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Application/DayFraction.h"
#include "WallpaperEngine/Data/Model/DynamicValue.h"
#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Parsers/DynamicValueParser.h"
#include "WallpaperEngine/Scripting/AnimationSystem.h"

#include <cmath>
#include <string>
#include <vector>

using namespace WallpaperEngine::Data::Parsers;
using WallpaperEngine::Data::Model::AnimationKeyframe;
using WallpaperEngine::Scripting::evaluateAnimationCurve;

TEST_CASE ("WE 2.9 global animations need a positive integer length and fps, take mode and rate") {
    const auto entry
	= nlohmann::json::parse (R"({"id": 7, "options": {"fps": 30, "length": 120, "mode": "mirror", "rate": 2}})");
    const auto animation = DynamicValueParser::parseGlobalAnimation (entry);

    REQUIRE (animation != nullptr);
    CHECK (animation->length == 120.0f);
    CHECK (animation->rate == 2.0f);
    CHECK (animation->mode == WallpaperEngine::Data::Model::PropertyAnimation::Mode::Mirror);

    CHECK (
	DynamicValueParser::parseGlobalAnimation (nlohmann::json::parse (R"({"options": {"fps": 30, "length": 0}})"))
	== nullptr
    );
    CHECK (
	DynamicValueParser::parseGlobalAnimation (nlohmann::json::parse (R"({"options": {"fps": 30, "length": 1.5}})"))
	== nullptr
    );
    CHECK (
	DynamicValueParser::parseGlobalAnimation (nlohmann::json::parse (R"({"options": {"fps": 0, "length": 60}})"))
	== nullptr
    );
    CHECK (DynamicValueParser::parseGlobalAnimation (nlohmann::json::parse (R"({"c0": []})")) == nullptr);
}

TEST_CASE ("WE 2.9 property animations linked with scope global keep their keyframes and name the timeline") {
    const WallpaperEngine::Data::Model::Properties properties;
    const auto value = DynamicValueParser::parse (
	nlohmann::json::parse (R"({"value": 1, "animation": {"scope": "global", "globalanimation": 7,
			"c0": [{"frame": 0, "value": 0}, {"frame": 10, "value": 5}]}})"),
	properties, false
    );

    REQUIRE (value->getAnimation () != nullptr);
    CHECK (value->getAnimation ()->globalAnimation == 7);
    CHECK (value->getAnimation ()->curves[0].size () == 2);
}

TEST_CASE ("WE 2.9 timeofday timelines follow the clock and ignore scripts") {
    const auto entry = nlohmann::json::parse (
	R"({"id": 3, "options": {"fps": 10, "length": 240, "mode": "timeofday", "rate": "x"}})"
    );
    const auto animation = DynamicValueParser::parseGlobalAnimation (entry);

    REQUIRE (animation != nullptr);
    CHECK (animation->timeOfDay);
    CHECK (animation->rate == 1.0f);

    WallpaperEngine::Data::Model::DynamicValue value (0.0f);
    WallpaperEngine::Scripting::AnimationClock clock (1, value, animation);
    clock.tick (0.0f);
    const float expected = 240.0f * WallpaperEngine::Application::localDayFraction ();

    CHECK (std::abs (clock.getFrame () - expected) < 0.01f);
    CHECK (clock.isPlaying ());

    clock.pause ();
    clock.setFrame (5.0f);
    clock.stop ();
    CHECK (clock.isPlaying ());
    CHECK (std::abs (clock.getFrame () - expected) < 0.01f);
}

// live WE 2.9.72 (tools/wecompare/probes/property_curve.py): bezier handles, a step key, whole and broken frames
TEST_CASE ("An eased property animation follows WE's curve", "[animation]") {
    const std::vector<AnimationKeyframe> keys {
	{ .frame = 0.0f, .value = 0.0f, .back = { true, -1.0f, 0.0f }, .front = { true, 1.0f, 0.0f } },
	{ .frame = 7.0f, .value = 300.0f, .back = { true, -0.6f, -40.0f }, .front = { true, 0.8f, 60.0f } },
	{ .frame = 14.0f, .value = 120.0f, .back = { true, -1.0f, 0.0f }, .front = { true, 1.0f, 0.0f } },
	{ .frame = 21.0f, .value = 500.0f, .back = { true, -1.0f, 0.0f }, .front = { true, 1.0f, 0.0f }, .step = true },
	{ .frame = 30.0f, .value = 0.0f, .back = { true, -0.3f, 90.0f }, .front = { true, 1.0f, 0.0f } },
    };
    const std::pair<float, float> recorded[] = {
	{ 0.5f, 3.6649f },   { 1.0f, 7.3298f },   { 1.5f, 19.4039f },  { 3.0f, 73.7637f }, { 5.0f, 202.323f },
	{ 7.0f, 300.0f },    { 11.0f, 191.66f },  { 20.0f, 120.0f },   { 21.0f, 500.0f },  { 22.0f, 493.321f },
	{ 26.0f, 331.997f }, { 29.0f, 84.5242f }, { 29.99f, 0.8453f }, { 40.0f, 0.0f },    { -1.0f, 0.0f },
    };

    for (const float fps : { 10.0f, 24.0f }) {
	for (const auto& [frame, value] : recorded) {
	    INFO ("frame " << frame << " at " << fps);
	    CHECK (std::abs (evaluateAnimationCurve (keys, frame, fps, 30) - value) < 0.002f);
	}
    }
}

TEST_CASE ("A timeline is put where playing would have taken it", "[animation]") {
    const auto clockOf = [] (const char* mode) {
	return DynamicValueParser::parseGlobalAnimation (
	    { { "id", 1 }, { "options", { { "fps", 10 }, { "length", 20 }, { "mode", mode } } } }
	);
    };
    WallpaperEngine::Data::Model::DynamicValue value (0.0f);
    const auto frameAt = [&] (const char* mode, float seconds) {
	WallpaperEngine::Scripting::AnimationClock clock (1, value, clockOf (mode));

	clock.seek (seconds, false);
	CHECK_FALSE (clock.isPlaying ());

	return clock.getFrame ();
    };

    CHECK (frameAt ("loop", 0.5f) == 5.0f);
    CHECK (frameAt ("loop", 2.0f) == 20.0f);
    CHECK (frameAt ("loop", 2.5f) == 5.0f);
    CHECK (frameAt ("single", 9.0f) == 20.0f);
    CHECK (frameAt ("mirror", 2.5f) == 15.0f);
    CHECK (frameAt ("mirror", 4.5f) == 5.0f);

    WallpaperEngine::Scripting::AnimationClock back (1, value, clockOf ("mirror"));

    back.seek (2.5f, true);
    back.tick (0.1f);
    CHECK (std::abs (back.getFrame () - 14.0f) < 0.001f);
}

namespace {
using WallpaperEngine::Scripting::AnimationClock;

std::vector<std::string> eventsOf (AnimationClock& clock, const float seconds) {
    std::vector<std::string> names;

    for (const auto& event : clock.tick (seconds)) {
	names.push_back (event.name);
    }

    return names;
}

std::shared_ptr<const WallpaperEngine::Data::Model::PropertyAnimation> markedAnimation (const std::string& mode) {
    return DynamicValueParser::parseGlobalAnimation (
	nlohmann::json::parse (
	    R"({"id": 7, "options": {"fps": 10, "length": 10, "mode": ")" + mode
	    + R"(", "events": [{"frame": 0, "name": "a"}, {"frame": 5, "name": "b"}, {"frame": 10, "name": "c"}]}})"
	)
    );
}

using Names = std::vector<std::string>;
}

// live WE 2.9.74, tools/wecompare/probes/camera_global.py property and events
TEST_CASE ("WE 2.9 timeline steps hold the frame they start on, the last one only at an end", "[animation]") {
    WallpaperEngine::Data::Model::DynamicValue value (0.0f);

    SECTION ("loop") {
	AnimationClock clock (1, value, markedAnimation ("loop"));
	CHECK (eventsOf (clock, 0.25f) == Names { "a" });
	CHECK (eventsOf (clock, 0.25f).empty ());
	CHECK (clock.getFrame () == 5.0f);
	CHECK (eventsOf (clock, 0.25f) == Names { "b" });
	// right onto the end: the end's event now, the start's with the next step
	CHECK (eventsOf (clock, 0.25f) == Names { "c" });
	CHECK (clock.getFrame () == 0.0f);
	CHECK (eventsOf (clock, 1.25f) == Names { "a", "b", "c", "a" });
	CHECK_FALSE (clock.lastStep ().done);
    }

    SECTION ("mirror") {
	AnimationClock clock (1, value, markedAnimation ("mirror"));
	CHECK (eventsOf (clock, 1.0f) == Names { "a", "b" });
	CHECK (clock.getFrame () == 10.0f);
	CHECK (eventsOf (clock, 0.25f) == Names { "c" });
	CHECK (clock.getFrame () == 7.5f);
	CHECK (eventsOf (clock, 1.0f) == Names { "b", "a" });
	CHECK (clock.getFrame () == 2.5f);
    }

    SECTION ("single") {
	AnimationClock clock (1, value, markedAnimation ("single"));
	CHECK (eventsOf (clock, 0.75f) == Names { "a", "b" });
	CHECK_FALSE (clock.lastStep ().done);
	const auto before = clock.lastStep ().serial;
	CHECK (eventsOf (clock, 0.75f) == Names { "c" });
	CHECK (clock.lastStep ().done);
	CHECK (clock.lastStep ().serial == before + 1);
	CHECK (clock.state ().ended);
	CHECK (eventsOf (clock, 0.75f).empty ());
	CHECK_FALSE (clock.lastStep ().done);
	CHECK (clock.lastStep ().spans.empty ());
    }
}

TEST_CASE ("WE 2.9 global animations run before anything follows them", "[animation]") {
    WallpaperEngine::Scripting::AnimationSystem system;
    system.setGlobalAnimations ({ { 7, markedAnimation ("loop") } });
    system.tick (0.25f);

    REQUIRE (system.globalClock (7) != nullptr);
    CHECK (system.globalClock (7)->getFrame () == 2.5f);
    CHECK (system.globalClock (8) == nullptr);
}

// live WE 2.9.74, tools/wecompare/probes/clock_calls.py linked, linkevents and missing
TEST_CASE ("A property linked to a global animation moves it but keeps its own name, rate and events", "[animation]") {
    const WallpaperEngine::Data::Model::Properties properties;
    const auto linked = [&] (int id) {
	auto entry = nlohmann::json::parse (R"({"value": 1, "animation": {"scope": "global",
	    "options": {"name": "own", "rate": 3, "fps": 10, "length": 10, "events": [{"frame": 2, "name": "x"}]},
	    "c0": [{"frame": 0, "value": 0}, {"frame": 10, "value": 5}]}})");
	entry["animation"]["globalanimation"] = id;
	return DynamicValueParser::parse (entry, properties, false);
    };
    const auto value = linked (7);
    const auto lost = linked (8);

    WallpaperEngine::Scripting::AnimationSystem system;
    system.setGlobalAnimations ({ { 7, markedAnimation ("loop") } });
    system.add ("obj1", "alpha", *value);
    system.add ("obj2", "alpha", *lost);
    system.tick (0.25f);

    auto* global = system.globalClock (7);
    auto* own = system.clockOf (*value);
    REQUIRE (global != nullptr);
    REQUIRE (own != nullptr);
    CHECK (own != global);
    CHECK (own->getName () == "own");
    CHECK (own->getRate () == 3.0f);
    CHECK (own->getFrame () == 2.5f);
    CHECK (std::abs (value->getFloat () - 1.25f) < 1e-4f);

    Names fired;
    for (const auto& event : system.takeEvents ()) {
	fired.push_back (event.name);
    }
    CHECK (fired == Names { "a", "x" });

    own->setRate (0.0f);
    system.tick (0.25f);
    CHECK (global->getFrame () == 5.0f);

    own->pause ();
    CHECK_FALSE (global->isPlaying ());
    own->setFrame (8.0f);
    CHECK (global->getFrame () == 8.0f);
    own->play ();
    CHECK (global->isPlaying ());

    auto* still = system.clockOf (*lost);
    REQUIRE (still != nullptr);
    still->play ();
    CHECK_FALSE (still->isPlaying ());
    CHECK (still->getFrame () == 0.0f);

    system.removeObject (1);
    CHECK (system.clockOf (*value) == nullptr);
    CHECK (system.globalClock (7) == global);
    CHECK (global->getBindings ().empty ());
}

TEST_CASE ("A timeline follows its parent only when that one is a root of its own", "[animation]") {
    const WallpaperEngine::Data::Model::Properties properties;
    const auto timeline = [&] (const std::string& parent, bool linked) {
	auto entry = nlohmann::json::parse (R"({"value": 1, "animation": {"options": {"fps": 10, "length": 10},
	    "c0": [{"frame": 0, "value": 0}, {"frame": 10, "value": 5}]}})");

	if (!parent.empty ()) {
	    entry["animation"]["options"]["parent"]["key"] = parent;
	}

	if (linked) {
	    entry["animation"]["scope"] = "global";
	    entry["animation"]["globalanimation"] = 7;
	}

	return DynamicValueParser::parse (entry, properties, false);
    };
    const auto root = timeline ("", false);
    const auto child = timeline ("root", false);
    const auto grandchild = timeline ("child", false);
    const auto linked = timeline ("", true);
    const auto orphan = timeline ("linked", false);

    WallpaperEngine::Scripting::AnimationSystem system;
    system.setGlobalAnimations ({ { 7, markedAnimation ("loop") } });
    system.add ("obj1", "root", *root);
    system.add ("obj1", "child", *child);
    system.add ("obj1", "grandchild", *grandchild);
    system.add ("obj1", "linked", *linked);
    system.add ("obj1", "orphan", *orphan);
    system.tick (0.25f);

    CHECK (system.clockOf (*child) == system.clockOf (*root));
    CHECK (system.clockOf (*grandchild) != system.clockOf (*root));
    CHECK (system.clockOf (*orphan) != system.clockOf (*linked));
    CHECK (std::abs (grandchild->getFloat () - 1.25f) < 1e-4f);
    CHECK (std::abs (orphan->getFloat () - 1.25f) < 1e-4f);
    CHECK (system.clockOf (*linked)->getFrame () == 2.5f);
}
