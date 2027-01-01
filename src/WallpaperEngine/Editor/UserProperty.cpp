#include "UserProperty.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <regex>
#include <sstream>
#include <stdexcept>

#include "WallpaperEngine/Data/Utils/WordChar.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/FileIo.h"

using nlohmann::json;

namespace WallpaperEngine::Editor::UserProperty {
namespace {
    constexpr const char* DIVIDER_COLOUR = "0.933333 0.933333 0.933333";

    std::string lower (std::string_view text) {
	std::string out (text);

	std::ranges::transform (out, out.begin (), [] (char c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; });

	return out;
    }

    bool isColour (const json& property) {
	if (!hasString (property, "color")) {
	    return false;
	}

	std::istringstream text (property["color"].get<std::string> ());
	double r = 0.0, g = 0.0, b = 0.0;

	return static_cast<bool> (text >> r >> g >> b);
    }

    void erase (json& property, std::initializer_list<const char*> keys) {
	for (const char* key : keys) {
	    property.erase (key);
	}
    }
}

const std::vector<DividerStyle>& dividerStyles () {
    static const std::vector<DividerStyle> styles = {
	{ "blendshift", "Blend shift", false, 187.941176 / 360 },
	{ "clusterslide", "Cluster slide", false, 330.285714 / 360 },
	{ "counter", "Counter", true, {} },
	{ "dots", "Dotted trail", false, {} },
	{ "fade", "Fade rule", false, {} },
	{ "flow", "Scrolling spectrum", false, {} },
	{ "groove", "Engraved groove", false, {} },
	{ "harmonicdrift", "Harmonic drift", true, {} },
	{ "hatch", "Hatch band", false, {} },
	{ "longhue", "Longer hue", false, {} },
	{ "ants", "Marching ants", false, {} },
	{ "multiply", "Band multiply", false, 187.941176 / 360 },
	{ "notch", "Notched diamond", false, {} },
	{ "phase", "Phase", true, {} },
	{ "pulse", "Breathing glow", true, {} },
	{ "ripple", "Caustic ripple", false, 174.0 / 360 },
	{ "shimmer", "Shimmer sweep", true, {} },
	{ "sonar", "Sonar pulse", false, {} },
	{ "spread", "Lichen spread", false, 75.584416 / 360 },
	{ "stream", "Ticker stream", false, {} },
	{ "warp", "Hyperspace streaks", false, 204.0 / 360 },
	{ "wave", "Sine wave", false, 198.571429 / 360 },
    };

    return styles;
}

std::string keyOf (std::string_view title) {
    std::string key = lower (title);

    std::erase_if (key, [] (char c) { return !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'); });

    if (key.empty ()) {
	return "newproperty";
    }

    return key[0] >= '0' && key[0] <= '9' ? "_" + key : key;
}

void setType (json& property, const std::string& type) {
    property["type"] = type;
    erase (
	property,
	{ "min", "max", "mode", "options", "step", "precision", "fraction", "alerttype", "image", "alignment", "url",
	  "style", "color", "hue" }
    );

    if (type == "groupend") {
	erase (property, { "text", "value", "condition" });

	return;
    }

    property["value"] = "";

    if (type == "directory") {
	property["mode"] = "ondemand";
    } else if (type == "color") {
	property["value"] = "1 0 0";
    } else if (type == "slider") {
	property.update ({ { "value", 1 }, { "min", 0 }, { "max", 1 }, { "fraction", true }, { "precision", 1 } });
    } else if (type == "bool") {
	property["value"] = true;
    } else if (type == "combo") {
	property["options"] = json::array ();
	property.erase ("value");
    } else if (type == "text") {
	property["alerttype"] = "none";
    } else if (type == "image") {
	property.erase ("text");
	property.update ({ { "image", "" }, { "alignment", "center" }, { "url", "" } });
    } else if (type == "divider") {
	property.erase ("text");
	property["style"] = "fade";
    }
}

void fitDivider (json& property, bool restyled) {
    const std::string id = stringField (property, "style", "");
    const auto found = std::ranges::find_if (dividerStyles (), [&id] (const auto& one) { return one.id == id; });
    const DividerStyle* style = found != dividerStyles ().end () ? &*found : nullptr;

    if (style == nullptr) {
	property["style"] = "fade";
    }

    if (style == nullptr || !style->coloured) {
	property.erase ("color");
    } else if (!isColour (property)) {
	property["color"] = DIVIDER_COLOUR;
    }

    if (style == nullptr || !style->hue) {
	property.erase ("hue");
    } else if (restyled || !hasNumber (property, "hue")) {
	property["hue"] = *style->hue;
    } else {
	const double turned = property["hue"].get<double> ();

	property["hue"] = turned - std::floor (turned);
    }
}

void finish (json& property) {
    const std::string type = stringField (property, "type", "");

    if (type == "slider" && property.value ("fraction", json (false)) == true) {
	const double wanted = hasNumber (property, "precision") ? property["precision"].get<double> () : 1.0;
	const int precision = static_cast<int> (std::clamp (wanted, 1.0, 4.0));

	property["precision"] = precision;
	property["step"] = precision == 1 ? json (1) : json (std::pow (0.1, precision - 1));
    } else {
	erase (property, { "step", "precision" });

	if (type != "slider") {
	    property.erase ("fraction");
	}
    }

    if (type == "groupend") {
	erase (property, { "condition", "text", "value" });
    } else if (type == "image" || type == "divider") {
	property.erase ("text");
    }

    if (type == "divider") {
	fitDivider (property);
    }

    if (const json& options = listField (property, "options"); type == "combo" && !options.empty ()) {
	const json chosen = property.value ("value", json ());

	if (std::ranges::none_of (options, [&chosen] (const json& one) {
		return one.is_object () && one.contains ("value") && one["value"] == chosen;
	    })) {
	    property["value"] = options[0].is_object () ? options[0].value ("value", json ()) : json ();
	}
    }
}

namespace {
    // Marks by hand, not with std::regex: that needs some call stack for every character between two marks, and a
    // property's text can hold a picture as base64
    std::string replaced (const std::string& text, const std::string& mark, const char* open, const char* close) {
	const char ends[] = { mark[0], '\n', '\0' };
	std::string out;

	for (size_t at = 0; at < text.size ();) {
	    const size_t begin = at + mark.size ();
	    const size_t end = text.compare (at, mark.size (), mark) == 0 ? text.find_first_of (ends, begin) : begin;

	    if (end != std::string::npos && end > begin && text.compare (end, mark.size (), mark) == 0) {
		out.append (open).append (text, begin, end - begin).append (close);
		at = end + mark.size ();
	    } else {
		out += text[at++];
	    }
	}

	return out;
    }

    // "www.example.org/page", with or without http:// in front
    bool isAddress (std::string_view address) {
	const auto letter = [] (char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };

	for (const std::string_view scheme : { "http://", "https://" }) {
	    if (address.starts_with (scheme)) {
		address.remove_prefix (scheme.size ());
		break;
	    }
	}

	for (size_t i = 0;
	     i < address.size () && (Data::Utils::isWordChar (address[i]) || address[i] == '.' || address[i] == '-');
	     i++) {
	    if (i > 0 && address[i] == '.' && i + 2 < address.size () && letter (address[i + 1])
		&& letter (address[i + 2])) {
		return true;
	    }
	}

	return false;
    }

    std::string withLinks (const std::string& text) {
	std::string out;
	size_t end = 0;

	for (size_t at = 0; at < text.size ();) {
	    if (text[at] == '[' && end <= at) {
		end = std::min (text.find_first_of ("]\n", at + 1), text.size ());
	    }

	    if (text[at] == '[' && end > at + 1 && text.compare (end, 2, "](") == 0) {
		const size_t close = std::min (text.find_first_of ("()\" \t\r\n\v\f", end + 2), text.size ());
		const std::string address = text.substr (end + 2, close - end - 2);

		if (text.compare (close, 1, ")") == 0 && isAddress (address)) {
		    out += "<a href=\"" + address + "\">" + text.substr (at + 1, end - at - 1) + "</a>";
		    at = close + 1;
		    continue;
		}
	    }

	    out += text[at++];
	}

	return out;
    }
}

std::string richText (const std::string& text) {
    static const std::regex TAG (
	R"(&lt;(/?(?:b|i|u|s|em|strong|big|small|center|p|h[1-6]|br|hr) ?/?)&gt;)", std::regex::icase
    );
    static const std::regex LINE ("\n");
    static const std::regex BARE_ADDRESS (R"re(href="(?!https?://))re");
    std::string out;

    for (const char c : text) {
	out += c == '<' ? "&lt;" : c == '>' ? "&gt;" : c == '&' ? "&amp;" : std::string (1, c);
    }

    out = withLinks (std::regex_replace (out, TAG, "<$1>"));
    out = replaced (out, "**", "<b>", "</b>");
    out = replaced (out, "*", "<i>", "</i>");
    out = replaced (out, "~~", "<s>", "</s>");
    out = std::regex_replace (out, LINE, "<br/>");

    return std::regex_replace (out, BARE_ADDRESS, "href=\"https://");
}

bool isPictureFile (std::string_view name) {
    constexpr std::array KNOWN = { ".png", ".apng", ".jpeg", ".jpg", ".gif", ".webp" };
    const size_t dot = name.rfind ('.');

    return dot != std::string_view::npos && std::ranges::find (KNOWN, lower (name.substr (dot))) != KNOWN.end ();
}

bool isPicturePath (std::string_view path) {
    std::string clean (path);

    std::ranges::replace (clean, '\\', '/');

    if (!clean.starts_with ("assets/") || clean.find (':') != std::string::npos || !isPictureFile (clean)) {
	return false;
    }

    for (size_t start = 0; start <= clean.size ();) {
	const size_t end = std::min (clean.find ('/', start), clean.size ());
	const std::string part = clean.substr (start, end - start);

	if (part.empty () || part == "." || part == "..") {
	    return false;
	}

	start = end + 1;
    }

    return true;
}

std::pair<std::string, std::vector<uint8_t>> loadPicture (const std::filesystem::path& picture) {
    const std::string name = picture.filename ().string ();
    std::error_code failure;
    const auto size = std::filesystem::file_size (picture, failure);

    if (!failure && size > PICTURE_BYTES) {
	throw std::runtime_error ("The maximum file size for a user property image is 1 MB.");
    }

    auto bytes = tryReadBytes (picture);

    if (!bytes || !isPicturePath ("assets/" + name)) {
	throw std::runtime_error ("The selected file could not be decoded as an image.");
    }

    return { "assets/" + name, std::move (*bytes) };
}
}
