#pragma once

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace WallpaperEngine::Editor {
// The texts of a wallpaper's properties in several languages: a property then has a token ("user_<name>") for a text
// and project.json's general.localization the texts by language. English is the one every other language falls back to
class PropertyTranslations {
public:
    struct Slot {
	std::string property;
	std::optional<size_t> option;
	std::string original;
	// "user_<name>", used once a translation is given
	std::string token;
	// where its own texts are while the name is typed: no token yet, or the one of another text
	std::string named;
	std::string builtIn;
	bool translated = false;
	bool multiline = false;
	bool invalid = false;
    };

    struct State {
	size_t languages = 0;
	// several languages are used and English is missing, for all or for some rows
	bool englishMissing = false;
	bool valid = true;
    };

    PropertyTranslations (
	nlohmann::json properties, const nlohmann::json& localization, std::vector<std::string> languages
    );

    [[nodiscard]] const std::vector<Slot>& rows () const { return m_items; }
    [[nodiscard]] std::string text (const std::string& language, size_t slot) const;
    void setText (const std::string& language, size_t slot, const std::string& text);
    // the name without "user_": letters, digits and _. The texts it had go along, unless the new one has its own
    void setName (size_t slot, const std::string& name);
    void setBuiltIn (size_t slot, const std::string& key);
    void setCustom (size_t slot);

    State check ();

    [[nodiscard]] nlohmann::json exported () const;
    // false and nothing changed for anything but tables of "user_" texts by a known language
    bool import (const nlohmann::json& translations);

    // the properties and the localization, which is null when one language is enough: its texts stand in the properties
    [[nodiscard]] std::pair<nlohmann::json, nlohmann::json> result () const;

private:
    using Tables = std::map<std::string, std::map<std::string, std::string>>;

    [[nodiscard]] Tables used (bool all) const;
    [[nodiscard]] std::string stored (const std::string& language, const std::string& token) const;
    void store (const std::string& language, const std::string& token, const std::string& text);
    [[nodiscard]] bool known (const std::string& language) const;

    nlohmann::json m_properties;
    // what other keys the project has, they are none of this window's
    nlohmann::json m_others = nlohmann::json::object ();
    std::vector<std::string> m_languages;
    Tables m_texts;
    std::vector<Slot> m_items;
};
}
