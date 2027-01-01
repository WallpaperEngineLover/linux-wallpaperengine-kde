#include <catch2/catch_test_macros.hpp>

#include <map>

#include "WallpaperEngine/Editor/PropertyCondition.h"

using namespace WallpaperEngine::Editor::PropertyCondition;

namespace {
bool check (const std::string& expression, const std::map<std::string, Value>& values) {
    return holds (expression, [&values] (const std::string& name) -> std::optional<Value> {
	const auto found = values.find (name);

	return found != values.end () ? std::optional<Value> (found->second) : std::nullopt;
    });
}
}

TEST_CASE ("a property condition reads the values of other properties", "[editor][condition]") {
    const std::map<std::string, Value> values = {
	{ "mode", 2.0 }, { "show", true }, { "hidden", false }, { "kind", std::string ("custom") }, { "count", 7.0 },
    };

    CHECK (check ("mode.value == 2", values));
    CHECK (!check ("mode.value == 3", values));
    CHECK (check ("mode.value == '2'", values));
    CHECK (!check ("mode.value === '2'", values));
    CHECK (check ("mode.value !== '2'", values));
    CHECK (check ("show.value", values));
    CHECK (check ("show.value == true", values));
    CHECK (!check ("hidden.value", values));
    CHECK (check ("!hidden.value", values));
    CHECK (check ("show.value && mode.value >= 2", values));
    CHECK (!check ("show.value && mode.value > 2", values));
    CHECK (check ("hidden.value || mode.value <= 2", values));
    CHECK (check ("kind.value === 'custom'", values));
    CHECK (check ("kind.value == \"custom\" && count.value != 3", values));
    CHECK (check ("(mode.value + 1) * 2 == 6", values));
    CHECK (check ("count.value % 4 == 3", values));
    CHECK (check ("show.value ? mode.value == 2 : false", values));
    CHECK (check ("hidden.value ? false : mode.value == 2", values));
}

TEST_CASE ("a property condition handles arrays and missing properties", "[editor][condition]") {
    const std::map<std::string, Value> values = { { "choice", 8.0 }, { "kind", std::string ("custom") } };

    CHECK (check ("[2, 5, 7,8].includes(choice.value)", values));
    CHECK (!check ("[2, 5, 7].includes(choice.value)", values));
    CHECK (check ("[2, 5, 8].includes(choice.value) && kind.value === 'custom'", values));
    CHECK (!check ("missing.value", values));
    CHECK (check ("!missing.value", values));
    CHECK (!check ("missing.value == 3", values));
    CHECK (check ("missing.value == undefined", values));
    CHECK (check ("choice.value;", values));
    CHECK (!check ("false", values));
    CHECK (check ("true", values));
}

TEST_CASE ("an empty or unreadable property condition shows the row", "[editor][condition]") {
    const std::map<std::string, Value> values = { { "a", 1.0 } };

    CHECK (check ("", values));
    CHECK (check ("   ", values));
    CHECK (check ("a.value == ", values));
    CHECK (check ("a.value ==== 1", values));
    CHECK (check ("foo(", values));
    CHECK (!evaluate ("a.value ==", [] (const std::string&) { return std::optional<Value> (); }).has_value ());
}

TEST_CASE ("the conditions of the library read", "[editor][condition]") {
    const std::map<std::string, Value> values = {
	{ "appdock", true },           { "enabled", true },      { "setup", false },
	{ "visual_audio_model", 3.0 }, { "settingslevel", 2.0 }, { "particles", true },
    };

    CHECK (check ("appdock.value == true && enabled.value == true && setup.value == true", values) == false);
    CHECK (check ("appdock.value == true && enabled.value == true", values));
    CHECK (check ("visual_audio_model.value == 3", values));
    CHECK (!check ("visual_audio_model.value == 2", values));
    CHECK (check ("particles.value && settingslevel.value >= 1", values));
}

TEST_CASE ("a number in a property condition is written like JavaScript does", "[editor][condition]") {
    const std::map<std::string, Value> values
	= { { "half", 0.5 }, { "tiny", 1.5e-7 }, { "small", 0.00001 }, { "big", 1e21 }, { "long", 123456789.25 } };

    CHECK (check ("half.value.toString() === '0.5'", values));
    CHECK (check ("half.value + 'x' === '0.5x'", values));
    CHECK (check ("(-half.value).toString() === '-0.5'", values));
    CHECK (check ("tiny.value.toString() === '1.5e-7'", values));
    CHECK (check ("small.value.toString() === '0.00001'", values));
    CHECK (check ("big.value.toString() === '1e+21'", values));
    CHECK (check ("long.value.toString() === '123456789.25'", values));
    CHECK (check ("(1200).toString() === '1200'", values));
    CHECK (check ("(1 / 0) + '' === 'Infinity'", values));
}

TEST_CASE ("a property condition that nests without end shows the row", "[editor][condition]") {
    CHECK (check (std::string (1000000, '('), {}));
    CHECK (check (std::string (1000000, '!') + "false", {}));
    CHECK (check (std::string (100, '(') + "true" + std::string (100, ')'), {}));
    CHECK (!check (std::string (100, '(') + "false" + std::string (100, ')'), {}));
}
