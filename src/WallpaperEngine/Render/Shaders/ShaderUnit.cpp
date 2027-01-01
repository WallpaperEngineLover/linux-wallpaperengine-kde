#include "ShaderUnit.h"
#include "WallpaperEngine/Render/DepthRange.h"

#include "ClusteredLighting.h"
#include "ConditionalDirectives.h"
#include "ShaderCache.h"
#include "SourceMemo.h"

#include "WallpaperEngine/Data/Utils/Fnv1a.h"
#include "WallpaperEngine/Data/Utils/WordChar.h"
#include "WallpaperEngine/Debugging/Profiling.h"

#include "WallpaperEngine/Logging/Log.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <exception>
#include <functional>
#include <mutex>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "GLSLContext.h"
#include "WallpaperEngine/Assets/AssetLoadException.h"
#include "WallpaperEngine/Render/Shaders/Variables/ShaderVariable.h"
#include "WallpaperEngine/Render/Shaders/Variables/ShaderVariableFloat.h"
#include "WallpaperEngine/Render/Shaders/Variables/ShaderVariableInteger.h"
#include "WallpaperEngine/Render/Shaders/Variables/ShaderVariableVector2.h"
#include "WallpaperEngine/Render/Shaders/Variables/ShaderVariableVector3.h"
#include "WallpaperEngine/Render/Shaders/Variables/ShaderVariableVector4.h"

namespace {
// libstdc++ looks the "w" class up by name for every \b and refetches the ctype facet per test (most of a model scene's
// load time), done once here
struct ShaderRegexTraits : std::regex_traits<char> {
    struct ClassTable {
	char_class_type mask;
	std::array<bool, 256> members {};

	explicit ClassTable (char name) {
	    const std::regex_traits<char> traits;
	    this->mask = traits.lookup_classname (&name, &name + 1);

	    for (int c = 0; c < 256; c++) {
		this->members[c] = traits.isctype (static_cast<char> (c), this->mask);
	    }
	}
    };

    static const ClassTable& word () {
	static const ClassTable table ('w');
	return table;
    }

    static const ClassTable& space () {
	static const ClassTable table ('s');
	return table;
    }

    template <typename Iterator>
    char_class_type lookup_classname (Iterator first, Iterator last, bool icase = false) const {
	if (!icase && std::distance (first, last) == 1 && *first == 'w') {
	    return word ().mask;
	}

	return std::regex_traits<char>::lookup_classname (first, last, icase);
    }

    [[nodiscard]] bool isctype (char c, char_class_type mask) const {
	for (const ClassTable* table : { &word (), &space () }) {
	    if (mask == table->mask) {
		return table->members[static_cast<unsigned char> (c)];
	    }
	}

	return std::regex_traits<char>::isctype (c, mask);
    }
};

using Regex = std::basic_regex<char, ShaderRegexTraits>;
constexpr size_t MEMO_BYTES = 24 * 1024 * 1024;
using RegexIterator = std::regex_iterator<std::string::const_iterator, char, ShaderRegexTraits>;

// a writable global copy of a varying the fragment shader writes to (the input itself is read only)
constexpr const char* kShadowPrefix = "wpeVar_";

std::string shadowVaryingWithLocal (
    std::string source, const std::string& name, const std::string& copyType, const std::string& inputType
) {
    const std::string copy = kShadowPrefix + name;

    source = std::regex_replace (source, Regex ("(^|[^.\\w])" + name + "\\b"), "$1" + copy);

    return std::regex_replace (
	source, Regex ("\\bvarying\\s+" + copyType + "\\s+" + copy + "\\s*;"),
	"varying " + inputType + " " + name + "; " + copyType + " " + copy + ";"
    );
}
}

// the wpe_ defines rename words GLSL reserves that are plain identifiers in HLSL (3681571511's fxaa has a
// "float common")
#define SHADER_HEADER(filename)                                                                                        \
    "#version 330\n"                                                                                                   \
    "// ======================================================\n"                                                      \
    "// Processed shader "                                                                                             \
	+ (filename)                                                                                                   \
	+ "\n"                                                                                                         \
	  "// ======================================================\n"                                                \
	  "precision highp float;\n"                                                                                   \
	  "#define mul(x, y) ((y) * (x))\n"                                                                            \
	  "#define lerp mix\n"                                                                                         \
	  "#define frac fract\n"                                                                                       \
	  "#define CASTI(x) (int(x))\n"                                                                                \
	  "#define CASTU(x) (uint(x))\n"                                                                               \
	  "#define CASTF(x) (float(x))\n"                                                                              \
	  "#define CAST4U(x) (uvec4(x))\n"                                                                             \
	  "#define CAST2(x) (vec2(x))\n"                                                                               \
	  "#define CAST3(x) (vec3(x))\n"                                                                               \
	  "#define CAST4(x) (vec4(x))\n"                                                                               \
	  "#define CAST3X3(x) (mat3(x))\n"                                                                             \
	  "#define float2 vec2\n"                                                                                      \
	  "#define float3 vec3\n"                                                                                      \
	  "#define float4 vec4\n"                                                                                      \
	  "#define int2 ivec2\n"                                                                                       \
	  "#define int3 ivec3\n"                                                                                       \
	  "#define int4 ivec4\n"                                                                                       \
	  "#define saturate(x) (clamp(x, 0.0, 1.0))\n"                                                                 \
	  "#define texSample2D texture\n"                                                                              \
	  "#define texSample2DLod textureLod\n"                                                                        \
	  "#define texSample3D texture\n"                                                                              \
	  "#define DECLARE_SAMPLER2D_PARAMETER(t) sampler2D t\n"                                                       \
	  "#define MAKE_SAMPLER2D_ARGUMENT(t) t\n"                                                                     \
	  "#define DECLARE_SAMPLER2D_COMPARE_PARAMETER(t) sampler2DShadow t\n"                                         \
	  "#define MAKE_SAMPLER2D_COMPARE_ARGUMENT(t) t\n"                                                             \
	  "#define texLoad2D(s, u, r) texelFetch(s, ivec2((u) * (r)), 0)\n"                                            \
	  "#define texSample2DBackBuffer(s, u, r) texture(s, (u))\n"                                                   \
	  "#define sampler2DComparison sampler2DShadow\n"                                                              \
	  "#define sampler2DBackBuffer sampler2D\n"                                                                    \
	  "#define texSample2DCompare(s, u, d) vec4 (texture (s, vec3 (u, d)))\n"                                      \
	  "#define atan2 atan\n"                                                                                       \
	  "#define fmod(x, y) ((x)-(y)*trunc((x)/(y)))\n"                                                              \
	  "#define ddx dFdx\n"                                                                                         \
	  "#define ddy(x) dFdy(-(x))\n"                                                                                \
	  "#define active wpe_active\n"                                                                                \
	  "#define asm wpe_asm\n"                                                                                      \
	  "#define cast wpe_cast\n"                                                                                    \
	  "#define common wpe_common\n"                                                                                \
	  "#define enum wpe_enum\n"                                                                                    \
	  "#define external wpe_external\n"                                                                            \
	  "#define filter wpe_filter\n"                                                                                \
	  "#define fixed wpe_fixed\n"                                                                                  \
	  "#define goto wpe_goto\n"                                                                                    \
	  "#define input wpe_input\n"                                                                                  \
	  "#define long wpe_long\n"                                                                                    \
	  "#define noinline wpe_noinline\n"                                                                            \
	  "#define output wpe_output\n"                                                                                \
	  "#define partition wpe_partition\n"                                                                          \
	  "#define public wpe_public\n"                                                                                \
	  "#define resource wpe_resource\n"                                                                            \
	  "#define short wpe_short\n"                                                                                  \
	  "#define sizeof wpe_sizeof\n"                                                                                \
	  "#define superp wpe_superp\n"                                                                                \
	  "#define this wpe_this\n"                                                                                    \
	  "#define union wpe_union\n"                                                                                  \
	  "#define using wpe_using\n"                                                                                  \
	  "#define GLSL 1\n"                                                                                           \
	  "#define HINT_LOOP\n"                                                                                        \
	  "#define rsqrt inversesqrt\n"                                                                                \
	  "vec2 step(vec2 edge, float x) { return step(edge, vec2(x)); }\n"                                            \
	  "vec3 step(vec3 edge, float x) { return step(edge, vec3(x)); }\n"                                            \
	  "vec4 step(vec4 edge, float x) { return step(edge, vec4(x)); }\n"                                            \
	  "float step(int edge, float x) { return step(float(edge), x); }\n"                                           \
	  "float step(float edge, int x) { return step(edge, float(x)); }\n"                                           \
	  "float step(int edge, int x) { return step(float(edge), float(x)); }\n"                                      \
	  "vec2 step(int edge, vec2 x) { return step(float(edge), x); }\n"                                             \
	  "vec3 step(int edge, vec3 x) { return step(float(edge), x); }\n"                                             \
	  "vec4 step(int edge, vec4 x) { return step(float(edge), x); }\n\n";
// HLSL's clip discards the fragment when any component is negative
#define FRAGMENT_SHADER_DEFINES                                                                                        \
    "out vec4 out_FragColor;\n"                                                                                        \
    "#define varying in\n"                                                                                             \
    "void clip(float x) { if (x < 0.0) discard; }\n"                                                                   \
    "void clip(vec2 x) { if (any(lessThan(x, vec2(0.0)))) discard; }\n"                                                \
    "void clip(vec3 x) { if (any(lessThan(x, vec3(0.0)))) discard; }\n"                                                \
    "void clip(vec4 x) { if (any(lessThan(x, vec4(0.0)))) discard; }\n"
#define GEOMETRY_SHADER_DEFINES "#define GEOMETRY 1\n"
#define GEOMETRY_INPUT_PREFIX "wpeGs_"
#define VERTEX_SHADER_DEFINES                                                                                          \
    "#define attribute in\n"                                                                                           \
    "#define varying out\n"
#define DEFINE_COMBO(name, value) "#define " + (name) + " " + std::to_string (value) + "\n";

namespace {
using WallpaperEngine::Data::Utils::isWordChar;

bool anyCallOf (const std::string& source, const std::string_view name, const std::function<bool (size_t)>& accept) {
    for (size_t at = source.find (name); at != std::string::npos; at = source.find (name, at + name.size ())) {
	if (at > 0 && isWordChar (source[at - 1])) {
	    continue;
	}

	size_t after = at + name.size ();

	while (after < source.size () && std::isspace (static_cast<unsigned char> (source[after]))) {
	    after++;
	}

	if (after < source.size () && source[after] == '(' && accept (at)) {
	    return true;
	}
    }

    return false;
}

bool callsFunction (const std::string& source, const std::string_view name) {
    return anyCallOf (source, name, [] (size_t) { return true; });
}

// "#define MAX max": the call that follows names the alias, not the function
bool aliasesFunction (const std::string& source, const std::string_view name) {
    const auto isWord = isWordChar;
    const auto skipSpace = [] (const std::string_view text, size_t at) {
	while (at < text.size () && (text[at] == ' ' || text[at] == '\t')) {
	    at++;
	}

	return at;
    };

    for (size_t start = 0; start < source.size ();) {
	size_t end = source.find ('\n', start);

	if (end == std::string::npos) {
	    end = source.size ();
	}

	const std::string_view line (source.data () + start, end - start);
	start = end + 1;

	size_t at = skipSpace (line, 0);

	if (at >= line.size () || line[at] != '#') {
	    continue;
	}

	at = skipSpace (line, at + 1);

	if (!line.substr (at).starts_with ("define")) {
	    continue;
	}

	at = skipSpace (line, at + 6);

	const size_t macroStart = at;

	while (at < line.size () && isWord (line[at])) {
	    at++;
	}

	if (at == macroStart || line.substr (macroStart, at - macroStart) == name
	    || (at < line.size () && line[at] == '(')) {
	    continue;
	}

	at = skipSpace (line, at);

	if (line.substr (at).starts_with (name)
	    && (at + name.size () >= line.size () || !isWord (line[at + name.size ()]))) {
	    return true;
	}
    }

    return false;
}

constexpr std::string_view TYPE_WORDS[] = {
    "void",   "float",  "int",    "uint",   "bool",   "vec2",   "vec3",   "vec4",   "ivec2",
    "ivec3",  "ivec4",  "uvec2",  "uvec3",  "uvec4",  "bvec2",  "bvec3",  "bvec4",  "mat2",
    "mat3",   "mat4",   "mat2x2", "mat2x3", "mat2x4", "mat3x2", "mat3x3", "mat3x4", "mat4x2",
    "mat4x3", "mat4x4", "float2", "float3", "float4", "int2",   "int3",   "int4",
};

std::string_view wordAt (const std::string_view text, size_t& at) {
    while (at < text.size () && (text[at] == ' ' || text[at] == '\t')) {
	at++;
    }

    const size_t start = at;

    while (at < text.size () && isWordChar (text[at])) {
	at++;
    }

    return text.substr (start, at - start);
}

std::pair<std::string_view, size_t> definedName (const std::string_view line) {
    size_t at = 0;

    while (at < line.size () && (line[at] == ' ' || line[at] == '\t')) {
	at++;
    }

    if (at >= line.size () || line[at] != '#') {
	return {};
    }

    at++;

    if (wordAt (line, at) != "define") {
	return {};
    }

    const auto name = wordAt (line, at);

    return { name, at };
}

std::string activeCode (const std::string& source) {
    std::string plain;
    plain.reserve (source.size ());

    for (size_t i = 0; i < source.size ();) {
	if (source.compare (i, 2, "//") == 0) {
	    while (i < source.size () && source[i] != '\n') {
		i++;
	    }
	} else if (source.compare (i, 2, "/*") == 0) {
	    const size_t close = source.find ("*/", i + 2);

	    for (size_t j = i; j < (close == std::string::npos ? source.size () : close + 2); j++) {
		if (source[j] == '\n') {
		    plain += '\n';
		}
	    }

	    i = close == std::string::npos ? source.size () : close + 2;
	    plain += ' ';
	} else {
	    plain += source[i++];
	}
    }

    std::string code;
    code.reserve (plain.size ());

    bool dead = false;
    int nested = 0;

    for (size_t start = 0; start < plain.size ();) {
	size_t end = plain.find ('\n', start);

	if (end == std::string::npos) {
	    end = plain.size ();
	}

	const std::string_view line (plain.data () + start, end - start);
	size_t at = 0;

	while (at < line.size () && (line[at] == ' ' || line[at] == '\t')) {
	    at++;
	}

	std::string_view directive;

	if (at < line.size () && line[at] == '#') {
	    at++;
	    directive = wordAt (line, at);
	}

	if (dead) {
	    if (directive == "if" || directive == "ifdef" || directive == "ifndef") {
		nested++;
	    } else if (directive == "endif" && nested > 0) {
		nested--;
	    } else if (nested == 0 && (directive == "endif" || directive == "else" || directive == "elif")) {
		dead = false;
	    }
	} else if (
	    size_t rest = at; directive == "if" && wordAt (line, rest) == "0"
	    && line.substr (rest).find_first_not_of (" \t\r") == std::string_view::npos
	) {
	    dead = true;
	    nested = 0;
	} else {
	    code.append (line);
	    code += '\n';
	}

	start = end + 1;
    }

    return code;
}

std::set<std::string, std::less<>> declaredTypeNames (const std::string& source) {
    std::set<std::string, std::less<>> names;

    for (size_t at = source.find ("struct"); at != std::string::npos; at = source.find ("struct", at + 6)) {
	size_t after = at + 6;

	if ((at > 0 && isWordChar (source[at - 1])) || (after < source.size () && isWordChar (source[after]))) {
	    continue;
	}

	if (const auto name = wordAt (source, after); !name.empty ()) {
	    names.emplace (name);
	}
    }

    const auto isType = [&names] (const std::string_view word) {
	return std::ranges::find (TYPE_WORDS, word) != std::end (TYPE_WORDS) || names.contains (word);
    };

    for (int round = 0, grown = 1; round < 4 && grown != 0; round++) {
	grown = 0;

	for (size_t start = 0; start < source.size ();) {
	    size_t end = source.find ('\n', start);

	    if (end == std::string::npos) {
		end = source.size ();
	    }

	    const std::string_view line (source.data () + start, end - start);
	    start = end + 1;

	    auto [name, at] = definedName (line);

	    if (name.empty () || (at < line.size () && line[at] == '(')) {
		continue;
	    }

	    if (isType (wordAt (line, at)) && names.emplace (name).second) {
		grown = 1;
	    }
	}
    }

    return names;
}

bool definesMacro (const std::string& source, const std::string_view name) {
    for (size_t start = 0; start < source.size ();) {
	size_t end = source.find ('\n', start);

	if (end == std::string::npos) {
	    end = source.size ();
	}

	const auto defined = definedName (std::string_view (source.data () + start, end - start)).first;
	start = end + 1;

	if (defined == name) {
	    return true;
	}
    }

    return false;
}

// the shader brings its own min, max or log10, as a macro or with a return type in front of the name
bool definesFunction (const std::string& source, const std::string_view name) {
    if (definesMacro (source, name)) {
	return true;
    }

    const auto typeNames = declaredTypeNames (source);

    return anyCallOf (source, name, [&] (const size_t at) {
	size_t wordEnd = at;

	while (wordEnd > 0 && std::isspace (static_cast<unsigned char> (source[wordEnd - 1]))) {
	    wordEnd--;
	}

	if (wordEnd > 0 && source[wordEnd - 1] == ']') {
	    return true;
	}

	size_t wordStart = wordEnd;

	while (wordStart > 0 && isWordChar (source[wordStart - 1])) {
	    wordStart--;
	}

	const std::string_view previous (source.data () + wordStart, wordEnd - wordStart);

	return std::ranges::find (TYPE_WORDS, previous) != std::end (TYPE_WORDS) || typeNames.contains (previous);
    });
}

// HLSL's min and max take a scalar next to a vector or ints next to floats, GLSL's builtins want matching types
std::string buildMinMaxCompat (const bool usesMax, const bool usesMin) {
    static constexpr std::pair<std::string_view, std::string_view> vectors[] = {
	{ "vec2", "float" }, { "vec3", "float" }, { "vec4", "float" }, { "ivec2", "int" },  { "ivec3", "int" },
	{ "ivec4", "int" },  { "uvec2", "uint" }, { "uvec3", "uint" }, { "uvec4", "uint" },
    };

    const std::pair<std::string_view, bool> overloads[] = { { "max", usesMax }, { "min", usesMin } };
    std::string result;

    for (const auto& [function, used] : overloads) {
	if (!used) {
	    continue;
	}

	const std::string name = "wpe_" + std::string (function);
	const std::string call (function);

	for (const auto* scalar : { "float", "int", "uint" }) {
	    result += std::string (scalar) + " " + name + "(" + scalar + " a, " + scalar + " b){return " + call
		+ "(a, b);}\n";
	}

	// HLSL turns a mix of the two into uint
	result += "uint " + name + "(uint a, int b){return " + call + "(a, uint(b));}\n";
	result += "uint " + name + "(int a, uint b){return " + call + "(uint(a), b);}\n";

	for (const auto* size : { "2", "3", "4" }) {
	    const std::string u = std::string ("uvec") + size;
	    const std::string i = std::string ("ivec") + size;

	    result += u + " " + name + "(" + u + " a, " + i + " b){return " + call + "(a, " + u + "(b));}\n";
	    result += u + " " + name + "(" + i + " a, " + u + " b){return " + call + "(" + u + "(a), b);}\n";
	}

	for (const auto& [vector, scalar] : vectors) {
	    const std::string v (vector);
	    const std::string sc (scalar);

	    result += v + " " + name + "(" + v + " a, " + v + " b){return " + call + "(a, b);}\n";
	    result += v + " " + name + "(" + v + " a, " + sc + " b){return " + call + "(a, " + v + "(b));}\n";
	    result += v + " " + name + "(" + sc + " a, " + v + " b){return " + call + "(" + v + "(a), b);}\n";
	}
    }

    // max has always swapped its arguments
    if (usesMax) {
	result += "#define max(x, y) wpe_max(y, x)\n";
    }

    if (usesMin) {
	result += "#define min(x, y) wpe_min(x, y)\n";
    }

    return result;
}

constexpr int WANTS_MAX = 1;
constexpr int WANTS_MIN = 2;
constexpr int DEFINES_LOG10 = 4;

int scanCompat (const std::string& source) {
    // compile() runs again for every pass a text layer rebuilds, the scans are worth keeping per source
    static WallpaperEngine::Render::Shaders::SourceMemo<int> decided (1 << 20);
    const std::string key = WallpaperEngine::Render::Shaders::sourceDigest ({ source });

    if (const auto found = decided.find (key)) {
	return *found;
    }

    const std::string code = activeCode (source);
    const auto wanted = [&code] (const std::string_view name) {
	return (callsFunction (code, name) || aliasesFunction (code, name)) && !definesFunction (code, name);
    };
    const int bits = (wanted ("max") ? WANTS_MAX : 0) | (wanted ("min") ? WANTS_MIN : 0)
	| (definesFunction (code, "log10") ? DEFINES_LOG10 : 0);

    decided.insert (key, bits, key.size ());

    return bits;
}

const std::string& minMaxCompat (const int scan) {
    static const std::string empty;
    static std::string variants[4];
    static std::once_flag built;

    std::call_once (built, [] {
	for (int bits = 1; bits < 4; bits++) {
	    variants[bits] = buildMinMaxCompat ((bits & WANTS_MAX) != 0, (bits & WANTS_MIN) != 0);
	}
    });

    const int bits = scan & (WANTS_MAX | WANTS_MIN);

    return bits == 0 ? empty : variants[bits];
}
}

using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Render::Shaders;

namespace {
std::string declaredInputNames (const std::string& source) {
    static const Regex inputDecl (R"(\b(?:uniform|varying|attribute)\s+\w+\s+([A-Za-z_]\w*))");

    std::string names;
    for (auto it = RegexIterator (source.cbegin (), source.cend (), inputDecl); it != RegexIterator (); ++it) {
	names += (names.empty () ? "" : "|") + (*it)[1].str ();
    }

    return names;
}

// the #if/#elif/#else lines leading to the branch that contains pos, one list per open level, so code
// moved somewhere else can be put back under the same condition
std::vector<std::vector<std::string>> conditionalBranch (const std::string& source, const size_t pos) {
    static const Regex directive (R"(^[ \t]*#[ \t]*(if|ifdef|ifndef|elif|else|endif)\b)");

    std::vector<std::vector<std::string>> levels;
    size_t start = 0;
    while (start < pos) {
	const size_t end = std::min (source.find ('\n', start), source.size ());
	const std::string line = source.substr (start, end - start);

	if (std::smatch match; std::regex_search (line, match, directive)) {
	    const std::string kind = match[1].str ();
	    if (kind == "endif") {
		if (!levels.empty ()) {
		    levels.pop_back ();
		}
	    } else if (kind == "elif" || kind == "else") {
		if (!levels.empty ()) {
		    levels.back ().push_back (line);
		}
	    } else {
		levels.push_back ({ line });
	    }
	}

	start = end + 1;
    }

    return levels;
}

// WE resolves a shader's #if chain itself with its own expression evaluator before anything compiles it, glslang's
// preprocessor would read some expressions differently
std::string resolveConditionals (std::string prefix, const std::string& body) {
    MacroTable macros = { { "SHADERVERSION", "69" } };
    prefix += body;

    return resolveDirectives (std::move (prefix), macros);
}

std::optional<std::string> includeFilename (const std::string& source, const size_t start) {
    const size_t lineEnd = std::min (source.find ('\n', start), source.size ());
    const size_t quoteStart = source.find ('"', start);

    if (quoteStart >= lineEnd) {
	return std::nullopt;
    }

    const size_t quoteEnd = source.find ('"', quoteStart + 1);

    if (quoteEnd >= lineEnd) {
	return std::nullopt;
    }

    return source.substr (quoteStart + 1, quoteEnd - quoteStart - 1);
}
}

namespace {
// a constant expression of numbers, + - * /, parentheses, int () / float () casts and the object like macros of the
// text
class ConstantExpression {
public:
    ConstantExpression (
	std::string_view text, const std::unordered_map<std::string, std::string>& macros, int depth = 0,
	bool integer = false
    ) : m_text (text), m_macros (macros), m_depth (depth), m_integer (integer) { }

    std::optional<double> evaluate () {
	const auto value = this->sum ();
	this->skipSpace ();

	if (!value.has_value () || this->m_position != this->m_text.size ()) {
	    return std::nullopt;
	}

	return value;
    }

private:
    std::string_view m_text;
    const std::unordered_map<std::string, std::string>& m_macros;
    size_t m_position = 0;
    int m_depth;
    bool m_integer;
    int m_nesting = 0;

    void skipSpace () {
	while (this->m_position < this->m_text.size ()
	       && std::isspace (static_cast<unsigned char> (this->m_text[this->m_position]))) {
	    this->m_position++;
	}
    }

    bool take (const char c) {
	this->skipSpace ();

	if (this->m_position < this->m_text.size () && this->m_text[this->m_position] == c) {
	    this->m_position++;
	    return true;
	}

	return false;
    }

    std::optional<double> sum () { return this->chain ("+-", &ConstantExpression::product); }

    std::optional<double> product () { return this->chain ("*/", &ConstantExpression::unary); }

    std::optional<double>
    chain (const std::string_view operators, std::optional<double> (ConstantExpression::*operand) ()) {
	auto value = (this->*operand) ();

	while (value.has_value ()) {
	    const auto op = std::ranges::find_if (operators, [this] (const char c) { return this->take (c); });

	    if (op == operators.end ()) {
		break;
	    }

	    const auto next = (this->*operand) ();

	    if (!next.has_value ()) {
		return std::nullopt;
	    }

	    switch (*op) {
		case '+':
		    value = *value + *next;
		    break;
		case '-':
		    value = *value - *next;
		    break;
		case '*':
		    value = *value * *next;
		    break;
		default:
		    if (*next == 0.0 && !this->m_integer) {
			return std::nullopt;
		    }

		    // a count written in C: 7 / 2 is 3, and a division by zero is 0 like WE's evaluator takes it
		    value = this->m_integer ? (*next == 0.0 ? 0.0 : std::trunc (*value / *next)) : *value / *next;
		    break;
	    }
	}

	return value;
    }

    std::optional<double> unary () {
	// every parenthesis and every minus comes through here, a text of 100000 of them must not use up the stack
	if (this->m_nesting >= 256) {
	    return std::nullopt;
	}

	this->m_nesting++;

	std::optional<double> result;

	if (this->take ('-')) {
	    const auto value = this->unary ();
	    result = value.has_value () ? std::optional<double> (-*value) : std::nullopt;
	} else {
	    result = this->primary ();
	}

	this->m_nesting--;

	return result;
    }

    std::optional<double> primary () {
	this->skipSpace ();

	if (this->m_position >= this->m_text.size ()) {
	    return std::nullopt;
	}

	if (this->take ('(')) {
	    const auto value = this->sum ();
	    return this->take (')') ? value : std::nullopt;
	}

	const char first = this->m_text[this->m_position];

	if (std::isdigit (static_cast<unsigned char> (first)) || first == '.') {
	    size_t end = this->m_position;

	    while (end < this->m_text.size ()
		   && (std::isdigit (static_cast<unsigned char> (this->m_text[end])) || this->m_text[end] == '.')) {
		end++;
	    }

	    double value = 0.0;
	    const auto parsed
		= std::from_chars (this->m_text.data () + this->m_position, this->m_text.data () + end, value);
	    this->m_position = end;

	    if (parsed.ec != std::errc ()) {
		return std::nullopt;
	    }

	    if (this->m_position < this->m_text.size ()
		&& (this->m_text[this->m_position] == 'f' || this->m_text[this->m_position] == 'u')) {
		this->m_position++;
	    }

	    return value;
	}

	if (std::isalpha (static_cast<unsigned char> (first)) || first == '_') {
	    size_t end = this->m_position;

	    while (end < this->m_text.size () && isWordChar (this->m_text[end])) {
		end++;
	    }

	    const std::string name (this->m_text.substr (this->m_position, end - this->m_position));
	    this->m_position = end;

	    if (name == "int" || name == "uint" || name == "float") {
		if (!this->take ('(')) {
		    return std::nullopt;
		}

		const auto value = this->sum ();

		if (!value.has_value () || !this->take (')')) {
		    return std::nullopt;
		}

		return name == "float" ? *value : std::trunc (*value);
	    }

	    const auto macro = this->m_macros.find (name);

	    if (macro == this->m_macros.end () || this->m_depth > 16) {
		return std::nullopt;
	    }

	    return ConstantExpression (macro->second, this->m_macros, this->m_depth + 1, this->m_integer).evaluate ();
	}

	return std::nullopt;
    }
};

std::unordered_map<std::string, std::string> objectMacros (const std::string& text) {
    std::unordered_map<std::string, std::string> macros;
    const std::string_view all = text;
    size_t position = 0;

    while (position < all.size ()) {
	size_t end = all.find ('\n', position);
	end = end == std::string_view::npos ? all.size () : end;
	const std::string_view line = all.substr (position, end - position);
	position = end + 1;

	const auto [name, after] = definedName (line);
	const auto blank = [] (const char c) { return c == ' ' || c == '\t'; };

	if (name.empty () || std::isdigit (static_cast<unsigned char> (name.front ())) || after >= line.size ()
	    || !blank (line[after])) {
	    continue;
	}

	size_t from = after;
	size_t to = line.size ();

	while (from < to && blank (line[from])) {
	    from++;
	}

	while (to > from && blank (line[to - 1])) {
	    to--;
	}

	std::string_view value = line.substr (from, to - from);

	if (const size_t comment = value.find ("//"); comment != std::string_view::npos) {
	    value = value.substr (0, comment);
	}

	macros[std::string (name)] = std::string (value);
    }

    return macros;
}

struct Edit {
    size_t from;
    size_t to;
    std::string text;
};

template <typename Rule> size_t rewriteMatches (std::string& source, const Regex& pattern, Rule&& rule) {
    std::string result;
    size_t last = 0;
    size_t count = 0;

    for (auto it = RegexIterator (source.cbegin (), source.cend (), pattern); it != RegexIterator (); ++it) {
	const std::optional<Edit> edit = rule (*it);

	if (!edit.has_value ()) {
	    continue;
	}

	result.append (source, last, edit->from - last);
	result += edit->text;
	last = edit->to;
	count++;
    }

    if (count != 0) {
	result.append (source, last, std::string::npos);
	source = std::move (result);
    }

    return count;
}

const Regex& mainOpenPattern () {
    static const Regex pattern (R"(\bvoid\s+main\s*\([^)]*\)\s*\{)");

    return pattern;
}

const Regex& mainEntryPattern () {
    static const Regex pattern (R"(\bvoid\s+main\s*\(\s*(?:void)?\s*\))");

    return pattern;
}

bool insertAtMainStart (std::string& source, const std::string& code) {
    std::smatch match;

    if (!std::regex_search (source, match, mainOpenPattern ())) {
	return false;
    }

    source.insert (match.position (0) + match.length (0), code);

    return true;
}

std::string replaceLogged (
    std::string source, const Regex& pattern, const std::string& format, std::string_view message,
    const std::string& file
) {
    const size_t count = rewriteMatches (source, pattern, [&format] (const auto& match) -> std::optional<Edit> {
	const auto from = static_cast<size_t> (match.position (0));

	return Edit { from, from + static_cast<size_t> (match.length (0)), match.format (format) };
    });

    if (count != 0) {
	sLog.out (message, file);
    }

    return source;
}

std::string joinNames (const std::vector<std::string>& names) {
    std::string joined;

    for (const auto& name : names) {
	joined += (joined.empty () ? "" : ", ") + name;
    }

    return joined;
}

std::unordered_map<std::string, std::set<std::string>> declaredTypes (const std::string& source) {
    static const Regex decl (R"(\b(float|int|uint|bool|[biu]?vec[234]|mat[234])\s+([A-Za-z_][A-Za-z0-9_]*)\b)");
    std::unordered_map<std::string, std::set<std::string>> types;

    for (auto it = RegexIterator (source.cbegin (), source.cend (), decl); it != RegexIterator (); ++it) {
	types[(*it)[2].str ()].insert ((*it)[1].str ());
    }

    return types;
}

size_t loopBodyEnd (const std::string& text, const size_t headerEnd) {
    int depth = 1;
    size_t cursor = headerEnd;

    for (; cursor < text.size () && depth > 0; cursor++) {
	depth += text[cursor] == '(' ? 1 : (text[cursor] == ')' ? -1 : 0);
    }

    while (cursor < text.size () && std::isspace (static_cast<unsigned char> (text[cursor]))) {
	cursor++;
    }

    if (cursor >= text.size () || text[cursor] != '{') {
	const size_t end = text.find (';', cursor);

	return end == std::string::npos ? text.size () : end;
    }

    depth = 0;

    for (; cursor < text.size (); cursor++) {
	depth += text[cursor] == '{' ? 1 : (text[cursor] == '}' ? -1 : 0);

	if (depth == 0) {
	    return cursor;
	}
    }

    return text.size ();
}

std::optional<int> highestArrayIndex (
    const std::string& text, const std::string& name, const size_t declarationEnd,
    const std::unordered_map<std::string, std::string>& macros
) {
    const Regex use (R"(\b)" + name + R"(\b)");
    std::unordered_map<std::string, Regex> loops;
    int highest = -1;

    for (auto it = RegexIterator (text.cbegin (), text.cend (), use); it != RegexIterator (); ++it) {
	const auto position = static_cast<size_t> (it->position (0));

	if (position < declarationEnd) {
	    continue;
	}

	size_t cursor = position + name.size ();

	while (cursor < text.size () && std::isspace (static_cast<unsigned char> (text[cursor]))) {
	    cursor++;
	}

	if (cursor >= text.size () || text[cursor] != '[') {
	    return std::nullopt;
	}

	const size_t close = text.find (']', cursor);

	if (close == std::string::npos) {
	    return std::nullopt;
	}

	const std::string index = text.substr (cursor + 1, close - cursor - 1);

	if (const auto constant = ConstantExpression (index, macros).evaluate (); constant.has_value ()) {
	    highest = std::max (highest, static_cast<int> (*constant));
	    continue;
	}

	static const Regex identifier (R"(^\s*([A-Za-z_]\w*)\s*$)");
	std::smatch variable;

	if (!std::regex_match (index, variable, identifier)) {
	    return std::nullopt;
	}

	auto cached = loops.find (variable[1].str ());

	if (cached == loops.end ()) {
	    cached = loops
			 .emplace (
			     variable[1].str (),
			     Regex (
				 R"(for\s*\(\s*(?:int|uint)\s+)" + variable[1].str () + R"(\s*=\s*([^;]+);\s*)"
				 + variable[1].str () + R"(\s*(<=|<)\s*([^;]+);)"
			     )
			 )
			 .first;
	}

	const Regex& loop = cached->second;
	std::optional<std::pair<std::string, std::string>> bounds;
	std::string op;
	size_t headerEnd = 0;

	for (auto candidate
	     = RegexIterator (text.cbegin (), text.cbegin () + static_cast<std::ptrdiff_t> (position), loop);
	     candidate != RegexIterator (); ++candidate) {
	    bounds = std::make_pair ((*candidate)[1].str (), (*candidate)[3].str ());
	    op = (*candidate)[2].str ();
	    headerEnd = static_cast<size_t> (candidate->position (0) + candidate->length (0));
	}

	if (!bounds.has_value () || position > loopBodyEnd (text, headerEnd)) {
	    return std::nullopt;
	}

	const auto start = ConstantExpression (bounds->first, macros).evaluate ();
	const auto limit = ConstantExpression (bounds->second, macros).evaluate ();

	if (!start.has_value () || !limit.has_value ()) {
	    return std::nullopt;
	}

	highest = std::max (highest, static_cast<int> (*limit) - (op == "<" ? 1 : 0));
    }

    return highest;
}
}

ShaderUnit::ShaderUnit (
    const GLSLContext::UnitType type, std::string file, std::string content, const AssetLocator& assetLocator,
    const TextureMap& passTextures, const TextureMap& overrideTextures, const ComboMap& combos,
    const ComboMap& overrideCombos
) :
    m_type (type), m_file (std::move (file)), m_content (std::move (content)), m_combos (combos),
    m_overrideCombos (overrideCombos), m_passTextures (passTextures), m_overrideTextures (overrideTextures),
    m_link (nullptr), m_assetLocator (assetLocator) {
    this->preprocess ();
}

void ShaderUnit::preprocess () {
    LWE_ZONE_TEXT ("unit preprocess", this->m_file);
    this->m_preprocessed = this->m_content;

    this->preprocessIncludes ();
    this->preprocessRequires ();
    this->preprocessVariables ();

    static SourceMemo<std::string> rewritten (MEMO_BYTES);
    const std::string inputKey = sourceDigest ({ this->m_preprocessed });

    if (auto found = rewritten.find (inputKey)) {
	this->m_preprocessed = std::move (*found);
    } else {
	this->preprocessSwizzledDeclarations ();
	this->preprocessScalarSwizzles ();

	rewritten.insert (inputKey, this->m_preprocessed, this->m_preprocessed.size ());
    }

    const std::string from = "gl_FragColor";
    const std::string to = "out_FragColor";

    size_t start_pos = 0;
    while ((start_pos = this->m_preprocessed.find (from, start_pos)) != std::string::npos) {
	this->m_preprocessed.replace (start_pos, from.length (), to);
	start_pos += to.length ();
    }
}

void ShaderUnit::preprocessVariables () {
    const std::string_view source = this->m_preprocessed;
    size_t start = 0, end = 0;
    while ((end = source.find ('\n', start)) != std::string_view::npos) {
	const std::string_view line = source.substr (start, end - start);
	start = end + 1;

	const size_t comment = line.find ("// ");

	if (comment == std::string_view::npos) {
	    continue;
	}

	const size_t combo = line.find ("// [COMBO] ");
	const size_t uniform = line.find ("uniform");
	const size_t semicolon = line.find (';');

	if (combo != std::string_view::npos) {
	    this->parseComboConfiguration (std::string (line.substr (combo + strlen ("// [COMBO] "))), 0);
	} else if (
	    uniform != std::string_view::npos && uniform + strlen ("uniform") < line.size ()
	    && (line[uniform + strlen ("uniform")] == ' ' || line[uniform + strlen ("uniform")] == '\t')
	    && semicolon != std::string_view::npos && uniform < semicolon &&
	    // semicolon before the comment: a trailing comment, not a commented-out line (block comments aside)
	    semicolon < comment
	) {
	    // uniforms with trailing comments never have a value assigned, which is what lets this find type/name; the
	    // declaration may be padded with several spaces or tabs (dqss2's "uniform vec3  u_sunColor;")
	    constexpr std::string_view blanks = " \t";
	    const size_t nameEnd = line.find_last_not_of (blanks, semicolon - 1);
	    const size_t nameStart = nameEnd == std::string_view::npos ? nameEnd : line.find_last_of (blanks, nameEnd);
	    const size_t typeEnd
		= nameStart == std::string_view::npos ? nameStart : line.find_last_not_of (blanks, nameStart);
	    const size_t typeStart = typeEnd == std::string_view::npos ? typeEnd : line.find_last_of (blanks, typeEnd);

	    if (typeStart != std::string_view::npos) {
		this->parseParameterConfiguration (
		    std::string (line.substr (typeStart + 1, typeEnd - typeStart)),
		    std::string (line.substr (nameStart + 1, nameEnd - nameStart)),
		    std::string (line.substr (comment + 2))
		);
	    }
	}
    }
}

void ShaderUnit::preprocessIncludes () {
    // #include lines are replaced by shaders/<name> in place, each file once per unit, else an empty
    // line; WE's translator then hoists every attribute/varying/uniform so included code sees later
    // declarations. Here unconditional declarations move to where the first include starts
    std::set<std::string> included;
    std::string out;
    std::string hoisted;
    size_t firstInclude = std::string::npos;
    int depth = 0;
    const std::string& source = this->m_preprocessed;
    size_t start = 0;

    while (start < source.size ()) {
	size_t end = source.find ('\n', start);
	if (end == std::string::npos) {
	    end = source.size ();
	}

	const std::string_view line = std::string_view (source).substr (start, end - start);
	const size_t first = line.find_first_not_of (" \t");
	const std::string_view trimmed = first == std::string_view::npos ? std::string_view () : line.substr (first);

	if (trimmed.starts_with ("#if")) {
	    depth++;
	} else if (trimmed.starts_with ("#endif")) {
	    depth = std::max (depth - 1, 0);
	}

	if (line.starts_with ("#include")) {
	    if (firstInclude == std::string::npos) {
		firstInclude = out.size ();
	    }

	    out += this->expandIncludes (std::string (line), included);
	} else if (
	    firstInclude != std::string::npos && depth == 0
	    && (trimmed.starts_with ("uniform ") || trimmed.starts_with ("varying ")
		|| trimmed.starts_with ("attribute "))
	) {
	    hoisted += line;
	    hoisted += '\n';
	    out += '\n';
	} else {
	    out += line;
	    out += '\n';
	}

	start = end + 1;
    }

    if (!hoisted.empty ()) {
	out.insert (firstInclude, hoisted);
    }

    this->m_preprocessed = out;
}

std::string ShaderUnit::expandIncludes (const std::string& source, std::set<std::string>& included) const {
    std::string out;
    size_t start = 0;

    while (start < source.size ()) {
	size_t end = source.find ('\n', start);
	if (end == std::string::npos) {
	    end = source.size ();
	}

	if (source.compare (start, 8, "#include") != 0) {
	    out.append (source, start, end - start + (end < source.size () ? 1 : 0));
	    start = end + 1;
	    continue;
	}

	const auto filename = includeFilename (source, start);

	if (!filename.has_value ()) {
	    sLog.error ("Malformed #include directive in shader ", this->m_file);
	} else if (included.insert (*filename).second) {
	    try {
		out += this->expandIncludes (
		    morphLayoutCompatibility (lightSamplerFallback (
			softBlendDepthCompatibility (*filename, this->m_assetLocator.includeShader (*filename))
		    )),
		    included
		);
	    } catch (AssetLoadException&) {
		sLog.error ("Shader include ", *filename, " of ", this->m_file, " was not found");
	    }
	}

	out += '\n';
	start = end + 1;
    }

    return out;
}

void ShaderUnit::preprocessRequires () {
    size_t start = 0, end = 0;

    while ((start = this->m_preprocessed.find ("#require", end)) != std::string::npos) {
	const size_t lineEnd = this->m_preprocessed.find_first_of ('\n', start);

	const size_t nameStart = start + std::string ("#require ").length ();

	if (nameStart >= lineEnd) {
	    sLog.error ("Malformed #require directive (no module name) in shader ", this->m_file);
	    end = lineEnd;
	    continue;
	}

	std::string moduleName = this->m_preprocessed.substr (nameStart, lineEnd - nameStart);

	while (!moduleName.empty () && (moduleName.back () == ' ' || moduleName.back () == '\r')) {
	    moduleName.pop_back ();
	}

	if (moduleName.empty ()) {
	    sLog.error ("Malformed #require directive (empty module name) in shader ", this->m_file);
	    end = lineEnd;
	    continue;
	}

	sLog.debug ("Resolving require module: ", moduleName, " in shader ", this->m_file);

	std::string moduleCode = this->resolveRequireModule (moduleName);

	this->m_preprocessed = this->m_preprocessed.replace (start, 2, "//");

	if (!moduleCode.empty ()) {
	    this->m_preprocessed.insert (start, moduleCode);
	    end = start + moduleCode.length ();
	} else {
	    end = lineEnd;
	}
    }
}

std::string ShaderUnit::resolveRequireModule (const std::string& moduleName) const {
    if (moduleName == "LightingV1") {
	return this->generateLightingV1 ();
    }

    sLog.error ("Unknown #require module: ", moduleName, " in shader ", this->m_file);
    return "";
}

namespace {
// WE 2.9.3 changed these three in common_pbr_2.h (clustered lights, PCSS); the loop below is 2.8.42's, so it carries
// 2.8.42's versions under its own names and works with either header. Without PCSS the 2.9 loop differs only where
// SHADOW_CASCADE_LAST_FADE_FRACTION (a 2.9 header macro) switches in its rules: point shadow faces scaled by
// 1 / tan(fov / 2) and the last directional cascade fading out at its edge
const char* kLightingV1Helpers = R"(
#ifdef SHADOW_ATLAS_SAMPLER
float LweShadowAtlasSampleV1(vec3 coords)
{
#if LIGHTS_SHADOW_MAPPING_QUALITY == 1
	return texSample2DCompare(SHADOW_ATLAS_SAMPLER, coords.xy, coords.z).r;
#else
	vec2 offsets = SHADOW_ATLAS_TEXEL.xy;
	vec2 roundOffset = offsets * CAST2(0.81616);
	offsets *= CAST2(1.02323);
	return (
			texSample2DCompare(SHADOW_ATLAS_SAMPLER, coords.xy - roundOffset, coords.z).r +
			texSample2DCompare(SHADOW_ATLAS_SAMPLER, coords.xy + vec2(0, -offsets.y), coords.z).r +
			texSample2DCompare(SHADOW_ATLAS_SAMPLER, coords.xy + vec2(roundOffset.x, -roundOffset.y), coords.z).r +
			texSample2DCompare(SHADOW_ATLAS_SAMPLER, coords.xy + vec2(-offsets.x, 0), coords.z).r +
			texSample2DCompare(SHADOW_ATLAS_SAMPLER, coords.xy, coords.z).r +
			texSample2DCompare(SHADOW_ATLAS_SAMPLER, coords.xy + vec2(offsets.x, 0), coords.z).r +
			texSample2DCompare(SHADOW_ATLAS_SAMPLER, coords.xy + vec2(-roundOffset.x, roundOffset.y), coords.z).r +
			texSample2DCompare(SHADOW_ATLAS_SAMPLER, coords.xy + vec2(0, offsets.y), coords.z).r +
			texSample2DCompare(SHADOW_ATLAS_SAMPLER, coords.xy + roundOffset, coords.z).r
			)
			/ 9.0;
#endif
}

float LweShadowMappingV1(vec3 projectedCoords, vec4 atlasTransform)
{
	projectedCoords.xy *= atlasTransform.zw;
	projectedCoords.xy += atlasTransform.xy;
	return LweShadowAtlasSampleV1(projectedCoords);
}

float LwePointShadowMappingV1(vec4 shadowMapCoords)
{
	return LweShadowAtlasSampleV1(shadowMapCoords.xyz);
}
#endif

vec4 LweProjectedCoordsPointV1(vec3 worldPos, vec3 lightOrigin, vec4 projectionInfo, vec4 atlasTransform)
{
	vec3 lightDelta = worldPos - lightOrigin;
	vec3 lightDeltaAbs = abs(lightDelta);
	vec2 viewportScale = vec2(0.5, 0.3333);

#ifdef SHADOW_CASCADE_LAST_FADE_FRACTION
#if LIGHTS_SHADOW_MAPPING_QUALITY == 2 || LIGHTS_SHADOW_MAPPING_QUALITY == 1
	vec2 viewportPointCompensation = vec2(0.5, -0.5) / tan(radians(47.0));
#elif LIGHTS_SHADOW_MAPPING_QUALITY == 3
	vec2 viewportPointCompensation = vec2(0.5, -0.5) / tan(radians(46.0));
#else
	vec2 viewportPointCompensation = vec2(0.5, -0.5) / tan(radians(45.6));
#endif
#elif LIGHTS_SHADOW_MAPPING_QUALITY == 2 || LIGHTS_SHADOW_MAPPING_QUALITY == 1
	vec2 viewportPointCompensation = vec2(0.47, -0.47);
#elif LIGHTS_SHADOW_MAPPING_QUALITY == 3
	vec2 viewportPointCompensation = vec2(0.48, -0.48);
#else
	vec2 viewportPointCompensation = vec2(0.49, -0.49);
#endif
)"
#include "WallpaperEngine/Render/Shaders/PointShadowProjection.inc"
				 R"()";

std::string lightIndexConstant (const char* name, const int value) {
    return std::string ("\tconst uint ") + name + " = " + std::to_string (value) + "u;\n";
}

void declareLightUniforms (std::string& out, const LightCounts& lights) {
    const int features = lights.features ();

    if (lights.points) {
	declareUniformArray (out, "vec4", "g_LPoint_Color", lights.points);
	declareUniformArray (out, "vec4", "g_LPoint_Origin", lights.points);
    }
    if (lights.spots) {
	declareUniformArray (out, "vec4", "g_LSpot_Color", lights.spots);
	declareUniformArray (out, "vec4", "g_LSpot_Origin", lights.spots);
	declareUniformArray (out, "vec4", "g_LSpot_Direction", lights.spots);
	declareUniformArray (out, "vec4", "g_LSpot_Exponent", lights.spots);
    }
    if (lights.tubes) {
	declareUniformArray (out, "vec4", "g_LTube_Color", lights.tubes);
	declareUniformArray (out, "vec4", "g_LTube_OriginA", lights.tubes);
	declareUniformArray (out, "vec4", "g_LTube_OriginB", lights.tubes);
    }
    if (lights.directionals) {
	declareUniformArray (out, "vec4", "g_LDirectional_Color", lights.directionals);
	declareUniformArray (out, "vec4", "g_LDirectional_Direction", lights.directionals);
    }
    if (features) {
	declareUniformArray (out, "mat4", "g_LFeature_ShadowProjection", features);
	declareUniformArray (out, "vec4", "g_LFeature_ShadowProjectionTransform", features);
    }
    if (lights.pointShadows) {
	declareUniformArray (out, "vec4", "g_LFeature_ShadowPointProjection", lights.pointShadows);
	declareUniformArray (out, "vec4", "g_LFeature_ShadowPointProjectionTransform", lights.pointShadows);
    }
}

void addPointLights (std::string& out, const LightCounts& lights) {
    int light = 0;

    for (; light < lights.pointShadows; light++) {
	out += "{\n" + lightIndexConstant ("i", light);
	out += "\tvec3 lightDelta = g_LPoint_Origin[i].xyz - worldPos;\n"
	       "\tvec4 projectedCoords = LweProjectedCoordsPointV1(worldPos, g_LPoint_Origin[i].xyz, "
	       "g_LFeature_ShadowPointProjection[i], g_LFeature_ShadowPointProjectionTransform[i]);\n"
	       "\tfloat shadowFactor = LwePointShadowMappingV1(projectedCoords);\n"
	       "\tlight += ComputePBRLightShadow(normal, lightDelta, viewVector, color, g_LPoint_Color[i].rgb, "
	       "g_LPoint_Color[i].w, g_LPoint_Origin[i].w, specularTint, ambient, roughness, metallic, "
	       "shadowFactor);\n"
	       "}\n";
    }
    for (; light < lights.points; light++) {
	out += "{\n" + lightIndexConstant ("i", light);
	out += "\tvec3 lightDelta = g_LPoint_Origin[i].xyz - worldPos;\n"
	       "\tlight += ComputePBRLightShadow(normal, lightDelta, viewVector, color, g_LPoint_Color[i].rgb, "
	       "g_LPoint_Color[i].w, g_LPoint_Origin[i].w, specularTint, ambient, roughness, metallic, 1.0);\n"
	       "}\n";
    }
}

// spots: shadow and cookie, cookie, shadow, plain, one running index
void addSpotLights (std::string& out, const LightCounts& lights) {
    const std::string spotCookieSample = "\tvec3 projectedCoords = CalculateProjectedCoords(worldPos, "
					 "g_LFeature_ShadowProjection[i]);\n";
    const std::string spotShadowSample = "\tfloat shadowFactor = LweShadowMappingV1(projectedCoords, "
					 "g_LFeature_ShadowProjectionTransform[i]);\n";
    const std::string spotCone
	= "\tfloat spotCookie = -dot(normalize(lightDelta), g_LSpot_Direction[i].xyz);\n"
	  "\tspotCookie = smoothstep(g_LSpot_Direction[i].w, g_LSpot_Origin[i].w, spotCookie);\n";
    const auto spotLight = [] (const char* scale, const char* shadow) {
	return std::string (
		   "\tlight += ComputePBRLightShadow(normal, lightDelta, viewVector, color, g_LSpot_Color[i].rgb * "
	       )
	    + scale + ", g_LSpot_Color[i].w, g_LSpot_Exponent[i].x, specularTint, ambient, roughness, metallic, "
	    + shadow + ");\n";
    };
    const std::string spotDelta = "\tvec3 lightDelta = g_LSpot_Origin[i].xyz - worldPos;\n";
    const std::string cookieSample = "\tvec3 colorCookie = texSample2D(COOKIE_SAMPLER, projectedCoords.xy).rgb;\n";
    int spot = 0;

    for (int n = 0; n < lights.spotShadowCookies; n++, spot++) {
	out += "{\n" + lightIndexConstant ("i", spot) + spotDelta + spotCookieSample + spotShadowSample + cookieSample
	    + spotLight ("colorCookie", "shadowFactor") + "}\n";
    }
    for (int n = 0; n < lights.spotCookies; n++, spot++) {
	out += "{\n" + lightIndexConstant ("i", spot) + spotDelta + spotCookieSample + cookieSample
	    + spotLight ("colorCookie", "1.0") + "}\n";
    }
    for (int n = 0; n < lights.spotShadows; n++, spot++) {
	out += "{\n" + lightIndexConstant ("i", spot) + spotDelta + spotCone + spotCookieSample + spotShadowSample
	    + spotLight ("spotCookie", "shadowFactor") + "}\n";
    }
    for (; spot < lights.spots; spot++) {
	out += "{\n" + lightIndexConstant ("i", spot) + spotDelta + spotCone + spotLight ("spotCookie", "1.0") + "}\n";
    }
}

void addTubeLights (std::string& out, const LightCounts& lights) {
    for (int tube = 0; tube < lights.tubes; tube++) {
	out += "{\n" + lightIndexConstant ("i", tube);
	out += "\tvec3 lightDelta = PointSegmentDelta(worldPos, g_LTube_OriginA[i].xyz, g_LTube_OriginB[i].xyz);\n"
	       "\tlight += ComputePBRLightShadow(normal, lightDelta, viewVector, color, g_LTube_Color[i].rgb, "
	       "g_LTube_Color[i].w, g_LTube_OriginA[i].w, specularTint, ambient, roughness, metallic, 1.0);\n"
	       "}\n";
    }
}

// shadowed directional lights read three cascades starting after the spots' shadow/cookie matrices; WE moves that
// start by one per light, not three
void addDirectionalLights (std::string& out, const LightCounts& lights) {
    int cascade = lights.spotShadowCookies + lights.spotCookies + lights.spotShadows;
    int directional = 0;

    for (; directional < lights.directionalShadows; directional++, cascade++) {
	out += "{\n" + lightIndexConstant ("i", directional) + lightIndexConstant ("p1", cascade)
	    + lightIndexConstant ("p2", cascade + 1) + lightIndexConstant ("p3", cascade + 2);
	out += "\tvec4 projectedCoords1 = CalculateProjectedCoordsCascades(worldPos, "
	       "g_LFeature_ShadowProjection[p1]);\n"
	       "\tvec4 projectedCoords2 = CalculateProjectedCoordsCascades(worldPos, "
	       "g_LFeature_ShadowProjection[p2]);\n"
	       "\tvec4 projectedCoords3 = CalculateProjectedCoordsCascades(worldPos, "
	       "g_LFeature_ShadowProjection[p3]);\n"
	       "\tprojectedCoords1.xyz = mix(projectedCoords1.xyz, projectedCoords2.xyz, projectedCoords1.w);\n"
	       "\tprojectedCoords1.xyz = mix(projectedCoords1.xyz, projectedCoords3.xyz, projectedCoords2.w);\n"
	       "\tvec4 uvTransforms = mix(g_LFeature_ShadowProjectionTransform[p1], "
	       "g_LFeature_ShadowProjectionTransform[p2], projectedCoords1.w);\n"
	       "\tuvTransforms = mix(uvTransforms, g_LFeature_ShadowProjectionTransform[p3], projectedCoords2.w);\n"
	       "\tfloat shadowFactor = max(projectedCoords3.w, LweShadowMappingV1(projectedCoords1.xyz, "
	       "uvTransforms));\n"
	       "#ifdef SHADOW_CASCADE_LAST_FADE_FRACTION\n"
	       "\tshadowFactor = mix(shadowFactor, 1.0, projectedCoords2.w * "
	       "CalculateLastShadowCascadeFade(projectedCoords3.xy));\n"
	       "#endif\n"
	       "\tlight += ComputePBRLightShadowInfinite(normal, g_LDirectional_Direction[i].xyz, viewVector, color, "
	       "g_LDirectional_Color[i].rgb, specularTint, ambient, roughness, metallic, shadowFactor);\n"
	       "}\n";
    }
    for (; directional < lights.directionals; directional++) {
	out += "{\n" + lightIndexConstant ("i", directional);
	out += "\tlight += ComputePBRLightShadowInfinite(normal, g_LDirectional_Direction[i].xyz, viewVector, color, "
	       "g_LDirectional_Color[i].rgb, specularTint, ambient, roughness, metallic, 1.0);\n"
	       "}\n";
    }
}
}

std::string ShaderUnit::generateLightingV1 () const {
    // from the pass's LIGHTS_* defines. WE emits nothing when the
    // pass's LIGHTING combo is 0; its default is only parsed after the requires, so the preprocessor decides that here
    const auto count = [this] (const std::string& name) {
	for (const ComboMap* combos : { &this->m_overrideCombos, &this->m_combos }) {
	    if (const auto it = combos->find (name); it != combos->end ()) {
		return std::max (it->second, 0);
	    }
	}
	return 0;
    };
    // WE 2.9's own loop when the assets carry its common_pbr_2.h, CPass sets the marker
    if (count ("LWE_CLUSTERED_LIGHTING") > 0) {
	// the marker carries the scene's array length (1 = the old fixed 32)
	const int lights = count ("LWE_CLUSTERED_LIGHTING");
	const ClusteredLightingCombos combos {
	    .lights = lights > 1 ? lights : kClusterLightStep,
	    .directionals = count ("LIGHTS_DIRECTIONAL"),
	    .directionalShadows = count ("LIGHTS_DIRECTIONAL_SHADOW"),
	    .shadows = count ("LIGHTS_SHADOW_MAPPING_QUALITY") > 0,
	    .puppetDepth = count ("PUPPET_VIRTUAL_DEPTH") > 0,
	};

	return "// begin of generated module LightingV1\n#if LIGHTING\n" + clusteredLightingModule (combos)
	    + "#endif\n// end of generated module LightingV1\n";
    }

    LightCounts lights;

    lights.points = count ("LIGHTS_POINT");
    lights.spots = count ("LIGHTS_SPOT");
    lights.tubes = count ("LIGHTS_TUBE");
    lights.directionals = count ("LIGHTS_DIRECTIONAL");
    lights.spotShadowCookies = count ("LIGHTS_SPOT_SHADOW_COOKIE");
    lights.spotShadows = count ("LIGHTS_SPOT_SHADOW");
    lights.spotCookies = count ("LIGHTS_SPOT_COOKIE");
    lights.directionalShadows = count ("LIGHTS_DIRECTIONAL_SHADOW");
    lights.pointShadows = count ("LIGHTS_POINT_SHADOW");

    std::string out = "// begin of generated module LightingV1\n#if LIGHTING\n";

    declareLightUniforms (out, lights);

    if (lights.pointShadows || lights.spotShadows || lights.spotShadowCookies || lights.directionalShadows) {
	out += kLightingV1Helpers;
    }

    out += "vec3 PerformLighting_V1(vec3 worldPos, vec3 color, vec3 normal, vec3 viewVector, vec3 specularTint, vec3 "
	   "ambient, float roughness, float metallic)\n{\n\tvec3 light = CAST3(0.0);\n";

    addPointLights (out, lights);
    addSpotLights (out, lights);
    addTubeLights (out, lights);
    addDirectionalLights (out, lights);

    out += "\treturn light;\n}\n#endif\n// end of generated module LightingV1\n";
    return out;
}

void ShaderUnit::preprocessSwizzledDeclarations () {
    static const Regex swizzledDecl (
	R"(\b(varying|uniform|attribute)(\s+[A-Za-z0-9_]+\s+[A-Za-z_][A-Za-z0-9_]*)\.[xyzwrgba]+(\s*;))"
    );

    const std::string original = this->m_preprocessed;
    this->m_preprocessed = std::regex_replace (this->m_preprocessed, swizzledDecl, "$1$2$3");

    if (this->m_preprocessed != original) {
	sLog.out ("Dropped swizzle from declaration name in shader ", this->m_file);
    }
}

void ShaderUnit::preprocessScalarSwizzles () {
    // genericropeparticle's non geometry shader TRAILSCROLLALPHA + TRAILFADESIZE branch writes sizeStart.w on a
    // float, WE never compiles that branch (it draws ropes with a geometry shader) and GLSL rejects it. A single
    // component swizzle of a variable that is only ever declared as float is the variable itself
    static const Regex declaration (
	R"(\b(float|int|bool|u?int|[biu]?vec[234]|mat[234](?:x[234])?)\s+([A-Za-z_][A-Za-z0-9_]*)\b)"
    );

    std::set<std::string> scalars;
    std::set<std::string> others;
    for (auto it = RegexIterator (this->m_preprocessed.begin (), this->m_preprocessed.end (), declaration);
	 it != RegexIterator (); ++it) {
	((*it)[1] == "float" ? scalars : others).insert ((*it)[2]);
    }

    for (const auto& name : scalars) {
	// regex is slow, most names never have a dot after them
	if (others.contains (name) || this->m_preprocessed.find (name + ".") == std::string::npos) {
	    continue;
	}

	const Regex swizzle ("\\b" + name + "\\.[xyzwrgba](?![A-Za-z0-9_])");
	this->m_preprocessed = std::regex_replace (this->m_preprocessed, swizzle, name);

	// scalar .xx/.xxx/.xxxx (or .rr...) replication, e.g. 3035844290 bokeh_blur
	for (const char* width : { "4", "3", "2" }) {
	    const Regex replicate ("\\b" + name + "\\.(?:[x]{" + width + "}|[r]{" + width + "})(?![A-Za-z0-9_])");
	    this->m_preprocessed
		= std::regex_replace (this->m_preprocessed, replicate, std::string ("vec") + width + " (" + name + ")");
	}
    }
}

namespace {
using VectorWidths = std::unordered_map<std::string, int>;

// the width of every vecN name the shader declares, 0 for a name declared with more than one width
VectorWidths declaredVectorWidths (const std::string& source) {
    static const Regex vectorDecl (R"(\b(vec[234])\s+([A-Za-z_][A-Za-z0-9_]*)\b)");

    VectorWidths widths;

    for (auto it = RegexIterator (source.cbegin (), source.cend (), vectorDecl); it != RegexIterator (); ++it) {
	const int width = (*it)[1].str ().back () - '0';
	const std::string name = (*it)[2].str ();
	const auto found = widths.find (name);

	if (found == widths.end ()) {
	    widths.emplace (name, width);
	} else if (found->second != width) {
	    found->second = 0;
	}
    }

    return widths;
}

// whether the ( at index is a plain grouping paren: not a call, and not swizzled or indexed afterwards
bool isGroupingParen (const std::string& expr, size_t i) {
    size_t prev = i;
    while (prev > 0 && std::isspace (static_cast<unsigned char> (expr[prev - 1]))) {
	prev--;
    }
    if (prev > 0 && isWordChar (expr[prev - 1])) {
	return false;
    }

    int nested = 0;
    size_t close = i;
    for (; close < expr.size (); close++) {
	if (expr[close] == '(' || expr[close] == '[') {
	    nested++;
	} else if ((expr[close] == ')' || expr[close] == ']') && --nested == 0) {
	    break;
	}
    }
    size_t next = close + 1;
    while (next < expr.size () && std::isspace (static_cast<unsigned char> (expr[next]))) {
	next++;
    }

    return !(close >= expr.size () || (next < expr.size () && (expr[next] == '.' || expr[next] == '[')));
}

// HLSL truncates a wider operand anywhere the result narrows, so plain grouping parens are
// looked through too: "vec2 uv = (v4 * res.xy) / 4" -> "(v4.xy * res.xy) / 4". call arguments,
// indices and groups that get swizzled or indexed afterwards keep their operands as they are
std::string truncateOperands (const std::string& expr, int targetWidth, const VectorWidths& widths, bool& changed) {
    static const char* swizzles[] = { "", "", ".xy", ".xyz" };

    std::vector<bool> groups;
    int blocked = 0;
    std::string fixed;

    for (size_t i = 0; i < expr.size ();) {
	const char c = expr[i];

	if (c == '(' || c == '[') {
	    const bool grouping = c == '(' && isGroupingParen (expr, i);

	    groups.push_back (grouping);
	    blocked += grouping ? 0 : 1;
	} else if ((c == ')' || c == ']') && !groups.empty ()) {
	    blocked -= groups.back () ? 0 : 1;
	    groups.pop_back ();
	}

	if (!(std::isalpha (static_cast<unsigned char> (c)) || c == '_')) {
	    fixed += c;
	    i++;
	    continue;
	}

	size_t end = i;
	while (end < expr.size () && isWordChar (expr[end])) {
	    end++;
	}

	const std::string ident = expr.substr (i, end - i);
	fixed += ident;

	size_t before = i;
	while (before > 0 && std::isspace (static_cast<unsigned char> (expr[before - 1]))) {
	    before--;
	}
	size_t after = end;
	while (after < expr.size () && std::isspace (static_cast<unsigned char> (expr[after]))) {
	    after++;
	}

	const bool member = before > 0 && expr[before - 1] == '.';
	const bool accessed = after < expr.size () && (expr[after] == '.' || expr[after] == '(' || expr[after] == '[');
	const auto found = widths.find (ident);

	if (blocked == 0 && !member && !accessed && found != widths.end () && found->second > targetWidth) {
	    fixed += swizzles[targetWidth];
	    changed = true;
	}

	i = end;
    }

    return fixed;
}

// "vec2 a = <expression>;" with the expression's wider operands cut to the declared width
std::string truncateNarrowAssignments (const std::string& source, const VectorWidths& widths, bool& changed) {
    static const Regex narrowAssign (R"(\b(vec[23])\s+[A-Za-z_][A-Za-z0-9_]*\s*=\s*([^;{}]+);)");

    std::string result;
    size_t last = 0;

    for (auto it = RegexIterator (source.cbegin (), source.cend (), narrowAssign); it != RegexIterator (); ++it) {
	const size_t exprStart = it->position (2);

	result.append (source, last, exprStart - last);
	result += truncateOperands ((*it)[2].str (), (*it)[1].str ().back () - '0', widths, changed);
	last = exprStart + it->length (2);
    }

    result.append (source, last, std::string::npos);

    return result;
}

// the coordinates of a 2D sample are a float2 in HLSL, "texSample2D(s, uv.xy - (k * v4))" truncates v4: the text
// from after the first comma of the call to the second one (or the closing paren)
bool sampleCoordinateRange (const std::string& text, size_t open, size_t& argStart, size_t& argEnd) {
    argStart = std::string::npos;
    argEnd = std::string::npos;
    int nested = 0;

    for (size_t i = open; i < text.size (); i++) {
	const char c = text[i];

	if (c == '(' || c == '[') {
	    nested++;
	} else if (c == ')' || c == ']') {
	    if (--nested == 0) {
		if (argStart != std::string::npos && argEnd == std::string::npos) {
		    argEnd = i;
		}
		break;
	    }
	} else if (c == ',' && nested == 1) {
	    if (argStart == std::string::npos) {
		argStart = i + 1;
	    } else if (argEnd == std::string::npos) {
		argEnd = i;
	    }
	} else if (c == ';' || c == '{' || c == '}') {
	    break;
	}
    }

    return argStart != std::string::npos && argEnd != std::string::npos;
}

std::string truncateSampleCoordinates (const std::string& result, const VectorWidths& widths, bool& changed) {
    static const Regex sampleCall (R"(\btexSample2D(?:Lod)?\s*\()");

    std::string sampled;
    size_t last = 0;

    for (auto it = RegexIterator (result.cbegin (), result.cend (), sampleCall); it != RegexIterator (); ++it) {
	const size_t open = it->position () + it->length () - 1;
	size_t argStart;
	size_t argEnd;

	if (!sampleCoordinateRange (result, open, argStart, argEnd) || argStart < last) {
	    continue;
	}

	sampled.append (result, last, argStart - last);
	sampled += truncateOperands (result.substr (argStart, argEnd - argStart), 2, widths, changed);
	last = argEnd;
    }

    sampled.append (result, last, std::string::npos);

    return sampled;
}
}

std::string ShaderUnit::applyVectorTruncationCompatibility (std::string source) const {
    const VectorWidths widths = declaredVectorWidths (source);
    bool changed = false;

    const std::string assigned = truncateNarrowAssignments (source, widths, changed);
    const std::string sampled = truncateSampleCoordinates (assigned, widths, changed);

    if (!changed) {
	return source;
    }

    sLog.out ("Applied vector truncation compatibility in shader ", this->m_file);

    return sampled;
}

namespace {
bool isMacroLikeName (const std::string& name) {
    return name.size () > 1
	&& std::ranges::all_of (name, [] (unsigned char c) { return std::isupper (c) || std::isdigit (c) || c == '_'; })
	&& std::ranges::any_of (name, [] (unsigned char c) { return std::isupper (c); });
}
}

std::string ShaderUnit::applyFloatConditionCompatibility (std::string source) const {
    static const Regex ternaryCond (R"(\b([A-Za-z_][A-Za-z0-9_]*)\s*\?)");
    static const Regex ifCond (R"(\bif\s*\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*\))");

    const auto types = declaredTypes (source);

    // nothing for a name no scalar or vector declaration names, else whether every such declaration is a float
    const auto onlyFloat = [&types] (const std::string& name) -> std::optional<bool> {
	const auto found = types.find (name);

	if (found == types.end ()) {
	    return std::nullopt;
	}

	std::optional<bool> result;

	for (const auto& type : found->second) {
	    if (type == "float" || type == "int" || type == "bool" || type.starts_with ("vec")
		|| type.starts_with ("mat")) {
		result = result.value_or (true) && type == "float";
	    }
	}

	return result;
    };

    size_t count = 0;

    const auto rewrite = [&] (const Regex& pattern, const bool ternary) {
	count += rewriteMatches (source, pattern, [&] (const auto& match) -> std::optional<Edit> {
	    const std::string name = match[1].str ();
	    const auto isFloat = onlyFloat (name);
	    // a combo or macro (SHOUTING_CASE, never declared here) that expands to a number is a condition in HLSL
	    const bool macro = !isFloat.has_value () && isMacroLikeName (name);

	    if (!macro && !isFloat.value_or (false)) {
		return std::nullopt;
	    }

	    const auto nameStart = static_cast<size_t> (match.position (1));

	    // WE's own #if evaluator reads `bool (` as an unknown name and stops there, a condition of a directive or a
	    // macro body has to stay as written
	    const size_t lineStart = source.rfind ('\n', nameStart) + 1;
	    const size_t firstOnLine = source.find_first_not_of (" \t", lineStart);

	    if (firstOnLine != std::string::npos && source[firstOnLine] == '#') {
		return std::nullopt;
	    }

	    if (ternary) {
		size_t before = nameStart;
		while (before > 0 && std::isspace (static_cast<unsigned char> (source[before - 1]))) {
		    before--;
		}
		if (before == 0) {
		    return std::nullopt;
		}

		// only where the float is the whole condition (or a whole && / || operand), not e.g. `x == f ? ..`
		const char prev = source[before - 1];
		const char beforePrev = before > 1 ? source[before - 2] : ' ';
		const bool assignment = prev == '=' && std::string ("=!<>").find (beforePrev) == std::string::npos;

		if (!assignment && prev != '(' && prev != ',' && prev != '&' && prev != '|') {
		    return std::nullopt;
		}
	    }

	    return Edit { nameStart, nameStart + name.size (), macro ? "bool(" + name + ")" : "(" + name + " != 0.0)" };
	});
    };

    rewrite (ternaryCond, true);
    rewrite (ifCond, false);

    if (count != 0) {
	sLog.out ("Applied float condition compatibility in shader ", this->m_file);
    }

    return source;
}

std::string ShaderUnit::applyBoolArithmeticCompatibility (std::string source) const {
    static const Regex assign (R"(\b([A-Za-z_][A-Za-z0-9_]*)\s*([-+*/]?=)\s*([A-Za-z_][A-Za-z0-9_]*)\s*;)");

    const auto types = declaredTypes (source);

    const auto only = [] (const std::set<std::string>& set, std::initializer_list<const char*> allowed) {
	return std::ranges::all_of (set, [&allowed] (const std::string& type) {
	    return std::ranges::any_of (allowed, [&type] (const char* a) { return type == a; });
	});
    };

    const size_t count = rewriteMatches (source, assign, [&] (const auto& match) -> std::optional<Edit> {
	const auto target = types.find (match[1].str ());
	const auto value = types.find (match[3].str ());

	if (target == types.end () || value == types.end () || value->second != std::set<std::string> { "bool" }
	    || !only (target->second, { "int", "uint", "float" })) {
	    return std::nullopt;
	}

	const std::string cast = target->second == std::set<std::string> { "uint" } ? "uint" : "int";
	const auto start = static_cast<size_t> (match.position (3));

	return Edit { start, start + static_cast<size_t> (match.length (3)), cast + "(" + match[3].str () + ")" };
    });

    if (count != 0) {
	sLog.out ("Applied bool arithmetic compatibility in shader ", this->m_file);
    }

    return source;
}

std::string ShaderUnit::applyLinkedVaryingCompatibility (std::string source) const {
    if (this->m_type != GLSLContext::UnitType_Vertex || this->m_link == nullptr) {
	return source;
    }

    Regex fragmentVec4Varying (R"(\bvarying\s+vec4\s+([A-Za-z_][A-Za-z0-9_]*)\s*;)");
    std::smatch varyingMatch;
    std::string linked = this->m_link->m_preprocessed;
    size_t linkedOffset = 0;

    while (std::regex_search (
	linked.cbegin () + static_cast<long> (linkedOffset), linked.cend (), varyingMatch, fragmentVec4Varying
    )) {
	const std::string name = varyingMatch[1].str ();
	linkedOffset += varyingMatch.position () + varyingMatch.length ();

	const Regex vertexVec2Decl (R"(\bvarying\s+vec2\s+)" + name + "\\s*;");
	if (!std::regex_search (source, vertexVec2Decl)) {
	    continue;
	}

	// m_preprocessed still has the #if branches: a varying declared once per branch (generic's v_TexCoord, vec4
	// with LIGHTMAP, vec2 without) already matches the fragment side in every combination
	const Regex anyVertexDecl (R"(\bvarying\s+\w+\s+)" + name + "\\s*;");
	if (std::distance (RegexIterator (source.cbegin (), source.cend (), anyVertexDecl), RegexIterator ()) != 1) {
	    continue;
	}

	source = std::regex_replace (source, vertexVec2Decl, "varying vec4 " + name + ";");

	const Regex assignment ("(^|\\n)([ \\t]*)" + name + R"(\s*=\s*([^;\n]+);)");
	std::smatch assignmentMatch;
	size_t offset = 0;
	while (std::regex_search (
	    source.cbegin () + static_cast<long> (offset), source.cend (), assignmentMatch, assignment
	)) {
	    const std::string prefix = assignmentMatch[1].str ();
	    const std::string indent = assignmentMatch[2].str ();
	    const std::string expression = assignmentMatch[3].str ();
	    const std::string replacement = prefix + indent + name + " = vec4(" + expression + ", 0.0, 1.0);";
	    const size_t position = offset + assignmentMatch.position ();
	    source.replace (position, assignmentMatch.length (), replacement);
	    offset = position + replacement.length ();
	}
    }

    return source;
}

std::string ShaderUnit::applyNarrowFragmentVaryingCompatibility (std::string source) const {
    if (this->m_type != GLSLContext::UnitType_Fragment || this->m_link == nullptr) {
	return source;
    }

    static const Regex vertexVarying (R"(\bvarying\s+vec([34])\s+([A-Za-z_][A-Za-z0-9_]*)\s*;)");
    static const char* swizzles[] = { "", "", ".xy", ".xyz" };

    if (!std::regex_search (source, mainOpenPattern ())) {
	return source;
    }

    const std::string& linked = this->m_link->m_preprocessed;
    std::string copyCode;
    std::vector<std::string> names;

    for (auto it = RegexIterator (linked.cbegin (), linked.cend (), vertexVarying); it != RegexIterator (); ++it) {
	const int vertexWidth = (*it)[1].str ()[0] - '0';
	const std::string name = (*it)[2].str ();
	const Regex anyDecl (R"(\bvarying\s+\w+\s+)" + name + "\\s*;");
	const Regex narrowDecl (R"(\bvarying\s+vec([23])\s+)" + name + "\\s*;");
	std::smatch declMatch;

	// conditionals are still in the source here, a varying declared once per #if branch
	// (the stock generic shaders) can't be told apart from a real mismatch, leave those alone
	const auto declarations = [&anyDecl] (const std::string& text) {
	    return std::distance (RegexIterator (text.cbegin (), text.cend (), anyDecl), RegexIterator ());
	};

	if (declarations (linked) != 1 || declarations (source) != 1
	    || !std::regex_search (source, declMatch, narrowDecl) || declMatch[1].str ()[0] - '0' >= vertexWidth) {
	    continue;
	}

	const int width = declMatch[1].str ()[0] - '0';
	const std::string type = "vec" + std::to_string (width);
	const std::string copy = kShadowPrefix + name;

	source = shadowVaryingWithLocal (std::move (source), name, type, "vec" + std::to_string (vertexWidth));
	copyCode += " " + copy + " = " + name + swizzles[width] + ";";
	names.push_back (name);
    }

    if (copyCode.empty ()) {
	return source;
    }

    insertAtMainStart (source, copyCode);

    sLog.out ("Applied narrow fragment varying compatibility in ", this->m_file, " for ", joinNames (names));

    return source;
}

std::string ShaderUnit::applyFragmentTexCoordCompatibility (std::string source) const {
    if (this->m_type != GLSLContext::UnitType_Fragment) {
	return source;
    }

    const Regex texCoordBeforeCast2 (R"(\bv_TexCoord\b(\s*[-+*/]\s*CAST2\s*\())");
    const Regex cast2BeforeTexCoord (R"((CAST2\s*\([^)]+\)\s*[-+*/]\s*)\bv_TexCoord\b)");

    const Regex wideTexCoordDecl (R"(\bvarying\s+vec[34]\s+v_TexCoord\s*;)");
    if (!std::regex_search (source, wideTexCoordDecl)
	|| (!std::regex_search (source, texCoordBeforeCast2) && !std::regex_search (source, cast2BeforeTexCoord))) {
	return source;
    }

    const std::string original = source;
    source = std::regex_replace (source, texCoordBeforeCast2, "v_TexCoord.xy$1");
    source = std::regex_replace (source, cast2BeforeTexCoord, "$1v_TexCoord.xy");

    if (source != original) {
	sLog.out ("Applied fragment TexCoord vec2 compatibility in ", this->m_file);
    }

    return source;
}

std::string ShaderUnit::applyFragmentVaryingShadowCompatibility (std::string source) const {
    if (this->m_type != GLSLContext::UnitType_Fragment) {
	return source;
    }

    static const Regex varyingDecl (R"(\bvarying\s+(vec[234]|float)\s+([A-Za-z_][A-Za-z0-9_]*)\s*;)");

    std::vector<std::pair<std::string, std::string>> shadowed;

    for (auto it = RegexIterator (source.cbegin (), source.cend (), varyingDecl); it != RegexIterator (); ++it) {
	const std::string type = (*it)[1].str ();
	const std::string name = (*it)[2].str ();

	// only varyings the shader writes, reads are fine as in; writes to a same-named typed local don't count
	const Regex localDecl ("\\b(?:vec[234]|float|int|bool)\\s+" + name + "\\b");
	const std::string withoutLocals = std::regex_replace (source, localDecl, " ");

	const Regex assignmentUse (
	    "(?:\\b" + name + R"(\b(?:\.[xyzwrgba]+)?\s*(?:=(?!=)|\+=|-=|\*=|/=|\+\+|--))|(?:(?:\+\+|--)\s*)" + name
	    + "\\b)"
	);
	if (!std::regex_search (withoutLocals, assignmentUse)) {
	    continue;
	}

	shadowed.emplace_back (type, name);
    }

    if (shadowed.empty ()) {
	return source;
    }

    if (!std::regex_search (source, mainOpenPattern ())) {
	return source;
    }

    // uses go through a writable global filled from the input at the top of main() (global so helper functions can
    // write it, the input keeps its name to link)
    std::string copyCode;
    for (const auto& [type, name] : shadowed) {
	const std::string copy = kShadowPrefix + name;

	source = shadowVaryingWithLocal (std::move (source), name, type, type);
	copyCode += " " + copy + " = " + name + ";";
    }

    insertAtMainStart (source, copyCode);

    std::vector<std::string> names;
    names.reserve (shadowed.size ());
    for (const auto& [type, name] : shadowed) {
	names.push_back (name);
    }
    sLog.out ("Applied fragment varying shadow compatibility in ", this->m_file, " for ", joinNames (names));

    return source;
}

std::string ShaderUnit::applyVertexVaryingInitCompatibility (std::string source) const {
    if (this->m_type != GLSLContext::UnitType_Vertex) {
	return source;
    }

    static const Regex varyingDecl (R"(\bvarying\s+(vec[234]|float)\s+([A-Za-z_][A-Za-z0-9_]*)\s*;)");
    static const Regex directive (R"(^\s*#\s*(\w+))");

    // a varying the vertex shader leaves unwritten (gradient_color.vert only writes v_TexCoord.zw under MASK) reads as
    // zero in Direct3D, GLSL leaves it undefined: the fragment shader of gradient_color sampled its mask at garbage
    // coordinates and drew a different picture each run. Every declaration gets its zero at the top of main(), under
    // the #if branches it sits in
    // (declarations in comments and in "#if 0" branches are not declarations: activeCode leaves them out)
    const std::string scan = activeCode (source);
    std::vector<std::vector<std::string>> frames;
    std::string code;
    size_t position = 0;

    while (position < scan.size ()) {
	size_t end = scan.find ('\n', position);

	if (end == std::string::npos) {
	    end = scan.size ();
	}

	const std::string line = scan.substr (position, end - position);
	position = end + 1;

	std::smatch match;

	if (std::regex_search (line, match, directive)) {
	    const std::string name = match[1].str ();

	    if (name == "if" || name == "ifdef" || name == "ifndef") {
		frames.push_back ({ line });
	    } else if ((name == "elif" || name == "else") && !frames.empty ()) {
		frames.back ().push_back (line);
	    } else if (name == "endif" && !frames.empty ()) {
		frames.pop_back ();
	    }

	    continue;
	}

	for (auto it = RegexIterator (line.cbegin (), line.cend (), varyingDecl); it != RegexIterator (); ++it) {
	    const std::string type = (*it)[1].str ();
	    const std::string name = (*it)[2].str ();

	    // a fragment that declares it with another width links as that width (audio_buffer_accumulation writes a
	    // vec2 the fragment reads as a vec3), a whole vector write would not match there
	    if (this->m_link != nullptr) {
		const Regex linkedDecl (R"(\bvarying\s+(vec[234]|float)\s+)" + name + "\\s*;");
		std::smatch linkedMatch;

		if (std::regex_search (this->m_link->m_preprocessed, linkedMatch, linkedDecl)
		    && linkedMatch[1].str () != type) {
		    continue;
		}
	    }

	    code += "\n";

	    for (const auto& frame : frames) {
		for (const auto& entry : frame) {
		    code += entry + "\n";
		}
	    }

	    code += "lweZeroVarying (" + name + ");\n";

	    for (size_t i = 0; i < frames.size (); i++) {
		code += "#endif\n";
	    }
	}
    }

    // the overloads keep the call independent of the width the varying ends up with: a vertex vec2 whose fragment side
    // is a vec3 is linked as a vec3
    static constexpr std::string_view helpers
	= "void lweZeroVarying (out float v) { v = 0.0; }\nvoid lweZeroVarying (out vec2 v) { v = vec2 (0.0); }\n"
	  "void lweZeroVarying (out vec3 v) { v = vec3 (0.0); }\nvoid lweZeroVarying (out vec4 v) { v = vec4 (0.0); "
	  "}\n";
    std::smatch mainMatch;

    if (code.empty () || !std::regex_search (source, mainMatch, mainOpenPattern ())) {
	return source;
    }

    const auto mainStart = static_cast<size_t> (mainMatch.position (0));

    insertAtMainStart (source, code);
    source.insert (mainStart, helpers);

    sLog.out ("Applied vertex varying zero initialization in ", this->m_file);

    return source;
}

namespace {
// the asset shaders the rewrites below were written against: one that stops matching means WE's assets changed
struct AssetPatch {
    std::string_view patch;
    std::string_view shader;
    GLSLContext::UnitType type;
};

constexpr AssetPatch ASSET_PATCHES[] = {
    { "puppet frame", "genericimage2", GLSLContext::UnitType_Vertex },
    { "puppet frame", "genericimage3", GLSLContext::UnitType_Vertex },
    { "puppet frame", "genericimage4", GLSLContext::UnitType_Vertex },
    { "refraction offset", "genericparticle", GLSLContext::UnitType_Fragment },
    { "refraction offset", "genericropeparticle", GLSLContext::UnitType_Fragment },
    { "tangent flip", "genericimage2", GLSLContext::UnitType_Vertex },
    { "reflection offset", "generic2", GLSLContext::UnitType_Fragment },
};
}

void ShaderUnit::noteAssetPatch (const std::string_view patch, const bool applied) const {
    if (applied) {
	return;
    }

    const auto expected = std::ranges::find_if (ASSET_PATCHES, [&] (const AssetPatch& entry) {
	return entry.patch == patch && entry.type == this->m_type && entry.shader == this->m_file;
    });

    if (expected != std::end (ASSET_PATCHES)) {
	sLog.out (
	    "The ", patch, " patch found nothing to change in shader ", this->m_file,
	    ", the file is not the one WE ships"
	);
    }
}

std::string ShaderUnit::applyHlslAttributeCompatibility (std::string source) const {
    static const Regex attribute (
	R"(([;{}]|^|\n)([ \t]*)\[\s*[A-Za-z_]\w*\s*(?:\([^()\[\]]*\))?\s*\](?=\s*(?:for|while|do|if|switch)\b))"
    );

    return replaceLogged (
	std::move (source), attribute, "$1$2", "Dropped HLSL flow control attribute(s) in ", this->m_file
    );
}

std::string ShaderUnit::applyPuppetFrameCompatibility (std::string source) const {
    // genericimage2.vert and genericimage4.vert rely on the GPU skinning branch (SKINNING) to turn their constant
    // normal and tangent; puppets are skinned on the CPU here, so the skinned frame comes in as two attributes when
    // LWE_SKINNED_FRAME is set
    if (this->m_type != GLSLContext::UnitType_Vertex) {
	return source;
    }

    struct Rule {
	const char* constant;
	const char* replacement;
    };
    static const Rule rules[] = {
	{ "vec3 normal = vec3(0, 0, 1.0);", "vec3 normal = a_LweNormal;" },
	{ "vec3 tangent = vec3(1.0, 0, 0);", "vec3 tangent = a_LweTangent;" },
	{ "vec4 tangent = vec4(1, 0, 0, 1);", "vec4 tangent = vec4(a_LweTangent, 1.0);" },
    };
    bool changed = false;

    for (const auto& rule : rules) {
	const auto at = source.find (rule.constant);

	if (at == std::string::npos) {
	    continue;
	}

	source.replace (
	    at, std::string_view (rule.constant).size (),
	    std::string ("\n#if LWE_SKINNED_FRAME\n\t") + rule.replacement + "\n#else\n\t" + rule.constant
		+ "\n#endif\n"
	);
	changed = true;
    }

    const auto main = source.find ("void main");

    this->noteAssetPatch ("puppet frame", changed);

    if (!changed || main == std::string::npos) {
	return source;
    }

    source.insert (main, "#if LWE_SKINNED_FRAME\nattribute vec3 a_LweNormal;\nattribute vec3 a_LweTangent;\n#endif\n");
    sLog.out ("Applied puppet frame compatibility in ", this->m_file);

    return source;
}

std::string ShaderUnit::applyPuppetShadowCompatibility (std::string source) const {
    // WE 2.9 genericimage4.vert lifts a lit puppet's shadow lookup by its bones' shadow heights inside its GPU skinning
    // branch; puppets are skinned on the CPU here, so the lifted height comes in per vertex when LWE_PUPPET_SHADOW is
    // set
    if (this->m_type != GLSLContext::UnitType_Vertex) {
	return source;
    }

    const auto lift = source.find ("localShadowPos.z +=");

    if (lift == std::string::npos) {
	return source;
    }

    const auto branch = source.rfind ("#if SKINNING", lift);
    const auto main = source.find ("void main");

    if (branch == std::string::npos || main == std::string::npos || main > branch) {
	return source;
    }

    source.replace (
	branch, std::string_view ("#if SKINNING").size (),
	"#if LWE_PUPPET_SHADOW\n\tlocalShadowPos.z += a_LweShadowHeight;\n\tshadowReceiverBias = "
	"length(mul(vec4(0.0, 0.0, g_LwePuppetShadowHeightScale, 0.0), M_MDL).xyz) * "
	"PUPPET_SHADOW_RECEIVER_BIAS_SCALE;\n#elif SKINNING"
    );
    source.insert (
	main,
	"#if LWE_PUPPET_SHADOW\nattribute float a_LweShadowHeight;\nuniform float "
	"g_LwePuppetShadowHeightScale;\n#endif\n"
    );

    return source;
}

std::string ShaderUnit::applyHlslRefractionOffsetCompatibility (std::string source) const {
    // genericparticle.frag and genericropeparticle.frag mirror the refraction offset in y inside "#ifndef HLSL"; live
    // WE runs the HLSL build and only matches without the mirror (tools/wecompare/probes/refract_probe.py)
    static const Regex mirror (
	R"(#[ \t]*ifndef[ \t]+HLSL[ \t]*\r?\n[ \t]*screenRefractionOffset\.y[ \t]*=[ \t]*-[ \t]*screenRefractionOffset\.y[ \t]*;[ \t]*\r?\n[ \t]*#[ \t]*endif[ \t]*\r?\n?)"
    );

    if (source.find ("screenRefractionOffset") == std::string::npos) {
	this->noteAssetPatch ("refraction offset", false);

	return source;
    }

    std::string result = std::regex_replace (source, mirror, "");
    const bool changed = result != source;

    this->noteAssetPatch ("refraction offset", changed);

    if (changed) {
	sLog.out ("Dropped the refraction offset mirror in ", this->m_file);
    }

    return result;
}

std::string ShaderUnit::applyReflectionOffsetCompatibility (std::string source) const {
    // WE keeps _rt_Reflection upside down and generic2 looks it up with y up, here both run down: the offset along the
    // normal turns around (live WE 2.9.74)
    static const Regex offset (R"((\bscreenUV\s*\+\s*normal\.xy\s*\*\s*)0\.01\b)");

    if (source.find ("_rt_Reflection") == std::string::npos) {
	this->noteAssetPatch ("reflection offset", false);

	return source;
    }

    std::string result = std::regex_replace (source, offset, "$1vec2 (0.01, -0.01)");

    this->noteAssetPatch ("reflection offset", result != source);

    return result;
}

std::string ShaderUnit::applyHlslTangentFlipCompatibility (std::string source) const {
    // genericimage2.vert mirrors v_ScreenPos, v_Tangent and v_Bitangent in y inside "#ifdef HLSL" (Direct3D screen y
    // runs down): the projection here already turns the screen position, only the tangent frame (the object's own, WE's
    // matrices) needs it, reflections of the Knight sheet (2515150033) matched live WE only with it
    // (tools/wecompare/probes/reflection_probe.py)
    static const Regex flip (R"(^[ \t]*v_(?:Bi)?[Tt]angent\.y\s*=\s*-\s*v_(?:Bi)?[Tt]angent\.y\s*;[ \t]*\r?\n?)");
    const std::string marker = "#ifdef HLSL";
    std::string result;
    size_t position = 0;

    while (true) {
	const auto open = source.find (marker, position);

	if (open == std::string::npos) {
	    break;
	}

	const auto bodyStart = source.find ('\n', open);
	const auto close = bodyStart == std::string::npos ? std::string::npos : source.find ("#endif", bodyStart);

	if (close == std::string::npos) {
	    break;
	}

	const std::string body = source.substr (bodyStart + 1, close - bodyStart - 1);

	if (body.find ("#if") != std::string::npos
	    || (body.find ("v_Tangent") == std::string::npos && body.find ("v_Bitangent") == std::string::npos)) {
	    result += source.substr (position, close - position);
	    position = close;
	    continue;
	}

	std::string kept;
	std::string moved;
	size_t line = 0;

	while (line < body.size ()) {
	    const auto end = body.find ('\n', line);
	    const std::string text = body.substr (line, end == std::string::npos ? std::string::npos : end - line + 1);

	    (std::regex_search (text, flip) ? moved : kept) += text;
	    line = end == std::string::npos ? body.size () : end + 1;
	}

	if (moved.empty ()) {
	    result += source.substr (position, close - position);
	    position = close;
	    continue;
	}

	const auto closeEnd = source.find ('\n', close);
	const auto afterClose = closeEnd == std::string::npos ? source.size () : closeEnd + 1;

	result += source.substr (position, bodyStart + 1 - position) + kept + source.substr (close, afterClose - close);
	result += moved;
	position = afterClose;
    }

    result += source.substr (std::min (position, source.size ()));

    this->noteAssetPatch ("tangent flip", result != source);

    if (result != source) {
	sLog.out ("Applied HLSL tangent frame mirror compatibility in ", this->m_file);
    }

    return result;
}

namespace {
std::optional<int> integerOf (const std::string& text) {
    int value = 0;
    const auto result = std::from_chars (text.data (), text.data () + text.size (), value);

    return result.ec == std::errc () && result.ptr == text.data () + text.size () ? std::optional<int> (value)
										  : std::nullopt;
}
}

std::string ShaderUnit::applyPackedFloatArrayCompatibility (std::string source) const {
    // WE packs a uniform float array into vec4 registers (every cached g_AudioSpectrum64Left is float4[16] in its
    // compiled shader's RDEF), so "name[a][b]" reads register a, component b (3605510527's video effect). GLSL
    // can't index a float, the same element is name[a * 4 + b]. HLSL's % on floats is fmod
    static const Regex declaration (R"(\buniform\s+float\s+([A-Za-z_]\w*)\s*\[\s*(\d+)\s*\]\s*;)");

    const auto closing = [&source] (size_t open) -> size_t {
	int depth = 0;
	for (size_t i = open; i < source.size (); i++) {
	    if (source[i] == '[' || source[i] == '(') {
		depth++;
	    } else if (source[i] == ']' || source[i] == ')') {
		if (--depth == 0) {
		    return source[i] == ']' ? i : std::string::npos;
		}
	    }
	}
	return std::string::npos;
    };

    const auto component = [] (const std::string& expression) {
	int depth = 0;
	for (size_t i = 0; i < expression.size (); i++) {
	    if (expression[i] == '(' || expression[i] == '[') {
		depth++;
	    } else if (expression[i] == ')' || expression[i] == ']') {
		depth--;
	    } else if (expression[i] == '%' && depth == 0) {
		return "int(fmod(float(" + expression.substr (0, i) + "), float(" + expression.substr (i + 1) + ")))";
	    }
	}
	return "int(" + expression + ")";
    };

    std::set<std::string> names;
    for (auto it = RegexIterator (source.cbegin (), source.cend (), declaration); it != RegexIterator (); ++it) {
	if (const auto size = integerOf ((*it)[2].str ()); size && *size % 4 == 0) {
	    names.insert ((*it)[1].str ());
	}
    }

    bool changed = false;

    for (const auto& name : names) {
	const Regex use ("\\b" + name + "\\s*\\[");
	size_t offset = 0;
	std::smatch match;

	while (std::regex_search (source.cbegin () + static_cast<long> (offset), source.cend (), match, use)) {
	    const size_t start = offset + match.position ();
	    const size_t firstOpen = start + match.length () - 1;
	    const size_t firstClose = closing (firstOpen);
	    offset = start + match.length ();

	    if (firstClose == std::string::npos) {
		continue;
	    }

	    size_t secondOpen = firstClose + 1;
	    while (secondOpen < source.size () && std::isspace (static_cast<unsigned char> (source[secondOpen]))) {
		secondOpen++;
	    }

	    if (secondOpen >= source.size () || source[secondOpen] != '[') {
		continue;
	    }

	    const size_t secondClose = closing (secondOpen);
	    if (secondClose == std::string::npos) {
		continue;
	    }

	    const std::string first = source.substr (firstOpen + 1, firstClose - firstOpen - 1);
	    const std::string second = source.substr (secondOpen + 1, secondClose - secondOpen - 1);
	    const std::string replacement = name + "[int(" + first + ") * 4 + " + component (second) + "]";

	    source.replace (start, secondClose + 1 - start, replacement);
	    offset = start + replacement.size ();
	    changed = true;
	}
    }

    if (changed) {
	sLog.out ("Applied packed float array compatibility in ", this->m_file);
    }

    return source;
}

std::string ShaderUnit::applyUniformAssignmentCompatibility (std::string source) const {
    static const Regex declaration (
	R"(([ \t]*)uniform[ \t]+((?:float|int|uint|bool|[biu]?vec[234]|mat[234](?:x[234])?)[ \t]+([A-Za-z_]\w*)[ \t]*(?:\[[^\]]*\])?[ \t]*;)([^\n]*))"
    );
    static const Regex assignment (
	R"(\b([A-Za-z_]\w*)\b[ \t]*(?:\[[^\]]*\])?(?:\.[xyzwrgba]+)?[ \t]*(?:[-+*/]?=)(?!=))"
    );

    std::optional<std::unordered_map<std::string, size_t>> assignedAt;

    const size_t count = rewriteMatches (source, declaration, [&] (const auto& match) -> std::optional<Edit> {
	if (match[4].str ().find ("material") != std::string::npos) {
	    return std::nullopt;
	}

	if (!assignedAt.has_value ()) {
	    assignedAt.emplace ();

	    for (auto it = RegexIterator (source.cbegin (), source.cend (), assignment); it != RegexIterator (); ++it) {
		(*assignedAt)[(*it)[1].str ()] = static_cast<size_t> (it->position (1));
	    }
	}

	const auto end = static_cast<size_t> (match.position (0) + match.length (0));
	const auto assigned = assignedAt->find (match[3].str ());

	if (assigned == assignedAt->end () || assigned->second < end) {
	    return std::nullopt;
	}

	return Edit { static_cast<size_t> (match.position (0)), end,
		      match[1].str () + match[2].str () + match[4].str () };
    });

    if (count != 0) {
	sLog.out ("Made ", count, " assigned uniform(s) plain globals in ", this->m_file);
    }

    return source;
}

std::string ShaderUnit::applyScalarVectorInitializerCompatibility (std::string source) const {
    static const Regex scalarInitializer (
	R"(\b([biu]?vec[234])([ \t]+[A-Za-z_]\w*[ \t]*=[ \t]*)(-?[ \t]*(?:[0-9]+\.?[0-9]*|\.[0-9]+)(?:[eE][-+]?[0-9]+)?[fF]?)[ \t]*;)"
    );

    return replaceLogged (
	std::move (source), scalarInitializer, "$1$2$1($3);", "Gave scalar initialized vector(s) a constructor in ",
	this->m_file
    );
}

std::string ShaderUnit::applyNegationCompatibility (std::string source) const {
    static const Regex negation (R"(!(?!=)[ \t]*([A-Za-z_]\w*)(?![\w.\[(])(?![ \t]+\())");

    if (source.find ('!') == std::string::npos) {
	return source;
    }

    std::string result;
    result.reserve (source.size () + 64);
    size_t position = 0;

    while (position < source.size ()) {
	size_t end = source.find ('\n', position);
	end = end == std::string::npos ? source.size () : end + 1;

	const std::string line = source.substr (position, end - position);
	const size_t first = line.find_first_not_of (" \t");

	if (line.find ('!') == std::string::npos || (first != std::string::npos && line[first] == '#')) {
	    result += line;
	} else {
	    result += std::regex_replace (line, negation, "!bool($1)");
	}

	position = end;
    }

    if (result != source) {
	sLog.out ("Made negated operand(s) boolean in ", this->m_file);
    }

    return result;
}

std::string ShaderUnit::applyBoolOperandCompatibility (std::string source) const {
    // a ternary in the parentheses already is a number (float () of a vector one would cut it to its first component)
    static const Regex comparison (R"(\(([^()\n&|?:]*(?:<=|>=|==|!=|<|>)[^()\n&|?:]*)\))");

    const size_t count = rewriteMatches (source, comparison, [&] (const auto& match) -> std::optional<Edit> {
	const auto start = static_cast<size_t> (match.position (0));
	const size_t end = start + static_cast<size_t> (match.length (0));

	size_t before = start;
	while (before > 0 && std::isspace (static_cast<unsigned char> (source[before - 1]))) {
	    before--;
	}

	size_t after = end;
	while (after < source.size () && std::isspace (static_cast<unsigned char> (source[after]))) {
	    after++;
	}

	// HLSL multiplies the booleans of two comparisons, GLSL has no arithmetic on bool
	const bool timesBefore = before > 0 && source[before - 1] == '*' && (before < 2 || source[before - 2] != '*');
	const bool timesAfter = after < source.size () && source[after] == '*'
	    && (after + 1 >= source.size () || source[after + 1] != '=');

	if (!timesBefore && !timesAfter) {
	    return std::nullopt;
	}

	size_t wordStart = before;

	while (wordStart > 0 && isWordChar (source[wordStart - 1])) {
	    wordStart--;
	}

	if (const std::string word = source.substr (wordStart, before - wordStart);
	    !word.empty () && word != "return" && word != "else") {
	    return std::nullopt;
	}

	return Edit { start, end, "float" + match.str (0) };
    });

    if (count != 0) {
	sLog.out ("Made ", count, " comparison operand(s) numeric in ", this->m_file);
    }

    return source;
}

std::string ShaderUnit::applyScalarVectorComparisonCompatibility (std::string source) const {
    // `if (dist < minimum_dist)` with a float and a vec2: fxc takes the first component of the vector (3552259317's
    // procedural_noise draws its confetti through it, live WE)
    static const Regex compare (
	R"(\bif[ \t]*\([ \t]*([A-Za-z_]\w*)[ \t]*(<=|>=|==|!=|<|>)[ \t]*([A-Za-z_]\w*)[ \t]*\))"
    );

    struct Declaration {
	size_t end;
	std::string type;
    };
    std::unordered_map<std::string, std::vector<Declaration>> declarations;

    const auto typeAt = [&source, &declarations] (const std::string& name, const size_t position) {
	auto found = declarations.find (name);

	if (found == declarations.end ()) {
	    const Regex declaration (R"(\b(float|vec[234])[ \t]+(?:[^;(){}\n]*,[ \t]*)?)" + name + R"(\b)");
	    std::vector<Declaration> all;

	    for (auto it = RegexIterator (source.cbegin (), source.cend (), declaration); it != RegexIterator ();
		 ++it) {
		all.push_back ({ static_cast<size_t> (it->position (0) + it->length (0)), (*it)[1].str () });
	    }

	    found = declarations.emplace (name, std::move (all)).first;
	}

	std::string type;

	for (const auto& declared : found->second) {
	    if (declared.end > position) {
		break;
	    }

	    type = declared.type;
	}

	return type;
    };

    const size_t count = rewriteMatches (source, compare, [&] (const auto& match) -> std::optional<Edit> {
	const auto at = static_cast<size_t> (match.position (0));
	const std::string left = typeAt (match[1].str (), at);
	const std::string right = typeAt (match[3].str (), at);

	if (left == "float" && right.starts_with ("vec")) {
	    const auto end = static_cast<size_t> (match.position (3) + match.length (3));
	    return Edit { end, end, ".x" };
	}

	if (left.starts_with ("vec") && right == "float") {
	    const auto end = static_cast<size_t> (match.position (1) + match.length (1));
	    return Edit { end, end, ".x" };
	}

	return std::nullopt;
    });

    if (count != 0) {
	sLog.out ("Took the first component of ", count, " vector condition operand(s) in ", this->m_file);
    }

    return source;
}

std::string ShaderUnit::applyVectorOperandNarrowingCompatibility (std::string source) const {
    static const Regex declaration (R"(\b(vec[234])[ \t]+([A-Za-z_]\w*)\b)");
    std::unordered_map<std::string, std::string> types;
    std::set<std::string> conflicting;

    for (auto it = RegexIterator (source.cbegin (), source.cend (), declaration); it != RegexIterator (); ++it) {
	const auto found = types.find ((*it)[2].str ());

	if (found == types.end ()) {
	    types.emplace ((*it)[2].str (), (*it)[1].str ());
	} else if (found->second != (*it)[1].str ()) {
	    conflicting.insert ((*it)[2].str ());
	}
    }

    for (const auto& name : conflicting) {
	types.erase (name);
    }

    // the rewrite needs a vec4 on the left of a vec3 operand
    const auto hasType = [&types] (const std::string_view wanted) {
	return std::ranges::any_of (types, [wanted] (const auto& entry) { return entry.second == wanted; });
    };

    if (!hasType ("vec4") || !hasType ("vec3")) {
	return source;
    }

    const auto typeOf = [&types] (const std::string& name) {
	const auto found = types.find (name);
	return found == types.end () ? std::string () : found->second;
    };

    // `col * (u_max - u_min)` with a vec4 next to vec3s: fxc narrows the vec4 to the width of the other operand
    // (3552259317's procedural_noise: WE has compiled blobs for its RGB color mode)
    static const Regex wide (R"(\b([A-Za-z_]\w*)\b[ \t]*([*+\-/])[ \t]*(\([^()\n,]*\)|[A-Za-z_]\w*\b))");

    const size_t count = rewriteMatches (source, wide, [&] (const auto& match) -> std::optional<Edit> {
	const std::string left = match[1].str ();
	const std::string right = match[3].str ();
	const auto start = static_cast<size_t> (match.position (1));

	if (typeOf (left) != "vec4" || (start > 0 && source[start - 1] == '.')) {
	    return std::nullopt;
	}

	const auto afterRight = static_cast<size_t> (match.position (3) + match.length (3));
	if (afterRight < source.size ()
	    && (source[afterRight] == '.' || source[afterRight] == '[' || source[afterRight] == '(')) {
	    return std::nullopt;
	}

	std::vector<std::string> names;
	std::string word;
	for (const char c : right + " ") {
	    if (isWordChar (c)) {
		word += c;
	    } else if (!word.empty ()) {
		names.push_back (word);
		word.clear ();
	    }
	}

	const bool allVec3 = !names.empty ()
	    && std::ranges::all_of (names, [&typeOf] (const std::string& name) { return typeOf (name) == "vec3"; });

	if (!allVec3) {
	    return std::nullopt;
	}

	const size_t end = start + left.size ();

	return Edit { end, end, ".xyz" };
    });

    if (count != 0) {
	sLog.out ("Narrowed ", count, " vec4 operand(s) next to vec3 ones in ", this->m_file);
    }

    return source;
}

std::string ShaderUnit::applyMacroRedefinitionCompatibility (std::string source) const {
    std::set<std::string, std::less<>> defined;
    std::string result;
    result.reserve (source.size () + 64);
    const std::string_view all = source;
    size_t position = 0;
    size_t count = 0;

    while (position < all.size ()) {
	size_t end = all.find ('\n', position);
	end = end == std::string_view::npos ? all.size () : end + 1;

	const std::string_view line = all.substr (position, end - position);
	const auto [name, after] = definedName (line);

	if (!name.empty () && !std::isdigit (static_cast<unsigned char> (name.front ()))
	    && (after >= line.size () || line[after] != '(') && !defined.emplace (name).second) {
	    result += "#undef ";
	    result += name;
	    result += '\n';
	    count++;
	}

	result += line;
	position = end;
    }

    if (count == 0) {
	return source;
    }

    sLog.out ("Undefined ", count, " macro(s) before their redefinition in ", this->m_file);

    return result;
}

// common_softblending.h moves the particle's clip depth from GL's -1..1 to 0..1 outside HLSL; scenes here are drawn
// with a 0..1 clip depth when the driver can map it (DepthRange), where that step would double it
std::string ShaderUnit::softBlendDepthCompatibility (const std::string& filename, std::string source) {
    static const Regex mapping (
	R"(#ifndef[ \t]+HLSL\r?\n[ \t]*particleDepthSample[ \t]*=[ \t]*particleDepthSample[ \t]*\*[ \t]*0\.5[ \t]*\+[ \t]*0\.5[ \t]*;\r?\n[ \t]*#endif)"
    );

    if (filename.find ("common_softblending") == std::string::npos || !DepthRange::supported ()) {
	return source;
    }

    return std::regex_replace (source, mapping, "");
}

// WE 2.9 builds its shaders with SHADERVERSION 82: morph_vertex_v1.h's version 70 layout (g_MorphTargetCount,
// g_MorphPositionScale, 16 offsets and weights from slot 0) is the one CMesh fills, the texture read stays (no HLSL)
std::string ShaderUnit::morphLayoutCompatibility (std::string source) {
    static const Regex below70 (R"(#if[ \t]+SHADERVERSION[ \t]*<[ \t]*70\b)");

    if (source.find ("MORPH_TARGET_COUNT") == std::string::npos
	|| source.find ("g_MorphTargetCount") == std::string::npos) {
	return source;
    }

    return std::regex_replace (source, below70, "#if 0");
}

// below SHADERVERSION 70 common_pbr_2.h takes the shadow atlas and the cookie from macros the shader defines before the
// include; a shader written for WE 2.9 alone leaves them out (its header declares the samplers), CPass binds these then
std::string ShaderUnit::lightSamplerFallback (std::string source) {
    if (source.find ("SHADOW_ATLAS_SAMPLER") == std::string::npos
	|| source.find ("COOKIE_SAMPLER") == std::string::npos) {
	return source;
    }

    return R"(#if LIGHTING
#ifndef COOKIE_SAMPLER
uniform sampler2D g_LweLightCookie;
#define COOKIE_SAMPLER g_LweLightCookie
#endif
#if LIGHTS_SHADOW_MAPPING_QUALITY
#ifndef SHADOW_ATLAS_SAMPLER
uniform sampler2DComparison g_LweShadowAtlas;
#define SHADOW_ATLAS_SAMPLER g_LweShadowAtlas
#endif
#ifndef SHADOW_ATLAS_TEXEL
uniform vec4 g_LweShadowAtlasTexel;
#define SHADOW_ATLAS_TEXEL g_LweShadowAtlasTexel
#endif
#endif
#endif
)" + source;
}

std::string ShaderUnit::applyEffectMatrixFlipCompatibility (std::string source) const {
    static const Regex effectMatrix (R"(\bg_EffectModelViewProjectionMatrix\b)");

    if (source.find ("g_EffectModelViewProjectionMatrix") == std::string::npos
	|| !std::regex_search (source, effectMatrix)) {
	return source;
    }

    static const Regex flip (
	R"(#[ \t]*(?:if[ \t]+HLSL|ifdef[ \t]+HLSL|if[ \t]+defined[ \t]*\([ \t]*HLSL[ \t]*\))[^\n]*\n[ \t]*([A-Za-z_]\w*)\.y[ \t]*=[ \t]*-[ \t]*\1\.y[ \t]*;[^\n]*\n[ \t]*#[ \t]*endif[^\n]*\n?)"
    );

    return replaceLogged (
	std::move (source), flip, "$1.y = -$1.y;\n", "Took the HLSL flip of the effect matrix in ", this->m_file
    );
}

std::string ShaderUnit::applyVertexPositionFlipCompatibility (std::string source) const {
    if (this->m_type != GLSLContext::UnitType_Vertex || source.find ("a_Position") == std::string::npos) {
	return source;
    }

    // `vec3 position = a_Position;` ... `mul (vec4 (position, 1.0), g_ModelViewProjectionMatrix)`: the shader moves the
    // vertex itself (the vertex mode of transform, skew, spin and foliagesway)
    static const Regex declaration (R"(\bvec3(\s+)([A-Za-z_]\w*)(\s*=\s*)a_Position(\s*;))");
    std::smatch found;

    if (!std::regex_search (source, found, declaration)) {
	return source;
    }

    const std::string variable = found[2].str ();
    const Regex assigned ("\\b" + variable + R"((?:\.[xyzw]+)?\s*(?:[-+*/]?=)(?!=))");
    const Regex multiplied (
	R"(\bmul\s*\(\s*vec4\s*\(\s*)" + variable + R"(\s*,\s*1(?:\.0*)?\s*\)\s*,\s*g_ModelViewProjectionMatrix\s*\))"
    );

    // a_Position of WE's quads points up (the quad probe, tools/wecompare/probes/effect_quad.py: the top of a layer has
    // the larger y in every pass), ours points down and the matrices make up for it, which only shows for a shader that
    // moves the vertex before the multiplication: it gets WE's y on the way in and gives ours back on the way out.
    // Equal to the shader as it was for one that does not (-(-y) is exact)
    const auto declared = static_cast<size_t> (found.position (0));
    const std::string rest = source.substr (declared + static_cast<size_t> (found.length (0)));

    if (!std::regex_search (rest, assigned) || !std::regex_search (rest, multiplied)) {
	return source;
    }

    source.replace (
	declared, static_cast<size_t> (found.length (0)),
	"vec3" + found[1].str () + variable + found[3].str () + "vec3 (a_Position.x, -a_Position.y, a_Position.z)"
	    + found[4].str ()
    );

    const std::string unflipped
	= "mul (vec4 (" + variable + ".x, -" + variable + ".y, " + variable + ".z, 1.0), g_ModelViewProjectionMatrix)";

    return replaceLogged (
	std::move (source), multiplied, unflipped, "Gave the vertex shader WE's y direction of a_Position in ",
	this->m_file
    );
}

namespace {
bool hasAssignedBrace (const std::string& source) {
    for (size_t at = source.find ('{'); at != std::string::npos; at = source.find ('{', at + 1)) {
	size_t before = at;

	while (before > 0 && std::isspace (static_cast<unsigned char> (source[before - 1]))) {
	    before--;
	}

	if (before > 0 && source[before - 1] == '=') {
	    return true;
	}
    }

    return false;
}
}

std::string ShaderUnit::applyVectorBraceInitializerCompatibility (std::string source) const {
    static const Regex braceInitializer (R"(\b([biu]?vec[234])(\s+[A-Za-z_]\w*\s*=\s*)\{([^{};]*)\}\s*;)");

    if (!hasAssignedBrace (source)) {
	return source;
    }

    const size_t count = rewriteMatches (source, braceInitializer, [] (const auto& match) -> std::optional<Edit> {
	return Edit { static_cast<size_t> (match.position (0)),
		      static_cast<size_t> (match.position (0) + match.length (0)),
		      match[1].str () + match[2].str () + match[1].str () + " (" + match[3].str () + ");" };
    });

    if (count != 0) {
	sLog.out ("Rewrote ", count, " vector brace initializer(s) in ", this->m_file);
    }

    return source;
}

std::string ShaderUnit::applyModelClipFlipCompatibility (std::string source) const {
    if (this->m_type != GLSLContext::UnitType_Vertex || !this->m_drawsModel || this->m_feedsGeometry) {
	return source;
    }

    static const Regex projected (R"(\bg_\w*Projection\w*\b(?!\s*;))");
    if (std::regex_search (activeCode (source), projected) || !std::regex_search (source, mainEntryPattern ())) {
	return source;
    }

    sLog.out ("Flipped the clip position of the model shader ", this->m_file);

    source = std::regex_replace (
	source, mainEntryPattern (), "void lweModelMain ()", std::regex_constants::format_first_only
    );
    source += "\nvoid main () {\n    lweModelMain ();\n    gl_Position.y = -gl_Position.y;\n}\n";

    return source;
}

bool ShaderUnit::ditheredCoverage () const {
    const auto is = [this] (const char* name, const int value) {
	const auto combo = this->m_combos.find (name);
	return combo != this->m_combos.end () && combo->second == value;
    };

    return this->m_type == GLSLContext::UnitType_Fragment && (is ("NATIVEBLENDPREP", 2) || is ("ALPHATOCOVERAGE", 1));
}

std::string ShaderUnit::applyCoverageDitherCompatibility (std::string source) const {
    if (!this->ditheredCoverage ()) {
	return source;
    }

    if (!std::regex_search (source, mainEntryPattern ())) {
	return source;
    }

    // the stock shaders drop the lower half of the sharpened edge themselves in GLSL, WE's HLSL leaves it to the
    // coverage
    static const Regex halfDiscard (R"(\bif\s*\(\s*(?:gl_FragColor|out_FragColor)\.a\s*<\s*0\.5\s*\)\s*discard\s*;)");
    source = std::regex_replace (source, halfDiscard, "");

    // live WE's alphatocoverage tiles on a single sampled target: of each 2x2 cell (rows top first) floor (4 alpha +
    // 0.5) pixels are drawn, filled top left, bottom right, top right, bottom left
    source = std::regex_replace (
	source, mainEntryPattern (), "void lweCoverageMain ()", std::regex_constants::format_first_only
    );
    source += "\nuniform int g_LweCoverageDither;\n"
	      "void main () {\n"
	      "    lweCoverageMain ();\n"
	      "    if (g_LweCoverageDither != 0) {\n"
	      "        ivec2 cell = ivec2 (gl_FragCoord.xy) & 1;\n"
	      "        float rank = cell.x == cell.y ? float (cell.x) : 3.0 - float (cell.x);\n"
	      "        if (out_FragColor.a < (rank + 0.5) * 0.25) discard;\n"
	      "    }\n"
	      "}\n";

    return source;
}

std::string ShaderUnit::applyFragmentPositionCompatibility (std::string source) const {
    if (this->m_type != GLSLContext::UnitType_Fragment) {
	return source;
    }

    static const Regex position (R"(\bgl_Position\b)");

    if (source.find ("gl_Position") == std::string::npos || !std::regex_search (source, position)) {
	return source;
    }

    sLog.out ("Read gl_Position as the fragment position in ", this->m_file);

    return std::regex_replace (source, position, "gl_FragCoord");
}

std::string ShaderUnit::applyConstFunctionReturnCompatibility (std::string source) const {
    static const Regex constReturn (
	R"((^|\n)([ \t]*)const\s+((?:float|int|uint|bool|void|[biu]?vec[234]|mat[234](?:x[234])?)\s+[A-Za-z_]\w*\s*\())"
    );

    if (source.find ("const") == std::string::npos) {
	return source;
    }

    const size_t count = rewriteMatches (source, constReturn, [] (const auto& match) -> std::optional<Edit> {
	return Edit { static_cast<size_t> (match.position (0)),
		      static_cast<size_t> (match.position (0) + match.length (0)),
		      match[1].str () + match[2].str () + match[3].str () };
    });

    if (count != 0) {
	sLog.out ("Dropped const from ", count, " function return type(s) in ", this->m_file);
    }

    return source;
}

std::string ShaderUnit::applyNonConstantConstCompatibility (std::string source) const {
    static const Regex constLocal (R"((^|\n)([ \t]+)const\s+([^;=]+=([^;]*);))");
    static const Regex variableDecl (
	R"((\bconst\s+)?\b(?:float|int|uint|bool|[biu]?vec[234]|mat[234](?:x[234])?)\s+([A-Za-z_]\w*)\s*(?=[=;,)\[]))"
    );
    static const Regex declaredName (R"(^[^=]*?([A-Za-z_]\w*)\s*(?:\[[^\]]*\]\s*)?=)");

    std::string names = R"(texSample2D\w*|texture\w*|g_\w+|v_\w+|wpeVar_\w+)";
    if (const std::string inputs = declaredInputNames (source); !inputs.empty ()) {
	names += "|" + inputs;
    }
    for (auto it = RegexIterator (source.cbegin (), source.cend (), variableDecl); it != RegexIterator (); ++it) {
	if (!(*it)[1].matched) {
	    names += "|" + (*it)[2].str ();
	}
    }

    const size_t count = rewriteMatches (source, constLocal, [&names] (const auto& match) -> std::optional<Edit> {
	const Regex nonConstant (R"(\b(?:)" + names + R"()\b)");

	if (!std::regex_search (match[4].first, match[4].second, nonConstant)) {
	    return std::nullopt;
	}

	// later consts reading this one aren't constant either
	if (std::smatch nameMatch; std::regex_search (match[3].first, match[3].second, nameMatch, declaredName)) {
	    names += "|" + nameMatch[1].str ();
	}

	return Edit { static_cast<size_t> (match.position (0)),
		      static_cast<size_t> (match.position (0) + match.length (0)),
		      match[1].str () + match[2].str () + match[3].str () };
    });

    if (count != 0) {
	sLog.out ("Dropped const from ", count, " non-constant local(s) in ", this->m_file);
    }

    return source;
}

std::string ShaderUnit::applyNonConstantGlobalConstCompatibility (std::string source) const {
    static const Regex constGlobal (
	R"((^|\n)[ \t]*const\s+((?:float|int|uint|bool|[biu]?vec[234]|mat[234](?:x[234])?)\s+([A-Za-z_]\w*))\s*=([^;]*);)"
    );

    std::vector<bool> topLevel (source.size () + 1, false);
    int depth = 0;
    bool comment = false;
    for (size_t i = 0; i < source.size (); i++) {
	topLevel[i] = depth == 0;

	if (source[i] == '\n') {
	    comment = false;
	} else if (!comment && source.compare (i, 2, "//") == 0) {
	    comment = true;
	} else if (!comment && source[i] == '{') {
	    depth++;
	} else if (!comment && source[i] == '}' && depth > 0) {
	    depth--;
	}
    }

    std::string nonConstant = R"(texSample2D\w*|texture\w*|wpeVar_\w+)";
    if (const std::string inputs = declaredInputNames (source); !inputs.empty ()) {
	nonConstant += "|" + inputs;
    }

    std::string result;
    std::string assignments;
    std::vector<std::string> moved;
    auto last = source.cbegin ();

    for (auto it = RegexIterator (source.cbegin (), source.cend (), constGlobal); it != RegexIterator (); ++it) {
	const auto& match = *it;
	const std::string name = match[3].str ();
	const std::string init = match[4].str ();

	if (!topLevel[match.position (0) + match[1].length ()]) {
	    continue;
	}

	// a const that reads an earlier moved one isn't constant anymore either
	const Regex uses (R"(\b(?:)" + nonConstant + R"()\b)");
	if (!std::regex_search (init, uses)) {
	    continue;
	}

	result.append (last, match[0].first);
	result += match[1].str () + match[2].str () + ";";
	last = match[0].second;

	// a declaration inside #if PROPERTIES == 6 only exists in that branch, so its assignment must too
	const auto branch = conditionalBranch (source, match.position (0) + match[1].length ());
	if (branch.empty ()) {
	    assignments += " " + name + " =" + init + ";";
	} else {
	    for (const auto& level : branch) {
		for (const auto& line : level) {
		    assignments += "\n" + line;
		}
	    }
	    assignments += "\n" + name + " =" + init + ";";
	    for (size_t i = 0; i < branch.size (); i++) {
		assignments += "\n#endif";
	    }
	    assignments += "\n";
	}
	nonConstant += "|" + name;
	moved.push_back (name);
    }

    if (moved.empty ()) {
	return source;
    }

    result.append (last, source.cend ());

    const auto mains
	= std::distance (RegexIterator (result.cbegin (), result.cend (), mainOpenPattern ()), RegexIterator ());
    if (mains != 1) {
	return source;
    }

    insertAtMainStart (result, assignments);

    sLog.out ("Moved non-constant global const initializer(s) into main() in ", this->m_file, ": ", joinNames (moved));

    return result;
}

int ShaderUnit::defineValue (const std::string& name, const std::string& source) const {
    for (const ComboMap* combos : { &this->m_overrideCombos, &this->m_combos, &this->m_discoveredCombos }) {
	for (const auto& [comboName, value] : *combos) {
	    std::string uppercase;
	    std::ranges::transform (comboName, std::back_inserter (uppercase), ::toupper);
	    if (uppercase == name) {
		return value;
	    }
	}
    }

    // the shader's own fallback, like "#ifndef TRAILSUBDIVISION #define TRAILSUBDIVISION 0"
    std::smatch match;
    if (std::regex_search (source, match, Regex ("#define\\s+" + name + "\\s+(-?\\d+)"))) {
	return integerOf (match[1].str ()).value_or (0);
    }

    return 0;
}

namespace {
int evaluateCount (const std::string& text) {
    static const std::unordered_map<std::string, std::string> noMacros;
    const auto count = ConstantExpression (text, noMacros, 0, true).evaluate ();

    return count.has_value () ? static_cast<int> (*count) : 0;
}
}

std::string ShaderUnit::applyGeometryOutputNames (std::string source) const {
    if (this->m_type != GLSLContext::UnitType_Vertex || !this->m_feedsGeometry) {
	return source;
    }

    static const Regex varyingDecl (R"(\bvarying\s+\w+\s+([A-Za-z_]\w*)\s*;)");
    std::set<std::string> names;
    for (auto it = RegexIterator (source.cbegin (), source.cend (), varyingDecl); it != RegexIterator (); ++it) {
	names.insert ((*it)[1].str ());
    }
    for (const auto& name : names) {
	source = std::regex_replace (source, Regex ("\\b" + name + "\\b"), GEOMETRY_INPUT_PREFIX + name);
    }

    return source;
}

std::string ShaderUnit::applyGeometryDialect (std::string source) const {
    // [maxvertexcount(N)] -> the input and output layouts, N worked out with the combos this unit gets
    static const Regex maxVertexCount (R"(\[\s*maxvertexcount\s*\(([^\]]*)\)\s*\])");
    std::smatch match;
    if (std::regex_search (source, match, maxVertexCount)) {
	std::string expression = match[1].str ();
	static const Regex identifier (R"([A-Za-z_]\w*)");
	std::string resolved;
	auto last = expression.cbegin ();
	for (auto it = RegexIterator (expression.cbegin (), expression.cend (), identifier); it != RegexIterator ();
	     ++it) {
	    resolved.append (last, (*it)[0].first);
	    resolved += std::to_string (this->defineValue ((*it)[0].str (), source));
	    last = (*it)[0].second;
	}
	resolved.append (last, expression.cend ());
	const int count = std::max (1, evaluateCount (resolved));

	source.replace (
	    match.position (0), match.length (0),
	    "layout(points) in;\nlayout(triangle_strip, max_vertices = " + std::to_string (count) + ") out;\n"
	);
    }

    // the vertex stage's outputs arrive as arrays under the names applyGeometryOutputNames gave them (the same
    // names are often outputs here too, v_Color), gl_Position is a builtin on both sides
    source = std::regex_replace (source, Regex (R"(\b(in|out)\s+vec4\s+gl_Position\s*;)"), "");
    source = std::regex_replace (
	source, Regex (R"((^|\n)(\s*)in\s+(\w+)\s+(\w+)\s*;)"), "$1$2in $3 " GEOMETRY_INPUT_PREFIX "$4[];"
    );

    source
	= std::regex_replace (source, Regex (R"(\bIN\s*\[([^\]]+)\]\s*\.\s*gl_Position\b)"), "gl_in[$1].gl_Position");
    source = std::regex_replace (source, Regex (R"(\bIN\s*\[([^\]]+)\]\s*\.\s*(\w+))"), GEOMETRY_INPUT_PREFIX "$2[$1]");

    // "PS_INPUT v;" is the vertex being written: its fields are the outputs themselves
    static const Regex vertexDecl (R"(\bPS_INPUT\s+(\w+)\s*;)");
    if (std::regex_search (source, match, vertexDecl)) {
	const std::string name = match[1].str ();
	source = std::regex_replace (source, vertexDecl, "");
	source = std::regex_replace (source, Regex ("(^|[^\\w.])" + name + R"(\s*\.\s*(\w+))"), "$1$2");
	source = std::regex_replace (
	    source, Regex (R"(\bOUT\s*\.\s*Append\s*\(\s*)" + name + R"(\s*\)\s*;)"), "EmitVertex();"
	);
    }
    source = std::regex_replace (source, Regex (R"(\bOUT\s*\.\s*RestartStrip\s*\(\s*\)\s*;)"), "EndPrimitive();");

    // HLSL lets a loop body redeclare its counter ("for (int s ...) { float s = ...") and use the new one from then
    // on, GLSL doesn't: the counter gets another name in the loop header
    static const Regex loopHeader (R"(for\s*\(\s*int\s+(\w+)\s*=[^;]*;[^;]*;[^)]*\))");
    std::string result;
    auto last = source.cbegin ();
    for (auto it = RegexIterator (source.cbegin (), source.cend (), loopHeader); it != RegexIterator (); ++it) {
	const std::string counter = (*it)[1].str ();
	const size_t bodyStart = static_cast<size_t> ((*it)[0].second - source.cbegin ());
	const size_t bodyEnd = std::min (source.size (), source.find ('}', bodyStart));
	const std::string body = source.substr (bodyStart, bodyEnd - bodyStart);
	std::string header = (*it)[0].str ();

	if (std::regex_search (body, Regex ("\\b(?:float|int|uint|vec[234])\\s+" + counter + "\\s*="))) {
	    header = std::regex_replace (header, Regex ("\\b" + counter + "\\b"), "wpeLoop_" + counter);
	}

	result.append (last, (*it)[0].first);
	result += header;
	last = (*it)[0].second;
    }
    result.append (last, source.cend ());

    return result;
}

void ShaderUnit::parseComboConfiguration (const std::string& content, const int defaultValue) {
    // require/requireany only decide whether the editor shows a combo, wallpaper64.exe takes the
    // default
    JSON data;
    try {
	data = JSON::parseAsset (content);
    } catch (const std::exception& e) {
	// WE skips a combo line that is not valid JSON without a word, procedural_noise has a missing
	// quote
	sLog.out ("Ignoring combo metadata that is not valid JSON in shader ", this->m_file, ": ", e.what ());
	return;
    }
    // nor does it take one that names no combo
    const auto name = data.is_object () ? data.find ("combo") : data.end ();

    if (name == data.end () || !name->is_string ()) {
	sLog.out ("Ignoring combo metadata without a combo in shader ", this->m_file);
	return;
    }

    const auto combo = name->get<std::string> ();
    // "type" is editor-only
    const auto defvalue = data.find ("default");

    const auto entry = this->m_combos.find (combo);
    const auto entryOverride = this->m_overrideCombos.find (combo);

    this->m_usedCombos.emplace (combo, true);

    if (entry == this->m_combos.end () && entryOverride == this->m_overrideCombos.end ()) {
	// like WE: whole numbers (floats included) are taken as-is, a missing or any other default is 0
	int value = defaultValue;

	if (defvalue != data.end () && defvalue->is_number_integer ()) {
	    value = defvalue->get<int> ();
	} else if (defvalue != data.end () && defvalue->is_number_float ()) {
	    const double number = defvalue->get<double> ();

	    if (std::trunc (number) == number) {
		value = static_cast<int> (number);
	    }
	}

	this->m_discoveredCombos.emplace (combo, value);
    }
}

namespace {
// numbers like 01 are not JSON, but WE reads them (the shift_hue effect's uniform comment has "range":[0,01] and its
// Speed binding works in WE), so a comment that fails to parse gets a second try without the leading zeros
std::string dropNumberLeadingZeros (const std::string& content) {
    std::string out;
    out.reserve (content.size ());

    for (size_t i = 0; i < content.size ();) {
	const char c = content[i];

	if (c == '"') {
	    const auto start = i++;

	    while (i < content.size () && content[i] != '"') {
		i += content[i] == '\\' ? 2 : 1;
	    }

	    i = std::min (i + 1, content.size ());
	    out.append (content, start, i - start);
	    continue;
	}

	const bool numberStart = c == '0'
	    && (out.empty () || std::string_view ("[,:{ \t\r\n-").find (out.back ()) != std::string_view::npos);

	if (numberStart) {
	    auto end = i;

	    while (end < content.size () && content[end] == '0') {
		end++;
	    }

	    const bool digitsFollow = end < content.size () && std::isdigit (static_cast<unsigned char> (content[end]));

	    if (!digitsFollow) {
		out.push_back ('0');
	    }

	    i = end;

	    continue;
	}

	out.push_back (c);
	i++;
    }

    return out;
}
}

namespace {
// WE only takes the comment as metadata when it parses to a JSON object and skips the uniform silently
// otherwise, a plain "// note" behind a uniform is common
std::optional<JSON> parseParameterMetadata (const std::string& content) {
    JSON data;

    try {
	data = JSON::parseAsset (content);
    } catch (const std::exception&) {
	try {
	    data = JSON::parseAsset (dropNumberLeadingZeros (content));
	} catch (const std::exception&) {
	    return std::nullopt;
	}
    }

    if (!data.is_object ()) {
	return std::nullopt;
    }

    return data;
}

bool isSamplerType (const std::string& type) {
    return type == "sampler2D" || type == "sampler2DComparison" || type == "sampler2DBackBuffer";
}

// WE keeps a default as text, whether it was written as text or as a number, and the components it leaves out are zero
template <int length> glm::vec<length, float> vectorDefault (const std::optional<JSON>& defvalue) {
    glm::vec<length, float> result (0.0f);

    if (!defvalue.has_value () || !(defvalue->is_string () || defvalue->is_number ())) {
	return result;
    }

    std::string text = defvalue->is_string () ? defvalue->get<std::string> () : defvalue->dump ();

    std::ranges::replace (text, ',', ' ');

    const char* at = text.c_str ();

    for (int component = 0; component < length; component++) {
	char* end = nullptr;
	const float value = std::strtof (at, &end);

	if (end == at) {
	    break;
	}

	result[component] = value;
	at = end;
    }

    return result;
}

// a uniform may name a material constant and leave "default" out (shadowcasterfoliage4.vert), the constant gives
// the value then and the default is only a placeholder: zero. Nothing for a type that is not a value type
std::unique_ptr<Variables::ShaderVariable>
makeValueParameter (const std::string& type, const std::optional<JSON>& defvalue) {
    if (type == "vec4") {
	return std::make_unique<Variables::ShaderVariableVector4> (vectorDefault<4> (defvalue));
    }

    if (type == "vec3") {
	return std::make_unique<Variables::ShaderVariableVector3> (vectorDefault<3> (defvalue));
    }

    if (type == "vec2") {
	return std::make_unique<Variables::ShaderVariableVector2> (vectorDefault<2> (defvalue));
    }

    if (type == "float") {
	float number = 0.0f;

	if (defvalue.has_value ()) {
	    // a default written as text is a number as well ("0.1" went through stoi and became 0)
	    number = defvalue->is_string () ? std::strtof (defvalue->get<std::string> ().c_str (), nullptr)
		: defvalue->is_number ()    ? defvalue->get<float> ()
					    : 0.0f;
	}

	return std::make_unique<Variables::ShaderVariableFloat> (number);
    }

    if (type == "int") {
	int number = 0;

	if (defvalue.has_value ()) {
	    number = defvalue->is_string ()
		? static_cast<int> (std::strtol (defvalue->get<std::string> ().c_str (), nullptr, 10))
		: defvalue->is_number () ? defvalue->get<int> ()
					 : 0;
	}

	return std::make_unique<Variables::ShaderVariableInteger> (number);
    }

    return nullptr;
}
}

// a sampler with a "combo" turns that combo on when the slot needs its texture: the pass gave one, or the "require"
// conditions are not met by the combos the unit has
void ShaderUnit::discoverTextureCombo (size_t index, const JSON& data, const std::optional<JSON>& defvalue) {
    const auto combo = data.find ("combo");

    if (combo == data.end ()) {
	return;
    }

    const auto requireany = data.find ("requireany");
    const auto require = data.find ("require");
    const auto textureSlotUsed = this->m_passTextures.contains (static_cast<int> (index))
	|| this->m_overrideTextures.contains (static_cast<int> (index));
    bool isRequired = false;
    int comboValue = 1;

    if (textureSlotUsed) {
	// texture already exists, so the combo must be set; these tend to have no default value
	isRequired = true;
    } else if (require != data.end ()) {
	// the pass's own override wins, like in the defines
	const auto meets = [this] (const auto& item) {
	    const auto overridden = this->m_overrideCombos.find (item.key ());
	    const auto own = this->m_combos.find (item.key ());

	    return overridden != this->m_overrideCombos.end ()
		? overridden->second == item.value ()
		: own != this->m_combos.end () && own->second == item.value ();
	};
	const bool any = requireany != data.end () && requireany->get<bool> ();
	size_t met = 0;

	for (const auto& item : require->items ()) {
	    met += meets (item) ? 1 : 0;
	}

	// requireany: one value that differs is enough, else none may match
	isRequired = any ? met < require->size () : met == 0;
    }

    if (isRequired && !textureSlotUsed) {
	if (!defvalue.has_value ()) {
	    isRequired = false;
	} else {
	    if (this->m_combos.contains (*combo) || this->m_overrideCombos.contains (*combo)) {
		isRequired = false;
	    } else if (defvalue->is_string ()) {
		// the name of a texture leaves the combo on
		const std::string text = defvalue->get<std::string> ();

		std::from_chars (text.data (), text.data () + text.size (), comboValue);
	    } else if (defvalue->is_number ()) {
		comboValue = *defvalue;
	    } else {
		sLog.exception (
		    "Cannot determine default value for combo ", combo->get<std::string> (),
		    " because it's not specified by the shader and is not given a default value: ", this->m_file
		);
	    }
	}
    }

    if (isRequired) {
	this->m_discoveredCombos.emplace (*combo, comboValue);
	this->m_usedCombos.emplace (*combo, true);
    }
}

// g_TextureN: its default texture, whether its format or components switch combos
void ShaderUnit::parseSamplerParameter (
    const std::string& name, const JSON& data, const std::optional<JSON>& defvalue
) {
    const auto textureName = data.find ("default");
    constexpr std::string_view prefix = "g_Texture";
    size_t index = 0;
    const char* digits = name.data () + std::min (name.size (), prefix.size ());
    const char* nameEnd = name.data () + name.size ();

    if (const auto slot = std::from_chars (digits, nameEnd, index);
	!name.starts_with (prefix) || slot.ec != std::errc () || slot.ptr != nameEnd) {
	sLog.error ("Cannot determine texture slot for ", name, " in shader ", this->m_file);
	return;
    }

    this->discoverTextureCombo (index, data, defvalue);

    // an empty "default" (refract.frag's normal map) means no texture unless the effect supplies one, not a blank
    // asset lookup
    if (textureName != data.end () && textureName->is_string () && !textureName->get<std::string> ().empty ()) {
	this->m_defaultTextures.emplace (index, *textureName);
    }

    if (const auto formatCombo = data.find ("formatcombo");
	formatCombo != data.end () && formatCombo->is_boolean () && formatCombo->get<bool> ()) {
	this->m_formatComboSlots.insert (static_cast<int> (index));
    }

    if (const auto components = data.find ("components"); components != data.end () && components->is_array ()) {
	auto& combos = this->m_componentCombos[static_cast<int> (index)];

	for (const auto& component : *components) {
	    const auto componentCombo = component.is_object () ? component.find ("combo") : component.end ();
	    combos.push_back (
		componentCombo != component.end () && componentCombo->is_string () ? componentCombo->get<std::string> ()
										   : std::string ()
	    );
	}
    }
}

void ShaderUnit::parseParameterConfiguration (
    const std::string& type, const std::string& name, const std::string& content
) {
    const auto parsed = parseParameterMetadata (content);

    if (!parsed.has_value ()) {
	return;
    }

    const JSON& data = *parsed;
    const auto material = data.optional ("material");
    const auto defvalue = data.optional ("default");

    if (isSamplerType (type)) {
	this->parseSamplerParameter (name, data, defvalue);
	return;
    }

    auto parameter = makeValueParameter (type, defvalue);

    if (parameter == nullptr) {
	sLog.error ("Unknown parameter type: ", type, " for ", name, " in shader ", this->m_file);
	return;
    }

    // a parameter that names no material has nothing to be found by and goes with this call
    if (material.has_value ()) {
	parameter->setIdentifierName (*material);
	parameter->setName (name);
	parameter->setInDegrees (data.optional ("conversion", std::string ()) == "rad2deg");

	this->m_parameters.push_back (parameter.get ());
	this->m_ownedParameters.push_back (std::move (parameter));
    }
}

const ComboMap& ShaderUnit::getCombos () const { return this->m_combos; }

const ComboMap& ShaderUnit::getDiscoveredCombos () const { return this->m_discoveredCombos; }

bool ShaderUnit::declaresCombo (const std::string& name) const { return this->m_usedCombos.contains (name); }

void ShaderUnit::releaseSources () {
    for (const char* identifier : { "MORPHING" }) {
	this->m_referenced.emplace (identifier, this->refersTo (identifier));
    }

    this->m_released = true;
    std::string ().swap (this->m_content);
    std::string ().swap (this->m_preprocessed);
    std::string ().swap (this->m_final);
}

bool ShaderUnit::refersTo (const std::string& identifier) const {
    if (this->m_released) {
	const auto it = this->m_referenced.find (identifier);

	return it != this->m_referenced.end () && it->second;
    }

    for (size_t at = this->m_preprocessed.find (identifier); at != std::string::npos;
	 at = this->m_preprocessed.find (identifier, at + 1)) {
	const size_t end = at + identifier.size ();

	if ((at == 0 || !isWordChar (this->m_preprocessed[at - 1]))
	    && (end == this->m_preprocessed.size () || !isWordChar (this->m_preprocessed[end]))) {
	    return true;
	}
    }

    return false;
}

uint64_t ShaderUnit::getFileDigest () const {
    if (!this->m_fileDigest.has_value ()) {
	if (this->m_released) {
	    sLog.exception ("Shader ", this->m_file, " was hashed after its sources were released");
	}

	this->m_fileDigest = WallpaperEngine::Data::Utils::fnv1a (this->m_content);
    }

    return *this->m_fileDigest;
}

void ShaderUnit::linkToUnit (const ShaderUnit* unit) { this->m_link = unit; }

void ShaderUnit::feedGeometryStage () { this->m_feedsGeometry = true; }

void ShaderUnit::drawModel () { this->m_drawsModel = true; }

const ShaderUnit* ShaderUnit::getLinkedUnit () const { return this->m_link; }

namespace {
const Regex& varyingArrayDeclaration () {
    static const Regex declaration (
	R"(\b(?:varying|out)[ \t]+(?:(?:lowp|mediump|highp|flat|smooth)[ \t]+)?[A-Za-z_]\w*[ \t]+([A-Za-z_]\w*)[ \t]*\[([^\]\n]+)\][ \t]*;)"
    );

    return declaration;
}

bool mayDeclareVaryingArray (const std::string& text) {
    if (text.find ('[') == std::string::npos
	|| (text.find ("varying") == std::string::npos && text.find ("out ") == std::string::npos)) {
	return false;
    }

    for (size_t position = 0; position < text.size ();) {
	size_t end = text.find ('\n', position);
	end = end == std::string::npos ? text.size () : end;

	const std::string_view line (text.data () + position, end - position);

	if (line.find ('[') != std::string_view::npos
	    && (line.find ("varying") != std::string_view::npos || line.find ("out") != std::string_view::npos)) {
	    return true;
	}

	position = end + 1;
    }

    return false;
}

template <typename Rule> size_t rewriteVaryingLengths (std::string& text, Rule&& rule) {
    return rewriteMatches (text, varyingArrayDeclaration (), [&rule] (const auto& match) -> std::optional<Edit> {
	const std::optional<int> length = rule (match);

	if (!length.has_value ()) {
	    return std::nullopt;
	}

	const auto from = static_cast<size_t> (match.position (2));

	return Edit { from, from + static_cast<size_t> (match.length (2)), std::to_string (*length) };
    });
}
}

void ShaderUnit::trimVaryingArrays () {
    if (this->m_type != GLSLContext::UnitType_Vertex || !mayDeclareVaryingArray (this->m_final)) {
	return;
    }

    static const std::unordered_map<std::string, std::string> noMacros;
    std::optional<std::unordered_map<std::string, std::string>> macros;

    const auto macrosFor = [&] (const bool needed) -> const std::unordered_map<std::string, std::string>& {
	if (!needed) {
	    return noMacros;
	}

	if (!macros.has_value ()) {
	    macros = objectMacros (this->m_final);
	}

	return *macros;
    };

    rewriteVaryingLengths (this->m_final, [&] (const auto& match) -> std::optional<int> {
	const std::string name = match[1].str ();
	const std::string length = match[2].str ();
	const bool named
	    = std::ranges::any_of (length, [] (const unsigned char c) { return std::isalpha (c) || c == '_'; });
	const auto declared = ConstantExpression (length, macrosFor (named)).evaluate ();

	// only the arrays that can fill the varying slots: GL gives every element of a vec3 array a location
	if (!declared.has_value () || *declared < 17.0) {
	    return std::nullopt;
	}

	const auto highest = highestArrayIndex (
	    this->m_final, name, static_cast<size_t> (match.position (0) + match.length (0)), macrosFor (true)
	);

	if (!highest.has_value () || *highest < 0 || *highest + 1 >= static_cast<int> (*declared)) {
	    return std::nullopt;
	}

	this->m_trimmedVaryingArrays[name] = *highest + 1;
	sLog.out (
	    "Cut varying array ", name, " of ", this->m_file, " from ", static_cast<int> (*declared), " to ",
	    *highest + 1, " elements"
	);

	return *highest + 1;
    });
}

void ShaderUnit::applyVaryingLengths (const std::map<std::string, int>& sizes) {
    if (sizes.empty () || !mayDeclareVaryingArray (this->m_final)) {
	return;
    }

    // the vertex unit decides, the fragment shader declares the same length
    const size_t count = rewriteVaryingLengths (this->m_final, [&sizes] (const auto& match) -> std::optional<int> {
	const auto found = sizes.find (match[1].str ());

	return found == sizes.end () ? std::nullopt : std::optional<int> (found->second);
    });

    if (count != 0) {
	sLog.out ("Gave the varying arrays of ", this->m_file, " the lengths its vertex unit cut them to");
    }
}

const std::map<std::string, int>& ShaderUnit::getTrimmedVaryingArrays () const { return this->m_trimmedVaryingArrays; }

void ShaderUnit::writeCompileHeader () {
    this->m_final = SHADER_HEADER (this->m_file);
    const int scan = scanCompat (this->m_preprocessed);
    this->m_final += minMaxCompat (scan);

    // GLSL has no log10, a macro would mangle shaders that define their own, so only add it when missing
    if ((scan & DEFINES_LOG10) == 0) {
	this->m_final += "#define log10(x) (log2(x) * 0.301029995663981)\n";
    }

    if (this->m_feedsGeometry) {
	this->m_final += "// outputs renamed for the geometry stage\n";
    }

    if (this->m_type == GLSLContext::UnitType_Fragment) {
	this->m_final += FRAGMENT_SHADER_DEFINES;
    } else if (this->m_type == GLSLContext::UnitType_Geometry) {
	this->m_final += GEOMETRY_SHADER_DEFINES;
    } else {
	this->m_final += VERTEX_SHADER_DEFINES;
    }
}

void ShaderUnit::defineCombos () {
    std::set<std::string> addedCombos;

    // the first spelling of a name wins, combos are matched by their uppercase name
    const auto define = [&] (const std::string& name, const int value) {
	if (addedCombos.insert (name).second) {
	    this->m_final += DEFINE_COMBO (name, value);
	}
    };
    const auto defineAll = [&] (const auto& combos) {
	for (const auto& [name, value] : combos) {
	    std::string uppercase;
	    std::ranges::transform (name, std::back_inserter (uppercase), ::toupper);

	    define (uppercase, value);
	}
    };

    defineAll (this->m_overrideCombos);
    defineAll (this->m_combos);
    defineAll (this->m_discoveredCombos);

    if (this->m_link != nullptr) {
	defineAll (this->m_link->getCombos ());
	defineAll (this->m_link->getDiscoveredCombos ());
    }

    // a sampler marked formatcombo whose texture is not known yet reads as the plain format (0): fur4 calls
    // ConvertTextureFormat (TEX8FORMAT, ...) without a condition. CPass sets the real format and builds again
    for (const int slot : this->m_formatComboSlots) {
	define ("TEX" + std::to_string (slot) + "FORMAT", 0);
    }
}

// the key the rewritten text is kept under: those passes only read what is in the key (plus the defines for geometry),
// so permutations share results
std::string ShaderUnit::compatKey () const {
    const std::string type = std::to_string (this->m_type) + (this->m_feedsGeometry ? "g" : "")
	+ (this->m_drawsModel ? "m" : "") + (this->ditheredCoverage () ? "c" : "");
    std::string comboKey;

    if (this->m_type == GLSLContext::UnitType_Geometry) {
	for (const auto& [name, value] : this->m_combos) {
	    comboKey += name;
	    comboKey += '=';
	    comboKey += std::to_string (value);
	    comboKey += '\x1f';
	}
    }

    return sourceDigest (
	{ type, this->m_type == GLSLContext::UnitType_Geometry ? std::string_view (this->m_final) : std::string_view (),
	  comboKey, this->m_preprocessed,
	  this->m_link != nullptr ? std::string_view (this->m_link->m_preprocessed) : std::string_view () }
    );
}

std::string ShaderUnit::rewriteForGlsl () const {
    LWE_ZONE ("unit compat rewrites");

    using Rewrite = std::string (ShaderUnit::*) (std::string) const;
    static constexpr Rewrite rewrites[] = {
	&ShaderUnit::applyHlslTangentFlipCompatibility,
	&ShaderUnit::applyHlslRefractionOffsetCompatibility,
	&ShaderUnit::applyReflectionOffsetCompatibility,
	&ShaderUnit::applyPuppetFrameCompatibility,
	&ShaderUnit::applyPuppetShadowCompatibility,
	&ShaderUnit::applyPackedFloatArrayCompatibility,
	&ShaderUnit::applyHlslAttributeCompatibility,
	&ShaderUnit::applyNonConstantGlobalConstCompatibility,
	&ShaderUnit::applyLinkedVaryingCompatibility,
	&ShaderUnit::applyNarrowFragmentVaryingCompatibility,
	&ShaderUnit::applyFragmentTexCoordCompatibility,
	&ShaderUnit::applyFragmentVaryingShadowCompatibility,
	&ShaderUnit::applyVectorTruncationCompatibility,
	&ShaderUnit::applyFloatConditionCompatibility,
	&ShaderUnit::applyBoolArithmeticCompatibility,
	&ShaderUnit::applyNonConstantConstCompatibility,
	&ShaderUnit::applyConstFunctionReturnCompatibility,
	&ShaderUnit::applyFragmentPositionCompatibility,
	&ShaderUnit::applyVectorBraceInitializerCompatibility,
	&ShaderUnit::applyEffectMatrixFlipCompatibility,
	&ShaderUnit::applyVertexPositionFlipCompatibility,
	&ShaderUnit::applyMacroRedefinitionCompatibility,
	&ShaderUnit::applyUniformAssignmentCompatibility,
	&ShaderUnit::applyScalarVectorInitializerCompatibility,
	&ShaderUnit::applyNegationCompatibility,
	&ShaderUnit::applyBoolOperandCompatibility,
	&ShaderUnit::applyScalarVectorComparisonCompatibility,
	&ShaderUnit::applyVectorOperandNarrowingCompatibility,
	&ShaderUnit::applyVertexVaryingInitCompatibility,
	&ShaderUnit::applyModelClipFlipCompatibility,
	&ShaderUnit::applyCoverageDitherCompatibility,
    };

    std::string compat = this->m_type == GLSLContext::UnitType_Geometry
	? this->applyGeometryDialect (this->m_preprocessed)
	: this->applyGeometryOutputNames (this->m_preprocessed);

    for (const Rewrite rewrite : rewrites) {
	compat = (this->*rewrite) (std::move (compat));
    }

    return compat;
}

const std::string& ShaderUnit::compile () {
    if (this->m_released) {
	sLog.exception ("Shader ", this->m_file, " was compiled after its sources were released");
    }

    if (!this->m_final.empty ()) {
	return this->m_final;
    }

    LWE_ZONE_TEXT ("unit compile", this->m_file);
    static SourceMemo<std::string> compatCache (MEMO_BYTES);

    this->writeCompileHeader ();
    this->defineCombos ();

    const std::string cacheKey = this->compatKey ();

    // whichever way the rewritten text was found, what depends on the resolved #if chain happens last
    const auto finish = [this] (const std::string& compat) -> const std::string& {
	this->m_final = resolveConditionals (std::move (this->m_final), compat);
	this->trimVaryingArrays ();

	return this->m_final;
    };

    if (auto cached = compatCache.find (cacheKey)) {
	return finish (*cached);
    }

    // the rewrites only change with a rebuild, so a run after the first one reads them back
    const std::string diskKey = std::string ("compat " LWE_SHADER_CACHE_ID) + '\0' + cacheKey;

    if (auto stored = ShaderCache::get ().loadText ("compat", diskKey); stored.has_value ()) {
	compatCache.insert (cacheKey, *stored, stored->size ());

	return finish (*stored);
    }

    const std::string compat = this->rewriteForGlsl ();

    compatCache.insert (cacheKey, compat, compat.size ());
    ShaderCache::get ().storeText ("compat", diskKey, compat);

    return finish (compat);
}

const std::vector<Variables::ShaderVariable*>& ShaderUnit::getParameters () const { return this->m_parameters; }
const TextureMap& ShaderUnit::getTextures () const { return this->m_defaultTextures; }

const std::set<int>& ShaderUnit::getFormatComboSlots () const { return this->m_formatComboSlots; }

const std::map<int, std::vector<std::string>>& ShaderUnit::getComponentCombos () const {
    return this->m_componentCombos;
}
