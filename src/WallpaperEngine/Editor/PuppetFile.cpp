#include "PuppetFile.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <locale>
#include <map>
#include <set>
#include <sstream>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/euler_angles.hpp>
#undef GLM_ENABLE_EXPERIMENTAL

#include "AssetJson.h"
#include "ObjectTemplates.h"
#include "PuppetCompiler.h"
#include "StyledJsonWriter.h"
#include "WallpaperEngine/Data/Utils/Fnv1a.h"

using nlohmann::json;

namespace WallpaperEngine::Editor::PuppetFile {
namespace {
    constexpr const char* OWN = "lwe";
    constexpr const char* CURRENT = "PUED0003";
    constexpr float SAME_PLACE = 0.000001f;

    using Rename = std::function<int (int)>;

    json* listIn (json& node, const char* key) {
	return node.is_object () && node.contains (key) && node[key].is_array () ? &node[key] : nullptr;
    }

    void renameNumber (json& node, const char* key, const Rename& name) {
	if (hasInteger (node, key)) {
	    node[key] = name (node[key].get<int> ());
	}
    }

    void renameText (json& node, const char* key, const Rename& name) {
	if (hasString (node, key)) {
	    node[key] = std::to_string (
		name (static_cast<int> (std::strtol (node[key].get<std::string> ().c_str (), nullptr, 10)))
	    );
	}
    }

    void renameIndices (json& node, const Rename& name) {
	if (!hasString (node, "indices")) {
	    return;
	}

	std::istringstream before (node["indices"].get<std::string> ());
	std::string text;

	for (int bone = 0; before >> bone;) {
	    text += (text.empty () ? "" : " ") + std::to_string (std::max (name (bone), 0));
	}

	node["indices"] = text;
    }

    template <typename Visit> void each (json& node, const char* key, const Visit& visit) {
	if (json* list = listIn (node, key)) {
	    for (json& one : *list) {
		if (one.is_object ()) {
		    visit (one);
		}
	    }
	}
    }

    // `parent`, `iksets` and the joints in it are positions in the file as well
    void renameBones (json& file, const Rename& name) {
	json& puppet = file["puppet"];
	const auto number
	    = [&name] (const char* key) { return [&name, key] (json& one) { renameNumber (one, key, name); }; };

	each (puppet, "bones", [&name] (json& bone) {
	    renameNumber (bone, "id", name);
	    each (bone, "blendrules", [&name] (json& rule) { renameText (rule, "target", name); });
	});
	each (puppet, "referencepose", number ("id"));
	each (puppet, "controllers", number ("id"));
	each (puppet, "weightislandhints", number ("boneid"));
	each (puppet, "weights", [&name] (json& one) { renameIndices (one, name); });
	each (puppet, "vertices", [&name] (json& one) { renameIndices (one, name); });
	each (puppet, "blendshapes", [&name] (json& shape) {
	    if (shape.contains ("settings")) {
		renameText (shape["settings"], "modifierbone", name);
	    }
	});
	each (file, "animations", [&] (json& clip) {
	    each (clip, "bones", number ("id"));
	    each (clip, "controllers", number ("id"));
	    each (clip, "blendrules", [&name] (json& rule) {
		renameNumber (rule, "id", name);
		renameNumber (rule, "target", name);
	    });
	});
	each (file, "poses", [&] (json& pose) {
	    each (pose, "bones", number ("id"));
	    each (pose, "controllers", number ("id"));
	});
    }

    void dropWithout (json& node, const char* list, std::initializer_list<const char*> bones) {
	if (json* entries = listIn (node, list)) {
	    std::erase_if (entries->get_ref<json::array_t&> (), [bones] (const json& entry) {
		return std::ranges::any_of (bones, [&entry] (const char* key) { return intField (entry, key, 0) < 0; });
	    });
	}
    }

    // what names a bone that is not there does nothing in the original
    void dropLostBones (json& file) {
	json& puppet = file["puppet"];

	dropWithout (puppet, "referencepose", { "id" });
	dropWithout (puppet, "controllers", { "id" });
	dropWithout (puppet, "weightislandhints", { "boneid" });
	each (file, "animations", [] (json& clip) {
	    dropWithout (clip, "bones", { "id" });
	    dropWithout (clip, "controllers", { "id" });
	    dropWithout (clip, "blendrules", { "id", "target" });
	});
	each (file, "poses", [] (json& pose) {
	    dropWithout (pose, "bones", { "id" });
	    dropWithout (pose, "controllers", { "id" });
	});
    }

    void shorten (json& bone, const char* key) {
	std::istringstream text (stringField (bone, key));
	float x = 0.0f, y = 0.0f, z = 0.0f;

	text.imbue (std::locale::classic ());

	if (text >> x >> y >> z) {
	    bone[key] = ObjectTemplates::compactVector3 (x, y, z);
	}
    }

    void movePoint (json& node, const char* key, const glm::vec2& by) {
	auto place = numbersField<float> (node, key);

	place.resize (3, 0.0f);
	node[key] = ObjectTemplates::compactVector3 (place[0] + by.x, place[1] + by.y, place[2]);
    }

    // without a key from frame 0 on the track starts at `start`, unless the bone moves as far by itself
    void moveKeys (json& track, float by, float own, float start) {
	bool any = false;

	if (track.is_array ()) {
	    for (json& key : track) {
		if (hasNumber (key, "value")) {
		    key["value"] = static_cast<float> (key["value"].get<double> ()) + by;
		    any = any || (hasNumber (key, "frame") && key["frame"].get<double> () >= 0.0);
		}
	    }
	}

	if (!any && std::abs (by - own) > SAME_PLACE) {
	    track = json::array ({ { { "frame", 0 }, { "value", by + start } } });
	}
    }

    struct RootMove {
	// against the picture's, in the bone's own turn
	glm::vec3 own {};
	glm::vec3 start { 0.0f };
	bool posed = false;
    };

    std::string poseText (const glm::mat4& pose) {
	std::string text;

	for (int i = 0; i < 16; i++) {
	    text += (i == 0 ? "" : " ") + ObjectTemplates::compactNumber (glm::value_ptr (pose)[i]);
	}

	return text;
    }

    void movePoses (json& puppet, std::map<int, RootMove>& roots) {
	each (puppet, "referencepose", [&roots] (json& pose) {
	    const auto root = roots.find (intField (pose, "id", -1));
	    const auto numbers = numbersField<float> (pose, "transform");

	    if (root == roots.end () || numbers.size () != 16) {
		return;
	    }

	    const glm::mat4 before = glm::make_mat4 (numbers.data ());

	    root->second.start = before[3];
	    root->second.posed = true;
	    pose["transform"] = poseText (glm::translate (glm::mat4 (1.0f), root->second.own) * before);
	});

	if (!puppet.contains ("referencepose") || puppet["referencepose"].is_null ()) {
	    puppet["referencepose"] = json::array ();
	}

	for (const auto& [id, root] : roots) {
	    if (!root.posed && puppet["referencepose"].is_array ()) {
		puppet["referencepose"].push_back (
		    { { "alpha", 1.0 },
		      { "id", id },
		      { "transform", poseText (glm::translate (glm::mat4 (1.0f), root.own)) } }
		);
	    }
	}
    }

    void moveClips (json& file, const std::map<int, RootMove>& roots, const glm::vec2& by) {
	each (file, "animations", [&] (json& clip) {
	    each (clip, "bones", [&] (json& bone) {
		const auto found = roots.find (intField (bone, "id", -1));

		if (found == roots.end ()) {
		    return;
		}

		const auto& [own, start, posed] = found->second;

		if (!bone.contains ("origin") || !bone["origin"].is_object ()) {
		    if (glm::all (glm::lessThan (glm::abs (glm::vec3 (by, 0.0f) - own), glm::vec3 (SAME_PLACE)))) {
			return;
		    }

		    bone["origin"] = json::object ();
		}

		moveKeys (bone["origin"]["c0"], by.x, own.x, start.x);
		moveKeys (bone["origin"]["c1"], by.y, own.y, start.y);

		if (std::abs (own.z) > SAME_PLACE) {
		    moveKeys (bone["origin"]["c2"], 0.0f, own.z, start.z);
		}
	    });
	});
    }

    // the poses and clips go the other way: what is shown stays where it was
    void moveGeometry (json& file, const glm::vec2& by) {
	json& puppet = file["puppet"];
	std::map<int, RootMove> roots;

	for (const char* key : { "vertices", "incompletevertices" }) {
	    each (puppet, key, [&by] (json& vertex) { movePoint (vertex, "position", by); });
	}

	each (puppet, "weights", [&by] (json& sample) { movePoint (sample, "localpos", by); });
	each (puppet, "bones", [&] (json& bone) {
	    movePoint (bone, "origin", by);

	    if (!hasInteger (bone, "id") || intField (bone, "parent", -1) != -1) {
		return;
	    }

	    auto angles = numbersField<float> (bone, "angles");

	    angles.resize (3, 0.0f);

	    const glm::mat4 turn = glm::eulerAngleZYX (angles[2], angles[1], angles[0]);

	    roots[intField (bone, "id", 0)].own = glm::vec3 (glm::inverse (turn) * glm::vec4 (-by, 0.0f, 0.0f));
	});

	if (!roots.empty ()) {
	    movePoses (puppet, roots);
	    moveClips (file, roots, -by);
	}
    }

    void scaleUvs (json& vertex, const glm::vec2& by) {
	if (const auto uv = numbersField<float> (vertex, "uvs"); uv.size () >= 2) {
	    vertex["uvs"] = ObjectTemplates::compactVector2 (uv[0] * by.x, uv[1] * by.y);
	}
    }

    bool holdsShapes (const json& groups, const glm::vec2& size) {
	const auto inside = [&size] (float x, float y) { return x >= 0.0f && y >= 0.0f && x <= size.x && y <= size.y; };

	for (const json& group : groups) {
	    for (const json& appearance : listField (group, "appearances")) {
		auto offset = numbersField<float> (appearance, "offset");

		offset.resize (2, 0.0f);

		for (const json& shape : listField (appearance, "shapes")) {
		    const json bounds = shape.value ("bounds", json::object ());
		    const auto x = static_cast<float> (intField (bounds, "x", 0));
		    const auto y = static_cast<float> (intField (bounds, "y", 0));
		    const auto right = x + static_cast<float> (intField (bounds, "width", 0));
		    const auto bottom = y + static_cast<float> (intField (bounds, "height", 0));

		    if (!inside (x, y) || !inside (right, bottom) || !inside (x - offset[0], y - offset[1])
			|| !inside (right - offset[0], bottom - offset[1])) {
			return false;
		    }
		}
	    }
	}

	return true;
    }

    bool holdsVertices (const json& puppet, const glm::vec2& old, const glm::vec2& size) {
	const auto margin = static_cast<float> (std::clamp (intField (puppet, "padding", 0), 0, 200));

	for (const char* key : { "vertices", "incompletevertices" }) {
	    for (const json& vertex : listField (puppet, key)) {
		const auto uv = numbersField<float> (vertex, "uvs");

		if (uv.size () < 2) {
		    return false;
		}

		const glm::vec2 place = glm::vec2 (uv[0], uv[1]) * old;

		if (glm::any (glm::lessThan (place, glm::vec2 (-margin)))
		    || glm::any (glm::greaterThan (place, size + margin))) {
		    return false;
		}
	    }
	}

	return true;
    }

    std::string digestOf (json file) {
	file.erase (OWN);

	return Data::Utils::fnv1aHex (file.dump (-1, ' ', false, json::error_handler_t::replace));
    }

    // the digest is of the file as it is read again: the writer shortens numbers
    json asRead (const json& file) { return json::parse (writeStyled (file)); }
}

std::string pathFor (const std::string& mdl) {
    return mdl.ends_with (".mdl") ? mdl.substr (0, mdl.size () - 4) + ".json" : mdl + ".json";
}

std::vector<int> bonesIds (std::vector<int> ids, size_t bones, int next) {
    std::set<int> used;

    ids.resize (bones, 0);
    next = std::max (next, 1);

    for (int& id : ids) {
	if (id <= 0 || !used.insert (id).second) {
	    id = 0;
	}
    }

    if (!used.empty ()) {
	next = std::max (next, *used.rbegin () + 1);
    }

    for (int& id : ids) {
	id = id == 0 ? next++ : id;
    }

    return ids;
}

json written (json source, const std::vector<int>& ids, const Picture& picture, const json& own) {
    renameBones (source, [&ids] (int bone) {
	return bone >= 0 && static_cast<size_t> (bone) < ids.size () ? ids[static_cast<size_t> (bone)] : ids.at (0);
    });

    json& puppet = source["puppet"];

    each (puppet, "bones", [] (json& bone) {
	if (intField (bone, "parent", -1) < 0) {
	    bone.erase ("parent");
	}

	if (intField (bone, "priority", 0) == 0) {
	    bone.erase ("priority");
	}

	if (!bone.contains ("priorityoffset")) {
	    bone["priorityoffset"] = 0;
	}

	shorten (bone, "origin");
	shorten (bone, "angles");
    });
    puppet["material"] = picture.material;
    puppet["texture"] = picture.texture;

    for (const auto& [key, value] :
	 { std::pair { "extrusion", json (false) }, std::pair { "extrusionscale", json (1.0) },
	   std::pair { "extrusionsmoothing", json (5) }, std::pair { "contours", json::array () } }) {
	if (!puppet.contains (key)) {
	    puppet[key] = value;
	}
    }

    for (const char* key :
	 { "blendshapes", "clippingmasks", "expressions", "vertexislands", "vertexuniqueid", "vertices" }) {
	if (!puppet.contains (key)) {
	    puppet[key] = nullptr;
	}
    }

    for (const char* key : { "animations", "poses" }) {
	if (!source.contains (key) || source[key].empty ()) {
	    source[key] = nullptr;
	}
    }

    source["materialbasedirectory"] = "";
    source["editor"]["width"] = picture.width;
    source["editor"]["height"] = picture.height;
    source["editor"]["referencewidth"] = picture.width;
    source["editor"]["referenceheight"] = picture.height;
    source["editor"]["textureorigin"] = ObjectTemplates::compactVector2 (
	static_cast<float> (picture.width) * -0.5f, static_cast<float> (picture.height) * 0.5f
    );

    if (!source.contains ("texturechannels")) {
	source["texturechannels"] = nullptr;
    }
    source = asRead (source);

    if (!own.is_null ()) {
	source[OWN] = own;
	source[OWN]["digest"] = digestOf (source);
    }

    return source;
}

json ownPart (const json& file) {
    if (!file.is_object () || !file.contains (OWN) || !file[OWN].is_object ()
	|| stringField (file[OWN], "digest") != digestOf (file)) {
	return nullptr;
    }

    json own = file[OWN];

    own.erase ("digest");

    return own;
}

std::vector<int> idsOf (const json& file) {
    std::vector<int> ids;

    if (const json* puppet = objectAt (file, { "puppet" }); puppet != nullptr && puppet->contains ("bones")) {
	for (const json& bone : (*puppet)["bones"]) {
	    ids.push_back (intField (bone, "id", 0));
	}
    }

    return ids;
}

json expressionFromBefore29 (json expression) {
    if (!expression.is_object ()) {
	return expression;
    }

    const auto whole = [&expression] (const char* key, int fallback) {
	const auto found = expression.find (key);

	return found != expression.end () && found->is_number () ? static_cast<int> (found->get<double> ()) : fallback;
    };
    const auto at = [] (const json& cell, const char* key) {
	return cell.contains (key) && cell[key].is_number () ? static_cast<int> (cell[key].get<double> ()) : 0;
    };
    const bool wide = whole ("dimensions", 1) != 1 || whole ("xmin", 0) != 0 || whole ("xmax", 1) != 1;
    const bool neutralKept = expression.contains ("modifydefault") && expression["modifydefault"] == json (true);
    json matrix = expression.value ("blendshapematrix", json ());

    if (!matrix.is_array () && expression.contains ("blendshapes") && expression["blendshapes"].is_object ()) {
	matrix = json::array ({ { { "x", 1 }, { "y", 0 }, { "blendshapes", expression["blendshapes"] } } });
    }

    expression.erase ("blendshapes");
    expression.erase ("modifydefault");

    if (!matrix.is_array ()) {
	return expression;
    }

    json cells = json::array ();
    json always = json::object ();

    for (json& cell : matrix) {
	if (!cell.is_object ()) {
	    continue;
	}

	if (at (cell, "x") != 0 || at (cell, "y") != 0 || (wide && neutralKept)) {
	    cells.push_back (std::move (cell));
	} else if (!wide && cell.contains ("blendshapes") && cell["blendshapes"].is_object ()) {
	    always.update (cell["blendshapes"]);
	}
    }

    if (!always.empty ()) {
	auto shown = std::ranges::find_if (cells, [&at] (const json& cell) {
	    return at (cell, "x") == 1 && at (cell, "y") == 0;
	});

	if (shown == cells.end ()) {
	    cells.push_back ({ { "x", 1 }, { "y", 0 }, { "blendshapes", json::object () } });
	    shown = std::prev (cells.end ());
	}

	json& shapes = (*shown)["blendshapes"];

	if (!shapes.is_object ()) {
	    shapes = json::object ();
	}

	for (const auto& [shape, weight] : always.items ()) {
	    if (!shapes.contains (shape)) {
		shapes[shape] = weight;
	    }
	}
    }

    expression["blendshapematrix"] = std::move (cells);

    return expression;
}

std::optional<json> resized (json file, int width, int height) {
    if (!file.is_object () || !file.contains ("editor") || objectAt (file, { "puppet" }) == nullptr) {
	return file;
    }

    json& editor = file["editor"];
    json& puppet = file["puppet"];
    const glm::vec2 old (intField (editor, "width", 0), intField (editor, "height", 0));
    const glm::vec2 size (width, height);

    if (old.x <= 0.0f || old.y <= 0.0f || width <= 0 || height <= 0 || old == size) {
	return file;
    }

    const glm::vec2 scale = old / size;
    const bool appearances = !listField (puppet, "appearancegroups").empty ();

    if (appearances) {
	if (glm::any (glm::lessThan (size, old))
	    && (!holdsShapes (puppet["appearancegroups"], size) || !holdsVertices (puppet, old, size))) {
	    return std::nullopt;
	}

	if (!hasString (editor, "textureorigin")) {
	    editor["textureorigin"] = ObjectTemplates::compactVector2 (old.x * -0.5f, old.y * 0.5f);
	}
    }

    editor["width"] = width;
    editor["height"] = height;

    const glm::vec2 by = glm::vec2 (old.x - size.x, size.y - old.y) * 0.5f;

    for (const char* key : { "vertices", "incompletevertices" }) {
	each (puppet, key, [&scale] (json& vertex) { scaleUvs (vertex, scale); });
    }

    if (appearances) {
	return file;
    }

    moveGeometry (file, by);

    return file;
}

json centred (json file) {
    if (!file.is_object () || !file.contains ("editor") || objectAt (file, { "puppet" }) == nullptr
	|| listField (file["puppet"], "appearancegroups").empty ()) {
	return file;
    }

    json& editor = file["editor"];
    const auto origin = numbersField<float> (editor, "textureorigin");
    const glm::vec2 corner (
	static_cast<float> (intField (editor, "width", 0)) * -0.5f,
	static_cast<float> (intField (editor, "height", 0)) * 0.5f
    );

    if (origin.size () < 2 || corner.x == 0.0f || corner.y == 0.0f || corner == glm::vec2 (origin[0], origin[1])) {
	return file;
    }

    moveGeometry (file, corner - glm::vec2 (origin[0], origin[1]));
    editor["textureorigin"] = ObjectTemplates::compactVector2 (corner.x, corner.y);

    return file;
}

json numbered (json file) {
    if (objectAt (file, { "puppet" }) == nullptr) {
	return nullptr;
    }

    const std::vector<int> ids = idsOf (file);
    std::map<int, int> place;

    // of two bones with one id the compiler takes the later one
    for (size_t i = 0; i < ids.size (); i++) {
	place[ids[i]] = static_cast<int> (i);
    }

    file.erase (OWN);
    renameBones (file, [&place] (int id) {
	const auto found = place.find (id);

	return found != place.end () ? found->second : -1;
    });

    for (size_t i = 0; i < ids.size (); i++) {
	if (json& bone = file["puppet"]["bones"][i]; bone.is_object ()) {
	    bone["id"] = i;
	}
    }

    dropLostBones (file);

    if (stringField (file, "version", CURRENT) != CURRENT) {
	each (file["puppet"], "bones", [] (json& bone) {
	    if (bone.contains ("constraints") && bone["constraints"].is_object ()) {
		bone["constraints"] = constraintsFromBefore29 (std::move (bone["constraints"]));
	    }
	});
	each (file["puppet"], "expressions", [] (json& expression) {
	    expression = expressionFromBefore29 (std::move (expression));
	});
    }

    file["version"] = CURRENT;

    return file;
}
}
