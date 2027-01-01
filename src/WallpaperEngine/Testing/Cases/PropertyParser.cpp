#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Data/Parsers/PropertyParser.h"
#include "WallpaperEngine/Data/Utils/LeavesFolder.h"

using WallpaperEngine::Data::JSON::JSON;
using WallpaperEngine::Data::Model::DynamicValue;
using WallpaperEngine::Data::Parsers::PropertyParser;

TEST_CASE ("Bool properties without a value default to false") {
    const JSON propertyData = {
	{ "type", "bool" },
	{ "text", "Enabled" },
    };

    const auto property = PropertyParser::parse (propertyData, "enabled");

    REQUIRE (property != nullptr);
    CHECK (property->getType () == DynamicValue::Boolean);
    CHECK_FALSE (property->getBool ());
}

TEST_CASE ("Directory properties are parsed as file-like properties") {
    const JSON propertyData = {
	{ "type", "directory" },
	{ "text", "Folder" },
    };

    const auto property = PropertyParser::parse (propertyData, "folder");

    REQUIRE (property != nullptr);
    CHECK (property->dump ().find ("folder - file") != std::string::npos);
}
TEST_CASE ("Directory properties remember they are directories and what file type they hold") {
    const auto directory = PropertyParser::parse (
	JSON { { "type", "directory" }, { "text", "Videos" }, { "fileType", "video" }, { "mode", "fetchall" } },
	"vidDir"
    );
    const auto file = PropertyParser::parse (JSON { { "type", "file" }, { "text", "Image" } }, "image");

    const auto* asDirectory = dynamic_cast<const WallpaperEngine::Data::Model::PropertyFile*> (directory.get ());
    const auto* asFile = dynamic_cast<const WallpaperEngine::Data::Model::PropertyFile*> (file.get ());

    REQUIRE (asDirectory != nullptr);
    REQUIRE (asFile != nullptr);
    CHECK (asDirectory->isDirectory ());
    CHECK (asDirectory->getFileType () == "video");
    CHECK_FALSE (asFile->isDirectory ());
    CHECK (asFile->getFileType ().empty ());
}

TEST_CASE ("File and directory properties drop an absolute default, only the user points them at the disk") {
    const auto root
	= PropertyParser::parse (JSON { { "type", "directory" }, { "text", "Root" }, { "value", "/" } }, "root");
    const auto file
	= PropertyParser::parse (JSON { { "type", "file" }, { "text", "Image" }, { "value", "/etc/passwd" } }, "image");
    const auto relative = PropertyParser::parse (
	JSON { { "type", "file" }, { "text", "Image" }, { "value", "images/a.png" } }, "bundled"
    );

    REQUIRE (root != nullptr);
    REQUIRE (file != nullptr);
    REQUIRE (relative != nullptr);
    CHECK (root->getString ().empty ());
    CHECK (file->getString ().empty ());
    CHECK (relative->getString () == "images/a.png");
}

TEST_CASE ("UI-only description lines with made up types are parsed as plain text") {
    for (const char* type : { "txt", "test", "label" }) {
	const JSON propertyData = {
	    { "type", type },
	    { "text", "ui_some_tip" },
	    { "value", "1 0 0" },
	};

	CHECK (PropertyParser::parse (propertyData, "tip") != nullptr);
    }
}

TEST_CASE ("Combo properties can be given a value the wallpaper did not list") {
    const JSON propertyData = {
	{ "type", "combo" },
	{ "text", "Interval" },
	{ "value", 1 },
	{ "options",
	  JSON::array ({ { { "label", "1 min" }, { "value", 1 } }, { { "label", "5 min" }, { "value", 5 } } }) },
    };

    const auto property = PropertyParser::parse (propertyData, "interval");
    auto* combo = dynamic_cast<WallpaperEngine::Data::Model::PropertyCombo*> (property.get ());

    REQUIRE (combo != nullptr);

    combo->update (std::string ("0.5"), DynamicValue::UpdateSource::User);
    CHECK (combo->getString () == "1");

    combo->allowValue ("0.5");
    combo->update (std::string ("0.5"), DynamicValue::UpdateSource::User);
    CHECK (combo->getString () == "0.5");
}

TEST_CASE ("The 2.9 layout entries are no properties of the scene") {
    for (const char* type : { "divider", "image", "button", "quickeffect" }) {
	const auto layout = JSON::parse (std::string (R"({"type": ")") + type + R"(", "text": "x", "order": 3})");

	CHECK (PropertyParser::parse (layout, "entry") == nullptr);
    }
}

TEST_CASE ("A color property without a value is no property, bindings keep their own value") {
    const auto bare = JSON::parse (R"({"order": 0, "text": "ui_browse_properties_scheme_color", "type": "color"})");
    const auto empty = JSON::parse (R"({"type": "color", "value": null})");
    const auto set = JSON::parse (R"({"type": "color", "value": "1 0 0"})");

    CHECK (PropertyParser::parse (bare, "schemecolor") == nullptr);
    CHECK (PropertyParser::parse (empty, "schemecolor") == nullptr);
    REQUIRE (PropertyParser::parse (set, "schemecolor") != nullptr);
}

TEST_CASE ("A preset's picture setting may not leave the preset's folder") {
    using WallpaperEngine::Data::Utils::leavesFolder;

    for (const char* path : { "/etc/passwd", "\\\\server\\share", "C:\\a.png", "file:///a.png", "..", "../a.png",
			      "a/../../b.png", "a\\..\\b.png" }) {
	CAPTURE (path);
	CHECK (leavesFolder (path));
    }

    for (const char* path : { "", "files/a.png", "util/white", "files/a..b.png", "..a/b.png",
			      "files/.."
			      "x" }) {
	CAPTURE (path);
	CHECK_FALSE (leavesFolder (path));
    }
}

TEST_CASE ("Combo options with a fraction or a bool keep their value") {
    const auto property = PropertyParser::parse (
	JSON::parse (R"({ "type": "combo", "value": 0.5, "options": [
	    { "label": "10 s", "value": 0.16 }, { "label": "30 s", "value": 0.5 }, { "label": "1 min", "value": 1.0 },
	    { "label": "5 min", "value": 5 }, { "label": "never", "value": false } ] })"),
	"imageswitchtimes"
    );

    REQUIRE (property != nullptr);
    CHECK (property->getString () == "0.5");

    for (const std::string value : { "0.16", "1", "5", "false" }) {
	property->update (value, DynamicValue::UpdateSource::User);
	CHECK (property->getString () == value);
    }
}

TEST_CASE ("The values of file and text properties are listed") {
    const auto file = PropertyParser::parse (
	JSON { { "type", "file" }, { "text", "Image" }, { "value", "images/a.png" } }, "image"
    );
    const auto text
	= PropertyParser::parse (JSON { { "type", "textinput" }, { "text", "Name" }, { "value", "hello" } }, "name");

    CHECK (file->dump ().find ("Value: images/a.png") != std::string::npos);
    CHECK (text->dump ().find ("Value: hello") != std::string::npos);
}
