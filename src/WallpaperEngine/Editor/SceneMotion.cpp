#include "SceneMotion.h"

#include <algorithm>
#include <cstring>

#include "AssetJson.h"
#include "PropertyBinding.h"

using nlohmann::json;

namespace WallpaperEngine::Editor {
namespace {
    bool bound (const json& value) {
	if (value.is_object ()) {
	    if (hasString (value, "script") || (value.contains ("animation") && value["animation"].is_object ())) {
		return true;
	    }
	} else if (!value.is_array ()) {
	    return false;
	}

	return std::any_of (value.begin (), value.end (), bound);
    }
}

bool textureMoves (const std::vector<uint8_t>& tex) {
    constexpr const char HEADER[] = "TEXV0005\0TEXI0001";
    constexpr uint32_t FRAMES = 4, VIDEO = 32;
    uint32_t flags = 0;

    if (tex.size () < sizeof (HEADER) + 8 || std::memcmp (tex.data (), HEADER, sizeof (HEADER)) != 0) {
	return false;
    }

    std::memcpy (&flags, tex.data () + sizeof (HEADER) + 4, sizeof (flags));

    return (flags & (FRAMES | VIDEO)) != 0;
}

bool sceneMoves (const json& scene, const json& project, const std::function<bool (const std::string&)>& moving) {
    for (const json& option : project.value ("templateoptions", json::array ())) {
	if (option.is_object () && boolField (option, "animated", false)) {
	    return true;
	}
    }

    const json general = scene.value ("general", json::object ());

    for (const char* key : { "cameraparallax", "camerashake" }) {
	if (general.contains (key) && PropertyBinding::plain (general[key]) == true) {
	    return true;
	}
    }

    if (bound (scene)) {
	return true;
    }

    for (const json& object : scene.value ("objects", json::array ())) {
	if (hasString (object, "particle") || !listField (object, "effects").empty ()
	    || !listField (object, "animationlayers").empty ()
	    || (object.contains ("camera") && hasString (object, "path"))
	    || (hasString (object, "image") && moving (object["image"].get<std::string> ()))) {
	    return true;
	}
    }

    return false;
}
}
