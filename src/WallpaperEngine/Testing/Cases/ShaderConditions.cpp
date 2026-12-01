#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <tuple>

#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WallpaperEngine/FileSystem/Container.h"
#include "WallpaperEngine/Render/Shaders/ConditionalDirectives.h"
#include "WallpaperEngine/Render/Shaders/ShaderCache.h"
#include "WallpaperEngine/Render/Shaders/ShaderUnit.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render::Shaders;
using Catch::Matchers::ContainsSubstring;

namespace {
bool holds (const std::string& expression, const MacroTable& macros = {}) {
    return evaluateCondition (expression, macros) != 0;
}
}

TEST_CASE ("#if expressions are read like wallpaper64's evaluator", "[shader][conditions]") {
    SECTION ("the corners of C that every real preprocessor agrees on") {
	CHECK (holds ("NOPE == 0"));
	CHECK_FALSE (holds ("NOPE"));
	CHECK_FALSE (holds ("defined(NOPE)"));
	CHECK (holds ("defined(X) && X", { { "X", "1" } }));
	CHECK (holds ("defined X", { { "X", "1" } }));
	CHECK (holds ("3 > 2 && !0"));
	CHECK (holds ("7 % 4 == 3"));
	CHECK (holds ("(1 << 2) == 4"));
	CHECK (holds ("((6 & 3) | 8) == 10 && (5 ^ 1) == 4"));
	CHECK (holds ("~0 == -1"));
	CHECK (holds ("0x10 == 16"));
	CHECK (holds ("0XfF == 255"));
	CHECK (holds ("-1 < 0"));
	CHECK (holds ("+ +1"));
	CHECK (holds ("1 < 2 < 3"));
	CHECK (holds ("B == 2", { { "A", "2" }, { "B", "A" } }));
	CHECK_FALSE (holds ("A", { { "A", "0" } }));
    }

    SECTION ("what a real preprocessor refuses is read anyway (live WE, shader_if_expressions.py)") {
	CHECK (holds ("(1 ? 2 : 0) == 2"));
	CHECK (holds ("(1 ? 0 : 0)"));
	CHECK_FALSE (holds ("1.5 > 1"));
	CHECK (holds ("2.5 > 1"));
	CHECK (holds ("1u == 1 && 3UL == 3 && 2.0f == 2"));
	CHECK_FALSE (holds ("1 / 0"));
	CHECK_FALSE (holds ("1 % 0"));
	CHECK (holds ("(1 / 0) == 0"));
	CHECK (holds ("5 + 1 / 0 == 5"));
    }

    SECTION ("the rest of the quirks") {
	CHECK_FALSE (holds ("1 << 32"));
	CHECK_FALSE (holds ("1 << -1"));
	CHECK (holds ("(1 << 31) < 0"));
	CHECK (holds ("(-8 >> 1) == -4"));
	CHECK (holds ("2147483647 + 1 < 0"));
	CHECK (holds ("4294967296 == 0"));
	CHECK (holds ("1 , 0"));
	CHECK_FALSE (holds ("0 = 1"));
	CHECK (holds ("1 )"));
	CHECK_FALSE (holds (""));
	CHECK (holds ("1 +"));
	CHECK (holds ("1 /* 0 */ && 2 // 0"));
	CHECK (holds ("defined(A) && !defined(B)", { { "A", "B" } }));
	CHECK (holds ("defined A && A == 3", { { "A", "3" } }));
	CHECK (holds ("N", { { "N", "1 + 1" } }));
	CHECK_FALSE (holds ("F(1)", { { "F(x)", "1" } }));
	CHECK_FALSE (holds ("A", { { "A", "A" } }));
	CHECK (holds ("A == 99", { { "A", "A + 1" } }));
    }
}

TEST_CASE ("macros that expand into each other stop at the depth cap", "[shader][conditions]") {
    const MacroTable loop { { "A", "B B" }, { "B", "A A" } };

    CHECK_NOTHROW (std::ignore = holds ("A", loop));
    CHECK_NOTHROW (std::ignore = holds ("A + A + A", loop));
    CHECK_NOTHROW (std::ignore = holds ("SELF", { { "SELF", "SELF" } }));
}

TEST_CASE ("a hostile #if expression still ends", "[shader][conditions]") {
    SECTION ("a macro that names itself twice does not double forever") {
	CHECK_FALSE (holds ("A", { { "A", "A + A" } }));
	CHECK_FALSE (holds ("B", { { "A", "B + B" }, { "B", "A + A" } }));
    }

    SECTION ("a very long run of operators or parentheses does not eat the stack") {
	CHECK_NOTHROW (holds (std::string (200000, '!') + "0"));
	CHECK_NOTHROW (holds (std::string (200000, '~') + "0"));
	CHECK_NOTHROW (holds (std::string (200000, '(') + "1" + std::string (200000, ')')));
    }
}

TEST_CASE ("directives are resolved like wallpaper64 does", "[shader][conditions]") {
    SECTION ("branches, nesting and #elif / #else") {
	MacroTable macros = { { "MODE", "2" } };
	const std::string out = resolveDirectives (
	    "#if MODE == 1\nA\n#elif MODE == 2\nB\n#if 0\nC\n#else\nD\n#endif\n#else\nE\n#endif\nF\n", macros
	);

	CHECK (out.find ('A') == std::string::npos);
	CHECK (out.find ('C') == std::string::npos);
	CHECK (out.find ('E') == std::string::npos);
	CHECK (out.find ('B') != std::string::npos);
	CHECK (out.find ('D') != std::string::npos);
	CHECK (out.find ('F') != std::string::npos);
	CHECK (out.find ('#') == std::string::npos);
	CHECK (std::count (out.begin (), out.end (), '\n') == 13);
    }

    SECTION ("only the first true branch is taken") {
	MacroTable macros;
	const std::string out = resolveDirectives ("#if 0\nA\n#elif 1\nB\n#elif 1\nC\n#else\nD\n#endif\n", macros);

	CHECK (out.find ('A') == std::string::npos);
	CHECK (out.find ('B') != std::string::npos);
	CHECK (out.find ('C') == std::string::npos);
	CHECK (out.find ('D') == std::string::npos);
    }

    SECTION ("#define and #undef change what the later conditions see, their lines stay") {
	MacroTable macros;
	const std::string out = resolveDirectives (
	    "#define X\n#define Y 5\n#ifdef X\nA\n#endif\n#if Y > 4\nB\n#endif\n#undef X\n#ifdef X\nC\n#endif\n", macros
	);

	CHECK (out.find ("#define X") != std::string::npos);
	CHECK (out.find ("#undef X") != std::string::npos);
	CHECK (out.find ('A') != std::string::npos);
	CHECK (out.find ('B') != std::string::npos);
	CHECK (out.find ('C') == std::string::npos);
	CHECK (macros.at ("Y") == "5");
	CHECK_FALSE (macros.contains ("X"));
    }

    SECTION ("a #define in a branch that is not taken does nothing") {
	MacroTable macros;
	resolveDirectives ("#if 0\n#define Z 1\n#endif\n", macros);

	CHECK_FALSE (macros.contains ("Z"));
    }

    SECTION ("a name is up to the first blank, a bare one is 1") {
	MacroTable macros;
	resolveDirectives ("#define A\n#define B  x  y // note\n#define F(a) a\n", macros);

	CHECK (macros.at ("A") == "1");
	CHECK (macros.at ("B") == "x  y");
	CHECK (macros.contains ("F(a)"));
	CHECK_FALSE (macros.contains ("F"));
    }

    SECTION ("stray #else and #endif are ignored") {
	MacroTable macros;
	const std::string out = resolveDirectives ("#endif\nA\n#else\nB\n", macros);

	CHECK (out.find ('A') != std::string::npos);
	CHECK (out.find ('B') != std::string::npos);
    }

    SECTION ("block comments are blanked, a directive inside one is not read") {
	MacroTable macros;
	const std::string out = resolveDirectives ("/*\n#define HIDDEN 1\n*/ #define SHOWN 1\n", macros);

	CHECK_FALSE (macros.contains ("HIDDEN"));
	CHECK (macros.contains ("SHOWN"));
	CHECK (out.find ("HIDDEN") == std::string::npos);
    }

    SECTION ("a line that only looks like a directive stays") {
	MacroTable macros;
	const std::string out = resolveDirectives ("#IF 0\n#if0\n#version 330\n", macros);

	CHECK (out.find ("#IF 0") != std::string::npos);
	CHECK (out.find ("#if0") != std::string::npos);
	CHECK (out.find ("#version 330") != std::string::npos);
    }
}

TEST_CASE ("a shader unit's final text has its conditions resolved", "[shader][conditions]") {
    struct Unit {
	Assets::AssetLocator locator { std::make_unique<FileSystem::Container> () };
	ShaderConstantMap constants;
	TextureMap passTextures, overrideTextures;
	ComboMap combos, overrideCombos;
	std::unique_ptr<ShaderUnit> unit;
	bool cacheWasEnabled = ShaderCache::get ().enabled ();

	explicit Unit (const std::string& source, ComboMap withCombos = {}) : combos (std::move (withCombos)) {
	    ShaderCache::get ().setEnabled (false);
	    unit = std::make_unique<ShaderUnit> (
		GLSLContext::UnitType_Fragment, "conditions.frag", source, locator, constants, passTextures,
		overrideTextures, combos, overrideCombos
	    );
	}

	~Unit () { ShaderCache::get ().setEnabled (cacheWasEnabled); }
    };

    const std::string source = "varying vec2 v_TexCoord;\n"
			       "uniform sampler2D g_Texture0; // {\"hidden\":true}\n"
			       "void main() {\n"
			       "#if SHADERVERSION < 62\n"
			       "\tgl_FragColor = vec4(1.0, 0.0, 0.0, 1.0);\n"
			       "#elif (MODE == 3 ? 1 : 0)\n"
			       "\tgl_FragColor = vec4(0.0, 1.0, 0.0, 1.0);\n"
			       "#else\n"
			       "\tgl_FragColor = vec4(0.0, 0.0, 1.0, 1.0);\n"
			       "#endif\n"
			       "}\n";

    Unit unit (source, { { "MODE", 3 } });
    const std::string& text = unit.unit->compile ();

    CHECK_THAT (text, ContainsSubstring ("vec4(0.0, 1.0, 0.0, 1.0)"));
    CHECK_THAT (text, !ContainsSubstring ("vec4(1.0, 0.0, 0.0, 1.0)"));
    CHECK_THAT (text, !ContainsSubstring ("vec4(0.0, 0.0, 1.0, 1.0)"));
}

TEST_CASE ("WE's resolution setting reduces the layer buffers by its own rule", "[scene][resolution]") {
    using WallpaperEngine::Render::Wallpapers::CScene;

    CHECK (CScene::reductionScale (0, 1280, 720, false, 0, 0) == 1);
    CHECK (CScene::reductionScale (2, 3840, 2160, true, 1920, 1080) == 2);

    CHECK (CScene::reductionScale (1, 1280, 720, false, 0, 0) == 2);
    CHECK (CScene::reductionScale (1, 1920, 1058, false, 0, 0) == 1);

    CHECK (CScene::reductionScale (1, 1280, 720, true, 0, 0) == 1);
    CHECK (CScene::reductionScale (1, 1920, 1058, true, 1920, 1080) == 1);
    CHECK (CScene::reductionScale (1, 1280, 720, true, 3840, 2160) == 2);
    CHECK (CScene::reductionScale (1, 1280, 720, true, 2560, 1440) == 2);
    CHECK (CScene::reductionScale (1, 1280, 720, true, 1920, 1080) == 1);
}
