#include "EffectPackager.h"

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <optional>
#include <regex>
#include <stdexcept>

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

	if (extension == ".png" || extension == ".jpg" || extension == ".jpeg") {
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
	    files[target.generic_string ()] = compileTexture (texture, textureOptionsFromJson (settings));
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
    std::optional<std::string>
    readEffectFile (const fs::path& assets, const std::string& name, const std::string& path) {
	if (!staysInside (path)) {
	    return std::nullopt;
	}

	if (auto text = tryReadText (assets / "effects" / name / path)) {
	    return text;
	}

	return tryReadText (assets / path);
    }

    void forEachEffectShader (
	const fs::path& assets, const std::string& name, std::initializer_list<const char*> extensions,
	const std::function<void (size_t pass, const std::string& source)>& visit
    ) {
	const auto definitionText = tryReadText (assets / "effects" / name / "effect.json");

	if (!definitionText || !plainName (name)) {
	    return;
	}

	const json definition = parseAssetJson (*definitionText);
	const auto passes = definition.value ("passes", json::array ());

	for (size_t pass = 0; pass < passes.size (); pass++) {
	    if (!passes[pass].contains ("material") || !passes[pass]["material"].is_string ()) {
		continue;
	    }

	    const auto materialText = readEffectFile (assets, name, passes[pass]["material"].get<std::string> ());

	    if (!materialText) {
		continue;
	    }

	    const json material = parseAssetJson (*materialText);

	    for (const auto& materialPass : material.value ("passes", json::array ())) {
		if (!hasString (materialPass, "shader")) {
		    continue;
		}

		for (const char* extension : extensions) {
		    if (const auto shader = readEffectFile (
			    assets, name, "shaders/" + materialPass["shader"].get<std::string> () + extension
			)) {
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
	    constant.label = annotation.value ("label", std::string ());
	    constant.key = constant.label.empty () ? annotation["material"].get<std::string> () : constant.label;
	    constant.defaultValue = annotation.contains ("default") ? annotation["default"] : json ();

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

std::vector<Constant> constants (const fs::path& assets, const std::string& name) {
    std::vector<Constant> out;

    forEachEffectShader (assets, name, { ".vert", ".frag" }, [&out] (size_t pass, const std::string& source) {
	addConstants (source, pass, out);
    });

    return out;
}

namespace {
    void addMaskSlots (const std::string& source, size_t pass, std::vector<MaskSlot>& out) {
	static const std::regex sampler (
	    R"(^[ \t]*uniform[ \t]+sampler2D[ \t]+g_Texture(\d+)[ \t]*;[ \t]*//[ \t]*(\{.*\})[ \t]*$)"
	);

	for (const auto& line : sourceLines (source)) {
	    std::smatch match;

	    if (!std::regex_match (line, match, sampler)) {
		continue;
	    }

	    const json annotation = json::parse (match[2].str (), nullptr, false);
	    const std::string mode
		= annotation.is_object () ? annotation.value ("mode", std::string ()) : std::string ();

	    if (mode != "opacitymask" && mode != "rgbmask" && mode != "flowmask" && mode != "depth") {
		continue;
	    }

	    MaskSlot slot;

	    slot.pass = pass;
	    slot.slot = static_cast<size_t> (std::stoul (match[1].str ()));
	    slot.label = annotation.value ("label", std::string ());
	    slot.mode = mode;
	    slot.defaultTexture = annotation.value ("default", std::string ());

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
    std::vector<MaskSlot> out;

    forEachEffectShader (assets, name, { ".frag" }, [&out] (size_t pass, const std::string& source) {
	addMaskSlots (source, pass, out);
    });

    return out;
}

Effect makeEffect (const fs::path& assets, const std::string& name) {
    const fs::path folder = assets / "effects" / name;
    const fs::path definitionPath = folder / "effect.json";

    if (!plainName (name) || !fs::exists (definitionPath)) {
	throw std::runtime_error ("no effect called " + name);
    }

    const auto bytes = readBytes (definitionPath);
    const json definition = parseAssetJson (bytes);
    Effect effect;
    json passes = json::array ();

    for (size_t i = 0; i < definition.value ("passes", json::array ()).size (); i++) {
	passes.push_back (json::object ());
    }

    effect.entry = { { "file", "effects/" + name + "/effect.json" },
		     { "name", titleOf (name) },
		     { "passes", passes },
		     { "visible", true } };

    // the definition goes in as strict JSON (a few of the assets' copies have comments or a trailing comma)
    const std::string strict = writeStyled (definition);

    effect.files["effects/" + name + "/effect.json"] = std::vector<uint8_t> (strict.begin (), strict.end ());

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

	const auto variants = definition.value ("variants", json::array ());

	for (size_t i = 0; i < variants.size (); i++) {
	    std::string label = "variant " + std::to_string (i + 1);
	    const std::string preview = variants[i].value ("preview", std::string ());
	    const size_t slash = preview.find ('/');

	    if (preview.starts_with ("preview_") && slash != std::string::npos) {
		label = preview.substr (8, slash - 8);
	    }

	    PresetVariant found { name,  i,
				  label, definition.value ("name", std::string ()),
				  {},    definition.value ("description", std::string ()),
				  {} };

	    if (definition.contains ("options") && definition["options"].contains ("droplistOptions")) {
		for (const auto& option : definition["options"]["droplistOptions"]) {
		    if (option.value ("value", -1) == static_cast<int> (i)) {
			found.labelKey = option.value ("label", std::string ());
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
    const fs::path folder = assets / "presets" / name;

    if (!plainName (name) || !fs::exists (folder / "preset.json")) {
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
}
