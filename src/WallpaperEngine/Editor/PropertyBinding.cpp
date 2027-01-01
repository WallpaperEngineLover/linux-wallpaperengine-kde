#include "PropertyBinding.h"

#include <cstdlib>
#include <utility>

#include "AssetJson.h"

using nlohmann::json;

namespace WallpaperEngine::Editor::PropertyBinding {
namespace {
    const json* entryOf (const json& list, int id) {
	for (const json& entry : list) {
	    if (entry.is_object () && intField (entry, "id", -1) == id) {
		return &entry;
	    }
	}

	return nullptr;
    }

    const json* clipOf (const json& object, int id) { return entryOf (listField (object, "animationlayers"), id); }

    const json* effectOf (const json& object, int id) { return entryOf (listField (object, "effects"), id); }
}

Target targetOf (const std::string& row) {
    const size_t dot = row.find ('.');

    if (dot == std::string::npos) {
	return { row };
    }

    const std::string section = row.substr (0, dot);
    const size_t second = row.find ('.', dot + 1);
    Target target { row.substr (dot + 1) };

    if (section == "animationlayers" && second != std::string::npos) {
	target.clip = std::atoi (row.c_str () + dot + 1);
	target.key = row.substr (second + 1);
    } else {
	target.section = section;
    }

    return target;
}

const json* find (const json& object, const Target& target) {
    const json* holder = &object;

    if (target.clip >= 0) {
	holder = clipOf (object, target.clip);
    } else if (!target.section.empty ()) {
	holder = object.contains (target.section) ? &object[target.section] : nullptr;
    } else if (target.effect >= 0) {
	holder = effectOf (object, target.effect);

	if (holder != nullptr && target.pass >= 0) {
	    const bool there = holder->contains ("passes") && (*holder)["passes"].is_array ()
		&& static_cast<size_t> (target.pass) < (*holder)["passes"].size ();

	    holder = there ? &(*holder)["passes"][static_cast<size_t> (target.pass)] : nullptr;
	    holder = holder != nullptr && holder->contains ("constantshadervalues") ? &(*holder)["constantshadervalues"]
										    : nullptr;
	}
    }

    return holder != nullptr && holder->is_object () && holder->contains (target.key) ? &(*holder)[target.key]
										      : nullptr;
}

bool store (json& object, const Target& target, json value) {
    json* holder = &object;

    if (target.clip >= 0) {
	holder = const_cast<json*> (clipOf (object, target.clip));

	if (holder == nullptr) {
	    return false;
	}
    } else if (!target.section.empty ()) {
	const bool there = objectAt (object, { target.section.c_str () }) != nullptr;

	if (value.is_null () && !there) {
	    return true;
	}

	holder = &object[target.section];

	if (!there) {
	    *holder = json::object ();
	}
    } else if (target.effect >= 0) {
	holder = const_cast<json*> (effectOf (object, target.effect));

	if (holder == nullptr) {
	    return false;
	}

	if (target.pass >= 0) {
	    if (!holder->contains ("passes") || !(*holder)["passes"].is_array ()
		|| static_cast<size_t> (target.pass) >= (*holder)["passes"].size ()) {
		return false;
	    }

	    json& pass = (*holder)["passes"][static_cast<size_t> (target.pass)];

	    const bool there = objectAt (pass, { "constantshadervalues" }) != nullptr;

	    if (value.is_null ()) {
		if (there) {
		    pass["constantshadervalues"].erase (target.key);

		    if (pass["constantshadervalues"].empty ()) {
			pass.erase ("constantshadervalues");
		    }
		}

		return true;
	    }

	    holder = &pass["constantshadervalues"];

	    if (!there) {
		*holder = json::object ();
	    }
	}
    }

    if (value.is_null ()) {
	holder->erase (target.key);
    } else {
	(*holder)[target.key] = std::move (value);
    }

    return true;
}

json plain (const json& value) { return value.is_object () && value.contains ("value") ? value["value"] : value; }

bool has (const json& value, const char* part) { return value.is_object () && value.contains (part); }

json withValue (const json& current, json value) {
    // a script can stand there without a value
    if (!has (current, "value") && !has (current, "script") && !has (current, "user") && !has (current, "animation")) {
	return value;
    }

    json out = current;

    out["value"] = std::move (value);

    return out;
}

json withPart (const json& current, const std::string& part, json content) {
    json out = current.is_object () && current.contains ("value") ? current : json { { "value", current } };

    if (part == "user" && !content.is_null ()) {
	out.erase ("animation");
    } else if (part == "animation" && !content.is_null ()) {
	out.erase ("user");
    }

    if (content.is_null ()) {
	out.erase (part);

	if (part == "script") {
	    out.erase ("scriptproperties");
	}
    } else {
	out[part] = std::move (content);

	if (part == "script" && !out.contains ("scriptproperties")) {
	    out["scriptproperties"] = json::object ();
	}
    }

    return out.size () == 1 ? out["value"] : out;
}

std::vector<std::string> typesFor (const json& plain, bool color) {
    if (color) {
	return { "color" };
    }

    if (plain.is_boolean ()) {
	return { "bool", "combo" };
    }

    if (plain.is_number ()) {
	return { "slider" };
    }

    if (plain.is_string ()) {
	const std::string text = plain.get<std::string> ();
	const bool numbers = !text.empty () && text.find_first_not_of ("0123456789+-.eE ") == std::string::npos
	    && text.find (' ') != std::string::npos;

	return { numbers ? "slider" : "textinput" };
    }

    return {};
}

json link (const std::string& name, const json& definition, const std::string& condition) {
    const std::string type = stringField (definition, "type", "");

    if (type == "combo") {
	return { { "condition", condition }, { "name", name } };
    }

    return type == "usershortcut" ? json { { "name", name }, { "type", type } } : json (name);
}

json userTexture (const json& pass, size_t slot) {
    const json& textures = listField (pass, "usertextures");

    return slot < textures.size () ? textures[slot] : json ();
}

void setSlot (json& pass, const char* key, size_t slot, json value) {
    json textures = listField (pass, key);

    while (textures.size () <= slot) {
	textures.push_back (nullptr);
    }

    textures[slot] = std::move (value);

    while (!textures.empty () && textures.back ().is_null ()) {
	textures.erase (textures.size () - 1);
    }

    if (textures.empty ()) {
	pass.erase (key);
    } else {
	pass[key] = std::move (textures);
    }
}

void setUserTexture (json& pass, size_t slot, const std::string& name) {
    setSlot (
	pass, "usertextures", slot,
	name.empty ()        ? json ()
	    : name[0] == '$' ? json { { "name", name }, { "type", "system" } }
			     : json (name)
    );
}
}
