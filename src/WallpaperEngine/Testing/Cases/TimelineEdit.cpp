#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Editor/SceneDocument.h"
#include "WallpaperEngine/Editor/TimelineEdit.h"

using Catch::Approx;
using nlohmann::json;
namespace Edit = WallpaperEngine::Editor::TimelineEdit;
using Edit::Interpolation;
using Edit::KeyRef;

namespace {
json threeKeys () {
    json animation;

    for (const auto& [frame, value] : { std::pair { 0, 0.0 }, std::pair { 10, 5.0 }, std::pair { 50, 1.0 } }) {
	Edit::setKey (animation, { 0, frame }, value, { 60, 30.0, false });
    }

    return animation;
}
}

TEST_CASE ("smooth handles are laid out like the original's", "[editor]") {
    const json animation = threeKeys ();
    const json& middle = animation["c0"][1];

    // 10 frames before it, 40 after: ratio 4
    CHECK (middle["back"]["x"].get<double> () == Approx (-1.0));
    CHECK (middle["back"]["y"].get<double> () == Approx (-0.1 * 1.0 / 4.0));
    CHECK (middle["front"]["x"].get<double> () == Approx (0.5 + 0.5 / 4.0));
    CHECK (middle["front"]["y"].get<double> () == Approx (0.1));
    // an end looks at its one neighbour twice
    CHECK (animation["c0"][0]["front"]["y"].get<double> () == Approx (0.0));

    json wrapped = threeKeys ();

    Edit::tidy (wrapped, { 60, 30.0, true });
    // from 50 over the end to 0 is 10 frames, then 10 to the next
    CHECK (wrapped["c0"][0]["front"]["y"].get<double> () == Approx (0.1 * (5.0 - 1.0)));
    CHECK (wrapped["c0"][0]["front"]["x"].get<double> () == Approx (1.0));
}

TEST_CASE ("keys are set, moved and removed on their channel only", "[editor]") {
    const Edit::Clock clock { 60, 30.0, false };
    json animation = threeKeys ();

    Edit::setKey (animation, { 1, 20 }, 7.0, clock);
    CHECK (Edit::channelsOf (animation) == 2);
    CHECK (animation["c0"].size () == 3);
    CHECK_FALSE (Edit::setKey (animation, { 0, 61 }, 1.0, clock));
    CHECK_FALSE (Edit::setKey (animation, { 0, -1 }, 1.0, clock));

    CHECK_FALSE (Edit::canMove (animation, { { 0, 10 } }, 40, clock));
    CHECK_FALSE (Edit::canMove (animation, { { 0, 10 } }, -11, clock));
    CHECK (Edit::canMove (animation, { { 0, 10 }, { 0, 50 } }, 10, clock));
    Edit::moveKeys (animation, { { 0, 10 }, { 0, 50 } }, 10, clock);
    CHECK (animation["c0"][1]["frame"] == 20);
    CHECK (animation["c0"][2]["frame"] == 60);

    Edit::removeKeys (animation, { { 0, 0 }, { 0, 20 }, { 0, 60 }, { 1, 20 } }, clock);
    CHECK (animation["c0"].size () == 1);
    CHECK (animation["c1"].size () == 1);

    json loop = threeKeys ();

    Edit::setKey (loop, { 0, 60 }, 1.0, clock);
    Edit::tidy (loop, { 60, 30.0, true });
    CHECK (loop["c0"].size () == 3);
}

TEST_CASE ("damaged keys go, a handle without lengths gets some", "[editor]") {
    json animation { { "c0",
		       { { { "frame", 0 } },
			 { { "frame", 5 }, { "value", "1" } },
			 { { "value", 2.0 } },
			 7,
			 { { "frame", 10 }, { "value", 3.0 }, { "front", { { "enabled", true } } } } } } };

    Edit::tidy (animation, { 60, 30.0, false });
    REQUIRE (animation["c0"].size () == 1);
    CHECK (animation["c0"][0]["frame"] == 10);
    CHECK (animation["c0"][0]["front"]["x"] == 0);
    CHECK (animation["c0"][0]["front"]["y"] == 0);

    animation["c0"].erase (0);
    Edit::tidy (animation, { 60, 30.0, true });
    CHECK (animation["c0"].empty ());
}

TEST_CASE ("interpolation of a key and what the curve makes of it", "[editor]") {
    const Edit::Clock clock { 60, 30.0, false };
    json animation = threeKeys ();

    Edit::setOutgoing (animation, { 0, 0 }, Interpolation::Step, clock);
    CHECK (Edit::incoming (animation["c0"][1]) == Interpolation::Step);
    CHECK (Edit::valueAt (animation, 0, 9, clock) == 0.0);
    CHECK (Edit::valueAt (animation, 0, 10, clock) == 5.0);

    Edit::setOutgoing (animation, { 0, 0 }, Interpolation::Linear, clock);
    Edit::setIncoming (animation, { 0, 10 }, Interpolation::Linear, clock);
    CHECK (Edit::incoming (animation["c0"][1]) == Interpolation::Linear);
    CHECK (Edit::valueAt (animation, 0, 5, clock) == Approx (2.5).margin (0.3));
    CHECK (Edit::valueAt (animation, 2, 5, clock, 9.0) == 9.0);
}

TEST_CASE ("animations move between their own and the global timeline", "[editor]") {
    json animation = threeKeys ();

    animation["options"] = { { "events", json::array () }, { "parent", { { "key", "scale" } } } };

    const json global = Edit::toGlobal (animation, 12);

    CHECK (Edit::isGlobal (global));
    CHECK (global["globalanimation"] == 12);
    CHECK_FALSE (global["options"].contains ("parent"));

    const json local = Edit::toLocal (global, Edit::newGlobalTimeline (12)["options"]);

    CHECK_FALSE (Edit::isGlobal (local));
    CHECK (local["options"]["length"] == 300);
    CHECK (local["c0"].size () == 3);
    CHECK (local["c0"][1]["front"] == animation["c0"][1]["front"]);

    // a key past the length it had before it was linked
    animation["options"] = { { "fps", 60 },        { "length", 60 },        { "mode", "loop" },
			     { "wraploop", true }, { "startpaused", true }, { "events", { 1 } } };

    json longer = Edit::toGlobal (animation, 12);

    REQUIRE (Edit::setKey (longer, { 0, 200 }, 9.0, { 300, 30.0, false }));

    const json back = Edit::toLocal (longer, Edit::newGlobalTimeline (12)["options"]);

    CHECK (back["c0"].size () == longer["c0"].size ());
    CHECK (back["options"]["length"] == 300);
    CHECK (back["options"]["fps"] == 30);
    CHECK_FALSE (back["options"].contains ("startpaused"));
    CHECK (back["options"]["events"] == json::array ({ 1 }));
    CHECK (Edit::toLocal (longer, json ())["options"]["length"] == 60);
}

TEST_CASE ("a scene's animated properties and its global timeline", "[editor]") {
    auto scene = WallpaperEngine::Editor::SceneDocument::blank2D (640, 480);
    const json animated { { "value", 1 }, { "animation", threeKeys () } };
    const int id = scene.addObject (
	{ { "name", "layer" },
	  { "alpha", animated },
	  { "angles", { { "value", "0 0 0" }, { "animation", threeKeys () }, { "script", "x" } } },
	  { "effects",
	    json::array ({ { { "passes", { { { "constantshadervalues", { { "a/b", animated } } } } } } } }) } }
    );
    const auto tracks = Edit::tracksOf (scene.root ());

    REQUIRE (tracks.size () == 2);
    CHECK (tracks[0].object == id);
    CHECK (tracks[1].label == "a/b");
    CHECK (scene.object (id)->at (json::json_pointer (tracks[1].pointer)) == animated["animation"]);

    CHECK (Edit::globalTimeline (scene.root ()) == nullptr);
    scene.setRoot ("globalanimations", json::array ({ Edit::newGlobalTimeline (scene.nextId ()) }));
    REQUIRE (Edit::globalTimeline (scene.root ()) != nullptr);
    scene.undo ();
    CHECK_FALSE (scene.root ().contains ("globalanimations"));
    scene.redo ();
    CHECK (scene.root ()["globalanimations"].size () == 1);
}

TEST_CASE ("the curves of a camera's path file", "[editor]") {
    json file = json::parse (
	R"({"paths": [{"name": "Fly", "scope": "global", "globalanimation": 4,
	"eye": {"c0": [{"frame": 0, "value": 3}], "c1": [{"frame": 0, "value": 4}]}, "zoom": [{"frame": 0, "value": 2}], "up": {}}]})"
    );
    auto tracks = Edit::cameraTracksOf (file, { .object = 7, .layer = "Camera", .file = "a.json" });

    REQUIRE (tracks.size () == 2);
    CHECK (tracks[0].label == "Fly Eye");
    CHECK (tracks[0].object == 7);
    CHECK (Edit::isGlobal (tracks[0].animation));
    CHECK (tracks[0].values == std::vector<double> { 3.0, 4.0 });
    CHECK (tracks[1].pointer == "/paths/0/zoom");

    const json before = file;

    for (auto& track : tracks) {
	Edit::writeCameraTrack (file, track);
    }

    CHECK (file == before);
    Edit::setKey (tracks[1].animation, { 0, 10 }, 5.0, {});
    Edit::writeCameraTrack (file, tracks[1]);
    CHECK (file["paths"][0]["zoom"].size () == 2);
    CHECK (file["paths"][0]["eye"] == before["paths"][0]["eye"]);
    CHECK (Edit::cameraTracksOf (json::array (), {}).empty ());
    CHECK (Edit::cameraTracksOf ({ { "paths", 7 } }, {}).empty ());
    CHECK (Edit::cameraTracksOf ({ { "paths", { 7, nullptr } } }, {}).empty ());
}
