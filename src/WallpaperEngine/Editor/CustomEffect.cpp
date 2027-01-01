#include "CustomEffect.h"

#include <algorithm>
#include <cctype>
#include <regex>
#include <stdexcept>

#include "AssetJson.h"
#include "ShaderAnnotations.h"
#include "StyledJsonWriter.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"

using nlohmann::json;

namespace WallpaperEngine::Editor::CustomEffect {
namespace {
    std::string renamed (const std::string& path, const std::string& key, const std::string& folder) {
	const size_t slash = path.find_last_of ("/\\");
	const size_t at = slash == std::string::npos ? 0 : slash + 1;

	return path.compare (at, key.size (), key) == 0 ? path.substr (0, at) + folder + path.substr (at + key.size ())
							: path;
    }

    std::vector<uint8_t> bytesOf (const std::string& text) { return { text.begin (), text.end () }; }

    std::string shaderText (
	const std::string& source, const std::vector<std::string>& own, const std::string& key,
	const std::string& folder
    ) {
	static const std::regex INCLUDE (R"re(^#include\s*"([^"]*)"(.*)$)re");
	static const std::regex UNIFORM (R"(^uniform\s.*//\s*$)");
	constexpr size_t LONGEST_INCLUDE = 1000;
	std::string out;
	size_t from = 0;

	while (from < source.size ()) {
	    const size_t end = std::min (source.find ('\n', from), source.size ());
	    std::string line = source.substr (from, end - from);
	    std::smatch match;

	    from = end + 1;

	    if (line.ends_with ('\r')) {
		line.pop_back ();
	    }

	    if (line.size () <= LONGEST_INCLUDE && std::regex_match (line, match, INCLUDE)) {
		const std::string included = match[1];

		if (std::find (own.begin (), own.end (), "shaders/" + included) != own.end ()) {
		    line = "#include \"" + renamed (included, key, folder) + "\"" + match[2].str ();
		}
	    } else if (
		auto uniform = annotatedLine (line, UNIFORM); uniform && hasString (uniform->annotation, "default")
	    ) {
		const std::string before = uniform->annotation["default"].get<std::string> ();

		if (const std::string after = renamed (before, key, folder); after != before) {
		    uniform->annotation["default"] = after;
		    line = uniform->head[0] + uniform->annotation.dump ();
		}
	    }

	    out += line + "\r\n";
	}

	return out;
    }
}

std::string folderOf (const std::string& name) {
    std::string out;

    for (const char c : name) {
	const auto byte = static_cast<unsigned char> (c);

	out += byte < 128 && std::isalnum (byte) != 0 ? static_cast<char> (std::tolower (byte)) : '_';
    }

    return out;
}

Made duplicate (const Files& files, const std::string& file, const std::string& name) {
    const auto source = files.find (file);

    if (source == files.end ()) {
	throw std::runtime_error ("Failed reading effect data from " + file + ".");
    }

    json definition = parseAssetJson (source->second);
    const std::string key = stringField (definition, "replacementkey", "");
    const std::string folder = folderOf (name);

    if (key.empty ()) {
	throw std::runtime_error ("Effect data out of date.");
    }

    definition["name"] = name;
    definition.erase ("description");
    definition.erase ("preview");
    definition["group"] = "localeffects";
    definition["editable"] = true;
    definition["replacementkey"] = folder;

    std::vector<std::string> own;

    if (definition.contains ("dependencies") && definition["dependencies"].is_array ()) {
	for (json& dependency : definition["dependencies"]) {
	    if (dependency.is_string ()) {
		own.push_back (dependency.get<std::string> ());
		dependency = renamed (own.back (), key, folder);
	    }
	}
    }

    if (definition.contains ("passes") && definition["passes"].is_array ()) {
	for (json& pass : definition["passes"]) {
	    if (hasString (pass, "material")) {
		pass["material"] = renamed (pass["material"].get<std::string> (), key, folder);
	    }
	}
    }

    Made made;

    made.file = "effects/" + folder + "/effect.json";
    made.files[made.file] = bytesOf (writeStyled (definition));

    for (const auto& [path, bytes] : files) {
	if (path == file) {
	    continue;
	}

	const std::string target = renamed (path, key, folder);

	if (path.starts_with ("materials/") && path.ends_with (".json")) {
	    json material = parseAssetJson (bytes);

	    if (material.contains ("passes") && material["passes"].is_array ()) {
		for (json& pass : material["passes"]) {
		    if (hasString (pass, "shader")) {
			pass["shader"] = renamed (pass["shader"].get<std::string> (), key, folder);
		    }

		    if (pass.is_object () && pass.contains ("textures") && pass["textures"].is_array ()) {
			for (json& texture : pass["textures"]) {
			    if (texture.is_string ()) {
				texture = renamed (texture.get<std::string> (), key, folder);
			    }
			}
		    }
		}
	    }

	    made.files[target] = bytesOf (writeStyled (material));
	} else if (path.starts_with ("shaders/")) {
	    made.files[target] = bytesOf (shaderText (std::string (bytes.begin (), bytes.end ()), own, key, folder));
	} else {
	    made.files[target] = bytes;
	}
    }

    return made;
}

bool isCustom (const json& definition) { return boolField (definition, "editable", false); }

std::vector<std::string> shadersOf (const json& definition) {
    std::vector<std::string> out;

    for (const json& dependency : listField (definition, "dependencies")) {
	if (dependency.is_string () && dependency.get<std::string> ().starts_with ("shaders/")) {
	    out.push_back (dependency.get<std::string> ());
	}
    }

    return out;
}
}
