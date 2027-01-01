#include "WallpaperOverrides.h"

#include <algorithm>
#include <charconv>

using namespace WallpaperEngine::Data::Model;

namespace {
bool matchesObject (const std::string& token, int id, const std::string& name) {
    if (token == name) {
	return true;
    }

    int parsed = 0;
    const auto* end = token.data () + token.size ();
    const auto result = std::from_chars (token.data (), end, parsed);

    return result.ec == std::errc () && result.ptr == end && parsed == id;
}

std::optional<bool> visibility (
    const std::vector<std::string>& disabled, const std::vector<std::string>& enabled, int id, const std::string& name
) {
    const auto named = [&] (const std::string& token) { return matchesObject (token, id, name); };

    if (std::ranges::any_of (disabled, named)) {
	return false;
    }

    return std::ranges::any_of (enabled, named) ? std::optional<bool> (true) : std::nullopt;
}

std::optional<float> valueOf (const std::map<std::string, float>& values, int id, const std::string& name) {
    std::optional<float> wildcard;

    for (const auto& [token, value] : values) {
	if (token == "*") {
	    wildcard = value;
	} else if (matchesObject (token, id, name)) {
	    return value;
	}
    }

    return wildcard;
}
}

std::optional<bool> WallpaperOverrides::objectVisibility (int id, const std::string& name) const {
    return visibility (this->disabledObjects, this->enabledObjects, id, name);
}

std::optional<bool> WallpaperOverrides::effectVisibility (int id, const std::string& name) const {
    return visibility (this->disabledEffects, this->enabledEffects, id, name);
}

std::optional<float> WallpaperOverrides::objectAudioSensitivity (int id, const std::string& name) const {
    return valueOf (this->audioSensitivity, id, name);
}

std::optional<float> WallpaperOverrides::objectSoundVolume (int id, const std::string& name) const {
    return valueOf (this->soundVolume, id, name);
}
