#include "TimelineEdit.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "AssetJson.h"
#include "WallpaperEngine/Data/Parsers/DynamicValueParser.h"
#include "WallpaperEngine/Scripting/AnimationSystem.h"

namespace WallpaperEngine::Editor::TimelineEdit {
namespace {
    constexpr size_t MOST_CHANNELS = 4;

    std::string nameOf (size_t channel) { return "c" + std::to_string (channel); }

    // room for the sums of frames
    constexpr double MOST_FRAMES = 1e9;

    int frameOf (const json& key) {
	return static_cast<int> (std::clamp (numberField<double> (key, "frame", 0.0), -MOST_FRAMES, MOST_FRAMES));
    }

    json handle (int x, bool smooth) {
	json made { { "enabled", smooth }, { "x", x }, { "y", 0 } };

	if (smooth) {
	    made["magic"] = true;
	}

	return made;
    }

    void ease (json& key, const char* side, bool smooth) {
	if (!key.contains (side) || !key[side].is_object ()) {
	    key[side] = handle (side[0] == 'b' ? -1 : 1, smooth);
	}

	key[side]["enabled"] = smooth;

	if (smooth) {
	    key[side]["magic"] = true;
	} else {
	    key[side].erase ("magic");
	}
    }

    json* channelOf (json& animation, size_t channel) {
	const std::string name = nameOf (channel);

	return animation.is_object () && animation.contains (name) && animation[name].is_array () ? &animation[name]
												  : nullptr;
    }

    // the handles the original calls magic: they point along the line from the key before to the one after, longer on
    // the side that has more room
    void layOut (json& keys, const Clock& clock) {
	const size_t count = keys.size ();

	for (size_t i = 0; i < count; i++) {
	    json& key = keys[i];
	    size_t before = i > 0 ? i - 1 : clock.wraps ? count - 1 : 0;
	    size_t after = i + 1 < count ? i + 1 : clock.wraps ? 0 : count - 1;

	    if (!clock.wraps) {
		if (i + 1 == count) {
		    after = before;
		} else if (i == 0) {
		    before = after;
		}
	    }

	    const double change
		= numberField<double> (keys[after], "value", 0.0) - numberField<double> (keys[before], "value", 0.0);
	    const int at = frameOf (key), from = frameOf (keys[before]), to = frameOf (keys[after]);
	    double left = std::abs (at - from);
	    double right = std::abs (to - at);

	    if (from > at) {
		left = at + (clock.length - from);
	    }

	    if (to < at) {
		right = to + (clock.length - at);
	    }

	    left = left == 0.0 ? 1.0 : left;
	    right = right == 0.0 ? 1.0 : right;

	    const double ratio = right / left;
	    double backY = change, frontY = change, backX = 0.5, frontX = 0.5;

	    if (ratio > 1.0) {
		backY /= ratio;
		frontX /= ratio;
	    } else if (ratio < 1.0) {
		frontY *= ratio;
		backX *= ratio;
	    }

	    if (boolField (key["back"], "magic")) {
		key["back"]["x"] = -0.5 - backX;
		key["back"]["y"] = -0.1 * backY;
	    }

	    if (boolField (key["front"], "magic")) {
		key["front"]["x"] = 0.5 + frontX;
		key["front"]["y"] = 0.1 * frontY;
	    }
	}
    }

    std::string escaped (const std::string& key) {
	std::string text;

	for (const char c : key) {
	    text += c == '~' ? "~0" : c == '/' ? "~1" : std::string (1, c);
	}

	return text;
    }

    void collect (
	const json& value, const std::string& pointer, const std::string& label, Track& track, std::vector<Track>& out
    ) {
	if (value.is_array ()) {
	    for (size_t i = 0; i < value.size (); i++) {
		collect (value[i], pointer + "/" + std::to_string (i), label, track, out);
	    }

	    return;
	}

	if (!value.is_object ()) {
	    return;
	}

	if (value.contains ("value") && value.contains ("animation") && value["animation"].is_object ()
	    && !value.contains ("script") && !value.contains ("user")) {
	    track.pointer = pointer + "/animation";
	    track.label = label;

	    // /path/points/<n>/position
	    if (pointer.starts_with ("/path/points/")) {
		track.label = "Point " + std::to_string (std::atoi (pointer.c_str () + 13) + 1) + " " + label;
	    }

	    track.animation = value["animation"];
	    out.push_back (track);

	    return;
	}

	for (const auto& [key, entry] : value.items ()) {
	    collect (entry, pointer + "/" + escaped (key), key, track, out);
	}
    }
}

Clock clockOf (const json& options) {
    Clock clock;
    const std::string mode = stringField (options, "mode", "loop");

    clock.length
	= static_cast<int> (std::lround (std::clamp (numberField<double> (options, "length", 60.0), 1.0, MOST_FRAMES)));
    clock.fps = std::max (0.00001, numberField<double> (options, "fps", 30.0));
    clock.wraps = boolField (options, "wraploop") && (mode == "loop" || mode == "timeofday");

    return clock;
}

json makeKey (int frame, double value, Interpolation incoming) {
    json key { { "frame", frame },
	       { "value", value },
	       { "back", handle (-1, incoming == Interpolation::Smooth) },
	       { "front", handle (1, true) },
	       { "lockangle", true },
	       { "locklength", true } };

    if (incoming == Interpolation::Step) {
	key["step"] = true;
    }

    return key;
}

size_t channelsOf (const json& animation) {
    size_t count = 0;

    while (count < MOST_CHANNELS && animation.is_object () && animation.contains (nameOf (count))
	   && animation[nameOf (count)].is_array ()) {
	count++;
    }

    return count;
}

void tidy (json& animation, const Clock& clock) {
    for (size_t channel = 0; channel < MOST_CHANNELS; channel++) {
	json* keys = channelOf (animation, channel);

	if (keys == nullptr) {
	    continue;
	}

	// the engine leaves these out as well
	keys->erase (
	    std::remove_if (
		keys->begin (), keys->end (),
		[] (const json& key) { return !hasNumber (key, "frame") || !hasNumber (key, "value"); }
	    ),
	    keys->end ()
	);

	std::stable_sort (keys->begin (), keys->end (), [] (const json& a, const json& b) {
	    return frameOf (a) < frameOf (b);
	});

	int last = -1;

	for (json& key : *keys) {
	    const int frame = std::max (frameOf (key), last + 1);

	    key["frame"] = frame;
	    last = frame;

	    for (const char* side : { "back", "front" }) {
		if (!key.contains (side) || !key[side].is_object ()) {
		    key[side] = handle (side[0] == 'b' ? -1 : 1, false);
		}

		for (const char* length : { "x", "y" }) {
		    if (!hasNumber (key[side], length)) {
			key[side][length] = 0;
		    }
		}
	    }
	}

	while (clock.wraps && keys->size () > 1 && frameOf (keys->back ()) >= clock.length) {
	    keys->erase (keys->size () - 1);
	}

	layOut (*keys, clock);
    }
}

json* findKey (json& animation, const KeyRef& key) {
    json* keys = channelOf (animation, key.channel);

    if (keys == nullptr) {
	return nullptr;
    }

    const auto found = std::ranges::find_if (*keys, [&key] (const json& one) { return frameOf (one) == key.frame; });

    return found != keys->end () ? &*found : nullptr;
}

bool setKey (
    json& animation, const KeyRef& key, double value, const Clock& clock, Interpolation incoming, Interpolation outgoing
) {
    if (key.frame < 0 || key.frame > clock.lastFrame () || key.channel >= MOST_CHANNELS) {
	return false;
    }

    if (json* there = findKey (animation, key)) {
	(*there)["value"] = value;
	tidy (animation, clock);

	return true;
    }

    if (!animation.is_object ()) {
	animation = json::object ();
    }

    if (channelOf (animation, key.channel) == nullptr) {
	animation[nameOf (key.channel)] = json::array ();
    }

    animation[nameOf (key.channel)].push_back (makeKey (key.frame, value, incoming));
    tidy (animation, clock);
    setOutgoing (animation, key, outgoing, clock);

    return true;
}

void removeKeys (json& animation, const std::vector<KeyRef>& keys, const Clock& clock) {
    for (const KeyRef& key : keys) {
	json* channel = channelOf (animation, key.channel);

	if (channel == nullptr || channel->size () <= 1) {
	    continue;
	}

	const auto found
	    = std::ranges::find_if (*channel, [&key] (const json& one) { return frameOf (one) == key.frame; });

	if (found != channel->end ()) {
	    channel->erase (found);
	}
    }

    tidy (animation, clock);
}

bool canMove (const json& animation, const std::vector<KeyRef>& keys, int delta, const Clock& clock) {
    const std::set<KeyRef> moving (keys.begin (), keys.end ());

    return std::ranges::all_of (keys, [&] (const KeyRef& key) {
	const int to = key.frame + delta;
	const std::string name = nameOf (key.channel);

	return to >= 0 && to <= clock.lastFrame () && animation.contains (name)
	    && std::ranges::none_of (animation[name], [&] (const json& other) {
		   return frameOf (other) == to && !moving.contains ({ key.channel, to });
	       });
    });
}

void moveKeys (json& animation, const std::vector<KeyRef>& keys, int delta, const Clock& clock) {
    std::vector<json*> moving;

    for (const KeyRef& key : keys) {
	if (json* found = findKey (animation, key)) {
	    moving.push_back (found);
	}
    }

    for (json* key : moving) {
	(*key)["frame"] = frameOf (*key) + delta;
    }

    tidy (animation, clock);
}

void setIncoming (json& animation, const KeyRef& key, Interpolation kind, const Clock& clock) {
    if (json* found = findKey (animation, key)) {
	if (kind == Interpolation::Step) {
	    (*found)["step"] = true;
	} else {
	    found->erase ("step");
	    ease (*found, "back", kind == Interpolation::Smooth);
	}

	tidy (animation, clock);
    }
}

void setOutgoing (json& animation, const KeyRef& key, Interpolation kind, const Clock& clock) {
    json* keys = channelOf (animation, key.channel);

    if (keys == nullptr) {
	return;
    }

    const auto found = std::ranges::find_if (*keys, [&key] (const json& one) { return frameOf (one) == key.frame; });

    if (found == keys->end ()) {
	return;
    }

    auto next = found + 1;

    if (next == keys->end ()) {
	next = clock.wraps && keys->size () > 1 ? keys->begin () : keys->end ();
    }

    if (kind == Interpolation::Step) {
	if (next != keys->end ()) {
	    (*next)["step"] = true;
	}
    } else {
	if (next != keys->end ()) {
	    next->erase ("step");
	}

	ease (*found, "front", kind == Interpolation::Smooth);
    }

    tidy (animation, clock);
}

Interpolation incoming (const json& key) {
    if (boolField (key, "step")) {
	return Interpolation::Step;
    }

    return key.contains ("back") && boolField (key["back"], "enabled") ? Interpolation::Smooth : Interpolation::Linear;
}

std::function<double (double)> curveOf (const json& animation, size_t channel, const Clock& clock, double fallback) {
    const std::string name = nameOf (channel);

    if (!animation.is_object () || !animation.contains (name)) {
	return [fallback] (double) { return fallback; };
    }

    auto keys = Data::Parsers::DynamicValueParser::parseKeyframes (animation[name]);

    if (keys.empty ()) {
	return [fallback] (double) { return fallback; };
    }

    if (clock.wraps) {
	Data::Parsers::DynamicValueParser::closeLoop (keys, clock.length);
    }

    return [keys = std::move (keys), clock] (double frame) -> double {
	return Scripting::evaluateAnimationCurve (
	    keys, static_cast<float> (frame), static_cast<float> (clock.fps), clock.length
	);
    };
}

double valueAt (const json& animation, size_t channel, double frame, const Clock& clock, double fallback) {
    return curveOf (animation, channel, clock, fallback) (frame);
}

const json* globalTimeline (const json& scene) {
    return scene.contains ("globalanimations") && scene["globalanimations"].is_array ()
	    && !scene["globalanimations"].empty () && hasInteger (scene["globalanimations"][0], "id")
	? &scene["globalanimations"][0]
	: nullptr;
}

json newGlobalTimeline (int id) {
    return { { "id", id },
	     { "name", "Global animation" },
	     { "options", { { "fps", 30 }, { "length", 300 }, { "mode", "loop" }, { "wraploop", false } } } };
}

bool isGlobal (const json& animation) { return stringField (animation, "scope") == "global"; }

json toGlobal (json animation, int id) {
    animation["scope"] = "global";
    animation["globalanimation"] = id;

    if (animation.contains ("options") && animation["options"].is_object ()) {
	animation["options"].erase ("parent");
	animation["options"].erase ("children");
    } else {
	animation["options"] = json::object ();
    }

    return animation;
}

json toLocal (json animation, const json& globalOptions) {
    animation.erase ("scope");
    animation.erase ("globalanimation");

    if (!animation.contains ("options") || !animation["options"].is_object ()) {
	animation["options"] = json::object ();
    }

    json& options = animation["options"];

    // `sub_18023F0D0`: the global clock comes along, the keys lie on that one and not on the one from before
    if (globalOptions.is_object ()) {
	for (const char* key : { "fps", "length", "mode", "wraploop", "rate", "startpaused", "random" }) {
	    options.erase (key);
	}

	for (const auto& [key, value] : globalOptions.items ()) {
	    if (key != "events" && key != "parent" && key != "children") {
		options[key] = value;
	    }
	}
    }

    tidy (animation, clockOf (options));

    return animation;
}

std::vector<Track> tracksOf (const json& scene) {
    std::vector<Track> tracks;

    if (const auto general = scene.find ("general"); general != scene.end () && general->is_object ()) {
	Track track { .object = SCENE, .layer = "Scene" };

	for (const auto& [key, value] : general->items ()) {
	    collect (value, "/" + escaped (key), key, track, tracks);
	}
    }

    for (const auto& object : scene.value ("objects", json::array ())) {
	if (!hasInteger (object, "id")) {
	    continue;
	}

	Track track;

	track.object = object["id"].get<int> ();
	track.layer = stringField (object, "name");

	for (const auto& [key, value] : object.items ()) {
	    if (key != "effects" || !value.is_array ()) {
		collect (value, "/" + escaped (key), key, track, tracks);

		continue;
	    }

	    for (size_t i = 0; i < value.size (); i++) {
		track.effect = static_cast<int> (i);
		collect (value[i], "/effects/" + std::to_string (i), key, track, tracks);
	    }

	    track.effect = -1;
	}
    }

    return tracks;
}

std::vector<Track> cameraTracksOf (const json& file, const Track& camera) {
    std::vector<Track> tracks;
    const json& paths = listField (file, "paths");

    for (size_t i = 0; i < paths.size (); i++) {
	const std::string name = stringField (paths[i], "name", "Path " + std::to_string (i + 1));

	for (const auto& [key, label] :
	     { std::pair { "eye", "Eye" }, std::pair { "center", "Center" }, std::pair { "up", "Up" },
	       std::pair { "zoom", "Zoom" }, std::pair { "fov", "FOV" } }) {
	    if (!paths[i].is_object () || !paths[i].contains (key) || paths[i][key].empty ()) {
		continue;
	    }

	    Track track = camera;

	    track.pointer = "/paths/" + std::to_string (i) + "/" + key;
	    track.label = name + " " + label;
	    track.animation = paths[i][key].is_array () ? json { { "c0", paths[i][key] } } : paths[i][key];

	    if (!track.animation.is_object () || channelsOf (track.animation) == 0) {
		continue;
	    }

	    for (const char* shared : { "scope", "globalanimation", "options" }) {
		if (paths[i].contains (shared)) {
		    track.animation[shared] = paths[i][shared];
		}
	    }

	    for (size_t channel = 0; channel < channelsOf (track.animation); channel++) {
		track.values.push_back (valueAt (track.animation, channel, 0.0, clockOf (json::object ())));
	    }

	    tracks.push_back (std::move (track));
	}
    }

    return tracks;
}

void writeCameraTrack (json& file, const Track& track) {
    const json::json_pointer at (track.pointer);

    if (!file.contains (at)) {
	return;
    }

    json curve = track.animation;

    for (const char* shared : { "scope", "globalanimation", "options" }) {
	curve.erase (shared);
    }

    file[at] = file[at].is_array () ? curve["c0"] : curve;
}
}
