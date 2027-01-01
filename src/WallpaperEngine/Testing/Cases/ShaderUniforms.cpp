#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <memory>
#include <string>

#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WallpaperEngine/Data/Model/UserSetting.h"
#include "WallpaperEngine/FileSystem/Container.h"
#include "WallpaperEngine/Render/Shaders/ShaderUnit.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render::Shaders;
using namespace WallpaperEngine::Data::Model;

namespace {
struct Unit {
    Assets::AssetLocator locator { std::make_unique<FileSystem::Container> () };
    TextureMap passTextures, overrideTextures;
    ComboMap combos, overrideCombos;
    std::unique_ptr<ShaderUnit> unit;

    explicit Unit (const std::string& source) {
	unit = std::make_unique<ShaderUnit> (
	    GLSLContext::UnitType_Vertex, "test.vert", source, locator, passTextures, overrideTextures, combos,
	    overrideCombos
	);
    }

    [[nodiscard]] const Variables::ShaderVariable& parameter (const std::string& name) const {
	for (const auto* candidate : unit->getParameters ()) {
	    if (candidate->getName () == name) {
		return *candidate;
	    }
	}

	FAIL ("no parameter " << name);
	std::abort ();
    }
};
}

TEST_CASE ("A uniform that names a material constant needs no default") {
    const Unit unit (
	"uniform float g_Speed; // {\"material\":\"speed\"}\n"
	"uniform vec3 g_Color; // {\"material\":\"color\"}\n"
	"uniform vec2 g_Size; // {\"material\":\"size\"}\n"
	"uniform vec4 g_Tint; // {\"material\":\"tint\"}\n"
	"uniform int g_Steps; // {\"material\":\"steps\"}\n"
	"void main () { }\n"
    );

    REQUIRE (unit.unit->getParameters ().size () == 5);
    CHECK_THAT (unit.parameter ("g_Speed").getFloat (), Catch::Matchers::WithinULP (0.0f, 0));
    CHECK (unit.parameter ("g_Color").getVec3 () == glm::vec3 (0.0f));
    CHECK (unit.parameter ("g_Size").getVec2 () == glm::vec2 (0.0f));
    CHECK (unit.parameter ("g_Tint").getVec4 () == glm::vec4 (0.0f));
    CHECK (unit.parameter ("g_Steps").getInt () == 0);
}

TEST_CASE ("A default written as text keeps its fraction") {
    const Unit unit (
	"uniform float g_Mix; // {\"material\":\"mix\",\"default\":\"0.1\"}\n"
	"uniform int g_Count; // {\"material\":\"count\",\"default\":\"3\"}\n"
	"uniform float g_Plain; // {\"material\":\"plain\",\"default\":0.25}\n"
	"void main () { }\n"
    );

    CHECK_THAT (unit.parameter ("g_Mix").getFloat (), Catch::Matchers::WithinULP (0.1f, 0));
    CHECK (unit.parameter ("g_Count").getInt () == 3);
    CHECK_THAT (unit.parameter ("g_Plain").getFloat (), Catch::Matchers::WithinULP (0.25f, 0));
}

TEST_CASE ("A uniform with neither a default nor a constant is 0, the shader is not refused") {
    const Unit unit ("uniform float g_Relief; // {\"material\":\"fogrelief\",\"hidden\":true}\nvoid main () { }\n");
    CHECK_THAT (unit.parameter ("g_Relief").getFloat (), Catch::Matchers::WithinULP (0.0f, 0));
}

TEST_CASE ("A uniform declaration padded with spaces or tabs keeps its type and name") {
    const Unit unit (
	"uniform vec3  u_sunColor; // {\"material\":\"sun\",\"default\":\"1.0 0.95 0.85\"}\n"
	"uniform\tvec2\tu_ray;\t// {\"material\":\"ray\",\"default\":\"0.5 2\"}\n"
	"uniform vec4 u_tint ; // {\"material\":\"tint\",\"default\":\"0 0 1 1\"}\n"
	"void main () { }\n"
    );

    REQUIRE (unit.unit->getParameters ().size () == 3);
    CHECK (unit.parameter ("u_sunColor").getVec3 () == glm::vec3 (1.0f, 0.95f, 0.85f));
    CHECK (unit.parameter ("u_ray").getVec2 () == glm::vec2 (0.5f, 2.0f));
    CHECK (unit.parameter ("u_tint").getVec4 () == glm::vec4 (0.0f, 0.0f, 1.0f, 1.0f));
}

TEST_CASE ("A combo line that is not valid JSON is skipped and the others still count") {
    const Unit unit (
	"// [COMBO] {\"material\":\"Category\",\"combo\":\"CATEGORY\",\"default\":1,\"options\":{Color\":0,\"UV\":1}}\n"
	"// [COMBO] {\"material\":\"Mode\",\"combo\":\"MODE\",\"default\":2}\n"
	"void main () { }\n"
    );

    CHECK_FALSE (unit.unit->getDiscoveredCombos ().contains ("CATEGORY"));
    REQUIRE (unit.unit->getDiscoveredCombos ().contains ("MODE"));
    CHECK (unit.unit->getDiscoveredCombos ().at ("MODE") == 2);
}

TEST_CASE ("A uniform comment with a leading zero number still binds its material constant") {
    // the shift_hue effect (workshop 2114826643) writes "range":[0,01], WE binds Speed from it anyway
    const Unit unit (
	"uniform float u_userSpeed; // {\"material\":\"Speed\",\"default\":1,\"range\":[0,01]}\n"
	"uniform float u_other; // {\"material\":\"Speed\",\"default\":0.50,\"range\":[00,010.5,-01]}\n"
	"void main () { }\n"
    );

    REQUIRE (unit.unit->getParameters ().size () == 2);
}

TEST_CASE ("A vector default written as a number or with components missing fills up with zeros") {
    const Unit unit (
	"uniform vec3 u_color; // {\"material\":\"color\",\"default\":1}\n"
	"uniform vec2 u_size; // {\"material\":\"size\",\"default\":\"0.5\"}\n"
	"uniform vec4 u_tint; // {\"material\":\"tint\",\"default\":\"0.25, 1\"}\n"
	"uniform vec2 u_ray; // {\"material\":\"ray\",\"default\":[1,2]}\n"
	"void main () { }\n"
    );

    CHECK (unit.parameter ("u_color").getVec3 () == glm::vec3 (1.0f, 0.0f, 0.0f));
    CHECK (unit.parameter ("u_size").getVec2 () == glm::vec2 (0.5f, 0.0f));
    CHECK (unit.parameter ("u_tint").getVec4 () == glm::vec4 (0.25f, 1.0f, 0.0f, 0.0f));
    CHECK (unit.parameter ("u_ray").getVec2 () == glm::vec2 (0.0f));
}

TEST_CASE ("A combo line that names no combo is skipped") {
    const Unit unit (
	"// [COMBO] {\"material\":\"Category\",\"default\":1}\n"
	"// [COMBO] {\"combo\":3}\n"
	"// [COMBO] [1]\n"
	"// [COMBO] {\"material\":\"Mode\",\"combo\":\"MODE\",\"default\":2}\n"
	"void main () { }\n"
    );

    REQUIRE (unit.unit->getDiscoveredCombos ().size () == 1);
    CHECK (unit.unit->getDiscoveredCombos ().at ("MODE") == 2);
}

TEST_CASE ("A sampler without a slot number is none of the texture slots") {
    const Unit unit ("uniform sampler2D g_Texture; // {\"default\":\"util/white\"}\nvoid main () { }\n");

    CHECK (unit.unit->getTextures ().empty ());
}
