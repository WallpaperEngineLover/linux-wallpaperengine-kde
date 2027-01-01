#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "WallpaperEngine/Editor/CustomEffect.h"

using namespace WallpaperEngine::Editor;
using nlohmann::json;

namespace {
std::vector<uint8_t> bytes (const std::string& text) { return { text.begin (), text.end () }; }

std::string text (const CustomEffect::Made& made, const std::string& path) {
    const auto found = made.files.find (path);

    return found == made.files.end () ? std::string () : std::string (found->second.begin (), found->second.end ());
}
}

TEST_CASE ("a copied effect has files of its own", "[editor]") {
    const std::string file = "effects/blur/effect.json";
    CustomEffect::Files files {
	{ file, bytes (R"({"version": 1, "replacementkey": "blur", "name": "a", "description": "b", "group": "blur",
	    "preview": "p", "passes": [{"material": "materials/effects/blur_x.json"}],
	    "dependencies": ["materials/effects/blur_x.json", "shaders/effects/blur_x.frag", "shaders/effects/blur.h",
		"materials/util/noise.tex"]})") },
	{ "materials/effects/blur_x.json",
	  bytes (R"({"passes": [{"shader": "effects/blur_x", "textures": [null, "effects/blur_y", "util/noise"]}]})") },
	{ "shaders/effects/blur_x.frag",
	  bytes (
	      "#include \"effects/blur.h\"\r\n#include \"common.h\"\nuniform sampler2D g_Texture1; // "
	      "{\"default\":\"effects/blur_y\"}\nuniform float g_A; // {\"default\": 1}\nvoid main() {}\n"
	  ) },
	{ "shaders/effects/blur.h", bytes ("float blur;\n") },
	{ "materials/util/noise.tex", bytes ("blur") },
    };

    const auto made = CustomEffect::duplicate (files, file, "My Blur 2");

    CHECK (made.file == "effects/my_blur_2/effect.json");
    CHECK (made.files.size () == 5);

    const json definition = json::parse (text (made, made.file));

    CHECK (definition["name"] == "My Blur 2");
    CHECK (definition["group"] == "localeffects");
    CHECK (definition["replacementkey"] == "my_blur_2");
    CHECK (definition["version"] == 1);
    CHECK (CustomEffect::isCustom (definition));
    CHECK_FALSE (definition.contains ("description"));
    CHECK_FALSE (definition.contains ("preview"));
    CHECK (definition["passes"][0]["material"] == "materials/effects/my_blur_2_x.json");
    CHECK (
	CustomEffect::shadersOf (definition)
	== std::vector<std::string> { "shaders/effects/my_blur_2_x.frag", "shaders/effects/my_blur_2.h" }
    );
    CHECK (definition["dependencies"][3] == "materials/util/noise.tex");

    const json pass = json::parse (text (made, "materials/effects/my_blur_2_x.json"))["passes"][0];

    CHECK (pass["shader"] == "effects/my_blur_2_x");
    CHECK (pass["textures"] == json::parse (R"([null, "effects/my_blur_2_y", "util/noise"])"));
    CHECK (
	text (made, "shaders/effects/my_blur_2_x.frag")
	== "#include \"effects/my_blur_2.h\"\r\n#include \"common.h\"\r\nuniform sampler2D g_Texture1; // "
	   "{\"default\":\"effects/my_blur_2_y\"}\r\nuniform float g_A; // {\"default\": 1}\r\nvoid main() {}\r\n"
    );

    CHECK (CustomEffect::duplicate (made.files, made.file, "c").file == "effects/c/effect.json");
    files[file] = bytes ("{}");
    CHECK_THROWS (CustomEffect::duplicate (files, file, "x"));
}

// the files WE 2.9's editor writes for a new effect called "Vm Made"
TEST_CASE ("a new effect is written like WE writes it", "[editor]") {
    const std::string file = "effects/_empty/effect.json";
    const CustomEffect::Files files {
	{ file,
	  bytes (
	      R"({"version": 1, "replacementkey": "empty", "group": "colorize",
	    "passes": [{"material": "materials/effects/empty.json"}],
	    "dependencies": ["materials/effects/empty.json", "shaders/effects/empty.frag", "shaders/effects/empty.vert"]})"
	  ) },
	{ "materials/effects/empty.json",
	  bytes (R"({"passes": [{"shader": "effects/empty", "blending": "normal", "depthtest": "disabled",
	      "depthwrite": "disabled", "cullmode": "nocull"}]})") },
	{ "shaders/effects/empty.frag", bytes ("void main() {}\n") },
	{ "shaders/effects/empty.vert", bytes ("void main() {}\n") },
    };
    const auto made = CustomEffect::duplicate (files, file, "Vm Made");
    const auto lines = [&made] (const std::string& path) {
	std::string out = text (made, path);

	// WE's lines end with a carriage return as well
	CHECK (std::count (out.begin (), out.end (), '\r') == std::count (out.begin (), out.end (), '\n'));
	std::erase (out, '\r');

	return out;
    };

    CHECK (made.file == "effects/vm_made/effect.json");
    CHECK (lines (made.file) == R"({
	"dependencies" : 
	[
		"materials/effects/vm_made.json",
		"shaders/effects/vm_made.frag",
		"shaders/effects/vm_made.vert"
	],
	"editable" : true,
	"group" : "localeffects",
	"name" : "Vm Made",
	"passes" : 
	[
		{
			"material" : "materials/effects/vm_made.json"
		}
	],
	"replacementkey" : "vm_made",
	"version" : 1
})");
    CHECK (lines ("materials/effects/vm_made.json") == R"({
	"passes" : 
	[
		{
			"blending" : "normal",
			"cullmode" : "nocull",
			"depthtest" : "disabled",
			"depthwrite" : "disabled",
			"shader" : "effects/vm_made"
		}
	]
})");
    CHECK (text (made, "shaders/effects/vm_made.frag") == "void main() {}\r\n");
}
