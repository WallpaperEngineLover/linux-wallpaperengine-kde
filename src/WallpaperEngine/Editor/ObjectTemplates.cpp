#include "ObjectTemplates.h"
#include "AssetJson.h"
#include "ScriptNumber.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace WallpaperEngine::Editor::ObjectTemplates {
using nlohmann::json;

json key (int frame, double value) {
    return json { { "frame", frame },
		  { "value", value },
		  { "back", { { "enabled", false }, { "x", 0 }, { "y", 0 } } },
		  { "front", { { "enabled", false }, { "x", 0 }, { "y", 0 } } },
		  { "step", false } };
}

// -nan(ind) is the indefinite nan an invalid operation makes
std::string compactNumber (float value) {
    auto bits = std::bit_cast<uint32_t> (value);
    const bool negative = (bits >> 31) != 0;
    std::string text = negative ? "-" : "";

    bits &= 0x7FFFFFFFu;

    if ((bits & 0x7F800000u) == 0x7F800000u) {
	const uint32_t mantissa = bits & 0x7FFFFFu;

	if (mantissa == 0) {
	    return text + "inf";
	}

	return text
	    + (negative && mantissa == 0x400000u ? "nan(ind)" : ((bits & 0x400000u) != 0 ? "nan" : "nan(snan)"));
    }

    char digits[64];
    const auto written
	= std::to_chars (digits, digits + sizeof (digits), std::bit_cast<float> (bits), std::chars_format::fixed, 6);

    text.append (digits, written.ptr);

    while (text.size () > 1 && text.back () == '0') {
	text.pop_back ();
    }

    if (text.size () > 1 && text.back () == '.') {
	text.pop_back ();
    }

    return text == "-0" ? std::string ("0") : text;
}

std::string compactVector3 (float x, float y, float z) {
    return compactNumber (x) + " " + compactNumber (y) + " " + compactNumber (z);
}

std::string compactVector2 (float x, float y) { return compactNumber (x) + " " + compactNumber (y); }

std::string vector2 (float x, float y) {
    char text[64];

    std::snprintf (text, sizeof (text), "%.5f %.5f", x, y);

    return text;
}

std::string vector3 (float x, float y, float z) {
    char text[96];

    std::snprintf (text, sizeof (text), "%.5f %.5f %.5f", x, y, z);

    return text;
}

json changeLightType (const json& object, const std::string& type, int sceneWidth, bool perspective) {
    const json fresh = light (type, 0, 0, 0, sceneWidth, perspective);
    static const char* const OWN[] = { "innercone",        "outercone",        "controlpoint", "cascadedistance0",
				       "cascadedistance1", "cascadedistance2", "usecookie" };
    json out = object;

    for (const char* key : OWN) {
	out.erase (key);
    }

    out["light"] = type;

    // a tube has no shadows and no volumetrics
    if (type == "ltube") {
	out["castshadow"] = false;
	out.erase ("castvolumetrics");
    }

    // only a spot light projects a texture
    if (const auto cookie = object.find ("usecookie"); cookie != object.end () && type == "lspot") {
	out["usecookie"] = *cookie;
    }

    for (const char* key : OWN) {
	if (const auto own = fresh.find (key); own != fresh.end ()) {
	    out[key] = *own;
	}
    }

    return out;
}

json solidLayer (const std::string& name, float width, float height, float x, float y, const std::string& color) {
    // what the 2.8.42 editor writes for a new one: `disablepropagation`, and the colour only when it is not white
    json object = { { "disablepropagation", false },
		    { "image", "models/util/solidlayer.json" },
		    { "name", name },
		    { "origin", vector3 (x, y, 0.0f) },
		    { "size", vector2 (width, height) } };

    if (color != "1.00000 1.00000 1.00000") {
	object["color"] = color;
    }

    return object;
}

json compositionLayer (const std::string& kind, const std::string& name, float width, float height, float x, float y) {
    if (kind != "composelayer" && kind != "projectlayer" && kind != "fullscreenlayer") {
	throw std::runtime_error (
	    "composition layer '" + kind + "' is not composelayer, projectlayer or fullscreenlayer"
	);
    }

    json object = { { "image", "models/util/" + kind + ".json" }, { "name", name } };

    if (kind == "composelayer") {
	object["origin"] = vector3 (x, y, 0.0f);
	object["size"] = vector2 (width, height);
    } else {
	object["castshadow"] = false;
	object["parallaxDepth"] = "0.00000 0.00000";

	if (kind == "projectlayer") {
	    object["origin"] = vector3 (x, y, 0.0f);
	    object["size"] = vector2 (width, height);
	}
    }

    return object;
}

json transformLayer (const std::string& name, float x, float y) {
    return { { "angles", "0.00000 0.00000 0.00000" },
	     { "name", name },
	     { "origin", vector3 (x, y, 0.0f) },
	     { "scale", "1.00000 1.00000 1.00000" } };
}

std::array<float, 3> placeInView (const std::array<float, 3>& eye, const std::array<float, 3>& centre) {
    std::array<float, 3> way { centre[0] - eye[0], centre[1] - eye[1], centre[2] - eye[2] };
    const float length = std::sqrt (way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);

    if (!(length > 0.0f)) {
	return centre;
    }

    for (float& part : way) {
	part /= length;
    }

    const bool meets = (way[1] < -0.01f && eye[1] > 0.1f) || (way[1] > 0.01f && eye[1] < -0.1f);
    const float distance = meets ? std::min (10.0f, std::abs (eye[1] / way[1])) : 10.0f;

    return { eye[0] + way[0] * distance, eye[1] + way[1] * distance, eye[2] + way[2] * distance };
}

float autoScale (float height, float target) {
    if (height > target * 0.9f) {
	return target * 0.9f / height;
    }

    return height > 0.0f && height < target * 0.2f ? target * 0.2f / height : 1.0f;
}

std::string autoScaleVector (float height) {
    const float scale = autoScale (height, 3.0f);

    return compactVector3 (scale, scale, scale);
}

json light (const std::string& type, float x, float y, float z, int sceneWidth, bool perspective) {
    if (type != "lpoint" && type != "lspot" && type != "ldirectional" && type != "ltube") {
	throw std::runtime_error ("light type '" + type + "' is not lpoint, lspot, ltube or ldirectional");
    }

    if (perspective) {
	// a light in a 3D scene as the 2.8.42 editor saves it (Windows VM, 2026-11-26, a point light switched to each
	// kind in the Properties): the same keys for every kind (radius 5, intensity 5, falloff 2, no shadow), the
	// origin left out at zero, and the kind's own: the spot's cones, the tube's `controlpoint`, the directional's
	// cascades 3, 10, 100. A point light has no cascades
	json object = { { "castshadow", false },
			{ "color", "1.00000 1.00000 1.00000" },
			{ "density", 2.0 },
			{ "disablepropagation", false },
			{ "exponent", 2.0 },
			{ "intensity", 5.0 },
			{ "light", type },
			{ "name", "" },
			{ "parallaxDepth", "0.00000 0.00000" },
			{ "radius", 5.0 },
			{ "solid", true },
			{ "volumetricsexponent", 1.0 } };

	if (x != 0.0f || y != 0.0f || z != 0.0f) {
	    object["origin"] = vector3 (x, y, z);
	}

	if (type == "lspot") {
	    object["innercone"] = 20.0;
	    object["outercone"] = 30.0;
	} else if (type == "ltube") {
	    object["controlpoint"] = "2.00000 0.00000 0.00000";
	} else if (type == "ldirectional") {
	    object["cascadedistance0"] = 3.0;
	    object["cascadedistance1"] = 10.0;
	    object["cascadedistance2"] = 100.0;
	}

	return object;
    }

    if (type == "ltube") {
	throw std::runtime_error ("a tube light needs a 3D scene");
    }

    // a point light as the 2.8.42 editor adds it to a 2D scene (checked on the editor): radius 500, intensity 10 (in a
    // 3D scene the Properties pane showed radius 5 and intensity 5, falloff 2; the other keys of a 3D light were not
    // read), no shadow, the shadow cascades at 0.3, 0.6 and 1.1 times the scene's width rounded down to hundreds; the
    // other kinds keep the keys of the library's smallest ones
    const auto hundreds = [sceneWidth] (double factor) { return std::floor (sceneWidth * factor / 100.0) * 100.0; };
    json object = { { "castshadow", false },
		    { "color", "1.00000 1.00000 1.00000" },
		    { "density", 2.0 },
		    { "disablepropagation", false },
		    { "exponent", 2.0 },
		    { "intensity", 10.0 },
		    { "light", type },
		    { "name", "" },
		    { "origin", vector3 (x, y, z) },
		    { "parallaxDepth", "0.00000 0.00000" },
		    { "radius", 500.0 },
		    { "solid", true },
		    { "volumetricsexponent", 1.0 } };

    if (type == "lpoint") {
	object["cascadedistance0"] = hundreds (0.3);
	object["cascadedistance1"] = hundreds (0.6);
	object["cascadedistance2"] = hundreds (1.1);
    } else if (type == "lspot") {
	object["angles"] = "0.00000 0.00000 0.00000";
	object["innercone"] = 26.66;
	object["outercone"] = 63.18;
	object["density"] = 10.0;
	object["exponent"] = 0.1;
	object["volumetricsexponent"] = 4.0;
	object["intensity"] = 4.0;
	object["radius"] = 30.0;
	object["castshadow"] = true;
    } else if (type == "ldirectional") {
	object["angles"] = "0.00000 0.00000 0.00000";
	object["cascadedistance0"] = 16.0;
	object["cascadedistance1"] = 48.0;
	object["cascadedistance2"] = 196.0;
	object["radius"] = 5.0;
	object["intensity"] = 4.0;
	object["castshadow"] = true;
    }

    return object;
}

json sound (const std::string& name, const std::vector<std::string>& files, const std::string& playbackMode) {
    return { { "maxtime", 5.0 },
	     { "mintime", 1.0 },
	     { "muteineditor", false },
	     { "name", name },
	     { "playbackmode", playbackMode },
	     { "sound", files },
	     { "startsilent", false },
	     { "volume", 1.0 } };
}

json text (const std::string& text, float x, float y) {
    return { { "disablepropagation", false },
	     { "font", "systemfont_arial" },
	     { "horizontalalign", "center" },
	     { "limitrows", false },
	     { "limituseellipsis", false },
	     { "limitwidth", false },
	     { "maxrows", 1 },
	     { "maxwidth", 500.0 },
	     { "name", "" },
	     { "origin", vector3 (x, y, 0.0f) },
	     { "padding", "32.00000 32.00000" },
	     { "pointsize", 32.0 },
	     { "size", "615.00000 153.00000" },
	     { "spacing", "0.00000 0.00000" },
	     { "text", text },
	     { "verticalalign", "center" } };
}

json particleSystem (const std::string& name, float x, float y) {
    // as the 2.8.42 editor writes a new particle layer
    return { { "disablepropagation", false },
	     { "name", name },
	     { "origin", vector3 (x, y, 0.0f) },
	     { "particle", "particles/" + name + ".json" },
	     { "solid", true } };
}

json animationLayer (int id, int64_t animation, const std::string& name) {
    return { { "additive", false }, { "animation", animation }, { "blend", 1.0 }, { "blendin", false },
	     { "blendout", false }, { "blendtime", 0.5 },       { "id", id },     { "name", name },
	     { "rate", 1.0 },       { "visible", true } };
}

json swayPuppet (int height, int subdivision, double swayRadians) {
    const std::string bottom = vector3 (0.0f, -static_cast<float> (height) / 2.0f, 0.0f);
    json bones = json::array ();
    json weights = json::array ();

    bones.push_back (
	{ { "name", "base" },
	  { "id", 0 },
	  { "origin", bottom },
	  { "angles", "0.00000 0.00000 0.00000" },
	  { "parent", -1 } }
    );
    bones.push_back (
	{ { "name", "tip" },
	  { "id", 1 },
	  { "origin", bottom },
	  { "angles", "0.00000 0.00000 0.00000" },
	  { "parent", 0 } }
    );

    // five samples up the middle of the picture: the nearest one decides a vertex's weights
    for (int i = 0; i < 5; i++) {
	const float t = static_cast<float> (i) / 4.0f;
	const float y = -static_cast<float> (height) / 2.0f + t * static_cast<float> (height);
	char tip[32];
	char base[32];

	std::snprintf (tip, sizeof (tip), "%.5f", t);
	std::snprintf (base, sizeof (base), "%.5f", 1.0f - t);
	weights.push_back (
	    { { "indices", "0 1 0 0" },
	      { "localpos", vector3 (0.0f, y, 0.0f) },
	      { "weights", std::string (base) + " " + tip + " 0.00000 0.00000" } }
	);
    }

    json source = { { "version", "PUED0003" },
		    { "puppet",
		      { { "bones", bones },
			{ "subdivision", std::clamp (subdivision, 0, 4) },
			{ "holes", false },
			{ "weights", weights } } },
		    { "skinning", true } };

    if (swayRadians > 0.0) {

	source["animations"] = json::array (
	    { { { "id", 1 },
		{ "name", "Sway" },
		{ "mode", "loop" },
		{ "fps", 30 },
		{ "length", 120 },
		{ "wraploop", true },
		{ "bones",
		  json::array (
		      { { { "id", 1 },
			  { "angles",
			    { { "c2",
				json::array (
				    { key (0, 0.0), key (30, swayRadians), key (60, 0.0), key (90, -swayRadians),
				      key (120, 0.0) }
				) } } } } }
		  ) } } }
	);
    }

    return source;
}

json chainPuppet (
    const std::vector<std::pair<float, float>>& joints, int subdivision, double swayRadians, int delayFrames
) {
    std::vector<int> parents (joints.size ());

    for (size_t i = 0; i < parents.size (); i++) {
	parents[i] = static_cast<int> (i) - 1;
    }

    return skeletonPuppet (joints, parents, subdivision, swayRadians, delayFrames);
}

json skeletonPuppet (
    const std::vector<std::pair<float, float>>& joints, const std::vector<int>& parents, int subdivision,
    double swayRadians, int delayFrames, const std::vector<json>& constraints, const std::vector<json>& blendRules,
    const std::vector<std::string>& names, const std::vector<std::array<double, 3>>& anglesDegrees
) {
    if (joints.size () < 2 || parents.size () != joints.size () || parents[0] != -1) {
	throw std::runtime_error ("a skeleton needs at least two joints, a root and a parent for each of the others");
    }

    std::vector<int> depth (joints.size (), 0);

    for (size_t i = 1; i < joints.size (); i++) {
	if (parents[i] >= static_cast<int> (i)) {
	    throw std::runtime_error ("a joint's parent has to come before it in the list");
	}

	depth[i] = parents[i] < 0 ? 0 : depth[static_cast<size_t> (parents[i])] + 1;
    }

    json bones = json::array ();

    for (size_t i = 0; i < joints.size (); i++) {
	// the bone panel's angles are degrees, the file keeps radians (a real save: 20, 10, 30 -> "0.34907 0.17453
	// 0.52360")
	const std::array<double, 3> turn
	    = i < anglesDegrees.size () ? anglesDegrees[i] : std::array<double, 3> { 0.0, 0.0, 0.0 };
	const std::string angles = i < anglesDegrees.size ()
	    ? vector3 (
		  static_cast<float> (turn[0] * std::numbers::pi / 180.0),
		  static_cast<float> (turn[1] * std::numbers::pi / 180.0),
		  static_cast<float> (turn[2] * std::numbers::pi / 180.0)
	      )
	    : std::string ("0.00000 0.00000 0.00000");

	bones.push_back (
	    { { "name",
		i < names.size () && !names[i].empty () ? names[i]
		    : i == 0                            ? std::string ("base")
							: "bone " + std::to_string (i) },
	      { "id", static_cast<int> (i) },
	      { "origin", vector3 (joints[i].first, joints[i].second, 0.0f) },
	      { "angles", angles },
	      { "parent", parents[i] },
	      // the original's editor gives every bone a constraints object, empty without any
	      { "constraints", json::object () } }
	);
    }

    for (size_t i = 0; i < constraints.size () && i < joints.size (); i++) {
	if (constraints[i].is_object () && !constraints[i].empty ()) {
	    bones[i]["constraints"] = constraints[i];
	}
    }

    for (size_t i = 0; i < blendRules.size () && i < joints.size (); i++) {
	if (blendRules[i].is_array () && !blendRules[i].empty ()) {
	    bones[i]["blendrules"] = blendRules[i];
	}
    }

    json source
	= { { "version", "PUED0003" },
	    { "puppet", { { "bones", bones }, { "subdivision", std::clamp (subdivision, 0, 4) }, { "holes", false } } },
	    { "skinning", true } };

    if (swayRadians > 0.0) {
	constexpr int LENGTH = 120;
	const int delay = std::clamp (delayFrames, 0, 12);
	json tracks = json::array ();

	for (size_t i = 1; i < joints.size (); i++) {
	    // the clip loops: a bone's swing starts `delay * i` frames late and wraps round, a frame past the end is
	    // the first one again
	    const int shift = depth[i] * delay % LENGTH;
	    json keys = json::array ();
	    const auto at = [&] (int frame) {
		const int phase = ((frame - shift) % LENGTH + LENGTH) % LENGTH;
		const double turn = phase < 30 ? swayRadians * phase / 30.0
		    : phase < 60               ? swayRadians * (60 - phase) / 30.0
		    : phase < 90               ? -swayRadians * (phase - 60) / 30.0
					       : -swayRadians * (LENGTH - phase) / 30.0;

		return turn;
	    };

	    for (int frame = 0; frame <= LENGTH; frame += 5) {
		keys.push_back (key (frame, at (frame)));
	    }

	    tracks.push_back ({ { "id", static_cast<int> (i) }, { "angles", { { "c2", keys } } } });
	}

	source["animations"] = json::array (
	    { { { "id", 1 },
		{ "name", "Sway" },
		{ "mode", "loop" },
		{ "fps", 30 },
		{ "length", LENGTH },
		{ "wraploop", true },
		{ "bones", tracks } } }
	);
    }

    addIkData (source["puppet"]);

    return source;
}

json blendRulesOf (const std::vector<std::pair<int, std::string>>& targets) {
    json rules = json::array ();

    for (const auto& [bone, mode] : targets) {
	json rule = { { "amin", 0 }, { "amax", 5 }, { "target", std::to_string (bone) } };

	if (!mode.empty ()) {
	    rule["mode"] = mode;
	}

	rules.push_back (rule);
    }

    return rules.empty () ? json () : rules;
}

std::string directionText (double degrees) {
    const double radians = degrees * std::numbers::pi / 180.0;

    return scriptNumber (std::cos (radians)) + " " + scriptNumber (std::sin (-radians)) + " 0";
}

std::string limitText (double degrees) { return "0 0 " + scriptNumber (degrees * std::numbers::pi / 180.0); }

// the window's defaults (`makeDefaultPhysicsConstraintSettings` of the original's UI, as a real editor save writes
// them)
json physicsDefaults (int responsiveness) {
    json out = { { "a", "1 0 0" },
		 { "gd", "6.123233995736766e-17 -1 0" },
		 { "ge", false },
		 { "ik", false },
		 { "ikce", false },
		 { "ikcp", false },
		 { "ikcpn", 1 },
		 { "ikd", 2 },
		 { "ikfe", false },
		 { "ikg", true },
		 { "ikm", "" },
		 { "ikr", true },
		 { "ikrd", 25 },
		 { "ikrmax", 3.1415927 },
		 { "ikrmin", 0 },
		 { "ikse", true },
		 { "la", false },
		 { "lamax", "0 0 3.141592653589793" },
		 { "lamin", "0 0 -3.141592653589793" },
		 { "layout", "simple" },
		 { "lt", false },
		 { "ltmax", 100 },
		 { "m", 20 },
		 { "preset", "none" },
		 { "presetresponsiveness", std::clamp (responsiveness, 0, 100) },
		 { "r", true },
		 { "rax", false },
		 { "ray", false },
		 { "raz", true },
		 { "re", false },
		 { "rf", 20 },
		 { "ri", 30 },
		 { "rs", 200 },
		 { "s", 0 },
		 { "se", false },
		 { "t", false },
		 { "tax", true },
		 { "tay", true },
		 { "taz", true },
		 { "tf", 20 },
		 { "ti", 30 },
		 { "tm", 200 },
		 { "ts", 200 } };

    return out;
}

json physicsConstraints (const std::string& preset, int responsiveness) {
    static const std::map<std::string, json> table = {
	{ "bouncyrotation",
	  { { "se", true },
	    { "re", false },
	    { "ik", false },
	    { "ikce", false },
	    { "ikm", "" },
	    { "rs", 300 },
	    { "la", true } } },
	{ "bouncyposition",
	  { { "se", true },
	    { "re", false },
	    { "ik", false },
	    { "ikce", false },
	    { "ikm", "" },
	    { "r", false },
	    { "t", true },
	    { "ts", 300 } } },
	{ "gravityrotation",
	  { { "se", false },
	    { "re", true },
	    { "ik", false },
	    { "ikce", false },
	    { "ikm", "" },
	    { "ge", true },
	    { "la", true },
	    { "lamin", "0 0 -1.57079632679" },
	    { "lamax", "0 0 1.57079632679" } } },
	{ "gravityposition",
	  { { "se", false },
	    { "re", true },
	    { "ik", false },
	    { "ikce", false },
	    { "ikm", "" },
	    { "r", false },
	    { "t", true },
	    { "ge", true } } },
	{ "dragrotation", { { "se", false }, { "re", true }, { "ik", false }, { "ikce", false }, { "ikm", "" } } },
	{ "dragposition",
	  { { "se", false },
	    { "re", true },
	    { "ik", false },
	    { "ikce", false },
	    { "ikm", "" },
	    { "r", false },
	    { "t", true } } },
	// the IK presets also carry the IK keys of the window's defaults (ikg, ikr, ikse, ... decide the pole
	// controller and the flags the chain gets)
	{ "ik2limbs",
	  { { "se", false },
	    { "re", false },
	    { "ik", true },
	    { "ikce", false },
	    { "ikm", "" },
	    { "ikd", 2 },
	    { "ikg", true },
	    { "ikr", true },
	    { "ikrd", 25 },
	    { "ikse", true },
	    { "ikfe", false },
	    { "m", 20 },
	    { "tf", 20 } } },
	// the rope: what the real window writes for it (mass 600, friction 5, no orientation controller, no rotation
	// when overstretched)
	{ "ikrope4",
	  { { "se", false },
	    { "re", false },
	    { "ik", true },
	    { "ikce", false },
	    { "ikm", "rope" },
	    { "ikd", 4 },
	    { "ge", true },
	    { "ikg", false },
	    { "ikr", false },
	    { "ikrd", 25 },
	    { "ikse", true },
	    { "ikfe", false },
	    { "m", 600 },
	    { "tf", 5 } } },
	{ "ikconstrained",
	  { { "se", false },
	    { "re", false },
	    { "ik", false },
	    { "ikce", true },
	    { "ikm", "" },
	    { "ikrmin", 0 },
	    { "ikrmax", 3.1415927 } } },
    };
    const auto found = table.find (preset);

    if (found == table.end ()) {
	return nullptr;
    }

    // the real window saves the whole settings object, every key of its defaults (checked on five presets of a real
    // editor save, 2026-11-27), the preset's keys on top
    json out = physicsDefaults (responsiveness);

    out["preset"] = preset;

    for (const auto& [key, value] : found->second.items ()) {
	out[key] = value;
    }

    if (!preset.starts_with ("ik")) {
	const int time = static_cast<int> (std::lround (50.0 - 45.0 * std::clamp (responsiveness, 0, 100) / 100.0));

	out[found->second.value ("t", false) ? "tf" : "rf"] = time;
    }

    return out;
}

// the window's default depth when a bone carries none; a stored one is at least 1
int ikDepth (const json& constraints) { return std::max (intField (constraints, "ikd", 2), 1); }

namespace {
    struct IkChain {
	int endBone = -1;
	bool leaf = false;
	std::vector<int> joints;
    };

    struct IkSubbase {
	int bone = -1;
	std::vector<IkChain> chains;
    };

    struct IkSet {
	int bone = -1;
	std::vector<IkSubbase> subbases;
    };

    struct IkController {
	std::string name;
	int bone = 0;
	int type = 0;
	std::array<float, 3> position {};
    };

    std::array<float, 3> boneOrigin (const json& bone) {
	std::array<float, 3> out {};
	const std::string text = bone.value ("origin", std::string ());

	std::sscanf (text.c_str (), "%f %f %f", &out[0], &out[1], &out[2]);

	return out;
    }

    bool constraintFlag (const json& bone, const char* key) {
	const auto found = bone.find ("constraints");

	if (found == bone.end () || !found->is_object ()) {
	    return false;
	}

	const auto value = found->find (key);

	return value != found->end () && value->is_boolean () && value->get<bool> ();
    }

    int limbDepth (const json& bone) {
	const auto found = bone.find ("constraints");

	return found != bone.end () && found->is_object () ? ikDepth (*found) : 2;
    }
}

namespace {
    std::vector<bool>
    markChainBones (const json& bones, const std::vector<int>& parent, const std::vector<bool>& ends) {
	const int count = static_cast<int> (bones.size ());
	std::vector<bool> marked (static_cast<size_t> (count), false);

	for (int i = 0; i < count; i++) {
	    if (!ends[static_cast<size_t> (i)]) {
		continue;
	    }

	    int depth = limbDepth (bones[static_cast<size_t> (i)]);

	    for (int at = i; at != -1 && depth >= 0; at = parent[static_cast<size_t> (at)]) {
		depth--;
		marked[static_cast<size_t> (at)] = true;
	    }
	}

	return marked;
    }

    IkSubbase walkSubbase (int bone, std::map<int, std::vector<int>>& children, std::deque<int>& pending) {
	IkSubbase base;

	base.bone = bone;

	for (const int first : children[base.bone]) {
	    IkChain chain;
	    std::deque<int> walk { first };

	    chain.joints.push_back (base.bone);

	    while (!walk.empty ()) {
		const int at = walk.front ();

		walk.pop_front ();
		chain.joints.push_back (at);

		const auto& below = children[at];

		if (below.size () > 1) {
		    pending.push_back (at);
		    chain.endBone = at;
		} else if (below.empty ()) {
		    chain.leaf = true;
		    chain.endBone = at;
		} else {
		    walk.push_back (below.front ());
		}
	    }

	    base.chains.push_back (std::move (chain));
	}

	return base;
    }

    // the marked bones form trees, every tree is walked breadth first and cut into chains at its branches (an `ikce`
    // limit on a bone outside every chain stays on in the saved file: the real editor keeps it after four visits of the
    // puppet window, whatever WE does to its in-memory copy)
    std::vector<IkSet> buildIkSets (const std::vector<int>& parent, const std::vector<bool>& marked) {
	const int count = static_cast<int> (parent.size ());
	std::vector<IkSet> sets;
	std::vector<bool> visited (static_cast<size_t> (count), false);

	for (int root = 0; root < count; root++) {
	    if (visited[static_cast<size_t> (root)] || !marked[static_cast<size_t> (root)]) {
		continue;
	    }

	    std::map<int, std::vector<int>> children;

	    children[root];
	    visited[static_cast<size_t> (root)] = true;

	    for (int at = root + 1; at < count; at++) {
		if (marked[static_cast<size_t> (at)] && parent[static_cast<size_t> (at)] >= 0
		    && children.count (parent[static_cast<size_t> (at)]) > 0) {
		    children[parent[static_cast<size_t> (at)]].push_back (at);
		    children[at];
		    visited[static_cast<size_t> (at)] = true;
		}
	    }

	    IkSet set;
	    std::deque<int> pending { root };

	    set.bone = root;

	    while (!pending.empty ()) {
		const int bone = pending.front ();

		pending.pop_front ();
		set.subbases.push_back (walkSubbase (bone, children, pending));
	    }

	    sets.push_back (std::move (set));
	}

	return sets;
    }

    // the middle of the chain's reach pushed out by half of it towards the side the second last joint
    // bends to
    IkController poleController (const json& bones, const IkSubbase& base, const IkChain& chain) {
	const auto start = boneOrigin (bones[static_cast<size_t> (base.bone)]);
	const auto bend = boneOrigin (bones[static_cast<size_t> (chain.joints[chain.joints.size () - 2])]);
	const auto end = boneOrigin (bones[static_cast<size_t> (chain.endBone)]);
	const float dx = end[0] - start[0];
	const float dy = end[1] - start[1];
	const float dz = end[2] - start[2];
	const float length = std::sqrt (dx * dx + dy * dy + dz * dz);
	const float bx = bend[0] - start[0];
	const float by = bend[1] - start[1];
	const float bz = bend[2] - start[2];
	const float along = (1.0f / length * dx) * bx + (1.0f / length * dy) * by + (1.0f / length * dz) * bz;
	float sx = bx - (1.0f / length * dx) * along;
	float sy = by - (1.0f / length * dy) * along;
	float sz = bz - (1.0f / length * dz) * along;

	if (std::sqrt (sx * sx + sy * sy + sz * sz) < 0.001f) {
	    sx = -dy;
	    sy = dx;
	    sz = 0.0f;
	}

	const float side = std::sqrt (sx * sx + sy * sy + sz * sz);
	IkController pole;

	pole.name = bones[static_cast<size_t> (chain.endBone)].value ("name", std::string ());
	pole.bone = chain.endBone;
	pole.type = 1;
	pole.position = { dx * 0.5f + start[0] + length * (1.0f / side * sx) * 0.5f,
			  dy * 0.5f + start[1] + length * (1.0f / side * sy) * 0.5f,
			  dz * 0.5f + start[2] + length * (1.0f / side * sz) * 0.5f };

	return pole;
    }

    // a pole controller for a chain of three or more joints: an end bone with `ikg` asks for one, a chain that ends at
    // a branch gets one as soon as any chain's end bone asks; then one controller for
    // the end bone of each `ik` bone
    std::vector<IkController>
    ikControllers (const json& bones, const std::vector<IkSet>& sets, const std::vector<bool>& ends) {
	bool anyGravity = false;

	for (const auto& set : sets) {
	    for (const auto& base : set.subbases) {
		for (const auto& chain : base.chains) {
		    anyGravity = anyGravity || constraintFlag (bones[static_cast<size_t> (chain.endBone)], "ikg");
		}
	    }
	}

	std::vector<IkController> controllers;

	for (const auto& set : sets) {
	    for (const auto& base : set.subbases) {
		for (const auto& chain : base.chains) {
		    if (chain.joints.size () < 3) {
			continue;
		    }

		    const bool asked
			= chain.leaf ? constraintFlag (bones[static_cast<size_t> (chain.endBone)], "ikg") : anyGravity;

		    if (asked) {
			controllers.push_back (poleController (bones, base, chain));
		    }
		}
	    }
	}

	for (size_t i = 0; i < ends.size (); i++) {
	    if (ends[i]) {
		controllers.push_back ({ "", static_cast<int> (i), 0, boneOrigin (bones[i]) });
	    }
	}

	return controllers;
    }

    json ikSetsJson (const std::vector<IkSet>& sets) {
	json iksets = json::array ();

	for (const auto& set : sets) {
	    json subbases = json::array ();

	    for (const auto& base : set.subbases) {
		json chains = json::array ();

		for (const auto& chain : base.chains) {
		    chains.push_back ({ { "endbone", chain.endBone }, { "joints", chain.joints } });
		}

		subbases.push_back ({ { "bone", base.bone }, { "chains", chains } });
	    }

	    iksets.push_back ({ { "bone", set.bone }, { "subbases", subbases } });
	}

	return iksets;
    }

    json controllersJson (const json& bones, const std::vector<IkController>& controllers) {
	json list = json::array ();

	for (const auto& controller : controllers) {
	    // the real editor writes the angles of the bone the controller sits on (a real puppet's bones say "0 -0 0")
	    const json& angleText = bones[static_cast<size_t> (controller.bone)].contains ("angles")
		? bones[static_cast<size_t> (controller.bone)]["angles"]
		: json ();
	    const std::string angles
		= angleText.is_string () ? angleText.get<std::string> () : "0.00000 0.00000 0.00000";

	    list.push_back (
		{ { "id", bones[static_cast<size_t> (controller.bone)].value ("id", controller.bone) },
		  { "name", controller.name },
		  { "type", controller.type },
		  { "origin", vector3 (controller.position[0], controller.position[1], controller.position[2]) },
		  { "angles", angles } }
	    );
	}

	return list;
    }
}

// the editor's chain builder: a bone with `ik` ends a chain `ikd` bones up its parents
void addIkData (json& puppet) {
    if (!puppet.contains ("bones") || !puppet["bones"].is_array ()) {
	return;
    }

    json& bones = puppet["bones"];
    const int count = static_cast<int> (bones.size ());
    std::vector<int> parent (static_cast<size_t> (count), -1);
    std::vector<bool> ends (static_cast<size_t> (count), false);

    for (int i = 0; i < count; i++) {
	const json& bone = bones[static_cast<size_t> (i)];
	const int up = intField (bone, "parent", -1);

	parent[static_cast<size_t> (i)] = up >= 0 && up < count ? up : -1;
	ends[static_cast<size_t> (i)] = constraintFlag (bone, "ik");
    }

    const std::vector<IkSet> sets = buildIkSets (parent, markChainBones (bones, parent, ends));
    const std::vector<IkController> controllers = ikControllers (bones, sets, ends);

    puppet.erase ("iksets");
    puppet.erase ("controllers");

    if (sets.empty ()) {
	return;
    }

    puppet["iksets"] = ikSetsJson (sets);

    if (!controllers.empty ()) {
	puppet["controllers"] = controllersJson (bones, controllers);
    }
}
}
