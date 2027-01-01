#include "ShaderSnippets.h"

#include <algorithm>
#include <regex>

#include "ShaderAnnotations.h"

namespace WallpaperEngine::Editor::ShaderSnippets {
namespace {
    constexpr const char* COMBO = "// [COMBO]";

    // the text goes below the blocks that come before its own, with an empty line around it
    std::string inserted (const std::string& shader, const std::string& text, const std::vector<std::string>& blocks) {
	if (shader.find (text) != std::string::npos) {
	    return shader;
	}

	auto lines = sourceLines (shader);

	if (lines.empty () || shader.ends_with ('\n')) {
	    lines.emplace_back ();
	}

	const auto has = [&lines] (size_t line, const std::string& what) {
	    return line < lines.size () && lines[line].find (what) != std::string::npos;
	};
	const auto empties = [&lines] (size_t line) {
	    while (line + 1 < lines.size () && lines[line].empty ()) {
		line++;
	    }

	    return line;
	};
	size_t line = 0;

	for (const auto& block : blocks) {
	    line = empties (line);

	    while (has (line, block)) {
		line++;
	    }
	}

	std::string out = lines.front ().empty () ? "" : "\n";

	out += text + (line + 1 < lines.size () && lines[line].empty () ? "\n" : "\n\n");

	return insertAt (lines, line, out);
    }

    Entry engineValue (const std::string& type, const std::string& name) { return { name, { type, name, {} } }; }
}

const std::vector<Group>& constants () {
    static const std::vector<Group> groups = [] {
	Group general { "General", {} };
	Group view { "View", {} };
	Group texture { "Texture Info", {} };
	Group audio { "Audio", {} };

	for (const auto& [type, name] :
	     std::vector<std::pair<const char*, const char*>> { { "float", "g_Alpha" },
								{ "vec3", "g_Color" },
								{ "vec4", "g_Color4" },
								{ "float", "g_Time" },
								{ "float", "g_Daytime" },
								{ "vec2", "g_PointerPosition" },
								{ "vec2", "g_PointerPositionLast" },
								{ "vec2", "g_TexelSize" },
								{ "vec2", "g_TexelSizeHalf" },
								{ "vec3", "g_Screen" },
								{ "vec2", "g_ParallaxPosition" } }) {
	    general.entries.push_back (engineValue (type, name));
	}

	for (const char* name : { "g_EyePosition", "g_ViewForward", "g_ViewRight", "g_ViewUp", "g_OrientationForward",
				  "g_OrientationRight", "g_OrientationUp" }) {
	    view.entries.push_back (engineValue ("vec3", name));
	}

	for (const char* name :
	     { "g_ModelMatrix", "g_ModelMatrixInverse", "g_ViewProjectionMatrix", "g_ModelViewProjectionMatrix",
	       "g_ModelViewProjectionMatrixInverse", "g_NormalModelMatrix", "g_EffectModelMatrix",
	       "g_EffectModelViewProjectionMatrix", "g_EffectModelViewProjectionMatrixInverse",
	       "g_EffectTextureProjectionMatrix", "g_EffectTextureProjectionMatrixInverse", "g_LayerModelMatrix" }) {
	    view.entries.push_back (engineValue (std::string (name) == "g_NormalModelMatrix" ? "mat3" : "mat4", name));
	}

	for (int i = 0; i < SAMPLERS; i++) {
	    const std::string name = "g_Texture" + std::to_string (i);

	    texture.entries.push_back (engineValue ("vec4", name + "Resolution"));
	    texture.entries.push_back (engineValue ("vec4", name + "Rotation"));
	    texture.entries.push_back (engineValue ("vec2", name + "Translation"));
	}

	for (const char* size : { "16", "32", "64" }) {
	    for (const char* side : { "Left", "Right" }) {
		audio.entries.push_back (
		    engineValue ("float", std::string ("g_AudioSpectrum") + size + side + "[" + size + "]")
		);
	    }
	}

	return std::vector<Group> { general, view, texture, audio };
    }();

    return groups;
}

const std::vector<Entry>& variables () {
    static const std::vector<Entry> entries {
	{ "Slider Float", { "float", "u_userNewSlider", R"({"material":"My new slider","default":1,"range":[0,1]})" } },
	{ "Slider Int",
	  { "float", "u_userNewIntSlider", R"({"material":"My new slider","int":true,"default":0,"range":[0,10]})" } },
	{ "Linked Sliders",
	  { "vec2", "u_userNewLinkedSliders",
	    R"({"material":"My new linked sliders","linked":true,"default":"0.5 0.5","range":[0,1]})" } },
	{ "Color Picker",
	  { "vec3", "u_userNewColor", R"({"material":"My new color","type":"color","default":"1 1 1"})" } },
	{ "UV Position Picker",
	  { "vec2", "u_userNewPosition", R"({"material":"My new position","position":true,"default":"0.5 0.5"})" } },
	{ "Knob",
	  { "float", "u_userNewRotation",
	    R"({"material":"My rotation","default":3.14159265358,"direction":true,"conversion":"rad2deg"})" } },
    };

    return entries;
}

const std::vector<Entry>& samplers () {
    static const std::vector<Entry> entries {
	{ "Basic Texture", { "sampler2D", {}, R"({"label":"ui_editor_properties_image"})" } },
	{ "Mask, Single Channel (red)",
	  { "sampler2D",
	    {},
	    R"({"label":"ui_editor_properties_opacity","mode":"opacitymask","paintdefaultcolor":"0 0 0 1"})" } },
	{ "Flow Direction (red, green)",
	  { "sampler2D",
	    {},
	    R"({"label":"ui_editor_properties_flow_map","mode":"flowmask","default":"util/noflow"})" } },
	{ "Uniform Noise (red, green, blue, alpha)",
	  { "sampler2D", {}, R"({"label":"ui_editor_properties_noise","default":"util/uniform_256"})" } },
	{ "Perlin Noise (red, green, blue, alpha)",
	  { "sampler2D", {}, R"({"label":"ui_editor_properties_perlin_noise","default":"util/perlin_256"})" } },
    };

    return entries;
}

const std::vector<std::pair<std::string, std::string>>& combos () {
    static const std::string start
	= R"({"material":"My Combo Name","combo":"USERCOMBOIDENTIFIER","type":"options","default":0)";
    static const std::vector<std::pair<std::string, std::string>> entries {
	{ "Combo - Checkbox", start + "}" },
	{ "Combo - 2 Options", start + R"(,"options":{"Option A":0,"Option B":1}})" },
	{ "Combo - 3 Options", start + R"(,"options":{"Option A":0,"Option B":1,"Option C":2}})" },
    };

    return entries;
}

std::string addInclude (const std::string& shader, const std::string& file) {
    return inserted (shader, "#include \"" + file + "\"", { COMBO, "#include" });
}

std::string addUniform (const std::string& shader, const Uniform& uniform) {
    return inserted (
	shader,
	"uniform " + uniform.type + " " + uniform.name + ";"
	    + (uniform.annotation.empty () ? "" : " // " + uniform.annotation),
	{ COMBO, "#include", "uniform" }
    );
}

std::string addCombo (const std::string& shader, const std::string& annotation) {
    return inserted (shader, std::string (COMBO) + " " + annotation, { COMBO });
}

std::optional<std::string> addSampler (const std::string& shader, const std::string& annotation) {
    static const std::regex TEXTURE (R"(g_Texture(\d{1,4}))");
    int free = 0;

    for (std::sregex_iterator match (shader.begin (), shader.end (), TEXTURE), end; match != end; ++match) {
	free = std::max (free, std::stoi ((*match)[1].str ()) + 1);
    }

    if (free >= SAMPLERS) {
	return std::nullopt;
    }

    return addUniform (shader, { "sampler2D", "g_Texture" + std::to_string (free), annotation });
}
}
