#include "SceneDocument.h"

#include <map>
#include <regex>
#include <stdexcept>

namespace WallpaperEngine::Editor {
using nlohmann::json;

namespace {
    void highestId (const json& value, int& highest) {
	if (value.is_object ()) {
	    const auto id = value.find ("id");

	    if (id != value.end () && id->is_number_integer ()) {
		highest = std::max (highest, id->get<int> ());
	    }

	    for (const auto& member : value) {
		highestId (member, highest);
	    }
	} else if (value.is_array ()) {
	    for (const auto& element : value) {
		highestId (element, highest);
	    }
	}
    }
}

SceneDocument SceneDocument::blank2D (int width, int height) {
    SceneDocument document;

    document.m_root = {
	{ "camera",
	  { { "center", "0.00000 0.00000 -1.00000" },
	    { "eye", "0.00000 0.00000 0.00000" },
	    { "up", "0.00000 1.00000 0.00000" } } },
	// the keys the original editor's 2D template writes (a scene without "bloom" is bloomed in WE, the scene's own
	// default is on), but not its camerapreview, which here turns the viewport into a view through the camera
	{ "general",
	  { { "ambientcolor", "0.30000 0.30000 0.30000" },
	    { "bloom", false },
	    { "bloomhdrfeather", 0.1 },
	    { "bloomhdriterations", 8 },
	    { "bloomhdrscatter", 1.619 },
	    { "bloomhdrstrength", 2.0 },
	    { "bloomhdrthreshold", 1.0 },
	    { "bloomstrength", 2.0 },
	    { "bloomthreshold", 0.65 },
	    { "bloomtint", "1.00000 1.00000 1.00000" },
	    { "camerafade", true },
	    { "cameraparallax", false },
	    { "cameraparallaxamount", 0.5 },
	    { "cameraparallaxdelay", 0.1 },
	    { "cameraparallaxmouseinfluence", 0.5 },
	    { "camerashake", false },
	    { "camerashakeamplitude", 0.5 },
	    { "camerashakeroughness", 1.0 },
	    { "camerashakespeed", 3.0 },
	    { "clearcolor", "0.70000 0.70000 0.70000" },
	    { "clearenabled", true },
	    { "farz", 10000.0 },
	    { "fov", 50.0 },
	    { "gravitydirection", "0.00000 -1.00000 0.00000" },
	    { "gravitystrength", 1.0 },
	    { "hdr", false },
	    { "nearz", 0.01 },
	    { "orthogonalprojection", { { "height", height }, { "width", width } } },
	    { "perspectiveoverridefov", 90.0 },
	    { "skylightcolor", "0.30000 0.30000 0.30000" },
	    { "winddirection", "0.70700 0.70700 0.00000" },
	    { "windenabled", false },
	    { "windstrength", 1.0 },
	    { "zoom", 1.0 } } },
	{ "objects", json::array () },
	{ "version", VERSION },
    };

    return document;
}

SceneDocument SceneDocument::blank3D () {
    SceneDocument document = blank2D (1920, 1080);
    auto& root = document.m_root;

    root["camera"] = { { "center", "0.00000 0.00000 0.00000" },
		       { "eye", "2.00000 2.00000 2.00000" },
		       { "up", "0.00000 1.00000 0.00000" } };

    auto& general = root["general"];

    general["bloom"] = true;
    // the editor writes its float32 constants as doubles
    general["bloomthreshold"] = 0.64999998;
    general["nearz"] = 0.1;
    general["orthogonalprojection"] = nullptr;
    general["transparentsorting"] = true;
    general.erase ("perspectiveoverridefov");

    return document;
}

SceneDocument SceneDocument::parse (const std::string& text) {
    SceneDocument document;

    document.m_root = json::parse (text);

    if (!document.m_root.is_object () || !document.m_root.contains ("objects")
	|| !document.m_root["objects"].is_array ()) {
	throw std::runtime_error ("not a scene: no objects array");
    }

    // the style that writes this very text back; a file that neither does (hand edited) gets the one its doubles look
    // like
    if (writeStyled (document.m_root, DoubleStyle::Shortest) == text) {
	document.m_doubleStyle = DoubleStyle::Shortest;
    } else if (writeStyled (document.m_root, DoubleStyle::Digits17) == text) {
	document.m_doubleStyle = DoubleStyle::Digits17;
    } else {
	static const std::regex longDouble (R"(\d\.\d{16,}\b)");

	document.m_doubleStyle = std::regex_search (text, longDouble) ? DoubleStyle::Digits17 : DoubleStyle::Shortest;
    }

    return document;
}

json SceneDocument::lightConfig (const json& objects) {
    // what the 2.8.42 editor writes into `general.lightconfig` (read from saved 3D scenes with every kind of light and
    // the shadow and cookie boxes ticked): how many lights of each kind there are, with the shadow casting ones counted
    // again (`pointshadow`, `directionalshadow`) and the spot lights split by projected texture and shadow
    // (`spotcookie`, `spotshadow`, `spotshadowcookie`); only one spot light can project a texture, the editor warns
    // and the others count as plain spot lights. Kinds nothing uses are left out
    std::map<std::string, int> counts;
    bool cookieTaken = false;

    for (const auto& object : objects) {
	const auto light = object.find ("light");

	if (light == object.end () || !light->is_string ()) {
	    continue;
	}

	const auto flag = [&object] (const char* key) {
	    const auto found = object.find (key);

	    return found != object.end () && found->is_boolean () && found->get<bool> ();
	};
	const std::string kind = light->get<std::string> ();
	const bool shadow = flag ("castshadow");

	if (kind == "lpoint") {
	    counts["point"]++;
	    counts["pointshadow"] += shadow ? 1 : 0;
	} else if (kind == "lspot") {
	    counts["spot"]++;

	    const bool cookie = flag ("usecookie") && !cookieTaken;

	    cookieTaken = cookieTaken || cookie;

	    if (cookie && shadow) {
		counts["spotshadowcookie"]++;
	    } else if (cookie) {
		counts["spotcookie"]++;
	    } else if (shadow) {
		counts["spotshadow"]++;
	    }
	} else if (kind == "ltube") {
	    counts["tube"]++;
	} else if (kind == "ldirectional") {
	    counts["directional"]++;
	    counts["directionalshadow"] += shadow ? 1 : 0;
	}
    }

    json out = json::object ();

    for (const auto& [name, count] : counts) {
	if (count > 0) {
	    out[name] = count;
	}
    }

    return out;
}

std::string SceneDocument::text (std::optional<DoubleStyle> doubles) const {
    if (!m_lightsTouched) {
	return writeStyled (m_root, doubles.value_or (m_doubleStyle));
    }

    // a scene whose lights were edited gets the counts the engine lights its materials by
    json root = m_root;
    const json config = lightConfig (root["objects"]);

    if (config.empty ()) {
	if (root.contains ("general")) {
	    root["general"].erase ("lightconfig");
	}
    } else {
	root["general"]["lightconfig"] = config;
    }

    return writeStyled (root, doubles.value_or (m_doubleStyle));
}

size_t SceneDocument::objectCount () const { return m_root["objects"].size (); }

const json* SceneDocument::object (int id) const {
    for (const auto& candidate : m_root["objects"]) {
	const auto found = candidate.find ("id");

	if (found != candidate.end () && found->is_number_integer () && found->get<int> () == id) {
	    return &candidate;
	}
    }

    return nullptr;
}

json* SceneDocument::find (int id) { return const_cast<json*> (static_cast<const SceneDocument*> (this)->object (id)); }

int SceneDocument::nextId () const {
    int highest = 0;

    highestId (m_root, highest);

    return highest + 1;
}

void SceneDocument::assignIds (json& object, int& next) {
    if (!object.contains ("id")) {
	object["id"] = next++;
    }

    const auto effects = object.find ("effects");

    if (effects == object.end () || !effects->is_array ()) {
	return;
    }

    for (auto& effect : *effects) {
	if (!effect.contains ("id")) {
	    effect["id"] = next++;
	}

	const auto passes = effect.find ("passes");

	if (passes == effect.end () || !passes->is_array ()) {
	    continue;
	}

	for (auto& pass : *passes) {
	    if (!pass.contains ("id")) {
		pass["id"] = next++;
	    }
	}
    }
}

void SceneDocument::record (Edit edit) {
    const auto isLight = [] (const json& object) { return object.is_object () && object.contains ("light"); };

    if (edit.kind == Kind::Insert || edit.kind == Kind::Remove) {
	m_lightsTouched = m_lightsTouched || (edit.before && isLight (*edit.before));
    } else if (edit.kind == Kind::Set) {
	const json* target = object (edit.id);

	m_lightsTouched = m_lightsTouched || (target != nullptr && isLight (*target));
    }

    apply (edit, true);
    m_undo.push_back (std::move (edit));
    m_redo.clear ();

    if (m_savedDepth >= m_undo.size ()) {
	m_savedLost = true;
    }
}

void SceneDocument::recordFile (const std::string& path, FileBytes before, FileBytes after, bool merge) {
    // an edit that was saved stays as it was: changing it would leave the document looking saved with a file that is
    // not
    if (merge && modified () && !m_undo.empty () && m_redo.empty () && m_undo.back ().kind == Kind::File
	&& m_undo.back ().key == path) {
	m_undo.back ().afterBytes = std::move (after);

	if (m_fileSink) {
	    m_fileSink (path, m_undo.back ().afterBytes);
	}

	return;
    }

    Edit edit { Kind::File };

    edit.key = path;
    edit.beforeBytes = std::move (before);
    edit.afterBytes = std::move (after);
    record (std::move (edit));
}

void SceneDocument::recordProjectValue (const std::string& key, json before, json after) {
    Edit edit { Kind::ProjectValue };

    edit.key = key;
    edit.before = std::move (before);
    edit.after = std::move (after);
    record (std::move (edit));
}

void SceneDocument::apply (const Edit& edit, bool forward) {
    auto& objects = m_root["objects"];

    switch (edit.kind) {
	case Kind::Insert:
	case Kind::Remove:
	    {
		const bool insert = (edit.kind == Kind::Insert) == forward;

		if (insert) {
		    objects.insert (
			objects.begin () + static_cast<std::ptrdiff_t> (std::min (edit.index, objects.size ())),
			*edit.before
		    );
		} else {
		    objects.erase (objects.begin () + static_cast<std::ptrdiff_t> (edit.index));
		}

		break;
	    }
	case Kind::SetSection:
	    {
		const auto& value = forward ? edit.after : edit.before;

		if (value) {
		    m_root[edit.section][edit.key] = *value;
		} else if (m_root.contains (edit.section)) {
		    m_root[edit.section].erase (edit.key);
		}

		break;
	    }
	case Kind::File:
	    if (m_fileSink) {
		m_fileSink (edit.key, forward ? edit.afterBytes : edit.beforeBytes);
	    }

	    break;
	case Kind::ProjectValue:
	    if (m_projectSink) {
		m_projectSink (edit.key, forward ? *edit.after : *edit.before);
	    }

	    break;
	case Kind::Move:
	    {
		const size_t from = forward ? edit.index : edit.to;
		const size_t to = forward ? edit.to : edit.index;
		json moved = std::move (objects[from]);

		objects.erase (objects.begin () + static_cast<std::ptrdiff_t> (from));
		objects.insert (
		    objects.begin () + static_cast<std::ptrdiff_t> (std::min (to, objects.size ())), std::move (moved)
		);

		break;
	    }
	case Kind::Set:
	    {
		json* target = find (edit.id);

		if (target == nullptr) {
		    throw std::runtime_error ("object " + std::to_string (edit.id) + " is gone");
		}

		const auto& value = forward ? edit.after : edit.before;

		if (value) {
		    (*target)[edit.key] = *value;
		} else {
		    target->erase (edit.key);
		}

		break;
	    }
    }
}

int SceneDocument::addObject (json object) {
    int next = nextId ();

    assignIds (object, next);

    const int id = object["id"].get<int> ();

    Edit edit { Kind::Insert };

    edit.index = objectCount ();
    edit.id = id;
    edit.before = std::move (object);
    record (std::move (edit));

    return id;
}

void SceneDocument::removeObject (int id) {
    const auto& objects = m_root["objects"];

    for (size_t i = 0; i < objects.size (); i++) {
	const auto found = objects[i].find ("id");

	if (found != objects[i].end () && found->is_number_integer () && found->get<int> () == id) {
	    Edit edit { Kind::Remove };

	    edit.index = i;
	    edit.id = id;
	    edit.before = objects[i];
	    record (std::move (edit));

	    return;
	}
    }

    throw std::runtime_error ("no object " + std::to_string (id));
}

void SceneDocument::moveObject (int id, size_t index) {
    const auto& objects = m_root["objects"];

    for (size_t i = 0; i < objects.size (); i++) {
	const auto found = objects[i].find ("id");

	if (found != objects[i].end () && found->is_number_integer () && found->get<int> () == id) {
	    const size_t to = std::min (index, objects.size () - 1);

	    if (to == i) {
		return;
	    }

	    Edit edit { Kind::Move };

	    edit.index = i;
	    edit.to = to;
	    edit.id = id;
	    record (std::move (edit));

	    return;
	}
    }

    throw std::runtime_error ("no object " + std::to_string (id));
}

int SceneDocument::addEffect (int objectId, json effect) {
    const json* target = object (objectId);

    if (target == nullptr) {
	throw std::runtime_error ("no object " + std::to_string (objectId));
    }

    // ids are handed out by assignIds on a wrapper that already has its own, so only the effect and its passes get new
    // ones
    json wrapper = { { "id", objectId }, { "effects", json::array ({ std::move (effect) }) } };
    int next = nextId ();

    assignIds (wrapper, next);

    json effects = target->value ("effects", json::array ());

    effects.push_back (wrapper["effects"][0]);
    setProperty (objectId, "effects", std::move (effects));

    return wrapper["effects"][0]["id"].get<int> ();
}

void SceneDocument::removeEffect (int objectId, int effectId) {
    const json* target = object (objectId);

    if (target == nullptr) {
	throw std::runtime_error ("no object " + std::to_string (objectId));
    }

    json effects = target->value ("effects", json::array ());
    const auto found = std::find_if (effects.begin (), effects.end (), [effectId] (const json& effect) {
	return effect.value ("id", -1) == effectId;
    });

    if (found == effects.end ()) {
	throw std::runtime_error ("no effect " + std::to_string (effectId));
    }

    effects.erase (found);
    setProperty (objectId, "effects", std::move (effects));
}

void SceneDocument::setProperty (int id, const std::string& key, json value) {
    const json* target = object (id);

    if (target == nullptr) {
	throw std::runtime_error ("no object " + std::to_string (id));
    }

    Edit edit { Kind::Set };

    edit.id = id;
    edit.key = key;

    if (const auto old = target->find (key); old != target->end ()) {
	edit.before = *old;
    }

    edit.after = std::move (value);
    record (std::move (edit));
}

void SceneDocument::eraseProperty (int id, const std::string& key) {
    const json* target = object (id);

    if (target == nullptr) {
	throw std::runtime_error ("no object " + std::to_string (id));
    }

    const auto old = target->find (key);

    if (old == target->end ()) {
	return;
    }

    Edit edit { Kind::Set };

    edit.id = id;
    edit.key = key;
    edit.before = *old;
    record (std::move (edit));
}

void SceneDocument::setSection (const std::string& section, const std::string& key, std::optional<json> value) {
    Edit edit { Kind::SetSection };

    edit.section = section;
    edit.key = key;

    if (m_root.contains (section) && m_root[section].contains (key)) {
	edit.before = m_root[section][key];
    }

    edit.after = std::move (value);
    record (std::move (edit));
}

void SceneDocument::setGeneral (const std::string& key, json value) { setSection ("general", key, std::move (value)); }

void SceneDocument::setCamera (const std::string& key, json value) { setSection ("camera", key, std::move (value)); }

void SceneDocument::undo () {
    bool more = true;

    while (more && !m_undo.empty ()) {
	Edit edit = std::move (m_undo.back ());

	m_undo.pop_back ();
	apply (edit, false);
	more = edit.joined;
	m_redo.push_back (std::move (edit));
    }
}

void SceneDocument::redo () {
    bool more = !m_redo.empty ();

    while (more) {
	Edit edit = std::move (m_redo.back ());

	m_redo.pop_back ();
	apply (edit, true);
	m_undo.push_back (std::move (edit));
	more = !m_redo.empty () && m_redo.back ().joined;
    }
}

void SceneDocument::joinLast () {
    if (m_undo.size () > 1) {
	m_undo.back ().joined = true;
    }
}

void SceneDocument::markSaved () {
    m_savedDepth = m_undo.size ();
    m_savedLost = false;
}
}
