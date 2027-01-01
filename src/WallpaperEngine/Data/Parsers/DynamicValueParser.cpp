#include "DynamicValueParser.h"

#include <cmath>
#include <cstdlib>
#include <optional>
#include <sstream>

#include "UserSettingParser.h"
#include "WallpaperEngine/Data/Model/DynamicValue.h"
#include "WallpaperEngine/Data/Utils/FloatCompare.h"

using namespace WallpaperEngine::Data::Parsers;

namespace {
// free-form text is space-separated too, so every token has to be a number to count as a vector
bool isNumericVector (const std::string& str) {
    std::istringstream stream (str);
    std::string token;
    int count = 0;

    while (stream >> token) {
	char* end = nullptr;
	std::strtof (token.c_str (), &end);

	if (end == token.c_str () || *end != '\0') {
	    return false;
	}

	count++;
    }

    return count >= 2;
}

// a "relative" animation becomes absolute at load by adding the property's value to c0..c2, only for a
// three part string value
std::optional<glm::vec3> relativeAnimationBase (const json& value) {
    if (!value.is_string ()) {
	return std::nullopt;
    }

    const auto& str = value.get_ref<const std::string&> ();
    const char* cursor = str.c_str ();
    glm::vec3 base;

    if (*cursor == '\0') {
	return std::nullopt;
    }

    for (int component = 0; component < 2; component++) {
	base[component] = static_cast<float> (std::strtod (cursor, nullptr));

	while (*cursor != '\0' && *cursor != ' ') {
	    cursor++;
	}

	if (*cursor == '\0') {
	    return std::nullopt;
	}

	while (*cursor == ' ') {
	    cursor++;
	}
    }

    base[2] = static_cast<float> (std::strtod (cursor, nullptr));

    return base;
}

std::optional<std::string> stringOption (const json& options, const char* key) {
    const auto it = options.find (key);

    return it != options.end () && it->is_string () ? std::optional (it->get<std::string> ()) : std::nullopt;
}

std::optional<float> numberOption (const json& options, const char* key) {
    const auto it = options.find (key);

    return it != options.end () && it->is_number () ? std::optional (it->get<float> ()) : std::nullopt;
}

std::optional<bool> boolOption (const json& options, const char* key) {
    const auto it = options.find (key);

    return it != options.end () && it->is_boolean () ? std::optional (it->get<bool> ()) : std::nullopt;
}

PropertyAnimation::Mode animationMode (const std::string& mode) {
    if (mode == "loop") {
	return PropertyAnimation::Mode::Loop;
    }

    return mode == "mirror" ? PropertyAnimation::Mode::Mirror : PropertyAnimation::Mode::Single;
}

void readAnimationEvents (PropertyAnimation& animation, const json& events) {
    for (const auto& event : events) {
	if (!event.is_object ()) {
	    continue;
	}

	const auto frame = numberOption (event, "frame");
	const auto name = stringOption (event, "name");

	if (frame.has_value () && name.has_value ()) {
	    animation.events.push_back (AnimationEvent { .frame = *frame, .name = *name });
	}
    }
}

void readAnimationRelations (PropertyAnimation& animation, const json& options) {
    if (const auto it = options.find ("children"); it != options.end () && it->is_array ()) {
	for (const auto& child : *it) {
	    if (child.is_object () && child.contains ("key") && child["key"].is_string ()) {
		animation.children.push_back (child["key"].get<std::string> ());
	    }
	}
    }

    if (const auto it = options.find ("parent"); it != options.end () && it->is_object ()) {
	if (it->contains ("key") && (*it)["key"].is_string ()) {
	    animation.parent = (*it)["key"].get<std::string> ();
	}
    }
}

void readAnimationOptions (PropertyAnimation& animation, const json& options) {
    if (const auto name = stringOption (options, "name")) {
	animation.name = *name;
    }

    if (const auto fps = numberOption (options, "fps")) {
	animation.fps = *fps;
    }

    if (const auto length = numberOption (options, "length")) {
	animation.length = *length;
    }

    if (const auto mode = stringOption (options, "mode")) {
	animation.mode = animationMode (*mode);
	animation.timeOfDay = *mode == "timeofday";
    }

    if (const auto rate = numberOption (options, "rate"); rate.has_value () && std::isfinite (*rate)) {
	animation.rate = *rate;
    }

    if (const auto paused = boolOption (options, "startpaused")) {
	animation.startPaused = *paused;
    }

    if (const auto wrap = boolOption (options, "wraploop")) {
	animation.wrapLoop = *wrap;
    }

    if (const auto it = options.find ("events"); it != options.end () && it->is_array ()) {
	readAnimationEvents (animation, *it);
    }

    readAnimationRelations (animation, options);
}

std::shared_ptr<const PropertyAnimation> parseAnimation (const json& data, const json& value) {
    auto animation = std::make_shared<PropertyAnimation> ();

    // WE 2.9: a timeline linked to a global animation takes that one's clock, its own keyframes stay
    if (const auto scope = data.find ("scope"); scope != data.end () && scope->is_string () && *scope == "global") {
	const auto id = data.find ("globalanimation");
	animation->globalAnimation = id != data.end () && id->is_number_integer () ? id->get<int> () : -1;
    }

    for (size_t component = 0; component < animation->curves.size (); component++) {
	const auto curve = data.find ("c" + std::to_string (component));

	if (curve != data.end ()) {
	    animation->curves[component] = DynamicValueParser::parseKeyframes (*curve);
	}
    }

    if (data.contains ("relative")) {
	if (const auto base = relativeAnimationBase (value); base.has_value ()) {
	    for (int component = 0; component < 3; component++) {
		for (auto& key : animation->curves[component]) {
		    key.value += (*base)[component];
		}
	    }
	}
    }

    const auto options = data.find ("options");

    if (options != data.end () && options->is_object ()) {
	readAnimationOptions (*animation, *options);
    }

    if (animation->wrapLoop && !animation->globalAnimation.has_value ()) {
	for (auto& curve : animation->curves) {
	    DynamicValueParser::closeLoop (curve, static_cast<int> (animation->length));
	}
    }

    return animation;
}
}

std::shared_ptr<const PropertyAnimation> DynamicValueParser::parseGlobalAnimation (const json& data) {
    // WE: only an entry whose options have a positive integer "length" and a positive "fps" makes a timeline
    const auto options = data.find ("options");

    if (options == data.end () || !options->is_object ()) {
	return nullptr;
    }

    const auto length = options->find ("length");
    const auto fps = options->find ("fps");

    if (length == options->end () || !length->is_number_integer () || length->get<int> () <= 0 || fps == options->end ()
	|| !fps->is_number () || !std::isfinite (fps->get<float> ()) || fps->get<float> () <= 0.0f) {
	return nullptr;
    }

    auto animation = std::make_shared<PropertyAnimation> ();
    readAnimationOptions (*animation, *options);

    return animation;
}

std::vector<AnimationKeyframe> DynamicValueParser::parseKeyframes (const json& curve) {
    std::vector<AnimationKeyframe> keys;

    if (!curve.is_array ()) {
	return keys;
    }

    // a handle object without "enabled" counts as enabled, a disabled one collapses onto its key
    const auto readHandle = [] (const json& source, const char* name) {
	AnimationKeyframe::Handle handle;
	const auto it = source.find (name);

	if (it == source.end () || !it->is_object ()) {
	    return handle;
	}

	const auto enabled = it->find ("enabled");
	handle.enabled = enabled == it->end () || !enabled->is_boolean () || enabled->get<bool> ();

	if (!handle.enabled) {
	    return handle;
	}

	if (const auto x = it->find ("x"); x != it->end () && x->is_number ()) {
	    handle.x = x->get<float> ();
	}
	if (const auto y = it->find ("y"); y != it->end () && y->is_number ()) {
	    handle.y = y->get<float> ();
	}

	return handle;
    };

    int lastFrame = -1;

    for (const auto& key : curve) {
	if (!key.is_object ()) {
	    continue;
	}

	const auto frame = key.find ("frame");
	const auto value = key.find ("value");

	if (frame == key.end () || value == key.end () || !frame->is_number () || !value->is_number ()) {
	    continue;
	}

	// frames are whole numbers and only ever increase, anything else is dropped
	const int whole = static_cast<int> (frame->get<double> ());

	if (whole <= lastFrame) {
	    continue;
	}

	lastFrame = whole;

	const auto step = key.find ("step");
	const bool stepped = step != key.end () && step->is_boolean () && step->get<bool> ();

	keys.push_back (
	    AnimationKeyframe {
		.frame = static_cast<float> (whole),
		.value = value->get<float> (),
		.back = readHandle (key, "back"),
		.front = readHandle (key, "front"),
		.step = stepped,
	    }
	);
    }

    return keys;
}

void DynamicValueParser::closeLoop (std::vector<AnimationKeyframe>& keys, const int frameCount) {
    if (keys.size () <= 1) {
	return;
    }

    const AnimationKeyframe first = keys.front ();

    while (keys.size () > 1 && keys.back ().frame > static_cast<float> (frameCount)) {
	keys.pop_back ();
    }

    if (keys.size () <= 1) {
	return;
    }

    if (!WallpaperEngine::Data::Utils::sameFloat (keys.back ().frame, static_cast<float> (frameCount))) {
	keys.push_back (AnimationKeyframe { .frame = static_cast<float> (frameCount) });
    }

    // the closing key takes the first one's value, its back handle mirrors the first one's front handle
    auto& last = keys.back ();
    last.value = first.value;
    last.back = first.front.enabled
	? AnimationKeyframe::Handle { .enabled = true, .x = -first.front.x, .y = -first.front.y }
	: AnimationKeyframe::Handle { .enabled = false, .x = last.back.x, .y = last.back.y };
}

namespace {
void setNumberOrText (DynamicValue& value, const std::string& str) {
    std::size_t parsed = 0;

    try {
	const float f = std::stof (str, &parsed);

	if (parsed == str.size ()) {
	    value.update (f, DynamicValue::UpdateSource::Initialization);
	} else {
	    value.update (str, DynamicValue::UpdateSource::Initialization);
	}
    } catch (const std::exception&) {
	value.update (str, DynamicValue::UpdateSource::Initialization);
    }
}

void setFromString (DynamicValue& value, const json& valueIt, bool expectColor) {
    if (expectColor) {
	value.update (
	    WallpaperEngine::Data::Builders::ColorBuilder::parse (valueIt), DynamicValue::UpdateSource::Initialization
	);
	return;
    }

    const std::string str = valueIt;
    const int size = isNumericVector (str) ? WallpaperEngine::Data::Builders::VectorBuilder::preparseSize (str) : 1;

    if (size == 1) {
	setNumberOrText (value, str);
    } else if (size == 2) {
	value.update (static_cast<glm::vec2> (valueIt), DynamicValue::UpdateSource::Initialization);
    } else if (size == 3) {
	value.update (static_cast<glm::vec3> (valueIt), DynamicValue::UpdateSource::Initialization);
    } else {
	value.update (static_cast<glm::vec4> (valueIt), DynamicValue::UpdateSource::Initialization);
    }
}

void setInitialValue (DynamicValue& value, const json& valueIt, bool expectColor) {
    if (valueIt.is_string ()) {
	setFromString (value, valueIt, expectColor);
    } else if (valueIt.is_number_integer ()) {
	value.update (valueIt.get<int> (), DynamicValue::UpdateSource::Initialization);
    } else if (valueIt.is_number_float ()) {
	value.update (valueIt.get<float> (), DynamicValue::UpdateSource::Initialization);
    } else if (valueIt.is_boolean ()) {
	value.update (valueIt.get<bool> (), DynamicValue::UpdateSource::Initialization);
    } else if (valueIt.is_null ()) {
	value.update (DynamicValue::UpdateSource::Initialization);
    }
}
}

DynamicValueUniquePtr DynamicValueParser::parse (const json& data, const Properties& properties, bool expectColor) {
    auto value = std::make_unique<DynamicValue> ();
    auto valueIt = data;
    std::optional<std::string> scriptSource = std::nullopt;
    std::optional<json> scriptPropsJson = std::nullopt;

    if (data.is_object ()) {
	const auto user = data.optional ("user");
	const auto script = data.optional ("script");
	// WE reads "value" as an optional member: a binding without one keeps the
	// field's default and takes the property's value through the user binding
	valueIt = data.optional ("value").value_or (json (nullptr));

	if (script.has_value () && script->is_string ()) {
	    scriptSource = script->get<std::string> ();
	    scriptPropsJson = data.optional ("scriptproperties");
	}
    }

    setInitialValue (*value, valueIt, expectColor);

    if (data.is_object ()) {
	// a link to a global animation counts without keyframes of its own (live WE 2.9: the value stays, getAnimation
	// answers with the global timeline)
	if (const auto animation = data.find ("animation"); animation != data.end () && animation->is_object ()
	    && (animation->contains ("c0") || animation->value ("scope", json ()) == "global")) {
	    value->setAnimation (parseAnimation (*animation, valueIt));
	}
    }

    if (scriptSource.has_value ()) {
	std::map<std::string, UserSettingUniquePtr> scriptProps;

	if (scriptPropsJson.has_value () && scriptPropsJson->is_object ()) {
	    for (const auto& [key, propData] : scriptPropsJson->items ()) {
		scriptProps[key] = UserSettingParser::parse (propData, properties);
	    }
	}

	value->setProperties (std::move (scriptProps));
	value->setScriptSource (scriptSource.value ());
    }

    return value;
}