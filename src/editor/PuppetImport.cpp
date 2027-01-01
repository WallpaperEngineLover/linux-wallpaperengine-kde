#include "PuppetImport.h"

#include <algorithm>
#include <array>
#include <numbers>
#include <set>
#include <sstream>
#include <stdexcept>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/euler_angles.hpp>
#undef GLM_ENABLE_EXPERIMENTAL

#include "EditorHelpers.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/PuppetFile.h"
#include "WallpaperEngine/Editor/PuppetSplice.h"
#include "WallpaperEngine/Editor/TextureChannels.h"

using nlohmann::json;

namespace Editor::PuppetImport {
using namespace WallpaperEngine::Editor;
using Settings = PuppetWarpDialog::Settings;

namespace {
    std::vector<double> atLeast (std::vector<double> list, size_t count) {
	list.resize (std::max (list.size (), count), 0.0);

	return list;
    }

    void takeBones (const json& puppet, Settings& settings) {
	for (const json& bone : listField (puppet, "bones")) {
	    const auto origin = atLeast (numbersField<double> (bone, "origin"), 2);
	    const auto angles = atLeast (numbersField<double> (bone, "angles"), 3);
	    const json constraints = bone.value ("constraints", json::object ());
	    const std::string preset = stringField (constraints, "preset");
	    json rules = json::array ();

	    settings.joints.emplace_back (static_cast<float> (origin[0]), static_cast<float> (origin[1]));
	    settings.parents.push_back (intField (bone, "parent", -1));
	    settings.names.push_back (stringField (bone, "name"));
	    settings.angles.push_back (
		{ angles[0] * 180.0 / std::numbers::pi, angles[1] * 180.0 / std::numbers::pi,
		  angles[2] * 180.0 / std::numbers::pi }
	    );
	    settings.physics.push_back (preset == "none" ? std::string () : preset);
	    settings.responsiveness.push_back (intField (constraints, "presetresponsiveness", 67));
	    settings.constraintKeys.push_back (constraints.is_object () ? constraints : json::object ());

	    for (const json& rule : listField (bone, "blendrules")) {
		rules.push_back (
		    { { "target", std::atoi (stringField (rule, "target", "-1").c_str ()) },
		      { "mode", stringField (rule, "mode") } }
		);
	    }

	    settings.blendRules.push_back (std::move (rules));
	}

	if (settings.joints.size () < 2 || settings.parents.front () >= 0) {
	    throw std::runtime_error ("the puppet has no skeleton with a root and a bone");
	}

	for (size_t i = 1; i < settings.parents.size (); i++) {
	    if (settings.parents[i] >= static_cast<int> (i)) {
		throw std::runtime_error ("the puppet's bones are not in the order this editor needs");
	    }
	}
    }

    bool isShift (const std::vector<float>& pose) {
	for (int i = 0; i < 12; i++) {
	    if (pose[static_cast<size_t> (i) + 1] != (i % 5 == 0 ? 1.0f : 0.0f)) {
		return false;
	    }
	}

	return pose[15] == 0.0f;
    }

    void takePlaces (const json& puppet, Settings& settings) {
	std::vector<Settings::Placed> placed (settings.joints.size ());
	bool any = false;

	for (size_t i = 0; i < placed.size (); i++) {
	    placed[i].priority = intField (puppet["bones"][i], "priority", 0);
	    placed[i].offset = intField (puppet["bones"][i], "priorityoffset", 0);
	    any = any || placed[i].priority != 0 || placed[i].offset != 0;
	}

	bool plain = true;

	for (const json& one : listField (puppet, "referencepose")) {
	    const auto matrix = numbersField<double> (one, "transform");
	    const int bone = intField (one, "id", -1);

	    if (matrix.size () == 16 && bone >= 0 && static_cast<size_t> (bone) < placed.size ()) {
		auto& pose = placed[static_cast<size_t> (bone)].pose;

		pose.push_back (numberField<float> (one, "alpha", 1.0f));
		pose.insert (pose.end (), matrix.begin (), matrix.end ());
		plain = plain && pose[0] == 1.0f && isShift (pose);
		any = true;
	    }
	}

	std::vector<glm::mat4> rest (placed.size ()), shown (placed.size ());

	for (size_t i = 0; i < placed.size (); i++) {
	    const auto& [x, y] = settings.joints[i];
	    const glm::vec3 turn
		= glm::radians (glm::vec3 (settings.angles[i][0], settings.angles[i][1], settings.angles[i][2]));
	    const int parent = settings.parents[i];

	    rest[i] = glm::translate (glm::mat4 (1.0f), glm::vec3 (x, y, 0.0f))
		* glm::eulerAngleZYX (turn.z, turn.y, turn.x);
	    shown[i] = parent < 0
		? rest[i]
		: shown[static_cast<size_t> (parent)] * glm::inverse (rest[static_cast<size_t> (parent)]) * rest[i];

	    if (!placed[i].pose.empty ()) {
		shown[i] = shown[i] * glm::make_mat4 (placed[i].pose.data () + 1);
	    }

	    placed[i].shift = { shown[i][3].x - x, shown[i][3].y - y };

	    if (plain) {
		placed[i].pose.clear ();
	    }
	}

	if (any) {
	    settings.placed = std::move (placed);
	}

	for (const json& hint : listField (puppet, "weightislandhints")) {
	    const auto at = numbersField<double> (hint, "position");

	    if (at.size () >= 2) {
		settings.islandHints.push_back (
		    { { "bone", intField (hint, "boneid", 0) },
		      { "x", static_cast<float> (at[0]) },
		      { "y", static_cast<float> (at[1]) } }
		);
	    }
	}
    }

    // the depth of every point is in its offset while the mesh is locked
    void takeMesh (const json& puppet, Settings& settings) {
	json points = json::array (), ids = json::array (), samples = json::array ();
	std::vector<float> depth;

	for (const json& vertex : listField (puppet, "vertices")) {
	    const auto at = atLeast (numbersField<double> (vertex, "position"), 2);
	    const auto offset = atLeast (numbersField<double> (vertex, "offset"), 3);

	    points.push_back ({ at[0] + offset[0], at[1] + offset[1] });
	    ids.push_back (intField (vertex, "id", 0));
	    depth.push_back (static_cast<float> (offset[2]));
	    samples.push_back (
		{ { "localpos", stringField (vertex, "position") },
		  { "indices", stringField (vertex, "indices", "0 0 0 0") },
		  { "weights", stringField (vertex, "weights", "1 0 0 0") } }
	    );
	}

	settings.mesh
	    = PuppetMesh::read ({ { "points", points }, { "ids", ids }, { "faces", listField (puppet, "faces") } });

	if (settings.mesh.empty ()) {
	    return;
	}

	settings.weights = std::move (samples);

	if (settings.extrusion) {
	    settings.depth = std::move (depth);
	    settings.depthSubdivision = settings.subdivision;
	}
    }

    void takeDepth (const json& file, const PuppetPicture& picture, Settings& settings) {
	const json* depth = objectAt (file, { "puppet", "depth" });

	if (!settings.extrusion || !settings.mesh.empty () || depth == nullptr) {
	    return;
	}

	std::vector<std::array<float, 2>> places;
	std::vector<float> values;

	for (const json& one : listField (*depth, "values")) {
	    std::istringstream text (one.is_string () ? one.get<std::string> () : std::string ());
	    float x = 0.0f, y = 0.0f, z = 0.0f;

	    text.imbue (std::locale::classic ());

	    if (text >> x >> y >> z) {
		places.push_back ({ x, y });
		values.push_back (z);
	    }
	}

	if (places.empty ()) {
	    return;
	}

	for (const size_t nearest : PuppetMesh::nearestPoints (places, puppetGeometry (file, picture).points)) {
	    settings.depth.push_back (values[nearest]);
	}

	settings.depthSubdivision = settings.subdivision;
    }

    void takeMasks (const json& puppet, const TextureReader& texture, Settings& settings) {
	std::map<int, int> place;

	for (const json& mask : listField (puppet, "clippingmasks")) {
	    const std::string name = stringField (mask, "texture");

	    place.emplace (intField (mask, "id", 0), static_cast<int> (settings.clipMasks.size ()));
	    settings.clipMasks.push_back (
		{ name.substr (name.rfind ('/') + 1), boolField (mask, "invert"), boolField (mask, "hidemaskgeometry"),
		  texture (name.starts_with ("materials/") ? name.substr (10) : name) }
	    );
	}

	if (settings.clipMasks.empty () || settings.mesh.empty ()) {
	    return;
	}

	const auto [piece, count] = PuppetMesh::pieces (settings.mesh);
	std::map<int, IslandClipping> assigned;

	for (const json& island : listField (puppet, "vertexislands")) {
	    const auto mask = place.find (intField (island, "clippingmaskid", 0));

	    if (mask != place.end ()) {
		assigned[intField (island, "id", 0)]
		    = { mask->second, stringField (island, "clippingmaskblendmode") == "additive" };
	    }
	}

	settings.islands.assign (static_cast<size_t> (count), {});

	for (size_t v = 0; v < piece.size (); v++) {
	    const auto known = assigned.find (intField (puppet["vertices"][v], "vertexisland", 0));

	    if (known != assigned.end ()) {
		settings.islands[static_cast<size_t> (piece[v])] = known->second;
	    }
	}
    }

    // the file's own lists stay only where they are not what the artwork under the mesh says
    void takeIslandLists (const json& puppet, const PuppetAppearances::Sheet& sheet, Settings& settings) {
	const auto [piece, count] = PuppetMesh::pieces (settings.mesh);
	const json found = PuppetMesh::withIslands (settings.appearances, settings.mesh, sheet);

	for (size_t g = 0; g < found.size (); g++) {
	    json& group = settings.appearances[g];

	    if (stringField (group, "type") == "mesh") {
		continue;
	    }

	    std::array<std::set<int>, 2> own, automatic;

	    for (size_t k = 0; k < own.size (); k++) {
		const char* name = k == 0 ? "vertexislands" : "sourceislands";
		const json named = listField (group, name);

		automatic[k] = listField (found[g], name).get<std::set<int>> ();

		for (size_t v = 0; v < piece.size (); v++) {
		    if (std::ranges::find (named, json (intField (puppet["vertices"][v], "vertexisland", 0)))
			!= named.end ()) {
			own[k].insert (PuppetMesh::FIRST_ISLAND + piece[v]);
		    }
		}
	    }

	    if (own != automatic) {
		PuppetMesh::pickIslands (group, own[0], own[1], settings.mesh);
	    }
	}
    }

    // false when the channels' material or its picture is not there
    bool takeChannels (
	const json& node, const json& clips, const TextureImage& base, const TextureReader& texture,
	const JsonReader& document, Settings& settings
    ) {
	const json material = document ("materials/" + stringField (node, "material") + ".json");
	const json pass = listField (material, "passes").empty () ? json () : material["passes"][0];
	const json& textures = listField (pass, "textures");

	if (textures.empty () || !textures[0].is_string ()) {
	    return false;
	}

	const QImage atlas = texture (textures[0].get<std::string> ());

	if (atlas.isNull ()) {
	    return false;
	}

	const TextureImage pieces = textureFromImage (atlas);

	settings.alphaWriting = stringField (pass, "alphawriting") != "disabled";

	for (const json& channel : listField (node, "channels")) {
	    const int id = intField (channel, "id", 0);
	    std::vector<ChannelElement> elements;

	    if (id == 0) {
		continue;
	    }

	    for (const json& element : listField (channel, "elements")) {
		const auto number = [&element] (const char* key) { return numberField<float> (element, key, 0.0f); };

		elements.push_back (
		    { boolField (element, "flipped"), number ("posx0"), number ("posy0"), number ("posx1"),
		      number ("posy1"), number ("uvx0"), number ("uvy0"), number ("uvx1"), number ("uvy1") }
		);
	    }

	    double weight = 1.0;

	    for (const json& clip : clips) {
		for (const json& track : listField (clip, "texturechannels")) {
		    if (intField (track, "id", 0) == id && !listField (track, "animation").empty ()) {
			weight = numberField<double> (track["animation"][0], "value", weight);
		    }
		}
	    }

	    settings.channels.push_back (
		{ id, weight, channelPicture (base, pieces, elements, settings.alphaWriting) }
	    );
	}

	return true;
    }

    bool isGroup (const json& group) {
	const json& appearances = listField (group, "appearances");

	return hasNumber (group, "id") && hasNumber (group, "reference") && hasNumber (group, "default")
	    && !appearances.empty () && std::ranges::all_of (appearances, [] (const json& one) {
		   return hasNumber (one, "id") && one.contains ("shapes") && one["shapes"].is_array ();
	       });
    }

    void takeAppearances (const json& file, const PuppetAppearances::Sheet& sheet, Settings& settings) {
	settings.appearances = listField (file["puppet"], "appearancegroups");

	if (!std::ranges::all_of (settings.appearances, isGroup)) {
	    throw std::runtime_error ("the puppet's appearance groups are damaged");
	}

	if (!settings.mesh.empty () && !settings.appearances.empty ()) {
	    takeIslandLists (file["puppet"], sheet, settings);
	}

	for (const json& clip : listField (file, "animations")) {
	    if (!listField (clip, "appearanceselections").empty ()) {
		settings.appearanceKeys = clip["appearanceselections"];
		settings.appearanceFrames = std::max (1, intField (clip, "length", 60));

		return;
	    }
	}
    }

    // the window has the keys of the first clip with any, the others keep theirs
    void keepAppearanceKeys (const json& file, Settings& settings) {
	const json& clips = listField (file, "animations");
	bool first = true;

	if (settings.appearanceKeys.empty () || clips.size () != settings.motion.clips.size ()) {
	    return;
	}

	for (size_t i = 0; i < clips.size (); i++) {
	    const json& own = listField (clips[i], "appearanceselections");

	    if (first && !own.empty ()) {
		first = false;
	    } else {
		settings.motion.clips[i].other["appearanceselections"] = own;
	    }
	}
    }
}

Settings settingsOf (
    const json& original, const TextureImage& image, const TextureReader& texture, const JsonReader& document,
    QStringList* left
) {
    json file = PuppetFile::numbered (original);

    if (!file.is_object () || listField (file["puppet"], "bones").empty ()) {
	throw std::runtime_error ("the puppet's file has no bones");
    }

    file["puppet"] = PuppetSplice::opened (std::move (file["puppet"]));

    const json& puppet = file["puppet"];
    Settings settings;

    if (const json* channels = objectAt (file, { "texturechannels" }); channels != nullptr
	&& !listField (*channels, "channels").empty ()
	&& !takeChannels (*channels, listField (file, "animations"), image, texture, document, settings)
	&& left != nullptr) {
	*left << "the texture channels";
    }

    const std::vector<uint8_t> alpha = PuppetWarpDialog::alphaOf (image, settings);
    const PuppetPicture picture { image.width, image.height, alpha.data () };

    settings.boneIds = PuppetFile::idsOf (original);
    settings.sway = false;
    settings.subdivision = intField (puppet, "subdivision", 1);
    settings.padding = intField (puppet, "padding", 0);
    settings.holes = boolField (puppet, "holes", false);
    settings.extrusion = boolField (puppet, "extrusion", false);
    settings.extrusionScale = hasNumber (puppet, "extrusionscale") ? puppet["extrusionscale"].get<double> () : 1.0;
    settings.weights = puppet.contains ("weights") ? puppet["weights"] : json ();
    takeBones (puppet, settings);
    takePlaces (puppet, settings);
    takeMesh (puppet, settings);
    takeDepth (file, picture, settings);
    takeMasks (puppet, texture, settings);
    takeAppearances (file, PuppetAppearances::shapesOf (picture), settings);
    settings.motion = PuppetMotion::from (file);
    keepAppearanceKeys (file, settings);

    return settings;
}
}
