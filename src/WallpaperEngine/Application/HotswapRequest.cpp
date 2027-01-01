#include "HotswapRequest.h"
#include "WallpaperEngine/Data/Utils/Trim.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <functional>
#include <unordered_map>

#include "WallpaperEngine/Data/Utils/FiniteFloat.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Scripting/AnimationSystem.h"

using WallpaperEngine::Data::Utils::parseFiniteFloat;
using namespace WallpaperEngine::Application;

std::optional<Switch> WallpaperEngine::Application::parseSwitch (std::string_view value, bool allowToggle) {
    if (value == "on" || value == "1" || value == "true") {
	return Switch::On;
    }

    if (value == "off" || value == "0" || value == "false") {
	return Switch::Off;
    }

    if (allowToggle && value == "toggle") {
	return Switch::Toggle;
    }

    return std::nullopt;
}

bool WallpaperEngine::Application::resolveSwitch (Switch wanted, bool current) {
    return wanted == Switch::Toggle ? !current : wanted == Switch::On;
}

bool HotswapRequest::empty () const {
    const bool provided[] = {
	path.has_value (),
	prepare.has_value (),
	layersProvided,
	volume.has_value (),
	fps.has_value (),
	batteryFps.has_value (),
	idlePause.has_value (),
	lockPause.has_value (),
	xray.has_value (),
	scaling.has_value (),
	zoom.has_value (),
	offset.has_value (),
	alignment.has_value (),
	disableParallax.has_value (),
	expandCanvas.has_value (),
	repairAssets.has_value (),
	cornerColor.has_value (),
	imageAdjustmentsProvided,
	speed.has_value (),
	videoStart.has_value (),
	videoEnd.has_value (),
	videoSegments.has_value (),
	videoSeek.has_value (),
	audioScreen.has_value (),
	ambientVolume.has_value (),
	propertiesProvided,
	audioSensitivityProvided,
	soundVolumeProvided,
	effectsProvided,
	disableAnimations.has_value (),
	hwdec.has_value (),
	hrtf.has_value (),
	audioInput.has_value (),
	audioInputVolume.has_value (),
	audioInputThreshold.has_value (),
	transition.has_value (),
	windowSize.has_value (),
	timeline.has_value (),
	transitionDuration.has_value (),
	pause.has_value (),
	mute.has_value (),
	next,
    };

    return std::none_of (std::begin (provided), std::end (provided), [] (bool given) { return given; });
}

namespace {
struct Line {
    HotswapRequest& request;
    const std::string& key;
    const std::string& value;
};

using Handler = std::function<void (const Line&)>;
using Table = std::unordered_map<std::string, Handler>;

std::string trimHotswapToken (const std::string& value) {
    return WallpaperEngine::Data::Utils::trim (value, " \t\n\v\f\r");
}

std::optional<Switch> switchOf (const Line& line, bool allowToggle = false) {
    const auto parsed = parseSwitch (line.value, allowToggle);

    if (!parsed.has_value ()) {
	sLog.error ("Hotswap: ignoring invalid ", line.key, " value: ", line.value);
    }

    return parsed;
}

Handler text (std::optional<std::string> HotswapRequest::* field) {
    return [field] (const Line& line) { line.request.*field = line.value; };
}

Handler choice (std::optional<Switch> HotswapRequest::* field, bool allowToggle) {
    return [field, allowToggle] (const Line& line) {
	if (const auto parsed = switchOf (line, allowToggle)) {
	    line.request.*field = *parsed;
	}
    };
}

Handler onOff (std::optional<bool> HotswapRequest::* field) {
    return [field] (const Line& line) {
	if (const auto parsed = switchOf (line)) {
	    line.request.*field = *parsed == Switch::On;
	}
    };
}

Handler fixed (std::optional<Switch> HotswapRequest::* field, Switch value) {
    return [field, value] (const Line& line) { line.request.*field = value; };
}

Handler integer (std::optional<int> HotswapRequest::* field) {
    return [field] (const Line& line) {
	try {
	    line.request.*field = std::stoi (line.value);
	} catch (const std::exception&) {
	    sLog.error ("Hotswap: ignoring invalid ", line.key, " value: ", line.value);
	}
    };
}

// disable-object, enable-effect and friends: any such line means the request carries the whole list
Handler listed (std::vector<std::string> HotswapRequest::* field, bool HotswapRequest::* provided) {
    return [field, provided] (const Line& line) {
	line.request.*provided = true;
	(line.request.*field).push_back (line.value);
    };
}

Handler marker (bool HotswapRequest::* provided) {
    return [provided] (const Line& line) { line.request.*provided = true; };
}

Handler pair (std::map<std::string, std::string> HotswapRequest::* field, bool HotswapRequest::* provided) {
    return [field, provided] (const Line& line) {
	const auto separator = line.value.find ('=');

	if (separator == std::string::npos) {
	    sLog.error ("Hotswap: ignoring malformed ", line.key, " line: ", line.value);
	    return;
	}

	line.request.*provided = true;
	(line.request.*field)[line.value.substr (0, separator)] = line.value.substr (separator + 1);
    };
}

Handler adjustment (std::optional<float> ImageAdjustments::* field) {
    return [field] (const Line& line) {
	float amount;

	try {
	    amount = std::clamp (parseFiniteFloat (line.value), 0.0f, 100.0f);
	} catch (const std::exception&) {
	    sLog.error ("Hotswap: ignoring invalid ", line.key, " value: ", line.value);
	    return;
	}

	line.request.imageAdjustments.*field = amount;
	line.request.imageAdjustmentsProvided = true;
    };
}

Handler adjustmentSwitch (std::optional<bool> ImageAdjustments::* field) {
    return [field] (const Line& line) {
	if (const auto enable = switchOf (line)) {
	    line.request.imageAdjustments.*field = *enable == Switch::On;
	    line.request.imageAdjustmentsProvided = true;
	}
    };
}

void addTargetHandlers (Table& result) {
    result["path"] = text (&HotswapRequest::path);
    result["prepare"] = text (&HotswapRequest::prepare);
    result["screen"] = [] (const Line& line) {
	line.request.screen = line.value.empty () ? std::nullopt : std::optional<std::string> (line.value);
    };
    result["layers"] = marker (&HotswapRequest::layersProvided);
    result["disable-object"] = listed (&HotswapRequest::disabledObjects, &HotswapRequest::layersProvided);
    result["enable-object"] = listed (&HotswapRequest::enabledObjects, &HotswapRequest::layersProvided);
    result["effects"] = marker (&HotswapRequest::effectsProvided);
    result["disable-effect"] = listed (&HotswapRequest::disabledEffects, &HotswapRequest::effectsProvided);
    result["enable-effect"] = listed (&HotswapRequest::enabledEffects, &HotswapRequest::effectsProvided);
    result["disable-animations"] = onOff (&HotswapRequest::disableAnimations);
    result["pause"] = choice (&HotswapRequest::pause, true);
    result["play"] = fixed (&HotswapRequest::pause, Switch::Off);
    result["mute"] = choice (&HotswapRequest::mute, true);
    result["unmute"] = fixed (&HotswapRequest::mute, Switch::Off);
}

void addPlaybackHandlers (Table& result) {
    result["next"] = [] (const Line& line) {
	if (const auto parsed = switchOf (line)) {
	    line.request.next = *parsed != Switch::Off;
	}
    };
    result["volume"] = integer (&HotswapRequest::volume);
    result["fps"] = integer (&HotswapRequest::fps);
    result["fps-battery"] = text (&HotswapRequest::batteryFps);
    result["idle-pause"] = text (&HotswapRequest::idlePause);
    result["lock-pause"] = onOff (&HotswapRequest::lockPause);
}

void addViewHandlers (Table& result) {
    result["xray"] = text (&HotswapRequest::xray);
    result["scaling"] = text (&HotswapRequest::scaling);
    result["zoom"] = text (&HotswapRequest::zoom);
    result["offset"] = text (&HotswapRequest::offset);
    result["alignment"] = text (&HotswapRequest::alignment);
    result["disable-parallax"] = choice (&HotswapRequest::disableParallax, true);
    result["expand-canvas"] = onOff (&HotswapRequest::expandCanvas);
    result["repair-assets"] = onOff (&HotswapRequest::repairAssets);
}

void addImageHandlers (Table& result) {
    result["corner-color"] = text (&HotswapRequest::cornerColor);
    result["image-filter"] = [] (const Line& line) {
	line.request.imageAdjustments.filter = line.value == "none" ? "" : line.value;
	line.request.imageAdjustmentsProvided = true;
    };
    result["color-options"] = adjustmentSwitch (&ImageAdjustments::colorEnabled);
    result["flip"] = adjustmentSwitch (&ImageAdjustments::flipHorizontal);
    result["image-filter-strength"] = adjustment (&ImageAdjustments::filterStrength);
    result["brightness"] = adjustment (&ImageAdjustments::brightness);
    result["contrast"] = adjustment (&ImageAdjustments::contrast);
    result["saturation"] = adjustment (&ImageAdjustments::saturation);
    result["hue"] = adjustment (&ImageAdjustments::hue);
}

void addMediaHandlers (Table& result) {
    result["speed"] = text (&HotswapRequest::speed);
    result["video-start"] = text (&HotswapRequest::videoStart);
    result["video-end"] = text (&HotswapRequest::videoEnd);
    result["video-segments"] = text (&HotswapRequest::videoSegments);
    result["video-seek"] = text (&HotswapRequest::videoSeek);
    result["hwdec"] = text (&HotswapRequest::hwdec);
    result["hrtf"] = text (&HotswapRequest::hrtf);
    result["audio-input"] = text (&HotswapRequest::audioInput);
    result["audio-input-volume"] = text (&HotswapRequest::audioInputVolume);
    result["audio-input-threshold"] = text (&HotswapRequest::audioInputThreshold);
    result["transition"] = text (&HotswapRequest::transition);
    result["window-size"] = text (&HotswapRequest::windowSize);
    result["timeline"] = text (&HotswapRequest::timeline);
    result["transition-duration"] = text (&HotswapRequest::transitionDuration);
    result["audio-screen"] = text (&HotswapRequest::audioScreen);
    result["ambient-volume"] = text (&HotswapRequest::ambientVolume);
}

void addMapHandlers (Table& result) {
    result["property"] = pair (&HotswapRequest::properties, &HotswapRequest::propertiesProvided);
    result["audio-sensitivity"] = pair (&HotswapRequest::audioSensitivity, &HotswapRequest::audioSensitivityProvided);
    result["sound-volume"] = pair (&HotswapRequest::soundVolume, &HotswapRequest::soundVolumeProvided);
}

const Table& handlers () {
    static const Table table = [] {
	Table result;

	addTargetHandlers (result);
	addPlaybackHandlers (result);
	addViewHandlers (result);
	addImageHandlers (result);
	addMediaHandlers (result);
	addMapHandlers (result);

	return result;
    }();

    return table;
}
}

bool WallpaperEngine::Application::applyTimelinePreview (const std::string& value) {
    using WallpaperEngine::Scripting::AnimationSystem;

    if (value == "off") {
	AnimationSystem::setPreview (std::nullopt);

	return true;
    }

    const bool playing = value.starts_with ("play:");
    const std::string number = playing ? value.substr (5) : value;
    char* end = nullptr;
    const float seconds = std::strtof (number.c_str (), &end);

    if (number.empty () || *end != '\0' || !std::isfinite (seconds) || seconds < 0.0f) {
	return false;
    }

    AnimationSystem::setPreview (AnimationSystem::Preview { .seconds = seconds, .playing = playing });

    return true;
}

HotswapRequest WallpaperEngine::Application::parseHotswapRequest (std::istream& file) {
    HotswapRequest request;
    std::string rawLine;

    while (std::getline (file, rawLine)) {
	const std::string line = trimHotswapToken (rawLine);

	if (line.empty ()) {
	    continue;
	}

	const auto separator = line.find ('=');

	if (separator == std::string::npos) {
	    if (!request.path.has_value ()) {
		request.path = line;
	    }

	    continue;
	}

	const std::string key = trimHotswapToken (line.substr (0, separator));
	const std::string value = trimHotswapToken (line.substr (separator + 1));

	if (const auto handler = handlers ().find (key); handler != handlers ().end ()) {
	    handler->second (Line { request, key, value });
	} else {
	    sLog.error ("Hotswap: ignoring unknown control file key: ", key);
	}
    }

    return request;
}
