#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Editor/PropertyBinding.h"

using namespace WallpaperEngine::Editor;
using nlohmann::json;

TEST_CASE ("bindings of layers and effects", "[editor]") {
    json layer = json::parse (R"({"alpha": 0.5, "effects": [{"id": 7, "visible": true, "passes": [{}, {}]}]})");
    const PropertyBinding::Target strength { "strength", 7, 1 };

    CHECK (PropertyBinding::find (layer, strength) == nullptr);
    CHECK (*PropertyBinding::find (layer, { "alpha" }) == 0.5);
    CHECK (*PropertyBinding::find (layer, { "visible", 7 }) == true);
    CHECK_FALSE (PropertyBinding::store (layer, { "strength", 7, 2 }, 1));
    CHECK_FALSE (PropertyBinding::store (layer, { "strength", 8, 0 }, 1));

    json value = PropertyBinding::withPart (0.25, "user", "mine");

    CHECK (value == json ({ { "user", "mine" }, { "value", 0.25 } }));
    REQUIRE (PropertyBinding::store (layer, strength, value));
    CHECK (layer["effects"][0]["passes"][1]["constantshadervalues"]["strength"] == value);

    // a new value keeps the binding, an animation takes the property's place, a script stands beside it
    value = PropertyBinding::withValue (value, 0.75);
    CHECK (value == json ({ { "user", "mine" }, { "value", 0.75 } }));
    CHECK (PropertyBinding::withValue ({ { "script", "s" } }, true) == json ({ { "script", "s" }, { "value", true } }));
    CHECK (PropertyBinding::withValue (nullptr, 1) == 1);
    value = PropertyBinding::withPart (value, "script", "s");
    CHECK (value.contains ("user"));
    CHECK (value["scriptproperties"] == json::object ());
    value = PropertyBinding::withPart (value, "animation", json::object ());
    CHECK_FALSE (value.contains ("user"));
    value = PropertyBinding::withPart (value, "animation", nullptr);
    value = PropertyBinding::withPart (value, "script", nullptr);
    CHECK (value == 0.75);

    REQUIRE (PropertyBinding::store (layer, strength, nullptr));
    CHECK (layer["effects"][0]["passes"][1] == json::object ());
}

TEST_CASE ("bindings of particle instances, clips and the scene", "[editor]") {
    json layer = json::parse (R"({"animationlayers": [{"id": 4, "rate": 1.0}]})");

    REQUIRE (PropertyBinding::store (layer, PropertyBinding::targetOf ("instanceoverride.size"), 2));
    CHECK (layer["instanceoverride"]["size"] == 2);

    const auto rate = PropertyBinding::targetOf ("animationlayers.4.rate");

    CHECK (rate.clip == 4);
    CHECK (*PropertyBinding::find (layer, rate) == 1.0);
    REQUIRE (PropertyBinding::store (layer, rate, 3));
    CHECK (layer["animationlayers"][0]["rate"] == 3);
    CHECK_FALSE (PropertyBinding::store (layer, PropertyBinding::targetOf ("animationlayers.5.rate"), 3));
    CHECK (PropertyBinding::targetOf ("general.bloom").section == "general");
    CHECK (PropertyBinding::targetOf ("alpha").section.empty ());
}

TEST_CASE ("user properties by the kind of value", "[editor]") {
    using Types = std::vector<std::string>;

    CHECK (PropertyBinding::typesFor (1.5, false) == Types { "slider" });
    CHECK (PropertyBinding::typesFor ("0.5 0.5", false) == Types { "slider" });
    CHECK (PropertyBinding::typesFor ("1 1 1", true) == Types { "color" });
    CHECK (PropertyBinding::typesFor (true, false) == Types { "bool", "combo" });
    CHECK (PropertyBinding::typesFor ("Hello you", false) == Types { "textinput" });
    CHECK (PropertyBinding::link ("a", { { "type", "slider" } }, "x") == "a");
    CHECK (
	PropertyBinding::link ("a", { { "type", "combo" } }, "x") == json ({ { "name", "a" }, { "condition", "x" } })
    );
}

TEST_CASE ("user textures of a pass", "[editor]") {
    json pass = json::object ();

    PropertyBinding::setUserTexture (pass, 1, "picture");
    CHECK (pass["usertextures"] == json::parse (R"([null, "picture"])"));
    PropertyBinding::setUserTexture (pass, 2, "$mediaThumbnail");
    CHECK (PropertyBinding::userTexture (pass, 2) == json ({ { "name", "$mediaThumbnail" }, { "type", "system" } }));
    CHECK (PropertyBinding::userTexture (pass, 0).is_null ());
    PropertyBinding::setUserTexture (pass, 2, "");
    PropertyBinding::setUserTexture (pass, 1, "");
    CHECK (pass == json::object ());
}

TEST_CASE ("taking a value away that is not there leaves the layer alone", "[editor]") {
    json layer = json::parse (R"({"id": 1, "instanceoverride": null, "effects": [{"id": 7, "passes": [{}]}]})");
    const json before = layer;

    CHECK (PropertyBinding::store (layer, { "size", -1, -1, -1, "instanceoverride" }, nullptr));
    CHECK (PropertyBinding::store (layer, { "size", -1, -1, -1, "other" }, nullptr));
    CHECK (PropertyBinding::store (layer, { "strength", 7, 0 }, nullptr));
    CHECK (layer == before);
    CHECK (PropertyBinding::store (layer, { "size", -1, -1, -1, "instanceoverride" }, 2));
    CHECK (layer["instanceoverride"] == json ({ { "size", 2 } }));
}
