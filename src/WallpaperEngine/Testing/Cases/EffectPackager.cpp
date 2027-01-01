#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Editor/EffectPackager.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PackageWriter.h"
#include "WallpaperEngine/Editor/SceneDocument.h"

using namespace WallpaperEngine::Editor;
using nlohmann::json;

namespace {
namespace fs = std::filesystem;

struct FakeAssets : WallpaperEngine::Testing::TempDir {
    FakeAssets () : TempDir ("lwe-fake-assets") {
	const auto write = [this] (const std::string& path, const std::string& text) {
	    WallpaperEngine::Testing::writeFile (root / path, text);
	};

	write (
	    "effects/demo/effect.json",
	    R"({"version": 1, "name": "demo", "passes": [{"material": "materials/effects/demo.json"}, {"material": "materials/effects/demo2.json"},],
	       "dependencies": ["materials/effects/demo.json", "shaders/effects/demo.frag", "shaders/effects/demo.vert", "materials/effects/demonormal.png", "materials/effects/demonormal.tex-json", "../escape.txt", "materials/effects/missing.json"]})"
	);
	write ("effects/demo/materials/effects/demo.json", R"({"passes": [{"shader": "effects/demo"}]})");
	write (
	    "effects/demo/shaders/effects/demo.frag",
	    "uniform sampler2D g_Texture0; // {\"hidden\":true}\n"
	    "uniform float g_Speed; // "
	    "{\"material\":\"speed\",\"label\":\"ui_editor_properties_speed\",\"default\":1,\"range\":[0.0, 10]}\n"
	    "uniform vec2 g_Friction; // {\"material\":\"friction\",\"default\":\"1 1\",\"linked\":true}\n"
	    "uniform float g_Plain;\n"
	    "void main () {}\n"
	);
	write (
	    "effects/demo/shaders/effects/demo.vert",
	    "uniform float g_Speed; // "
	    "{\"material\":\"speed\",\"label\":\"ui_editor_properties_speed\",\"default\":1}\nvoid main () {}\n"
	);
	write ("effects/demo/materials/effects/demonormal.tex-json", R"({"format": "rgba8888", "nomip": true})");
	write ("effects/other/effect.json", R"({"passes": []})");

	write (
	    "presets/sparks/preset.json",
	    R"({"name": "ui_sparks_title", "options": {"droplistOptions": [{"label": "ui_sparks_small", "value": 0}, {"label": "ui_sparks_other", "value": 1}]}, "variants": [
		   {"preview": "preview_small/project.json", "objects": [{"name": "Sparks small", "origin": "10.0 20.0 0.0", "particle": "particles/presets/sparks.json"}],
		    "dependencies": ["particles/presets/sparks.json", {"file": "materials/presets/sparks.json"}, "effects/demo/effect.json"]},
		   {"preview": "other/project.json", "objects": [], "dependencies": ["particles/presets/gone.json"]},
		   ],})"
	);
	write ("presets/sparks/particles/presets/sparks.json", R"({"material": "materials/presets/sparks.json"})");
	write ("presets/sparks/materials/presets/sparks.json", R"({"passes": []})");
	write ("effects/notaneffect/readme.txt", "no effect.json here");

	// a 4x4 png written by hand would need an encoder: use a tiny valid one (1x1 red)
	static const unsigned char png[]
	    = { 0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48,
		0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x02, 0x00, 0x00,
		0x00, 0x90, 0x77, 0x53, 0xde, 0x00, 0x00, 0x00, 0x0c, 0x49, 0x44, 0x41, 0x54, 0x08,
		0xd7, 0x63, 0xf8, 0xcf, 0xc0, 0x00, 0x00, 0x03, 0x01, 0x01, 0x00, 0x18, 0xdd, 0x8d,
		0xb0, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82 };

	fs::create_directories (root / "effects/demo/materials/effects");
	std::ofstream (root / "effects/demo/materials/effects/demonormal.png", std::ios::binary)
	    .write (reinterpret_cast<const char*> (png), sizeof (png));
    }
};
}

TEST_CASE ("effects are listed from the assets and packaged with what they need", "[editor]") {
    const FakeAssets assets;

    CHECK (EffectPackager::listEffects (assets.root) == std::vector<std::string> { "demo", "other" });
    CHECK_THROWS_WITH (
	EffectPackager::makeEffect (assets.root, "nothing"), Catch::Matchers::ContainsSubstring ("no effect")
    );
    CHECK_THROWS (EffectPackager::makeEffect (assets.root, "../demo"));

    const auto effect = EffectPackager::makeEffect (assets.root, "demo");

    CHECK (effect.entry["file"] == "effects/demo/effect.json");
    CHECK (effect.entry["name"] == "Demo");
    CHECK (effect.entry["visible"] == true);
    CHECK (effect.entry["passes"].size () == 2);

    REQUIRE (effect.files.count ("effects/demo/effect.json") == 1);
    const auto& definition = effect.files.at ("effects/demo/effect.json");

    CHECK_FALSE (json::parse (std::string (definition.begin (), definition.end ()), nullptr, false).is_discarded ());
    CHECK (effect.files.count ("materials/effects/demo.json") == 1);
    CHECK (effect.files.count ("shaders/effects/demo.frag") == 1);
    CHECK (effect.files.count ("shaders/effects/demo.vert") == 1);
    REQUIRE (effect.files.count ("materials/effects/demonormal.tex") == 1);
    CHECK (
	std::string (
	    effect.files.at ("materials/effects/demonormal.tex").begin (),
	    effect.files.at ("materials/effects/demonormal.tex").begin () + 8
	)
	== "TEXV0005"
    );
    CHECK (effect.files.count ("materials/effects/demonormal.png") == 0);
    CHECK (effect.files.count ("materials/effects/demonormal.tex-json") == 0);
    CHECK (effect.files.count ("materials/effects/missing.json") == 0);
    CHECK (effect.files.size () == 5);
}

TEST_CASE ("presets are listed by variant and packaged with their files and effects", "[editor]") {
    const FakeAssets assets;
    const auto variants = EffectPackager::listPresetVariants (assets.root);

    REQUIRE (variants.size () == 2);
    CHECK (variants[0].preset == "sparks");
    CHECK (variants[0].variant == 0);
    CHECK (variants[0].label == "small");
    CHECK (variants[1].label == "variant 2");
    CHECK (variants[0].titleKey == "ui_sparks_title");
    CHECK (variants[0].labelKey == "ui_sparks_small");
    CHECK (variants[1].labelKey == "ui_sparks_other");
    CHECK (variants[0].previewFolder == "presets/sparks/preview_small");
    CHECK (variants[1].previewFolder == "presets/sparks/other");

    const auto preset = EffectPackager::makePreset (assets.root, "sparks", 0);

    REQUIRE (preset.objects.size () == 1);
    CHECK (preset.objects[0]["name"] == "Sparks small");
    CHECK (preset.files.count ("particles/presets/sparks.json") == 1);
    CHECK (preset.files.count ("materials/presets/sparks.json") == 1);
    CHECK (preset.files.count ("effects/demo/effect.json") == 1);
    CHECK (preset.files.count ("shaders/effects/demo.frag") == 1);
    CHECK (preset.files.count ("materials/effects/demonormal.tex") == 1);

    CHECK_THROWS_WITH (
	EffectPackager::makePreset (assets.root, "sparks", 1), Catch::Matchers::ContainsSubstring ("which is not in")
    );
    CHECK_THROWS_WITH (
	EffectPackager::makePreset (assets.root, "sparks", 7), Catch::Matchers::ContainsSubstring ("no variant")
    );
    CHECK_THROWS_WITH (
	EffectPackager::makePreset (assets.root, "nothing", 0), Catch::Matchers::ContainsSubstring ("no preset")
    );
    CHECK_THROWS (EffectPackager::makePreset (assets.root, "../sparks", 0));
}

TEST_CASE ("the constants of an effect come from the annotated uniforms of its shaders", "[editor]") {
    const FakeAssets assets;
    const auto constants = EffectPackager::constants (assets.root, "demo");

    REQUIRE (constants.size () == 2);
    CHECK (constants[0].key == "speed");
    CHECK (constants[0].label == "ui_editor_properties_speed");
    CHECK (constants[0].glslType == "float");
    CHECK (constants[0].defaultValue == 1);
    CHECK (constants[0].hasRange);
    CHECK (constants[0].minimum == 0.0);
    CHECK (constants[0].maximum == 10.0);
    CHECK (constants[1].key == "friction");
    CHECK (constants[1].defaultValue == "1 1");
    CHECK_FALSE (constants[1].hasRange);
    CHECK (constants[1].pass == 0);

    CHECK (EffectPackager::constants (assets.root, "other").empty ());
    CHECK (EffectPackager::constants (assets.root, "missing").empty ());
    CHECK (EffectPackager::constants (assets.root, "../demo").empty ());
}

TEST_CASE ("a damaged material of an effect only leaves out its own constants", "[editor]") {
    std::map<std::string, std::string> files {
	{ "effect.json",
	  R"({"passes": [{"material": "broken.json"}, {"material": "list.json"}, 5, {"material": "good.json"}]})" },
	{ "broken.json", R"({"passes": [{"shader": "eff)" },
	{ "list.json", "[1]" },
	{ "good.json", R"({"passes": [{"shader": "good"}]})" },
	{ "shaders/good.frag", "uniform float g_Speed; // {\"material\":\"speed\",\"default\":1}\n" }
    };
    const EffectPackager::Reader read = [&files] (const std::string& path) {
	const auto found = files.find (path);

	return found != files.end () ? std::optional (found->second) : std::nullopt;
    };
    const auto constants = EffectPackager::constants (read, "effect.json");

    REQUIRE (constants.size () == 1);
    CHECK (constants[0].key == "speed");
    CHECK (constants[0].pass == 3);

    files["effect.json"] = "{";
    CHECK (EffectPackager::constants (read, "effect.json").empty ());
}

TEST_CASE ("a damaged annotation of an effect's shader only leaves out what it says", "[editor]") {
    const std::string filler (600000, 'a');
    std::map<std::string, std::string> files {
	{ "effect.json", R"({"passes": [{"material": "good.json"}]})" },
	{ "good.json", R"({"passes": [{"shader": "good"}]})" },
	{ "shaders/good.frag",
	  "uniform float g_Speed; // {\"material\":\"speed\",\"label\":5}\n"
	  "uniform float "
	      + filler
	      + "; // {\"material\":\"long\"}\n"
		"uniform float g_Long; // {\"material\":\""
	      + filler
	      + "\"}\n"
		"uniform float g_Deep; // {\"material\":\"deep\",\"default\":"
	      + std::string (100000, '[') + std::string (100000, ']')
	      + "}\n"
		"// [COMBO] {\"material\":\"m\",\"combo\":\"C\",\"options\":"
	      + std::string (100000, '[') + std::string (100000, ']')
	      + "}\n"
		"uniform sampler2D g_Texture99999999999999999999; // {\"label\":\"far\"}\n"
		"uniform sampler2D g_Texture2; // {\"label\":7,\"mode\":[],\"default\":3}\n"
		"uniform sampler2D g_Texture3; // {\"label\":\"mask\",\"mode\":\"opacitymask\",\"default\":3}\n" }
    };
    const EffectPackager::Reader read = [&files] (const std::string& path) {
	const auto found = files.find (path);

	return found != files.end () ? std::optional (found->second) : std::nullopt;
    };
    const auto constants = EffectPackager::constants (read, "effect.json");
    const auto slots = EffectPackager::textureSlots (read, "effect.json");

    REQUIRE (constants.size () == 2);
    CHECK (constants[0].key == "speed");
    CHECK (constants[0].label.empty ());
    CHECK (constants[1].key == filler);
    CHECK (EffectPackager::combos (read, "effect.json").empty ());

    REQUIRE (slots.size () == 1);
    CHECK (slots[0].slot == 3);
    CHECK (slots[0].mode == "opacitymask");
    CHECK (slots[0].defaultTexture.empty ());
}

TEST_CASE ("a new mask has the size the original gives it", "[editor]") {
    using WallpaperEngine::Editor::EffectPackager::maskSize;
    using Size = std::pair<int, int>;

    // sizes of masks in the library: 960 x 540, 960 x 607, 1920 x 1080 for a 4K picture
    CHECK (maskSize (1920, 1080, 0) == Size { 960, 540 });
    CHECK (maskSize (1920, 1214, 0) == Size { 960, 607 });
    CHECK (maskSize (3840, 2160, 0) == Size { 1920, 1080 });
    CHECK (maskSize (512, 512, 0) == Size { 512, 512 });
    CHECK (maskSize (513, 100, 0) == Size { 256, 50 });
    CHECK (maskSize (4000, 32, 0) == Size { 4000, 32 });
    CHECK (maskSize (32, 4000, 0) == Size { 32, 4000 });
    CHECK (maskSize (7680, 4320, 0) == Size { 1920, 1080 });
    CHECK (maskSize (7680, 1000, 0) == Size { 3840, 500 });
    CHECK (maskSize (1900, 8000, 0) == Size { 950, 4000 });
    CHECK (maskSize (1920, 1080, 1) == Size { 1920, 1080 });
    CHECK (maskSize (100, 20, 4) == Size { 25, 8 });
}

TEST_CASE ("an effect added to an object gets ids of its own and can be undone", "[editor]") {
    auto document = SceneDocument::blank2D (1920, 1080);
    const int layer = document.addObject (ObjectTemplates::solidLayer ("layer", 100, 100, 10, 10));
    const std::string untouched = document.text ();
    const json entry = { { "file", "effects/demo/effect.json" },
			 { "name", "Demo" },
			 { "passes", json::array ({ json::object (), json::object () }) },
			 { "visible", true } };

    const int first = document.addEffect (layer, entry);
    const int second = document.addEffect (layer, entry);
    const json* object = document.object (layer);

    REQUIRE (object != nullptr);
    REQUIRE ((*object)["effects"].size () == 2);
    CHECK (first != second);
    CHECK (first > layer);
    CHECK ((*object)["effects"][0]["id"] == first);
    CHECK ((*object)["effects"][0]["passes"][0]["id"] != (*object)["effects"][0]["passes"][1]["id"]);
    CHECK ((*object)["effects"][0]["passes"][1]["id"] != (*object)["effects"][1]["passes"][0]["id"]);
    CHECK (document.nextId () > (*object)["effects"][1]["passes"][1]["id"].get<int> ());

    document.removeEffect (layer, first);
    CHECK (document.object (layer)->at ("effects").size () == 1);
    CHECK (document.object (layer)->at ("effects")[0]["id"] == second);
    CHECK_THROWS (document.removeEffect (layer, 999));
    CHECK_THROWS (document.addEffect (777, entry));

    document.undo ();
    document.undo ();
    document.undo ();
    CHECK (document.text () == untouched);
}
