#include "PathEdit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>

#include <glm/glm.hpp>

#include "AssetJson.h"
#include "ObjectTemplates.h"
#include "TimelineEdit.h"
#include "WallpaperEngine/Data/Parsers/PathParser.h"
#include "WallpaperEngine/Render/PathCurve.h"

using nlohmann::json;
using WallpaperEngine::Data::Model::PathData;
using WallpaperEngine::Data::Model::PathPoint;

namespace WallpaperEngine::Editor::PathEdit {
namespace {
    std::string textOf (const glm::vec3& value) { return ObjectTemplates::compactVector3 (value.x, value.y, value.z); }

    PathData parse (const json& path) {
	const auto parsed
	    = Data::Parsers::parsePath (Data::JSON::JSON::parse (json { { "path", path } }.dump (), nullptr, false));

	return parsed != nullptr ? *parsed : PathData {};
    }

    // the list without the entries the engine drops, so that its indexes are the ones of the parsed points
    json& pointsOf (json& path) {
	if (!path.is_object ()) {
	    path = json::object ();
	}

	json& points = path["points"];
	json kept = json::array ();

	if (points.is_array ()) {
	    for (const auto& point : points) {
		if (!parse ({ { "points", { point } } }).points.empty ()) {
		    kept.push_back (point);
		}
	    }
	}

	points = kept;
	path["closed"] = path.contains ("closed") && path["closed"].is_boolean () && path["closed"].get<bool> ();

	return points;
    }

    void giveIds (json& points) {
	std::set<uint64_t> used;

	for (auto& point : points) {
	    if (point.contains ("id") && point["id"].is_number_unsigned () && point["id"].get<uint64_t> () > 0
		&& used.insert (point["id"].get<uint64_t> ()).second) {
		continue;
	    }

	    point.erase ("id");
	}

	uint64_t next = 1;

	for (auto& point : points) {
	    if (!point.contains ("id")) {
		while (used.contains (next)) {
		    next++;
		}

		used.insert (next);
		point["id"] = next;
	    }
	}
    }

    json automaticPoint (const glm::vec3& position) {
	return { { "position", textOf (position) }, { "incoming", "0 0 0" }, { "outgoing", "0 0 0" }, { "mode", 0 } };
    }

    bool animated (const json& point, const char* key) {
	return point.contains (key) && point[key].is_object () && point[key].contains ("animation")
	    && !point[key].contains ("script") && !point[key].contains ("user");
    }

    // a value with a script or a user property behind it stays as it is
    bool writable (const json& point, const char* key) {
	return !point.contains (key) || !point[key].is_object () || animated (point, key);
    }

    void write (json& point, const char* key, const glm::vec3& value) {
	if (animated (point, key)) {
	    point[key]["value"] = textOf (value);
	} else if (writable (point, key)) {
	    point[key] = textOf (value);
	}
    }

    bool isZero (const glm::vec3& value) { return glm::dot (value, value) <= 1.1920929e-7f; }

    void flip (json& node, const char* key) {
	if (hasNumber (node, key)) {
	    node[key] = -node[key].get<double> ();
	}
    }

    // the keys of an animated handle turn with it, and so do their curves
    void negate (json& point, const char* key, const glm::vec3& value) {
	write (point, key, -value);

	if (!animated (point, key) || !point[key]["animation"].is_object ()) {
	    return;
	}

	json& animation = point[key]["animation"];

	for (const char* component : { "c0", "c1", "c2" }) {
	    if (!animation.contains (component) || !animation[component].is_array ()) {
		continue;
	    }

	    for (json& one : animation[component]) {
		if (!hasNumber (one, "value")) {
		    continue;
		}

		flip (one, "value");

		for (const char* side : { "back", "front" }) {
		    if (one.contains (side) && one[side].is_object ()) {
			flip (one[side], "y");
		    }
		}
	    }
	}
    }

    constexpr const char* CLOCK_SETTINGS[] = { "fps", "length", "mode", "wraploop", "random", "startpaused", "rate" };

    void copyClock (json& options, const json& clock) {
	for (const char* setting : CLOCK_SETTINGS) {
	    if (clock.contains (setting)) {
		options[setting] = clock[setting];
	    } else {
		options.erase (setting);
	    }
	}
    }

    bool isLocal (const json& value) {
	return value.is_object () && value.contains ("animation") && value["animation"].is_object ()
	    && !TimelineEdit::isGlobal (value["animation"]) && value["animation"].contains ("options")
	    && value["animation"]["options"].is_object ();
    }

    bool leads (const json& value) {
	return isLocal (value) && boolField (value["animation"]["options"], "pathanimation")
	    && !value["animation"]["options"].value ("parent", json ()).is_object ();
    }

    bool follows (const json& value, const std::string& leader) {
	if (!isLocal (value)) {
	    return false;
	}

	const json parent = value["animation"]["options"].value ("parent", json ());

	return parent.is_object () && parent.value ("key", json ()) == leader;
    }

    bool isFree (const json& value) {
	return !value.is_object () || (!value.contains ("animation") && !value.contains ("user"));
    }

    struct Place {
	json* field;
	std::string key;
	const char* part;
	glm::vec3 value;
	bool animates;
    };

    bool isPosition (const Place& place) { return std::string_view (place.part) == "position"; }

    // the values of a path the original animates: positions, and the handles that are free or lead a mirrored one.
    // `bound` adds the handles out of use that still have something behind them
    std::vector<Place> placesOf (json& path, const bool bound = false) {
	const PathData read = parse (path);
	json& points = pointsOf (path);
	std::vector<Place> places;

	for (size_t i = 0; i < points.size () && i < read.points.size (); i++) {
	    if (!hasInteger (points[i], "id")) {
		continue;
	    }

	    const PathPoint& point = read.points[i];
	    const std::string prefix = "point" + std::to_string (points[i]["id"].get<int64_t> ());

	    const auto add = [&] (const char* part, const glm::vec3& value, const bool animates) {
		if (points[i].contains (part) && (animates || (bound && points[i][part].is_object ()))) {
		    places.push_back ({ &points[i][part], prefix + part, part, value, animates });
		}
	    };

	    add ("position", point.position, true);
	    add ("incoming", point.incoming, point.mode == 2);
	    add ("outgoing", point.outgoing, point.mode == 1 || point.mode == 2);
	}

	return places;
    }

    json& startAnimation (const Place& place, const json& clock) {
	json& field = *place.field;

	if (!field.is_object ()) {
	    field = { { "value", textOf (place.value) } };
	}

	json& animation = field["animation"];

	animation = { { "options", json::object () }, { "relative", true }, { "scope", "local" } };
	copyClock (animation["options"], clock);

	for (const char* channel : { "c0", "c1", "c2" }) {
	    animation[channel] = json::array ({ TimelineEdit::makeKey (0, 0.0) });
	}

	return animation;
    }

    // After an edit of the points, as the original does it: a leader that is gone hands its settings and events to the
    // first position that followed it, values that were not there before join, and followers without anyone to lead
    // them run on their own
    void keepTimeline (json& path, json before) {
	std::set<std::string> known;
	std::string leader;
	json options;

	for (const Place& place : placesOf (before)) {
	    known.insert (place.key);

	    if (leader.empty () && isPosition (place) && leads (*place.field)) {
		leader = place.key;
		options = (*place.field)["animation"]["options"];
	    }
	}

	const std::vector<Place> places = placesOf (path, true);
	const auto position = [&places] (const auto& wanted) {
	    return std::ranges::find_if (places, [&wanted] (const Place& place) {
		return isPosition (place) && wanted (*place.field);
	    });
	};
	auto first = position (leads);

	if (first != places.end ()) {
	    leader = first->key;
	    options = (*first->field)["animation"]["options"];
	} else if (leader.empty () || std::ranges::find (places, leader, &Place::key) != places.end ()) {
	    return;
	} else {
	    first = position ([&leader] (const json& value) { return follows (value, leader); });

	    if (first == places.end ()) {
		first = position (isFree);
	    }
	}

	if (first == places.end ()) {
	    for (const Place& place : places) {
		if (follows (*place.field, leader)) {
		    json& animation = (*place.field)["animation"];

		    animation["scope"] = "local";
		    copyClock (animation["options"], options);

		    for (const char* key : { "parent", "children", "pathanimation" }) {
			animation["options"].erase (key);
		    }
		}
	    }

	    return;
	}

	if (isFree (*first->field)) {
	    startAnimation (*first, options);
	}

	json& animation = (*first->field)["animation"];

	if (first->key != leader) {
	    for (const json& event : listField (animation["options"], "events")) {
		if (!options["events"].is_array ()) {
		    options["events"] = json::array ();
		}

		options["events"].push_back (event);
	    }
	}

	options.erase ("parent");
	options["pathanimation"] = true;
	options["children"] = json::array ();

	for (const Place& place : places) {
	    if (place.field == first->field) {
		continue;
	    }

	    if (!follows (*place.field, leader)) {
		if (!place.animates || known.contains (place.key) || !isFree (*place.field)) {
		    continue;
		}

		startAnimation (place, options);
	    }

	    json& own = (*place.field)["animation"];

	    own["scope"] = "local";
	    copyClock (own["options"], options);
	    own["options"]["parent"] = { { "key", first->key } };
	    own["options"].erase ("pathanimation");

	    if (place.animates) {
		options["children"].push_back ({ { "key", place.key } });
	    }
	}

	animation["scope"] = "local";
	animation["options"] = std::move (options);
    }
}

json create (const bool perspective) {
    json path = json::object ();

    if (perspective) {
	path["points"] = { { { "position", "0 0 0" } }, { { "position", "2 0 0" } } };
	giveIds (path["points"]);
    }

    return path;
}

PathData read (const json& path) {
    PathData data = parse (path);

    Render::PathCurve::resolveHandles (data);

    return data;
}

size_t segmentsOf (const PathData& resolved) {
    return resolved.points.size () < 2 ? 0 : resolved.points.size () - (resolved.closed ? 0 : 1);
}

glm::vec3 pointOf (const PathData& resolved, const size_t segment, const float t) {
    const PathPoint& from = resolved.points[segment];
    const PathPoint& to = resolved.points[(segment + 1) % resolved.points.size ()];
    const float s = 1.0f - t;

    return from.position * (s * s * s) + (from.position + from.outgoing) * (3.0f * s * s * t)
	+ (to.position + to.incoming) * (3.0f * s * t * t) + to.position * (t * t * t);
}

std::optional<Hit> nearest (const PathData& resolved, const glm::vec3& point) {
    std::optional<Hit> best;
    constexpr int STEPS = 64;

    for (size_t segment = 0; segment < segmentsOf (resolved); segment++) {
	glm::vec2 from (pointOf (resolved, segment, 0.0f));

	for (int step = 1; step <= STEPS; step++) {
	    const glm::vec2 to (pointOf (resolved, segment, static_cast<float> (step) / STEPS));
	    const glm::vec2 leg = to - from;
	    const float length = glm::dot (leg, leg);
	    const float along
		= length > 0.0f ? glm::clamp (glm::dot (glm::vec2 (point) - from, leg) / length, 0.0f, 1.0f) : 0.0f;
	    const float distance = glm::length (glm::vec2 (point) - (from + leg * along));

	    if (!best || distance < best->distance) {
		best = Hit { segment, (static_cast<float> (step - 1) + along) / STEPS, distance };
	    }

	    from = to;
	}
    }

    return best;
}

std::optional<size_t> split (json& path, const size_t segment, const float t) {
    const json before = path;
    json& points = pointsOf (path);
    const PathData data = read (path);

    if (segment >= segmentsOf (data) || points.size () >= MAXIMUM_POINTS) {
	return std::nullopt;
    }

    points.insert (
	points.begin () + static_cast<std::ptrdiff_t> (segment) + 1, automaticPoint (pointOf (data, segment, t))
    );
    giveIds (points);
    keepTimeline (path, before);

    return segment + 1;
}

std::optional<size_t> extend (json& path, const glm::vec3& position, const bool atStart) {
    const json before = path;
    json& points = pointsOf (path);

    if (path["closed"].get<bool> () || points.size () >= MAXIMUM_POINTS) {
	return std::nullopt;
    }

    points.insert (atStart ? points.begin () : points.end (), automaticPoint (position));
    giveIds (points);
    keepTimeline (path, before);

    return atStart ? 0 : points.size () - 1;
}

bool remove (json& path, const size_t index) {
    const json before = path;
    json& points = pointsOf (path);

    if (index >= points.size () || points.size () <= 2) {
	return false;
    }

    points.erase (points.begin () + static_cast<std::ptrdiff_t> (index));
    keepTimeline (path, before);

    return true;
}

bool reverse (json& path) {
    json& points = pointsOf (path);

    if (points.size () < 2) {
	return false;
    }

    const PathData data = parse (path);
    json turned = json::array ();

    for (size_t index = points.size (); index-- > 0;) {
	json point = points[index];

	if (data.points[index].mode == 1) {
	    negate (point, "incoming", data.points[index].incoming);
	    negate (point, "outgoing", data.points[index].outgoing);
	} else {
	    const json incoming = point.value ("incoming", json ());
	    const json outgoing = point.value ("outgoing", json ());

	    point.erase ("incoming");
	    point.erase ("outgoing");

	    if (!outgoing.is_null ()) {
		point["incoming"] = outgoing;
	    }

	    if (!incoming.is_null ()) {
		point["outgoing"] = incoming;
	    }
	}

	turned.push_back (point);
    }

    points = turned;

    return true;
}

void toggleClosed (json& path) {
    pointsOf (path);
    path["closed"] = !path["closed"].get<bool> ();
}

bool cycleMode (json& path, const size_t index) {
    const json before = path;
    json& points = pointsOf (path);
    const PathData shown = read (path);

    if (index >= points.size ()) {
	return false;
    }

    const PathPoint& point = shown.points[index];
    const int mode = (point.mode + 1) % 4;

    points[index]["mode"] = mode;
    write (points[index], "incoming", point.incoming);
    write (points[index], "outgoing", point.outgoing);

    if (mode == 1) {
	const glm::vec3 outgoing = isZero (point.outgoing) ? -point.incoming : point.outgoing;

	write (points[index], "outgoing", outgoing);
	write (points[index], "incoming", -outgoing);
    }

    keepTimeline (path, before);

    return true;
}

bool resetHandles (json& path, const size_t index, const bool perspective) {
    json& points = pointsOf (path);
    PathData data = parse (path);

    if (index >= points.size () || (data.points[index].mode != 1 && data.points[index].mode != 2)) {
	return false;
    }

    const int mode = data.points[index].mode;

    data.points[index].mode = 0;
    Render::PathCurve::resolveHandles (data);

    glm::vec3 incoming = data.points[index].incoming;
    glm::vec3 outgoing = data.points[index].outgoing;

    if (isZero (incoming) && isZero (outgoing)) {
	outgoing = glm::vec3 ((perspective ? 2.0f : 200.0f) / 3.0f, 0.0f, 0.0f);
	incoming = -outgoing;
    }

    if (mode == 1) {
	if (isZero (outgoing)) {
	    outgoing = -incoming;
	}

	incoming = -outgoing;
    }

    write (points[index], "incoming", incoming);
    write (points[index], "outgoing", outgoing);

    return true;
}

bool move (json& path, const size_t index, const Part part, const glm::vec3& value) {
    json& points = pointsOf (path);

    if (index >= points.size ()) {
	return false;
    }

    json& point = points[index];
    const int mode = parse (path).points[index].mode;

    if (part == Part::Position) {
	if (!writable (point, "position")) {
	    return false;
	}

	write (point, "position", value);

	return true;
    }

    // automatic handles and corners have none of their own
    if (mode != 1 && mode != 2) {
	return false;
    }

    write (point, part == Part::Incoming ? "incoming" : "outgoing", value);

    if (mode == 1) {
	write (point, part == Part::Incoming ? "outgoing" : "incoming", -value);
    }

    return true;
}

int framesOf (double seconds) {
    const double frames = std::round (30.0 * seconds);

    return std::isfinite (seconds) && seconds >= 0.01 && frames <= 2147483647.0
	? std::max (1, static_cast<int> (frames))
	: 0;
}

json travelAnimation (const Travel& travel) {
    const int length = framesOf (travel.seconds);

    if (length == 0) {
	return {};
    }

    const auto key = [&travel] (int frame, int value) {
	const auto handle = [&travel] (int x) {
	    return json { { "enabled", travel.ease }, { "magic", false }, { "x", x }, { "y", 0 } };
	};

	return json { { "frame", frame },      { "value", value },    { "back", handle (-1) },
		      { "front", handle (1) }, { "lockangle", true }, { "locklength", true } };
    };

    return { { "options",
	       { { "fps", length / travel.seconds },
		 { "length", length },
		 { "mode", travel.mode },
		 { "wraploop", false } } },
	     { "c0", json::array ({ key (0, travel.reverse ? 1 : 0), key (length, travel.reverse ? 0 : 1) }) } };
}

std::string animate (json& path) {
    giveIds (pointsOf (path));

    const std::vector<Place> places = placesOf (path);

    for (const Place& place : places) {
	if (isPosition (place) && leads (*place.field)) {
	    return place.key;
	}
    }

    const auto master = std::ranges::find_if (places, [&] (const Place& place) {
	return isPosition (place) && isFree (*place.field);
    });

    if (master == places.end ()) {
	return {};
    }

    const json clock = { { "fps", 30 }, { "length", 60 }, { "mode", "loop" }, { "wraploop", true } };
    json& options = startAnimation (*master, clock)["options"];

    options["pathanimation"] = true;
    options["children"] = json::array ();

    for (const Place& place : places) {
	if (place.field == master->field || !isFree (*place.field)) {
	    continue;
	}

	startAnimation (place, clock)["options"]["parent"] = { { "key", master->key } };
	options["children"].push_back ({ { "key", place.key } });
    }

    return master->key;
}

std::vector<PathTrack> animationOf (const json& path) {
    json copy = path;
    const std::vector<Place> places = placesOf (copy);
    const auto master = std::ranges::find_if (places, [] (const Place& place) { return leads (*place.field); });
    std::vector<PathTrack> tracks;

    if (master == places.end ()) {
	return tracks;
    }

    tracks.push_back ({ master->key, (*master->field)["animation"] });

    for (const Place& place : places) {
	if (follows (*place.field, master->key)) {
	    tracks.push_back ({ place.key, (*place.field)["animation"] });
	}
    }

    return tracks;
}

void setAnimation (json& path, const std::vector<PathTrack>& tracks) { //-V669
    if (tracks.empty ()) {
	return;
    }

    for (const Place& place : placesOf (path)) {
	const auto track = std::ranges::find (tracks, place.key, &PathTrack::key);

	if (track == tracks.end () || !isLocal (*place.field)) {
	    continue;
	}

	json& animation = (*place.field)["animation"];

	animation = track->animation;
	animation["scope"] = "local";
	copyClock (animation["options"], tracks.front ().animation["options"]);
    }
}

std::string labelOf (const json& path, const std::string& key) {
    json copy = path;
    const json& points = pointsOf (copy);

    for (size_t i = 0; i < points.size (); i++) {
	if (!hasInteger (points[i], "id")) {
	    continue;
	}

	const std::string prefix = "point" + std::to_string (points[i]["id"].get<int64_t> ());

	for (const std::string part : { "position", "incoming", "outgoing" }) {
	    if (key == prefix + part) {
		return "Point " + std::to_string (i + 1) + " " + part;
	    }
	}
    }

    return key;
}

bool removeAnimation (json& path) { //-V669
    bool changed = false;

    for (json& point : pointsOf (path)) {
	for (const char* part : { "position", "incoming", "outgoing" }) {
	    if (!point.is_object () || !point.contains (part) || !point[part].is_object ()
		|| point[part].erase ("animation") == 0) {
		continue;
	    }

	    changed = true;

	    if (point[part].size () == 1 && point[part].contains ("value")) {
		point[part] = json (point[part]["value"]);
	    }
	}
    }

    return changed;
}

void detachClocks (json& object, const std::string& key) {
    const auto optionsOf = [] (json& value) -> json* {
	return value.is_object () && value.contains ("animation") && value["animation"].is_object ()
		&& value["animation"].contains ("options") && value["animation"]["options"].is_object ()
	    ? &value["animation"]["options"]
	    : nullptr;
    };

    if (!object.contains (key) || optionsOf (object[key]) == nullptr) {
	return;
    }

    const json clock = *optionsOf (object[key]);

    for (auto& [name, value] : object.items ()) {
	json* options = name != key ? optionsOf (value) : nullptr;

	if (options == nullptr || !options->contains ("parent") || !(*options)["parent"].is_object ()
	    || (*options)["parent"].value ("key", json ()) != key) {
	    continue;
	}

	copyClock (*options, clock);
	options->erase ("parent");
    }
}
}
