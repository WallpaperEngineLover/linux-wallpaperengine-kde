#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace WallpaperEngine::Data::Model {
struct AnimationKeyframe {
    struct Handle {
	bool enabled = false;
	float x = 0.0f;
	float y = 0.0f;
    };

    /** Whole frames, WE reads them as integers */
    float frame = 0.0f;
    float value = 0.0f;
    Handle back;
    Handle front;
    bool step = false;
};

struct AnimationEvent {
    float frame = 0.0f;
    std::string name;
};

// a property's "animation" keyframes, one curve per component (c0..c3), empty curves leave it alone; linked properties
// share the root's playback
struct PropertyAnimation {
    enum class Mode { Single, Loop, Mirror };

    std::array<std::vector<AnimationKeyframe>, 4> curves;
    std::string name;
    float fps = 30.0f;
    float length = 0.0f;
    Mode mode = Mode::Single;
    bool startPaused = false;
    bool wrapLoop = false;
    std::vector<AnimationEvent> events;
    std::vector<std::string> children;
    std::optional<std::string> parent;
    /** WE 2.9 "scope": "global": the timeline is the scene's global animation of this id, own options are ignored */
    std::optional<int> globalAnimation;
    /** "rate" (WE 2.9, a global animation's too): a number that is not finite counts as 1 */
    float rate = 1.0f;
    /** WE 2.9 "mode": "timeofday": the timeline spans the day, scripts cannot play, pause or move it */
    bool timeOfDay = false;
};
}
