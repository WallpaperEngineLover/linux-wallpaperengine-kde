#pragma once

#include <functional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// The keys of a property's "animation" ({c0, c1, c2, options}) the way the original's timeline edits them, and the
// scene's global timeline (WE 2.9: an animation with "scope": "global" plays on the clock of a "globalanimations"
// entry)
namespace WallpaperEngine::Editor::TimelineEdit {
using nlohmann::json;

struct Clock {
    int length = 60;
    double fps = 30.0;
    // the last frame leads back to the first one: no key sits on it
    bool wraps = false;

    [[nodiscard]] int lastFrame () const { return wraps ? length - 1 : length; }
};

Clock clockOf (const json& options);

enum class Interpolation { Smooth, Linear, Step };

json makeKey (int frame, double value, Interpolation incoming = Interpolation::Smooth);

size_t channelsOf (const json& animation);

void tidy (json& animation, const Clock& clock);

struct KeyRef {
    size_t channel = 0;
    int frame = 0;

    auto operator<=> (const KeyRef&) const = default;
};

json* findKey (json& animation, const KeyRef& key);

// puts a key there or changes the one that is; false past the end
bool setKey (
    json& animation, const KeyRef& key, double value, const Clock& clock,
    Interpolation incoming = Interpolation::Smooth, Interpolation outgoing = Interpolation::Smooth
);

// every channel keeps a key
void removeKeys (json& animation, const std::vector<KeyRef>& keys, const Clock& clock);

bool canMove (const json& animation, const std::vector<KeyRef>& keys, int delta, const Clock& clock);
void moveKeys (json& animation, const std::vector<KeyRef>& keys, int delta, const Clock& clock);

void setIncoming (json& animation, const KeyRef& key, Interpolation kind, const Clock& clock);
void setOutgoing (json& animation, const KeyRef& key, Interpolation kind, const Clock& clock);
Interpolation incoming (const json& key);

std::function<double (double frame)>
curveOf (const json& animation, size_t channel, const Clock& clock, double fallback = 0.0);

double valueAt (const json& animation, size_t channel, double frame, const Clock& clock, double fallback = 0.0);

// the scene's global timeline, the original knows one; nothing when there is none yet
const json* globalTimeline (const json& scene);
json newGlobalTimeline (int id);

bool isGlobal (const json& animation);
json toGlobal (json animation, int id);
// on a clock of its own again, set like the global one; without global options it keeps its own
json toLocal (json animation, const json& globalOptions);

// the settings of the scene itself ("general") instead of an object
inline constexpr int SCENE = -1;

struct Track {
    int object = 0;
    std::string layer;
    // in the object, e.g. /origin/animation or /effects/0/passes/0/constantshadervalues/alpha/animation
    std::string pointer;
    std::string label;
    // which effect of the object the value belongs to, else -1
    int effect = -1;
    json fallback = {};
    json animation;
    // a camera's path file: the pointer is in there, then
    std::string file;
    std::vector<double> values;
};

std::vector<Track> tracksOf (const json& scene);

// the curves (eye, center, up, zoom, fov) of a camera's path file. A path is on the global timeline as a whole
std::vector<Track> cameraTracksOf (const json& file, const Track& camera);
void writeCameraTrack (json& file, const Track& track);
}
