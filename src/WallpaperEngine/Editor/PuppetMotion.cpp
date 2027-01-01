#include "PuppetMotion.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <sstream>

#include <glm/mat3x3.hpp>
#include <glm/matrix.hpp>

#include "AssetJson.h"
#include "ObjectTemplates.h"

using nlohmann::json;

namespace WallpaperEngine::Editor::PuppetMotion {
namespace {
    json writeTrack (const Track& track) {
	json list = json::array ();

	for (const auto& [frame, value, curve] : track) {
	    list.push_back (curve.is_null () ? json { frame, value } : json { frame, value, curve });
	}

	return list;
    }

    Track readTrack (const json& list) {
	Track track;

	if (list.is_array ()) {
	    for (const json& key : list) {
		if (!key.is_array () || key.size () < 2 || !key[0].is_number_integer () || !key[1].is_number ()) {
		    continue;
		}

		const int frame = key[0].get<int> ();

		setKey (track, frame, key[1].get<double> ());

		if (key.size () > 2 && key[2].is_object ()) {
		    std::ranges::find (track, frame, &Key::frame)->curve = key[2];
		}
	    }
	}

	return track;
    }

    json at (const json& node, const char* name) { return node.is_object () ? node.value (name, json ()) : json (); }

    template <typename T> void eachNumbered (const json& node, const T& read) {
	if (!node.is_object ()) {
	    return;
	}

	for (const auto& [name, value] : node.items ()) {
	    read (static_cast<int> (std::strtol (name.c_str (), nullptr, 10)), value);
	}
    }

    Shape readShape (const json& node) {
	Shape shape;

	shape.id = intField (node, "id", 0);
	shape.name = stringField (node, "name");
	shape.scriptAccess = boolField (node, "scriptaccess");
	shape.joint = intField (node, "joint", -1);
	shape.alongAxis = boolField (node, "axis");
	shape.fadeStart = numberField<double> (node, "fadestart", shape.fadeStart);
	shape.fadeEnd = numberField<double> (node, "fadeend", shape.fadeEnd);
	eachNumbered (at (node, "points"), [&shape] (int id, const json& moved) {
	    if (moved.is_array () && moved.size () == 3
		&& std::ranges::all_of (moved, [] (const json& one) { return one.is_number (); })) {
		shape.points[id] = { { moved[0].get<float> (), moved[1].get<float> () }, moved[2].get<float> () };
	    }
	});

	return shape;
    }

    Expression readExpression (const json& node) {
	Expression expression;

	expression.id = intField (node, "id", 0);
	expression.name = stringField (node, "name");
	expression.low = intField (node, "min", 0);
	expression.high = std::max (expression.low + 1, intField (node, "max", 1));
	eachNumbered (at (node, "cells"), [&expression] (int value, const json& weights) {
	    eachNumbered (weights, [&expression, value] (int shape, const json& weight) {
		if (weight.is_number ()) {
		    expression.cells[value][shape] = weight.get<double> ();
		}
	    });
	});

	return expression;
    }

    Clip readClip (const json& node) {
	Clip clip;
	const std::string mode = stringField (node, "mode");

	clip.id = intField (node, "id", 0);
	clip.name = stringField (node, "name");
	clip.mode = mode == "mirror" || mode == "single" ? mode : "loop";
	clip.fps = std::max (1e-5, numberField<double> (node, "fps", clip.fps));
	clip.length = std::max (1, intField (node, "length", clip.length));
	clip.wrapLoop = boolField (node, "wraploop", true);
	clip.smoothing = numberField<double> (node, "smoothing", clip.smoothing);
	clip.stiffness = numberField<double> (node, "stiffness", clip.stiffness);
	eachNumbered (at (node, "joints"), [&clip] (int joint, const json& tracks) {
	    for (size_t channel = 0; tracks.is_array () && channel < tracks.size () && channel < CHANNELS; channel++) {
		clip.joints[joint][channel] = readTrack (tracks[channel]);
	    }
	});
	eachNumbered (at (node, "expressions"), [&clip] (int id, const json& track) {
	    clip.expressions[id] = readTrack (track);
	});

	for (const json& rule : listField (node, "rules")) {
	    if (hasInteger (rule, "joint") && hasInteger (rule, "target")) {
		clip.rules[{ rule["joint"].get<int> (), rule["target"].get<int> () }] = readTrack (at (rule, "keys"));
	    }
	}

	for (const json& joint : listField (node, "disabled")) {
	    if (joint.is_number_integer ()) {
		clip.disabled.insert (joint.get<int> ());
	    }
	}

	if (at (node, "other").is_object ()) {
	    clip.other = at (node, "other");
	}

	return clip;
    }

    Pose readPose (const json& node) {
	Pose pose { .name = stringField (node, "name"), .joints = {}, .controllers = listField (node, "controllers") };

	eachNumbered (at (node, "joints"), [&pose] (int joint, const json& values) {
	    // saved before there was a draw order: one value less
	    if (values.is_array () && (values.size () == CHANNELS || values.size () == DrawOrder)
		&& std::ranges::all_of (values, [] (const json& one) { return one.is_number (); })) {
		JointPose& own = pose.joints[joint] = AT_REST;

		for (size_t channel = 0; channel < values.size (); channel++) {
		    own[channel] = values[channel].get<double> ();
		}
	    }
	});

	return pose;
    }

    template <typename T, typename F> std::vector<T> readList (const json& list, const F& read) {
	std::vector<T> result;

	if (list.is_array ()) {
	    for (const json& one : list) {
		if (one.is_object ()) {
		    result.push_back (read (one));
		}
	    }
	}

	return result;
    }

    template <typename T> int nextId (const std::vector<T>& list) {
	int next = 1;

	for (const T& one : list) {
	    next = std::max (next, one.id + 1);
	}

	return next;
    }

    // handles are in the units of the value
    void scaleHandles (json& key, double factor) {
	for (const char* side : { "back", "front" }) {
	    if (key.contains (side) && hasNumber (key[side], "y")) {
		key[side]["y"] = key[side]["y"].get<double> () * factor;
	    }
	}
    }

    json boneTrack (int joint, const std::array<Track, CHANNELS>& tracks) {
	json bone = { { "id", joint } };
	const auto add = [&] (const char* name, const char* component, Channel channel, double factor = 1.0) {
	    if (!tracks[channel].empty ()) {
		bone[name][component] = keysOf (tracks[channel], factor);
	    }
	};

	add ("origin", "c0", MoveX);
	add ("origin", "c1", MoveY);
	add ("angles", "c2", Turn, std::numbers::pi / 180.0);
	add ("scale", "c0", ScaleX);
	add ("scale", "c1", ScaleY);

	if (!tracks[Opacity].empty ()) {
	    bone["alpha"] = keysOf (tracks[Opacity]);
	}

	if (!tracks[DrawOrder].empty ()) {
	    bone["priorityoffset"] = keysOf (tracks[DrawOrder]);
	}

	return bone;
    }

    json shapeNode (const Shape& shape) {
	json vertices = json::array ();

	for (const auto& [id, moved] : shape.points) {
	    vertices.push_back (
		{ { "id", id },
		  { "offset", ObjectTemplates::vector3 (moved.offset[0], moved.offset[1], 0.0f) },
		  { "alpha", moved.alpha } }
	    );
	}

	json node = { { "id", shape.id },
		      { "name", shape.name },
		      { "scriptaccess", shape.scriptAccess },
		      { "vertices", std::move (vertices) } };

	if (shape.joint >= 0) {
	    node["settings"] = { { "modifierbone", std::to_string (shape.joint) },
				 { "modifiermode", shape.alongAxis ? "axis" : "point" },
				 { "modifierstartdistance", shape.fadeStart },
				 { "modifierenddistance", shape.fadeEnd } };
	}

	return node;
    }

    json expressionNode (const Expression& expression) {
	json matrix = json::array ();

	for (const auto& [value, weights] : expression.cells) {
	    json shapes = json::object ();

	    for (const auto& [shape, weight] : weights) {
		shapes[std::to_string (shape)] = weight;
	    }

	    matrix.push_back ({ { "x", value }, { "y", 0 }, { "blendshapes", std::move (shapes) } });
	}

	return { { "id", expression.id },
		 { "name", expression.name },
		 { "defaultlabel", expression.name },
		 { "dimensions", 1 },
		 { "xmin", expression.low },
		 { "xmax", expression.high },
		 { "ymin", 0 },
		 { "ymax", 1 },
		 { "blendshapematrix", std::move (matrix) } };
    }

    glm::mat3 placed (double x, double y, double degrees, double scaleX, double scaleY) {
	const double turn = degrees * std::numbers::pi / 180.0;
	const auto c = static_cast<float> (std::cos (turn)), s = static_cast<float> (std::sin (turn));
	const auto sx = static_cast<float> (scaleX), sy = static_cast<float> (scaleY);

	return { c * sx, s * sx, 0.0f, -s * sy, c * sy, 0.0f, static_cast<float> (x), static_cast<float> (y), 1.0f };
    }
}

double valueAt (const Track& track, double frame, double without) {
    if (track.empty ()) {
	return without;
    }

    const auto after = std::ranges::find_if (track, [frame] (const Key& key) { return key.frame >= frame; });

    if (after == track.begin ()) {
	return after->value;
    }

    if (after == track.end ()) {
	return track.back ().value;
    }

    const auto before = after - 1;

    return before->value + (after->value - before->value) * (frame - before->frame) / (after->frame - before->frame);
}

void setKey (Track& track, int frame, double value) {
    const auto at = std::ranges::find_if (track, [frame] (const Key& key) { return key.frame >= frame; });

    if (at != track.end () && at->frame == frame) {
	at->value = value;
    } else {
	track.insert (at, { frame, value });
    }
}

TimelineEdit::Clock Clip::clock () const { return { length, fps, wrapLoop && mode == "loop" }; }

void dropKeysPastLoop (Clip& clip) {
    if (!clip.clock ().wraps) {
	return;
    }

    const auto past = [&clip] (const Key& key) { return key.frame >= clip.length; };

    for (auto& [joint, channels] : clip.joints) {
	for (Track& track : channels) {
	    std::erase_if (track, past);
	}
    }

    for (auto& [id, track] : clip.expressions) {
	std::erase_if (track, past);
    }

    for (auto& [rule, track] : clip.rules) {
	std::erase_if (track, past);
    }
}

json keysOf (const Track& track, double factor) {
    json keys = json::array ();

    for (const auto& [frame, value, curve] : track) {
	json key = ObjectTemplates::key (frame, value * factor);

	if (curve.is_object ()) {
	    json own = curve;

	    scaleHandles (own, factor);
	    key.update (own);
	}

	keys.push_back (std::move (key));
    }

    return keys;
}

Track trackOf (const json& keys, double factor) {
    Track track;

    if (!keys.is_array ()) {
	return track;
    }

    for (const json& key : keys) {
	if (!hasNumber (key, "frame") || !hasNumber (key, "value")) {
	    continue;
	}

	Key made { static_cast<int> (key["frame"].get<double> ()), key["value"].get<double> () * factor, {} };

	// a handle counts unless it says that it does not
	const auto bends = [&key] (const char* side) {
	    const json handle = at (key, side);

	    return handle.is_object () && boolField (handle, "enabled", true);
	};

	if (boolField (key, "step") || bends ("back") || bends ("front")) {
	    made.curve = key;
	    made.curve.erase ("frame");
	    made.curve.erase ("value");

	    if (!boolField (key, "step")) {
		made.curve.erase ("step");
	    }

	    scaleHandles (made.curve, factor);
	}

	std::erase_if (track, [&made] (const Key& one) { return one.frame == made.frame; });
	track.insert (std::ranges::upper_bound (track, made.frame, {}, &Key::frame), std::move (made));
    }

    return track;
}

namespace {
    bool straight (const Track& track) {
	return std::ranges::all_of (track, [] (const Key& key) { return key.curve.is_null (); });
    }

    // the keys of a clip that wraps end in one with the first key's value and step, as the compiler bakes them
    Track closed (Track track, const TimelineEdit::Clock& clock) {
	while (track.size () > 1 && track.back ().frame > clock.length) {
	    track.pop_back ();
	}

	if (track.size () < 2) {
	    return track;
	}

	const Key& first = track.front ();
	Key last { clock.length, first.value, {} };

	if (boolField (first.curve, "step")) {
	    last.curve = { { "step", true } };
	}

	if (track.back ().frame == clock.length) {
	    track.pop_back ();
	}

	track.push_back (std::move (last));

	return track;
    }
}

double valueAt (const Track& track, double frame, double without, const TimelineEdit::Clock& clock) {
    const Track keys = clock.wraps ? closed (track, clock) : track;

    return straight (keys) ? valueAt (keys, frame, without)
			   : TimelineEdit::valueAt ({ { "c0", keysOf (keys) } }, 0, frame, clock, without);
}

void setKey (Track& track, int frame, double value, const TimelineEdit::Clock& clock, bool step) {
    if (!step && !track.empty () && straight (track)) {
	setKey (track, frame, value);

	return;
    }

    // the clip's last frame can carry a key here even when the loop wraps, the timeline refuses it
    if (frame > clock.lastFrame ()) {
	setKey (track, frame, value);

	return;
    }

    json animation = { { "c0", keysOf (track) } };

    // a step on both sides: the key after a new one stays a step
    const auto kind = step ? TimelineEdit::Interpolation::Step : TimelineEdit::Interpolation::Smooth;

    TimelineEdit::setKey (animation, { 0, frame }, value, clock, kind, kind);
    track = trackOf (animation["c0"]);
}

bool removeKey (Track& track, int frame) {
    return std::erase_if (track, [frame] (const Key& key) { return key.frame == frame; }) > 0;
}

json write (const Motion& motion) {
    json shapes = json::array (), expressions = json::array (), clips = json::array (), poses = json::array ();

    for (const Shape& shape : motion.shapes) {
	json points = json::object ();

	for (const auto& [id, moved] : shape.points) {
	    points[std::to_string (id)] = { moved.offset[0], moved.offset[1], moved.alpha };
	}

	shapes.push_back (
	    { { "id", shape.id },
	      { "name", shape.name },
	      { "scriptaccess", shape.scriptAccess },
	      { "joint", shape.joint },
	      { "axis", shape.alongAxis },
	      { "fadestart", shape.fadeStart },
	      { "fadeend", shape.fadeEnd },
	      { "points", std::move (points) } }
	);
    }

    for (const Expression& expression : motion.expressions) {
	json cells = json::object ();

	for (const auto& [value, weights] : expression.cells) {
	    json& cell = cells[std::to_string (value)] = json::object ();

	    for (const auto& [shape, weight] : weights) {
		cell[std::to_string (shape)] = weight;
	    }
	}

	expressions.push_back (
	    { { "id", expression.id },
	      { "name", expression.name },
	      { "min", expression.low },
	      { "max", expression.high },
	      { "cells", std::move (cells) } }
	);
    }

    for (const Clip& clip : motion.clips) {
	json joints = json::object (), channels = json::object ();

	for (const auto& [joint, tracks] : clip.joints) {
	    json& list = joints[std::to_string (joint)] = json::array ();

	    for (const Track& track : tracks) {
		list.push_back (writeTrack (track));
	    }
	}

	for (const auto& [expression, track] : clip.expressions) {
	    channels[std::to_string (expression)] = writeTrack (track);
	}

	json rules = json::array ();

	for (const auto& [ends, track] : clip.rules) {
	    rules.push_back ({ { "joint", ends.first }, { "target", ends.second }, { "keys", writeTrack (track) } });
	}

	clips.push_back (
	    { { "id", clip.id },
	      { "name", clip.name },
	      { "mode", clip.mode },
	      { "fps", clip.fps },
	      { "length", clip.length },
	      { "wraploop", clip.wrapLoop },
	      { "smoothing", clip.smoothing },
	      { "stiffness", clip.stiffness },
	      { "joints", std::move (joints) },
	      { "expressions", std::move (channels) },
	      { "rules", std::move (rules) },
	      { "disabled", clip.disabled },
	      { "other", clip.other } }
	);
    }

    for (const Pose& pose : motion.poses) {
	json joints = json::object ();

	for (const auto& [joint, values] : pose.joints) {
	    joints[std::to_string (joint)] = values;
	}

	poses.push_back ({ { "name", pose.name }, { "joints", std::move (joints) } });

	if (!pose.controllers.empty ()) {
	    poses.back ()["controllers"] = pose.controllers;
	}
    }

    return { { "shapes", std::move (shapes) },
	     { "expressions", std::move (expressions) },
	     { "clips", std::move (clips) },
	     { "poses", std::move (poses) } };
}

Motion read (const json& node) {
    Motion motion;

    motion.shapes = readList<Shape> (at (node, "shapes"), readShape);
    motion.expressions = readList<Expression> (at (node, "expressions"), readExpression);
    motion.clips = readList<Clip> (at (node, "clips"), readClip);
    motion.poses = readList<Pose> (at (node, "poses"), readPose);

    return motion;
}

void numberClips (Motion& motion, const std::vector<std::pair<int, std::string>>& taken) {
    int next = 2;

    for (const auto& [id, name] : taken) {
	next = std::max (next, id + 1);
    }

    for (const Clip& clip : motion.clips) {
	next = std::max (next, clip.id + 1);
    }

    for (Clip& clip : motion.clips) {
	if (clip.id <= 0) {
	    clip.id = next++;
	}
    }
}

void renumberJoints (Motion& motion, const std::vector<int>& place) {
    const auto newPlace = [&place] (int joint) {
	return joint >= 0 && static_cast<size_t> (joint) < place.size () ? place[static_cast<size_t> (joint)] : -1;
    };
    const auto renumberIds = [&newPlace] (json& list) {
	json kept = json::array ();

	for (json one : list) {
	    if (const int now = newPlace (intField (one, "id", -1)); now >= 0) {
		one["id"] = now;
		kept.push_back (std::move (one));
	    }
	}

	list = std::move (kept);
    };
    const auto renumber = [&newPlace] (auto& joints) {
	std::remove_reference_t<decltype (joints)> kept;

	for (auto& [joint, value] : joints) {
	    if (const int now = newPlace (joint); now >= 0) {
		kept[now] = std::move (value);
	    }
	}

	joints = std::move (kept);
    };

    for (Clip& clip : motion.clips) {
	renumber (clip.joints);

	std::map<std::pair<int, int>, Track> rules;
	std::set<int> disabled;

	for (auto& [ends, track] : clip.rules) {
	    const std::pair now { newPlace (ends.first), newPlace (ends.second) };

	    if (now.first >= 0 && now.second >= 0) {
		rules[now] = std::move (track);
	    }
	}

	for (const int joint : clip.disabled) {
	    if (const int now = newPlace (joint); now >= 0) {
		disabled.insert (now);
	    }
	}

	clip.rules = std::move (rules);
	clip.disabled = std::move (disabled);

	for (const char* list : { "controllers", "bones" }) {
	    if (clip.other.contains (list) && clip.other[list].is_array ()) {
		renumberIds (clip.other[list]);
	    }
	}
    }

    for (Pose& pose : motion.poses) {
	renumber (pose.joints);
	renumberIds (pose.controllers);
    }

    for (Shape& shape : motion.shapes) {
	shape.joint = newPlace (shape.joint);
    }
}

void keepPointsOf (Motion& motion, const PuppetMesh::Mesh& mesh) {
    const std::set<int> ids (mesh.ids.begin (), mesh.ids.end ());

    for (Shape& shape : motion.shapes) {
	std::erase_if (shape.points, [&ids] (const auto& point) { return !ids.contains (point.first); });
    }
}

void dropShapes (Motion& motion) {
    motion.shapes.clear ();
    motion.expressions.clear ();

    for (Clip& clip : motion.clips) {
	clip.expressions.clear ();
    }
}

void removeShape (Motion& motion, size_t shape) {
    if (shape >= motion.shapes.size ()) {
	return;
    }

    for (Expression& expression : motion.expressions) {
	for (auto& [value, weights] : expression.cells) {
	    weights.erase (motion.shapes[shape].id);
	}
    }

    motion.shapes.erase (motion.shapes.begin () + static_cast<std::ptrdiff_t> (shape));
}

void removeExpression (Motion& motion, size_t expression) {
    if (expression >= motion.expressions.size ()) {
	return;
    }

    for (Clip& clip : motion.clips) {
	clip.expressions.erase (motion.expressions[expression].id);
    }

    motion.expressions.erase (motion.expressions.begin () + static_cast<std::ptrdiff_t> (expression));
}

int freeId (const std::vector<Shape>& shapes) { return nextId (shapes); }

int freeId (const std::vector<Expression>& expressions) { return nextId (expressions); }

void setRange (Expression& expression, int low, int high) {
    const auto plain = [&expression] { return expression.low == 0 && expression.high == 1; };
    const bool was = plain ();

    if (const auto rest = expression.cells.find (0); was && rest != expression.cells.end ()) {
	auto weights = rest->second;

	expression.cells[1].merge (weights);
    }

    expression.low = std::min (low, 0);
    expression.high = std::max (high, 1);

    if (was || plain ()) {
	expression.cells.erase (0);
    }
}

JointPose poseAt (const Clip& clip, int joint, double frame) {
    JointPose pose = AT_REST;

    if (const auto found = clip.joints.find (joint); found != clip.joints.end ()) {
	for (size_t channel = 0; channel < CHANNELS; channel++) {
	    pose[channel] = valueAt (found->second[channel], frame, AT_REST[channel], clip.clock ());
	}
    }

    return pose;
}

void keyPose (Clip& clip, const Pose& pose, int frame) {
    for (const auto& [joint, values] : pose.joints) {
	for (size_t channel = 0; channel < CHANNELS; channel++) {
	    Track& track = clip.joints[joint][channel];

	    // a channel that nothing moves stays without keys
	    if (!track.empty () || values[channel] != AT_REST[channel]) {
		setKey (track, frame, values[channel], clip.clock (), channel == DrawOrder);
	    }
	}
    }
}

Pose poseOf (const Clip& clip, double frame, size_t joints) {
    Pose pose;

    for (int joint = 0; joint < static_cast<int> (joints); joint++) {
	pose.joints[joint] = poseAt (clip, joint, frame);
    }

    return pose;
}

std::map<int, double> weightsAt (const Expression& expression, double value) {
    std::map<int, double> weights;
    const auto below = static_cast<int> (std::floor (value)), above = static_cast<int> (std::ceil (value));
    // like the compiler: the fraction of a value below 0 is negative
    const double part = std::fmod (value, 1.0);

    for (const auto& [cell, shapes] : expression.cells) {
	const double shows = cell == below ? 1.0 - part : cell == above ? part : 0.0;

	for (const auto& [shape, weight] : shapes) {
	    weights[shape] = std::max (weights[shape], shows * std::min (weight, 1.0));
	}
    }

    return weights;
}

std::map<int, double> weightsAt (const Motion& motion, const Clip& clip, double frame) {
    std::map<int, double> weights;

    for (const Expression& expression : motion.expressions) {
	if (const auto track = clip.expressions.find (expression.id); track != clip.expressions.end ()) {
	    for (const auto& [shape, weight] :
		 weightsAt (expression, valueAt (track->second, frame, 0.0, clip.clock ()))) {
		weights[shape] = std::max (weights[shape], weight);
	    }
	}
    }

    return weights;
}

std::vector<std::array<float, 2>>
shapedPoints (const PuppetMesh::Mesh& mesh, const std::vector<Shape>& shapes, const std::map<int, double>& weights) {
    std::vector<std::array<float, 2>> points = mesh.points;

    for (const Shape& shape : shapes) {
	const auto weight = weights.find (shape.id);

	if (weight == weights.end () || weight->second <= 0.0) {
	    continue;
	}

	for (size_t i = 0; i < points.size (); i++) {
	    if (const auto moved = shape.points.find (mesh.ids[i]); moved != shape.points.end ()) {
		points[i][0] += moved->second.offset[0] * static_cast<float> (weight->second);
		points[i][1] += moved->second.offset[1] * static_cast<float> (weight->second);
	    }
	}
    }

    return points;
}

Influences influencesOf (const json& samples) {
    Influences influences;

    if (!samples.is_array ()) {
	return influences;
    }

    for (const json& sample : samples) {
	std::istringstream bones (stringField (sample, "indices")), weights (stringField (sample, "weights"));
	auto& own = influences.emplace_back ();
	size_t bone = 0;
	float weight = 0.0f;

	while (bones >> bone && weights >> weight) {
	    own.emplace_back (bone, weight);
	}
    }

    return influences;
}

Skinned posed (
    const Skeleton& skeleton, const Pose& pose, const std::vector<std::array<float, 2>>& points,
    const Influences& influences
) {
    const size_t count = skeleton.joints.size ();
    std::vector<glm::mat3> rest (count), world (count), skin (count);
    Skinned result;

    for (size_t i = 0; i < count; i++) {
	const int parent = i < skeleton.parents.size () ? skeleton.parents[i] : -1;
	const bool under = parent >= 0 && static_cast<size_t> (parent) < i;
	const auto found = pose.joints.find (static_cast<int> (i));
	const JointPose& moved = found != pose.joints.end () ? found->second : AT_REST;

	rest[i] = placed (
	    skeleton.joints[i].first, skeleton.joints[i].second, i < skeleton.turns.size () ? skeleton.turns[i] : 0.0,
	    1.0, 1.0
	);

	glm::mat3 local = under ? glm::inverse (rest[static_cast<size_t> (parent)]) * rest[i] : rest[i];

	local[2][0] += static_cast<float> (moved[MoveX]);
	local[2][1] += static_cast<float> (moved[MoveY]);
	local = local * placed (0.0, 0.0, moved[Turn], moved[ScaleX], moved[ScaleY]);
	world[i] = under ? world[static_cast<size_t> (parent)] * local : local;
	skin[i] = world[i] * glm::inverse (rest[i]);
	result.joints.emplace_back (world[i][2][0], world[i][2][1]);
    }

    for (size_t i = 0; i < points.size (); i++) {
	const glm::vec3 at (points[i][0], points[i][1], 1.0f);
	glm::vec3 sum (0.0f);

	if (i < influences.size ()) {
	    for (const auto& [bone, weight] : influences[i]) {
		if (bone < count) {
		    sum += skin[bone] * at * weight;
		}
	    }
	}

	result.points.push_back (sum.z > 0.001f ? std::array<float, 2> { sum.x / sum.z, sum.y / sum.z } : points[i]);
    }

    return result;
}

namespace {
    // the angle of every bone at rest against its parent, in radians
    std::vector<double> restTurns (const json& puppet) {
	const json bones = listField (puppet, "bones");
	std::vector<double> turns;

	for (const json& bone : bones) {
	    std::istringstream angles (stringField (bone, "angles"));
	    double x = 0.0, y = 0.0, z = 0.0;

	    angles.imbue (std::locale::classic ());
	    angles >> x >> y >> z;
	    turns.push_back (z);
	}

	std::vector<double> own = turns;

	for (size_t i = 0; i < own.size (); i++) {
	    if (const int parent = intField (bones[i], "parent", -1);
		parent >= 0 && static_cast<size_t> (parent) < turns.size ()) {
		own[i] -= turns[static_cast<size_t> (parent)];
	    }
	}

	return own;
    }

    // a pose of the original's file has for every bone the matrix from its place at rest to where it is now, both seen
    // from the parent
    json poseNode (const Pose& pose, int id, const std::vector<double>& rest) {
	json bones = json::array ();

	for (size_t i = 0; i < rest.size (); i++) {
	    const auto found = pose.joints.find (static_cast<int> (i));
	    const JointPose& joint = found != pose.joints.end () ? found->second : AT_REST;
	    const glm::mat3 turned = placed (0.0, 0.0, joint[Turn], joint[ScaleX], joint[ScaleY]);
	    const double c = std::cos (rest[i]), s = std::sin (rest[i]);
	    const std::array<double, 16> matrix { turned[0][0],
						  turned[0][1],
						  0.0,
						  0.0,
						  turned[1][0],
						  turned[1][1],
						  0.0,
						  0.0,
						  0.0,
						  0.0,
						  1.0,
						  0.0,
						  c * joint[MoveX] + s * joint[MoveY],
						  c * joint[MoveY] - s * joint[MoveX],
						  0.0,
						  1.0 };
	    std::ostringstream text;

	    text.imbue (std::locale::classic ());

	    for (size_t k = 0; k < matrix.size (); k++) {
		text << (k > 0 ? " " : "") << static_cast<float> (matrix[k]) + 0.0f;
	    }

	    bones.push_back ({ { "id", i }, { "alpha", joint[Opacity] }, { "transform", text.str () } });
	}

	json node { { "id", id }, { "name", pose.name }, { "bones", std::move (bones) } };

	if (!pose.controllers.empty ()) {
	    node["controllers"] = pose.controllers;
	}

	return node;
    }

    Pose poseFrom (const json& node, const std::vector<double>& rest) {
	Pose pose { .name = stringField (node, "name"), .joints = {}, .controllers = listField (node, "controllers") };

	for (const json& bone : listField (node, "bones")) {
	    const int id = intField (bone, "id", -1);
	    std::istringstream text (stringField (bone, "transform"));
	    std::array<double, 16> matrix {};
	    bool whole = true;

	    text.imbue (std::locale::classic ());

	    for (double& value : matrix) {
		whole = whole && static_cast<bool> (text >> value);
	    }

	    const double scale = std::hypot (matrix[0], matrix[1]);

	    if (!whole || id < 0 || static_cast<size_t> (id) >= rest.size () || !(scale > 0.0)) {
		continue;
	    }

	    const double c = std::cos (rest[static_cast<size_t> (id)]), s = std::sin (rest[static_cast<size_t> (id)]);
	    JointPose& joint = pose.joints[id] = AT_REST;

	    joint[MoveX] = c * matrix[12] - s * matrix[13];
	    joint[MoveY] = s * matrix[12] + c * matrix[13];
	    joint[Turn] = std::atan2 (matrix[1], matrix[0]) * 180.0 / std::numbers::pi;
	    joint[ScaleX] = scale;
	    joint[ScaleY] = (matrix[0] * matrix[5] - matrix[1] * matrix[4]) / scale;
	    joint[Opacity] = numberField<double> (bone, "alpha", 1.0);
	}

	return pose;
    }
}

void addTo (json& source, const Motion& motion) {
    json& puppet = source["puppet"];
    const bool meshed = puppet.contains ("vertices");

    if (meshed && !motion.shapes.empty ()) {
	puppet["blendshapes"] = json::array ();
	puppet["expressions"] = json::array ();

	for (const Shape& shape : motion.shapes) {
	    puppet["blendshapes"].push_back (shapeNode (shape));
	}

	for (const Expression& expression : motion.expressions) {
	    puppet["expressions"].push_back (expressionNode (expression));
	}
    }

    if (!motion.poses.empty ()) {
	const std::vector<double> rest = restTurns (puppet);

	source["poses"] = json::array ();

	for (const Pose& pose : motion.poses) {
	    source["poses"].push_back (poseNode (pose, static_cast<int> (source["poses"].size ()) + 1, rest));
	}
    }

    int highest = 0;

    for (const json& clip : listField (source, "animations")) {
	highest = std::max (highest, intField (clip, "id", 0));
    }

    for (const Clip& clip : motion.clips) {
	highest = std::max (highest, clip.id);
    }

    for (const Clip& clip : motion.clips) {
	json bones = json::array (), channels = json::array ();
	json& list = source["animations"];

	for (const auto& [joint, tracks] : clip.joints) {
	    if (std::ranges::any_of (tracks, [] (const Track& track) { return !track.empty (); })) {
		bones.push_back (boneTrack (joint, tracks));

		if (clip.disabled.contains (joint)) {
		    bones.back ()["enabled"] = false;
		}
	    } else if (clip.disabled.contains (joint)) {
		bones.push_back ({ { "id", joint }, { "enabled", false } });
	    }
	}

	for (const int joint : clip.disabled) {
	    if (!clip.joints.contains (joint)) {
		bones.push_back ({ { "id", joint }, { "enabled", false } });
	    }
	}

	for (const auto& [expression, track] : clip.expressions) {
	    if (meshed && !track.empty ()) {
		channels.push_back ({ { "id", expression }, { "animation", keysOf (track) } });
	    }
	}

	if (!list.is_array ()) {
	    list = json::array ();
	}

	for (const json& more : listField (clip.other, "bones")) {
	    const int joint = intField (more, "id", -1);
	    const auto same = std::ranges::find (bones, joint, [] (const json& bone) { return intField (bone, "id"); });

	    if (joint < 0) {
		continue;
	    }

	    if (same != bones.end ()) {
		same->merge_patch (more);
	    } else {
		bones.push_back (more);
	    }
	}

	json made = clip.other;

	made.update (
	    { { "id", clip.id > 0 ? clip.id : ++highest },
	      { "name", clip.name },
	      { "mode", clip.mode },
	      { "fps", clip.fps },
	      { "length", clip.length },
	      { "wraploop", clip.wrapLoop },
	      { "smoothing", clip.smoothing },
	      { "stiffness", clip.stiffness },
	      { "bones", std::move (bones) },
	      { "expressionchannels", std::move (channels) } }
	);

	for (const auto& [ends, track] : clip.rules) {
	    if (!track.empty ()) {
		made["blendrules"].push_back (
		    { { "id", ends.first }, { "target", ends.second }, { "animation", keysOf (track) } }
		);
	    }
	}

	list.push_back (std::move (made));
    }
}

namespace {
    Shape shapeFrom (const json& node) {
	Shape shape;

	shape.id = intField (node, "id", 0);
	shape.name = stringField (node, "name");
	shape.scriptAccess = boolField (node, "scriptaccess");

	for (const json& vertex : listField (node, "vertices")) {
	    std::istringstream offset (stringField (vertex, "offset"));
	    Shape::Moved moved;

	    offset.imbue (std::locale::classic ());
	    offset >> moved.offset[0] >> moved.offset[1];
	    moved.alpha = numberField<float> (vertex, "alpha", 1.0f);
	    shape.points[intField (vertex, "id", 0)] = moved;
	}

	const json settings = at (node, "settings");

	if (hasString (settings, "modifierbone")) {
	    shape.joint = static_cast<int> (std::strtol (stringField (settings, "modifierbone").c_str (), nullptr, 10));
	    shape.alongAxis = stringField (settings, "modifiermode") == "axis";
	    shape.fadeStart = numberField<double> (settings, "modifierstartdistance", shape.fadeStart);
	    shape.fadeEnd = numberField<double> (settings, "modifierenddistance", shape.fadeEnd);
	}

	return shape;
    }

    Expression expressionFrom (const json& node) {
	Expression expression;

	expression.id = intField (node, "id", 0);
	expression.name = stringField (node, "name");
	expression.low = static_cast<int> (numberField<double> (node, "xmin", 0.0));
	expression.high = std::max (expression.low + 1, static_cast<int> (numberField<double> (node, "xmax", 1.0)));

	for (const json& cell : listField (node, "blendshapematrix")) {
	    auto& weights = expression.cells[static_cast<int> (numberField<double> (cell, "x", 0.0))];

	    eachNumbered (at (cell, "blendshapes"), [&weights] (int shape, const json& weight) {
		if (weight.is_number ()) {
		    weights[shape] = weight.get<double> ();
		}
	    });
	}

	return expression;
    }

    // turns out of the picture's plane and the depth have no channel of their own here
    json restOf (const json& bone) {
	json rest = json::object ();

	for (const auto& [name, component] : { std::pair { "origin", "c2" }, std::pair { "angles", "c0" },
					       std::pair { "angles", "c1" }, std::pair { "scale", "c2" } }) {
	    if (const json keys = at (at (bone, name), component); keys.is_array () && !keys.empty ()) {
		rest[name][component] = keys;
	    }
	}

	return rest;
    }

    // the compiler drops keys before frame 0 and those that are not after the one before them
    Track trackFrom (const json& keys, double factor = 1.0) {
	json counted = json::array ();
	int last = -1;

	for (const json& key : keys) {
	    if (!hasNumber (key, "frame") || !hasNumber (key, "value")) {
		continue;
	    }

	    if (const auto frame = static_cast<int> (key["frame"].get<double> ()); frame > last) {
		counted.push_back (key);
		last = frame;
	    }
	}

	return trackOf (counted, factor);
    }

    std::array<Track, CHANNELS> tracksFrom (const json& bone) {
	std::array<Track, CHANNELS> tracks;

	tracks[MoveX] = trackFrom (at (at (bone, "origin"), "c0"));
	tracks[MoveY] = trackFrom (at (at (bone, "origin"), "c1"));
	tracks[Turn] = trackFrom (at (at (bone, "angles"), "c2"), 180.0 / std::numbers::pi);
	tracks[ScaleX] = trackFrom (at (at (bone, "scale"), "c0"));
	tracks[ScaleY] = trackFrom (at (at (bone, "scale"), "c1"));
	tracks[Opacity] = trackFrom (at (bone, "alpha"));
	tracks[DrawOrder] = trackFrom (at (bone, "priorityoffset"));

	return tracks;
    }

    Clip clipFrom (const json& node) {
	Clip clip = readClip (
	    { { "id", intField (node, "id", 0) },
	      { "name", stringField (node, "name") },
	      { "mode", stringField (node, "mode") },
	      { "fps", numberField<double> (node, "fps", 30.0) },
	      { "length", intField (node, "length", 1) },
	      { "wraploop", boolField (node, "wraploop") },
	      { "smoothing", numberField<double> (node, "smoothing", 0.0) },
	      { "stiffness", numberField<double> (node, "stiffness", 1.0) } }
	);

	for (const json& bone : listField (node, "bones")) {
	    const int joint = intField (bone, "id", 0);

	    // the first track of a bone is the one that counts
	    if (clip.joints.contains (joint)) {
		continue;
	    }

	    if (json rest = restOf (bone); !rest.empty ()) {
		rest["id"] = joint;
		clip.other["bones"].push_back (std::move (rest));
	    }

	    clip.joints[joint] = tracksFrom (bone);

	    if (!boolField (bone, "enabled", true)) {
		clip.disabled.insert (joint);
	    }
	}

	for (const json& channel : listField (node, "expressionchannels")) {
	    clip.expressions[intField (channel, "id", 0)] = trackFrom (at (channel, "animation"));
	}

	for (const json& rule : listField (node, "blendrules")) {
	    clip.rules[{ intField (rule, "id", 0), intField (rule, "target", 0) }] = trackFrom (at (rule, "animation"));
	}

	for (const char* key : { "events", "controllers", "texturechannels" }) {
	    if (!listField (node, key).empty ()) {
		clip.other[key] = node[key];
	    }
	}

	return clip;
    }
}

Motion from (const json& source) {
    Motion motion;
    const json puppet = at (source, "puppet");

    motion.shapes = readList<Shape> (at (puppet, "blendshapes"), shapeFrom);
    motion.expressions = readList<Expression> (at (puppet, "expressions"), expressionFrom);
    motion.clips = readList<Clip> (at (source, "animations"), clipFrom);

    const std::vector<double> rest = restTurns (puppet);

    motion.poses = readList<Pose> (at (source, "poses"), [&rest] (const json& node) { return poseFrom (node, rest); });

    return motion;
}
}
