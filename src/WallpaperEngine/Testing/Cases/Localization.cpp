#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "TestSupport.h"
#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Data/Parsers/Localization.h"
#include "WallpaperEngine/Data/Parsers/PropertyParser.h"

using WallpaperEngine::Data::JSON::JSON;
using WallpaperEngine::Data::Parsers::Localization;

namespace {
JSON project () {
    return JSON {
	{ "localization",
	  { { "en-us",
	      { { "ui_background_mode", "Wallpaper Mode" },
		{ "ui_background_text", "<hr><h4>●  Setting background</h4><hr>" },
		{ "ui_color__highContrastColor", "High Contrast color <small>Black or white, whichever fits.</small>" },
		{ "ui_only_english", "Only in English" } } },
	    { "de-de", { { "ui_background_mode", "Hintergrundmodus" } } },
	    { "zh-chs", { { "ui_background_mode", "背景模式" } } } } },
    };
}
}

TEST_CASE ("Property texts are looked up in the localization tables") {
    const Localization localization (project (), "en-us");

    CHECK (localization.resolve ("ui_background_mode") == "Wallpaper Mode");
    CHECK (localization.resolve ("") == "");
}

TEST_CASE ("Markup and small print are dropped from localized texts") {
    const Localization localization (project (), "en-us");

    CHECK (localization.resolve ("ui_background_text") == "● Setting background");
    CHECK (localization.resolve ("ui_color__highContrastColor") == "High Contrast color");
}

TEST_CASE ("The user's language wins, English fills in what it is missing") {
    const Localization german (project (), "de-de");

    CHECK (german.resolve ("ui_background_mode") == "Hintergrundmodus");
    CHECK (german.resolve ("ui_only_english") == "Only in English");
}

TEST_CASE ("A language variant is picked when only the language matches") {
    const Localization chinese (project (), "zh-cn");

    CHECK (chinese.resolve ("ui_background_mode") == "背景模式");
}

TEST_CASE ("An unknown language falls back to English") {
    const Localization localization (project (), "fr-fr");

    CHECK (localization.resolve ("ui_background_mode") == "Wallpaper Mode");
}

TEST_CASE ("Keys without a translation are made readable, real text is left alone") {
    const Localization localization (std::nullopt, "en-us");

    CHECK (localization.resolve ("ui_music_type_0") == "Music type 0");
    CHECK (localization.resolve ("Scale") == "Scale");
    CHECK (localization.resolve ("Speed &amp; <b>power</b>") == "Speed & power");
}

TEST_CASE ("Property texts and combo labels of a whole project are localized") {
    const JSON data = {
	{ "title", "Test" },
	{ "type", "web" },
	{ "file", "index.html" },
	{ "general",
	  { { "localization", project ().at ("localization") },
	    { "properties",
	      { { "mode",
		  { { "type", "combo" },
		    { "text", "ui_background_mode" },
		    { "value", 1 },
		    { "options", JSON::array ({ { { "label", "ui_only_english" }, { "value", 1 } } }) } } } } } } },
    };

    const auto localization = Localization (data.optional ("general"), "en-us");
    (void)localization;

    // ProjectParser needs an asset locator to build a Project, so the pieces are checked separately above and the
    // combo relabeling here through the property itself
    const auto property = WallpaperEngine::Data::Parsers::PropertyParser::parse (
	data.at ("general").at ("properties").at ("mode"), "mode"
    );
    auto* combo = dynamic_cast<WallpaperEngine::Data::Model::PropertyCombo*> (property.get ());

    REQUIRE (combo != nullptr);

    combo->relabel ([&] (const std::string& label) { return localization.resolve (label); });

    CHECK (combo->dump ().find ("Only in English") != std::string::npos);
}

TEST_CASE ("A table that is not an object or a text that is not a string is ignored") {
    const JSON data {
	{ "localization",
	  { { "en-us", { { "ui_a", "Alpha" }, { "ui_b", 5 }, { "ui_c", JSON::array () } } }, { "de-de", "kaputt" } } },
    };
    const Localization localization (data, "de-de");

    CHECK (localization.resolve ("ui_a") == "Alpha");
    CHECK (localization.resolve ("ui_b") == "B");
}

TEST_CASE ("Any English table serves when en-us is missing") {
    const JSON data {
	{ "localization",
	  { { "en-gb", { { "ui_mode", "Colour mode" } } }, { "de-de", { { "ui_other", "Anderes" } } } } },
    };
    const Localization localization (data, "fr-fr");

    CHECK (localization.resolve ("ui_mode") == "Colour mode");
}

TEST_CASE ("Without any English table the first table of the project answers") {
    const JSON data {
	{ "localization", { { "de-de", { { "ui_mode", "Modus" } } }, { "ja-jp", { { "ui_mode", "モード" } } } } },
    };
    const Localization localization (data, "fr-fr");

    CHECK (localization.resolve ("ui_mode") == "Modus");
}

TEST_CASE ("The system locale comes from the first variable that is set") {
    const auto restore = [] (const char* name, const char* value) {
	if (value == nullptr) {
	    unsetenv (name);
	} else {
	    setenv (name, value, 1);
	}
    };
    const char* all = getenv ("LC_ALL");
    const char* messages = getenv ("LC_MESSAGES");
    const char* lang = getenv ("LANG");
    const std::string savedAll = all != nullptr ? all : "";
    const std::string savedMessages = messages != nullptr ? messages : "";
    const std::string savedLang = lang != nullptr ? lang : "";

    unsetenv ("LC_ALL");
    unsetenv ("LC_MESSAGES");
    setenv ("LANG", "de_DE.UTF-8", 1);
    CHECK (Localization::systemLocale () == "de-de");

    setenv ("LC_MESSAGES", "pt_BR@euro", 1);
    CHECK (Localization::systemLocale () == "pt-br");

    setenv ("LC_ALL", "C", 1);
    CHECK (Localization::systemLocale () == "en-us");

    setenv ("LC_ALL", "", 1);
    unsetenv ("LC_MESSAGES");
    unsetenv ("LANG");
    CHECK (Localization::systemLocale () == "en-us");

    restore ("LC_ALL", all != nullptr ? savedAll.c_str () : nullptr);
    restore ("LC_MESSAGES", messages != nullptr ? savedMessages.c_str () : nullptr);
    restore ("LANG", lang != nullptr ? savedLang.c_str () : nullptr);
}

TEST_CASE ("A ui_ key the project does not translate takes Wallpaper Engine's own interface string") {
    const WallpaperEngine::Testing::TempDir scratch ("lwe-interface-strings-test");
    const auto& folder = scratch.root;
    std::ofstream (folder / "ui_en-us.json")
	<< R"({"ui_browse_properties_scheme_color": "Scheme color", "ui_only_english": "From WE"})";

    Localization::setInterfaceStrings (folder);
    const Localization localization (project (), "en-us");

    CHECK (localization.resolve ("ui_browse_properties_scheme_color") == "Scheme color");
    CHECK (localization.resolve ("ui_only_english") == "Only in English");
    CHECK (localization.resolve ("ui_not_anywhere_at_all") == "Not anywhere at all");

    Localization::setInterfaceStrings ({});
    CHECK (localization.resolve ("ui_browse_properties_scheme_color") == "Browse properties scheme color");
}
