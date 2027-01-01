#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <fstream>

#include "TestSupport.h"
#include "WallpaperEngine/Editor/UserProperty.h"

using nlohmann::json;
using namespace WallpaperEngine::Editor::UserProperty;
using Catch::Approx;

TEST_CASE ("a user property's key comes from its title", "[editor]") {
    CHECK (keyOf ("Scheme Color") == "schemecolor");
    CHECK (keyOf ("2 Fast!") == "_2fast");
    CHECK (keyOf ("a_b-c") == "a_bc");
    CHECK (keyOf ("\u00dc \u4e2d") == "newproperty");
    CHECK (keyOf ("") == "newproperty");
}

TEST_CASE ("changing the type of a user property leaves nothing of the old one", "[editor]") {
    json property = { { "text", "Speed" }, { "type", "color" }, { "order", 3 }, { "condition", "a.value" } };

    setType (property, "slider");
    CHECK (property["min"] == 0);
    CHECK (property["fraction"] == true);
    finish (property);
    CHECK (property["step"] == 1);

    setType (property, "text");
    CHECK (property["alerttype"] == "none");
    CHECK_FALSE (property.contains ("min"));
    CHECK (property["text"] == "Speed");
    finish (property);
    CHECK_FALSE (property.contains ("fraction"));

    setType (property, "groupend");
    finish (property);
    CHECK (property == json { { "type", "groupend" }, { "order", 3 } });
}

TEST_CASE ("a slider's step follows its decimal places", "[editor]") {
    json property = { { "type", "slider" }, { "fraction", true }, { "precision", 3 } };

    finish (property);
    CHECK (property["step"].get<double> () == Approx (0.01));

    property["precision"] = 9;
    finish (property);
    CHECK (property["precision"] == 4);

    property["fraction"] = false;
    finish (property);
    CHECK_FALSE (property.contains ("step"));
    CHECK_FALSE (property.contains ("precision"));
    CHECK (property["fraction"] == false);
}

TEST_CASE ("a divider has the colour or hue of its style", "[editor]") {
    json property = { { "type", "divider" }, { "text", "x" }, { "style", "shimmer" }, { "hue", 0.5 } };

    finish (property);
    CHECK_FALSE (property.contains ("text"));
    CHECK_FALSE (property.contains ("hue"));
    CHECK (property["color"] == "0.933333 0.933333 0.933333");

    property["style"] = "warp";
    fitDivider (property, true);
    CHECK_FALSE (property.contains ("color"));
    CHECK (property["hue"].get<double> () == Approx (204.0 / 360));

    property["hue"] = -0.25;
    finish (property);
    CHECK (property["hue"].get<double> () == Approx (0.75));

    property["style"] = "unknown";
    finish (property);
    CHECK (property["style"] == "fade");
    CHECK_FALSE (property.contains ("hue"));
}

TEST_CASE ("a combo starts with one of its options", "[editor]") {
    json property = { { "type", "combo" },
		      { "value", "z" },
		      { "options", { { { "label", "A" }, { "value", 1 } }, { { "label", "B" }, { "value", "b" } } } } };

    finish (property);
    CHECK (property["value"] == 1);
    property["value"] = "b";
    finish (property);
    CHECK (property["value"] == "b");

    property["options"] = { "damaged" };
    finish (property);
    CHECK (property["value"].is_null ());
}

TEST_CASE ("pictures of user properties stay in the project's assets", "[editor]") {
    CHECK (isPicturePath ("assets/a.png"));
    CHECK (isPicturePath ("assets\\sub\\a.WEBP"));
    CHECK_FALSE (isPicturePath ("assets/../a.png"));
    CHECK_FALSE (isPicturePath ("assets//a.png"));
    CHECK_FALSE (isPicturePath ("assets/a.bmp"));
    CHECK_FALSE (isPicturePath ("materials/a.png"));
    CHECK_FALSE (isPicturePath ("assets/c:a.png"));

    const WallpaperEngine::Testing::TempDir scratch ("lwe-user-property-test");
    const auto& root = scratch.root;
    const auto write
	= [] (const std::filesystem::path& file, size_t bytes) { std::ofstream (file) << std::string (bytes, 'x'); };

    write (root / "a.png", 10);
    write (root / "big.png", PICTURE_BYTES + 1);
    write (root / "a.txt", 10);

    const auto [path, bytes] = loadPicture (root / "a.png");

    CHECK (path == "assets/a.png");
    CHECK (bytes.size () == 10);
    CHECK_THROWS (loadPicture (root / "big.png"));
    CHECK_THROWS (loadPicture (root / "a.txt"));
    CHECK_THROWS (loadPicture (root / "gone.png"));
}

TEST_CASE ("property texts are marked up like the original's", "[editor]") {
    using WallpaperEngine::Editor::UserProperty::richText;

    CHECK (richText ("a *b* **c** ~~d~~") == "a <i>b</i> <b>c</b> <s>d</s>");
    CHECK (
	richText ("[Wallpaper Engine](www.wallpaperengine.io)")
	== "<a href=\"https://www.wallpaperengine.io\">Wallpaper Engine</a>"
    );
    CHECK (richText ("[a](https://b.org/c)") == "<a href=\"https://b.org/c\">a</a>");
    CHECK (richText ("[a](javascript:b)") == "[a](javascript:b)");
    CHECK (richText ("<b>x</b><img src=\"y\">\n2 < 3") == "<b>x</b>&lt;img src=\"y\"&gt;<br/>2 &lt; 3");
    CHECK (richText ("***a**") == "*<b>a</b>");
    CHECK (richText ("~~~d~~ a** b") == "~<s>d</s> a** b");
    CHECK (richText ("*a\nb* [][x](y.z)") == "*a<br/>b* [][x](y.z)");
    CHECK (richText ("[q [r](s.de)") == "<a href=\"https://s.de\">q [r</a>");
}

// std::regex of GCC 15 and before needs more stack than there is for this
TEST_CASE ("a property text with a picture in it is marked up as well", "[editor]") {
    using WallpaperEngine::Editor::UserProperty::richText;

    const std::string picture (600000, 'A');

    CHECK (richText ("* " + picture) == "* " + picture);
    CHECK (richText ("*" + picture + "*") == "<i>" + picture + "</i>");
    CHECK (richText ("[" + picture + "](a.de/" + picture + ")").ends_with ("\">" + picture + "</a>"));
    CHECK (richText (std::string (300000, '[')) == std::string (300000, '['));
}
