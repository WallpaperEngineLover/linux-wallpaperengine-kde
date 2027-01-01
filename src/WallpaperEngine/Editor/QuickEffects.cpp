#include "QuickEffects.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <stdexcept>

#include "AssetJson.h"
#include "EffectPackager.h"
#include "FileIo.h"
#include "FogGround.h"
#include "FreeImagePng.h"
#include "GroundMesh.h"
#include "ObjectTemplates.h"
#include "WallpaperEngine/Maths.h"

namespace WallpaperEngine::Editor::QuickEffects {
using nlohmann::json;
namespace fs = std::filesystem;

namespace {
    const char* const BACKGROUND = "quickeffects/background";

    json readAsset (const fs::path& path) { return parseAssetJson (readText (path)); }

    json catalogueOf (const fs::path& assets) {
	const fs::path path = assets / "quickeffects/quickeffects.json";

	if (!fs::exists (path)) {
	    throw std::runtime_error ("these assets have no Quick Effects (Wallpaper Engine 2.9 or later)");
	}

	json read = readAsset (path);

	if (!read.is_object () || !read.contains ("effects") || !read["effects"].is_array ()) {
	    throw std::runtime_error ("quickeffects.json is malformed");
	}

	return read;
    }

    bool generates (const json& entry, const char* map) {
	const json list = entry.value ("generate", json::array ());

	return std::ranges::find (list, json (map)) != list.end ();
    }

    bool falls (const std::string& id) { return id == "rain" || id == "snow"; }

    json* taggedIn (json& list, const std::string& tag, const std::string& id) {
	if (!list.is_array ()) {
	    return nullptr;
	}

	const auto found
	    = std::ranges::find_if (list, [&] (const json& entry) { return stringField (entry, tag.c_str ()) == id; });

	return found != list.end () ? &*found : nullptr;
    }

    json& layerIn (json& list, const std::string& tag, const std::string& id) {
	json* const found = taggedIn (list, tag, id);

	if (found == nullptr) {
	    throw std::runtime_error ("the scene has no layer of " + id);
	}

	return *found;
    }

    std::string compositeOf (const json& object) {
	return "_rt_imageLayerComposite_" + std::to_string (intField (object, "id")) + "_a";
    }

    std::vector<std::string> partsOf (const std::string& path) {
	std::vector<std::string> parts;
	std::stringstream in (path);

	for (std::string part; std::getline (in, part, '.');) {
	    parts.push_back (part);
	}

	return parts;
    }

    std::vector<double> numbersOf (const std::string& text) {
	std::vector<double> numbers;
	std::istringstream in (text);

	in.imbue (std::locale::classic ());

	for (double number; in >> number;) {
	    numbers.push_back (number);
	}

	return numbers;
    }

    std::string textOf (const std::vector<double>& numbers) {
	std::string text;

	for (const double number : numbers) {
	    char part[48];

	    std::snprintf (part, sizeof (part), "%s%.5f", text.empty () ? "" : " ", number);
	    text += part;
	}

	return text;
    }

    class Builder {
    public:
	Builder (
	    const fs::path& assets, const TextureImage& picture, const Maps& maps,
	    const std::vector<uint8_t>& pictureFile
	) :
	    m_assets (assets), m_picture (picture), m_maps (maps), m_pictureFile (pictureFile),
	    m_scene (readAsset (assets / "scenes/qfx/scene.json")),
	    m_project (readAsset (assets / "scenes/qfx/project.json")) { }

	void base (const std::string& title) {
	    json& layer = m_scene["objects"][0];
	    const auto width = static_cast<float> (m_picture.width), height = static_cast<float> (m_picture.height);

	    layer["id"] = m_next++;
	    layer["qfx"] = "base";
	    layer["name"] = title;
	    layer["origin"] = ObjectTemplates::vector3 (width * 0.5f, height * 0.5f, 0.0f);
	    layer["size"] = ObjectTemplates::vector2 (width, height);
	    m_scene["general"]["orthogonalprojection"]
		= { { "width", m_picture.width }, { "height", m_picture.height } };
	    m_project["title"] = title;
	    m_project["general"]["properties"]["schemecolor"]["value"] = schemeColour ();

	    for (const char* file :
		 { "models/quickeffects/background.json", "materials/quickeffects/background.json" }) {
		copy (m_assets / "scenes/qfx" / file, file);
	    }

	    texture (
		m_picture, m_assets / "scenes/qfx/materials" / BACKGROUND, std::string ("materials/") + BACKGROUND,
		m_pictureFile
	    );
	}

	void add (const json& entry) {
	    const std::string id = stringField (entry, "id");
	    const bool landing = falls (id) && m_maps.depth;

	    m_order[id] = intField (entry, "renderorder", intField (entry, "order"));

	    const json shipped = entry.value ("assets", json::object ());
	    const json overrides = entry.value ("overrides", json::object ());

	    for (const auto& [folder, files] : shipped.items ()) {
		for (const auto& file : files) {
		    asset (m_assets / "quickeffects" / folder, file.get<std::string> ());
		}
	    }

	    if (entry.contains ("preset")) {
		preset (entry, id);
	    }

	    if (entry.contains ("layer")) {
		layer (entry["layer"], id);
	    }

	    if (entry.contains ("general")) {
		m_scene["general"].update (entry["general"]);
	    }

	    if (entry.contains ("baselayer")) {
		onBase (entry, id);
	    }

	    if (const std::string path = stringField (entry, "layertexture"); !path.empty ()) {
		showLayer (path, id);
	    }

	    if (entry.contains ("bounds")) {
		place (entry["bounds"], id);
	    }

	    if (entry.contains ("groundmesh")) {
		fog (entry["groundmesh"], id);
	    }

	    for (const auto& [path, value] : overrides.items ()) {
		if (path.starts_with ("parent.") && !falls (id)) {
		    continue;
		}

		json* target = resolve (m_scene, id, path, true);

		if (target == nullptr) {
		    throw std::runtime_error (id + ": nothing to set at " + path);
		}

		*target = value;
	    }

	    for (const auto& transform : entry.value ("transforms", json::array ())) {
		scale (transform, id);
	    }

	    for (const auto& property : entry.value ("properties", json::array ())) {
		const std::string key = stringField (property, "key");

		// the switch between falling through and landing means nothing without the depth map
		if (falls (id) && !landing && key == id + "imagecollisions") {
		    continue;
		}

		bind (property, key, id);
	    }

	    if (landing) {
		m_weather.push_back (id);
	    }
	}

	Project finish () {
	    if (!m_weather.empty ()) {
		weatherDepth ();
	    }

	    return { std::move (m_scene), std::move (m_project), std::move (m_files) };
	}

    private:
	void copy (const fs::path& from, const std::string& path) {
	    const std::string text = readText (from);

	    m_files[path] = std::vector<uint8_t> (text.begin (), text.end ());
	}

	// the picture is kept beside the texture, which holds PNG or JPEG levels like those of an import
	void texture (
	    const TextureImage& image, const fs::path& options, const std::string& path, std::vector<uint8_t> file = {},
	    PngSave save = {}
	) {
	    const fs::path settings = fs::path (options).concat (".tex-json");

	    if (sourceFileOf (file) == TextureOptions::SourceFile::Other) {
		file = freeImagePng (image, save);
	    }

	    const auto used = withSource (textureOptionsFromJson (readAsset (settings)), std::move (file));

	    copy (settings, path + ".tex-json");
	    m_files[path + ".tex"] = compileTexture (image, used);
	    m_files[path + (used.sourceFile == TextureOptions::SourceFile::Jpeg ? ".jpg" : ".png")] = used.sourceBytes;
	}

	void asset (const fs::path& folder, const std::string& file) {
	    const std::string stem = file.substr (0, file.rfind ('.'));

	    if (file.ends_with ("background_depth.tex-json") || file.ends_with ("water_mask.tex-json")) {
		const auto& map = file.ends_with ("water_mask.tex-json") ? m_maps.water : m_maps.depth;

		if (map) {
		    texture (*map, folder / stem, stem);
		}
	    } else if (file.ends_with ("skymask.tex-json") || file.ends_with ("skytexture.tex-json")) {
		const bool mask = file.ends_with ("skymask.tex-json");

		texture (
		    mask ? m_maps.sky->mask : m_maps.sky->texture, folder / stem, stem, {},
		    { .grey = mask, .fast = true }
		);
	    } else if (file.ends_with ("fog_relief.tex-json")) {
		m_ground = FogGround::mesh (
		    *m_maps.depth, m_picture.width, m_picture.height, m_scene["general"].value ("fov", 50.0)
		);

		if (m_ground.triangles.empty ()) {
		    throw std::runtime_error ("the fog finds no ground in the picture");
		}

		texture (FogGround::relief (m_picture, m_ground), folder / stem, stem, {}, { .fast = true });
	    } else if (file.ends_with (".png")) {
		EffectPackager::addFile (folder / file, file, m_files);
	    } else if (!file.ends_with (".tex-json")) {
		copy (folder / file, file);
	    }
	}

	// `sub_180333B40`: the hue with the most saturation times brightness, at the mean saturation and brightness of
	// its pixels
	[[nodiscard]] std::string schemeColour () const {
	    struct Hue {
		float saturation = 0.0f;
		float value = 0.0f;
		uint64_t count = 0;
		uint64_t weight = 0;
	    };

	    std::array<Hue, 360> hues {};
	    const auto width = static_cast<size_t> (m_picture.width);
	    const auto height = static_cast<size_t> (m_picture.height);

	    for (size_t x = 0; x < width; x++) {
		for (size_t y = 0; y < height; y++) {
		    const uint8_t* pixel = &m_picture.rgba[(y * width + x) * 4];
		    const float red = static_cast<float> (pixel[0]) / 255.0f;
		    const float green = static_cast<float> (pixel[1]) / 255.0f;
		    const float blue = static_cast<float> (pixel[2]) / 255.0f;
		    const float value = std::max ({ red, green, blue });
		    const float spread = value - std::min ({ red, green, blue });
		    float saturation = 0.0f;
		    int bin = 0;

		    if (spread >= 0.00001f && value > 0.0f) {
			float hue = red >= value ? (green - blue) / spread
			    : green >= value     ? (blue - red) / spread + 2.0f
						 : (red - green) / spread + 4.0f;

			hue /= 6.0f;
			saturation = spread / value;
			bin = std::clamp (static_cast<int> ((hue < 0.0f ? hue + 1.0f : hue) * 360.0f), 0, 359);
		    }

		    hues[static_cast<size_t> (bin)].saturation += saturation;
		    hues[static_cast<size_t> (bin)].value += value;
		    hues[static_cast<size_t> (bin)].count++;
		    hues[static_cast<size_t> (bin)].weight += static_cast<uint64_t> (saturation * value * 100.0f);
		}
	    }

	    const auto best = std::ranges::max_element (hues, {}, &Hue::weight);
	    glm::vec3 hsv (0.0f);

	    if (best->weight > 0) {
		const auto count = static_cast<float> (best->count);

		hsv = { static_cast<float> (best - hues.begin ()) / 360.0f, best->saturation / count,
			best->value / count };
	    }

	    const glm::vec3 rgb = WallpaperEngine::Maths::hsvToRgb (hsv);
	    const auto part
		= [] (float channel) { return std::clamp (static_cast<int> (channel * 255.0f), 0, 255) / 255.0; };

	    return textOf ({ part (rgb.r), part (rgb.g), part (rgb.b) });
	}

	void insert (json& list, json entry, const std::string& id) {
	    size_t at = 0;

	    for (; at < list.size (); at++) {
		const std::string other = stringField (
		    list[at], "qfxparent", stringField (list[at], "qfxsource", stringField (list[at], "qfx"))
		);

		if (m_order.contains (other) && m_order[other] > m_order[id]) {
		    break;
		}
	    }

	    list.insert (list.begin () + static_cast<std::ptrdiff_t> (at), std::move (entry));
	}

	void effects (json& object, const std::string& id) {
	    if (!object.contains ("effects")) {
		return;
	    }

	    for (json& effect : object["effects"]) {
		effect["qfx"] = id;
		effect["id"] = m_next++;

		for (auto& [path, bytes] :
		     EffectPackager::makeEffectFile (m_assets, stringField (effect, "file")).files) {
		    m_files[path] = std::move (bytes);
		}
	    }
	}

	void preset (const json& entry, const std::string& id) {
	    auto made = EffectPackager::makePresetFolder (
		m_assets, stringField (entry["preset"], "path"),
		static_cast<size_t> (intField (entry["preset"], "variant"))
	    );

	    for (auto& [path, bytes] : made.files) {
		m_files[path] = std::move (bytes);
	    }

	    for (json object : made.objects) {
		object["qfx"] = id;
		object["id"] = m_next++;
		object["origin"] = ObjectTemplates::vector3 (
		    static_cast<float> (m_picture.width) * 0.5f, static_cast<float> (m_picture.height) * 0.5f, 0.0f
		);
		object["disablepropagation"] = false;
		effects (object, id);

		if (falls (id) && object.contains ("particle")) {
		    fallingParticles (entry, object, id);
		    insert (m_scene["objects"], parentOf (object, id), id);
		}

		insert (m_scene["objects"], std::move (object), id);
	    }
	}

	// the particles hang on an object that has the transform, the user's angle and the parallax
	json parentOf (json& object, const std::string& id) {
	    json parent { { "id", m_next++ },
			  { "qfxparent", id },
			  { "name", stringField (object, "name") + " transform" } };

	    for (const char* key : { "origin", "angles", "scale", "parallaxDepth", "parent", "attachment", "pathsource",
				     "pathfollow", "pathalign", "pathprogress", "locktransforms" }) {
		if (object.contains (key)) {
		    parent[key] = object[key];
		    object.erase (key);
		}
	    }

	    object["parent"] = parent["id"];

	    return parent;
	}

	// the system that falls through the picture (`sub_1801AD860`): snow is the landing one without what meets the
	// ground, rain only loses its splashes
	void fallingParticles (const json& entry, json& object, const std::string& id) {
	    const std::string landing = entry["assets"][id][0].get<std::string> ();
	    json system = readAsset (m_assets / "quickeffects" / id / landing);
	    json operators = json::array ();

	    for (json one : system.value ("operator", json::array ())) {
		const bool ground = id == "snow" && stringField (one, "qfx") == "weatherdepth";

		if (ground && stringField (one, "name") != "movement") {
		    continue;
		}

		if (ground) {
		    const int flags = intField (one, "flags") & ~2;

		    for (const char* key : { "gravity", "gravityspeedlimit", "qfx", "flags" }) {
			one.erase (key);
		    }

		    if (flags != 0) {
			one["flags"] = flags;
		    }
		}

		operators.push_back (std::move (one));
	    }

	    system["operator"] = std::move (operators);

	    if (id == "rain" && system.contains ("children") && system["children"].is_array ()) {
		std::erase_if (system["children"].get_ref<json::array_t&> (), [] (const json& child) {
		    return stringField (child, "name") == "particles/quickeffects/rainimpact.json";
		});
	    }

	    const std::string text = system.dump (1, '\t');

	    m_files[stringField (object, "particle")] = std::vector<uint8_t> (text.begin (), text.end ());
	    object["qfxcollisionindex"] = 0;
	}

	void layer (const json& wanted, const std::string& id) {
	    json object = readAsset (m_assets / stringField (wanted, "file"));

	    for (const auto& [key, value] : wanted.items ()) {
		if (key != "file") {
		    object[key] = value;
		}
	    }

	    object["qfx"] = id;
	    object["id"] = m_next++;
	    object["disablepropagation"] = false;
	    effects (object, id);
	    insert (m_scene["objects"], std::move (object), id);
	}

	void onBase (const json& entry, const std::string& id) {
	    json wanted = entry["baselayer"];
	    json& target = layerIn (m_scene["objects"], "qfx", "base");

	    effects (wanted, id);

	    for (const auto& [key, value] : wanted.items ()) {
		if (key != "effects") {
		    target[key] = value;

		    continue;
		}

		if (!target.contains ("effects")) {
		    target["effects"] = json::array ();
		}

		if (boolField (entry, "firstbaseeffect")) {
		    target["effects"].insert (target["effects"].begin (), value.begin (), value.end ());

		    continue;
		}

		for (const json& effect : value) {
		    insert (target["effects"], effect, id);
		}
	    }
	}

	json& made (const std::string& id, const std::string& path) {
	    json* target = resolve (m_scene, id, path, true);

	    if (target == nullptr) {
		throw std::runtime_error (id + ": nothing to set at " + path);
	    }

	    return *target;
	}

	void dependOn (json& object, const json& other) {
	    json& list = object["dependencies"];

	    if (!list.is_array ()) {
		list = json::array ();
	    }

	    list.push_back (other["id"]);
	}

	// the picture's effect draws what the effect's own, invisible layer shows
	void showLayer (const std::string& path, const std::string& id) {
	    const json shown = layerIn (m_scene["objects"], "qfx", id);

	    made (id, path) = compositeOf (shown);
	    dependOn (layerIn (m_scene["objects"], "qfx", "base"), shown);
	}

	void place (const json& paths, const std::string& id) {
	    const auto& [x, y, width, height] = m_maps.sky->bounds;
	    const auto middle
		= [] (int from, int size) { return static_cast<float> (from) + static_cast<float> (size) * 0.5f; };

	    made (id, stringField (paths, "offset"))
		= ObjectTemplates::vector2 (static_cast<float> (x), static_cast<float> (y));
	    made (id, stringField (paths, "origin")) = ObjectTemplates::vector3 (
		middle (x, width), static_cast<float> (m_picture.height) - middle (y, height), 0.0f
	    );
	    made (id, stringField (paths, "size"))
		= ObjectTemplates::vector2 (static_cast<float> (width), static_cast<float> (height));
	}

	// an invisible layer simulates the fluid, the effect's layer makes the ground that shows it with a script
	void fog (const json& wanted, const std::string& id) {
	    const auto width = static_cast<float> (m_picture.width), height = static_cast<float> (m_picture.height);
	    const std::string material = stringField (wanted, "material");
	    json simulation = readAsset (m_assets / stringField (wanted, "source"));
	    json surface = readAsset (m_assets / "quickeffects" / id / material);

	    simulation["qfxsource"] = id;
	    simulation["id"] = m_next++;
	    simulation["origin"] = ObjectTemplates::vector3 (width * 0.5f, height * 0.5f, 0.0f);
	    simulation["size"] = ObjectTemplates::vector2 (width, height);
	    effects (simulation, id);
	    surface["passes"][0]["textures"][0] = compositeOf (simulation);

	    const std::string text = surface.dump (1, '\t');

	    m_files[material] = std::vector<uint8_t> (text.begin (), text.end ());
	    m_scene["general"]["precache"].push_back (material);

	    json& objects = m_scene["objects"];
	    json& layer = layerIn (objects, "qfx", id);

	    dependOn (layer, simulation);
	    layer["visible"] = { { "script",
				   "import { createFogController } from 'quickeffects';\n\nconst simulationLayerId = '"
				       + std::to_string (simulation["id"].get<int> ())
				       + "';\nconst groundMaterial = engine.registerAsset('" + material + "', true);\n"
				       + FogGround::asScript (m_ground)
				       + "\nexport const { init, applyUserProperties, resizeScreen, destroy } = "
					 "createFogController({\n\tsamples, triangles, sliverFaces, edgeDistances, "
					 "simulationLayerId, groundMaterial\n});\n" },
				 { "value", true } };

	    const auto at = std::ranges::find_if (objects, [&id] (const json& object) {
		return stringField (object, "qfx") == id;
	    });

	    objects.insert (at, std::move (simulation));
	}

	void scale (const json& transform, const std::string& id) {
	    const std::string mode = stringField (transform, "mode");
	    const double width = m_picture.width, height = m_picture.height;
	    const bool aspect = mode == "aspectx";
	    const double reference = transform.value (aspect ? "referenceaspect" : "referencesize", 0.0);

	    if (reference <= 0.0) {
		return;
	    }

	    const double factor = aspect
		? width / height / reference
		: transform.value ("referencescale", 1.0) * std::max (width, height) / reference;

	    for (const auto& path : transform.value ("paths", json::array ())) {
		json* target = resolve (m_scene, id, path.get<std::string> (), false);

		if (target == nullptr || !target->is_string ()) {
		    throw std::runtime_error (id + ": nothing to scale at " + path.get<std::string> ());
		}

		std::vector<double> numbers = numbersOf (target->get<std::string> ());

		for (size_t i = 0; i < numbers.size (); i++) {
		    if (aspect) {
			numbers[i] = i == 0 ? (numbers[i] - 0.5) * factor + 0.5 : numbers[i];
		    } else if (i < 2 || mode != "scalelongestsidexy") {
			numbers[i] = factor;
		    }
		}

		*target = textOf (numbers);
	    }
	}

	void bind (const json& property, const std::string& key, const std::string& id) {
	    const std::string path = stringField (property, "bind");
	    const json& definition = property["definition"];

	    if (!path.empty ()) {
		json* target = resolve (m_scene, id, path, true);

		if (target == nullptr) {
		    throw std::runtime_error (id + ": nothing to bind at " + path);
		}

		*target = { { "user", key }, { "value", definition.value ("value", json ()) } };
	    }

	    m_project["general"]["properties"][key] = definition;
	}

	// one object for rain and snow: its script makes the ground they land on from samples of the depth map
	void weatherDepth () {
	    const GroundMesh::Mesh ground = GroundMesh::forWeather (*m_maps.depth);
	    std::string particles;

	    for (const std::string& id : m_weather) {
		const json& object = layerIn (m_scene["objects"], "qfx", id);
		const std::string landing = id == "rain" ? "particles/quickeffects/rainperspectiveimpacts.json"
							 : "particles/quickeffects/snowperspective.json";

		particles += id + ": { falling: '" + stringField (object, "particle")
		    + "', colliding: engine.registerAsset('" + landing + "') },\n";
	    }

	    const int meshId = m_next++;
	    const std::string script = "import { createWeatherController } from 'quickeffects';\n\nconst meshId = "
		+ std::to_string (meshId) + ";\nconst weatherParticles = {\n" + particles
		+ "};\nconst firstDepthSample = " + std::to_string (GroundMesh::WeatherThreshold + 1)
		+ ";\nconst depthMaterial = engine.registerAsset('materials/quickeffects/weatherdepth.json', true);\n"
		+ GroundMesh::asScript (ground)
		+ "\nexport const { init, applyUserProperties, resizeScreen, destroy } = "
		  "createWeatherController({\n"
		  "\tsamples, triangles, meshId, firstDepthSample, weatherParticles, depthMaterial\n});\n";
	    json& objects = m_scene["objects"];
	    const json& first = layerIn (objects, "qfxparent", m_weather.front ());
	    const auto at = std::ranges::find (objects, first);

	    objects.insert (
		at,
		json { { "id", m_next++ },
		       { "name", "Weather depth" },
		       { "origin", "0.00000 0.00000 0.00000" },
		       { "scale", "1.00000 1.00000 1.00000" },
		       { "angles", "0.00000 0.00000 0.00000" },
		       { "visible", { { "script", script }, { "value", true } } } }
	    );
	}

	const fs::path& m_assets;
	const TextureImage& m_picture;
	const Maps& m_maps;
	const std::vector<uint8_t>& m_pictureFile;
	json m_scene;
	json m_project;
	std::map<std::string, std::vector<uint8_t>> m_files;
	std::map<std::string, int> m_order;
	std::vector<std::string> m_weather;
	FogGround::Mesh m_ground;
	int m_next = 1;
    };
}

json* resolve (json& scene, const std::string& effect, const std::string& path, bool create) {
    const std::vector<std::string> parts = partsOf (path);

    if (parts.size () < 2) {
	return nullptr;
    }

    json* at = parts[0] == "general" ? &scene["general"]
	: parts[0] == "baselayer"    ? taggedIn (scene["objects"], "qfx", "base")
	: parts[0] == "object"       ? taggedIn (scene["objects"], "qfx", effect)
	: parts[0] == "parent"       ? taggedIn (scene["objects"], "qfxparent", effect)
				     : nullptr;

    for (size_t i = 1; at != nullptr && i < parts.size (); i++) {
	const size_t bracket = parts[i].find ('[');
	const std::string name = parts[i].substr (0, bracket);

	if (parts[i] == "effect" && at->contains ("effects")) {
	    at = taggedIn ((*at)["effects"], "qfx", effect);

	    continue;
	}

	if (!at->is_object () && !(create && at->is_null ())) {
	    return nullptr;
	}

	if (!at->contains (name) && !create) {
	    return nullptr;
	}

	at = &(*at)[name];

	if (bracket != std::string::npos) {
	    const auto index = static_cast<size_t> (std::strtoul (parts[i].c_str () + bracket + 1, nullptr, 10));

	    if (!at->is_array () || index >= at->size ()) {
		return nullptr;
	    }

	    at = &(*at)[index];
	}
    }

    return at;
}

std::vector<Effect> catalogue (const fs::path& assets) {
    std::vector<Effect> effects;
    json entries = catalogueOf (assets)["effects"];

    std::stable_sort (entries.begin (), entries.end (), [] (const json& a, const json& b) {
	return intField (a, "order") < intField (b, "order");
    });

    for (const auto& entry : entries) {
	const std::string id = stringField (entry, "id");
	const bool depth = generates (entry, "backgrounddepth");

	if (boolField (entry, "hidden")) {
	    continue;
	}

	effects.push_back (
	    { .id = id,
	      .text = stringField (entry, "text"),
	      .needsDepth = depth && !falls (id),
	      .needsWater = generates (entry, "watermask"),
	      .needsSky = generates (entry, "cloudsky"),
	      .usesDepth = depth }
	);
    }

    return effects;
}

Maps makeMaps (
    const fs::path& assets, const TextureImage& picture, const std::vector<std::string>& effects, Maps given
) {
    const json settings = catalogueOf (assets).value ("generate", json::object ());
    const auto optionsOf = [&settings] (const char* map) {
	return settings.value (map, json::object ()).value ("options", json::object ());
    };
    const auto classesOf = [&settings] (const char* map) {
	const json classes = settings.value (map, json::object ()).value ("classes", json::array ());

	return std::set<int> (classes.begin (), classes.end ());
    };
    const auto wanted = [&] (bool Effect::* need) {
	return std::ranges::any_of (catalogue (assets), [&] (const Effect& effect) {
	    return effect.*need && std::ranges::find (effects, effect.id) != effects.end ();
	});
    };

    if (!given.depth && wanted (&Effect::usesDepth)) {
	const json options = optionsOf ("backgrounddepth");

	given.depth = PictureMaps::depthMap (
	    assets, picture,
	    { .outline = options.value ("outlinecompensationpercent", 2.0f),
	      .contrast = boolField (options, "autocontrast", true),
	      .invert = boolField (options, "invertdepth") }
	);
    }

    if (!given.water && wanted (&Effect::needsWater)) {
	const json options = optionsOf ("watermask");
	auto mask = PictureMaps::classMask (
	    assets, picture, classesOf ("watermask"), options.value ("featherfraction", 0.05f),
	    options.value ("topstrength", 0.5f)
	);

	if (mask.width == 0) {
	    throw std::runtime_error ("no water was found in the picture");
	}

	given.water = std::move (mask);
    }

    if (!given.sky && wanted (&Effect::needsSky)) {
	const json options = optionsOf ("cloudsky");
	auto sky = PictureMaps::sky (
	    assets, picture, classesOf ("cloudsky"), options.value ("inpainterosionfraction", 0.05f)
	);

	if (sky.mask.width == 0) {
	    throw std::runtime_error ("no sky was found in the picture");
	}

	given.sky = std::move (sky);
    }

    return given;
}

Project build (
    const fs::path& assets, const std::string& title, const TextureImage& picture,
    const std::vector<std::string>& effects, const Maps& maps, const std::vector<uint8_t>& pictureFile
) {
    const json entries = catalogueOf (assets)["effects"];
    const std::vector<Effect> known = catalogue (assets);

    if (picture.width <= 0 || picture.height <= 0) {
	throw std::runtime_error ("Quick Effects need a picture");
    }

    for (const std::string& id : effects) {
	const auto effect = std::ranges::find (known, id, &Effect::id);

	if (effect == known.end ()) {
	    throw std::runtime_error ("no quick effect called " + id);
	}

	if ((effect->needsDepth && !maps.depth) || (effect->needsWater && !maps.water)
	    || (effect->needsSky && !maps.sky)) {
	    throw std::runtime_error (
		id + " needs a "
		+ (effect->needsWater     ? "water mask"
		       : effect->needsSky ? "picture with a sky"
					  : "depth map")
	    );
	}
    }

    Builder builder (assets, picture, maps, pictureFile);

    builder.base (title);

    for (const Effect& effect : known) {
	if (std::ranges::find (effects, effect.id) != effects.end ()) {
	    builder.add (*std::ranges::find_if (entries, [&effect] (const json& entry) {
		return stringField (entry, "id") == effect.id;
	    }));
	}
    }

    return builder.finish ();
}
}
