#include "WallpaperEngine/Data/Utils/LowerCase.h"
#include "WallpaperEngine/Render/Objects/CImage.h"
#include "WallpaperEngine/Render/Objects/CMesh.h"
#include "WallpaperEngine/Render/Objects/CSound.h"
#include "WallpaperEngine/Render/Objects/CText.h"

#include "CScene.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Scripting/Adapters/ScriptableObjectAdapter.h"
#include "WallpaperEngine/Scripting/ScriptableObject.h"

#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Data/Parsers/MaterialParser.h"
#include "WallpaperEngine/Data/Parsers/ObjectParser.h"
#include "WallpaperEngine/Render/Shaders/GLSLContext.h"
#include "WallpaperEngine/Render/Shaders/Shader.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <regex>
#include <set>
#include <string_view>

extern double g_Time;
extern double g_TimeLast;
extern double g_RealTime;

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Data::Parsers;
using namespace WallpaperEngine::Render::Wallpapers;

std::vector<CObject*> CScene::getLayers () const { return this->m_objectsByRenderOrder; }

// scripts count without the layers they destroyed earlier in the frame, those are still in the render order (WE 2.9.72
// `sub_14017ED10`, `sub_14017CAB0`)
int CScene::getObjectIndex (const CObject* object) const {
    int index = 0;

    for (const auto* layer : this->m_objectsByRenderOrder) {
	const bool gone = this->isPendingDestroy (*layer);

	if (layer == object) {
	    return gone ? -1 : index;
	}

	index += gone ? 0 : 1;
    }

    return -1;
}

size_t CScene::layerSlot (uint32_t index) const {
    if (this->m_pendingDestroy.empty ()) {
	return std::min<size_t> (index, this->m_objectsByRenderOrder.size ());
    }

    size_t slot = 0;

    for (; slot < this->m_objectsByRenderOrder.size (); slot++) {
	if (!this->isPendingDestroy (*this->m_objectsByRenderOrder[slot]) && index-- == 0) {
	    break;
	}
    }

    return slot;
}

CObject* CScene::getLayerAt (uint32_t index) const {
    const size_t slot = this->layerSlot (index);

    return slot < this->m_objectsByRenderOrder.size () ? this->m_objectsByRenderOrder[slot] : nullptr;
}

CObject* CScene::getLayerById (const long id) const {
    const auto layer = std::ranges::find_if (this->m_objectsByRenderOrder, [this, id] (const CObject* object) {
	return object->getScriptId () == id && !this->isPendingDestroy (*object);
    });

    return layer != this->m_objectsByRenderOrder.end () ? *layer : nullptr;
}

void CScene::appendLayer (CObject* object) { this->m_objectsByRenderOrder.push_back (object); }

namespace {
// the other layers a layer's json names: its parent, the paths it follows, what a particle reads
template <typename Replacement> void replaceLayerIds (JSON& config, const Replacement& replacement) {
    const auto replace = [&replacement] (JSON& owner, const char* key) {
	const auto found = owner.find (key);

	if (found == owner.end () || !found->is_number_integer ()) {
	    return;
	}

	if (const std::optional<int> id = replacement (found->template get<int> ())) {
	    *found = *id;
	}
    };

    for (const char* key : { "parent", "pathsource", "pathdeformsource" }) {
	replace (config, key);
    }

    if (const auto records = config.find ("dependencies"); records != config.end () && records->is_array ()) {
	for (auto& record : *records) {
	    if (record.is_object ()) {
		replace (record, "id");
	    }
	}
    }
}
}

// WE 2.9 (wallpaper64 object id reader): a numeric, non-zero "id" of the object a script hands to createLayer is the
// layer's id; anything else gets the next free one
int CScene::scriptLayerId (const JSON& layerJson) const {
    const auto found = layerJson.find ("id");

    if (found == layerJson.end () || !found->is_number ()) {
	return 0;
    }

    const double value = std::trunc (found->get<double> ());

    if (value < 1.0 || value > static_cast<double> (std::numeric_limits<int>::max ())) {
	return 0;
    }

    return static_cast<int> (value);
}

// WE refuses createLayer while the scene has 2048 layers (not counting those waiting to be destroyed)
bool CScene::layerLimitReached () const {
    return this->m_objectsByRenderOrder.size () - this->m_pendingDestroy.size () >= 2048;
}

int CScene::allocateLayerId () {
    int id = 0;

    do {
	id = this->m_ids.allocate ();
    } while (this->m_objects.contains (id) || this->m_dynamicObjectData.contains (id));

    return id;
}

Render::CObject* CScene::buildLayer (JSON layerJson, bool keepScriptId) {
    const int asked = keepScriptId ? this->scriptLayerId (layerJson) : 0;
    int id = asked;

    if (keepScriptId) {
	replaceLayerIds (layerJson, [this] (const int other) -> std::optional<int> {
	    const auto* layer = this->getLayerById (other);
	    return layer != nullptr ? std::optional (layer->getId ()) : std::nullopt;
	});
    }

    if (id != 0) {
	this->m_ids.take (id);
	// WE keeps a taken id too, getLayerByID finds the first layer that has it. Ours lives on for some frames after
	// its end, so this one goes by an id of its own inside
	if (this->m_objects.contains (id) || this->m_dynamicObjectData.contains (id)) {
	    id = this->m_unreachableLayerId++;
	}
    } else {
	id = this->allocateLayerId ();
    }

    layerJson["id"] = id;
    if (!layerJson.contains ("name") || !layerJson["name"].is_string ()) {
	// a layer made by a script without a name has the empty one in WE (live probe api_cases.py misc3)
	layerJson["name"] = "";
    }
    if (!layerJson.contains ("visible")) {
	layerJson["visible"] = true;
    }

    auto objectData = ObjectParser::parse (layerJson, this->getScene ().project);
    this->m_ids.loadsOf (*objectData, this->getScene ().project.assetLocator.get ());
    Render::CObject* renderObject = this->createObject (*objectData);

    if (renderObject == nullptr) {
	return nullptr;
    }

    if (asked != 0) {
	renderObject->setScriptId (asked);
    }

    const Object& object = *this->m_dynamicObjectData.emplace (id, std::move (objectData)).first->second;

    this->appendLayer (renderObject);

    // a group is set up before it gets its children, also the copy of one
    if (const auto parent = object.parent; parent.has_value ()) {
	if (auto* owner = this->getObject (*parent); owner != nullptr && owner->is<Objects::CImage> ()) {
	    owner->as<Objects::CImage> ()->takePassthroughChild ();
	}
    }

    this->markEmitterSources (object);

    return renderObject;
}

// scripts write into createLayer()'s result without a null check, so failures get a scriptable, non-rendering
// placeholder
Render::CObject* CScene::createPlaceholderLayer () {
    try {
	const int id = this->allocateLayerId ();
	const JSON placeholderJson = { { "id", id }, { "name", "" }, { "visible", true } };
	auto objectData = ObjectParser::parse (placeholderJson, this->getScene ().project);
	auto* renderObject = new Scripting::ScriptableObject (*this, *objectData);

	this->m_objects.emplace (renderObject->getId (), renderObject);
	this->m_dynamicObjectData.emplace (id, std::move (objectData));
	this->appendLayer (renderObject);

	return renderObject;
    } catch (const std::exception& placeholderError) {
	sLog.error ("createLayer placeholder fallback also failed: ", placeholderError.what ());
	return nullptr;
    }
}

std::optional<std::pair<std::string, std::string>> CScene::createLayerKey (const std::string& scriptPath) {
    // backslashes become slashes, leading slashes are dropped, the first folder picks the
    // kind (exact, case sensitive), anything else creates nothing (live WE 2.8.42, probes/create_layer_paths.py)
    std::string path = scriptPath;

    std::ranges::replace (path, '\\', '/');
    path.erase (0, path.find_first_not_of ('/'));

    const auto slash = path.find ('/');
    const std::string folder = path.substr (0, slash);

    static constexpr std::array<std::pair<std::string_view, const char*>, 3> kinds
	= { { { "particles", "particle" }, { "materials", "sprite" }, { "sounds", "sound" } } };

    for (const auto& [name, kind] : kinds) {
	if (folder == name) {
	    return std::pair { kind, path };
	}
    }

    if (folder != "models") {
	return std::nullopt;
    }

    const auto nameStart = path.rfind ('/') + 1;
    const auto dot = path.rfind ('.');
    const std::string extension
	= Data::Utils::lowerCase (dot != std::string::npos && dot >= nameStart ? path.substr (dot) : "");

    return std::pair { extension == ".json" ? "image" : "model", path };
}

Render::CObject* CScene::createLayer (const std::string& scriptPath) {
    const auto layerKey = createLayerKey (scriptPath);

    if (!layerKey.has_value () || this->layerLimitReached ()) {
	return nullptr;
    }

    const std::string& key = layerKey->first;
    const std::string& imagePath = layerKey->second;

    // createObject() throws on a missing asset, and unwinding a C++ exception through the V8 callback is undefined
    // behavior
    try {
	const auto cached = this->m_createLayerAliases.find (imagePath);
	auto* layer
	    = this->buildLayer ({ { key, cached != this->m_createLayerAliases.end () ? cached->second : imagePath } });

	return layer != nullptr ? layer : this->createPlaceholderLayer ();
    } catch (const std::exception& e) {
	if (!this->m_createLayerAliases.contains (imagePath)) {
	    if (const auto aliased = this->workshopAliased (JSON { { key, imagePath } }, { key.c_str () })) {
		try {
		    auto* layer = this->buildLayer (*aliased);
		    this->m_createLayerAliases.emplace (imagePath, (*aliased)[key].get<std::string> ());
		    return layer != nullptr ? layer : this->createPlaceholderLayer ();
		} catch (const std::exception& aliasError) {
		    sLog.error ("createLayer: workshop-dependency copy also failed: ", aliasError.what ());
		    return this->createPlaceholderLayer ();
		}
	    }
	}

	sLog.error ("createLayer failed for '", imagePath, "', falling back to an invisible placeholder: ", e.what ());

	return this->createPlaceholderLayer ();
    }
}

// scripts written against a workshop dependency's original layout use the un-prefixed name, and scenescript64
//  sends these values through the path resolver, which falls back to the dependency's prefixed copy
std::optional<JSON> CScene::workshopAliased (const JSON& config, std::initializer_list<const char*> keys) const {
    JSON aliased = config;
    bool changed = false;

    for (const char* key : keys) {
	const auto it = aliased.find (key);

	if (it == aliased.end () || !it->is_string ()) {
	    continue;
	}

	const auto alias
	    = this->getScene ().project.assetLocator->resolveWorkshopDependencyAlias (it->get<std::string> ());

	if (!alias.has_value ()) {
	    continue;
	}

	sLog.out (
	    "createLayer: '", it->get<std::string> (), "' not found, using workshop-dependency copy '",
	    alias->string (), "'"
	);
	*it = alias->string ();
	changed = true;
    }

    return changed ? std::optional<JSON> (std::move (aliased)) : std::nullopt;
}

Render::CObject* CScene::createLayerFromConfig (JSON config) {
    // WE: a config with "color" and no layer type key becomes a solid layer
    static constexpr std::array layerTypes
	= { "model", "particle", "sprite", "image", "text", "light", "sound", "camera" };

    if ((config.contains ("color") || config.empty ())
	&& std::ranges::none_of (layerTypes, [&config] (const char* key) { return config.contains (key); })) {
	// ortho scenes get the depth tested material
	config["image"] = this->getCamera ().isOrthogonal () ? "models/util/solidlayer_depthtest.json"
							     : "models/util/solidlayer.json";
    }

    if (this->layerLimitReached ()) {
	return nullptr;
    }

    try {
	auto* layer = this->buildLayer (config, true);

	return layer != nullptr ? layer : this->createPlaceholderLayer ();
    } catch (const std::exception& e) {
	if (const auto aliased = this->workshopAliased (config, { "particle", "sprite", "image", "font", "path" })) {
	    try {
		auto* layer = this->buildLayer (*aliased, true);

		return layer != nullptr ? layer : this->createPlaceholderLayer ();
	    } catch (const std::exception& aliasError) {
		sLog.error ("createLayer: workshop-dependency copy also failed: ", aliasError.what ());
		return this->createPlaceholderLayer ();
	    }
	}

	sLog.error (
	    "createLayer failed for ", config.dump (), ", falling back to an invisible placeholder: ", e.what ()
	);
	return this->createPlaceholderLayer ();
    }
}

namespace {
JSON jsonOfValue (const DynamicValue& value) {
    switch (value.getType ()) {
	case DynamicValue::Boolean:
	    return value.getBool ();
	case DynamicValue::Int:
	    return value.getInt ();
	case DynamicValue::Float:
	    return value.getFloat ();
	case DynamicValue::String:
	    return value.getString ();
	case DynamicValue::Vec2:
	    {
		const auto& v = value.getVec2 ();
		return std::to_string (v.x) + " " + std::to_string (v.y);
	    }
	case DynamicValue::Vec3:
	    {
		const auto& v = value.getVec3 ();
		return std::to_string (v.x) + " " + std::to_string (v.y) + " " + std::to_string (v.z);
	    }
	case DynamicValue::Vec4:
	    {
		const auto& v = value.getVec4 ();
		return std::to_string (v.x) + " " + std::to_string (v.y) + " " + std::to_string (v.z) + " "
		    + std::to_string (v.w);
	    }
	default:
	    return nullptr;
    }
}
}

// WE 2.9: the layer and its descendants, each from its scene json with the script visible
// properties as they are now; new ids, parents and path references inside the copy point at the copies. Layers
// destroyed earlier in the frame are neither copied nor counted
Render::CObject* CScene::duplicateLayer (const CObject& layer) {
    std::vector<const CObject*> subtree { &layer };

    for (size_t index = 0; index < subtree.size (); index++) {
	const int parentId = subtree[index]->getId ();

	for (const auto* object : this->m_objectsByRenderOrder) {
	    if (object->getObject ().parent == parentId && !this->isPendingDestroy (*object)
		&& std::ranges::find (subtree, object) == subtree.end ()) {
		subtree.push_back (object);
	    }
	}
    }

    if (this->m_objectsByRenderOrder.size () - this->getPendingDestroyCount () + subtree.size () > 0x800) {
	return nullptr;
    }

    // WE puts the copies, the root first, right behind the last of the originals
    int place = 0;
    for (const auto* object : subtree) {
	place = std::max (place, this->getObjectIndex (object) + 1);
    }

    std::map<int, int> copies;
    CObject* root = nullptr;

    for (const auto* object : subtree) {
	JSON config
	    = JSON::parse (object->getObject ().initialConfig.empty () ? "{}" : object->getObject ().initialConfig);

	if (const auto* scriptable = dynamic_cast<const Scripting::ScriptableObject*> (object)) {
	    for (const auto& [name, entry] : scriptable->getProperties ()) {
		// WE writes every member it lists, set in the file or not; ours also keeps internal entries (effect and
		// animation layer constants) whose names are no scene.json keys
		if (!entry.sceneKey) {
		    continue;
		}

		JSON value = jsonOfValue (entry.value);

		if (value.is_null ()) {
		    continue;
		}

		auto& slot = config[name];

		if (slot.is_object () && slot.contains ("value")) {
		    slot["value"] = std::move (value);
		} else if (!slot.is_object ()) {
		    slot = std::move (value);
		}
	    }
	}

	// the parent of now, a script may have set another one than the file; one outside of the copy (the root's, or
	// where a copied script just moved the original to) stays
	if (const auto& parent = object->getObject ().parent; parent.has_value ()) {
	    const auto copied = copies.find (*parent);

	    config["parent"] = copied != copies.end () ? copied->second : *parent;
	} else {
	    config.erase ("parent");
	}

	CObject* copy = nullptr;

	try {
	    copy = this->buildLayer (config);
	} catch (const std::exception& e) {
	    sLog.error ("duplicateLayer: ", e.what ());
	}

	if (copy == nullptr) {
	    break;
	}

	copies[object->getId ()] = copy->getId ();
	this->sortLayer (copy, static_cast<uint32_t> (place++));
	root = root == nullptr ? copy : root;
    }

    this->pointAtCopies (copies);
    return root;
}

// WE goes over the finished copies once more: the path or the image a layer names may be copied after it
void CScene::pointAtCopies (const std::map<int, int>& copies) {
    for (const int id : copies | std::views::values) {
	auto& data = *this->m_dynamicObjectData.at (id);
	JSON config = JSON::parse (data.initialConfig);

	replaceLayerIds (config, [&copies] (const int other) -> std::optional<int> {
	    const auto copied = copies.find (other);
	    return copied != copies.end () ? std::optional (copied->second) : std::nullopt;
	});

	data.initialConfig = config.dump ();
	ObjectParser::readLayerReferences (config, data);
	this->markEmitterSources (data);
    }
}

// a hidden layer a particle system emits from has to fill its buffer
void CScene::markEmitterSources (const Object& object) {
    for (const auto& record : object.componentDependencies) {
	auto* source = record.type == "emitterimage" ? this->getObject (record.id) : nullptr;

	if (source != nullptr && source->is<Objects::CImage> ()) {
	    source->as<Objects::CImage> ()->markAsEmitterSource ();
	} else if (source != nullptr && source->is<Objects::CText> ()) {
	    source->as<Objects::CText> ()->markAsDependency ();
	}
    }
}

bool CScene::sortLayer (CObject* object, uint32_t index) {
    const auto current = std::ranges::find (this->m_objectsByRenderOrder, object);

    if (current == this->m_objectsByRenderOrder.end () || this->isPendingDestroy (*object)) {
	return false;
    }

    // the original reads the index as unsigned and puts anything past the end last
    const auto count = this->m_objectsByRenderOrder.size () - this->getPendingDestroyCount ();
    const size_t slot = this->layerSlot (std::min (index, static_cast<uint32_t> (count - 1)));

    this->m_objectsByRenderOrder.erase (current);
    this->m_objectsByRenderOrder.insert (
	this->m_objectsByRenderOrder.begin () + static_cast<std::ptrdiff_t> (slot), object
    );

    return true;
}

uint32_t CScene::createModelData (const ModelData::Config& config, ModelData::Error& error) {
    return this->m_modelData.create (
	config,
	[this] (const std::string& material, uint32_t format) {
	    return this->checkModelDataMaterial (material, format);
	},
	error
    );
}

void CScene::applyModelData (uint32_t token, const ModelData::Config& config, bool replace, ModelData::Error& error) {
    this->m_modelData.apply (
	token, config, replace,
	[this] (const std::string& material, uint32_t format) {
	    return this->checkModelDataMaterial (material, format);
	},
	error
    );
}

void CScene::destroyModelData (uint32_t token) { this->m_modelData.release (token); }

std::shared_ptr<ModelData::Model> CScene::acquireModelData (int token) { return this->m_modelData.acquire (token); }

void CScene::storeParsedModel (const std::string& filename, std::shared_ptr<Objects::ParsedModel> parsed) {
    const Debugging::LockGuard lock (this->m_modelFilesMutex);

    this->m_parsedModels.emplace (filename, std::move (parsed));
}

std::shared_ptr<Objects::ParsedModel> CScene::takeParsedModel (const std::string& filename) {
    const Debugging::LockGuard lock (this->m_modelFilesMutex);
    const auto found = this->m_parsedModels.find (filename);

    if (found == this->m_parsedModels.end ()) {
	return nullptr;
    }

    auto parsed = std::move (found->second);

    this->m_parsedModels.erase (found);

    return parsed;
}

std::shared_ptr<const std::vector<char>> CScene::readModelFile (const std::string& filename) {
    {
	const Debugging::LockGuard lock (this->m_modelFilesMutex);

	if (const auto it = this->m_modelFiles.find (filename); it != this->m_modelFiles.end ()) {
	    return it->second;
	}
    }

    const auto stream = this->getScene ().project.assetLocator->read (filename);
    auto data = std::make_shared<std::vector<char>> ();

    stream->seekg (0, std::ios::end);

    if (const auto size = stream->tellg (); size > 0) {
	data->resize (static_cast<size_t> (size));
	stream->seekg (0, std::ios::beg);
	stream->read (data->data (), size);
	data->resize (static_cast<size_t> (stream->gcount ()));
    } else {
	stream->clear ();
	stream->seekg (0, std::ios::beg);
    }

    char buffer[65536];

    while (stream->read (buffer, sizeof (buffer)) || stream->gcount () > 0) {
	data->insert (data->end (), buffer, buffer + stream->gcount ());
    }

    if (this->m_loading) {
	const Debugging::LockGuard lock (this->m_modelFilesMutex);

	return this->m_modelFiles.emplace (filename, data).first->second;
    }

    return data;
}

void CScene::releaseModelData (uint32_t token) { this->m_modelData.release (token); }

namespace {
std::set<std::string> providedSemantics (const uint32_t format) {
    // semantic of every vertex format bit and of every attribute name WE's shader translation knows, WE only compares
    // semantic names
    static const std::pair<uint32_t, const char*> formatSemantics[] = {
	{ 0x1, "POSITION" },      { 0x10000, "POSITION" },      { 0x2000000, "POSITION" },    { 0x2, "NORMAL" },
	{ 0x4, "TANGENT" },       { 0x800000, "BLENDINDICES" }, { 0x1000000, "BLENDWEIGHT" }, { 0x8, "TEXCOORD" },
	{ 0x10, "TEXCOORD" },     { 0x20, "TEXCOORD" },         { 0x40, "TEXCOORD" },         { 0x80, "TEXCOORD" },
	{ 0x100, "TEXCOORD" },    { 0x200, "TEXCOORD" },        { 0x400, "TEXCOORD" },        { 0x800, "TEXCOORD" },
	{ 0x1000, "TEXCOORD" },   { 0x2000, "TEXCOORD" },       { 0x4000, "TEXCOORD" },       { 0x20000, "TEXCOORD" },
	{ 0x40000, "TEXCOORD" },  { 0x80000, "TEXCOORD" },      { 0x100000, "TEXCOORD" },     { 0x200000, "TEXCOORD" },
	{ 0x400000, "TEXCOORD" }, { 0x8000, "COLOR" },
    };

    std::set<std::string> provided;

    for (const auto& [bit, semantic] : formatSemantics) {
	if (format & bit) {
	    provided.insert (semantic);
	}
    }

    return provided;
}

// whether the vertex shader reads an input whose semantic the vertex format does not carry
bool needsMoreVertexData (const std::string& vertexSource, const std::set<std::string>& provided) {
    static const std::map<std::string, std::string> attributeSemantics = {
	{ "a_Position", "POSITION" },        { "a_PositionVec4", "POSITION" },
	{ "a_PositionC1", "POSITION" },      { "a_Normal", "NORMAL" },
	{ "a_Tangent4", "TANGENT" },         { "a_BlendIndices", "BLENDINDICES" },
	{ "a_BlendWeights", "BLENDWEIGHT" }, { "a_TexCoord", "TEXCOORD" },
	{ "a_TexCoordVec3", "TEXCOORD" },    { "a_TexCoordVec4", "TEXCOORD" },
	{ "a_TexCoordC1", "TEXCOORD" },      { "a_TexCoordVec3C1", "TEXCOORD" },
	{ "a_TexCoordVec4C1", "TEXCOORD" },  { "a_TexCoordC2", "TEXCOORD" },
	{ "a_TexCoordVec3C2", "TEXCOORD" },  { "a_TexCoordVec4C2", "TEXCOORD" },
	{ "a_TexCoordC3", "TEXCOORD" },      { "a_TexCoordVec3C3", "TEXCOORD" },
	{ "a_TexCoordVec4C3", "TEXCOORD" },  { "a_TexCoordC4", "TEXCOORD" },
	{ "a_TexCoordVec3C4", "TEXCOORD" },  { "a_TexCoordVec4C4", "TEXCOORD" },
	{ "a_TexCoordC5", "TEXCOORD" },      { "a_TexCoordVec3C5", "TEXCOORD" },
	{ "a_TexCoordVec4C5", "TEXCOORD" },  { "a_Color", "COLOR" },
    };
    static const std::regex input (R"(\bin\s+\w+\s+(a_\w+)\s*;)");

    // the translation keeps the original source in an "#if 0" block at the end, that doesn't count
    const std::string code = vertexSource.substr (0, vertexSource.rfind ("\n#if 0"));

    for (std::sregex_iterator it (code.begin (), code.end (), input), end; it != end; ++it) {
	const std::string name = (*it)[1].str ();
	const auto semantic = attributeSemantics.find (name);
	const std::regex use ("\\b" + name + "\\b");
	const auto uses
	    = std::distance (std::sregex_iterator (code.begin (), code.end (), use), std::sregex_iterator ());

	// the D3D input signature only has the inputs the shader reads: live WE takes a position-only shape
	// with util/flat.json, whose flat.vert declares a_Color but only reads it with VERTEXCOLOR
	if (uses < 2) {
	    continue;
	}

	if (semantic != attributeSemantics.end () && !provided.contains (semantic->second)) {
	    return true;
	}
    }

    return false;
}

// the program WE compiles for the material by itself: the pass's combos plus the scene wide defines
// every pass gets
ModelData::Error checkMaterialShader (
    const Project& project, const MaterialPass& pass, const std::string& material, const uint32_t format,
    const bool ortho, const bool hdr
) {
    ComboMap combos = pass.combos;
    const ComboMap overrideCombos;
    const TextureMap overrideTextures;

    if (ortho) {
	combos.insert_or_assign ("SCENE_ORTHO", 1);
    }

    if (hdr) {
	combos.insert_or_assign ("HDR", 1);
    }

    try {
	Shaders::Shader shader (
	    *project.assetLocator, pass.shader, combos, overrideCombos, pass.textures, overrideTextures
	);
	const auto sources
	    = WallpaperEngine::Render::Shaders::GLSLContext::toGlsl (shader.vertex (), shader.fragment (), pass.shader);

	return needsMoreVertexData (sources.vertex, providedSemantics (format))
	    ? ModelData::Error::ShaderExpectingMoreVertexData
	    : ModelData::Error::None;
    } catch (const std::exception& e) {
	sLog.error ("Model data material ", material, " has no usable shader: ", e.what ());
	return ModelData::Error::InvalidMaterial;
    }
}
}

ModelData::Error CScene::checkModelDataMaterial (const std::string& material, uint32_t format) {
    const auto key = std::make_pair (material, format);

    if (const auto cached = this->m_modelDataMaterialChecks.find (key);
	cached != this->m_modelDataMaterialChecks.end ()) {
	return cached->second;
    }

    const auto& project = this->getScene ().project;
    const auto loaded = Data::Parsers::MaterialParser::load (project, material);
    const ModelData::Error result = loaded == nullptr || loaded->passes.empty ()
	? ModelData::Error::InvalidMaterial
	: checkMaterialShader (
	      project, *loaded->passes.front (), material, format, this->getCamera ().isOrthogonal (), this->isHDR ()
	  );

    this->m_modelDataMaterialChecks.emplace (key, result);
    return result;
}
