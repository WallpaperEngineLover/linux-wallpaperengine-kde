#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WallpaperEngine/Data/Utils/Fnv1a.h"
#include "WallpaperEngine/FileSystem/Container.h"
#include "WallpaperEngine/Render/Objects/Effects/CPass.h"
#include "WallpaperEngine/Render/Shaders/ClusteredLighting.h"
#include "WallpaperEngine/Render/Shaders/Shader.h"
#include "WallpaperEngine/Render/Shaders/ShaderCache.h"
#include "WallpaperEngine/Render/Shaders/ShaderUnit.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render::Shaders;
using Catch::Matchers::ContainsSubstring;

namespace {
struct Compiled {
    Assets::AssetLocator locator { std::make_unique<FileSystem::Container> () };
    TextureMap passTextures, overrideTextures;
    ComboMap combos, overrideCombos;
    std::unique_ptr<ShaderUnit> unit;
    bool cacheWasEnabled = ShaderCache::get ().enabled ();

    explicit Compiled (
	const std::string& source, const GLSLContext::UnitType type = GLSLContext::UnitType_Fragment,
	ComboMap withCombos = {}, ComboMap withOverrides = {}
    ) : combos (std::move (withCombos)), overrideCombos (std::move (withOverrides)) {
	ShaderCache::get ().setEnabled (false);
	unit = std::make_unique<ShaderUnit> (
	    type, "compat.frag", source, locator, passTextures, overrideTextures, combos, overrideCombos
	);
    }

    ~Compiled () { ShaderCache::get ().setEnabled (cacheWasEnabled); }

    [[nodiscard]] const std::string& text () const { return unit->compile (); }
};
}

TEST_CASE ("Includes that cannot be resolved leave the rest of the shader alone", "[shadercompat]") {
    Compiled shader (
	"#include \"missing.h\"\n#include \"missing.h\"\n#include broken\nvarying vec2 v_TexCoord;\nvoid main () { }\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("void main"));
}

TEST_CASE ("Malformed and unknown requires are dropped", "[shadercompat]") {
    Compiled shader ("#require \n#require Nothing\n#require   \nvoid main () { }\n");

    CHECK_THAT (shader.text (), ContainsSubstring ("void main"));
}

TEST_CASE ("LightingV1 writes one block per light kind and shadow variant", "[shadercompat]") {
    Compiled shader (
	"#require LightingV1\nvoid main () { }\n", GLSLContext::UnitType_Fragment,
	{ { "LIGHTING", 1 },
	  { "LIGHTS_POINT", 2 },
	  { "LIGHTS_POINT_SHADOW", 1 },
	  { "LIGHTS_SPOT", 5 },
	  { "LIGHTS_SPOT_SHADOW_COOKIE", 1 },
	  { "LIGHTS_SPOT_COOKIE", 1 },
	  { "LIGHTS_SPOT_SHADOW", 1 },
	  { "LIGHTS_TUBE", 2 },
	  { "LIGHTS_DIRECTIONAL", 2 },
	  { "LIGHTS_DIRECTIONAL_SHADOW", 1 } }
    );
    const auto& text = shader.text ();

    CHECK_THAT (text, ContainsSubstring ("g_LPoint_Color"));
    CHECK_THAT (text, ContainsSubstring ("g_LSpot_Color"));
    CHECK_THAT (text, ContainsSubstring ("g_LTube_OriginA"));
    CHECK_THAT (text, ContainsSubstring ("colorCookie"));
    CHECK_THAT (text, ContainsSubstring ("spotCookie"));
}

TEST_CASE ("LightingV1 under the WE 2.9 header reads its lights from one list", "[shadercompat]") {
    Compiled shader (
	"#require LightingV1\nvoid main () { }\n", GLSLContext::UnitType_Fragment,
	{ { "LIGHTING", 1 },
	  { "LWE_CLUSTERED_LIGHTING", 1 },
	  { "LIGHTS_DIRECTIONAL", 2 },
	  { "LIGHTS_DIRECTIONAL_SHADOW", 1 },
	  { "LIGHTS_SHADOW_MAPPING_QUALITY", 2 } }
    );
    const auto& text = shader.text ();

    CHECK_THAT (text, ContainsSubstring ("uniform vec4 g_LCluster_Origin[32];"));
    CHECK_THAT (text, ContainsSubstring ("uniform vec4 g_LCluster_Counts;"));
    CHECK_THAT (text, ContainsSubstring ("PerformPointShadowMapping"));
    CHECK_THAT (text, ContainsSubstring ("const uint p3 = 2u;"));
    CHECK_THAT (text, !ContainsSubstring ("g_LPoint_Color"));
}

TEST_CASE ("The WE 2.9 light list grows with the scene's lights up to 256", "[shadercompat]") {
    using namespace WallpaperEngine::Render::Shaders;

    CHECK (clusterLightCapacity (0, 16384) == 32);
    CHECK (clusterLightCapacity (33, 16384) == 64);
    CHECK (clusterLightCapacity (1000, 16384) == 256);
    // 4096 components hold 1024 vec4: 512 stay for the rest, 128 lights
    CHECK (clusterLightCapacity (1000, 4096) == 128);
    CHECK (clusterLightCapacity (1000, 1024) == 32);

    Compiled shader (
	"#require LightingV1\nvoid main () { }\n", GLSLContext::UnitType_Fragment,
	{ { "LIGHTING", 1 }, { "LWE_CLUSTERED_LIGHTING", 96 } }
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("uniform vec4 g_LCluster_Extra[96];"));
}

TEST_CASE ("WE 2.9 genericimage4 lifts the shadow lookup of a CPU skinned puppet", "[shadercompat]") {
    Compiled shader (
	"attribute vec3 a_Position;\nuniform mat4 g_ModelMatrix;\n#define M_MDL g_ModelMatrix\n"
	"#define PUPPET_SHADOW_RECEIVER_BIAS_SCALE 0.025\nvarying vec4 v_ShadowWorldPos;\nvoid main () {\n"
	"\tvec3 localPos = a_Position;\n\tvec3 localShadowPos = localPos;\n\tfloat shadowReceiverBias = 0.0;\n"
	"#if SKINNING\n\tlocalShadowPos.z += 1.0;\n#endif\n"
	"\tv_ShadowWorldPos = vec4(localShadowPos, shadowReceiverBias);\n\tgl_Position = vec4(localPos, 1.0);\n}\n",
	GLSLContext::UnitType_Vertex, { { "LWE_PUPPET_SHADOW", 1 } }
    );
    const auto& text = shader.text ();

    CHECK_THAT (text, ContainsSubstring ("a_LweShadowHeight"));
    CHECK_THAT (text, ContainsSubstring ("g_LwePuppetShadowHeightScale"));
}

TEST_CASE ("The WE 2.9 light loop leaves shadows out without the shadow setting", "[shadercompat]") {
    using namespace WallpaperEngine::Render::Shaders;

    const std::string plain = clusteredLightingModule ({ .directionals = 1 });

    CHECK_THAT (plain, ContainsSubstring ("if ((lightFlags & 2u) != 0u)"));
    CHECK_THAT (plain, !ContainsSubstring ("PerformShadowMapping"));
    CHECK_THAT (plain, !ContainsSubstring ("g_LCluster_ProjectionTransform"));
    CHECK_THAT (plain, !ContainsSubstring ("g_LFeature_ShadowProjection"));
    CHECK_THAT (
	plain, ContainsSubstring ("g_LDirectional_Color[i].rgb, specularTint, ambient, roughness, metallic, 1.0")
    );

    const std::string puppet
	= clusteredLightingModule ({ .directionalShadows = 1, .shadows = true, .puppetDepth = true });

    CHECK_THAT (puppet, ContainsSubstring ("float shadowReceiverBias, vec3 color"));
    CHECK_THAT (puppet, ContainsSubstring ("vec3 unbiasedShadowWorldPos = shadowWorldPos;"));
}

TEST_CASE ("An extra #endif is ignored", "[shadercompat]") {
    Compiled shader ("#if 1\n#endif\n#endif\nvoid main () { }\n");

    CHECK_THAT (shader.text (), ContainsSubstring ("void main"));
    CHECK_THAT (shader.text (), !ContainsSubstring ("#endif"));
}

TEST_CASE ("A swizzle on a declaration name and on a scalar is dropped", "[shadercompat]") {
    Compiled shader (
	"uniform vec4 g_Tint.xyz;\nvoid main () { float s = 1.0; float t = s.x + s.xx.x; vec3 v = vec3(s.xxx); }\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("uniform vec4 g_Tint;"));
    CHECK_THAT (shader.text (), ContainsSubstring ("vec3 (s)"));
}

TEST_CASE ("A float used as a condition is compared with zero", "[shadercompat]") {
    Compiled shader (
	"uniform float g_Amount;\nuniform float g_Other;\n"
	"void main () {\n"
	"  float a = g_Amount ? 1.0 : 0.0;\n"
	"  float b = (g_Amount) ? 1.0 : 0.0;\n"
	"  float c = g_Other == g_Amount ? 1.0 : 0.0;\n"
	"  float d = 1.0, e = g_Amount ? 2.0 : 3.0;\n"
	"  bool x = g_Amount && g_Other ? true : false;\n"
	"  if (g_Amount) { a = 2.0; }\n"
	"  if (g_Amount || g_Other) { a = 3.0; }\n"
	"  float f = ? g_Amount;\n"
	"  g_Amount ? a : b;\n"
	"}\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("(g_Amount != 0.0)"));
}

TEST_CASE ("A bool assigned to a number is cast", "[shadercompat]") {
    Compiled shader (
	"void main () { bool flag = true; int count = 0; uint mask = 0u; float ratio = 1.0; count = flag; mask += flag;"
	" ratio *= flag; vec2 other = vec2 (1.0); other = flag; }\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("count = int(flag)"));
    CHECK_THAT (shader.text (), ContainsSubstring ("mask += uint(flag)"));
}

TEST_CASE ("A vertex varying the fragment stage reads wider is widened", "[shadercompat]") {
    Compiled fragment (
	"varying vec4 v_Wide;\nvarying vec4 v_Same;\nvarying vec4 v_Branches;\nvarying vec4 v_Missing;\n"
	"void main () { }\n"
    );
    Compiled vertex (
	"varying vec2 v_Wide;\nvarying vec4 v_Same;\n#if A\nvarying vec2 v_Branches;\n#else\nvarying vec4 "
	"v_Branches;\n#endif\n"
	"varying vec3 v_Other;\n"
	"void main () {\n  v_Wide = a_TexCoord.xy;\n  v_Wide = a_Other;\n}\n",
	GLSLContext::UnitType_Vertex
    );
    vertex.unit->linkToUnit (fragment.unit.get ());

    const auto& text = vertex.text ();

    CHECK (vertex.unit->getLinkedUnit () == fragment.unit.get ());
    CHECK_THAT (text, ContainsSubstring ("varying vec4 v_Wide;"));
    CHECK_THAT (text, ContainsSubstring ("v_Wide = vec4(a_TexCoord.xy, 0.0, 1.0);"));
}

TEST_CASE (
    "A vertex varying starts main at zero, the branch the combos pick decides which ones exist", "[shadercompat]"
) {
    Compiled vertex (
	"varying vec4 v_TexCoord;\nvarying float v_Fade;\n#if A\nvarying vec3 v_Only;\n#else\nvarying vec2 "
	"v_Other;\n#endif\n"
	"void main () {\n  v_TexCoord.xy = a_TexCoord;\n#if MASK == 1\n  v_TexCoord.zw = a_TexCoord;\n#endif\n}\n",
	GLSLContext::UnitType_Vertex
    );

    const auto& text = vertex.text ();
    const auto start = text.find ("void main");

    REQUIRE (start != std::string::npos);

    const auto body = text.substr (start);
    CHECK (text.find ("void lweZeroVarying (out vec3 v)") < start);
    const auto zero = body.find ("lweZeroVarying (v_TexCoord);");

    CHECK (zero != std::string::npos);
    CHECK (zero < body.find ("v_TexCoord.xy = a_TexCoord;"));
    CHECK_THAT (body, ContainsSubstring ("lweZeroVarying (v_Fade);"));
    CHECK_THAT (body, ContainsSubstring ("lweZeroVarying (v_Other);"));
    CHECK_THAT (body, !ContainsSubstring ("v_Only"));

    Compiled fragment ("varying vec4 v_TexCoord;\nvoid main () { gl_FragColor = v_TexCoord; }\n");

    CHECK_THAT (fragment.text (), !ContainsSubstring ("lweZeroVarying"));
}

TEST_CASE ("A vertex varying the fragment declares with another width is left alone", "[shadercompat]") {
    Compiled fragment (
	"varying vec3 v_Rate;\nvarying vec4 v_Same;\nvoid main () { gl_FragColor = vec4 (v_Rate, v_Same.x); }\n"
    );
    Compiled vertex (
	"varying vec2 v_Rate;\nvarying vec4 v_Same;\nvoid main () {\n  v_Rate.x = 1.0;\n  v_Same = vec4 (1.0);\n}\n",
	GLSLContext::UnitType_Vertex
    );
    vertex.unit->linkToUnit (fragment.unit.get ());

    const auto& text = vertex.text ();

    CHECK_THAT (text, !ContainsSubstring ("lweZeroVarying (v_Rate);"));
    CHECK_THAT (text, ContainsSubstring ("lweZeroVarying (v_Same);"));
}

TEST_CASE ("A fragment varying that is narrower than the vertex one is copied", "[shadercompat]") {
    Compiled vertex (
	"varying vec4 v_Coord;\nvarying vec3 v_Normal;\nvoid main () { v_Coord = vec4 (1.0); v_Normal = vec3 (1.0); "
	"}\n",
	GLSLContext::UnitType_Vertex
    );
    Compiled fragment (
	"varying vec2 v_Coord;\nvarying vec3 v_Normal;\nvarying vec2 v_Lost;\n"
	"void main () { gl_FragColor = vec4 (v_Coord, 0.0, 1.0); }\n"
    );
    fragment.unit->linkToUnit (vertex.unit.get ());

    CHECK_THAT (fragment.text (), ContainsSubstring ("void main"));
}

TEST_CASE ("A wide TexCoord next to CAST2 is cut to two components", "[shadercompat]") {
    Compiled shader (
	"varying vec4 v_TexCoord;\nvoid main () { vec2 a = v_TexCoord - CAST2(1.0); vec2 b = CAST2(0.5) * v_TexCoord; "
	"}\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("v_TexCoord.xy"));
}

TEST_CASE ("A fragment varying the shader writes goes through a copy", "[shadercompat]") {
    Compiled shader (
	"varying vec3 v_Pos;\nvarying float v_Fade;\nvarying vec2 v_Read;\n"
	"void main () { v_Pos.x = 1.0; v_Fade += 0.5; vec2 v_Local = v_Read; v_Local = vec2 (0.0); ++v_Fade;"
	" gl_FragColor = vec4 (v_Pos, v_Fade); }\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("wpeVar_v_Pos"));
    CHECK_THAT (shader.text (), ContainsSubstring ("wpeVar_v_Fade"));
}

TEST_CASE ("HLSL attributes are dropped and a stray semicolon in an #if is ignored", "[shadercompat]") {
    Compiled shader (
	"#if 1 ;\nint taken;\n#elif 0 ;\nint other;\n#endif\nvoid main () { [unroll] for (int i = 0; i < 2; i++) { } "
	"[loop(4)] while (false) { }"
	" [branch] if (true) { } }\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("int taken;"));
    CHECK_THAT (shader.text (), !ContainsSubstring ("int other;"));
    CHECK_THAT (shader.text (), !ContainsSubstring ("[unroll]"));
}

TEST_CASE ("An HLSL attribute with any name and an expression argument is dropped", "[shadercompat]") {
    Compiled shader (
	"void main () {\n"
	"  int radius = 2;\n"
	"  [ unpack(radius + 1) ] for (int x = 0; x <= radius; ++x) {\n"
	"    [ unpack(radius + 1) ] for (int y = 0; y <= radius; ++y) { }\n"
	"  }\n"
	"  float v[2];\n"
	"  v[1] = 1.0;\n"
	"}\n"
    );

    CHECK_THAT (shader.text (), !ContainsSubstring ("unpack"));
    CHECK_THAT (shader.text (), ContainsSubstring ("for (int y = 0; y <= radius; ++y)"));
    CHECK_THAT (shader.text (), ContainsSubstring ("v[1] = 1.0;"));
}

TEST_CASE ("A packed float array indexed twice is flattened", "[shadercompat]") {
    Compiled shader (
	"uniform float g_Spectrum[16];\nuniform float g_Odd[3];\n"
	"void main () {\n"
	"  float a = g_Spectrum[2][1];\n"
	"  float b = g_Spectrum[i + 1][j % 4];\n"
	"  float c = g_Spectrum[(k)][ (m % 3) ];\n"
	"  float d = g_Spectrum[1];\n"
	"  float e = g_Spectrum[unclosed;\n"
	"  float f = g_Odd[1][1];\n"
	"  float g = g_Spectrum[4] [ 2 ];\n"
	"  float h = g_Spectrum[1][\n"
	"}\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("g_Spectrum[int(2) * 4 + int(1)]"));
    CHECK_THAT (shader.text (), ContainsSubstring ("fmod(float(j ), float( 4))"));
}

TEST_CASE ("A vector initialised with a brace list becomes a constructor call", "[shadercompat]") {
    Compiled shader (
	"varying vec2 v_TexCoord;\n"
	"void main () {\n"
	"  vec4 albedo = {0.0,0.0,0.0,1.0};\n"
	"  ivec2 cell = {1, 2};\n"
	"  float plain = 1.0;\n"
	"  gl_FragColor = albedo * plain;\n"
	"}\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("vec4 albedo = vec4 (0.0,0.0,0.0,1.0);"));
    CHECK_THAT (shader.text (), ContainsSubstring ("ivec2 cell = ivec2 (1, 2);"));
    CHECK_THAT (shader.text (), ContainsSubstring ("float plain = 1.0;"));
}

TEST_CASE ("step takes a scalar second argument next to a vector edge", "[shadercompat]") {
    Compiled shader (
	"void main () {\n  float d = 0.5;\n  float a = 1.0 - step (0, d);\n  vec2 v = step (abs (vec2 (0.5)) + 0.001, "
	"1);\n  gl_FragColor = vec4 (v, a, 1.0);\n}\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("vec2 step(vec2 edge, float x)"));
    CHECK_THAT (shader.text (), ContainsSubstring ("float step(int edge, float x)"));
}

TEST_CASE ("A varying array is cut to the elements the vertex shader writes", "[shadercompat]") {
    Compiled vertex (
	"varying vec3 v_Colors[NCOLORS];\nvarying vec3 v_Settings[NCOLORS];\nvarying vec3 v_Small[4];\n"
	"void main () {\n"
	"  for (int i = 0; i < int(float(NCOLORS) * 0.25); ++i) v_Settings[i] = vec3 (0.0);\n"
	"  v_Colors[0] = vec3 (1.0), v_Colors[1] = vec3 (2.0);\n"
	"  v_Small[3] = vec3 (0.0);\n"
	"}\n",
	GLSLContext::UnitType_Vertex, { { "NCOLORS", 24 } }
    );
    Compiled fragment (
	"varying vec3 v_Colors[NCOLORS];\nvarying vec3 v_Settings[NCOLORS];\nvarying vec3 v_Small[4];\n"
	"void main () { for (int i = 0; i < 2; ++i) gl_FragColor = vec4 (v_Colors[i] + v_Settings[i], 1.0); }\n",
	GLSLContext::UnitType_Fragment, { { "NCOLORS", 24 } }
    );
    std::ignore = vertex.text ();
    std::ignore = fragment.text ();
    fragment.unit->applyVaryingLengths (vertex.unit->getTrimmedVaryingArrays ());

    CHECK_THAT (vertex.text (), ContainsSubstring ("varying vec3 v_Colors[2];"));
    CHECK_THAT (vertex.text (), ContainsSubstring ("varying vec3 v_Settings[6];"));
    CHECK_THAT (vertex.text (), ContainsSubstring ("varying vec3 v_Small[4];"));
    CHECK_THAT (fragment.text (), ContainsSubstring ("varying vec3 v_Colors[2];"));
    CHECK_THAT (fragment.text (), ContainsSubstring ("varying vec3 v_Settings[6];"));
}

TEST_CASE ("A varying array keeps its length when a loop variable is used after its loop", "[shadercompat]") {
    Compiled vertex (
	"varying vec3 v_Colors[24];\n"
	"void write (int i);\n"
	"void main () {\n"
	"  for (int i = 0; i < 2; ++i) { v_Colors[i] = vec3 (0.0); }\n"
	"  write (20);\n"
	"}\n"
	"void write (int i) { v_Colors[i] = vec3 (1.0); }\n",
	GLSLContext::UnitType_Vertex
    );
    std::ignore = vertex.text ();

    CHECK_THAT (vertex.text (), ContainsSubstring ("varying vec3 v_Colors[24];"));
    CHECK (vertex.unit->getTrimmedVaryingArrays ().count ("v_Colors") == 0);
}

TEST_CASE ("A uniform the shader assigns to becomes a plain global", "[shadercompat]") {
    Compiled shader (
	"uniform float g_AudioSpectrum16Left[16];\nuniform float al[16];\nuniform float amount; // "
	"{\"material\":\"amount\",\"default\":1.0}\n"
	"uniform float fixed;\n"
	"void main () {\n"
	"  for (int k = 0; k < 16; k++) { al[k] = g_AudioSpectrum16Left[k] * amount; }\n"
	"  gl_FragColor = vec4 (al[1] * fixed);\n"
	"}\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("float al[16];"));
    CHECK_THAT (shader.text (), !ContainsSubstring ("uniform float al"));
    CHECK_THAT (shader.text (), ContainsSubstring ("uniform float amount;"));
    CHECK_THAT (shader.text (), ContainsSubstring ("uniform float fixed;"));
}

TEST_CASE ("A vector initialised with a scalar gets a constructor", "[shadercompat]") {
    Compiled shader (
	"void main () {\n  vec4 albedo = 0;\n  vec3 tint = 0.5;\n  float plain = 1.0;\n  gl_FragColor = albedo;\n}\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("vec4 albedo = vec4(0);"));
    CHECK_THAT (shader.text (), ContainsSubstring ("vec3 tint = vec3(0.5);"));
    CHECK_THAT (shader.text (), ContainsSubstring ("float plain = 1.0;"));
}

TEST_CASE ("A negated float is made boolean, comparisons and directives are left alone", "[shadercompat]") {
    Compiled shader (
	"#define ALIGNMENT 1\n#if !ALIGNMENT\n#endif\n"
	"void main () {\n"
	"  float horizontal = step (1.0, 2.0);\n"
	"  bool flag = horizontal != 0.0;\n"
	"  float chosen = ALIGNMENT == 1 ? !horizontal : horizontal;\n"
	"  if (!flag) { chosen = 0.0; }\n"
	"  gl_FragColor = vec4 (chosen);\n"
	"}\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("!bool(horizontal)"));
    CHECK_THAT (shader.text (), ContainsSubstring ("horizontal != 0.0"));
}

TEST_CASE ("The booleans of comparisons that are multiplied become numbers", "[shadercompat]") {
    Compiled shader (
	"float in01 (float f) { return (f >=0) * (f < 1); }\n"
	"void main () {\n  float a = in01 (0.5);\n  if (a < 1.0) { a = 2.0; }\n  float b = 3.0 * (a > 1.0);\n  "
	"gl_FragColor = vec4 (a * b);\n}\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("float(f >=0) * float(f < 1)"));
    CHECK_THAT (shader.text (), ContainsSubstring ("3.0 * float(a > 1.0)"));
    CHECK_THAT (shader.text (), ContainsSubstring ("if (a < 1.0)"));

    Compiled cast (
	"float s (float x) { return step (0.5, x) * float(x >= 0.) * float (x <= 1.); }\nvoid main () { }\n"
    );

    CHECK_THAT (cast.text (), ContainsSubstring ("float(x >= 0.) * float (x <= 1.)"));
    CHECK_THAT (cast.text (), !ContainsSubstring ("floatfloat"));
}

TEST_CASE ("A vec4 next to vec3 operands is narrowed", "[shadercompat]") {
    Compiled shader (
	"uniform vec3 u_min;\nuniform vec3 u_max;\nuniform vec3 u_border;\n"
	"void main () {\n"
	"  vec4 col = vec4 (0.5);\n  vec3 rgb;\n"
	"  rgb = mix (u_border, col * (u_max - u_min) + u_min, 0.5);\n"
	"  vec3 same = u_max * (u_max - u_min);\n"
	"  gl_FragColor = vec4 (rgb + same, 1.0);\n}\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("col.xyz * (u_max - u_min) + u_min"));
    CHECK_THAT (shader.text (), ContainsSubstring ("u_max * (u_max - u_min)"));
}

TEST_CASE ("A combo in parentheses after #if keeps its branch", "[shadercompat]") {
    Compiled shader (
	"#if (MASK)\nuniform float g_Kept;\n#else\nuniform float g_Dropped;\n#endif\n"
	"void main () { gl_FragColor = vec4 (1.0); }\n",
	GLSLContext::UnitType_Fragment, { { "MASK", 1 } }
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("g_Kept"));
    CHECK_THAT (shader.text (), !ContainsSubstring ("g_Dropped"));
}

TEST_CASE ("A float compared with a vector in a condition takes the first component", "[shadercompat]") {
    Compiled shader (
	"float run () {\n  float minimum_dist = 2.0, dist = 0.5;\n  if (dist < minimum_dist) { dist = 0.0; }\n  return "
	"dist;\n}\n"
	"void main () {\n"
	"  float dist = 0.2;\n  vec2 neighbor, minimum_dist = vec2 (1.0);\n"
	"  if (dist < minimum_dist) { dist = 0.0; }\n"
	"  if (minimum_dist > dist) { dist = 1.0; }\n"
	"  gl_FragColor = vec4 (run () + dist);\n}\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("if (dist < minimum_dist) { dist = 0.0; }\n  return"));
    CHECK_THAT (shader.text (), ContainsSubstring ("if (dist < minimum_dist.x)"));
    CHECK_THAT (shader.text (), ContainsSubstring ("if (minimum_dist.x > dist)"));
}

TEST_CASE ("A macro defined twice is undefined before its second definition", "[shadercompat]") {
    Compiled shader (
	"#define M_PI_2 1.5707963267948966\n#define M_PI_2 1.57079632679\n"
	"void main () { gl_FragColor = vec4 (M_PI_2); }\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("#undef M_PI_2"));
}

TEST_CASE ("A combo used as a condition becomes boolean", "[shadercompat]") {
    Compiled shader (
	"void main () {\n  float v = 1.0;\n  if (LIGHT_RADIUS) { v = 2.0; }\n  gl_FragColor = vec4 (v);\n}\n",
	GLSLContext::UnitType_Fragment, { { "LIGHT_RADIUS", 0 } }
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("if (bool(LIGHT_RADIUS))"));
}

TEST_CASE ("A vertex shader that moves the vertex gets WE's y direction of a_Position", "[shadercompat]") {
    Compiled moved (
	"uniform mat4 g_ModelViewProjectionMatrix;\nuniform vec2 g_Offset;\nattribute vec3 a_Position;\nattribute vec2 "
	"a_TexCoord;\nvarying vec2 v_TexCoord;\n"
	"void main () {\n"
	"  vec3 position = a_Position;\n"
	"  position.xy = (position.xy + g_Offset) * 2.0;\n"
	"  gl_Position = mul (vec4 (position, 1.0), g_ModelViewProjectionMatrix);\n"
	"  v_TexCoord = a_TexCoord;\n"
	"}\n",
	GLSLContext::UnitType_Vertex
    );

    CHECK_THAT (moved.text (), ContainsSubstring ("vec3 position = vec3 (a_Position.x, -a_Position.y, a_Position.z);"));
    CHECK_THAT (
	moved.text (),
	ContainsSubstring ("mul (vec4 (position.x, -position.y, position.z, 1.0), g_ModelViewProjectionMatrix)")
    );

    Compiled added (
	"uniform mat4 g_ModelViewProjectionMatrix;\nattribute vec3 a_Position;\n"
	"void main () {\n"
	"  vec3 p = a_Position;\n"
	"  p.y += 3.0;\n"
	"  gl_Position = mul (vec4 (p, 1), g_ModelViewProjectionMatrix);\n"
	"}\n",
	GLSLContext::UnitType_Vertex
    );

    CHECK_THAT (added.text (), ContainsSubstring ("vec3 p = vec3 (a_Position.x, -a_Position.y, a_Position.z);"));
    CHECK_THAT (added.text (), ContainsSubstring ("mul (vec4 (p.x, -p.y, p.z, 1.0), g_ModelViewProjectionMatrix)"));

    Compiled untouched (
	"uniform mat4 g_ModelViewProjectionMatrix;\nattribute vec3 a_Position;\n"
	"void main () {\n"
	"  vec3 position = a_Position;\n"
	"  gl_Position = mul (vec4 (position, 1.0), g_ModelViewProjectionMatrix);\n"
	"}\n",
	GLSLContext::UnitType_Vertex
    );

    CHECK_THAT (untouched.text (), ContainsSubstring ("vec3 position = a_Position;"));
    CHECK_THAT (untouched.text (), !ContainsSubstring ("-position.y"));

    Compiled direct (
	"attribute vec3 a_Position;\nvoid main () {\n  vec3 p = a_Position;\n  p.y = p.y * 2.0;\n  gl_Position = vec4 "
	"(p, 1.0);\n}\n",
	GLSLContext::UnitType_Vertex
    );

    CHECK_THAT (direct.text (), !ContainsSubstring ("-a_Position.y"));
}

TEST_CASE ("The HLSL flip after a read of the effect matrix is taken", "[shadercompat]") {
    Compiled shader (
	"uniform mat4 g_ModelViewProjectionMatrix;\nuniform mat4 g_EffectModelViewProjectionMatrix;\nattribute vec3 "
	"a_Position;\n"
	"varying vec3 v_ScreenCoord;\n"
	"void main () {\n"
	"  gl_Position = mul (vec4 (a_Position, 1.0), g_ModelViewProjectionMatrix);\n"
	"  v_ScreenCoord = mul (vec4 (a_Position, 1.0), g_EffectModelViewProjectionMatrix).xyw;\n"
	"#if HLSL //windows\n"
	"  v_ScreenCoord.y = -v_ScreenCoord.y;\n"
	"#endif\n"
	"}\n",
	GLSLContext::UnitType_Vertex
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("v_ScreenCoord.y = -v_ScreenCoord.y;"));
    CHECK_THAT (shader.text (), !ContainsSubstring ("HLSL"));

    Compiled other (
	"uniform mat4 g_ModelViewProjectionMatrix;\nattribute vec3 a_Position;\nvarying vec3 v_Coord;\n"
	"void main () {\n"
	"  gl_Position = mul (vec4 (a_Position, 1.0), g_ModelViewProjectionMatrix);\n"
	"  v_Coord = a_Position;\n"
	"#if HLSL\n"
	"  v_Coord.y = -v_Coord.y;\n"
	"#endif\n"
	"}\n",
	GLSLContext::UnitType_Vertex
    );

    CHECK_THAT (other.text (), !ContainsSubstring ("v_Coord.y = -v_Coord.y;"));
}

TEST_CASE ("A fragment shader reading gl_Position gets the fragment position", "[shadercompat]") {
    Compiled fragment (
	"varying vec2 v_TexCoord;\nvoid main () {\n  vec2 p = gl_Position.xy;\n  gl_FragColor = vec4 (p, 0.0, "
	"1.0);\n}\n"
    );

    CHECK_THAT (fragment.text (), ContainsSubstring ("vec2 p = gl_FragCoord.xy;"));
    CHECK_THAT (fragment.text (), !ContainsSubstring ("gl_Position"));

    Compiled vertex (
	"attribute vec3 a_Position;\nvoid main () {\n  gl_Position = vec4 (a_Position, 1.0);\n}\n",
	GLSLContext::UnitType_Vertex
    );

    CHECK_THAT (vertex.text (), ContainsSubstring ("gl_Position = vec4"));
}

TEST_CASE ("An alphatocoverage fragment shader dithers its alpha when asked to", "[shadercompat]") {
    const std::string source = "void main () {\n  gl_FragColor = vec4 (1.0, 0.5, 0.25, 0.6);\n}\n";
    const Compiled coverage (source, GLSLContext::UnitType_Fragment, { { "ALPHATOCOVERAGE", 1 } });

    CHECK_THAT (coverage.text (), ContainsSubstring ("void lweCoverageMain ()"));
    CHECK_THAT (coverage.text (), ContainsSubstring ("uniform int g_LweCoverageDither;"));
    CHECK_THAT (coverage.text (), ContainsSubstring ("if (out_FragColor.a < (rank + 0.5) * 0.25) discard;"));

    const Compiled plain (source);
    CHECK_THAT (plain.text (), !ContainsSubstring ("lweCoverageMain"));

    // 2.9: NATIVEBLENDPREP 2, and the stock shaders' own GLSL discard of the edge's lower half goes
    const std::string stock
	= "void main () {\n  gl_FragColor = vec4 (0.6);\n#if GLSL\n  if (gl_FragColor.a < 0.5) discard;\n#endif\n}\n";
    const Compiled prepared (stock, GLSLContext::UnitType_Fragment, { { "NATIVEBLENDPREP", 2 } });
    CHECK_THAT (prepared.text (), ContainsSubstring ("void lweCoverageMain ()"));
    CHECK_THAT (prepared.text (), !ContainsSubstring ("< 0.5) discard"));
    const Compiled additive (stock, GLSLContext::UnitType_Fragment, { { "NATIVEBLENDPREP", 1 } });
    CHECK_THAT (additive.text (), !ContainsSubstring ("lweCoverageMain"));

    const Compiled off (source, GLSLContext::UnitType_Fragment, { { "ALPHATOCOVERAGE", 0 } });
    CHECK_THAT (off.text (), !ContainsSubstring ("lweCoverageMain"));
}

TEST_CASE ("A model shader without a projection matrix gets the scene buffer's y flip", "[shadercompat]") {
    const std::string head
	= "uniform mat4 g_ModelMatrix;\nuniform mat4 g_ViewProjectionMatrix;\nattribute vec3 a_Position;\n";
    const std::string raw = head
	+ "void main () {\n  vec4 p = mul (vec4 (a_Position, 1.0), g_ModelMatrix);\n  gl_Position = vec4 (p.xy, 0.0, "
	  "p.z);\n}\n";
    const std::string projected = head
	+ "void main () {\n  gl_Position = mul (mul (vec4 (a_Position, 1.0), g_ModelMatrix), "
	  "g_ViewProjectionMatrix);\n}\n";
    const auto flip = ContainsSubstring ("gl_Position.y = -gl_Position.y;");

    Compiled model (raw, GLSLContext::UnitType_Vertex);
    model.unit->drawModel ();
    CHECK_THAT (model.text (), flip);

    Compiled layer (raw, GLSLContext::UnitType_Vertex);
    CHECK_THAT (layer.text (), !flip);

    Compiled matrix (projected, GLSLContext::UnitType_Vertex);
    matrix.unit->drawModel ();
    CHECK_THAT (matrix.text (), !flip);
}

TEST_CASE ("A const on a function return type is dropped", "[shadercompat]") {
    Compiled shader (
	"varying vec2 v_TexCoord;\n"
	"const float fract(float x) {\n"
	"  return x - floor(x);\n"
	"}\n"
	"const float PI = 3.14159;\n"
	"const vec2 offset = vec2(1.0, 2.0);\n"
	"void main () {\n"
	"  float a = fract(v_TexCoord.x) * PI;\n"
	"}\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("\nfloat fract(float x) {"));
    CHECK_THAT (shader.text (), ContainsSubstring ("const float PI = 3.14159;"));
    CHECK_THAT (shader.text (), ContainsSubstring ("const vec2 offset = vec2(1.0, 2.0);"));
}

TEST_CASE ("A const initialised from a runtime value loses its const", "[shadercompat]") {
    Compiled shader (
	"varying vec2 v_TexCoord;\nuniform sampler2D g_Texture0;\nuniform float g_Time;\n"
	"void main () {\n"
	"  const vec4 sampled = texSample2D(g_Texture0, v_TexCoord);\n"
	"  const float later = sampled.x * 2.0;\n"
	"  const float fixed = 3.0;\n"
	"  float plain = 1.0;\n"
	"  const float fromPlain = plain + 1.0;\n"
	"  const float fromUniform = g_Time;\n"
	"}\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("  vec4 sampled = texSample2D"));
    CHECK_THAT (shader.text (), ContainsSubstring ("const float fixed = 3.0;"));
}

TEST_CASE ("A global const initialised from a runtime value moves into main", "[shadercompat]") {
    Compiled shader (
	"varying vec2 v_TexCoord;\nuniform sampler2D g_Texture0;\n"
	"const vec4 sampled = texSample2D(g_Texture0, v_TexCoord);\n"
	"const float fixed = 2.0;\n"
	"const float derived = sampled.x;\n"
	"#if A\n"
	"#if B\n"
	"const vec4 inner = texSample2D(g_Texture0, v_TexCoord);\n"
	"#else\n"
	"const vec4 other = texSample2D(g_Texture0, v_TexCoord);\n"
	"#endif\n"
	"#endif\n"
	"vec4 helper () {\n  const vec4 local = texSample2D(g_Texture0, v_TexCoord);\n  return local;\n}\n"
	"void main () { gl_FragColor = helper (); }\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("vec4 sampled;"));
    CHECK_THAT (shader.text (), ContainsSubstring ("const float fixed = 2.0;"));
}

TEST_CASE ("A global const with two main functions stays where it is", "[shadercompat]") {
    Compiled shader (
	"uniform sampler2D g_Texture0;\nconst vec4 sampled = texSample2D(g_Texture0, vec2 (0.0));\n"
	"void main () { }\nvoid main () { }\n"
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("const vec4 sampled"));
}

TEST_CASE ("A geometry shader is translated to GLSL", "[shadercompat]") {
    ComboMap combos { { "SEGMENTS", 3 } };
    Compiled vertex (
	"varying vec4 v_Color;\nvarying vec2 v_Size;\nvoid main () { v_Color = vec4 (1.0); }\n",
	GLSLContext::UnitType_Vertex
    );
    vertex.unit->feedGeometryStage ();

    CHECK_THAT (vertex.text (), ContainsSubstring ("outputs renamed"));

    Compiled geometry (
	"in vec4 gl_Position;\nin vec4 v_Color;\nout vec4 v_Color2;\nstruct PS_INPUT { vec4 gl_Position; vec4 v_Color; "
	"};\n"
	"[maxvertexcount(SEGMENTS * (2 + 1) - 4 / 2)]\n"
	"void main (point VS_OUTPUT IN[1], inout TriangleStream<PS_INPUT> OUT) {\n"
	"  PS_INPUT v;\n"
	"  for (int s = 0; s < SEGMENTS; s++) {\n"
	"    float s = 1.0;\n"
	"    v.gl_Position = IN[0].gl_Position;\n"
	"    v.v_Color = IN[0].v_Color;\n"
	"    OUT.Append (v);\n"
	"  }\n"
	"  for (int t = 0; t < 2; t++) { v.v_Color = vec4 (0.0); }\n"
	"  OUT.RestartStrip ();\n"
	"}\n",
	GLSLContext::UnitType_Geometry, combos
    );

    const auto& text = geometry.text ();

    CHECK_THAT (text, ContainsSubstring ("max_vertices = 7"));
    CHECK_THAT (text, ContainsSubstring ("EmitVertex();"));
    CHECK_THAT (text, ContainsSubstring ("EndPrimitive();"));
    CHECK_THAT (text, ContainsSubstring ("wpeLoop_s"));
}

TEST_CASE ("A geometry vertex count falls back to the shader's own define", "[shadercompat]") {
    Compiled geometry (
	"#define TRAILSUBDIVISION 4\n[maxvertexcount(TRAILSUBDIVISION * 2 - -1 / 0 + (1)]\nvoid main () { }\n",
	GLSLContext::UnitType_Geometry
    );

    CHECK_THAT (geometry.text (), ContainsSubstring ("max_vertices"));
}

TEST_CASE ("A released shader remembers whether it referred to a name", "[shadercompat]") {
    Compiled shader ("void main () { float MORPHING_X = 1.0; MORPHING; }\n");

    CHECK (shader.unit->refersTo ("MORPHING"));
    CHECK_FALSE (shader.unit->refersTo ("NOTHING"));

    shader.unit->releaseSources ();

    CHECK (shader.unit->refersTo ("MORPHING"));
    CHECK_FALSE (shader.unit->refersTo ("NOTHING"));
    std::string text;
    CHECK_THROWS (text = shader.text ());
}

TEST_CASE ("Mixed type min and max overloads are only added to shaders that call them", "[shadercompat]") {
    Compiled neither ("uniform float minvalue; void main () { float maxed = minvalue; }\n");
    const auto& plain = neither.text ();

    CHECK_THAT (plain, !ContainsSubstring ("wpe_max"));
    CHECK_THAT (plain, !ContainsSubstring ("wpe_min"));

    Compiled onlyMin ("void main () { vec3 a = min (vec3 (1.0), 0.5); }\n");
    const auto& minText = onlyMin.text ();

    CHECK_THAT (minText, ContainsSubstring ("#define min(x, y) wpe_min(x, y)"));
    CHECK_THAT (minText, !ContainsSubstring ("wpe_max"));

    Compiled both ("void main () { vec3 a = max (0.5, min (vec3 (1.0), 2.0)); }\n");
    const auto& bothText = both.text ();

    CHECK_THAT (bothText, ContainsSubstring ("#define max(x, y) wpe_max(y, x)"));
    CHECK_THAT (bothText, ContainsSubstring ("vec3 wpe_min(vec3 a, float b)"));
    CHECK_THAT (bothText, ContainsSubstring ("uint wpe_min(uint a, int b)"));
    CHECK_THAT (bothText, ContainsSubstring ("uvec3 wpe_max(ivec3 a, uvec3 b)"));
}

TEST_CASE ("A shader that defines its own min or max keeps it", "[shadercompat]") {
    Compiled macro ("#define min(a, b) ((a) < (b) ? (a) : (b))\nvoid main () { float a = min (1.0, 2.0); }\n");

    CHECK_THAT (macro.text (), !ContainsSubstring ("wpe_min"));

    Compiled overload ("vec3 max (vec3 a, float b) { return a; }\nvoid main () { vec3 a = max (vec3 (1.0), 2.0); }\n");

    CHECK_THAT (overload.text (), !ContainsSubstring ("wpe_max"));

    for (const auto* type : { "float2", "float3", "float4", "int2", "int3", "int4" }) {
	for (const auto* function : { "min", "max" }) {
	    const std::string t = type;
	    const std::string f = function;
	    Compiled hlslType (
		t + " " + f + " (" + t + " a, float b) { return a; }\nvoid main () { " + t + " a = " + f + " (" + t
		+ " (1.0), 2.0); }\n"
	    );

	    INFO (t << " " << f);
	    CHECK_THAT (hlslType.text (), !ContainsSubstring ("wpe_" + f));
	}
    }

    Compiled other ("#define min(a, b) a\nvoid main () { float a = max (1.0, 2.0); }\n");

    CHECK_THAT (other.text (), ContainsSubstring ("#define max(x, y) wpe_max(y, x)"));
    CHECK_THAT (other.text (), !ContainsSubstring ("wpe_min"));
}

TEST_CASE ("A min or max definition is told from the text around it", "[shadercompat]") {
    SECTION ("type names the shader makes itself") {
	Compiled alias (
	    "#define uint2 uvec2\n#define half uint2\nhalf max (half a, half b) { return a; }\n"
	    "void main () { uint2 a = max (uint2 (1), uint2 (2)); }\n"
	);

	CHECK_THAT (alias.text (), !ContainsSubstring ("wpe_max"));

	Compiled structure (
	    "struct Pair { float a; };\nPair min (Pair a, Pair b) { return a; }\n"
	    "void main () { Pair p = min (Pair (1.0), Pair (2.0)); }\n"
	);

	CHECK_THAT (structure.text (), !ContainsSubstring ("wpe_min"));

	Compiled array (
	    "float[2] max (float a) { return float[2] (a, a); }\nvoid main () { float[2] m = max (1.0); }\n"
	);

	CHECK_THAT (array.text (), !ContainsSubstring ("wpe_max"));
    }

    SECTION ("a macro of that name in any form") {
	Compiled objectLike (
	    "#define max myMax\nfloat myMax (float a, float b) { return a; }\nvoid main () { max (1.0, 2.0); }\n"
	);

	CHECK_THAT (objectLike.text (), !ContainsSubstring ("wpe_max"));
	CHECK_THAT (objectLike.text (), !ContainsSubstring ("#define max(x, y)"));

	Compiled spaced ("#  define min(a, b) a\nvoid main () { min (1.0, 2.0); }\n");

	CHECK_THAT (spaced.text (), !ContainsSubstring ("wpe_min"));
    }

    SECTION ("a call in the body of a macro is still a call") {
	Compiled macroBody ("#define CLAMPED max (vec2 (1.0), 0.5)\nvoid main () { vec2 a = CLAMPED; }\n");

	CHECK_THAT (macroBody.text (), ContainsSubstring ("#define max(x, y) wpe_max(y, x)"));

	Compiled returned ("vec2 f () { return max (vec2 (1.0), 0.5); }\nvoid main () { }\n");

	CHECK_THAT (returned.text (), ContainsSubstring ("wpe_max"));
    }

    SECTION ("comments and dead branches are no code") {
	Compiled lineComment ("// vec3 max (vec3 a, float b)\nvoid main () { vec2 a = max (vec2 (1.0), 0.0); }\n");

	CHECK_THAT (lineComment.text (), ContainsSubstring ("#define max(x, y) wpe_max(y, x)"));

	Compiled blockComment (
	    "/* #define min(a, b) a\n   float min (float a, float b) { return a; } */\n"
	    "void main () { vec2 a = min (vec2 (1.0), 0.0); }\n"
	);

	CHECK_THAT (blockComment.text (), ContainsSubstring ("#define min(x, y) wpe_min(x, y)"));

	Compiled commentedCall ("// max (a, b)\n/* min (a, b) */\nvoid main () { float a = 1.0; }\n");

	CHECK_THAT (commentedCall.text (), !ContainsSubstring ("wpe_m"));

	Compiled dead (
	    "#if 0\nfloat max (float a, float b) { return a; }\n#if 1\n#endif\n#endif\n"
	    "void main () { vec2 a = max (vec2 (1.0), 0.0); }\n"
	);

	CHECK_THAT (dead.text (), ContainsSubstring ("#define max(x, y) wpe_max(y, x)"));

	Compiled otherBranch (
	    "#if 0\n#else\nfloat max (float a, float b) { return a; }\n#endif\n"
	    "void main () { float a = max (1.0, 0.0); }\n"
	);

	CHECK_THAT (otherBranch.text (), !ContainsSubstring ("wpe_max"));
    }
}

TEST_CASE ("log10 is only added to shaders that have none", "[shadercompat]") {
    const std::string added = "#define log10(x) (log2(x) * 0.301029995663981)";

    Compiled none ("void main () { float a = log10 (100.0); }\n");

    CHECK_THAT (none.text (), ContainsSubstring (added));

    for (const auto* source :
	 { "float log10 (float x) { return x; }\nvoid main () { float a = log10 (100.0); }\n",
	   "float3 log10 (float3 x) { return x; }\nvoid main () { float3 a = log10 (float3 (1.0)); }\n",
	   "#define log10(x) (log (x) / log (10.0))\nvoid main () { float a = log10 (100.0); }\n",
	   "#define log10 mylog\nvoid main () { float a = log10 (100.0); }\n" }) {
	Compiled own (source);

	INFO (source);
	CHECK_THAT (own.text (), !ContainsSubstring (added));
    }

    Compiled commented ("// float log10 (float x)\nvoid main () { float a = log10 (100.0); }\n");

    CHECK_THAT (commented.text (), ContainsSubstring (added));
}

TEST_CASE ("A max reached through an alias macro still gets the argument swap", "[shadercompat]") {
    Compiled alias ("#define MAX max\nvoid main () { float a = MAX (0.5, 1.0); }\n");

    CHECK_THAT (alias.text (), ContainsSubstring ("#define max(x, y) wpe_max(y, x)"));
    CHECK_THAT (alias.text (), !ContainsSubstring ("wpe_min"));

    Compiled unrelated ("#define LIMIT 4\nvoid main () { float maximum = 1.0; }\n");

    CHECK_THAT (unrelated.text (), !ContainsSubstring ("wpe_max"));
}

TEST_CASE ("WE's sampler argument and texel fetch macros translate", "[shadercompat]") {
    Compiled vertex (
	"uniform mat4 g_ModelViewProjectionMatrix;\nattribute vec3 a_Position;\nattribute vec2 a_TexCoord;\n"
	"varying vec2 v_TexCoord;\nvoid main () { gl_Position = mul (vec4 (a_Position, 1.0), "
	"g_ModelViewProjectionMatrix);"
	" v_TexCoord = a_TexCoord; }\n",
	GLSLContext::UnitType_Vertex
    );
    Compiled fragment (
	"uniform sampler2D g_Texture0;\nuniform sampler2D g_Texture1;\nuniform vec4 g_Texture1Resolution;\n"
	"varying vec2 v_TexCoord;\n"
	"vec4 fetch (DECLARE_SAMPLER2D_PARAMETER (t), vec2 uv) { return texSample2D (t, uv); }\n"
	"void main () {\n"
	"  vec4 a = fetch (MAKE_SAMPLER2D_ARGUMENT (g_Texture0), v_TexCoord);\n"
	"  vec4 b = texLoad2D (g_Texture1, v_TexCoord, g_Texture1Resolution.xy);\n"
	"  vec4 c = texSample2DBackBuffer (g_Texture1, v_TexCoord, g_Texture1Resolution.xy);\n"
	"  clip (v_TexCoord.x - 0.5);\n  clip (vec3 (v_TexCoord, 1.0));\n  gl_FragColor = a + b + c;\n}\n"
    );

    const auto translated = GLSLContext::toGlsl (vertex.text (), fragment.text (), "sampler-macros");

    CHECK_THAT (translated.fragment, ContainsSubstring ("texelFetch"));
    CHECK_THAT (translated.fragment, ContainsSubstring ("discard"));
}

// Not part of the default run: LWE_ASSETS_DIR=<assets> tests "[.assetshaders]" translates every shader of the assets
// that has both stages, with its default combos, and lists the ones glslang refuses
TEST_CASE ("Every vertex and fragment shader pair of the assets translates", "[.assetshaders]") {
    const char* assets = std::getenv ("LWE_ASSETS_DIR");

    if (assets == nullptr) {
	SKIP ("LWE_ASSETS_DIR is not set");
    }

    auto container = std::make_unique<FileSystem::Container> ();
    container->mount (assets, "/");

    std::vector<std::pair<std::filesystem::path, std::string>> candidates;
    const auto collect = [&candidates] (const std::filesystem::path& root) {
	for (const auto& shader : std::filesystem::recursive_directory_iterator (root)) {
	    if (shader.path ().extension () == ".frag") {
		auto name = std::filesystem::relative (shader.path (), root);
		name.replace_extension ();
		candidates.emplace_back (shader.path (), name.string ());
	    }
	}
    };

    collect (std::filesystem::path (assets) / "shaders");

    for (const auto& entry : std::filesystem::directory_iterator (std::filesystem::path (assets) / "effects")) {
	if (std::filesystem::is_directory (entry.path () / "shaders")) {
	    container->mount (entry.path (), "/");
	    collect (entry.path () / "shaders");
	}
    }

    const Assets::AssetLocator locator (std::move (container));
    TextureMap textures, overrideTextures;
    ComboMap combos, overrideCombos;
    const bool cacheWasEnabled = ShaderCache::get ().enabled ();
    ShaderCache::get ().setEnabled (false);

    std::vector<std::string> failures;
    int checked = 0;

    for (const auto& [path, name] : candidates) {
	if (!std::filesystem::exists (std::filesystem::path (path).replace_extension (".vert"))) {
	    continue;
	}

	checked++;

	try {
	    Shaders::Shader shader (locator, name, combos, overrideCombos, textures, overrideTextures);
	    std::ignore = GLSLContext::toGlsl (shader.vertex (), shader.fragment (), name);
	} catch (const std::exception& e) {
	    const std::string message = e.what ();
	    failures.push_back (name + ": " + message.substr (0, message.find ('\n', message.find ("ERROR"))));
	}
    }

    ShaderCache::get ().setEnabled (cacheWasEnabled);

    for (const auto& failure : failures) {
	WARN (failure);
    }

    INFO (checked << " pairs checked");
    CHECK (failures.empty ());
}

// Not part of the default run: writes what every shader of the assets (and of the folders `tools/shader_corpus.py`
// makes out of the Workshop) turns into, with six combo sets each, so two builds can be compared with diff.
// LWE_ASSETS_DIR=<assets> LWE_SHADER_OUT=<dir> [LWE_SHADER_CORPUS=<dir>] tests "[.shaderdump]"
TEST_CASE ("Dump what every shader turns into", "[.shaderdump]") {
    const char* assets = std::getenv ("LWE_ASSETS_DIR");
    const char* outDir = std::getenv ("LWE_SHADER_OUT");

    if (assets == nullptr || outDir == nullptr) {
	SKIP ("LWE_ASSETS_DIR or LWE_SHADER_OUT is not set");
    }

    struct Group {
	std::string name;
	std::vector<std::filesystem::path> mounts;
	std::vector<std::filesystem::path> shaderRoots;
    };

    std::vector<Group> groups;
    Group base { "assets", { assets }, { std::filesystem::path (assets) / "shaders" } };

    for (const auto& entry : std::filesystem::directory_iterator (std::filesystem::path (assets) / "effects")) {
	if (std::filesystem::is_directory (entry.path () / "shaders")) {
	    base.mounts.push_back (entry.path ());
	    base.shaderRoots.push_back (entry.path () / "shaders");
	}
    }

    groups.push_back (std::move (base));

    if (const char* corpus = std::getenv ("LWE_SHADER_CORPUS")) {
	std::vector<std::filesystem::path> items;

	for (const auto& entry : std::filesystem::directory_iterator (corpus)) {
	    items.push_back (entry.path ());
	}

	std::ranges::sort (items);

	for (const auto& item : items) {
	    groups.push_back ({ item.filename ().string (), { item, assets }, { item / "shaders" } });
	}
    }

    const bool cacheWasEnabled = ShaderCache::get ().enabled ();
    ShaderCache::get ().setEnabled (false);
    std::filesystem::create_directories (outDir);
    std::ofstream out (std::filesystem::path (outDir) / "shaders.txt");
    size_t pairs = 0;

    for (const auto& group : groups) {
	auto container = std::make_unique<FileSystem::Container> ();

	for (const auto& mount : group.mounts) {
	    try {
		container->mount (mount, "/");
	    } catch (const std::exception&) { }
	}

	const Assets::AssetLocator locator (std::move (container));
	std::vector<std::string> names;

	for (const auto& root : group.shaderRoots) {
	    if (!std::filesystem::is_directory (root)) {
		continue;
	    }

	    for (const auto& shader : std::filesystem::recursive_directory_iterator (root)) {
		if (shader.path ().extension () == ".frag"
		    && std::filesystem::exists (std::filesystem::path (shader.path ()).replace_extension (".vert"))) {
		    auto name = std::filesystem::relative (shader.path (), root);
		    name.replace_extension ();
		    names.push_back (name.string ());
		}
	    }
	}

	std::ranges::sort (names);
	names.erase (std::unique (names.begin (), names.end ()), names.end ());

	for (const auto& name : names) {
	    pairs++;

	    std::vector<std::string> comboNames;

	    try {
		TextureMap textures, overrideTextures;
		ComboMap combos, overrideCombos;
		Shaders::Shader probe (locator, name, combos, overrideCombos, textures, overrideTextures);
		std::ignore = probe.vertex ();
		std::ignore = probe.fragment ();

		for (const auto* unit : { &probe.getVertex (), &probe.getFragment () }) {
		    for (const auto& [combo, value] : unit->getDiscoveredCombos ()) {
			comboNames.push_back (combo);
		    }
		}
	    } catch (const std::exception&) { }

	    std::ranges::sort (comboNames);
	    comboNames.erase (std::unique (comboNames.begin (), comboNames.end ()), comboNames.end ());

	    for (int variant = 0; variant < 6; variant++) {
		ComboMap combos, overrideCombos;
		std::mt19937 random (
		    static_cast<uint32_t> (Data::Utils::fnv1a (name) + static_cast<uint64_t> (variant))
		);

		for (const auto& combo : comboNames) {
		    if (variant >= 1 && variant <= 3) {
			combos[combo] = variant - 1;
		    } else if (variant >= 4) {
			combos[combo] = static_cast<int> (random () % 3);
		    }
		}

		out << "=== " << group.name << " " << name << " variant " << variant << "\n";

		try {
		    TextureMap textures, overrideTextures;
		    Shaders::Shader shader (locator, name, combos, overrideCombos, textures, overrideTextures);
		    const std::string vertex = shader.vertex ();
		    const std::string fragment = shader.fragment ();
		    const std::string geometry = shader.geometry ();

		    out << "--- vertex\n" << vertex << "--- fragment\n" << fragment << "--- geometry\n" << geometry;

		    try {
			std::ignore = GLSLContext::toGlsl (vertex, fragment, name, geometry);
			out << "--- translate: ok\n";
		    } catch (const std::exception& e) {
			const std::string message = e.what ();
			out << "--- translate: " << message.substr (0, message.find ('\n', message.find ("ERROR")))
			    << "\n";
		    }
		} catch (const std::exception& e) {
		    out << "--- exception: " << e.what () << "\n";
		}
	    }
	}
    }

    ShaderCache::get ().setEnabled (cacheWasEnabled);
    INFO (pairs << " shader pairs dumped");
    CHECK (pairs > 0);
}

TEST_CASE ("A shader defining its own float mod translates", "[shadercompat]") {
    Compiled vertex (
	"uniform mat4 g_ModelViewProjectionMatrix;\nattribute vec3 a_Position;\nattribute vec2 a_TexCoord;\n"
	"varying vec2 v_TexCoord;\nvoid main () { gl_Position = mul (vec4 (a_Position, 1.0), "
	"g_ModelViewProjectionMatrix);"
	" v_TexCoord = a_TexCoord; }\n",
	GLSLContext::UnitType_Vertex
    );
    Compiled fragment (
	"varying vec2 v_TexCoord;\n"
	"float mod (float x, float y) { return x - y * floor (x / y); }\n"
	"void main () { gl_FragColor = vec4 (mod (v_TexCoord.x * 3.0, 2.0), mod (v_TexCoord.y, 0.5), 0.0, 1.0); }\n"
    );

    CHECK_NOTHROW (GLSLContext::toGlsl (vertex.text (), fragment.text (), "own-mod"));
}

// genericimage2.vert: Direct3D mirrors the screen position and the tangent frame in y, here only the frame needs it
// (live WE, tools/wecompare/probes/reflection_probe.py)
TEST_CASE (
    "The HLSL only mirror of the tangent frame stays and the one of the screen position goes", "[shadercompat]"
) {
    Compiled shader (
	"varying vec3 v_Tangent;\nvarying vec3 v_Bitangent;\nvarying vec3 v_ScreenPos;\nvoid main () {\n#ifdef "
	"HLSL\n\tv_ScreenPos.y = "
	"-v_ScreenPos.y;\n\tv_Tangent.y = -v_Tangent.y;\n\tv_Bitangent.y = -v_Bitangent.y;\n#endif\n}\n",
	GLSLContext::UnitType_Vertex
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("v_Tangent.y = -v_Tangent.y"));
    CHECK_THAT (shader.text (), ContainsSubstring ("v_Bitangent.y = -v_Bitangent.y"));
    CHECK_THAT (shader.text (), !ContainsSubstring ("v_ScreenPos.y = -v_ScreenPos.y"));
}

// genericparticle.frag: the refraction offset is mirrored in y unless HLSL is defined; live WE (the HLSL build) is only
// matched without it (tools/wecompare/probes/refract_probe.py)
TEST_CASE ("The refraction offset of a particle is not mirrored in y") {
    Compiled shader (
	"varying vec2 v_TexCoord;\nvoid main () {\n\tvec2 screenRefractionOffset = v_TexCoord;\n#ifndef "
	"HLSL\n\tscreenRefractionOffset.y = "
	"-screenRefractionOffset.y;\n#endif\n\tscreenRefractionOffset *= 2.0;\n}\n"
    );

    CHECK_THAT (shader.text (), !ContainsSubstring ("screenRefractionOffset.y = -screenRefractionOffset.y"));
    CHECK_THAT (shader.text (), ContainsSubstring ("screenRefractionOffset *= 2.0"));
}

TEST_CASE ("The combo of a sampler is decided by the combos its require names, a pass's override first") {
    const auto combo = [] (const char* rule, const char* texture, ComboMap own, ComboMap overrides) {
	const Compiled shader (
	    std::string ("uniform sampler2D g_Texture1; // {\"combo\":\"MAP\",\"default\":\"") + texture + "\"," + rule
		+ "}\nvarying vec2 v_TexCoord;\nvoid main () {\n\tgl_FragColor = texSample2D(g_Texture1, "
		  "v_TexCoord);\n}\n",
	    GLSLContext::UnitType_Fragment, std::move (own), std::move (overrides)
	);
	const auto& found = shader.unit->getDiscoveredCombos ();

	return found.contains ("MAP") ? found.at ("MAP") : 0;
    };
    const char* const lit = R"("require":{"LIGHTING":1})";
    const char* const either = R"("requireany":true,"require":{"LIGHTING":1,"REFLECTION":1})";

    CHECK (combo (lit, "2", {}, {}) == 2);
    CHECK (combo (lit, "2", { { "LIGHTING", 1 } }, {}) == 0);
    CHECK (combo (lit, "2", {}, { { "LIGHTING", 1 } }) == 0);
    CHECK (combo (lit, "2", { { "LIGHTING", 1 } }, { { "LIGHTING", 0 } }) == 2);
    CHECK (combo (lit, "util/white", {}, {}) == 1);
    CHECK (combo (either, "2", { { "LIGHTING", 1 } }, {}) == 2);
    CHECK (combo (either, "2", { { "LIGHTING", 1 } }, { { "REFLECTION", 1 } }) == 0);
}

TEST_CASE ("The offset of a reflection along the normal is mirrored in y") {
    const std::string lookup = "\tgl_FragColor = texSample2D(g_Texture2, screenUV + normal.xy * 0.01);\n}\n";
    const std::string head = "varying vec3 v_Normal;\nuniform sampler2D g_Texture2; // {\"default\":\"";
    const std::string body = "\",\"hidden\":true}\nvoid main () {\n\tvec3 normal = v_Normal;\n\tvec2 screenUV = "
			     "v_Normal.xy;\n";
    Compiled reflection (head + "_rt_Reflection" + body + lookup);
    Compiled other (head + "util/white" + body + lookup);

    CHECK_THAT (reflection.text (), ContainsSubstring ("normal.xy * vec2 (0.01, -0.01)"));
    CHECK_THAT (other.text (), ContainsSubstring ("normal.xy * 0.01"));
}

// lit puppets: the skinned normal and tangent come in as attributes (live WE rotates the constants in the vertex
// shader, tools/wecompare probes with the Knight puppet held at a frame)
TEST_CASE ("A puppet's constant normal and tangent can be replaced by skinned attributes") {
    Compiled shader (
	"varying vec3 v_Tangent;\nvoid main () {\n\tvec3 normal = vec3(0, 0, 1.0);\n\tvec3 tangent = vec3(1.0, 0, "
	"0);\n\tv_Tangent = tangent + normal;\n}\n",
	GLSLContext::UnitType_Vertex, { { "LWE_SKINNED_FRAME", 1 } }
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("attribute vec3 a_LweNormal"));
    CHECK_THAT (shader.text (), ContainsSubstring ("vec3 normal = a_LweNormal"));
    CHECK_THAT (shader.text (), ContainsSubstring ("vec3 tangent = a_LweTangent"));
    CHECK_THAT (shader.text (), !ContainsSubstring ("vec3 normal = vec3(0, 0, 1.0)"));
}

TEST_CASE ("Without LWE_SKINNED_FRAME a puppet's normal and tangent stay constant") {
    Compiled shader (
	"varying vec3 v_Tangent;\nvoid main () {\n\tvec3 normal = vec3(0, 0, 1.0);\n\tvec3 tangent = vec3(1.0, 0, "
	"0);\n\tv_Tangent = tangent + normal;\n}\n",
	GLSLContext::UnitType_Vertex
    );

    CHECK_THAT (shader.text (), ContainsSubstring ("vec3 normal = vec3(0, 0, 1.0)"));
    CHECK_THAT (shader.text (), !ContainsSubstring ("a_LweNormal;"));
}

// live WE: the object's alpha and brightness reach g_UserAlpha / g_Brightness only through the shader's version branch
TEST_CASE ("genericimage layers keep alpha and brightness as material constants unless the version combo is on") {
    using WallpaperEngine::Render::Objects::Effects::CPass;
    const ComboMap none;

    CHECK (CPass::imageAlphaIsMaterialConstant ("genericimage", none, none));
    CHECK (CPass::imageAlphaIsMaterialConstant ("genericimage2", none, none));
    CHECK (CPass::imageAlphaIsMaterialConstant ("genericimage2", none, { { "LIGHTING", 0 } }));
    CHECK (CPass::imageAlphaIsMaterialConstant ("genericimage2", none, { { "version", 0 } }));
    CHECK_FALSE (CPass::imageAlphaIsMaterialConstant ("genericimage2", none, { { "version", 2 } }));
    CHECK_FALSE (CPass::imageAlphaIsMaterialConstant ("genericimage2", none, { { "VERSION", 2 } }));
    CHECK_FALSE (CPass::imageAlphaIsMaterialConstant ("genericimage2", { { "version", 2 } }, { { "version", 0 } }));
    CHECK (CPass::imageAlphaIsMaterialConstant ("genericimage2", { { "version", 0 } }, { { "version", 2 } }));
    CHECK_FALSE (CPass::imageAlphaIsMaterialConstant ("genericimage4", none, none));
    CHECK_FALSE (CPass::imageAlphaIsMaterialConstant ("generic4", none, none));
}

TEST_CASE ("A formatcombo slot without a known format reads as the plain format", "[shadercompat]") {
    const std::string source
	= "uniform sampler2D g_Texture8; // {\"material\":\"fur\",\"default\":\"util/fur\",\"formatcombo\":true}\n"
	  "varying vec2 v_TexCoord;\nvoid main () { int format = TEX8FORMAT; }\n";

    Compiled plain (source);
    CHECK_THAT (plain.text (), ContainsSubstring ("#define TEX8FORMAT 0\n"));

    Compiled known (source, GLSLContext::UnitType_Fragment, { { "TEX8FORMAT", 9 } });
    CHECK_THAT (known.text (), ContainsSubstring ("#define TEX8FORMAT 9\n"));
    CHECK_THAT (known.text (), !ContainsSubstring ("#define TEX8FORMAT 0\n"));
}
