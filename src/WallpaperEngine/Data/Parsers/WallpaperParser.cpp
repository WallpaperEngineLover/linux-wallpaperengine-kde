#include "WallpaperParser.h"

#include "DynamicValueParser.h"
#include "ObjectParser.h"
#include "WallpaperEngine/Data/Model/Model.h"
#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Logging/Log.h"

#include <algorithm>
#include <sstream>

using namespace WallpaperEngine::Data::Parsers;

namespace {
// vectors in camera path files are "x y z" strings read with atof, missing numbers are 0
glm::vec3 parsePathVector (const JSON& transform, const char* key) {
    glm::vec3 result (0.0f);
    const auto it = transform.find (key);

    if (it == transform.end () || !it->is_string ()) {
	return result;
    }

    std::istringstream stream (it->get<std::string> ());

    for (int component = 0; component < 3 && stream >> result[component]; component++) { }

    return result;
}

float numberOr (const JSON& data, const char* key, const float fallback) {
    const auto it = data.find (key);

    return it != data.end () && it->is_number () ? it->get<float> () : fallback;
}

bool isPassthroughImage (const Object& object) {
    return object.is<Image> () && object.as<Image> ()->model != nullptr && object.as<Image> ()->model->passthrough;
}

// WE links an object to its parent while creating the objects in array order and resolves parents further down the
// array in a second pass, each time dropping the link when passthrough layers would nest deeper than 3:
// the passthrough ancestors plus the longest passthrough chain from the object down
class PassthroughLinker {
public:
    explicit PassthroughLinker (ObjectList& objects) :
	m_objects (objects), m_count (static_cast<int> (objects.size ())), m_linked (m_count, -1),
	m_children (m_count) { }

    void run () {
	linkInOrder ();
	linkRemaining ();
    }

private:
    ObjectList& m_objects;
    int m_count;
    std::vector<int> m_linked;
    std::vector<std::vector<int>> m_children;

    [[nodiscard]] int ancestorsDepth (int index) const {
	int depth = 0;

	for (int steps = 0; index != -1 && steps < m_count; steps++, index = m_linked[index]) {
	    depth += isPassthroughImage (*m_objects[index]) ? 1 : 0;
	}

	return depth;
    }

    [[nodiscard]] int chainDepth (int index, int level) const {
	const int own = isPassthroughImage (*m_objects[index]) ? 1 : 0;
	int depth = own;

	if (level < m_count) {
	    for (const int child : m_children[index]) {
		depth = std::max (depth, chainDepth (child, level + 1) + own);
	    }
	}

	return depth;
    }

    [[nodiscard]] bool tooDeep (int index, int parent) const {
	return ancestorsDepth (parent) + chainDepth (index, 0) > 3;
    }

    void link (int index, int parent) {
	unlink (index);
	m_linked[index] = parent;
	m_children[parent].push_back (index);
    }

    void unlink (int index) {
	if (m_linked[index] != -1) {
	    std::erase (m_children[m_linked[index]], index);
	    m_linked[index] = -1;
	}
    }

    void drop (int index) {
	sLog.out (
	    "Object ", m_objects[index]->id, " loses its parent ", m_objects[index]->parent.value (),
	    ": passthrough layers nest deeper than 3"
	);
	m_objects[index]->parent = std::nullopt;
    }

    [[nodiscard]] int findParent (int index, int last, bool allowSelf) const {
	for (int other = 0; other <= last; other++) {
	    if ((allowSelf || other != index) && m_objects[other]->id == m_objects[index]->parent.value ()) {
		return other;
	    }
	}

	return -1;
    }

    [[nodiscard]] bool isCycle (int index, int parent) const {
	bool below = false;

	for (int current = parent, steps = 0; current != -1 && steps < m_count; current = m_linked[current], steps++) {
	    below = below || current == index;
	}

	return below;
    }

    void linkInOrder () {
	for (int index = 0; index < m_count; index++) {
	    if (!m_objects[index]->parent.has_value ()) {
		continue;
	    }

	    const int parent = findParent (index, index, true);

	    if (parent == index || (parent != -1 && tooDeep (index, parent))) {
		drop (index);
	    } else if (parent != -1) {
		link (index, parent);
	    }
	}
    }

    void linkRemaining () {
	for (int index = 0; index < m_count; index++) {
	    if (!m_objects[index]->parent.has_value ()) {
		continue;
	    }

	    const int parent = findParent (index, m_count - 1, false);

	    // a parent below the object is a cycle, left to the scene's own guards
	    if (parent == -1 || m_linked[index] == parent || isCycle (index, parent)) {
		continue;
	    }

	    if (tooDeep (index, parent)) {
		unlink (index);
		drop (index);
	    } else {
		link (index, parent);
	    }
	}
    }
};

void dropDeepPassthroughParents (ObjectList& objects) { PassthroughLinker (objects).run (); }

bool isDisabled (const JSON& data) {
    const auto it = data.find ("disabled");

    return it != data.end () && it->is_boolean () && it->get<bool> ();
}

// one file listed under "camera" "paths", every enabled path goes into the list
void parseCameraPathFile (const std::string& filename, const Project& project, std::vector<CameraPath>& paths) {
    JSON file;

    try {
	file = JSON::parseAsset (project.assetLocator->readString (filename));
    } catch (const std::exception& e) {
	sLog.error ("Cannot load camera path file ", filename, ": ", e.what ());
	return;
    }

    const auto list = file.find ("paths");

    if (list == file.end () || !list->is_array ()) {
	return;
    }

    for (const auto& path : *list) {
	if (!path.is_object ()) {
	    break;
	}

	const auto transforms = path.find ("transforms");

	// WE stops at the first path without transforms
	if (transforms == path.end () || !transforms->is_array () || transforms->empty ()) {
	    break;
	}

	if (isDisabled (path)) {
	    continue;
	}

	CameraPath result { .keys = {}, .duration = numberOr (path, "duration", 0.0f) };
	const int count = static_cast<int> (transforms->size ());

	for (int index = 0; index < count; index++) {
	    const auto& transform = (*transforms)[index];

	    if (!transform.is_object () || isDisabled (transform)) {
		continue;
	    }

	    float time = 0.0f;

	    if (const auto stamp = transform.find ("timestamp"); stamp != transform.end () && stamp->is_number ()) {
		time = stamp->get<float> ();
	    } else if (index != 0) {
		time = static_cast<float> (index) / static_cast<float> (count - 1) * result.duration;
	    }

	    result.keys.push_back (
		CameraPathKey {
		    .time = time,
		    .eye = parsePathVector (transform, "eye"),
		    .center = parsePathVector (transform, "center"),
		    .up = parsePathVector (transform, "up"),
		    .zoom = numberOr (transform, "zoom", 1.0f),
		}
	    );
	}

	paths.push_back (std::move (result));
    }
}

decltype (SceneData::lightConfig) parseLightConfig (const JSON& general) {
    decltype (SceneData::lightConfig) config;
    const auto it = general.find ("lightconfig");

    if (it == general.end () || !it->is_object ()) {
	return config;
    }

    const auto count = [&it] (const char* key, const int mask) {
	const auto value = it->find (key);
	return value != it->end () && value->is_number () ? value->get<int> () & mask : 0;
    };

    config.point = count ("point", 0xF);
    config.spot = count ("spot", 0xF);
    config.tube = count ("tube", 0xF);
    config.directional = count ("directional", 0xF);
    config.spotCookie = count ("spotcookie", 3);
    config.spotShadow = count ("spotshadow", 3);
    config.spotShadowCookie = count ("spotshadowcookie", 3);
    config.directionalShadow = count ("directionalshadow", 3);
    config.pointShadow = count ("pointshadow", 3);
    return config;
}

std::vector<CameraPath> parseCameraPaths (const JSON& camera, const Project& project) {
    std::vector<CameraPath> paths;
    const auto list = camera.find ("paths");

    if (list == camera.end () || !list->is_array ()) {
	return paths;
    }

    for (const auto& file : *list) {
	if (file.is_string ()) {
	    parseCameraPathFile (file.get<std::string> (), project, paths);
	}
    }

    return paths;
}
// a general member's value the way WE reads it: {"value":...} objects unwrapped, nullptr when missing
const JSON* generalValue (const JSON& general, const char* name) {
    const auto it = general.find (name);

    if (it == general.end () || !it->is_object ()) {
	return it == general.end () ? nullptr : &*it;
    }

    const auto value = it->find ("value");
    return value == it->end () ? nullptr : &*value;
}

SceneData::EngineProperties parseEngineProperties (const JSON& general, const JSON& objects, bool perspective) {
    SceneData::EngineProperties result { .volume = false, .alignment = !perspective, .cameraParallax = false };

    for (const auto& object : objects) {
	if (!object.is_object ()) {
	    continue;
	}

	const auto model = object.find ("model");
	const auto sound = object.find ("sound");

	if ((model == object.end () || model->is_null ()) && sound != object.end () && !sound->is_null ()) {
	    result.volume = true;
	}
    }

    const auto* parallax = generalValue (general, "cameraparallax");
    const auto* influence = generalValue (general, "cameraparallaxmouseinfluence");

    result.cameraParallax = parallax != nullptr && parallax->is_boolean () && parallax->get<bool> ()
	&& influence != nullptr && influence->is_number () && influence->get<float> () != 0.0f;

    return result;
}
}

WallpaperUniquePtr WallpaperParser::parse (const JSON& file, Project& project) {
    switch (project.type) {
	case Project::Type_Scene:
	    return parseScene (file, project);
	case Project::Type_Video:
	    return parseVideo (file, project);
	case Project::Type_Web:
	    return parseWeb (file, project);
	case Project::Type_StillImage:
	    return parseStillImage (file, project);
	default:
	    sLog.exception ("Unexpected project type value found... This is likely a bug");
    }
}

namespace {
std::map<int, std::shared_ptr<const PropertyAnimation>> parseGlobalAnimations (const JSON& scene) {
    std::map<int, std::shared_ptr<const PropertyAnimation>> result;
    const auto entries = scene.find ("globalanimations");

    if (entries == scene.end () || !entries->is_array ()) {
	return result;
    }

    for (const auto& entry : *entries) {
	const auto id = entry.is_object () ? entry.find ("id") : entry.end ();

	if (id == entry.end () || !id->is_number_integer ()) {
	    continue;
	}

	if (auto animation = DynamicValueParser::parseGlobalAnimation (entry); animation != nullptr) {
	    result.insert_or_assign (id->get<int> (), std::move (animation));
	}
    }

    return result;
}
}

SceneUniquePtr WallpaperParser::parseScene (const JSON& file, Project& project) {
    const auto scene = JSON::parseAsset (project.assetLocator->readString (file));

    if (scene.is_object () && !scene.contains ("camera") && !scene.contains ("objects") && scene.contains ("script")) {
	sLog.exception ("This is a script module, not a wallpaper");
    }

    // WE reads them before the objects: linked camera path entries take their options
    project.globalAnimations = parseGlobalAnimations (scene);

    const auto camera = scene.require ("camera", "Scenes must have a camera section");
    const auto general = scene.require ("general", "Scenes must have a general section");
    // the scene is orthographic only when the member is an object that says "auto": true or has a
    // numeric width and height, neither of them 0. Anything else (missing, null, text, a number, a half written block)
    // leaves the scene perspective, a 3D one, and loads
    const auto projectionIt = general.find ("orthogonalprojection");
    bool perspective = true;
    int projectionWidth = 0;
    int projectionHeight = 0;

    if (projectionIt != general.end () && projectionIt->is_object ()) {
	const auto autoIt = projectionIt->find ("auto");
	const auto widthIt = projectionIt->find ("width");
	const auto heightIt = projectionIt->find ("height");

	if (autoIt != projectionIt->end () && autoIt->is_boolean () && autoIt->get<bool> ()) {
	    perspective = false;
	} else if (
	    widthIt != projectionIt->end () && heightIt != projectionIt->end () && widthIt->is_number ()
	    && heightIt->is_number ()
	) {
	    projectionWidth = widthIt->get<int> ();
	    projectionHeight = heightIt->get<int> ();

	    if (projectionWidth != 0 && projectionHeight != 0) {
		// a negative canvas is the one case WE draws nonsense from, nothing here to match
		if (projectionWidth < 0 || projectionHeight < 0) {
		    sLog.exception ("Projection size must be positive: ", projectionWidth, "x", projectionHeight);
		}

		perspective = false;
	    } else {
		projectionWidth = projectionHeight = 0;
	    }
	}
    }

    const bool sizedByContent = perspective || projectionWidth == 0;
    const auto objects = scene.require ("objects", "Scenes must have an objects section");
    const auto& properties = project.properties;
    // particles read it while the objects get parsed below
    project.sceneVersion = scene.optional ("version", 0);
    // missing keys use the scene constructor's defaults; spritesheetrefreshsync is a plain bool
    const auto syncIt = general.find ("spritesheetrefreshsync");
    const bool spriteSheetRefreshSync = syncIt != general.end () && syncIt->is_boolean () && syncIt->get<bool> ();
    ObjectIds ids;
    auto parsedObjects = parseObjects (objects, project, ids);

    return std::make_unique <Scene> (
        WallpaperData {
            .filename = "",
            .project = project
        }, SceneData {
            .colors = {
                .ambient  = general.user ("ambientcolor", properties, glm::vec3 (0.0f)),
                .skylight = general.user ("skylightcolor", properties, glm::vec3 (0.0f)),
                .clear = general.user ("clearcolor", properties, glm::vec3 (1.0f)),
            },
            .fog = {
                .distanceEnabled = general.user ("fogdistance", properties, false),
                .distanceColor = general.user ("fogdistancecolor", properties, glm::vec3 (0.0f)),
                .distanceStart = general.user ("fogdistancestart", properties, 1.0f),
                .distanceEnd = general.user ("fogdistanceend", properties, 5.0f),
                .distanceStartDensity = general.user ("fogdistancestartdensity", properties, 0.0f),
                .distanceEndDensity = general.user ("fogdistanceenddensity", properties, 1.0f),
                .heightEnabled = general.user ("fogheight", properties, false),
                .heightColor = general.user ("fogheightcolor", properties, glm::vec3 (0.0f)),
                .heightStart = general.user ("fogheightstart", properties, 1.0f),
                .heightEnd = general.user ("fogheightend", properties, -3.0f),
                .heightStartDensity = general.user ("fogheightstartdensity", properties, 0.0f),
                .heightEndDensity = general.user ("fogheightenddensity", properties, 1.0f),
            },
            .lightConfig = parseLightConfig (general),
            .camera = {
                // a scene without these keys keeps the scene constructor's flags (+224 = 38, bloom 2,
                // camerafade 4, clearenabled 0x20); live WE on the Windows VM blooms a scene that has no "bloom" key
                .fade = general.user ("camerafade", properties, true),
                .preview = general.optional ("camerapreview", false),
                .bloom = {
                    .enabled = general.user ("bloom", properties, true),
                    .strength = general.user ("bloomstrength", properties, 2.0f),
                    .threshold = general.user ("bloomthreshold", properties, 0.65f),
                    .hdr = general.user ("hdr", properties, false),
                    .hdrStrength = general.user ("bloomhdrstrength", properties, 2.0f),
                    .hdrThreshold = general.user ("bloomhdrthreshold", properties, 1.0f),
                    .hdrFeather = general.user ("bloomhdrfeather", properties, 0.1f),
                    .hdrScatter = general.user ("bloomhdrscatter", properties, 1.619f),
                    .hdrIterations = general.user ("bloomhdriterations", properties, 8),
                    .tint = general.user ("bloomtint", properties, glm::vec3 (1.0f)),
                },
                .parallax = {
                    .enabled = general.user ("cameraparallax", properties, false),
                    .amount = general.user ("cameraparallaxamount", properties, 0.5f),
                    .delay = general.user ("cameraparallaxdelay", properties, 0.1f),
                    .mouseInfluence = general.user ("cameraparallaxmouseinfluence", properties, 0.5f),
                },
                .shake = {
                    .enabled = general.user ("camerashake", properties, false),
                    .amplitude = general.user ("camerashakeamplitude", properties, 0.5f),
                    .roughness = general.user ("camerashakeroughness", properties, 1.0f),
                    .speed = general.user ("camerashakespeed", properties, 3.0f),
                },
                .configuration = {
                    .center = camera.require <glm::vec3> ("center", "Camera must have a center position"),
                    .eye = camera.require <glm::vec3> ("eye", "Camera must have an eye position"),
                    .up = camera.require <glm::vec3> ("up", "Camera must have an up position"),
                },
                .paths = parseCameraPaths (camera, project),
                .projection = {
                    .width  = projectionWidth,
                    .height = projectionHeight,
                    .isAuto = sizedByContent,
                    .isPerspective = perspective,
                    .nearz = general.user ("nearz", properties, 0.1f),
                    .farz = general.user ("farz", properties, 10000.0f),
                    .fov = general.user ("fov", properties, 50.0f),
                    .perspectiveOverrideFov = general.user ("perspectiveoverridefov", properties, 95.0f),
                    .zoom = general.user ("zoom", properties, 1.0f),
                }
            },
            .transparentSorting = general.user ("transparentsorting", properties, false),
            .customSortOrder = general.user ("customsortorder", properties, false),
            .spriteSheetRefreshSync = spriteSheetRefreshSync,
            .physics = {
                .gravityDirection = general.user ("gravitydirection", properties, glm::vec3 (0.0f, -1.0f, 0.0f)),
                .gravityStrength = general.user ("gravitystrength", properties, 1.0f),
                .windEnabled = general.user ("windenabled", properties, false),
                .windDirection = general.user ("winddirection", properties, glm::vec3 (0.70710677f, 0.70710677f, 0.0f)),
                .windStrength = general.user ("windstrength", properties, 1.0f),
            },
            .engineProperties = parseEngineProperties (general, objects, perspective),
            .objects = std::move (parsedObjects),
            .ids = ids,
            .globalAnimations = project.globalAnimations,
        }
    );
}

VideoUniquePtr WallpaperParser::parseVideo (const JSON& file, Project& project) {
    return std::make_unique<Video> (WallpaperData { .filename = file, .project = project });
}

StillImageUniquePtr WallpaperParser::parseStillImage (const JSON& file, Project& project) {
    return std::make_unique<StillImage> (WallpaperData { .filename = file, .project = project });
}

WebUniquePtr WallpaperParser::parseWeb (const JSON& file, Project& project) {
    return std::make_unique<Web> (WallpaperData {
	.filename = file,
	.project = project,
    });
}

namespace {
// WE only logs an object whose files it cannot load, the layer itself stays for its children and scripts
ObjectUniquePtr parseObjectOrGroup (const JSON& data, const Project& project) {
    try {
	return ObjectParser::parse (data, project);
    } catch (const std::exception& e) {
	const auto name = data.is_object () ? data.find ("name") : data.end ();

	sLog.error ("Cannot load object ", name != data.end () ? name->dump () : "without a name", ": ", e.what ());
    }

    try {
	JSON group = data;

	for (const auto* type :
	     { "image", "sound", "particle", "text", "light", "model", "camera", "sprite", "shape" }) {
	    group.erase (type);
	}

	return ObjectParser::parse (group, project);
    } catch (const std::exception&) {
	return nullptr;
    }
}
}

ObjectList WallpaperParser::parseObjects (const JSON& objects, const Project& project, ObjectIds& ids) {
    ObjectList result = {};
    bool hasText = false;

    ids.allocate ();

    for (const auto& cur : objects) {
	auto parsed = parseObjectOrGroup (cur, project);

	if (parsed == nullptr) {
	    continue;
	}

	auto& object = result.emplace_back (std::move (parsed));
	const auto idIt = cur.find ("id");

	object->id = ids.place (*object, idIt != cur.end () && idIt->is_number ());
	ids.loadsOf (*object, project.assetLocator.get ());
	hasText = hasText || object->is<Text> ();
    }

    ids.finishLoad (hasText);

    dropDeepPassthroughParents (result);

    return result;
}