#include "PropertyTranslations.h"

#include <algorithm>
#include <set>

#include "AssetJson.h"

using nlohmann::json;

namespace WallpaperEngine::Editor {
namespace {
    constexpr const char* ENGLISH = "en-us";
    constexpr const char* PREFIX = "user_";
    constexpr const char* BUILT_IN = "ui_editor_properties_";

    bool plain (char c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    }

    bool isToken (const std::string& text) {
	return text.starts_with (PREFIX) && text.size () > 5 && std::all_of (text.begin (), text.end (), plain);
    }

    std::string nameOf (std::string text) {
	std::replace_if (text.begin (), text.end (), [] (char c) { return !plain (c); }, '_');

	return text.empty () ? "translation" : text;
    }

    json* fieldOf (json& properties, const PropertyTranslations::Slot& slot) {
	json& property = properties[slot.property];

	return slot.option ? &property["options"][*slot.option]["label"] : &property["text"];
    }
}

PropertyTranslations::PropertyTranslations (
    json properties, const json& localization, std::vector<std::string> languages
) : m_properties (std::move (properties)), m_languages (std::move (languages)) {
    if (!known (ENGLISH)) {
	m_languages.emplace_back (ENGLISH);
    }

    std::set<std::string> taken;

    if (localization.is_object ()) {
	for (const auto& [language, table] : localization.items ()) {
	    if (!table.is_object ()) {
		continue;
	    }

	    for (const auto& [key, text] : table.items ()) {
		if (known (language) && text.is_string () && key.starts_with (PREFIX)) {
		    m_texts[language][key] = text.get<std::string> ();
		    taken.insert (key);
		} else {
		    m_others[language][key] = text;
		}
	    }
	}
    }

    if (!m_properties.is_object ()) {
	m_properties = json::object ();
    }

    std::vector<std::pair<double, std::string>> order;

    for (const auto& [name, property] : m_properties.items ()) {
	if (property.is_object ()) {
	    order.emplace_back (numberField<double> (property, "order", 0.0), name);
	}
    }

    std::stable_sort (order.begin (), order.end (), [] (const auto& a, const auto& b) { return a.first < b.first; });

    const auto remember = [&taken] (const json& text) {
	if (text.is_string () && text.get<std::string> ().starts_with (PREFIX)) {
	    taken.insert (text.get<std::string> ());
	}
    };
    for (const auto& [name, property] : m_properties.items ()) {
	if (property.is_object ()) {
	    remember (property.value ("text", json ()));

	    for (const json& option : listField (property, "options")) {
		if (option.is_object ()) {
		    remember (option.value ("label", json ()));
		}
	    }
	}
    }

    const auto add = [&] (const std::string& name, std::optional<size_t> option, const json& text, std::string wanted) {
	if (!text.is_string () || text.get<std::string> ().empty ()) {
	    return;
	}

	Slot slot;

	slot.property = name;
	slot.option = option;
	slot.original = text.get<std::string> ();
	slot.translated = slot.original.starts_with (PREFIX);

	if (slot.translated) {
	    slot.token = slot.original;
	} else {
	    wanted = PREFIX + wanted;
	    slot.token = wanted;

	    for (int n = 2; !taken.insert (slot.token).second; n++) {
		slot.token = wanted + "_" + std::to_string (n);
	    }

	    if (slot.original.starts_with (BUILT_IN)) {
		slot.builtIn = slot.original;
	    } else {
		m_texts[ENGLISH][slot.token] = slot.original;
	    }
	}

	slot.named = slot.token;
	slot.multiline = !option && stringField (m_properties[name], "type", "") == "text";
	m_items.push_back (std::move (slot));
    };

    for (const auto& [at, name] : order) {
	const json& property = m_properties[name];
	const std::string type = stringField (property, "type", "");

	if (type != "image" && type != "divider" && type != "groupend") {
	    add (name, std::nullopt, property.value ("text", json ()), nameOf (name));
	}

	if (type != "combo") {
	    continue;
	}

	const json options = listField (property, "options");

	for (size_t i = 0; i < options.size (); i++) {
	    if (options[i].is_object ()) {
		const std::string value = stringField (options[i], "value", "");

		add (
		    name, i, options[i].value ("label", json ()),
		    nameOf (name) + "_" + (value.empty () ? "option_" + std::to_string (i + 1) : nameOf (value))
		);
	    }
	}
    }

    check ();
}

bool PropertyTranslations::known (const std::string& language) const {
    return std::find (m_languages.begin (), m_languages.end (), language) != m_languages.end ();
}

std::string PropertyTranslations::stored (const std::string& language, const std::string& token) const {
    const auto table = m_texts.find (language);

    if (table == m_texts.end ()) {
	return {};
    }

    const auto text = table->second.find (token);

    return text == table->second.end () ? std::string () : text->second;
}

void PropertyTranslations::store (const std::string& language, const std::string& token, const std::string& text) {
    if (!isToken (token)) {
	return;
    }

    if (!text.empty ()) {
	m_texts[language][token] = text;
    } else if (const auto table = m_texts.find (language); table != m_texts.end ()) {
	table->second.erase (token);

	if (table->second.empty ()) {
	    m_texts.erase (table);
	}
    }
}

namespace {
    const std::string& tokenOf (const PropertyTranslations::Slot& slot) {
	return isToken (slot.token) ? slot.token : slot.named;
    }
}

std::string PropertyTranslations::text (const std::string& language, size_t slot) const {
    const Slot& shown = m_items.at (slot);

    return stored (language, tokenOf (shown));
}

void PropertyTranslations::setText (const std::string& language, size_t slot, const std::string& text) {
    const Slot& changed = m_items.at (slot);
    const std::string token = tokenOf (changed);

    store (language, token, text);

    for (auto& other : m_items) {
	other.translated = other.translated || (other.token == token && other.builtIn.empty ());
    }
}

void PropertyTranslations::setName (size_t slot, const std::string& name) {
    Slot& changed = m_items.at (slot);

    changed.token = PREFIX + name;
    changed.translated = true;

    if (!isToken (changed.token)) {
	return;
    }

    const bool exists = std::any_of (m_texts.begin (), m_texts.end (), [&changed] (const auto& table) {
	return table.second.contains (changed.token);
    });

    // the name of another text, on the way to a longer one perhaps: its own texts wait where they are
    if (exists) {
	return;
    }

    const bool shared = std::ranges::any_of (m_items, [&changed] (const Slot& other) {
	return &other != &changed && other.builtIn.empty ()
	    && (other.token == changed.named || other.named == changed.named);
    });

    for (const auto& language : m_languages) {
	if (const std::string text = stored (language, changed.named); !text.empty ()) {
	    store (language, changed.token, text);

	    // nothing is left behind that a name typed later would run into
	    if (!shared) {
		store (language, changed.named, {});
	    }
	}
    }

    changed.named = changed.token;
}

void PropertyTranslations::setBuiltIn (size_t slot, const std::string& key) {
    m_items.at (slot).builtIn = key;
    m_items[slot].translated = false;
}

void PropertyTranslations::setCustom (size_t slot) {
    m_items.at (slot).builtIn.clear ();
    m_items[slot].translated = true;
}

PropertyTranslations::Tables PropertyTranslations::used (bool all) const {
    Tables out;

    for (const auto& slot : m_items) {
	if (!slot.builtIn.empty () || !(all || slot.translated) || !isToken (slot.token)) {
	    continue;
	}

	for (const auto& [language, table] : m_texts) {
	    if (const auto text = table.find (slot.token); text != table.end ()) {
		out[language][slot.token] = text->second;
	    }
	}
    }

    return out;
}

PropertyTranslations::State PropertyTranslations::check () {
    const Tables every = used (true);
    const Tables tables = used (false);
    State state;

    state.languages = every.size ();
    state.englishMissing = state.languages > 1 && !every.contains (ENGLISH);
    state.valid = !state.englishMissing;

    const auto has = [&tables] (const std::string& language, const std::string& token) {
	const auto table = tables.find (language);

	return table != tables.end () && table->second.contains (token);
    };

    for (auto& slot : m_items) {
	slot.invalid = false;

	if (!slot.translated || !slot.builtIn.empty ()) {
	    continue;
	}

	if (!isToken (slot.token) || every.empty ()) {
	    slot.invalid = true;
	} else if (state.languages == 1) {
	    slot.invalid = !has (every.begin ()->first, slot.token);
	} else {
	    slot.invalid = !has (ENGLISH, slot.token);
	    state.englishMissing = state.englishMissing || slot.invalid;
	}

	state.valid = state.valid && !slot.invalid;
    }

    return state;
}

json PropertyTranslations::exported () const {
    json out = json::object ();
    const Tables tables = used (true);

    for (const auto& language : m_languages) {
	out[language] = json::object ();

	for (const auto& slot : m_items) {
	    if (!slot.builtIn.empty () || !isToken (slot.token)) {
		continue;
	    }

	    const auto table = tables.find (language);

	    out[language][slot.token]
		= table != tables.end () && table->second.contains (slot.token) ? table->second.at (slot.token) : "";
	}
    }

    return out;
}

bool PropertyTranslations::import (const json& translations) {
    if (!translations.is_object ()) {
	return false;
    }

    Tables read;

    for (const auto& [language, table] : translations.items ()) {
	if (!known (language) || !table.is_object ()) {
	    return false;
	}

	for (const auto& [token, text] : table.items ()) {
	    if (!isToken (token) || !text.is_string ()) {
		return false;
	    }

	    if (!text.get<std::string> ().empty ()) {
		read[language][token] = text.get<std::string> ();
	    }
	}
    }

    for (auto& slot : m_items) {
	if (!slot.builtIn.empty () || slot.translated) {
	    continue;
	}

	slot.translated = std::any_of (read.begin (), read.end (), [&slot] (const auto& table) {
	    return table.first != ENGLISH && table.second.contains (slot.token);
	});

	const auto english = read.find (ENGLISH);

	if (!slot.translated && english != read.end () && english->second.contains (slot.token)) {
	    slot.original = english->second[slot.token];
	}
    }

    m_texts = std::move (read);

    return true;
}

std::pair<json, json> PropertyTranslations::result () const {
    json properties = m_properties;
    json localization = m_others;
    const Tables tables = used (false);

    for (const auto& slot : m_items) {
	json& field = *fieldOf (properties, slot);

	if (!slot.builtIn.empty ()) {
	    field = slot.builtIn;
	} else if (!slot.translated) {
	    field = slot.original;
	} else if (tables.size () == 1 && tables.begin ()->second.contains (slot.token)) {
	    field = tables.begin ()->second.at (slot.token);
	} else {
	    field = slot.token;
	}
    }

    if (tables.size () > 1) {
	for (const auto& [language, table] : tables) {
	    for (const auto& [token, text] : table) {
		localization[language][token] = text;
	    }
	}
    }

    return { std::move (properties), localization.empty () ? json () : std::move (localization) };
}
}
