#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Editor/Translator.h"

using namespace WallpaperEngine::Editor;
using json = nlohmann::json;

TEST_CASE ("an English label is translated through the original's keys", "[editor][translator]") {
    const json english
	= { { "ui_a", "Show Axis" }, { "ui_b", "Reset Layout" },     { "ui_c", "Save" },           { "ui_d", "Close" },
	    { "ui_e", "Close" },     { "ui_f", "<b>Bold</b> text" }, { "ui_g", "Hello {{name}}" }, { "ui_h", "Open" } };
    const json german = { { "ui_a", "Achse anzeigen" }, { "ui_b", "Layout zurücksetzen" },
			  { "ui_c", "Speichern" },      { "ui_d", "Schließen" },
			  { "ui_e", "Zumachen" },       { "ui_f", "<b>Fett</b>" },
			  { "ui_g", "Hallo {{name}}" }, { "ui_h", "Open" } };
    Translator translator;

    translator.load (english, german);
    CHECK (translator.active ());
    CHECK (translator.translate ("Show Axis") == "Achse anzeigen");
    CHECK (translator.translate (" Show Axis ") == " Achse anzeigen ");
    CHECK (translator.translate ("&Save") == "Speichern");
    CHECK (translator.translate ("Save...") == "Speichern...");
    CHECK (translator.translate ("Save:") == "Speichern:");
    CHECK (translator.translate ("Close") == "Close");
    CHECK (translator.translate ("Open") == "Open");
    CHECK (translator.translate ("Not one of the original's") == "Not one of the original's");
    CHECK (translator.translate ("Bold text") == "Bold text");
    CHECK (translator.translate ("") == "");
}

TEST_CASE ("a translator without a language leaves every text alone", "[editor][translator]") {
    Translator translator;

    CHECK (!translator.active ());
    CHECK (translator.translate ("Save") == "Save");
    CHECK (!translator.load (std::filesystem::path ("/nonexistent-locale"), "de-de"));
    CHECK (!translator.load (std::filesystem::path ("/nonexistent-locale"), "en-us"));
}

TEST_CASE ("the languages of a locale folder are listed", "[editor][translator]") {
    const WallpaperEngine::Testing::TempDir dir ("lwe-translator-test");
    const auto& folder = dir.root;

    for (const char* name :
	 { "ui_en-us.json", "ui_de-de.json", "ui_ja-jp.json", "core_de-de.json", "var_en-us.json" }) {
	std::ofstream (folder / name) << R"({"ui_x": "x"})";
    }

    std::ofstream (folder / "ui_en-us.json") << R"({"ui_x": "Save"})";
    std::ofstream (folder / "ui_de-de.json") << R"({"ui_x": "Speichern"})";

    const auto codes = Translator::languages (folder);

    REQUIRE (codes.size () == 2);
    CHECK (codes[0] == "de-de");
    CHECK (codes[1] == "ja-jp");
    CHECK (Translator::nameOf ("de-de") == "Deutsch");
    CHECK (Translator::nameOf ("xx-xx") == "xx-xx");
    CHECK (Translator::rightToLeft ("he-il"));
    CHECK (!Translator::rightToLeft ("de-de"));

    Translator translator;

    CHECK (translator.load (folder, "de-de"));
    CHECK (translator.translate ("Save") == "Speichern");
}

TEST_CASE ("a shown & stays one in the translation", "[editor][translator]") {
    Translator translator;

    translator.load (json { { "a", "Save & Load" } }, json { { "a", "Speichern & Laden" } });
    CHECK (translator.translate ("Save && Load") == "Speichern && Laden");
    CHECK (translator.translate ("Save && Load...") == "Speichern && Laden...");
}
