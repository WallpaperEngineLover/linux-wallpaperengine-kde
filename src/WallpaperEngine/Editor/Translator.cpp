#include "Translator.h"
#include "FileIo.h"

#include <algorithm>
#include <set>

namespace WallpaperEngine::Editor {
namespace {
    using json = nlohmann::json;

    json readFile (const std::filesystem::path& path) {
	const auto text = tryReadText (path);

	return text ? json::parse (*text, nullptr, false, true) : json ();
    }

    const std::map<std::string, std::string>& names () {
	static const std::map<std::string, std::string> table = {
	    { "ar-sa", "العربية" },    { "be-by", "Беларуская" },  { "bg-bg", "Български" },
	    { "cs-cz", "Čeština" },    { "da-dk", "Dansk" },       { "de-de", "Deutsch" },
	    { "el-gr", "Ελληνικά" },   { "en-us", "English" },     { "es-es", "Español" },
	    { "eu-es", "Euskara" },    { "fa-ir", "فارسی" },       { "fi-fi", "Suomi" },
	    { "fr-fr", "Français" },   { "he-il", "עברית" },       { "hu-hu", "Magyar" },
	    { "id-id", "Indonesia" },  { "it-it", "Italiano" },    { "ja-jp", "日本語" },
	    { "ko-kr", "한국어" },     { "lt-lt", "Lietuvių" },    { "nb-no", "Norsk bokmål" },
	    { "nl-nl", "Nederlands" }, { "pl-pl", "Polski" },      { "pt-br", "Português (Brasil)" },
	    { "pt-pt", "Português" },  { "ro-ro", "Română" },      { "ru-ru", "Русский" },
	    { "sk-sk", "Slovenčina" }, { "sl-si", "Slovenščina" }, { "sv-se", "Svenska" },
	    { "th-th", "ไทย" },        { "tr-tr", "Türkçe" },      { "uk-ua", "Українська" },
	    { "vi-vn", "Tiếng Việt" }, { "zh-chs", "简体中文" },   { "zh-cht", "繁體中文" },
	};

	return table;
    }

    std::string strip (const std::string& text, std::string& before, std::string& after) {
	size_t first = 0;
	size_t last = text.size ();

	while (first < last && (text[first] == ' ' || text[first] == '\t')) {
	    first++;
	}

	while (last > first && (text[last - 1] == ' ' || text[last - 1] == '\t')) {
	    last--;
	}

	before = text.substr (0, first);
	after = text.substr (last);

	return text.substr (first, last - first);
    }

    std::string withoutMnemonic (const std::string& text) {
	std::string out;

	for (size_t i = 0; i < text.size (); i++) {
	    if (text[i] == '&') {
		if (i + 1 < text.size () && text[i + 1] == '&') {
		    out += '&';
		    i++;
		}

		continue;
	    }

	    out += text[i];
	}

	return out;
    }
}

std::vector<std::string> Translator::languages (const std::filesystem::path& localeFolder) {
    std::vector<std::string> codes;
    std::error_code ignored;

    for (const auto& entry : std::filesystem::directory_iterator (localeFolder, ignored)) {
	const std::string name = entry.path ().filename ().string ();

	if (name.starts_with ("ui_") && name.size () > 8 && name.ends_with (".json")) {
	    const std::string code = name.substr (3, name.size () - 8);

	    if (code != "en-us") {
		codes.push_back (code);
	    }
	}
    }

    std::sort (codes.begin (), codes.end ());

    return codes;
}

std::string Translator::nameOf (const std::string& code) {
    const auto found = names ().find (code);

    return found != names ().end () ? found->second : code;
}

bool Translator::rightToLeft (const std::string& code) { return code == "ar-sa" || code == "fa-ir" || code == "he-il"; }

bool Translator::load (const std::filesystem::path& localeFolder, const std::string& code) {
    m_texts.clear ();

    if (code.empty () || code == "en-us") {
	return false;
    }

    const json english = readFile (localeFolder / "ui_en-us.json");
    const json target = readFile (localeFolder / ("ui_" + code + ".json"));

    if (!english.is_object () || !target.is_object ()) {
	return false;
    }

    load (english, target);

    return active ();
}

void Translator::load (const json& english, const json& target) {
    m_texts.clear ();

    std::map<std::string, std::set<std::string>> candidates;

    for (const auto& [key, value] : english.items ()) {
	if (!value.is_string () || !target.contains (key) || !target[key].is_string ()) {
	    continue;
	}

	const std::string text = value.get<std::string> ();
	const std::string other = target[key].get<std::string> ();

	if (text.size () < 2 || text.find ('<') != std::string::npos || text.find ("{{") != std::string::npos
	    || text.find ('\n') != std::string::npos || other.empty () || other.find ("{{") != std::string::npos) {
	    continue;
	}

	candidates[text].insert (other);
    }

    for (const auto& [text, others] : candidates) {
	if (others.size () == 1 && *others.begin () != text) {
	    m_texts[text] = *others.begin ();
	}
    }
}

std::string Translator::lookup (const std::string& text) const {
    const auto found = m_texts.find (text);

    return found != m_texts.end () ? found->second : std::string ();
}

std::string Translator::translate (const std::string& text) const {
    if (m_texts.empty () || text.empty ()) {
	return text;
    }

    std::string before;
    std::string after;
    std::string core = withoutMnemonic (strip (text, before, after));
    // where a & is written twice to be shown, the one of the translation is too
    const auto shown = [twice = text.find ("&&") != std::string::npos] (const std::string& found) {
	std::string out;

	for (const char c : found) {
	    out.append (twice && c == '&' ? 2 : 1, c);
	}

	return out;
    };

    if (const std::string whole = lookup (core); !whole.empty ()) {
	return before + shown (whole) + after;
    }

    for (const char* tail : { "...", "\xE2\x80\xA6", ":" }) {
	const std::string suffix = tail;

	if (core.size () > suffix.size () && core.ends_with (suffix)) {
	    const std::string base = core.substr (0, core.size () - suffix.size ());

	    if (const std::string inner = lookup (base); !inner.empty ()) {
		return before + shown (inner) + suffix + after;
	    }
	}
    }

    return text;
}
}
