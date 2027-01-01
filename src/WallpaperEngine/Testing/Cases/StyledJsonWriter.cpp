#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "TestSupport.h"
#include "WallpaperEngine/Editor/StyledJsonWriter.h"

using namespace WallpaperEngine::Editor;
using nlohmann::json;

TEST_CASE ("styled writer prints a scene the way the editor does", "[editor]") {
    const std::string text = "{\n"
			     "\t\"camera\" : \n"
			     "\t{\n"
			     "\t\t\"center\" : \"0.00000 0.00000 -1.00000\",\n"
			     "\t\t\"up\" : \"0.00000 1.00000 0.00000\"\n"
			     "\t},\n"
			     "\t\"general\" : \n"
			     "\t{\n"
			     "\t\t\"bloomstrength\" : 1.3,\n"
			     "\t\t\"clearenabled\" : null,\n"
			     "\t\t\"zoom\" : 2.0\n"
			     "\t},\n"
			     "\t\"objects\" : \n"
			     "\t[\n"
			     "\t\t{\n"
			     "\t\t\t\"id\" : 12,\n"
			     "\t\t\t\"textures\" : [ null, \"util/white\" ],\n"
			     "\t\t\t\"visible\" : false\n"
			     "\t\t},\n"
			     "\t\t{}\n"
			     "\t],\n"
			     "\t\"paths\" : [ \"scripts/camera_00.json\" ]\n"
			     "}";

    REQUIRE (writeStyled (json::parse (text), DoubleStyle::Shortest, LineEnding::Lf) == text);

    std::string crlf;

    for (const char c : text) {
	if (c == '\n') {
	    crlf += '\r';
	}

	crlf += c;
    }

    REQUIRE (writeStyled (json::parse (text)) == crlf);
}

TEST_CASE ("styled writer keeps the two double styles apart", "[editor]") {
    const json value = json::parse (R"({"a": 0.3, "b": 18.0, "c": 7, "d": 1e-7})");

    REQUIRE (
	writeStyled (value, DoubleStyle::Shortest, LineEnding::Lf)
	== "{\n\t\"a\" : 0.3,\n\t\"b\" : 18.0,\n\t\"c\" : 7,\n\t\"d\" : 1e-07\n}"
    );
    REQUIRE (
	writeStyled (value, DoubleStyle::Digits17, LineEnding::Lf)
	== "{\n\t\"a\" : 0.29999999999999999,\n\t\"b\" : 18.0,\n\t\"c\" : 7,\n\t\"d\" : 9.9999999999999995e-08\n}"
    );
}

TEST_CASE ("styled writer wraps arrays by their width in bytes", "[editor]") {
    const std::string ascii (60, 'a');
    std::string wide;

    for (int i = 0; i < 20; i++) {
	wide += "\xE6\x94\xBE";
    }

    json shortArray = json::array ({ ascii });
    json longArray = json::array ({ wide, wide });

    REQUIRE (writeStyled (shortArray, DoubleStyle::Shortest, LineEnding::Lf) == "[ \"" + ascii + "\" ]");
    REQUIRE (
	writeStyled (longArray, DoubleStyle::Shortest, LineEnding::Lf)
	== "[\n\t\"" + wide + "\",\n\t\"" + wide + "\"\n]"
    );
    REQUIRE (writeStyled (json::array (), DoubleStyle::Shortest, LineEnding::Lf) == "[]");
}

TEST_CASE ("styled writer wraps long and nested arrays", "[editor]") {
    json numbers = json::array ();

    for (int i = 0; i < 30; i++) {
	numbers.push_back (i);
    }

    const std::string text = writeStyled (numbers, DoubleStyle::Shortest, LineEnding::Lf);

    REQUIRE (text.substr (0, 5) == "[\n\t0,");
    REQUIRE (text.back () == ']');
    REQUIRE (
	writeStyled (json::parse ("[[1, 2], [3]]"), DoubleStyle::Shortest, LineEnding::Lf)
	== "[\n\t[ 1, 2 ],\n\t[ 3 ]\n]"
    );
    REQUIRE (
	writeStyled (json::parse (R"({"a": [{"b": 1}]})"), DoubleStyle::Shortest, LineEnding::Lf)
	== "{\n\t\"a\" : \n\t[\n\t\t{\n\t\t\t\"b\" : 1\n\t\t}\n\t]\n}"
    );
}

TEST_CASE ("styled writer escapes like JsonCpp", "[editor]") {
    const json value = json::parse (R"({"s": "a\"b\\c\nd\u0001/é"})");

    REQUIRE (
	writeStyled (value, DoubleStyle::Shortest, LineEnding::Lf)
	== "{\n\t\"s\" : \"a\\\"b\\\\c\\nd\\u0001/\xC3\xA9\"\n}"
    );
}

TEST_CASE ("styled writer reproduces the files of the original editor", "[.editorjson]") {
    const char* dir = std::getenv ("LWE_EDITOR_JSON_DIR");

    if (dir == nullptr) {
	SKIP ("LWE_EDITOR_JSON_DIR is not set");
    }

    int checked = 0;
    std::string failures;

    for (const auto& entry : std::filesystem::recursive_directory_iterator (dir)) {
	if (!entry.is_regular_file () || entry.path ().filename () != "scene.json") {
	    continue;
	}

	const std::string text = WallpaperEngine::Testing::readFile (entry.path ());
	const json document = json::parse (text, nullptr, false);

	if (document.is_discarded ()) {
	    continue;
	}

	checked++;

	if (writeStyled (document, DoubleStyle::Shortest) != text
	    && writeStyled (document, DoubleStyle::Digits17) != text) {
	    failures += entry.path ().string () + "\n";
	}
    }

    INFO (failures);
    REQUIRE (checked > 0);
    REQUIRE (failures.empty ());
}

TEST_CASE ("doubles are written with %g's six digits first and more only when they do not read back", "[editor]") {
    // a scene's `farz` in the library is 1e+08, next to 0.01 and 100.0
    const nlohmann::json values = {
	{ "far", 100000000.0 }, { "small", 0.01 }, { "round", 100.0 }, { "million", 1234567.0 }, { "third", 0.1 + 0.2 }
    };
    const std::string text = WallpaperEngine::Editor::writeStyled (values);

    CHECK (text.find ("\"far\" : 1e+08") != std::string::npos);
    CHECK (text.find ("\"small\" : 0.01") != std::string::npos);
    CHECK (text.find ("\"round\" : 100.0") != std::string::npos);
    CHECK (text.find ("\"million\" : 1234567.0") != std::string::npos);
    CHECK (text.find ("\"third\" : 0.30000000000000004") != std::string::npos);
}

TEST_CASE ("the text inside a model has eight digits and no spaces", "[editor]") {
    const json value = json::parse (
	R"({"b": [6.900000095367432, 5.0, 123456789.123, 1e-7, 100000000.0, -12], "a": {}, "c": {"\"": null}})"
    );

    CHECK (writeCompact (value) == R"({"a":{},"b":[6.9000001,5.0,1.2345679e+08,1e-07,1e+08,-12],"c":{"\"":null}})");
}
