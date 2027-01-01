#include "ObjectParser.h"
#include "ComboValue.h"
#include "DynamicValueParser.h"
#include "EffectParser.h"
#include "MaterialParser.h"
#include "ModelParser.h"
#include "PathParser.h"

#include "ShaderConstantParser.h"
#include "TextureParser.h"
#include "WallpaperEngine/Data/Builders/ColorBuilder.h"
#include "WallpaperEngine/Data/Builders/UserSettingBuilder.h"
#include "WallpaperEngine/Data/Model/Alignment.h"
#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Maths.h"

#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <map>
#include <sstream>

using namespace WallpaperEngine::Data::Parsers;
using namespace WallpaperEngine::Data::Model;

namespace {
ParticleInstanceOverride defaultInstanceOverride () {
    return ParticleInstanceOverride {
	.enabled = WallpaperEngine::Data::Builders::UserSettingBuilder::fromValue (false),
	.alpha = WallpaperEngine::Data::Builders::UserSettingBuilder::fromValue (1.0f),
	.size = WallpaperEngine::Data::Builders::UserSettingBuilder::fromValue (1.0f),
	.lifetime = WallpaperEngine::Data::Builders::UserSettingBuilder::fromValue (1.0f),
	.rate = WallpaperEngine::Data::Builders::UserSettingBuilder::fromValue (1.0f),
	.speed = WallpaperEngine::Data::Builders::UserSettingBuilder::fromValue (1.0f),
	.count = WallpaperEngine::Data::Builders::UserSettingBuilder::fromValue (1.0f),
	.brightness = WallpaperEngine::Data::Builders::UserSettingBuilder::fromValue (1.0f),
	.color = WallpaperEngine::Data::Builders::UserSettingBuilder::fromValue (1.0f),
	.colorn = WallpaperEngine::Data::Builders::UserSettingBuilder::fromValue (1.0f),
    };
}

std::string stringField (const JSON& it, const char* key, std::string fallback) {
    const auto valueIt = it.find (key);
    if (valueIt != it.end () && valueIt->is_string ()) {
	return valueIt->get<std::string> ();
    }
    return fallback;
}

template <typename Visit> void forEachElement (const JSON& json, const char* key, Visit&& visit) {
    const auto found = json.find (key);

    if (found == json.end () || !found->is_array ()) {
	return;
    }

    for (const auto& element : *found) {
	visit (element);
    }
}

template <typename Number> Number numberField (const JSON& json, const char* key, Number fallback) {
    const auto found = json.find (key);

    return found != json.end () && found->is_number () ? found->get<Number> () : fallback;
}

ParticleRenderer defaultParticleRenderer () {
    return ParticleRenderer {
	.name = "sprite",
	.length = 0.05f,
	.maxLength = 10.0f,
	.minLength = 0.0f,
	.subdivision = 1.0f,
	.segments = 4.0f,
	.uvScale = 1.0f,
	.uvScrolling = false,
	.uvSmoothing = false,
	.fadeAlpha = false,
	.fadeSize = false,
    };
}

glm::vec3 vec3Field (const JSON& it, const char* fieldName, const glm::vec3& defaultValue) {
    const auto fieldIt = it.find (fieldName);
    if (fieldIt == it.end ()) {
	return defaultValue;
    }
    if (fieldIt->is_string ()) {
	return it.optional (fieldName, defaultValue);
    }
    if (fieldIt->is_number ()) {
	float val = fieldIt->get<float> ();
	return { val, val, val };
    }
    if (fieldIt->is_array () && fieldIt->size () >= 3) {
	return { (*fieldIt)[0].get<float> (), (*fieldIt)[1].get<float> (), (*fieldIt)[2].get<float> () };
    }
    return defaultValue;
}

/** For settings whose default depends on the scene (wallpaper64.exe picks 2D or 3D defaults), null if not set */
UserSettingUniquePtr userIfSet (const JSON& it, const std::string& key, const Properties& properties) {
    return it.optional (key).has_value () ? it.user (key, properties) : nullptr;
}

/** wallpaper64.exe reads control point indices unsigned and clamps them to 7 */
int controlPointIndex (const JSON& it, const std::string& key, int fallback) {
    const auto value = it.optional (key);
    if (!value.has_value () || !value->is_number ()) {
	return fallback;
    }
    const auto index = value->get<int64_t> ();
    return index < 0 || index > 7 ? 7 : static_cast<int> (index);
}

/** WE's "x y z" reader: atof, skip to the next space, missing components are 0 */
glm::vec3 parseFloats (const std::string& text) {
    glm::vec3 result (0.0f);
    const char* cursor = text.c_str ();
    for (int i = 0; i < 3; i++) {
	result[i] = static_cast<float> (std::strtod (cursor, nullptr));
	while (*cursor != '\0' && *cursor != ' ') {
	    cursor++;
	}
	while (*cursor == ' ') {
	    cursor++;
	}
    }
    return result;
}

/**
 * A number fills every component, a string is read as up to three numbers split by spaces and the missing ones are
 * 0 (the remap ranges)
 */
glm::vec3 parseRemapRange (const JSON& it, const std::string& key, float fallback) {
    const auto value = it.optional (key);
    if (!value.has_value ()) {
	return glm::vec3 (fallback);
    }
    if (value->is_number ()) {
	return glm::vec3 (value->get<float> ());
    }
    if (!value->is_string ()) {
	return glm::vec3 (fallback);
    }

    return parseFloats (value->get<std::string> ());
}

/** rotationrandom min/max: WE puts a plain number into z only, x and y stay 0 */
UserSettingUniquePtr
rotationBound (const JSON& it, const std::string& key, const Properties& properties, glm::vec3 fallback) {
    if (const auto value = it.optional (key); value.has_value () && value->is_number ()) {
	return WallpaperEngine::Data::Builders::UserSettingBuilder::fromValue<glm::vec3> (
	    glm::vec3 (0.0f, 0.0f, value->get<float> ())
	);
    }
    return it.user (key, properties, fallback);
}

template <typename T, size_t N>
T parseName (const JSON& it, const std::string& key, const char* fallback, const char* const (&names)[N], T unknown) {
    const auto name = it.optional<std::string> (key, fallback);
    for (size_t i = 0; i < N; i++) {
	if (name == names[i]) {
	    return static_cast<T> (i);
	}
    }
    sLog.error ("Unknown particle ", key, " ", name);
    return unknown;
}

ParticleRemap parseRemap (const JSON& it, const char* defaultInput) {
    static constexpr const char* values[] = {
	"lifetimefraction",
	"maxlifetime",
	"size",
	"opacity",
	"speed",
	"rotation",
	"angularspeed",
	"distancetocontrolpoint",
	"distancetocamera",
	"positionbetweentwocontrolpoints",
	"runtime",
	"timeofday",
	"particlesystemtime",
	"layertime",
	"color",
	"position",
	"velocity",
	"controlpoint",
	"deltatocontrolpoint",
	"directiontocontrolpoint",
	"layerorigin",
    };
    static constexpr const char* operations[] = { "remap", "multiply", "add", "subtract" };
    static constexpr const char* components[] = { "all", "x", "y", "z", "sum", "average", "max", "min" };
    static constexpr const char* transforms[]
	= { "none", "sine", "square", "saw", "triangle", "simplexnoise", "fbmnoise" };

    return ParticleRemap {
	.operation = parseName (it, "operation", "multiply", operations, ParticleRemapOperation::Unknown),
	.input = parseName (it, "input", defaultInput, values, ParticleRemapValue::Unknown),
	.output = parseName (it, "output", "size", values, ParticleRemapValue::Unknown),
	.inputComponent = parseName (it, "inputcomponent", "all", components, ParticleRemapComponent::Unknown),
	.outputComponent = parseName (it, "outputcomponent", "all", components, ParticleRemapComponent::Unknown),
	.transform = parseName (it, "transformfunction", "none", transforms, ParticleRemapTransform::Unknown),
	.flags = it.optional ("flags", 1u),
	.inputRangeMin = parseRemapRange (it, "inputrangemin", 0.0f),
	.inputRangeMax = parseRemapRange (it, "inputrangemax", 1.0f),
	.outputRangeMin = parseRemapRange (it, "outputrangemin", 0.0f),
	.outputRangeMax = parseRemapRange (it, "outputrangemax", 1.0f),
	.inputControlPoint0 = controlPointIndex (it, "inputcontrolpoint0", 0),
	.inputControlPoint1 = controlPointIndex (it, "inputcontrolpoint1", 1),
	.outputControlPoint0 = controlPointIndex (it, "outputcontrolpoint0", 0),
	.outputControlPoint1 = controlPointIndex (it, "outputcontrolpoint1", 1),
	.transformInputScale = it.optional ("transforminputscale", 2.0f),
	.transformOctaves = it.optional ("transformoctaves", 3),
    };
}

ParticleBlendWindow parseBlendWindow (const JSON& it) {
    return ParticleBlendWindow {
	.inStart = it.optional ("blendinstart", 0.0f),
	.inEnd = it.optional ("blendinend", 0.0f),
	.outStart = it.optional ("blendoutstart", 1.0f),
	.outEnd = it.optional ("blendoutend", 1.0f),
    };
}

/** "r g b" strings with all three numbers, WE skips anything else */
std::vector<glm::vec3> parseColorList (const JSON& it) {
    std::vector<glm::vec3> colors;
    const auto list = it.optional ("colors");
    if (!list.has_value ()) {
	colors.emplace_back (1.0f);
	return colors;
    }
    if (!list->is_array ()) {
	return colors;
    }

    for (const auto& entry : *list) {
	if (!entry.is_string ()) {
	    continue;
	}
	std::istringstream stream (entry.get<std::string> ());
	glm::vec3 color;
	if (stream >> color.r >> color.g >> color.b) {
	    colors.push_back (color);
	}
    }
    return colors;
}

std::string stringOr (const JSON& it, const char* key, const char* fallback) {
    const auto value = it.find (key);
    return value != it.end () && value->is_string () ? value->get<std::string> () : fallback;
}

// what a particle file's color initializer centers on, the last colorrandom/hsvcolorrandom/colorlist or
// the first colorchange's start; saved as "%.5f" and read back
std::pair<glm::vec3, bool> deriveColorReference (const JSON& particle) {
    glm::vec3 reference (1.0f);
    bool hasColor = false;

    const auto nameOf
	= [] (const JSON& entry) { return entry.is_object () ? stringOr (entry, "name", "") : std::string (); };

    if (const auto initializers = particle.find ("initializer");
	initializers != particle.end () && initializers->is_array ()) {
	for (const auto& entry : *initializers) {
	    const std::string name = nameOf (entry);

	    if (name == "colorrandom") {
		const glm::vec3 min = parseFloats (stringOr (entry, "min", "0 0 0"));
		const glm::vec3 max = parseFloats (stringOr (entry, "max", "255 255 255"));
		reference = ((max - min) * 0.5f + min) * 0.0039215689f;
		hasColor = true;
	    } else if (name == "hsvcolorrandom") {
		const auto middle = [&entry] (const char* low, float lowDefault, const char* high, float highDefault) {
		    return std::clamp (
			(numberField (entry, high, highDefault) + numberField (entry, low, lowDefault)) * 0.5f, 0.0f,
			1.0f
		    );
		};
		reference = WallpaperEngine::Maths::hsvToRgb (
		    glm::vec3 (
			middle ("huemin", 0.0f, "huemax", 1.0f), middle ("saturationmin", 0.5f, "saturationmax", 1.0f),
			middle ("valuemin", 0.5f, "valuemax", 1.0f)
		    )
		);
		hasColor = true;
	    } else if (name == "colorlist") {
		const auto colors = entry.find ("colors");
		if (colors == entry.end () || !colors->is_array ()) {
		    continue;
		}
		for (const auto& color : *colors) {
		    if (color.is_string ()) {
			reference = parseFloats (color.get<std::string> ());
			hasColor = true;
			break;
		    }
		}
	    }
	}
    }

    if (!hasColor) {
	if (const auto operators = particle.find ("operator"); operators != particle.end () && operators->is_array ()) {
	    for (const auto& entry : *operators) {
		if (nameOf (entry) == "colorchange") {
		    reference = parseFloats (stringOr (entry, "startvalue", "1 1 1"));
		    hasColor = true;
		    break;
		}
	    }
	}
    }

    char text[196];
    std::snprintf (text, sizeof (text), "%.5f %.5f %.5f", reference.r, reference.g, reference.b);
    return { parseFloats (text), hasColor };
}
}

ObjectUniquePtr ObjectParser::parse (const JSON& it, const Project& project) {
    auto object = parseObject (it, project);

    if (object != nullptr) {
	// WE keeps the creation JSON on the object and hands it out without the id
	JSON config = it;

	if (config.is_object ()) {
	    config.erase ("id");
	}

	object->initialConfig = config.dump ();
    }

    return object;
}

namespace {
// anything but a JSON false leaves the object in the planar reflection
bool isReflected (const JSON& it) {
    const auto reflectedIt = it.find ("reflected");

    return reflectedIt == it.end () || !reflectedIt->is_boolean () || reflectedIt->get<bool> ();
}

}

// some particle objects have numeric 'name' fields, so handle type mismatches gracefully
ObjectData ObjectParser::makeBaseData (const JSON& it, const Project& project, int id, std::string name) {
    return ObjectData {
	.id = id,
	.name = std::move (name),
	.dependencies = parseDependencies (it),
	.componentDependencies = parseComponentDependencies (it),
	.parent = it.optional<int> ("parent"),
	.attachment = it.optional<std::string> ("attachment"),
	.sortOrder = it.optional<int> ("sortorder"),
	.sortOrderValue = it.user ("sortorder", project.properties, 0),
	.origin = it.user ("origin", project.properties, glm::vec3 (0.0f)),
	.groupScale = it.user ("scale", project.properties, glm::vec3 (1.0f)),
	.groupAngles = it.user ("angles", project.properties, glm::vec3 (0.0f)),
	.visible = it.user ("visible", project.properties, true),
	.groupParallaxDepth = it.user ("parallaxDepth", project.properties, glm::vec2 (1.0f)),
	.solid = it.user ("solid", project.properties, true),
	.disablePropagation = it.user ("disablepropagation", project.properties, false),
	.perspective = it.user ("perspective", project.properties, false),
	.reflected = isReflected (it),
	.pathSource = it.optional<int> ("pathsource"),
	.pathFollow = it.user ("pathfollow", project.properties, false),
	.pathProgress = it.user ("pathprogress", project.properties, 0.0f),
	.pathAlign = it.user ("pathalign", project.properties, false),
	.path = parsePath (it),
	.pathValues = parsePathValues (it, project.properties),
	.pathQuality = it.user ("pathquality", project.properties, 1),
    };
}

ObjectData ObjectParser::readBaseData (const JSON& it, const Project& project) {
    const auto idIt = it.find ("id");
    // WE gives an object without an id one of its own (ObjectIds::place), Quick Effects projects are saved like that
    const int id = (idIt != it.end () && idIt->is_number ()) ? idIt->get<int> () : -1;

    try {
	return makeBaseData (it, project, id, it.require<std::string> ("name", "Object must have a name"));
    } catch (const std::exception& e) {
	sLog.error ("Error parsing object base data: ", e.what ());
    }

    std::string name = "unknown";

    const auto nameIt = it.find ("name");

    if (nameIt != it.end ()) {
	if (nameIt->is_string ()) {
	    name = nameIt->get<std::string> ();
	} else if (nameIt->is_number ()) {
	    name = std::to_string (nameIt->get<int> ());
	}
    }

    return makeBaseData (it, project, id, std::move (name));
}

namespace {
bool hasParticleSystem (const JSON& it) {
    const auto particleIt = it.find ("particle");

    return particleIt != it.end ()
	&& (particleIt->is_object ()
	    || (particleIt->is_string () && !particleIt->get<std::string> ().empty ()
		&& particleIt->get<std::string> () != "None"));
}
}

ObjectUniquePtr ObjectParser::parseObject (const JSON& it, const Project& project) {
    const auto imageIt = it.find ("image");
    const auto soundIt = it.find ("sound");
    const auto textIt = it.find ("text");
    const auto lightIt = it.find ("light");
    const auto modelIt = it.find ("model");
    const auto shapeIt = it.find ("shape");
    const auto cameraIt = it.find ("camera");
    const auto spriteIt = it.find ("sprite");
    ObjectData basedata = readBaseData (it, project);

    if (imageIt != it.end () && imageIt->is_string ()) {
	return parseImage (it, project, std::move (basedata), *imageIt);
    } else if (soundIt != it.end () && !soundIt->is_null ()) {
	return parseSound (it, project, std::move (basedata));
    } else if (hasParticleSystem (it)) {
	return parseParticle (it, project, std::move (basedata));
    } else if (textIt != it.end () && !textIt->is_null ()) {
	return parseText (it, project, std::move (basedata));
    } else if (lightIt != it.end () && lightIt->is_string ()) {
	return parseLight (it, project, std::move (basedata));
    } else if (modelIt != it.end () && (modelIt->is_string () || modelIt->is_number () || modelIt->is_object ())) {
	// WE makes a model object for a string, number or object "model", WE only loads strings
	// (a .mdl) and numbers (script model data)
	return parseMesh (it, project, std::move (basedata));
    } else if (cameraIt != it.end () && cameraIt->is_string ()) {
	return parseCamera (it, project, std::move (basedata));
    } else if (spriteIt != it.end () && spriteIt->is_string ()) {
	return parseSprite (it, project, std::move (basedata));
    } else if (shapeIt != it.end () && shapeIt->is_string ()) {
	return parseShape (it, project, std::move (basedata));
    } else {
	for (const auto& typeIt : { imageIt, lightIt, modelIt, cameraIt }) {
	    if (typeIt != it.end () && !typeIt->is_null ()) {
		sLog.error (
		    "Unsupported ", typeIt.key (), " object (id ", basedata.id, ", name \"", basedata.name,
		    "\"): ", typeIt.key (), " is ", typeIt->type_name ()
		);
		break;
	    }
	}
    }

    return std::make_unique<Object> (std::move (basedata));
}

namespace {
std::optional<CameraTimeline> cameraTimelineHeader (const JSON& entry, const JSON& options) {
    const auto length = options.find ("length");
    const auto fps = options.find ("fps");

    if (length == options.end () || fps == options.end () || !length->is_number () || !fps->is_number ()
	|| fps->get<float> () <= 0.0f || length->get<int> () <= 0) {
	return std::nullopt;
    }

    CameraTimeline timeline;
    timeline.fps = fps->get<float> ();
    timeline.length = static_cast<float> (length->get<int> ());

    if (const auto name = entry.find ("name"); name != entry.end () && name->is_string ()) {
	timeline.name = name->get<std::string> ();
    }

    if (const auto visible = entry.find ("visible"); visible != entry.end () && visible->is_boolean ()) {
	timeline.visible = visible->get<bool> ();
    }

    timeline.mode = PropertyAnimation::Mode::Loop;

    if (const auto mode = options.find ("mode"); mode != options.end () && mode->is_string ()) {
	const auto name = mode->get<std::string> ();

	if (name == "mirror") {
	    timeline.mode = PropertyAnimation::Mode::Mirror;
	} else if (name == "single") {
	    timeline.mode = PropertyAnimation::Mode::Single;
	}
    }

    if (const auto paused = options.find ("startpaused"); paused != options.end () && paused->is_boolean ()) {
	timeline.startPaused = paused->get<bool> ();
    }

    if (const auto id = entry.find ("id"); id != entry.end () && (id->is_string () || id->is_number ())) {
	timeline.id = id->is_string () ? id->get<std::string> () : id->dump ();
    }

    // WE 2.9: "timeofday" spreads the entry over the day; a rate that is no finite number is 1
    if (const auto mode = options.find ("mode"); mode != options.end () && mode->is_string ()) {
	timeline.timeOfDay = mode->get<std::string> () == "timeofday";
    }

    if (const auto rate = options.find ("rate");
	rate != options.end () && rate->is_number () && std::isfinite (rate->get<float> ())) {
	timeline.rate = rate->get<float> ();
    }

    // a linked entry plays with the global animation's options, its events are still those of its own
    const JSON own = entry.value ("options", JSON::object ());
    if (const auto events = own.find ("events"); events != own.end () && events->is_array ()) {
	for (const auto& event : *events) {
	    const auto name = event.find ("name");
	    const auto frame = event.find ("frame");

	    if (event.is_object () && name != event.end () && name->is_string () && frame != event.end ()
		&& frame->is_number ()) {
		timeline.events.push_back ({ .time = frame->get<float> () / timeline.fps, .payload = event.dump () });
	    }
	}
    }

    return timeline;
}

std::vector<AnimationKeyframe> cameraCurve (const JSON& curve, const bool wrapLoop, const int frames) {
    auto keys = DynamicValueParser::parseKeyframes (curve);

    if (wrapLoop) {
	DynamicValueParser::closeLoop (keys, frames);
    }

    return keys;
}

void readCameraTrack (
    const JSON& entry, const char* key, const bool wrapLoop, const int frames,
    std::array<std::vector<AnimationKeyframe>, 3>& track
) {
    const auto it = entry.find (key);

    if (it == entry.end () || !it->is_object ()) {
	return;
    }

    for (int component = 0; component < 3; component++) {
	if (const auto curve = it->find ("c" + std::to_string (component)); curve != it->end ()) {
	    track[component] = cameraCurve (*curve, wrapLoop, frames);
	}
    }
}

// WE 2.9: an entry with "scope": "global" and a "globalanimation" id plays on that global animation's clock and takes
// its options (no time of day); it stays in the list even when nothing valid is left to read
std::optional<int> linkedGlobalAnimation (const JSON& entry) {
    const auto scope = entry.find ("scope");
    const auto id = entry.find ("globalanimation");

    if (scope == entry.end () || !scope->is_string () || scope->get<std::string> () != "global") {
	return std::nullopt;
    }

    return id != entry.end () && id->is_number_integer () ? id->get<int> () : 0;
}

std::optional<CameraTimeline> linkedCameraTimeline (const JSON& entry, const int id, const Project& project) {
    const auto global = project.globalAnimations.find (id);
    std::optional<CameraTimeline> timeline;

    if (global != project.globalAnimations.end ()) {
	const PropertyAnimation& options = *global->second;
	timeline = cameraTimelineHeader (entry, JSON { { "fps", options.fps }, { "length", options.length } });

	if (timeline) {
	    timeline->mode = options.mode;
	    timeline->startPaused = options.startPaused;
	    timeline->rate = options.rate;
	}
    } else if (const auto own = entry.find ("options"); own != entry.end () && own->is_object ()) {
	timeline = cameraTimelineHeader (entry, *own);
    }

    if (!timeline) {
	timeline = cameraTimelineHeader (entry, JSON { { "fps", 30.0f }, { "length", 1 } });
	timeline->length = 0.0f;
    }

    timeline->timeOfDay = false;
    timeline->globalAnimation = id;
    return timeline;
}

std::optional<CameraTimeline> parseCameraTimeline (const JSON& entry, const Project& project) {
    if (!entry.is_object ()) {
	return std::nullopt;
    }

    const auto options = entry.find ("options");
    const auto linked = linkedGlobalAnimation (entry);
    std::optional<CameraTimeline> timeline;
    bool wrapLoop = false;

    if (linked.has_value ()) {
	timeline = linkedCameraTimeline (entry, *linked, project);

	if (const auto global = project.globalAnimations.find (*linked); global != project.globalAnimations.end ()) {
	    wrapLoop = global->second->wrapLoop;
	}
    } else {
	if (options == entry.end () || !options->is_object ()) {
	    return std::nullopt;
	}

	timeline = cameraTimelineHeader (entry, *options);

	if (!timeline) {
	    return std::nullopt;
	}

	const auto wrap = options->find ("wraploop");
	wrapLoop = wrap != options->end () && wrap->is_boolean () && wrap->get<bool> ();
    }

    const int frames = static_cast<int> (timeline->length);

    readCameraTrack (entry, "center", wrapLoop, frames, timeline->center);
    readCameraTrack (entry, "eye", wrapLoop, frames, timeline->eye);
    readCameraTrack (entry, "up", wrapLoop, frames, timeline->up);

    if (const auto zoom = entry.find ("zoom"); zoom != entry.end ()) {
	timeline->zoom = cameraCurve (*zoom, wrapLoop, frames);
    }

    if (const auto fov = entry.find ("fov"); fov != entry.end ()) {
	timeline->fov = cameraCurve (*fov, wrapLoop, frames);
    }

    return timeline;
}

// the "path" file of a camera object: entries without options or with an invalid length/fps are
// dropped, tracks use the property animation keyframe format
std::vector<CameraTimeline> parseCameraTimelines (const std::string& filename, const Project& project) {
    std::vector<CameraTimeline> timelines;
    JSON file;

    try {
	file = JSON::parseAsset (project.assetLocator->readString (filename));
    } catch (const std::exception& e) {
	sLog.error ("Cannot load camera path file ", filename, ": ", e.what ());
	return timelines;
    }

    const auto list = file.find ("paths");

    if (list == file.end () || !list->is_array ()) {
	return timelines;
    }

    for (const auto& entry : *list) {
	if (auto timeline = parseCameraTimeline (entry, project)) {
	    timelines.push_back (std::move (*timeline));
	}
    }

    return timelines;
}
}

SceneCameraUniquePtr ObjectParser::parseCamera (const JSON& it, const Project& project, ObjectData base) {
    SceneCameraData data {
	.fov = it.user ("fov", project.properties, 50.0f),
	.zoom = it.user ("zoom", project.properties, 1.0f),
	.timelines = {},
	.queueMode = std::make_unique<DynamicValue> (
	    std::string (it.optional ("queuemode", std::string ("random")) == "sequential" ? "sequential" : "random")
	),
	.repeatSequence = it.user ("repeatsequence", project.properties, true),
	.disableAfterCompletion = it.user ("disableaftercompletion", project.properties, false),
	.backgroundPlay = it.user ("backgroundplay", project.properties, true),
    };

    if (const auto path = it.optional<std::string> ("path"); path.has_value ()) {
	data.timelines = parseCameraTimelines (*path, project);
    }

    return std::make_unique<SceneCamera> (std::move (base), std::move (data));
}

RenderableSettings ObjectParser::parseRenderable (const JSON& it, const Project& project) {
    return {
	.ledSource = it.user ("ledsource", project.properties, false),
	.noInterpolation = it.user ("nointerpolation", project.properties, false),
	.clampUVs = it.user ("clampuvs", project.properties, true),
	.clampU = it.user ("clampu", project.properties, false),
	.clampV = it.user ("clampv", project.properties, false),
	.castShadow = it.user ("castshadow", project.properties, false),
    };
}

LightUniquePtr ObjectParser::parseLight (const JSON& it, const Project& project, ObjectData base) {
    const auto name = it.require<std::string> ("light", "Light must have a type");

    if (name != "point" && lightTypeOf (name) == LightType::Legacy) {
	sLog.error ("Unknown light type ", name, " on object ", base.id);
    }

    return std::make_unique<Light> (
	std::move (base),
	LightData {
	    .typeName = Builders::UserSettingBuilder::fromValue (name),
	    .color = it.color ("color", project.properties, Builders::ColorBuilder::White),
	    .intensity = it.user ("intensity", project.properties, 1.0f),
	    .radius = it.user ("radius", project.properties, 1.0f),
	    .castVolumetrics = it.user ("castvolumetrics", project.properties, false),
	    .castShadow = it.user ("castshadow", project.properties, false),
	    .density = it.user ("density", project.properties, 2.0f),
	    .volumetricsExponent = it.user ("volumetricsexponent", project.properties, 1.0f),
	    .innerCone = it.user ("innercone", project.properties, 20.0f),
	    .outerCone = it.user ("outercone", project.properties, 30.0f),
	    .exponent = it.user ("exponent", project.properties, 2.0f),
	    .controlPoint = it.user ("controlpoint", project.properties, glm::vec3 (2.0f, 0.0f, 0.0f)),
	    .useCookie = it.user ("usecookie", project.properties, false),
	    .cookie = it.optional ("cookie", std::string ()),
	    .cascadeDistance = {
		it.user ("cascadedistance0", project.properties, 3.0f),
		it.user ("cascadedistance1", project.properties, 10.0f),
		it.user ("cascadedistance2", project.properties, 100.0f),
	    },
	    .lightSourceSize = it.user ("lightsourcesize", project.properties, 0.0f),
	    .penumbra = it.user ("penumbra", project.properties, 1.0f),
	    .volumetricsScattering = it.user ("volumetricsscattering", project.properties, 0.5f),
	    .distance = it.user ("distance", project.properties, 100.0f),
	}
    );
}

MeshUniquePtr ObjectParser::parseMesh (const JSON& it, const Project& project, ObjectData base) {
    const auto& model = it.at ("model");
    const auto skinIt = it.find ("skin");
    const auto& animationLayers = it.optional ("animationlayers");

    return std::make_unique<Mesh> (
	std::move (base),
	MeshData { .model = model.is_string () ? model.get<std::string> () : std::string (),
		   .modelData = model.is_number () ? std::optional<int> (model.get<int> ()) : std::nullopt,
		   .skin = skinIt != it.end () && skinIt->is_number_integer () ? skinIt->get<uint32_t> () : 0,
		   .animationLayers = animationLayers.has_value () ? parseAnimationLayers (*animationLayers, project)
								   : std::vector<ImageAnimationLayerUniquePtr> {},
		   .castShadow = it.user ("castshadow", project.properties, true),
		   .rootMotion = it.user ("rootmotion", project.properties, true) }
    );
}

MeshUniquePtr ObjectParser::parseSprite (const JSON& it, const Project& project, ObjectData base) {
    const auto& properties = project.properties;

    return std::make_unique<Mesh> (
	std::move (base),
	MeshData {
	    .castShadow = it.user ("castshadow", properties, false),
	    .rootMotion = it.user ("rootmotion", properties, false),
	    .sprite = SpriteData {
		.material = it.at ("sprite").get<std::string> (),
		.color = it.color ("color", properties, Builders::ColorBuilder::White),
		.alpha = it.user ("alpha", properties, 1.0f),
		.brightness = it.user ("brightness", properties, 1.0f),
		.size = it.user ("size", properties, 1.0f),
		.pivot = it.user ("pivot", properties, glm::vec2 (0.5f)),
		.orientation = it.user ("orientation", properties, 0),
		.axis = it.user ("axis", properties, glm::vec3 (0.0f, 1.0f, 0.0f)),
		.rotation = it.user ("rotation", properties, 0.0f),
		.worldSpace = it.user ("worldspace", properties, true),
		.cameraRelative = it.user ("camerarelative", properties, false),
		.orientTowardsScreenCenter = it.user ("orienttowardsscreencenter", properties, false),
		.occlusion = it.user ("occlusion", properties, true),
		.occlusionTestScale = it.user ("occlusiontestscale", properties, 2.0f),
	    },
	}
    );
}

std::vector<int> ObjectParser::parseDependencies (const JSON& it) {
    const auto dependenciesIt = it.find ("dependencies");

    if (dependenciesIt == it.end () || !dependenciesIt->is_array ()) {
	return {};
    }

    std::vector<int> result = {};

    // plain ids, or (2.7+ particles) {"id", "type", "index", "mask"} records naming the object an emitterimage or a
    // collisionmodel component reads
    for (const auto& cur : *dependenciesIt) {
	if (cur.is_number ()) {
	    result.push_back (cur);
	} else if (cur.is_object () && cur.contains ("id") && cur["id"].is_number ()) {
	    result.push_back (cur["id"]);
	}
    }

    return result;
}

std::vector<ObjectComponentDependency> ObjectParser::parseComponentDependencies (const JSON& it) {
    std::vector<ObjectComponentDependency> result;
    const auto dependenciesIt = it.find ("dependencies");

    if (dependenciesIt == it.end () || !dependenciesIt->is_array ()) {
	return result;
    }

    // WE takes a record when "id" is an integer, "index" a number and "type" a string
    for (const auto& cur : *dependenciesIt) {
	if (!cur.is_object () || !cur.contains ("id") || !cur["id"].is_number_integer () || !cur.contains ("index")
	    || !cur["index"].is_number () || !cur.contains ("type") || !cur["type"].is_string ()) {
	    continue;
	}
	const auto mask = cur.find ("mask");
	result.push_back (
	    { .id = cur["id"].get<int> (),
	      .type = cur["type"].get<std::string> (),
	      .index = cur["index"].get<int> (),
	      .mask = mask != cur.end () && mask->is_string () ? mask->get<std::string> () : "" }
	);
    }

    return result;
}

SoundUniquePtr ObjectParser::parseSound (const JSON& it, const Project& project, ObjectData base) {
    const auto soundIt = it.require ("sound", "Object must have a sound");
    std::vector<std::string> sounds = {};

    // WE takes "sound" as one string or an array, non-string entries are skipped
    for (const auto& cur : soundIt) {
	if (cur.is_string ()) {
	    sounds.push_back (cur);
	}
    }

    // not user bindable, a non-string is "" which means loop
    const auto playbackmode = it.optional ("playbackmode");
    const std::string mode
	= playbackmode.has_value () && playbackmode->is_string () ? playbackmode->get<std::string> () : "";

    return std::make_unique<Sound> (
	std::move (base),
	SoundData {
	    .playbackmode = parsePlaybackMode (mode),
	    .sounds = sounds,
	    .volume = it.user<float> ("volume", project.properties, 1.0f),
	    // all user bindable (2937687740 binds maxtime to a slider)
	    .startsilent = it.user ("startsilent", project.properties, false),
	    .mintime = it.user ("mintime", project.properties, 1.0f),
	    .maxtime = it.user ("maxtime", project.properties, 5.0f),
	    .attenuation = it.user ("attenuation", project.properties, 1.0f),
	    .mindistance = it.user ("mindistance", project.properties, 1.0f),
	    .spatialization = it.user ("spatialization", project.properties, false),
	    .muteineditor = it.user ("muteineditor", project.properties, false),
	}
    );
}

SoundPlaybackMode ObjectParser::parsePlaybackMode (const std::string& mode) {
    // anything WE's table (loop, random, single) doesn't know ends up as its first entry, loop
    if (mode == "random") {
	return PlaybackMode_Random;
    }

    if (mode == "single") {
	return PlaybackMode_Single;
    }

    return PlaybackMode_Loop;
}

// the image's alignment setter looks the whole string up in a table of nine names and takes the first
// entry, center, when nothing matches, so "top left" or "Center" are center
uint32_t ObjectParser::parseAlignment (const std::string& alignment) {
    return alignmentFlags (alignment).value_or (ImageAlignment_Center);
}

namespace {
PathDeformData parsePathDeform (const JSON& it, const Properties& properties) {
    return {
	.enabled = it.user ("pathdeform", properties, false),
	.source = it.optional<int> ("pathdeformsource"),
	.mode = it.user ("pathdeformmode", properties, 0),
	.orientation = it.user ("pathdeformorientation", properties, 0),
	.progress = it.user ("pathdeformprogress", properties, 1.0f),
	.alignStart = it.user ("pathdeformalignstart", properties, true),
	.alignEnd = it.user ("pathdeformalignend", properties, true),
	.width = it.user ("pathdeformwidth", properties, 0.0f),
	.length = it.user ("pathdeformlength", properties, 0.0f),
	.feather = it.user ("pathdeformfeather", properties, 0.0f),
	.align = it.user ("pathdeformalign", properties, true),
    };
}
}

void ObjectParser::readLayerReferences (const JSON& it, Object& object) {
    object.pathSource = it.optional<int> ("pathsource");
    object.componentDependencies = parseComponentDependencies (it);

    if (object.is<Image> ()) {
	object.as<Image> ()->pathDeform.source = it.optional<int> ("pathdeformsource");
    } else if (object.is<Text> ()) {
	object.as<Text> ()->pathDeform.source = it.optional<int> ("pathdeformsource");
    }
}

TextUniquePtr ObjectParser::parseText (const JSON& it, const Project& project, ObjectData base) {
    const auto& effects = it.optional ("effects");
    const auto& properties = project.properties;

    // WE's text property is a string whatever it holds, "2027" must not turn into a number (3577513994's year
    // and day texts, which scripts then set to numbers) and "01 02 03" not into a vector (3145527226's calendar grid,
    // which drew nothing)
    auto text = it.user ("text", project.properties);
    if (text->value->getType () != DynamicValue::String) {
	auto raw = it.optional ("text");
	if (raw.has_value () && raw->is_object ()) {
	    const auto inner = raw->find ("value");
	    raw = inner != raw->end () ? std::optional<nlohmann::json> (*inner) : std::nullopt;
	}
	if (raw.has_value () && raw->is_string ()) {
	    text->value->update (raw->get<std::string> (), DynamicValue::UpdateSource::Initialization);
	}
    }

    // defaults are the text object constructor's in wallpaper64.exe 2.8.42
    return std::make_unique<Text> (
	std::move (base),
	TextData {
	    .text = std::move (text),
	    .font = it.optional ("font", std::string ("systemfont_arial")),
	    .pointSize = it.user ("pointsize", project.properties, 32.0f),
	    .size = it.optional ("size", glm::vec2 (0.0f)),
	    .scale = it.user ("scale", project.properties, glm::vec3 (1.0f)),
	    .color = it.color ("color", project.properties, Builders::ColorBuilder::White),
	    .alpha = it.user ("alpha", project.properties, 1.0f),
	    .parallaxDepth = it.user ("parallaxDepth", project.properties, glm::vec2 (1.0f)),
	    .horizontalAlign
	    = it.user ("horizontalalign", properties, it.optional ("alignment", std::string ("center"))),
	    .verticalAlign = it.user ("verticalalign", properties, std::string ("center")),
	    .anchor = it.user ("anchor", properties, std::string ("none")),
	    .colorBlendMode = it.user ("colorBlendMode", properties, 0),
	    .padding = it.user ("padding", properties, glm::vec2 (32.0f)),
	    .spacing = it.user ("spacing", properties, glm::vec2 (0.0f)),
	    .effects = effects.has_value () ? parseEffects (*effects, project) : std::vector<ImageEffectUniquePtr> {},
	    .limitWidth = it.user ("limitwidth", properties, false),
	    .maxWidth = it.user ("maxwidth", properties, 500.0f),
	    .limitRows = it.user ("limitrows", properties, false),
	    .maxRows = it.user ("maxrows", properties, 1),
	    .limitUseEllipsis = it.user ("limituseellipsis", properties, false),
	    .blockAlign = it.user ("blockalign", properties, false),
	    .opaqueBackground = it.user ("opaquebackground", properties, false),
	    .backgroundColor = it.color ("backgroundcolor", properties, glm::vec3 (0.0f)),
	    .backgroundBrightness = it.user ("backgroundbrightness", properties, 1.0f),
	    .brightness = it.user ("brightness", properties, 1.0f),
	    .msdf = it.user ("msdf", properties, false),
	    .outline = it.user ("outline", properties, false),
	    .outlineThickness = it.user ("outlinethickness", properties, 4.0f),
	    .outlineColor = it.color ("outlinecolor", properties, glm::vec3 (0.0f)),
	    .blur = it.user ("blur", properties, false),
	    .blurSize = it.user ("blursize", properties, 6.0f),
	    .dropShadow = it.user ("dropshadow", properties, false),
	    .dropShadowSize = it.user ("dropshadowsize", properties, 6.0f),
	    .dropShadowOpacity = it.user ("dropshadowopacity", properties, 1.0f),
	    .dropShadowOffset = it.user ("dropshadowoffset", properties, glm::vec2 (4.0f)),
	    .dropShadowColor = it.color ("dropshadowcolor", properties, glm::vec3 (0.0f)),
	    .depthTest = it.user ("depthtest", properties, std::string ("enabled")),
	    .copyBackground = it.user ("copybackground", properties, true),
	    .renderable = parseRenderable (it, project),
	    .pathDeform = parsePathDeform (it, properties),
	}
    );
}

ImageUniquePtr
ObjectParser::parseImage (const JSON& it, const Project& project, ObjectData base, const std::string& image) {
    const auto& properties = project.properties;
    const auto& effects = it.optional ("effects");
    const auto& animationLayers = it.optional ("animationlayers");

    auto result = std::make_unique<Image> (
	std::move (base),
	ImageData {
	    .scale = it.user ("scale", properties, glm::vec3 (1.0f)),
	    .angles = it.user ("angles", properties, glm::vec3 (0.0f)),
	    .alpha = it.user ("alpha", properties, 1.0f),
	    .color = it.color ("color", properties, Builders::ColorBuilder::White),
	    .alignment
	    = parseAlignment (it.optional ("horizontalalign", it.optional ("alignment", std::string ("center")))),
	    .alignmentName = Builders::UserSettingBuilder::fromValue<std::string> (
		it.optional ("horizontalalign", it.optional ("alignment", std::string ("center")))
	    ),
	    .size = it.user ("size", properties, glm::vec2 (0.0f))->value->getVec2 (),
	    .parallaxDepth = it.user ("parallaxDepth", properties, glm::vec2 (1.0f)),
	    .colorBlendMode = it.user ("colorBlendMode", properties, 0),
	    .brightness = it.user ("brightness", properties, 1.0f),
	    .clampUVs = it.optional ("clampuvs", false),
	    .copyBackground = it.user ("copybackground", properties, true),
	    .renderable = parseRenderable (it, project),
	    .puppetShadowDepth = it.user ("puppetshadowdepth", properties, 0.02f),
	    .model = ModelParser::load (project, image),
	    .effects = effects.has_value () ? parseEffects (*effects, project) : std::vector<ImageEffectUniquePtr> {},
	    .animationLayers = animationLayers.has_value () ? parseAnimationLayers (*animationLayers, project)
							    : std::vector<ImageAnimationLayerUniquePtr> {},
	    .pathDeform = parsePathDeform (it, properties),
	}
    );

    const auto instance = it.optional ("instance");

    // WE applies an object's `instance` only to a model that says "instanced": true (live WE,
    // probes/user_texture_cover.py)
    if (instance.has_value () && instance->is_object () && result->model->instanced
	&& !result->model->material->passes.empty ()) {
	auto& firstPass = **result->model->material->passes.begin ();
	const auto instanceTextures = instance->optional ("textures");

	if (instanceTextures.has_value ()) {
	    // the instance's textures replace the material's, a solid layer's util/white included
	    for (const auto& [index, texture] : TextureParser::parseTextureMap (*instanceTextures)) {
		firstPass.textures.insert_or_assign (index, texture);
	    }
	}

	const auto instanceUserTextures = instance->optional ("usertextures");

	if (instanceUserTextures.has_value ()) {
	    for (const auto& [index, texture] : TextureParser::parseTextureMap (*instanceUserTextures)) {
		firstPass.usertextures.insert_or_assign (index, texture);
	    }
	}
    }

    return result;
}

ImageUniquePtr ObjectParser::parseShape (const JSON& it, const Project& project, ObjectData base) {
    // WE makes a shape object for a string "shape". It draws the last of its effects only, every pass of it with
    // DIRECTDRAW set, on its own quad
    auto result = parseImage (it, project, std::move (base), "models/util/solidlayer.json");
    result->shape = true;

    if (result->effects.size () > 1) {
	result->effects.erase (result->effects.begin (), result->effects.end () - 1);
    }

    for (const auto& effect : result->effects) {
	while (effect->passOverrides.size () < effect->effect->passes.size ()) {
	    effect->passOverrides.push_back (
		std::make_unique<ImageEffectPassOverride> (ImageEffectPassOverride {
		    .id = -1, .combos = {}, .constants = {}, .textures = {}, .usertextures = {} })
	    );
	}

	for (const auto& override : effect->passOverrides) {
	    override->combos.insert_or_assign ("DIRECTDRAW", 1);
	}
    }

    return result;
}

std::vector<ImageEffectUniquePtr> ObjectParser::parseEffects (const JSON& it, const Project& project) {
    if (!it.is_array ()) {
	return {};
    }

    std::vector<ImageEffectUniquePtr> result = {};

    for (const auto& cur : it) {
	try {
	    result.push_back (parseEffect (cur, project));
	} catch (const std::exception& e) {
	    sLog.error ("Skipping an effect that cannot be loaded: ", e.what ());
	}
    }

    return result;
}

ImageEffectUniquePtr ObjectParser::parseEffect (const JSON& it, const Project& project) {
    const auto& passsOverrides = it.optional ("passes");
    ComboMap combos;

    // non-numbers count as 0
    if (const auto found = it.find ("combos"); found != it.end () && found->is_object ()) {
	for (const auto& [name, value] : found->items ()) {
	    combos.emplace (name, comboValue (value));
	}
    }

    return std::make_unique<ImageEffect> (ImageEffect {
	.id = it.optional<int> ("id", -1),
	.name = it.optional<std::string> ("name", "Effect without name"),
	.visible = it.user ("visible", project.properties, true),
	.combos = std::move (combos),
	.passOverrides = passsOverrides.has_value () ? parseEffectPassOverrides (passsOverrides.value (), project)
						     : std::vector<ImageEffectPassOverrideUniquePtr> {},
	.effect = EffectParser::load (project, it.require ("file", "Image effect must have an effect")) });
}

std::vector<ImageEffectPassOverrideUniquePtr>
ObjectParser::parseEffectPassOverrides (const JSON& it, const Project& project) {
    if (!it.is_array ()) {
	return {};
    }

    std::vector<ImageEffectPassOverrideUniquePtr> result = {};

    for (const auto& cur : it) {
	result.push_back (parseEffectPass (cur, project));
    }

    return result;
}

ImageEffectPassOverrideUniquePtr ObjectParser::parseEffectPass (const JSON& it, const Project& project) {
    const auto& combos = it.optional ("combos");
    const auto& textures = it.optional ("textures");
    const auto& constants = it.optional ("constantshadervalues");
    const auto& usertextures = it.optional ("usertextures");

    return std::make_unique<ImageEffectPassOverride> (ImageEffectPassOverride {
	.id = it.optional<int> ("id", -1),
	.combos = combos.has_value () ? parseComboMap (combos.value ()) : ComboMap {},
	.constants
	= constants.has_value () ? ShaderConstantParser::parse (constants.value (), project) : ShaderConstantMap {},
	.textures = textures.has_value () ? TextureParser::parseTextureMap (textures.value ()) : TextureMap {},
	.usertextures
	= usertextures.has_value () ? TextureParser::parseTextureMap (usertextures.value ()) : TextureMap {},
    });
}

ComboMap ObjectParser::parseComboMap (const JSON& it) {
    if (!it.is_object ()) {
	return {};
    }

    ComboMap result = {};

    for (const auto& cur : it.items ()) {
	result.emplace (cur.key (), passComboValue (cur.value ()));
    }

    return result;
}

std::vector<ImageAnimationLayerUniquePtr> ObjectParser::parseAnimationLayers (const JSON& it, const Project& project) {
    if (!it.is_array ()) {
	return {};
    }

    std::vector<ImageAnimationLayerUniquePtr> result = {};

    for (const auto& cur : it.items ()) {
	result.push_back (parseAnimationLayer (cur.value (), project));
    }

    return result;
}

ImageAnimationLayerUniquePtr ObjectParser::parseAnimationLayer (const JSON& it, const Project& project) {
    const auto& properties = project.properties;

    // defaults are the layer constructor's: visible, rate and blend 1, blendtime 0.5
    const auto index = it.find ("index");

    auto layer = std::make_unique<ImageAnimationLayer> (ImageAnimationLayer {
	.id = it.optional ("id", 0),
	.name = it.optional<std::string> ("name", ""),
	.rate = it.user ("rate", properties, 1.0f),
	.visible = it.user ("visible", properties, true),
	.blend = it.user ("blend", properties, 1.0f),
	.animation = it.user ("animation", properties, 0),
	.additive = it.optional ("additive", false),
	.blendIn = it.optional ("blendin", false),
	.blendOut = it.optional ("blendout", false),
	.blendTime = it.optional ("blendtime", 0.5f),
	.autosort = it.optional ("autosort", false),
	.index = index != it.end () && index->is_number () ? std::optional (index->get<int64_t> ()) : std::nullopt,
	.hasAnimation = it.contains ("animation") && !it["animation"].is_null (),
    });

    // WE reads the ids as JSON numbers; "target" may also be null (the default target), anything else refuses the
    // layer, like a parameter entry without a numeric id and value
    const auto id = [] (const JSON& value) -> std::optional<uint64_t> {
	if (value.is_number_unsigned ()) {
	    return value.get<uint64_t> ();
	}
	if (value.is_number_integer ()) {
	    return static_cast<uint64_t> (value.get<int64_t> ());
	}
	if (value.is_number_float ()) {
	    return static_cast<uint64_t> (value.get<double> ());
	}
	return std::nullopt;
    };

    if (const auto blend = it.find ("blendanimation"); blend != it.end () && !blend->is_null ()) {
	layer->blendAnimation = id (*blend);
	layer->malformed |= !layer->blendAnimation.has_value ();
    }

    if (const auto machine = it.find ("statemachine"); machine != it.end () && !machine->is_null ()) {
	layer->stateMachine = id (*machine);
	layer->malformed |= !layer->stateMachine.has_value ();
    }

    if (const auto target = it.find ("target"); target != it.end () && !target->is_null ()) {
	layer->target = id (*target);
	layer->malformed |= !layer->target.has_value ();
    }

    if (const auto parameters = it.find ("parameters"); parameters != it.end () && !parameters->is_null ()) {
	if (!parameters->is_array ()) {
	    layer->malformed = true;
	} else {
	    for (const auto& entry : *parameters) {
		const auto parameter = entry.is_object () && entry.contains ("id") ? id (entry["id"]) : std::nullopt;
		const bool numeric = entry.is_object () && entry.contains ("value") && entry["value"].is_number ();

		if (!parameter.has_value () || !numeric) {
		    layer->malformed = true;
		    break;
		}

		layer->parameters.emplace_back (parameter.value_or (0), entry["value"].get<float> ());
	    }
	}
    }

    return layer;
}

namespace {
// a particle object without a definition still exists, it draws nothing
ParticleUniquePtr emptyParticle (const JSON& it, const Project& project, ObjectData base) {
    const auto& properties = project.properties;

    sLog.error ("Particle object must have a particle definition");
    return std::make_unique<Particle> (
	std::move (base),
	ParticleData {
	    .scale = it.user ("scale", properties, glm::vec3 (1.0f)),
	    .angles = it.user ("angles", properties, glm::vec3 (0.0f)),
	    .parallaxDepth = it.user ("parallaxDepth", properties, glm::vec2 (1.0f)),
	    .particleFile = "",
	    .animationMode = "sequence",
	    .sequenceMultiplier = 1.0f,
	    .maxCount = 100,
	    .startTime = 0.0f,
	    .flags = 0,
	    .material = nullptr,
	    .emitters = {},
	    .initializers = {},
	    .operators = {},
	    .renderers = {},
	    .controlPoints = {},
	    .children = {},
	    .instanceOverride = defaultInstanceOverride (),
	}
    );
}

JSON loadParticleJson (const Project& project, const JSON& definition, const std::string& particleFile) {
    JSON particleJson = JSON::object ();
    if (!particleFile.empty ()) {
	try {
	    particleJson
		= WallpaperEngine::Data::JSON::JSON::parseAsset (project.assetLocator->readString (particleFile));
	} catch (const std::exception& e) {
	    sLog.error ("Cannot load particle file: ", particleFile, " - ", e.what ());
	}
    } else if (definition.is_object ()) {
	particleJson = definition;
    }

    return particleJson;
}

uint8_t remapOutputControlPointsOf (const JSON& particleJson) {
    const auto initializersIt = particleJson.find ("initializer");
    const auto operatorsIt = particleJson.find ("operator");

    // control points a remap component outputs to are left to it
    uint8_t remapOutputControlPoints = 0;
    for (const auto* list : { &initializersIt, &operatorsIt }) {
	if (*list == particleJson.end () || !(*list)->is_array ()) {
	    continue;
	}
	for (const auto& component : **list) {
	    const auto nameIt = component.find ("name");
	    const auto outputIt = component.find ("output");
	    if (nameIt == component.end () || !nameIt->is_string () || outputIt == component.end ()
		|| !outputIt->is_string () || outputIt->get<std::string> () != "controlpoint") {
		continue;
	    }
	    const std::string name = nameIt->get<std::string> ();
	    if (name != "remapvalue" && name != "remapinitialvalue") {
		continue;
	    }
	    const auto cpIt = component.find ("outputcontrolpoint0");
	    const int64_t cp = cpIt != component.end () && cpIt->is_number () ? cpIt->get<int64_t> () : 0;
	    // clamped as unsigned, so negative indices end up on the last slot too
	    remapOutputControlPoints |= static_cast<uint8_t> (1u << (cp < 0 || cp > 7 ? 7 : cp));
	}
    }

    return remapOutputControlPoints;
}

ModelUniquePtr loadParticleMaterial (const Project& project, const JSON& particleJson) {
    // particles reference material definitions directly, not model files, so wrap it in a model structure
    ModelUniquePtr material = nullptr;
    const auto materialIt = particleJson.find ("material");
    if (materialIt != particleJson.end () && materialIt->is_string ()) {
	try {
	    std::string materialPath = materialIt->get<std::string> ();

	    auto mat = MaterialParser::load (project, materialPath);

	    material = std::make_unique<ModelStruct> (ModelStruct {
		.filename = materialPath,
		.material = std::move (mat),
		.solidlayer = false,
		.fullscreen = false,
		.passthrough = false,
		.autosize = false,
		.projectlayer = false,
		.nopadding = false,
		.width = std::nullopt,
		.height = std::nullopt,
		.puppet = std::nullopt,
	    });
	} catch (const std::exception& e) {
	    sLog.error ("Cannot load particle material: ", materialIt->get<std::string> (), " - ", e.what ());
	}
    }

    return material;
}
}

ParticleUniquePtr ObjectParser::parseParticle (const JSON& it, const Project& project, ObjectData base, int depth) {
    try {
	const auto& properties = project.properties;
	const auto particleIt = it.find ("particle");

	if (particleIt == it.end ()) {
	    return emptyParticle (it, project, std::move (base));
	}

	std::string particleFile;
	if (particleIt->is_string ()) {
	    particleFile = particleIt->get<std::string> ();
	}

	JSON particleJson = loadParticleJson (project, *particleIt, particleFile);

	// the fields are named "emitter", "initializer", "operator", "renderer" and "controlpoint", not plural
	std::vector<ParticleEmitter> emitters;
	forEachElement (particleJson, "emitter", [&] (const JSON& emitter) {
	    emitters.push_back (parseParticleEmitter (emitter));
	});

	std::vector<ParticleInitializerUniquePtr> initializers;
	forEachElement (particleJson, "initializer", [&] (const JSON& initializer) {
	    if (auto init = parseParticleInitializer (initializer, project.properties)) {
		initializers.push_back (std::move (init));
	    }
	});

	std::vector<ParticleOperatorUniquePtr> operators;
	forEachElement (particleJson, "operator", [&] (const JSON& op) {
	    if (auto oper = parseParticleOperator (op, project.properties)) {
		operators.push_back (std::move (oper));
	    }
	});

	const uint8_t remapOutputControlPoints = remapOutputControlPointsOf (particleJson);

	std::vector<ParticleRenderer> renderers;
	forEachElement (particleJson, "renderer", [&] (const JSON& renderer) {
	    renderers.push_back (parseParticleRenderer (renderer));
	});

	if (!particleJson.contains ("renderer")) {
	    renderers.push_back (defaultParticleRenderer ());
	}

	std::vector<ParticleControlPoint> controlPoints;
	forEachElement (particleJson, "controlpoint", [&] (const JSON& cp) {
	    controlPoints.push_back (parseParticleControlPoint (cp));
	});

	// real WE stops creating child systems 10 levels down, which also ends a file listing itself as a child
	constexpr int maxChildDepth = 10;
	std::vector<ParticleChild> children;
	const auto childrenIt = particleJson.optional ("children");
	if (depth < maxChildDepth && childrenIt.has_value () && childrenIt->is_array ()) {
	    for (const auto& child : *childrenIt) {
		children.push_back (parseParticleChild (child, it, project, base, children.size (), depth + 1));
	    }
	}

	ParticleInstanceOverride instanceOverride = defaultInstanceOverride ();
	const auto instanceOverrideIt = it.optional ("instanceoverride");
	if (instanceOverrideIt.has_value ()) {
	    instanceOverride = parseParticleInstanceOverride (*instanceOverrideIt, project.properties);
	}

	// particles reference material definitions directly, not model files, so wrap it in a model structure
	ModelUniquePtr material = loadParticleMaterial (project, particleJson);

	const std::string animationMode = stringField (particleJson, "animationmode", "sequence");
	const float sequenceMultiplier = numberField (particleJson, "sequencemultiplier", 1.0f);
	const uint32_t maxCount = numberField (particleJson, "maxcount", uint32_t { 100 });
	const float startTime = numberField (particleJson, "starttime", 0.0f);

	const auto [colorReference, hasColor] = deriveColorReference (particleJson);

	const uint32_t flags = numberField (particleJson, "flags", uint32_t { 0 });

	return std::make_unique<Particle> (
	    std::move (base),
	    ParticleData {
		.scale = it.user ("scale", properties, glm::vec3 (1.0f)),
		.angles = it.user ("angles", properties, glm::vec3 (0.0f)),
		.parallaxDepth = it.user ("parallaxDepth", properties, glm::vec2 (1.0f)),
		.particleFile = particleFile,
		.animationMode = animationMode,
		.sequenceMultiplier = sequenceMultiplier,
		.maxCount = maxCount,
		.startTime = startTime,
		.flags = flags,
		.material = std::move (material),
		.emitters = std::move (emitters),
		.initializers = std::move (initializers),
		.operators = std::move (operators),
		.renderers = std::move (renderers),
		.controlPoints = std::move (controlPoints),
		.children = std::move (children),
		.remapOutputControlPoints = remapOutputControlPoints,
		.colorReference = colorReference,
		.hasColor = hasColor,
		.overrideColorTints = !hasColor || project.sceneVersion < 5,
		.instanceOverride = std::move (instanceOverride),
	    }
	);
    } catch (nlohmann::json::exception& e) {
	sLog.error ("Error parsing particle '", base.name, "': ", e.what ());
	sLog.error ("Particle JSON: ", it.dump ());
	throw;
    }
}

namespace {
/** WE 2.9 path keys: 1 and above is 1, anything not at least 0 (NaN too) is 0 */
float unitInterval (float value) { return value >= 1.0f ? 1.0f : (value >= 0.0f ? value : 0.0f); }

glm::vec3 pathDirection (const glm::vec3& direction) {
    const float length = glm::dot (direction, direction);

    return std::isfinite (length) && length > 1.1920929e-7f ? direction / std::sqrt (length)
							    : glm::vec3 (1.0f, 0.0f, 0.0f);
}
}

ParticleEmitter ObjectParser::parseParticleEmitter (const JSON& it) {
    std::string name = stringField (it, "name", "");

    auto parseVec3 = [&] (const char* fieldName, const glm::vec3& defaultValue) {
	return vec3Field (it, fieldName, defaultValue);
    };

    auto parseVec2 = [&] (const char* fieldName, const glm::vec2& defaultValue) -> glm::vec2 {
	const auto fieldIt = it.find (fieldName);
	if (fieldIt == it.end ()) {
	    return defaultValue;
	}
	if (fieldIt->is_string ()) {
	    return it.optional (fieldName, defaultValue);
	}
	if (fieldIt->is_array () && fieldIt->size () >= 2) {
	    return { (*fieldIt)[0].get<float> (), (*fieldIt)[1].get<float> () };
	}
	return defaultValue;
    };

    // layerimage defaults: colour from the image, speed 0.1..0.2 of the pixel's motion
    const bool image = name == "layerimage";
    const auto optionalVec3 = [&it, &parseVec3] (const char* field) -> std::optional<glm::vec3> {
	return it.find (field) != it.end () ? std::optional (parseVec3 (field, glm::vec3 (0.0f))) : std::nullopt;
    };

    try {
	return ParticleEmitter {
	    .id = it.optional ("id", -1),
	    .name = name,
	    .directions = optionalVec3 ("directions"),
	    .distanceMin = parseVec3 ("distancemin", glm::vec3 (0.0f, 0.0f, 0.0f)),
	    .distanceMax = optionalVec3 ("distancemax"),
	    .origin = parseVec3 ("origin", glm::vec3 (0.0f)),
	    .sign = parseVec3 ("sign", glm::vec3 (0.0f)),
	    .instantaneous = it.optional ("instantaneous", 0u),
	    .speedMin = it.optional ("speedmin", image ? 0.1f : 0.0f),
	    .speedMax = it.optional ("speedmax", image ? 0.2f : 0.0f),
	    .rate = it.optional ("rate", 10.0f),
	    .controlPoint = it.optional ("controlpoint", 0),
	    .flags = it.optional ("flags", image ? 0x10000u : 0u),
	    .cone = it.optional ("cone", 0.0f),
	    .delay = it.optional ("delay", 0.0f),
	    .duration = it.optional ("duration", 0.0f),
	    .audioProcessingBounds = parseVec2 ("audioprocessingbounds", glm::vec2 (0.8f, 1.0f)),
	    .audioProcessingExponent = it.optional ("audioprocessingexponent", 2.0f),
	    .audioProcessingFrequencyStart = it.optional ("audioprocessingfrequencystart", 0),
	    .audioProcessingFrequencyEnd = it.optional ("audioprocessingfrequencyend", 1),
	    .audioProcessingMode = it.optional ("audioprocessingmode", 0),
	    .minPeriodicDelay = it.optional ("minperiodicdelay", 1.0f),
	    .maxPeriodicDelay = it.optional ("maxperiodicdelay", 2.0f),
	    .minPeriodicDuration = it.optional ("minperiodicduration", 2.0f),
	    .maxPeriodicDuration = it.optional ("maxperiodicduration", 3.0f),
	    .maxToEmitPerPeriod = it.optional ("maxtoemitperperiod", 0),
	    .offsetMin = optionalVec3 ("offsetmin"),
	    .offsetMax = optionalVec3 ("offsetmax"),
	    .pathStart = unitInterval (it.optional ("start", 0.0f)),
	    .pathEnd = unitInterval (it.optional ("end", 1.0f)),
	    .pathExponent = std::max (it.optional ("exponent", 1.0f), 0.0001f),
	    .sequenceCount = std::max (it.optional ("sequencecount", 32.0f), 1.0f),
	    .sequential = it.optional ("sequential", false),
	    .sequenceMirror = it.optional<std::string> ("limitbehavior", "repeat") == "mirror",
	    .pathDirection = pathDirection (parseVec3 ("direction", glm::vec3 (1.0f, 0.0f, 0.0f))),
	};
    } catch (nlohmann::json::exception& e) {
	sLog.error ("Error parsing emitter: ", e.what ());
	sLog.error ("Emitter JSON: ", it.dump ());
	throw;
    }
}

namespace {
// WE 2.9: size 1, lifetime 2, color 4, speed 8
uint32_t disabledOverrideFlags (const JSON& it) {
    const auto disabled = it.optional ("disabledinstanceoverrides", 0u);

    return ((disabled & 1) != 0 ? 0x80u : 0u) | ((disabled & 2) != 0 ? 0x40u : 0u) | ((disabled & 4) != 0 ? 0x8u : 0u)
	| ((disabled & 8) != 0 ? 0x10u : 0u);
}
}

ParticleInitializerUniquePtr ObjectParser::parseParticleInitializer (const JSON& it, const Properties& properties) {
    using Factory = ParticleInitializerUniquePtr (*) (const JSON&, const Properties&);

    static const std::map<std::string, Factory, std::less<>> factories = {
	{ "colorrandom",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      // read as plain numbers, CParticle divides them by 255 like WE does ("1 1 1" is nearly black)
	      return std::make_unique<ColorRandomInitializer> (
		  it.user ("min", properties, glm::vec3 (0.0f)), it.user ("max", properties, glm::vec3 (255.0f)),
		  it.user ("exponent", properties, 1.0f)
	      );
	  } },
	{ "sizerandom",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      // min and max default to 5 and 50 in 2D scenes, 0.001 and 1 in 3D ones, CParticle picks
	      return std::make_unique<SizeRandomInitializer> (
		  userIfSet (it, "min", properties), userIfSet (it, "max", properties),
		  it.user ("exponent", properties, 1.0f)
	      );
	  } },
	{ "alpharandom",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      return std::make_unique<AlphaRandomInitializer> (
		  it.user ("min", properties, 0.05f), it.user ("max", properties, 1.0f),
		  it.user ("exponent", properties, 1.0f)
	      );
	  } },
	{ "lifetimerandom",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      return std::make_unique<LifetimeRandomInitializer> (
		  it.user ("min", properties, 0.0f), it.user ("max", properties, 1.0f),
		  it.user ("exponent", properties, 1.0f)
	      );
	  } },
	{ "velocityrandom",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      // defaults differ between 2D and 3D scenes, CParticle picks them
	      return std::make_unique<VelocityRandomInitializer> (
		  userIfSet (it, "min", properties), userIfSet (it, "max", properties),
		  it.user ("exponent", properties, 1.0f)
	      );
	  } },
	{ "rotationrandom",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      return std::make_unique<RotationRandomInitializer> (
		  rotationBound (it, "min", properties, glm::vec3 (0.0f)),
		  rotationBound (it, "max", properties, glm::vec3 (0.0f, 0.0f, glm::two_pi<float> ())),
		  it.user ("exponent", properties, 1.0f)
	      );
	  } },
	{ "angularvelocityrandom",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      return std::make_unique<AngularVelocityRandomInitializer> (
		  it.user ("min", properties, glm::vec3 (0.0f, 0.0f, -5.0f)),
		  it.user ("max", properties, glm::vec3 (0.0f, 0.0f, 5.0f)), it.user ("exponent", properties, 1.0f)
	      );
	  } },
	{ "turbulentvelocityrandom",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      // speedmin and speedmax default to 100 and 250 in 2D scenes, 0.5 and 1 in 3D ones,
	      // CParticle picks
	      return std::make_unique<TurbulentVelocityRandomInitializer> (
		  userIfSet (it, "speedmin", properties), userIfSet (it, "speedmax", properties),
		  it.user ("scale", properties, 1.0f), it.user ("offset", properties, 0.0f),
		  it.user ("forward", properties, glm::vec3 (0.0f, 1.0f, 0.0f)),
		  it.user ("timescale", properties, 1.0f), it.user ("phasemin", properties, 0.0f),
		  it.user ("phasemax", properties, 0.1f), it.user ("right", properties, glm::vec3 (0.0f, 0.0f, 1.0f)),
		  it.user ("audioprocessingmode", properties, 0),
		  it.user ("audioprocessingbounds", properties, glm::vec2 (0.8f, 1.0f)),
		  it.user ("audioprocessingexponent", properties, 2.0f),
		  it.user ("audioprocessingfrequencystart", properties, 0),
		  it.user ("audioprocessingfrequencyend", properties, 1)
	      );
	  } },
	{ "inheritinitialvaluefromevent",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      return std::make_unique<InheritInitialValueFromEventInitializer> (
		  parseParticleEventInput (it, ParticleEventInput::SetColor)
	      );
	  } },
	{ "inheritcontrolpointvelocity",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      return std::make_unique<InheritControlPointVelocityInitializer> (
		  it.optional ("controlpoint", 0), it.user ("min", properties, 0.1f), it.user ("max", properties, 0.2f)
	      );
	  } },
	{ "mapsequencearoundcontrolpoint",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      const auto vector = [&it] (const std::string& key, glm::vec3 fallback) {
		  const auto value = it.optional (key);
		  return value.has_value () && value->is_string () ? parseFloats (value->get<std::string> ())
								   : fallback;
	      };
	      const glm::vec3 bounds = vector ("bounds", glm::vec3 (0.0f, 1.0f, 0.0f));
	      return std::make_unique<MapSequenceAroundControlPointInitializer> (
		  it.optional ("count", 32.0f), glm::vec2 (bounds),
		  it.optional<std::string> ("limitbehavior", "repeat") == "mirror",
		  controlPointIndex (it, "controlpoint", 0), vector ("speedmin", glm::vec3 (0.0f)),
		  vector ("speedmax", glm::vec3 (0.0f)), vector ("axis", glm::vec3 (0.0f, 0.0f, 1.0f)),
		  it.optional ("flags", 0u)
	      );
	  } },
	{ "hsvcolorrandom",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      return std::make_unique<HsvColorRandomInitializer> (
		  it.user ("huemin", properties, 0.0f), it.user ("huemax", properties, 1.0f),
		  std::max (0, it.optional ("huesteps", 6)), it.user ("saturationmin", properties, 0.5f),
		  it.user ("saturationmax", properties, 1.0f), it.user ("valuemin", properties, 0.5f),
		  it.user ("valuemax", properties, 1.0f)
	      );
	  } },
	{ "colorlist",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      return std::make_unique<ColorListInitializer> (
		  parseColorList (it), it.user ("huenoise", properties, 0.0f),
		  it.user ("saturationnoise", properties, 0.0f), it.user ("valuenoise", properties, 0.0f)
	      );
	  } },
	{ "positionoffsetrandom",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      // octaves clamped to 1..8
	      const int octaves = it.optional ("octaves", 6);
	      return std::make_unique<PositionOffsetRandomInitializer> (
		  userIfSet (it, "directions", properties), it.user ("sign", properties, glm::vec3 (0.0f)),
		  userIfSet (it, "scale", properties), userIfSet (it, "distance", properties),
		  it.user ("timescale", properties, 1.0f), octaves >= 8 ? 8 : (octaves == 0 ? 1 : octaves)
	      );
	  } },
	{ "mapsequencebetweencontrolpoints",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      glm::vec2 bounds (0.0f, 1.0f);
	      const auto boundsIt = it.optional ("bounds");
	      if (boundsIt.has_value () && boundsIt->is_string ()) {
		  const glm::vec3 parsed = parseRemapRange (it, "bounds", 0.0f);
		  bounds = glm::vec2 (parsed.x, parsed.y);
	      }
	      return std::make_unique<MapSequenceBetweenControlPointsInitializer> (
		  it.optional ("count", 32.0f), bounds,
		  it.optional<std::string> ("limitbehavior", "repeat") == "mirror",
		  controlPointIndex (it, "controlpointstart", 0), controlPointIndex (it, "controlpointend", 1),
		  it.optional ("flags", 0u), it.user ("arcamount", properties, 0.3f),
		  it.user ("arcdirection", properties, glm::vec3 (0.0f, 1.0f, 0.0f)),
		  it.user ("sizereductionamount", properties, 0.9f)
	      );
	  } },
	{ "remapinitialvalue",
	  [] (const JSON& it, const Properties& properties) -> ParticleInitializerUniquePtr {
	      return std::make_unique<RemapInitialValueInitializer> (parseRemap (it, "maxlifetime"));
	  } },
    };

    const auto found = factories.find (it.optional<std::string> ("name", ""));

    auto result = found != factories.end () ? found->second (it, properties) : nullptr;

    if (result != nullptr) {
	result->overrideFlags = disabledOverrideFlags (it);
    }

    return result;
}

ParticleOperatorUniquePtr ObjectParser::parseParticleOperator (const JSON& it, const Properties& properties) {
    using Factory = ParticleOperatorUniquePtr (*) (const std::string&, const JSON&, const Properties&);

    static const Factory make_movement
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<MovementOperator> (
	    it.user ("drag", properties, 0.0f), it.user ("gravity", properties, glm::vec3 (0.0f)),
	    it.optional ("flags", 0u), it.user ("gravityspeedlimit", properties, 0.0f)
	);
    };

    static const Factory make_movementpath
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	const auto clampInt = [&it] (const char* key, int high) { return std::clamp (it.optional (key, 0), 0, high); };
	return std::make_unique<MovementPathOperator> (
	    it.user ("drag", properties, 0.0f), it.user ("gravity", properties, glm::vec3 (0.0f)),
	    it.optional ("flags", 0u), unitInterval (it.user ("start", properties, 0.0f)->value->getFloat ()),
	    unitInterval (it.user ("end", properties, 1.0f)->value->getFloat ()),
	    it.user ("speedmin", properties, 100.0f)->value->getFloat (),
	    it.user ("speedmax", properties, 100.0f)->value->getFloat (),
	    it.user ("laps", properties, 1.0f)->value->getFloat (), clampInt ("travelmode", 2), clampInt ("mode", 1),
	    clampInt ("endbehavior", 5)
	);
    };

    static const Factory make_forcepath
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<ForcePathOperator> (
	    it.user ("strength", properties, 10.0f), it.user ("attraction", properties, 10.0f),
	    std::max (it.user ("damping", properties, 0.0f)->value->getFloat (), 0.0f),
	    std::max (it.user ("radius", properties, 0.0f)->value->getFloat (), 0.0f),
	    unitInterval (it.user ("start", properties, 0.0f)->value->getFloat ()),
	    unitInterval (it.user ("end", properties, 1.0f)->value->getFloat ())
	);
    };

    static const Factory make_angularmovement
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<AngularMovementOperator> (
	    it.user ("drag", properties, 0.0f), it.user ("force", properties, glm::vec3 (0.0f)), parseBlendWindow (it)
	);
    };

    static const Factory make_alphafade
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<AlphaFadeOperator> (
	    it.user ("fadeintime", properties, 0.5f), it.user ("fadeouttime", properties, 0.5f)
	);
    };

    static const Factory make_sizechange
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<SizeChangeOperator> (
	    it.user ("starttime", properties, 0.0f), it.user ("endtime", properties, 1.0f),
	    it.user ("startvalue", properties, 1.0f), it.user ("endvalue", properties, 0.0f)
	);
    };

    static const Factory make_alphachange
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<AlphaChangeOperator> (
	    it.user ("starttime", properties, 0.0f), it.user ("endtime", properties, 1.0f),
	    it.user ("startvalue", properties, 1.0f), it.user ("endvalue", properties, 0.0f)
	);
    };

    static const Factory make_colorchange
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<ColorChangeOperator> (
	    it.user ("starttime", properties, 0.0f), it.user ("endtime", properties, 1.0f),
	    it.user ("startvalue", properties, glm::vec3 (1.0f)), it.user ("endvalue", properties, glm::vec3 (0.0f))
	);
    };

    static const Factory make_turbulence
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<TurbulenceOperator> (
	    userIfSet (it, "scale", properties), userIfSet (it, "speedmin", properties),
	    userIfSet (it, "speedmax", properties), userIfSet (it, "timescale", properties),
	    userIfSet (it, "mask", properties), it.user ("phasemin", properties, 0.0f),
	    it.user ("phasemax", properties, 0.0f), it.user ("audioprocessingmode", properties, 0),
	    it.user ("audioprocessingbounds", properties, glm::vec2 (0.8f, 1.0f)),
	    it.user ("audioprocessingexponent", properties, 2.0f),
	    it.user ("audioprocessingfrequencystart", properties, 0),
	    it.user ("audioprocessingfrequencyend", properties, 1), parseBlendWindow (it)
	);
    };

    static const Factory make_vortex
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<VortexOperator> (
	    name == "vortex_v2", controlPointIndex (it, "controlpoint", 0), it.optional ("flags", 0),
	    it.user ("axis", properties, glm::vec3 (0.0f, 0.0f, 1.0f)),
	    it.user ("offset", properties, glm::vec3 (0.0f)), userIfSet (it, "distanceinner", properties),
	    userIfSet (it, "distanceouter", properties), userIfSet (it, "speedinner", properties),
	    it.user ("speedouter", properties, 0.0f), it.user ("centerforce", properties, 1.0f),
	    userIfSet (it, "ringradius", properties), userIfSet (it, "ringwidth", properties),
	    userIfSet (it, "ringpulldistance", properties), userIfSet (it, "ringpullforce", properties),
	    it.user ("audioprocessingmode", properties, 0),
	    it.user ("audioprocessingbounds", properties, glm::vec2 (0.8f, 1.0f)),
	    it.user ("audioprocessingexponent", properties, 2.0f),
	    it.user ("audioprocessingfrequencystart", properties, 0),
	    it.user ("audioprocessingfrequencyend", properties, 1), parseBlendWindow (it)
	);
    };

    static const Factory make_inheritvaluefromevent
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<InheritValueFromEventOperator> (
	    parseParticleEventInput (it, ParticleEventInput::SetColorOpacity),
	    glm::vec4 (
		it.optional ("blendinstart", 0.0f), it.optional ("blendinend", 0.0f),
		it.optional ("blendoutstart", 1.0f), it.optional ("blendoutend", 1.0f)
	    )
	);
    };

    static const Factory make_controlpointattract
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	// defaults. Its "offset" is loaded but never read by the operator
	return std::make_unique<ControlPointAttractOperator> (
	    controlPointIndex (it, "controlpoint", 0), it.optional ("flags", 2), userIfSet (it, "scale", properties),
	    userIfSet (it, "threshold", properties), userIfSet (it, "deletethreshold", properties),
	    it.user ("maxdownwardspeed", properties, 0.0f), it.user ("lift", properties, 0.0f), parseBlendWindow (it)
	);
    };

    static const Factory make_oscillatealpha
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<OscillateAlphaOperator> (
	    it.user ("frequencymin", properties, 1.0f), it.user ("frequencymax", properties, 10.0f),
	    it.user ("scalemin", properties, 0.0f), it.user ("scalemax", properties, 1.0f),
	    it.user ("phasemin", properties, 0.0f), it.user ("phasemax", properties, glm::two_pi<float> ()),
	    parseBlendWindow (it)
	);
    };

    static const Factory make_oscillatesize
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<OscillateSizeOperator> (
	    it.user ("frequencymin", properties, 1.0f), it.user ("frequencymax", properties, 10.0f),
	    it.user ("scalemin", properties, 0.8f), it.user ("scalemax", properties, 1.2f),
	    it.user ("phasemin", properties, 0.0f), it.user ("phasemax", properties, glm::two_pi<float> ()),
	    parseBlendWindow (it)
	);
    };

    static const Factory make_oscillateposition
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<OscillatePositionOperator> (
	    it.user ("frequencymin", properties, 1.0f), it.user ("frequencymax", properties, 5.0f),
	    it.user ("scalemin", properties, 0.0f), userIfSet (it, "scalemax", properties),
	    it.user ("phasemin", properties, 0.0f), it.user ("phasemax", properties, glm::two_pi<float> ()),
	    it.user ("mask", properties, glm::vec3 (1.0f, 1.0f, 0.0f)), parseBlendWindow (it),
	    it.optional ("onlywhenmoving", false)
	);
    };

    static const Factory make_capvelocity
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<CapVelocityOperator> (userIfSet (it, "maxspeed", properties), parseBlendWindow (it));
    };

    static const Factory make_boids
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<BoidsOperator> (
	    userIfSet (it, "separationthreshold", properties), userIfSet (it, "neighborthreshold", properties),
	    userIfSet (it, "maxspeed", properties), it.user ("separationfactor", properties, 15.0f),
	    it.user ("alignmentfactor", properties, 1.0f), it.user ("cohesionfactor", properties, 2.0f),
	    it.optional ("flags", 1u)
	);
    };

    static const Factory make_remapvalue
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<RemapValueOperator> (parseRemap (it, "lifetimefraction"), parseBlendWindow (it));
    };

    static const Factory make_maintaindistancetocontrolpoint
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<MaintainDistanceToControlPointOperator> (
	    controlPointIndex (it, "controlpoint", 0), userIfSet (it, "distance", properties),
	    it.user ("variablestrength", properties, 0.0f), parseBlendWindow (it)
	);
    };

    static const Factory make_maintaindistancebetweencontrolpoints
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<MaintainDistanceBetweenControlPointsOperator> (
	    controlPointIndex (it, "controlpointstart", 0), controlPointIndex (it, "controlpointend", 1),
	    parseBlendWindow (it)
	);
    };

    static const Factory make_reducemovementnearcontrolpoint
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	return std::make_unique<ReduceMovementNearControlPointOperator> (
	    controlPointIndex (it, "controlpoint", 0), userIfSet (it, "distanceinner", properties),
	    userIfSet (it, "distanceouter", properties), it.user ("reductioninner", properties, 100.0f),
	    it.user ("reductionouter", properties, 0.0f), parseBlendWindow (it)
	);
    };

    static const Factory make_collisionplane
	= [] (const std::string& name, const JSON& it, const Properties& properties) -> ParticleOperatorUniquePtr {
	static constexpr const char* behaviors[] = { "bounce", "slide", "stop", "delete" };
	static const std::map<std::string, ParticleCollisionShape, std::less<>> shapes = {
	    { "collisionsphere", ParticleCollisionShape::Sphere },
	    { "collisionbox", ParticleCollisionShape::Box },
	    { "collisionbounds", ParticleCollisionShape::Bounds },
	    { "collisionquad", ParticleCollisionShape::Quad },
	    { "collisionmodel", ParticleCollisionShape::Model },
	    { "collisionmodelstatic", ParticleCollisionShape::StaticModel },
	};
	const auto knownShape = shapes.find (name);
	const ParticleCollisionShape shape
	    = knownShape != shapes.end () ? knownShape->second : ParticleCollisionShape::Plane;

	// anything but slide, stop or delete bounces
	ParticleCollisionBehavior behavior = ParticleCollisionBehavior::Bounce;
	const auto behaviorName = it.optional<std::string> ("collisionbehavior", "bounce");
	for (size_t i = 0; i < std::size (behaviors); i++) {
	    if (behaviorName == behaviors[i]) {
		behavior = static_cast<ParticleCollisionBehavior> (i);
	    }
	}

	auto result = std::make_unique<CollisionOperator> (
	    shape, behavior, it.user ("bouncefactor", properties, 0.5f), it.optional ("flags", 0u),
	    controlPointIndex (it, "controlpoint", 0), it.user ("plane", properties, glm::vec3 (0.0f, 1.0f, 0.0f)),
	    userIfSet (it, "distance", properties), userIfSet (it, "origin", properties),
	    userIfSet (it, "radius", properties), it.user ("forward", properties, glm::vec3 (0.0f, 0.0f, 1.0f)),
	    userIfSet (it, "size", properties)
	);

	// "precise" (the default) checks every frame
	if (shape == ParticleCollisionShape::StaticModel) {
	    const auto precision = it.optional<std::string> ("collisionprecision", "precise");
	    result->precision = precision == "medium" ? 0.1f : precision == "coarse" ? 0.5f : 0.0f;
	}

	return result;
    };

    static const std::map<std::string, Factory> table = {
	{ "movement", make_movement },
	{ "movementpath", make_movementpath },
	{ "forcepath", make_forcepath },
	{ "angularmovement", make_angularmovement },
	{ "alphafade", make_alphafade },
	{ "sizechange", make_sizechange },
	{ "alphachange", make_alphachange },
	{ "colorchange", make_colorchange },
	{ "turbulence", make_turbulence },
	{ "vortex", make_vortex },
	{ "vortex_v2", make_vortex },
	{ "inheritvaluefromevent", make_inheritvaluefromevent },
	{ "controlpointattract", make_controlpointattract },
	{ "oscillatealpha", make_oscillatealpha },
	{ "oscillatesize", make_oscillatesize },
	{ "oscillateposition", make_oscillateposition },
	{ "capvelocity", make_capvelocity },
	{ "boids", make_boids },
	{ "remapvalue", make_remapvalue },
	{ "maintaindistancetocontrolpoint", make_maintaindistancetocontrolpoint },
	{ "maintaindistancebetweencontrolpoints", make_maintaindistancebetweencontrolpoints },
	{ "reducemovementnearcontrolpoint", make_reducemovementnearcontrolpoint },
	{ "collisionplane", make_collisionplane },
	{ "collisionsphere", make_collisionplane },
	{ "collisionbox", make_collisionplane },
	{ "collisionbounds", make_collisionplane },
	{ "collisionquad", make_collisionplane },
	{ "collisionmodel", make_collisionplane },
	{ "collisionmodelstatic", make_collisionplane },
    };

    const auto name = it.optional<std::string> ("name", "");
    const auto factory = table.find (name);

    auto result = factory != table.end () ? factory->second (name, it, properties) : nullptr;

    if (result != nullptr) {
	result->overrideFlags = disabledOverrideFlags (it);
    }

    return result;
}

ParticleRenderer ObjectParser::parseParticleRenderer (const JSON& it) {
    std::string name;
    const auto nameIt = it.find ("name");
    if (nameIt != it.end () && nameIt->is_string ()) {
	name = nameIt->get<std::string> ();
    }

    float subdivisionDefault = (name == "rope") ? 4.0f : 1.0f;
    float lengthDefault = (name == "ropetrail") ? 1.0f : 0.05f;

    // read for every renderer type: "orientation" defaults to "screen", anything but "upright" and
    // "fixed" is screen too; "axis" "0 0 0" becomes y up
    const auto orientation = it.optional<std::string> ("orientation", "screen");
    const auto axisIt = it.find ("axis");
    glm::vec3 axis
	= axisIt != it.end () && axisIt->is_string () ? parseFloats (axisIt->get<std::string> ()) : glm::vec3 (0.0f);
    glm::vec3 axisUp (0.0f, 0.0f, -1.0f);

    axis = axis == glm::vec3 (0.0f) ? glm::vec3 (0.0f, 1.0f, 0.0f) : glm::normalize (axis);

    if (axis.x != 0.0f || axis.z != 0.0f) {
	axisUp = glm::normalize (glm::cross (axis, glm::vec3 (axis.z, 0.0f, -axis.x)));
    }

    return ParticleRenderer {
	.name = name,
	.length = it.optional ("length", lengthDefault),
	.maxLength = it.optional ("maxlength", 10.0f),
	.minLength = it.optional ("minlength", 0.0f),
	.subdivision = it.optional ("subdivision", subdivisionDefault),
	.segments = it.optional ("segments", 4.0f),
	.uvScale = it.optional ("uvscale", 1.0f),
	.uvScrolling = it.optional ("uvscrolling", false),
	.uvSmoothing = it.optional ("uvsmoothing", true),
	.fadeAlpha = it.optional ("fadealpha", false),
	.fadeSize = it.optional ("fadesize", false),
	.orientation = orientation == "upright" ? 1
	    : orientation == "fixed"            ? 2
						: 0,
	.axis = axis,
	.axisUp = axisUp,
	.orientationFlag = (it.optional ("flags", 0) & 1) != 0,
    };
}

ParticleEventInput ObjectParser::parseParticleEventInput (const JSON& it, ParticleEventInput fallback) {
    static constexpr const char* names[] = {
	"setcolor",           "multiplycolor",      "setopacity",
	"multiplyopacity",    "setcoloropacity",    "multiplycoloropacity",
	"setvelocity",        "addvelocity",        "setsize",
	"multiplysize",       "setrotation",        "addrotation",
	"setangularvelocity", "addangularvelocity",
    };

    const auto inputIt = it.find ("input");
    if (inputIt == it.end () || !inputIt->is_string ()) {
	return fallback;
    }

    const std::string input = inputIt->get<std::string> ();
    for (size_t i = 0; i < std::size (names); i++) {
	if (input == names[i]) {
	    return static_cast<ParticleEventInput> (i);
	}
    }

    sLog.error ("Unknown particle event input ", input);
    return fallback;
}

ParticleControlPoint ObjectParser::parseParticleControlPoint (const JSON& it) {
    glm::vec3 offset (0.0f);
    const auto offsetIt = it.find ("offset");
    if (offsetIt != it.end ()) {
	if (offsetIt->is_string ()) {
	    std::string offsetStr = offsetIt->get<std::string> ();
	    std::istringstream iss (offsetStr);
	    iss >> offset.x >> offset.y >> offset.z;
	} else {
	    try {
		offset = it.optional ("offset", glm::vec3 (0.0f));
	    } catch (...) {
		offset = glm::vec3 (0.0f);
	    }
	}
    }

    return ParticleControlPoint {
	.id = it.optional ("id", -1),
	.flags = it.optional ("flags", 0u),
	.offset = offset,
	.lockToPointer = it.optional ("locktopointer", false),
	.parentControlPoint = it.optional ("parentcontrolpoint", 0),
    };
}

ParticleChild ObjectParser::parseParticleChild (
    const JSON& it, const JSON& owner, const Project& project, const ObjectData& ownerBase, size_t index, int depth
) {
    ParticleChildType type = ParticleChildType::Static;
    std::string typeName = "static";
    if (const auto typeIt = it.find ("type"); typeIt != it.end () && typeIt->is_string ()) {
	typeName = typeIt->get<std::string> ();
    }
    if (typeName == "eventfollow") {
	type = ParticleChildType::EventFollow;
    } else if (typeName == "eventspawn") {
	type = ParticleChildType::EventSpawn;
    } else if (typeName == "eventdeath") {
	type = ParticleChildType::EventDeath;
    } else if (typeName != "static") {
	sLog.error ("Unknown particle child type ", typeName, ", treating it as static");
    }

    std::string name = stringField (it, "name", "");

    auto parseVec3 = [&] (const char* fieldName, const glm::vec3& defaultValue) {
	return vec3Field (it, fieldName, defaultValue);
    };

    const glm::vec3 angles = parseVec3 ("angles", glm::vec3 (0.0f));
    const glm::vec3 origin = parseVec3 ("origin", glm::vec3 (0.0f));
    const glm::vec3 scale = parseVec3 ("scale", glm::vec3 (1.0f));

    // WE's row vector matrix: rotation rows from z/y/x angles, each row scaled by its scale component, origin last
    const float cz = std::cos (angles.z), sz = std::sin (angles.z);
    const float cy = std::cos (angles.y), sy = std::sin (angles.y);
    const float cx = std::cos (angles.x), sx = std::sin (angles.x);
    const glm::vec3 row0 (cy * cz, cy * sz, -sy);
    const glm::vec3 row1 (sy * cz * sx - cx * sz, sy * sz * sx + cx * cz, sx * cy);
    const glm::vec3 row2 (sx * sz + sy * cx * cz, sy * cx * sz - sx * cz, cx * cy);
    const glm::mat4 weTransform (
	glm::vec4 (row0 * scale.x, 0.0f), glm::vec4 (row1 * scale.y, 0.0f), glm::vec4 (row2 * scale.z, 0.0f),
	glm::vec4 (origin, 1.0f)
    );

    JSON childObject = JSON::object ();
    childObject["particle"] = name;
    if (const auto overrideIt = owner.find ("instanceoverride"); overrideIt != owner.end ()) {
	childObject["instanceoverride"] = *overrideIt;
    }

    // a stable id of its own keeps its random seed (LWE_FIXED_TIMESTEP) apart from the owner's
    const uint32_t hashed
	= (static_cast<uint32_t> (ownerBase.id) * 31u + static_cast<uint32_t> (index) + 1u) * 2654435761u;

    ParticleUniquePtr particle = nullptr;
    if (!name.empty ()) {
	try {
	    particle = parseParticle (
		childObject, project,
		ObjectData {
		    .id = -1 - static_cast<int> (hashed & 0x3FFFFFFFu),
		    .name = ownerBase.name + " > " + name,
		    .dependencies = {},
		    .parent = std::nullopt,
		    .attachment = std::nullopt,
		    .sortOrder = std::nullopt,
		    .sortOrderValue = Builders::UserSettingBuilder::fromValue (0),
		    .origin = Builders::UserSettingBuilder::fromValue (glm::vec3 (0.0f)),
		    .groupScale = Builders::UserSettingBuilder::fromValue (glm::vec3 (1.0f)),
		    .groupAngles = Builders::UserSettingBuilder::fromValue (glm::vec3 (0.0f)),
		    .visible = Builders::UserSettingBuilder::fromValue (true),
		    .groupParallaxDepth = Builders::UserSettingBuilder::fromValue (glm::vec2 (1.0f)),
		    .solid = Builders::UserSettingBuilder::fromValue (true),
		    .disablePropagation = Builders::UserSettingBuilder::fromValue (false),
		    .perspective = Builders::UserSettingBuilder::fromValue (false),
		},
		depth
	    );
	} catch (const std::exception& e) {
	    sLog.error ("Cannot load child particle ", name, ": ", e.what ());
	}

	if (particle != nullptr && particle->material == nullptr) {
	    sLog.error ("Child particle ", name, " has no material, skipping it");
	    particle = nullptr;
	}
    }

    return ParticleChild {
	.type = type,
	.name = name,
	.maxCount = it.optional ("maxcount", 10),
	.probability = it.optional ("probability", 1.0f),
	.flags = it.optional ("flags", 0u),
	.controlPointStartIndex = it.optional ("controlpointstartindex", 0),
	.transform = weTransform,
	.particle = std::move (particle),
    };
}

ParticleInstanceOverride ObjectParser::parseParticleInstanceOverride (const JSON& it, const Properties& properties) {
    auto result = ParticleInstanceOverride {
	.enabled = it.user ("enabled", properties, true),
	.alpha = it.user ("alpha", properties, 1.0f),
	.size = it.user ("size", properties, 1.0f),
	.lifetime = it.user ("lifetime", properties, 1.0f),
	.rate = it.user ("rate", properties, 1.0f),
	.speed = it.user ("speed", properties, 1.0f),
	.count = it.user ("count", properties, 1.0f),
	.brightness = it.user ("brightness", properties, 1.0f),
	.color = it.user ("color", properties, glm::vec3 (1.0f)),
	.colorn = it.user ("colorn", properties, glm::vec3 (1.0f)),
	.hasColor = it.optional ("colorn").has_value () || it.optional ("color").has_value (),
    };

    for (size_t i = 0; i < result.controlPoints.size (); i++) {
	result.controlPoints[i] = userIfSet (it, "controlpoint" + std::to_string (i), properties);
	result.controlPointAngles[i] = userIfSet (it, "controlpointangle" + std::to_string (i), properties);
    }

    // WE converts the legacy 0-255 "color" into colorn on load (replacing any colorn) and only reads colorn after
    if (it.optional ("color").has_value ()) {
	result.colorn = Builders::UserSettingBuilder::fromValue (result.color->value->getVec3 () / 255.0f);
    }

    return result;
}
