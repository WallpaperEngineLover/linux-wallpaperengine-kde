#include "SceneDocument.h"

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <map>
#include <regex>
#include <stdexcept>

#include "AssetJson.h"
#include "WallpaperEngine/Data/Utils/JsonDepth.h"

namespace WallpaperEngine::Editor {
using nlohmann::json;

namespace {
    std::optional<int> idOf (const json& object) {
	const auto found = object.find ("id");

	return found != object.end () && found->is_number_integer () ? std::optional (found->get<int> ())
								     : std::nullopt;
    }

    // another layer's picture as a texture ("_rt_imageLayerComposite_12_a")
    const std::string LAYER_PICTURE = "_rt_imageLayerComposite_";

    std::string digitsOf (const std::string& picture) {
	const std::string rest = picture.substr (LAYER_PICTURE.size ());

	return rest.substr (0, rest.find_first_not_of ("0123456789"));
    }

    void highestId (const json& value, int& highest) {
	const auto count = [&highest] (const json& id) {
	    // there is not enough to count on to behind a number near the last one
	    if (id.is_number_integer () && id.get<int> () < INT_MAX / 2) {
		highest = std::max (highest, id.get<int> ());
	    }
	};

	if (value.is_string ()) {
	    if (const auto& text = value.get_ref<const std::string&> (); text.starts_with (LAYER_PICTURE)) {
		count (std::strtol (digitsOf (text).c_str (), nullptr, 10));
	    }

	    return;
	}

	if (value.is_object ()) {
	    for (const auto& [key, member] : value.items ()) {
		// what still names a layer that is gone must not get the next new one instead
		if (key == "id" || key == "parent" || key == "pathsource" || key == "pathdeformsource") {
		    count (member);
		} else if (key == "dependencies") {
		    std::ranges::for_each (member, count);
		}

		highestId (member, highest);
	    }
	} else if (value.is_array ()) {
	    for (const auto& element : value) {
		highestId (element, highest);
	    }
	}
    }

    template <typename Visit> void eachIn (json& holder, const char* key, const Visit& visit) {
	if (holder.is_object () && holder.contains (key) && holder[key].is_array ()) {
	    std::ranges::for_each (holder[key], visit);
	}
    }

    void renameLayerPictures (json& holder, const std::function<int (int)>& renamed) {
	eachIn (holder, "textures", [&renamed] (json& texture) {
	    if (!texture.is_string () || !texture.get<std::string> ().starts_with (LAYER_PICTURE)) {
		return;
	    }

	    const auto name = texture.get<std::string> ();
	    const std::string number = digitsOf (name);

	    if (!number.empty ()) {
		const int id = static_cast<int> (std::strtol (number.c_str (), nullptr, 10));

		texture = LAYER_PICTURE + std::to_string (renamed (id))
		    + name.substr (LAYER_PICTURE.size () + number.size ());
	    }
	});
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

    if (Data::Utils::nestsTooDeep (text)) {
	throw std::runtime_error ("the scene nests too deep");
    }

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
    if (m_lightEdits == 0) {
	return writeStyled (m_root, doubles.value_or (m_doubleStyle));
    }

    // a scene whose lights were edited gets the counts the engine lights its materials by
    json root = m_root;
    const json config = lightConfig (root["objects"]);

    if (objectAt (root, { "general" }) == nullptr && !config.empty ()) {
	root["general"] = json::object ();
    }

    if (!config.empty ()) {
	root["general"]["lightconfig"] = config;
    } else if (objectAt (root, { "general" }) != nullptr) {
	root["general"].erase ("lightconfig");
    }

    return writeStyled (root, doubles.value_or (m_doubleStyle));
}

size_t SceneDocument::objectCount () const { return m_root["objects"].size (); }

const json* SceneDocument::object (int id) const {
    const auto& objects = m_root["objects"];
    const auto holds = [&objects, id] (size_t at) { return at < objects.size () && idOf (objects[at]) == id; };

    // where it was the last time, unless its id was changed since
    if (const auto known = m_places.find (id); known != m_places.end () && holds (known->second)) {
	return &objects[known->second];
    }

    m_places.clear ();

    for (size_t at = 0; at < objects.size (); at++) {
	if (const auto own = idOf (objects[at])) {
	    m_places.emplace (*own, at);
	}
    }

    const auto found = m_places.find (id);

    return found != m_places.end () ? &objects[found->second] : nullptr;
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
	edit.lights = edit.before && isLight (*edit.before);
    } else if (edit.kind == Kind::Set) {
	const json* target = object (edit.id);

	edit.lights = target != nullptr && isLight (*target);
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

    if (edit.lights) {
	m_lightEdits = forward ? m_lightEdits + 1 : m_lightEdits - 1;
    }

    switch (edit.kind) {
	case Kind::Insert:
	case Kind::Remove:
	    {
		m_places.clear ();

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

		// no section: the key is one of the scene's own
		if (edit.section.empty ()) {
		    m_places.clear ();

		    if (value) {
			m_root[edit.key] = *value;
		    } else {
			m_root.erase (edit.key);
		    }

		    break;
		}

		if (value) {
		    m_root[edit.section][edit.key] = *value;
		} else if (m_root.contains (edit.section)) {
		    m_root[edit.section].erase (edit.key);

		    if (!forward && edit.madeSection && m_root[edit.section].empty ()) {
			m_root.erase (edit.section);
		    }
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
		m_projectSink (edit.key, forward ? *edit.after : *edit.before, forward ? *edit.before : *edit.after);
	    }

	    break;
	case Kind::Move:
	    {
		m_places.clear ();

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
	return intField (effect, "id", -1) == effectId;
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

bool SceneDocument::setValue (int id, const std::string& key, json value) {
    const json* target = object (id);
    const auto old = target != nullptr ? target->find (key) : json::const_iterator ();

    if (target != nullptr && old != target->end () && old->is_object () && !value.is_object ()) {
	if (old->contains ("script") || old->contains ("user")) {
	    return false;
	}

	if (old->contains ("animation")) {
	    json changed = *old;

	    changed["value"] = std::move (value);
	    value = std::move (changed);
	}
    }

    setProperty (id, key, std::move (value));

    return true;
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
    // a damaged section goes as a whole, so that Undo has it again
    if (m_root.contains (section) && !m_root[section].is_object ()) {
	setRoot (section, value ? json { { key, std::move (*value) } } : json::object ());

	return;
    }

    Edit edit { Kind::SetSection };

    edit.section = section;
    edit.madeSection = !m_root.contains (section);
    edit.key = key;

    if (m_root.contains (section) && m_root[section].contains (key)) {
	edit.before = m_root[section][key];
    }

    edit.after = std::move (value);
    record (std::move (edit));
}

void SceneDocument::setGeneral (const std::string& key, json value) { setSection ("general", key, std::move (value)); }

void SceneDocument::setCamera (const std::string& key, json value) { setSection ("camera", key, std::move (value)); }

void SceneDocument::setRoot (const std::string& key, json value) {
    Edit edit { Kind::SetSection };

    edit.key = key;

    if (m_root.contains (key)) {
	edit.before = m_root[key];
    }

    edit.after = std::move (value);
    record (std::move (edit));
}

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

void SceneDocument::rollBackTo (size_t depth) {
    if (m_undo.size () <= depth) {
	return;
    }

    while (m_undo.size () > depth) {
	const Edit edit = std::move (m_undo.back ());

	m_undo.pop_back ();
	apply (edit, false);
    }

    m_redo.clear ();
}

void SceneDocument::joinLast () {
    if (m_undo.size () > 1) {
	m_undo.back ().joined = true;
    }
}

void SceneDocument::linkCopies (const std::map<int, int>& copies, bool foreign) {
    const size_t depth = m_undo.size ();
    std::map<int, int> strangers;
    int next = foreign ? nextId () : 0;
    const auto numberOf = [&] (int id) {
	if (const auto found = copies.find (id); found != copies.end ()) {
	    return found->second;
	}

	// a layer that did not come along is none of this scene's
	const auto [stranger, fresh]
	    = foreign && id > 0 ? strangers.emplace (id, next) : std::pair { strangers.end (), false };

	next += fresh ? 1 : 0;

	return stranger != strangers.end () ? stranger->second : id;
    };
    const auto copyOf
	= [&numberOf] (const json& id) { return id.is_number_integer () ? json (numberOf (id.get<int> ())) : id; };

    for (const auto& [from, id] : copies) {
	const json* const copy = object (id);

	if (copy == nullptr) {
	    continue;
	}

	const json before = *copy;

	for (const char* key : { "parent", "pathsource", "pathdeformsource" }) {
	    if (before.contains (key) && copyOf (before[key]) != before[key]) {
		setProperty (id, key, copyOf (before[key]));
	    }
	}

	if (before.contains ("dependencies") && before["dependencies"].is_array ()) {
	    json records = before["dependencies"];

	    for (auto& record : records) {
		if (record.is_object () && record.contains ("id")) {
		    record["id"] = copyOf (record["id"]);
		} else if (foreign) {
		    record = copyOf (record);
		}
	    }

	    if (records != before["dependencies"]) {
		setProperty (id, "dependencies", std::move (records));
	    }
	}

	// the original's Duplicate goes on with the pictures of the layers it copied, its asset import does not
	if (!foreign) {
	    continue;
	}

	json pictured = before;

	eachIn (pictured, "effects", [&] (json& effect) {
	    eachIn (effect, "passes", [&] (json& pass) { renameLayerPictures (pass, numberOf); });
	});

	if (pictured.contains ("instance")) {
	    renameLayerPictures (pictured["instance"], numberOf);
	}

	for (const char* key : { "effects", "instance" }) {
	    if (pictured.contains (key) && pictured[key] != before[key]) {
		setProperty (id, key, pictured[key]);
	    }
	}
    }

    joinSince (depth);
}

void SceneDocument::joinSince (size_t depth) {
    for (size_t i = std::max<size_t> (depth, 1); i < m_undo.size (); i++) {
	m_undo[i].joined = true;
    }
}

SceneDocument SceneDocument::withoutHistory () const {
    SceneDocument copy;

    copy.m_root = m_root;
    copy.m_lightEdits = m_lightEdits;
    copy.m_doubleStyle = m_doubleStyle;

    return copy;
}

void SceneDocument::markSaved () {
    m_savedDepth = m_undo.size ();
    m_savedLost = false;
}
}
