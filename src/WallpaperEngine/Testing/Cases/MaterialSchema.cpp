#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Editor/MaterialSchema.h"

using namespace WallpaperEngine::Editor;
using nlohmann::json;

namespace {
namespace fs = std::filesystem;

struct ShaderFolder : WallpaperEngine::Testing::TempDir {
    ShaderFolder () : TempDir ("lwe-material-schema") {
	fs::create_directories (root / "shaders");

	std::ofstream (root / "shaders/demo.frag", std::ios::binary) << R"(
// [COMBO] {"material":"ui_editor_properties_lighting","combo":"LIGHTING","default":1}
// [COMBO] {"material":"ui_editor_properties_toon_shading","combo":"TOON","default":0,"require":{"LIGHTING":1}}
// [COMBO] {"material":"mode","combo":"MODE","type":"options","default":1,"options":{"One":0,"Two":1}}

uniform sampler2D g_Texture0; // {"material":"albedo","label":"ui_editor_properties_albedo","default":"util/white"}
uniform sampler2D g_Texture1; // {"label":"ui_editor_properties_normal_map","combo":"NORMALMAP"}
uniform sampler2D g_Texture2; // {"combo":"PBRMASKS","components":[{"label":"metal","combo":"METALLIC_MAP"},{"label":"rough","combo":"ROUGHNESS_MAP"}]}
uniform sampler2D g_Texture7; // {"hidden":true,"default":"_alias_lightCookie"}
uniform float g_Metallic; // {"material":"metallic","label":"ui_editor_properties_metallic","default":0,"range":[0,1],"group":"ui_editor_properties_material"}
uniform vec3 g_TintColor; // {"material":"color","label":"ui_editor_properties_tint_color","type":"color","default":"1 1 1"}
uniform float g_Plain; // not annotated
)";
	std::ofstream (root / "shaders/demo.vert", std::ios::binary) << R"(
uniform float g_Metallic; // {"material":"metallic","default":0.5}
uniform float g_Rim; // {"material":"rim","default":2,"range":[0,5],"require":{"TOON":1}}
)";
    }
};
}

TEST_CASE ("a shader's annotations become combos, textures and constants", "[editor]") {
    const ShaderFolder assets;
    const auto schema = MaterialSchema::describe (assets.root, "demo");

    REQUIRE (schema.combos.size () == 5);
    CHECK (schema.combos[0].name == "LIGHTING");
    CHECK (schema.combos[0].defaultValue == 1);
    CHECK (schema.combos[1].require == json { { "LIGHTING", 1 } });
    REQUIRE (schema.combos[2].options.size () == 2);
    CHECK (schema.combos[2].options[1] == std::pair<std::string, int> { "Two", 1 });
    CHECK (schema.combos[3].name == "NORMALMAP");
    CHECK (schema.combos[4].name == "PBRMASKS");

    REQUIRE (schema.textures.size () == 4);
    CHECK (schema.textures[0].defaultTexture == "util/white");
    CHECK (schema.textures[1].combo == "NORMALMAP");
    REQUIRE (schema.textures[2].components.size () == 2);
    CHECK (schema.textures[2].components[1].second == "ROUGHNESS_MAP");
    CHECK (schema.textures[3].hidden);

    // the vertex file is read first: the fragment file's repeat of a constant fills in its label, group and range
    REQUIRE (schema.constants.size () == 3);
    CHECK (schema.constants[0].key == "metallic");
    CHECK (schema.constants[0].group == "ui_editor_properties_material");
    CHECK (schema.constants[0].hasRange);
    CHECK (schema.constants[0].label == "ui_editor_properties_metallic");
    CHECK (schema.constants[1].key == "rim");
    CHECK (schema.constants[1].require == json { { "TOON", 1 } });
    CHECK (schema.constants[2].defaultValue == "1 1 1");

    CHECK (MaterialSchema::describe (assets.root, "../demo").combos.empty ());
    CHECK (MaterialSchema::describe (assets.root, "nothing").textures.empty ());
}

TEST_CASE ("combo requirements and the blank material", "[editor]") {
    CHECK (MaterialSchema::satisfied ({ { "LIGHTING", 1 } }, { { "LIGHTING", 1 } }));
    CHECK_FALSE (MaterialSchema::satisfied ({ { "LIGHTING", 1 } }, { { "LIGHTING", 0 } }));
    CHECK_FALSE (MaterialSchema::satisfied ({ { "LIGHTING", 1 } }, {}));
    CHECK (MaterialSchema::satisfied (json::object (), {}));

    const json blank = json::parse (MaterialSchema::blankMaterial ());

    REQUIRE (blank["passes"].size () == 1);
    CHECK (blank["passes"][0]["shader"] == "generic4");
    CHECK (blank["passes"][0]["depthtest"] == "enabled");
    CHECK (blank["passes"][0]["cullmode"] == "normal");
}

TEST_CASE ("the uniforms a shader reaches follow its preprocessor blocks", "[editor]") {
    const ShaderFolder assets;

    std::ofstream (assets.root / "shaders/inc.h", std::ios::binary)
	<< "#if LIGHTING\nfloat l = g_FromInclude;\n#endif\n";
    std::ofstream (assets.root / "shaders/use.frag", std::ios::binary) << R"(
#include "inc.h"
#define AMOUNT g_Macro
#define UNUSED g_NeverRead
uniform float g_Declared; // {"material":"declared"}
#if REFLECTION
float a = g_Reflected;
#elif HDR
float a = g_Hdr;
#else
float a = g_Plain;
#endif
#if defined(MODE) && MODE == 2 || !LIGHTING
float b = g_Mode2OrUnlit;
#endif
#ifdef AMOUNT
float c = AMOUNT;
#endif
)";
    std::ofstream (assets.root / "shaders/use.vert", std::ios::binary) << "void main () { x = g_Vertex; }\n";

    const auto plain = MaterialSchema::usedUniforms (assets.root, "use", { { "LIGHTING", 1 } });

    CHECK (plain.count ("g_FromInclude") == 1);
    CHECK (plain.count ("g_Plain") == 1);
    CHECK (plain.count ("g_Reflected") == 0);
    CHECK (plain.count ("g_Hdr") == 0);
    CHECK (plain.count ("g_Mode2OrUnlit") == 0);
    CHECK (plain.count ("g_Macro") == 1);
    CHECK (plain.count ("g_NeverRead") == 0);
    CHECK (plain.count ("g_Declared") == 0);
    CHECK (plain.count ("g_Vertex") == 1);

    const auto reflected = MaterialSchema::usedUniforms (assets.root, "use", { { "REFLECTION", 1 }, { "MODE", 2 } });

    CHECK (reflected.count ("g_Reflected") == 1);
    CHECK (reflected.count ("g_Plain") == 0);
    CHECK (reflected.count ("g_FromInclude") == 0);
    CHECK (reflected.count ("g_Mode2OrUnlit") == 1);
}

TEST_CASE ("Material form offers the blending each shader can draw", "[editor]") {
    const auto count = [] (const std::string& shader) {
	std::vector<size_t> sizes;

	for (const auto& group : MaterialSchema::blendingsOf (shader)) {
	    sizes.push_back (group.size ());
	}

	return sizes;
    };

    CHECK (count ("generic4") == std::vector<size_t> { 4, 8, 2 });
    CHECK (count ("genericropeparticle") == std::vector<size_t> { 4, 8, 2 });
    CHECK (count ("genericimage4") == std::vector<size_t> { 4, 3 });
    CHECK (count ("generic3") == std::vector<size_t> { 4 });
    CHECK (MaterialSchema::writesDepth ("alphatocoverage"));
    CHECK_FALSE (MaterialSchema::writesDepth ("translucent"));
}

TEST_CASE ("Material form has shadow switches for what can cast one", "[editor]") {
    CHECK (MaterialSchema::castsShadow ("fur4", {}));
    CHECK (MaterialSchema::castsShadow ("billboard4", {}));
    CHECK (MaterialSchema::castsShadow ("billboard4", { { "SPRITE", 0 } }));
    CHECK_FALSE (MaterialSchema::castsShadow ("billboard4", { { "SPRITE", 1 } }));
    CHECK_FALSE (MaterialSchema::castsShadow ("generic3", {}));
    CHECK_FALSE (MaterialSchema::castsShadow ("genericimage4", {}));
}
