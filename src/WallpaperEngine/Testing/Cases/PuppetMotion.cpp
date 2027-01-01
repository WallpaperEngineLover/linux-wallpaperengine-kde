#include <iterator>
#include <sstream>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Editor/PuppetMotion.h"

using nlohmann::json;
using namespace WallpaperEngine::Editor::PuppetMotion;
using Catch::Approx;

namespace {
Motion sample () {
    Motion motion;

    motion.shapes
	= { { .id = 1, .name = "smile", .scriptAccess = true, .points = { { 3, { { 2.0f, -1.0f }, 0.5f } } } },
	    { .id = 2, .name = "frown", .points = { { 4, {} } }, .joint = 2, .alongAxis = true } };
    motion.expressions = { { .id = 5,
			     .name = "mood",
			     .low = -1,
			     .high = 1,
			     .cells = { { -1, { { 2, 1.0 } } }, { 1, { { 1, 0.5 }, { 2, 0.25 } } } } } };
    motion.clips = { { .name = "talk", .mode = "mirror", .fps = 24.0, .length = 40, .wrapLoop = false } };
    motion.clips[0].joints[1][Turn] = { { 0, 0.0 }, { 10, 90.0 } };
    motion.clips[0].joints[2][MoveX] = { { 5, 3.0 } };
    motion.clips[0].expressions[5] = { { 0, -1.0 }, { 20, 1.0 } };
    motion.poses = { { "bent", { { 1, { 0.0, 0.0, 45.0, 1.0, 1.0, 1.0 } } } } };

    return motion;
}
}

TEST_CASE ("puppet motion is written and read", "[editor]") {
    const Motion motion = sample ();

    CHECK (read (write (motion)) == motion);
    CHECK (read (json::parse (write (motion).dump ())) == motion);
    CHECK (read (json ()) == Motion {});
    CHECK (read ({ { "shapes", 3 }, { "clips", { 1, json::object () } } }).clips.size () == 1);
}

TEST_CASE ("keys of a puppet clip", "[editor]") {
    Track track;

    setKey (track, 10, 4.0);
    setKey (track, 0, 0.0);
    setKey (track, 10, 2.0);
    CHECK (track == Track { { 0, 0.0 }, { 10, 2.0 } });
    CHECK (valueAt (track, 5.0, 7.0) == Approx (1.0));
    CHECK (valueAt (track, 50.0, 7.0) == Approx (2.0));
    CHECK (valueAt ({}, 5.0, 7.0) == Approx (7.0));
    CHECK (removeKey (track, 10));
    CHECK_FALSE (removeKey (track, 10));

    Motion motion = sample ();
    Clip& clip = motion.clips[0];

    CHECK (poseAt (clip, 1, 5.0)[Turn] == Approx (45.0));
    CHECK (poseAt (clip, 1, 5.0)[ScaleX] == 1.0);
    CHECK (poseAt (clip, 9, 5.0) == AT_REST);
    keyPose (clip, motion.poses[0], 20);
    CHECK (clip.joints[1][Turn].size () == 3);
    CHECK (clip.joints[1][ScaleX].empty ());
}

TEST_CASE ("expressions mix blend shapes", "[editor]") {
    const Motion motion = sample ();
    auto weights = weightsAt (motion.expressions[0], 0.5);

    CHECK (weights[1] == Approx (0.25));
    CHECK (weights[2] == Approx (0.125));
    CHECK (weightsAt (motion.expressions[0], -1.0)[2] == Approx (1.0));
    // what the compiler makes of a value between two cells below 0
    CHECK (weightsAt (motion.expressions[0], -0.25)[2] == Approx (1.25));
    CHECK (weightsAt (motion, motion.clips[0], 20.0)[1] == Approx (0.5));
}

TEST_CASE ("removed joints, shapes and expressions leave nothing behind", "[editor]") {
    Motion motion = sample ();

    renumberJoints (motion, { 0, -1, 1 });
    CHECK (motion.clips[0].joints.size () == 1);
    CHECK (motion.clips[0].joints.contains (1));
    CHECK (motion.poses[0].joints.empty ());
    CHECK (motion.shapes[1].joint == 1);
    removeShape (motion, 1);
    CHECK (motion.expressions[0].cells[-1].empty ());
    CHECK (freeId (motion.shapes) == 2);
    removeExpression (motion, 0);
    CHECK (motion.clips[0].expressions.empty ());
}

TEST_CASE ("a posed puppet mesh", "[editor]") {
    const Skeleton skeleton { { { 0.0f, 0.0f }, { 10.0f, 0.0f } }, { -1, 0 }, {} };
    const json samples = { { { "indices", "0 0 0 0" }, { "weights", "1 0 0 0" } },
			   { { "indices", "1 0 0 0" }, { "weights", "1 0 0 0" } } };
    const Pose pose { "", { { 0, { 1.0, 2.0, 90.0, 1.0, 1.0, 1.0 } }, { 1, { 0.0, 0.0, 90.0, 2.0, 1.0, 1.0 } } } };
    const auto now = posed (skeleton, pose, { { 5.0f, 0.0f }, { 15.0f, 0.0f } }, influencesOf (samples));

    CHECK (now.joints[1].first == Approx (1.0));
    CHECK (now.joints[1].second == Approx (12.0));
    CHECK (now.points[0][0] == Approx (1.0));
    CHECK (now.points[0][1] == Approx (7.0));
    CHECK (now.points[1][0] == Approx (-9.0));
    CHECK (now.points[1][1] == Approx (12.0));
    CHECK (posed (skeleton, {}, { { 5.0f, 3.0f } }, influencesOf (samples)).points[0][1] == Approx (3.0));
}

TEST_CASE ("puppet motion in the source", "[editor]") {
    json source = { { "puppet", { { "vertices", json::array () } } }, { "animations", { { { "id", 1 } } } } };

    addTo (source, sample ());
    REQUIRE (source["animations"].size () == 2);

    const json& clip = source["animations"][1];

    CHECK (clip["id"] == 2);
    CHECK (clip["bones"][0]["angles"]["c2"][1]["value"].get<double> () == Approx (1.5707963));
    CHECK (clip["expressionchannels"][0]["id"] == 5);
    CHECK (source["puppet"]["expressions"][0]["blendshapematrix"][0]["x"] == -1);
    CHECK (source["puppet"]["blendshapes"][1]["settings"]["modifierbone"] == "2");
    CHECK_FALSE (source["puppet"]["blendshapes"][0].contains ("settings"));

    json plain = { { "puppet", json::object () } };

    addTo (plain, sample ());
    CHECK_FALSE (plain["puppet"].contains ("blendshapes"));
    CHECK (plain["animations"][0]["id"] == 1);
    CHECK (plain["animations"][0]["expressionchannels"].empty ());

    // bones without an id, in a file that was changed by hand, name none
    Motion damaged;

    damaged.clips.push_back ({ .name = "a" });
    damaged.clips[0].other["bones"] = json::parse (R"([{}, 3, {"id": 1, "origin": {"c2": []}}])");
    addTo (plain, damaged);
    CHECK (plain["animations"].back ()["bones"].size () == 1);
}

TEST_CASE ("a clip of the original's file has the tracks and keys the compiler takes", "[editor]") {
    const auto clip = from (
			  json::parse (
			      R"({"puppet": {"bones": [{}, {}]}, "animations": [{"id": 1, "name": "a", "length": 9,
	"bones": [{"id": 1, "origin": {"c0": [{"frame": -3, "value": 1}, {"frame": 1, "value": 5}, {"frame": 1, "value": 6},
	{"frame": 4, "value": 7}, {"frame": 2, "value": 8}]}}, {"id": 1, "origin": {"c1": [{"frame": 0, "value": 9}]}}]}]})"
			  )
    )
			  .clips.at (0);

    CHECK (clip.joints.at (1)[MoveX] == Track { { 1, 5.0, {} }, { 4, 7.0, {} } });
    CHECK (clip.joints.at (1)[MoveY].empty ());
}

TEST_CASE ("saved poses are written and read as the original's bone matrices", "[editor]") {
    // the arm is a quarter turn against its parent: a step along the parent's x is one along its own -y
    json source = json::parse (R"({"puppet": {"bones": [
	{"id": 0, "parent": -1, "angles": "0 0 0.5"}, {"id": 1, "parent": 0, "angles": "0 0 2.0707963267948966"}]}})");
    Motion motion;

    motion.poses = { { "wave", { { 1, { 10.0, 0.0, 30.0, 2.0, 0.5, 0.25, 0.0 } } } } };
    addTo (source, motion);

    const json& bones = source["poses"][0]["bones"];

    CHECK (source["poses"][0]["name"] == "wave");
    REQUIRE (bones.size () == 2);
    CHECK (bones[0]["transform"] == "1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1");

    const Motion again = from (source);

    REQUIRE (again.poses.size () == 1);

    for (size_t channel = 0; channel < CHANNELS; channel++) {
	CHECK (again.poses[0].joints.at (0)[channel] == Approx (AT_REST[channel]).margin (1e-5));
	CHECK (again.poses[0].joints.at (1)[channel] == Approx (motion.poses[0].joints.at (1)[channel]).margin (1e-4));
    }

    std::istringstream text (bones[1]["transform"].get<std::string> ());
    std::vector<double> matrix { std::istream_iterator<double> (text), {} };

    REQUIRE (matrix.size () == 16);
    CHECK (matrix[12] == Approx (0.0).margin (1e-4));
    CHECK (matrix[13] == Approx (-10.0));

    source["poses"][0]["bones"][1]["transform"] = "1 0 nonsense";
    CHECK (from (source).poses[0].joints.size () == 1);
}

TEST_CASE ("curves, steps and blend rules of a puppet clip", "[editor]") {
    Clip clip { .name = "c", .mode = "single", .fps = 30.0, .length = 20, .wrapLoop = false };
    Track smooth, steps;

    setKey (smooth, 0, 0.0, clip.clock ());
    setKey (smooth, 20, 10.0, clip.clock ());
    REQUIRE (smooth.size () == 2);
    CHECK_FALSE (smooth[0].curve.is_null ());
    CHECK (valueAt (smooth, 0.0, 0.0, clip.clock ()) == Approx (0.0));
    CHECK (valueAt (smooth, 20.0, 0.0, clip.clock ()) == Approx (10.0));
    CHECK (trackOf (keysOf (smooth)) == smooth);
    CHECK_FALSE (
	trackOf (json::parse (R"([{"frame": 0, "value": 1, "front": {"x": 1, "y": 4}}])"))[0].curve.is_null ()
    );
    CHECK (trackOf (json::parse (R"([{"frame": 0, "value": 1, "front": {"enabled": false}}])"))[0].curve.is_null ());

    setKey (steps, 0, 1.0, clip.clock (), true);
    setKey (steps, 10, 4.0, clip.clock (), true);
    CHECK (valueAt (steps, 9.0, 0.0, clip.clock ()) == Approx (1.0));
    CHECK (valueAt (steps, 10.0, 0.0, clip.clock ()) == Approx (4.0));
    setKey (steps, 5, 2.0, clip.clock (), true);
    CHECK (valueAt (steps, 9.0, 0.0, clip.clock ()) == Approx (2.0));

    Track loop;
    const WallpaperEngine::Editor::TimelineEdit::Clock wrapped { 20, 30.0, true };

    setKey (loop, 0, 1.0, wrapped, true);
    setKey (loop, 10, 4.0, wrapped, true);
    CHECK (loop[0].curve["step"] == true);
    CHECK (loop[1].curve["step"] == true);

    Track straight { { 0, 0.0 }, { 10, 30.0 } };

    setKey (straight, 20, 5.0, clip.clock ());
    CHECK (straight == Track { { 0, 0.0 }, { 10, 30.0 }, { 20, 5.0 } });

    clip.joints[1][Turn] = smooth;
    clip.joints[1][DrawOrder] = steps;
    clip.rules[{ 1, 0 }] = straight;

    Motion motion;

    motion.clips = { clip };
    CHECK (read (json::parse (write (motion).dump ())) == motion);

    json source = { { "puppet", json::object () } };

    addTo (source, motion);
    CHECK (source["animations"][0]["blendrules"][0]["target"] == 0);

    const Motion again = from (source);

    REQUIRE (again.clips.size () == 1);
    CHECK (again.clips[0].rules == clip.rules);
    CHECK (again.clips[0].joints.at (1)[DrawOrder] == steps);
    CHECK (
	valueAt (again.clips[0].joints.at (1)[Turn], 7.0, 0.0, clip.clock ())
	== Approx (valueAt (smooth, 7.0, 0.0, clip.clock ()))
    );

    renumberJoints (motion, { -1, 0 });
    CHECK (motion.clips[0].rules.empty ());
}

TEST_CASE ("a wrapping puppet clip runs back to its first key", "[editor]") {
    const WallpaperEngine::Editor::TimelineEdit::Clock wraps { 20, 30.0, true }, stops { 20, 30.0, false };
    const Track line { { 0, 0.0, {} }, { 10, 25.0, {} } };

    // the frames resourcecompiler64 bakes: 25, 22.5 ... 2.5
    CHECK (valueAt (line, 15.0, 0.0, wraps) == Approx (12.5));
    CHECK (valueAt (line, 19.0, 0.0, wraps) == Approx (2.5));
    CHECK (valueAt (line, 19.0, 0.0, stops) == Approx (25.0));

    // a key on the closing frame takes the first one's value, one past it does not count
    CHECK (valueAt (Track { { 0, 0.0, {} }, { 10, 25.0, {} }, { 20, 90.0, {} } }, 15.0, 0.0, wraps) == Approx (12.5));
    CHECK (valueAt (Track { { 0, 4.0, {} }, { 30, 90.0, {} } }, 15.0, 0.0, wraps) == Approx (4.0));
    CHECK (valueAt (Track { { 5, 4.0, {} } }, 19.0, 0.0, wraps) == Approx (4.0));

    const nlohmann::json step = { { "step", true } };
    const Track order { { 0, 1.0, step }, { 10, 4.0, step } };

    CHECK (valueAt (order, 9.0, 0.0, wraps) == Approx (1.0));
    CHECK (valueAt (order, 19.0, 0.0, wraps) == Approx (4.0));
}

TEST_CASE ("the IK controllers of a saved pose are kept", "[editor]") {
    Motion motion = sample ();

    motion.poses[0].controllers = json::array (
	{ { { "id", 1 }, { "type", "target" }, { "transform", "1 2 3" } },
	  { { "id", 2 }, { "type", "pole" }, { "transform", "4 5 6" } } }
    );
    CHECK (read (json::parse (write (motion).dump ())) == motion);

    renumberJoints (motion, { 0, -1, 1 });
    REQUIRE (motion.poses.size () == 1);
    REQUIRE (motion.poses[0].controllers.size () == 1);
    CHECK (motion.poses[0].controllers[0]["id"] == 1);
    CHECK (motion.poses[0].controllers[0]["type"] == "pole");
}

TEST_CASE ("the range of an expression moves its resting cell", "[editor]") {
    Expression expression { .id = 1,
			    .name = "smile",
			    .cells = { { 0, { { 1, 0.5 }, { 2, 0.75 } } }, { 1, { { 1, 1.0 } } } } };

    setRange (expression, -1, 2);
    CHECK (expression.low == -1);
    CHECK (expression.high == 2);
    CHECK_FALSE (expression.cells.contains (0));
    CHECK (expression.cells[1] == std::map<int, double> { { 1, 1.0 }, { 2, 0.75 } });

    expression.cells[0] = { { 2, 0.25 } };
    setRange (expression, -2, 2);
    CHECK (expression.cells.contains (0));

    setRange (expression, 0, 1);
    CHECK_FALSE (expression.cells.contains (0));
}
