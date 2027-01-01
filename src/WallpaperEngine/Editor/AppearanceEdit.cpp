#include "AppearanceEdit.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <sstream>

#include "AssetJson.h"

namespace WallpaperEngine::Editor::AppearanceEdit {
namespace {
    struct Box {
	double left = std::numeric_limits<double>::infinity ();
	double top = std::numeric_limits<double>::infinity ();
	double right = -std::numeric_limits<double>::infinity ();
	double bottom = -std::numeric_limits<double>::infinity ();

	void add (double x, double y) {
	    left = std::min (left, x);
	    top = std::min (top, y);
	    right = std::max (right, x);
	    bottom = std::max (bottom, y);
	}
    };

    std::array<double, 2> pairOf (const json& object, const char* key) {
	std::istringstream in (stringField (object, key));
	std::array<double, 2> pair { 0.0, 0.0 };

	in.imbue (std::locale::classic ());
	in >> pair[0] >> pair[1];

	return pair;
    }

    std::string textOf (double x, double y) {
	std::ostringstream out;

	out.imbue (std::locale::classic ());
	out << x << ' ' << y;

	return out.str ();
    }

    std::optional<Box> boxOf (const std::vector<uint32_t>& shapes, const Sheet& sheet) {
	Box box;

	for (const uint32_t label : shapes) {
	    const auto& shape = sheet.shapes[label - 1];

	    box.add (shape.x, shape.y);
	    box.add (shape.x + shape.width, shape.y + shape.height);
	}

	return shapes.empty () ? std::nullopt : std::optional (box);
    }

    json appearanceOf (uint64_t id, const std::string& name, double x, double y) {
	return { { "id", id }, { "name", name }, { "offset", textOf (x, y) }, { "shapes", json::array () } };
    }

    bool blank (const json& object) {
	return stringField (object, "name").find_first_not_of (" \t\r\n") == std::string::npos;
    }
}

uint64_t highestId (const json& groups) {
    uint64_t highest = 0;

    for (const auto& group : groups) {
	highest = std::max (highest, group.value ("id", uint64_t { 0 }));

	for (const auto& appearance : group["appearances"]) {
	    highest = std::max (highest, appearance.value ("id", uint64_t { 0 }));
	}
    }

    return highest;
}

int addGroup (
    json& groups, const std::vector<uint32_t>& shapes, const Sheet& sheet, const std::string& name,
    const std::string& referenceName, uint64_t used
) {
    const auto box = boxOf (shapes, sheet);

    if (!box) {
	return -1;
    }

    const uint64_t id = std::max (highestId (groups), used) + 1;
    json reference = appearanceOf (id + 1, referenceName, 0, 0);

    replaceShapes (reference, shapes, sheet);
    groups.push_back (
	{ { "id", id },
	  { "name", name },
	  { "type", "uv" },
	  { "reference", id + 1 },
	  { "default", id + 1 },
	  { "origin", textOf (box->left, box->top) },
	  { "vertexislands", json::array () },
	  { "sourceislands", json::array () },
	  { "appearances", json::array ({ reference }) } }
    );

    return static_cast<int> (groups.size ()) - 1;
}

int addAppearance (
    json& groups, size_t group, const std::vector<uint32_t>& shapes, const Sheet& sheet, const std::string& name,
    uint64_t used
) {
    const auto box = boxOf (shapes, sheet);

    if (!box || group >= groups.size ()) {
	return -1;
    }

    const auto origin = pairOf (groups[group], "origin");
    json appearance
	= appearanceOf (std::max (highestId (groups), used) + 1, name, box->left - origin[0], box->top - origin[1]);

    replaceShapes (appearance, shapes, sheet);
    groups[group]["appearances"].push_back (appearance);

    return static_cast<int> (groups[group]["appearances"].size ()) - 1;
}

void replaceShapes (json& appearance, const std::vector<uint32_t>& shapes, const Sheet& sheet) {
    appearance["shapes"] = json::array ();

    for (const uint32_t label : shapes) {
	appearance["shapes"].push_back (PuppetAppearances::describe (sheet.shapes[label - 1]));
    }
}

bool removeAppearance (json& group, size_t appearance) {
    json& list = group["appearances"];

    if (list.size () <= 1 || appearance >= list.size () || list[appearance]["id"] == group["reference"]) {
	return false;
    }

    if (list[appearance]["id"] == group["default"]) {
	group["default"] = group["reference"];
    }

    list.erase (list.begin () + static_cast<std::ptrdiff_t> (appearance));

    return true;
}

std::vector<uint32_t> shapesOf (const json& appearance, const Sheet& sheet) {
    std::vector<uint32_t> labels;

    for (const auto& shape : appearance.value ("shapes", json::array ())) {
	if (const uint32_t label = PuppetAppearances::find (shape, sheet); label != 0) {
	    labels.push_back (label);
	}
    }

    return labels;
}

std::array<double, 2> alignment (const json& group, const json& appearance, const Sheet& sheet) {
    const auto box = boxOf (shapesOf (appearance, sheet), sheet);
    const auto origin = pairOf (group, "origin");
    const auto offset = pairOf (appearance, "offset");

    return box ? std::array { box->left - origin[0] - offset[0], box->top - origin[1] - offset[1] }
	       : std::array { -offset[0], -offset[1] };
}

void align (const json& group, json& appearance, const Sheet& sheet, double x, double y) {
    const auto box = boxOf (shapesOf (appearance, sheet), sheet);

    if (!box || appearance["id"] == group.value ("reference", json ()) || !std::isfinite (x) || !std::isfinite (y)) {
	return;
    }

    const auto origin = pairOf (group, "origin");

    x = std::clamp (x, -static_cast<double> (sheet.width), static_cast<double> (sheet.width));
    y = std::clamp (y, -static_cast<double> (sheet.height), static_cast<double> (sheet.height));
    appearance["offset"] = textOf (box->left - origin[0] - x, box->top - origin[1] - y);
}

std::set<uint64_t> unresolved (const json& groups, const Sheet& sheet) {
    std::set<uint64_t> bad;
    std::map<uint32_t, uint64_t> taken;

    for (const auto& group : groups) {
	for (const auto& appearance : group["appearances"]) {
	    const uint64_t id = appearance.value ("id", uint64_t { 0 });
	    const auto labels = shapesOf (appearance, sheet);

	    if (labels.empty () || labels.size () != appearance["shapes"].size ()) {
		bad.insert (id);
	    }

	    for (const uint32_t label : labels) {
		if (const auto [other, fresh] = taken.emplace (label, id); !fresh) {
		    bad.insert (id);
		    bad.insert (other->second);
		}
	    }
	}
    }

    return bad;
}

bool marginReached (const json& group, const Sheet& sheet, int padding) {
    const bool mesh = stringField (group, "type") == "mesh";
    const int reach = padding + 1;
    Box shared;

    for (const auto& appearance : group["appearances"]) {
	if (const auto box = boxOf (shapesOf (appearance, sheet), sheet)) {
	    const auto [x, y] = pairOf (appearance, "offset");

	    shared.add (box->left - x, box->top - y);
	    shared.add (box->right - x, box->bottom - y);
	}
    }

    for (const auto& appearance : group["appearances"]) {
	const auto labels = shapesOf (appearance, sheet);
	const auto own = boxOf (labels, sheet);

	if (!own) {
	    continue;
	}

	const Box& area = mesh ? *own : shared;
	const auto [x, y] = mesh ? std::array { 0.0, 0.0 } : pairOf (appearance, "offset");
	const int left = static_cast<int> (std::floor (area.left + x - reach));
	const int right = static_cast<int> (std::ceil (area.right + x + reach));
	const int top = static_cast<int> (std::floor (area.top + y - reach));
	const int bottom = static_cast<int> (std::ceil (area.bottom + y + reach));

	if (left < 0 || top < 0 || right > sheet.width || bottom > sheet.height) {
	    return true;
	}

	for (int row = top; row < bottom; row++) {
	    for (int column = left; column < right; column++) {
		const uint32_t label = sheet.labels
					   [static_cast<size_t> (row) * static_cast<size_t> (sheet.width)
					    + static_cast<size_t> (column)];

		if (label != 0 && std::ranges::find (labels, label) == labels.end ()) {
		    return true;
		}
	    }
	}
    }

    return false;
}

std::string problem (const json& groups, const Sheet& sheet) {
    if (!unresolved (groups, sheet).empty ()) {
	return "Fix missing or shared shape assignments before saving. Each shape can belong to only one appearance.";
    }

    for (const auto& group : groups) {
	if (blank (group) || std::ranges::any_of (group["appearances"], blank)) {
	    return "Give each part and appearance a name, select valid artwork shapes and keep the reference drawing's "
		   "alignment unchanged.";
	}

	for (const auto& appearance : group["appearances"]) {
	    const auto box = boxOf (shapesOf (appearance, sheet), sheet);
	    const auto [x, y] = pairOf (appearance, "offset");

	    if (!box || box->left - x < 0 || box->top - y < 0 || box->right - x > sheet.width
		|| box->bottom - y > sheet.height) {
		return "Move the aligned artwork inside the sheet before saving.";
	    }
	}
    }

    return {};
}

json selectionsFor (const json& selections, const json& groups) {
    json kept = json::array ();

    if (!selections.is_array () || !groups.is_array ()) {
	return kept;
    }

    for (const auto& group : groups) {
	const auto track = std::ranges::find_if (selections, [&group] (const json& entry) {
	    return entry.is_object () && entry.value ("id", json ()) == group["id"];
	});

	if (track == selections.end ()) {
	    continue;
	}

	json keys = json::array ();

	for (const auto& key : track->value ("animation", json::array ())) {
	    if (hasNumber (key, "frame") && std::ranges::any_of (group["appearances"], [&key] (const json& appearance) {
		    return key.value ("value", json ()) == appearance["id"];
		})) {
		keys.push_back (key);
	    }
	}

	if (!keys.empty ()) {
	    kept.push_back ({ { "id", group["id"] }, { "animation", keys } });
	}
    }

    return kept;
}
}
