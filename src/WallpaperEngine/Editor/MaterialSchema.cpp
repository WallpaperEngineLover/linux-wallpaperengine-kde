#include "MaterialSchema.h"
#include "AssetJson.h"
#include "FileIo.h"
#include "PathSafety.h"
#include "ShaderAnnotations.h"
#include "WallpaperEngine/Data/Utils/WordChar.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <regex>
#include <sstream>

namespace WallpaperEngine::Editor::MaterialSchema {
using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {
    int intOf (const json& value) {
	if (value.is_boolean ()) {
	    return value.get<bool> () ? 1 : 0;
	}

	return value.is_number () ? static_cast<int> (value.get<double> ()) : 0;
    }

    void addCombo (const json& annotation, std::vector<Combo>& out) {
	if (!hasString (annotation, "combo")) {
	    return;
	}

	Combo combo;

	combo.name = annotation["combo"].get<std::string> ();

	for (const Combo& known : out) {
	    if (known.name == combo.name) {
		return;
	    }
	}

	combo.label = stringField (annotation, "material", combo.name);
	combo.defaultValue = annotation.contains ("default") ? intOf (annotation["default"]) : 0;

	if (annotation.contains ("options") && annotation["options"].is_object ()) {
	    for (const auto& [label, value] : annotation["options"].items ()) {
		combo.options.emplace_back (label, intOf (value));
	    }
	}

	if (annotation.contains ("require") && annotation["require"].is_object ()) {
	    combo.require = annotation["require"];
	}

	out.push_back (std::move (combo));
    }

    void addTexture (int slot, const json& annotation, Schema& schema) {
	const auto known
	    = std::find_if (schema.textures.begin (), schema.textures.end (), [slot] (const Texture& other) {
		  return other.slot == slot;
	      });

	if (known != schema.textures.end ()) {
	    return;
	}

	Texture texture;

	texture.slot = slot;
	texture.label = stringField (annotation, "label", stringField (annotation, "material"));
	texture.defaultTexture = stringField (annotation, "default");
	texture.combo = stringField (annotation, "combo");
	texture.hidden = boolField (annotation, "hidden");

	for (const auto& component : listField (annotation, "components")) {
	    texture.components.emplace_back (stringField (component, "label"), stringField (component, "combo"));
	}

	if (annotation.contains ("require") && annotation["require"].is_object ()) {
	    texture.require = annotation["require"];
	}

	schema.textures.push_back (std::move (texture));
    }

    void addConstant (const UniformAnnotation& uniform, Schema& schema) {
	const json& annotation = uniform.annotation;
	Constant constant;

	constant.uniform = uniform.name;
	constant.key = annotation["material"].get<std::string> ();
	constant.label = stringField (annotation, "label", constant.key);
	constant.glslType = uniform.type;
	constant.defaultValue = annotation.contains ("default") ? annotation["default"] : json ();
	constant.group = stringField (annotation, "group");
	constant.hidden = boolField (annotation, "hidden");

	if (annotation.contains ("range") && annotation["range"].is_array () && annotation["range"].size () == 2
	    && annotation["range"][0].is_number () && annotation["range"][1].is_number ()) {
	    constant.hasRange = true;
	    constant.minimum = annotation["range"][0].get<double> ();
	    constant.maximum = annotation["range"][1].get<double> ();
	}

	if (annotation.contains ("require") && annotation["require"].is_object ()) {
	    constant.require = annotation["require"];
	}

	const auto known
	    = std::find_if (schema.constants.begin (), schema.constants.end (), [&constant] (const Constant& other) {
		  return other.key == constant.key;
	      });

	if (known == schema.constants.end ()) {
	    schema.constants.push_back (std::move (constant));

	    return;
	}

	if (known->group.empty ()) {
	    known->group = constant.group;
	}

	if (!known->hasRange && constant.hasRange) {
	    known->hasRange = true;
	    known->minimum = constant.minimum;
	    known->maximum = constant.maximum;
	}

	if (known->label == known->key && constant.label != constant.key) {
	    known->label = constant.label;
	}

	if (known->require.empty () && !constant.require.empty ()) {
	    known->require = constant.require;
	}
    }

    void read (const std::string& source, Schema& schema) {
	static const std::regex comboLine (R"(^[ \t]*//[ \t]*\[COMBO\][ \t]*$)");
	static const std::regex slotName (R"(^g_Texture(\d{1,4})$)");

	for (const auto& line : sourceLines (source)) {
	    if (const auto combo = annotatedLine (line, comboLine)) {
		addCombo (combo->annotation, schema.combos);

		continue;
	    }

	    const auto uniform = uniformAnnotation (line);

	    if (!uniform) {
		continue;
	    }

	    // a combo can hang on a uniform too (`"combo": "NORMALMAP"` of a map)
	    addCombo (uniform->annotation, schema.combos);

	    std::smatch slot;

	    if (uniform->type.starts_with ("sampler") && std::regex_match (uniform->name, slot, slotName)) {
		addTexture (std::stoi (slot.str (1)), uniform->annotation, schema);
	    } else if (uniform->annotation.contains ("material") && uniform->annotation["material"].is_string ()) {
		addConstant (*uniform, schema);
	    }
	}
    }
}

Schema describe (const fs::path& assets, const std::string& shader) {
    Schema schema;

    if (!plainName (shader)) {
	return schema;
    }

    for (const char* extension : { ".vert", ".frag" }) {
	const fs::path path = assets / "shaders" / (shader + extension);

	if (fs::exists (path)) {
	    read (readText (path), schema);
	}
    }

    std::stable_sort (schema.textures.begin (), schema.textures.end (), [] (const Texture& a, const Texture& b) {
	return a.slot < b.slot;
    });

    return schema;
}

namespace {
    // the value of a preprocessor condition: identifiers are combos or earlier defines (0 when unknown), `defined (X)`,
    // numbers, ! && || == != < > <= >= + - and parentheses
    struct Condition {
	const std::map<std::string, int>& values;
	std::vector<std::string> tokens;
	size_t at = 0;

	Condition (const std::string& text, const std::map<std::string, int>& known) : values (known) {
	    size_t i = 0;

	    while (i < text.size ()) {
		const char c = text[i];

		if (std::isspace (static_cast<unsigned char> (c))) {
		    i++;
		} else if (Data::Utils::isWordChar (c)) {
		    size_t end = i;

		    while (end < text.size () && Data::Utils::isWordChar (text[end])) {
			end++;
		    }

		    tokens.push_back (text.substr (i, end - i));
		    i = end;
		} else if (
		    i + 1 < text.size () && std::string ("&&||==!=<=>=").find (text.substr (i, 2)) != std::string::npos
		    && (c == '&' || c == '|' || c == '=' || c == '!' || c == '<' || c == '>')
		) {
		    tokens.push_back (text.substr (i, 2));
		    i += 2;
		} else {
		    tokens.emplace_back (1, c);
		    i++;
		}
	    }
	}

	bool accept (const char* token) {
	    if (at < tokens.size () && tokens[at] == token) {
		at++;

		return true;
	    }

	    return false;
	}

	long primary () {
	    if (accept ("(")) {
		const long inner = orExpression ();

		accept (")");

		return inner;
	    }

	    if (accept ("!")) {
		return primary () == 0 ? 1 : 0;
	    }

	    if (accept ("-")) {
		return -primary ();
	    }

	    if (at >= tokens.size ()) {
		return 0;
	    }

	    const std::string token = tokens[at++];

	    if (token == "defined") {
		const bool paren = accept ("(");
		const std::string name = at < tokens.size () ? tokens[at++] : std::string ();

		if (paren) {
		    accept (")");
		}

		return values.count (name) > 0 ? 1 : 0;
	    }

	    if (std::isdigit (static_cast<unsigned char> (token[0]))) {
		return std::strtol (token.c_str (), nullptr, 0);
	    }

	    const auto found = values.find (token);

	    return found == values.end () ? 0 : found->second;
	}

	long sum () {
	    long left = primary ();

	    while (true) {
		if (accept ("+")) {
		    left += primary ();
		} else if (accept ("-")) {
		    left -= primary ();
		} else {
		    return left;
		}
	    }
	}

	long comparison () {
	    long left = sum ();

	    while (true) {
		if (accept ("==")) {
		    left = left == sum ();
		} else if (accept ("!=")) {
		    left = left != sum ();
		} else if (accept ("<=")) {
		    left = left <= sum ();
		} else if (accept (">=")) {
		    left = left >= sum ();
		} else if (accept ("<")) {
		    left = left < sum ();
		} else if (accept (">")) {
		    left = left > sum ();
		} else {
		    return left;
		}
	    }
	}

	long andExpression () {
	    long left = comparison ();

	    while (accept ("&&")) {
		const long right = comparison ();

		left = left != 0 && right != 0;
	    }

	    return left;
	}

	long orExpression () {
	    long left = andExpression ();

	    while (accept ("||")) {
		const long right = andExpression ();

		left = left != 0 || right != 0;
	    }

	    return left;
	}
    };

    std::vector<std::string> identifiers (const std::string& text) {
	std::vector<std::string> out;
	size_t i = 0;

	while (i < text.size ()) {
	    if (std::isalpha (static_cast<unsigned char> (text[i])) || text[i] == '_') {
		size_t end = i;

		while (end < text.size () && Data::Utils::isWordChar (text[end])) {
		    end++;
		}

		out.push_back (text.substr (i, end - i));
		i = end;
	    } else if (std::isdigit (static_cast<unsigned char> (text[i]))) {
		while (i < text.size () && (std::isalnum (static_cast<unsigned char> (text[i])) || text[i] == '.')) {
		    i++;
		}
	    } else {
		i++;
	    }
	}

	return out;
    }

    struct Scan {
	const fs::path& folder;
	std::map<std::string, int> values;
	std::set<std::string> used;
	std::map<std::string, std::vector<std::string>> macros;
	int depth = 0;
	// a file that includes itself several times would otherwise be read once per path of the include tree
	int reads = 0;

	void file (const std::string& name) {
	    const fs::path path = folder / name;

	    if (depth > 8 || ++reads > 256 || name.empty () || name[0] == '/' || name.find ("..") != std::string::npos
		|| !fs::exists (path)) {
		return;
	    }

	    depth++;
	    run (readText (path));
	    depth--;
	}

	struct Level {
	    bool live;
	    bool taken;
	    bool parent;
	};

	static bool active (const std::vector<Level>& stack) { return stack.empty () || stack.back ().live; }

	void run (const std::string& source) {
	    std::vector<Level> stack;
	    std::istringstream lines (source);
	    std::string line;

	    while (std::getline (lines, line)) {
		while (!line.empty () && (line.back () == '\r' || line.back () == ' ' || line.back () == '\t')) {
		    line.pop_back ();
		}

		const size_t start = line.find_first_not_of (" \t");

		if (start == std::string::npos) {
		    continue;
		}

		const size_t comment = line.find ("//");

		if (comment != std::string::npos) {
		    line.erase (comment);
		}

		const std::string text = line.substr (start);

		if (text.empty () || text[0] != '#') {
		    if (active (stack) && !text.starts_with ("uniform")) {
			for (const std::string& name : identifiers (text)) {
			    used.insert (name);
			}
		    }

		    continue;
		}

		directive (stack, text.substr (1));
	    }
	}

	void directive (std::vector<Level>& stack, const std::string& text) {
	    const size_t word = text.find_first_not_of (" \t");
	    const size_t wordEnd = text.find_first_of (" \t(", word);
	    const std::string name = word == std::string::npos
		? std::string ()
		: text.substr (word, wordEnd == std::string::npos ? std::string::npos : wordEnd - word);
	    const std::string rest = wordEnd == std::string::npos ? std::string () : text.substr (wordEnd);
	    const bool parent = active (stack);

	    if (name == "if") {
		const bool now = parent && Condition (rest, values).orExpression () != 0;

		stack.push_back ({ now, now, parent });
	    } else if (name == "ifdef" || name == "ifndef") {
		const auto names = identifiers (rest);
		const bool defined = !names.empty () && values.count (names[0]) > 0;
		const bool now = parent && (name == "ifdef" ? defined : !defined);

		stack.push_back ({ now, now, parent });
	    } else if (name == "elif" && !stack.empty ()) {
		Level& level = stack.back ();
		const bool now = level.parent && !level.taken && Condition (rest, values).orExpression () != 0;

		level.live = now;
		level.taken = level.taken || now;
	    } else if (name == "else" && !stack.empty ()) {
		Level& level = stack.back ();

		level.live = level.parent && !level.taken;
		level.taken = true;
	    } else if (name == "endif" && !stack.empty ()) {
		stack.pop_back ();
	    } else if (name == "define" && parent) {
		define (rest);
	    } else if (name == "include" && parent) {
		include (rest);
	    }
	}

	void define (const std::string& rest) {
	    const auto names = identifiers (rest);

	    if (names.empty ()) {
		return;
	    }

	    const std::string body = rest.substr (rest.find (names[0]) + names[0].size ());
	    const auto words = identifiers (body);

	    macros[names[0]] = words;
	    values[names[0]] = words.empty () && body.find_first_not_of (" \t") == std::string::npos
		? 1
		: static_cast<int> (std::strtol (body.c_str (), nullptr, 0));
	}

	void include (const std::string& rest) {
	    const size_t open = rest.find ('"');
	    const size_t close = rest.find ('"', open == std::string::npos ? 0 : open + 1);

	    if (open != std::string::npos && close != std::string::npos) {
		file (rest.substr (open + 1, close - open - 1));
	    }
	}
    };
}

std::set<std::string>
usedUniforms (const fs::path& assets, const std::string& shader, const std::map<std::string, int>& combos) {
    std::set<std::string> out;

    if (!plainName (shader)) {
	return out;
    }

    const fs::path folder = assets / "shaders";

    for (const char* extension : { ".vert", ".frag" }) {
	Scan scan { folder, combos, {}, {}, 0 };

	scan.file (shader + extension);

	// a macro that is read stands for what it names, repeatedly (a macro made of macros)
	for (bool grew = true; grew;) {
	    grew = false;

	    for (const auto& [name, words] : scan.macros) {
		if (scan.used.count (name) > 0) {
		    for (const std::string& word : words) {
			grew = scan.used.insert (word).second || grew;
		    }
		}
	    }
	}

	out.insert (scan.used.begin (), scan.used.end ());
    }

    return out;
}

bool satisfied (const json& require, const std::map<std::string, int>& values) {
    if (!require.is_object ()) {
	return true;
    }

    for (const auto& [name, wanted] : require.items ()) {
	const auto found = values.find (name);

	if ((found == values.end () ? 0 : found->second) != intOf (wanted)) {
	    return false;
	}
    }

    return true;
}

std::vector<std::vector<std::pair<std::string, std::string>>> blendingsOf (const std::string& shader) {
    static const std::set<std::string> ALL
	= { "generic4", "foliage4", "fur4", "chroma4", "billboard4", "genericparticle", "genericropeparticle" };
    static const std::set<std::string> IMAGES = { "genericimage", "genericimage2", "genericimage3", "genericimage4" };

    std::vector<std::vector<std::pair<std::string, std::string>>> groups
	= { { { "normal", "ui_editor_properties_normal" },
	      { "translucent", "ui_editor_properties_translucent" },
	      { "additive", "ui_editor_properties_additive" },
	      { "alphatocoverage", "ui_editor_properties_alpha_to_coverage" } } };

    if (ALL.count (shader) > 0) {
	groups.push_back (
	    { { "screen", "ui_editor_blending_screen" },
	      { "multiply", "ui_editor_blending_multiply" },
	      { "subtractive", "ui_editor_blending_subtractive" },
	      { "exclusion", "ui_editor_blending_exclusion" },
	      { "modulate2x", "ui_editor_blending_modulate2x" },
	      { "negativetint", "ui_editor_blending_negativetint" },
	      { "inversemultiply", "ui_editor_blending_inversemultiply" },
	      { "modulatedadditive", "ui_editor_blending_modulatedadditive" } }
	);
	groups.push_back ({ { "lighten", "ui_editor_blending_lighten" }, { "darken", "ui_editor_blending_darken" } });
    } else if (IMAGES.count (shader) > 0) {
	groups.push_back (
	    { { "subtractive", "ui_editor_blending_subtractive" },
	      { "lighten", "ui_editor_blending_lighten" },
	      { "darken", "ui_editor_blending_darken" } }
	);
    }

    return groups;
}

bool writesDepth (const std::string& blending) { return blending == "normal" || blending == "alphatocoverage"; }

bool castsShadow (const std::string& shader, const std::map<std::string, int>& values) {
    if (shader == "billboard4") {
	const auto sprite = values.find ("SPRITE");

	return sprite == values.end () || sprite->second == 0;
    }

    return shader == "generic4" || shader == "foliage4" || shader == "fur4" || shader == "chroma4";
}

std::string blankMaterial (const std::string& shader) {
    // the editor's first write keeps the keys in this order, later edits write them sorted
    return "{\r\n\t\"passes\" : \r\n\t[\r\n\t\t{\r\n\t\t\t\"shader\" : " + json (shader).dump ()
	+ ",\r\n\t\t\t\"depthtest\" : \"enabled\",\r\n\t\t\t\"depthwrite\" : \"enabled\",\r\n\t\t\t\"cullmode\" : "
	  "\"normal\"\r\n\t\t}\r\n\t]\r\n}\r\n";
}
}
