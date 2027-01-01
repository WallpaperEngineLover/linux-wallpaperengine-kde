#include "EffectPackager.h"

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <optional>
#include <regex>
#include <stdexcept>

#include "WallpaperEngine/Data/Utils/JsonDepth.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/FileIo.h"
#include "WallpaperEngine/Editor/PathSafety.h"
#include "WallpaperEngine/Editor/ShaderAnnotations.h"
#include "WallpaperEngine/Editor/StyledJsonWriter.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"
#include "WallpaperEngine/Media/CoverImage.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace WallpaperEngine::Editor::EffectPackager {
namespace {
    void addDependency (
	const fs::path& source, const std::string& path, std::map<std::string, std::vector<uint8_t>>& files
    ) {
	const std::string extension = Data::Utils::lowerExtension (path);

	if (extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".tga") {
	    const auto image = Media::loadCoverImage (source);

	    if (!image) {
		throw std::runtime_error ("cannot decode " + source.string ());
	    }

	    TextureImage texture;

	    texture.width = image->width;
	    texture.height = image->height;
	    texture.rgba = image->rgba;

	    fs::path options = source;

	    options.replace_extension (".tex-json");

	    json settings = json::object ();

	    if (fs::exists (options)) {
		settings = parseAssetJson (readBytes (options));
	    }

	    fs::path target = path;

	    target.replace_extension (".tex");
	    files[target.generic_string ()]
		= compileTexture (texture, withSource (textureOptionsFromJson (settings), readBytes (source)));
	} else if (extension != ".tex-json") {
	    files[path] = readBytes (source);
	}
    }

    // a dependency path from a list: a string, or an object with a `file`; nothing for anything that could leave the
    // package
    std::optional<std::string> dependencyPath (const json& entry) {
	const json& value = entry.is_object () && entry.contains ("file") ? entry["file"] : entry;

	if (!value.is_string ()) {
	    return std::nullopt;
	}

	const std::string path = value.get<std::string> ();

	if (!staysInside (path)) {
	    return std::nullopt;
	}

	return path;
    }

    // "shake" -> "Shake", "waterripple" -> "Waterripple": the effect's title in the editor is a translation key, so the
    // name is made from the folder
    std::string titleOf (const std::string& name) {
	std::string title = name;

	if (!title.empty ()) {
	    title[0] = static_cast<char> (std::toupper (static_cast<unsigned char> (title[0])));
	}

	return title;
    }
}

std::vector<std::string> listEffects (const fs::path& assets) {
    std::vector<std::string> names;
    std::error_code failure;

    for (const auto& entry : fs::directory_iterator (assets / "effects", failure)) {
	if (entry.is_directory () && fs::exists (entry.path () / "effect.json")) {
	    names.push_back (entry.path ().filename ().string ());
	}
    }

    std::sort (names.begin (), names.end ());

    return names;
}

namespace {
    // a damaged file of an effect leaves out what it describes, as in the original's editor
    json readDefinition (const Reader& read, const std::string& path) {
	const auto text = read (path);

	try {
	    return text ? parseAssetJson (*text) : json ();
	} catch (const json::exception&) {
	    return {};
	}
    }

    void forEachEffectShader (
	const Reader& read, const std::string& file, std::initializer_list<const char*> extensions,
	const std::function<void (size_t pass, const std::string& source)>& visit
    ) {
	const json definition = readDefinition (read, file);
	const json& passes = listField (definition, "passes");

	for (size_t pass = 0; pass < passes.size (); pass++) {
	    if (!hasString (passes[pass], "material")) {
		continue;
	    }

	    const json material = readDefinition (read, passes[pass]["material"].get<std::string> ());

	    for (const auto& materialPass : listField (material, "passes")) {
		if (!hasString (materialPass, "shader")) {
		    continue;
		}

		for (const char* extension : extensions) {
		    if (const auto shader
			= read ("shaders/" + materialPass["shader"].get<std::string> () + extension)) {
			visit (pass, *shader);
		    }
		}
	    }
	}
    }

    void addConstants (const std::string& source, size_t pass, std::vector<Constant>& out) {
	for (const auto& line : sourceLines (source)) {
	    const auto uniform = uniformAnnotation (line);

	    if (!uniform || !uniform->annotation.contains ("material")
		|| !uniform->annotation["material"].is_string ()) {
		continue;
	    }

	    const json& annotation = uniform->annotation;
	    Constant constant;

	    constant.pass = pass;
	    constant.glslType = uniform->type;
	    constant.label = stringField (annotation, "label");
	    constant.key = annotation["material"].get<std::string> ();
	    constant.defaultValue = annotation.contains ("default") ? annotation["default"] : json ();
	    constant.color = stringField (annotation, "type", "") == "color";
	    constant.attachable = boolField (annotation, "attachmentproject", false);
	    constant.attachmentAngle = stringField (annotation, "attachmentangles", "");

	    if (annotation.contains ("range") && annotation["range"].is_array () && annotation["range"].size () == 2
		&& annotation["range"][0].is_number () && annotation["range"][1].is_number ()) {
		constant.hasRange = true;
		constant.minimum = annotation["range"][0].get<double> ();
		constant.maximum = annotation["range"][1].get<double> ();
	    }

	    // a stage that declares the same constant again (vertex and fragment) is listed once, a later declaration
	    // fills in what the first lacked
	    const auto known = std::find_if (out.begin (), out.end (), [&constant] (const Constant& other) {
		return other.pass == constant.pass && other.key == constant.key;
	    });

	    if (known == out.end ()) {
		out.push_back (std::move (constant));
	    } else {
		if (!known->hasRange && constant.hasRange) {
		    known->hasRange = true;
		    known->minimum = constant.minimum;
		    known->maximum = constant.maximum;
		}

		if (known->defaultValue.is_null ()) {
		    known->defaultValue = constant.defaultValue;
		}
	    }
	}
    }
}

Reader assetReader (const fs::path& assets, const std::string& file) {
    return [assets, file,
	    folder = fs::path (file).parent_path ()] (const std::string& path) -> std::optional<std::string> {
	if (!staysInside (path) || !staysInside (file)) {
	    return std::nullopt;
	}

	if (path != file) {
	    if (auto text = tryReadText (assets / folder / path)) {
		return text;
	    }
	}

	return tryReadText (assets / path);
    };
}

std::vector<Constant> constants (const fs::path& assets, const std::string& name) {
    const std::string file = "effects/" + name + "/effect.json";

    return plainName (name) ? constants (assetReader (assets, file), file) : std::vector<Constant> {};
}

std::vector<Constant> constants (const Reader& read, const std::string& file) {
    std::vector<Constant> out;

    forEachEffectShader (read, file, { ".vert", ".frag" }, [&out] (size_t pass, const std::string& source) {
	addConstants (source, pass, out);
    });

    return out;
}

namespace {
    void addTextureSlots (const std::string& source, size_t pass, std::vector<MaskSlot>& out) {
	static const std::regex sampler (
	    R"(^[ \t]*uniform[ \t]+sampler2D[ \t]+g_Texture(\d{1,4})[ \t]*;[ \t]*//[ \t]*$)"
	);

	for (const auto& line : sourceLines (source)) {
	    const auto found = annotatedLine (line, sampler);

	    if (!found) {
		continue;
	    }

	    const json& annotation = found->annotation;
	    const std::string mode = stringField (annotation, "mode");
	    const std::string label = stringField (annotation, "label");
	    const bool painted = mode == "opacitymask" || mode == "rgbmask" || mode == "flowmask" || mode == "depth";

	    if (boolField (annotation, "hidden", false) || (!painted && label.empty ())) {
		continue;
	    }

	    MaskSlot slot;

	    slot.pass = pass;
	    slot.slot = static_cast<size_t> (std::stoul (found->head[1]));
	    slot.label = label;
	    slot.mode = painted ? mode : "";
	    slot.defaultTexture = stringField (annotation, "default");
	    slot.textureScale = intField (annotation, "painttexturescale", 0);

	    const bool known = std::any_of (out.begin (), out.end (), [&slot] (const MaskSlot& other) {
		return other.pass == slot.pass && other.slot == slot.slot;
	    });

	    if (!known) {
		out.push_back (std::move (slot));
	    }
	}
    }
}

std::vector<MaskSlot> maskSlots (const fs::path& assets, const std::string& name) {
    const std::string file = "effects/" + name + "/effect.json";

    return plainName (name) ? maskSlots (assetReader (assets, file), file) : std::vector<MaskSlot> {};
}

std::vector<MaskSlot> textureSlots (const Reader& read, const std::string& file) {
    std::vector<MaskSlot> out;

    forEachEffectShader (read, file, { ".frag" }, [&out] (size_t pass, const std::string& source) {
	addTextureSlots (source, pass, out);
    });

    return out;
}

std::vector<MaskSlot> maskSlots (const Reader& read, const std::string& file) {
    auto out = textureSlots (read, file);

    std::erase_if (out, [] (const MaskSlot& slot) { return slot.mode.empty (); });

    return out;
}

std::pair<int, int> maskSize (int width, int height, int textureScale) {
    if (textureScale > 0) {
	return { std::max (8, width / textureScale), std::max (8, height / textureScale) };
    }

    if ((width <= 512 && height <= 512) || width <= 32 || height <= 32) {
	return { width, height };
    }

    const int part = width > 1920 && (width > 4096 || height > 4096) && height > 1080 ? 4 : 2;

    return { width / part, height / part };
}

const std::vector<std::pair<std::string, int>>& pictureBlendModes () {
    static const std::vector<std::pair<std::string, int>> modes {
	{ "normal", 0 },         { "add", 31 },          { "tint", 30 },       { "darken", 1 },
	{ "multiply", 2 },       { "color_burn", 3 },    { "linear_burn", 4 }, { "darker_color", 5 },
	{ "lighten", 6 },        { "screen", 7 },        { "color_dodge", 8 }, { "linear_dodge", 9 },
	{ "lighter_color", 10 }, { "overlay", 11 },      { "soft_light", 12 }, { "hard_light", 13 },
	{ "vivid_light", 14 },   { "linear_light", 15 }, { "pin_light", 16 },  { "diffuse_light", 32 },
	{ "hard_mix", 17 },      { "difference", 18 },   { "exclusion", 19 },  { "subtract", 20 },
	{ "reflect", 21 },       { "glow", 22 },         { "phoenix", 23 },    { "average", 24 },
	{ "negation", 25 },      { "hue", 26 },          { "saturation", 27 }, { "color", 28 },
	{ "luminosity", 29 },
    };

    return modes;
}

std::vector<Combo> combos (const Reader& read, const std::string& file) {
    static const std::string MARK = "// [COMBO]";
    std::vector<Combo> out;

    forEachEffectShader (read, file, { ".vert", ".frag" }, [&out] (size_t pass, const std::string& source) {
	for (const auto& line : sourceLines (source)) {
	    const size_t at = line.find (MARK);
	    const std::string text = at == std::string::npos ? std::string () : line.substr (at + MARK.size ());
	    const json annotation
		= text.empty () || Data::Utils::nestsTooDeep (text) ? json () : json::parse (text, nullptr, false);

	    if (!annotation.is_object () || !hasString (annotation, "material") || !hasString (annotation, "combo")) {
		continue;
	    }

	    Combo combo;

	    combo.pass = pass;
	    combo.key = annotation["combo"].get<std::string> ();
	    combo.label = annotation["material"].get<std::string> ();
	    combo.defaultValue = intField (annotation, "default", 0);

	    if (stringField (annotation, "type", "") == "imageblending") {
		for (const auto& [name, mode] : pictureBlendModes ()) {
		    combo.options.emplace_back ("ui_editor_blending_" + name, mode);
		}
	    } else if (!annotation.contains ("options")) {
		combo.options = { { "Off", 0 }, { "On", 1 } };
	    } else if (annotation["options"].is_object ()) {
		for (const auto& [label, value] : annotation["options"].items ()) {
		    if (value.is_number_integer ()) {
			combo.options.emplace_back (label, value.get<int> ());
		    }
		}

		std::stable_sort (combo.options.begin (), combo.options.end (), [] (const auto& a, const auto& b) {
		    return a.second < b.second;
		});
	    }

	    if (std::none_of (out.begin (), out.end (), [&combo] (const Combo& other) {
		    return other.pass == combo.pass && other.key == combo.key;
		})) {
		out.push_back (std::move (combo));
	    }
	}
    });

    return out;
}

Effect makeEffect (const fs::path& assets, const std::string& name) {
    if (!plainName (name)) {
	throw std::runtime_error ("no effect called " + name);
    }

    return makeEffectFile (assets, "effects/" + name + "/effect.json");
}

Effect makeEffectFile (const fs::path& assets, const std::string& file) {
    const auto inside = dependencyPath (file);
    const fs::path definitionPath = assets / inside.value_or ("");
    const fs::path folder = definitionPath.parent_path ();
    const std::string name = folder.filename ().string ();

    if (!inside || definitionPath.filename () != "effect.json" || !fs::exists (definitionPath)) {
	throw std::runtime_error ("no effect called " + name);
    }

    const auto bytes = readBytes (definitionPath);
    const json definition = parseAssetJson (bytes);
    Effect effect;
    json passes = json::array ();

    for (size_t i = 0; i < definition.value ("passes", json::array ()).size (); i++) {
	passes.push_back (json::object ());
    }

    effect.entry = { { "file", file }, { "name", titleOf (name) }, { "passes", passes }, { "visible", true } };

    // the definition goes in as strict JSON (a few of the assets' copies have comments or a trailing comma)
    const std::string strict = writeStyled (definition);

    effect.files[file] = std::vector<uint8_t> (strict.begin (), strict.end ());

    for (const auto& dependency : definition.value ("dependencies", json::array ())) {
	const auto path = dependencyPath (dependency);

	if (!path) {
	    continue;
	}

	fs::path source = folder / *path;

	if (!fs::exists (source)) {
	    source = assets / *path;
	}

	if (fs::exists (source)) {
	    addDependency (source, *path, effect.files);
	}
    }

    return effect;
}

std::vector<PresetVariant> listPresetVariants (const fs::path& assets) {
    std::vector<PresetVariant> out;
    std::error_code failure;
    std::vector<std::string> names;

    for (const auto& entry : fs::directory_iterator (assets / "presets", failure)) {
	if (entry.is_directory () && fs::exists (entry.path () / "preset.json")) {
	    names.push_back (entry.path ().filename ().string ());
	}
    }

    std::sort (names.begin (), names.end ());

    for (const auto& name : names) {
	json definition;

	try {
	    definition = parseAssetJson (readBytes (assets / "presets" / name / "preset.json"));
	} catch (const std::exception&) {
	    continue;
	}

	const json& variants = listField (definition, "variants");

	for (size_t i = 0; i < variants.size (); i++) {
	    std::string label = "variant " + std::to_string (i + 1);
	    const std::string preview = stringField (variants[i], "preview");
	    const size_t slash = preview.find ('/');

	    if (preview.starts_with ("preview_") && slash != std::string::npos) {
		label = preview.substr (8, slash - 8);
	    }

	    PresetVariant found {
		name, i, label, stringField (definition, "name"), {}, stringField (definition, "description"), {}
	    };

	    if (const json* options = objectAt (definition, { "options" })) {
		for (const json& option : listField (*options, "droplistOptions")) {
		    if (intField (option, "value", -1) == static_cast<int> (i)) {
			found.labelKey = stringField (option, "label");
		    }
		}
	    }

	    if (slash != std::string::npos) {
		found.previewFolder = "presets/" + name + "/" + preview.substr (0, slash);
	    }

	    out.push_back (std::move (found));
	}
    }

    return out;
}

Preset makePreset (const fs::path& assets, const std::string& name, size_t variant) {
    if (!plainName (name)) {
	throw std::runtime_error ("no preset called " + name);
    }

    return makePresetFolder (assets, "presets/" + name, variant);
}

Preset makePresetFolder (const fs::path& assets, const std::string& inside, size_t variant) {
    const fs::path folder = assets / dependencyPath (inside).value_or ("");
    const std::string name = folder.filename ().string ();

    if (!dependencyPath (inside) || !fs::exists (folder / "preset.json")) {
	throw std::runtime_error ("no preset called " + name);
    }

    const json definition = parseAssetJson (readBytes (folder / "preset.json"));
    const auto variants = definition.value ("variants", json::array ());

    if (variant >= variants.size ()) {
	throw std::runtime_error ("preset " + name + " has no variant " + std::to_string (variant));
    }

    Preset preset;

    for (const auto& object : variants[variant].value ("objects", json::array ())) {
	preset.objects.push_back (object);
    }

    for (const auto& dependency : variants[variant].value ("dependencies", json::array ())) {
	const auto path = dependencyPath (dependency);

	if (!path) {
	    continue;
	}

	const fs::path source = folder / *path;

	if (fs::exists (source)) {
	    addDependency (source, *path, preset.files);

	    continue;
	}

	const fs::path wanted (*path);

	if (wanted.filename () == "effect.json" && wanted.parent_path ().parent_path () == "effects") {
	    for (auto& [file, bytes] : makeEffect (assets, wanted.parent_path ().filename ().string ()).files) {
		preset.files[file] = std::move (bytes);
	    }

	    continue;
	}

	if (fs::exists (assets / *path)) {
	    addDependency (assets / *path, *path, preset.files);

	    continue;
	}

	throw std::runtime_error ("the preset needs " + *path + ", which is not in " + folder.string ());
    }

    return preset;
}

void addFile (const fs::path& source, const std::string& path, std::map<std::string, std::vector<uint8_t>>& files) {
    addDependency (source, path, files);
}
}
