#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Editor/PropertyTranslations.h"

using nlohmann::json;
using WallpaperEngine::Editor::PropertyTranslations;

namespace {
const std::vector<std::string> LANGUAGES { "en-us", "de-de", "fr-fr" };

json someProperties () {
    return json::parse (R"({
	"speed": { "type": "slider", "text": "Speed", "order": 1 },
	"mode": { "type": "combo", "text": "ui_editor_properties_mode", "order": 0,
	    "options": [ { "label": "Slow", "value": "1" }, { "label": "Fast", "value": "" } ] },
	"line": { "type": "divider", "text": "x", "order": 2 }
    })");
}
}

TEST_CASE ("property texts get a token once a second language is there", "[editor]") {
    PropertyTranslations texts (someProperties (), nullptr, LANGUAGES);

    REQUIRE (texts.rows ().size () == 4);
    CHECK (texts.rows ()[0].builtIn == "ui_editor_properties_mode");
    CHECK (texts.rows ()[1].token == "user_mode_1");
    CHECK (texts.rows ()[2].token == "user_mode_option_2");
    CHECK (texts.rows ()[3].token == "user_speed");
    CHECK (texts.text ("en-us", 3) == "Speed");
    CHECK (texts.result ().first == someProperties ());
    CHECK (texts.result ().second.is_null ());

    texts.setText ("en-us", 3, "Pace");
    CHECK (texts.check ().valid);
    CHECK (texts.result ().first["speed"]["text"] == "Pace");
    CHECK (texts.result ().second.is_null ());

    texts.setText ("de-de", 3, "Tempo");
    CHECK (texts.check ().valid);

    const auto [properties, localization] = texts.result ();

    CHECK (properties["speed"]["text"] == "user_speed");
    CHECK (properties["mode"]["options"][0]["label"] == "Slow");
    CHECK (
	localization == json ({ { "en-us", { { "user_speed", "Pace" } } }, { "de-de", { { "user_speed", "Tempo" } } } })
    );

    PropertyTranslations again (properties, localization, LANGUAGES);

    CHECK (again.result ().first == properties);
    CHECK (again.result ().second == localization);
    again.setText ("en-us", 3, "");

    const auto state = again.check ();

    CHECK (state.englishMissing);
    CHECK_FALSE (state.valid);
    CHECK (again.rows ()[3].invalid);
}

TEST_CASE ("property texts can be renamed, copied and pasted", "[editor]") {
    PropertyTranslations texts (someProperties (), nullptr, LANGUAGES);

    texts.setText ("de-de", 3, "Tempo");
    texts.setName (3, "pace");
    CHECK (texts.text ("de-de", 3) == "Tempo");
    texts.setName (3, "a b");
    CHECK_FALSE (texts.check ().valid);
    CHECK (texts.text ("de-de", 3) == "Tempo");
    texts.setName (3, "pace");
    CHECK (texts.check ().valid);

    // the field is emptied before the new name is typed
    texts.setName (3, "");
    CHECK (texts.text ("de-de", 3) == "Tempo");
    texts.setName (3, "r");
    texts.setName (3, "rhythm");
    CHECK (texts.text ("de-de", 3) == "Tempo");
    CHECK (texts.text ("en-us", 3) == "Speed");
    texts.setName (3, "pace");

    json copied = texts.exported ();

    CHECK (copied["fr-fr"]["user_mode_1"] == "");
    copied["fr-fr"]["user_mode_1"] = "Lent";
    copied["en-us"]["user_mode_option_2"] = "Quick";
    CHECK (texts.import (copied));
    CHECK (texts.rows ()[1].translated);

    const auto [properties, localization] = texts.result ();

    CHECK (properties["mode"]["options"][0]["label"] == "user_mode_1");
    CHECK (properties["mode"]["options"][1]["label"] == "Quick");
    CHECK (localization["fr-fr"] == json ({ { "user_mode_1", "Lent" } }));

    CHECK_FALSE (texts.import (json::array ()));
    CHECK_FALSE (texts.import ({ { "xx-xx", { { "user_a", "b" } } } }));
    CHECK_FALSE (texts.import ({ { "de-de", { { "other", "b" } } } }));
    CHECK (texts.result ().first == properties);
}

TEST_CASE ("a property text keeps its translations while a name is typed over others", "[editor]") {
    PropertyTranslations texts (someProperties (), nullptr, LANGUAGES);

    texts.setText ("de-de", 1, "Langsam");
    texts.setText ("de-de", 3, "Tempo");

    // through the name of another text to a longer one
    for (const char* name : { "", "m", "mode", "mode_1" }) {
	texts.setName (3, name);
    }

    CHECK (texts.text ("de-de", 3) == "Langsam");
    texts.setName (3, "mode_10");
    CHECK (texts.text ("de-de", 3) == "Tempo");
    CHECK (texts.text ("en-us", 3) == "Speed");
    CHECK (texts.text ("de-de", 1) == "Langsam");

    texts.setText ("de-de", 3, "Schwung");
    texts.setName (3, "mode");
    CHECK (texts.text ("de-de", 3) == "Schwung");
    texts.setName (3, "model");
    CHECK (texts.text ("de-de", 3) == "Schwung");
    CHECK (texts.result ().second["de-de"] == json ({ { "user_mode_1", "Langsam" }, { "user_model", "Schwung" } }));
}

TEST_CASE ("texts under other keys of a project's localization are kept", "[editor]") {
    const json table { { "en-us", { { "ui_info", "About" } } }, { "de-de", { { "ui_info", "Info" } } } };
    json properties = someProperties ();

    properties["speed"]["text"] = "ui_info";

    const auto [kept, localization] = PropertyTranslations (properties, table, LANGUAGES).result ();

    CHECK (kept == properties);
    CHECK (localization == table);
}

// what WE 2.9's editor saves when two of the texts get a Czech translation
TEST_CASE ("two translated texts are stored like WE stores them", "[editor]") {
    const json properties = json::parse (R"({
	"mytext": { "type": "bool", "text": "My own text", "order": 103, "value": true },
	"mycombo": { "type": "combo", "text": "Pick **one**", "order": 104, "value": "1",
	    "options": [ { "label": "First thing", "value": "1" }, { "label": "Second thing", "value": "2" } ] }
    })");
    PropertyTranslations texts (properties, nullptr, { "en-us", "cs-cz" });

    REQUIRE (texts.rows ().size () == 4);
    CHECK (texts.rows ()[3].token == "user_mycombo_2");
    texts.setText ("cs-cz", 0, "Muj text");
    texts.setText ("cs-cz", 2, "Prvni");

    const auto [stored, localization] = texts.result ();

    CHECK (stored["mytext"]["text"] == "user_mytext");
    CHECK (stored["mycombo"]["text"] == "Pick **one**");
    CHECK (stored["mycombo"]["options"][0]["label"] == "user_mycombo_1");
    CHECK (stored["mycombo"]["options"][1]["label"] == "Second thing");
    CHECK (localization == json::parse (R"({
	"cs-cz": { "user_mycombo_1": "Prvni", "user_mytext": "Muj text" },
	"en-us": { "user_mycombo_1": "First thing", "user_mytext": "My own text" }
    })"));
}
