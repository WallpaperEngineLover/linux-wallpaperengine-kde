#include "WallpaperEngine/Data/Utils/LowerCase.h"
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
#include <cstdlib>
#include <regex>
#include <set>
#include <string_view>

extern float g_Time;
extern float g_TimeLast;
extern float g_RealTime;

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Data::Parsers;
using namespace WallpaperEngine::Render::Wallpapers;

std::vector<CObject*> CScene::getLayers () const { return this->m_objectsByRenderOrder; }

int CScene::getObjectIndex (const CObject* object) const {
    const auto layers = this->getLayers ();
    const auto it = std::ranges::find (layers, object);

    if (it == layers.end ()) {
	return -1;
    }

    return static_cast<int> (std::distance (layers.begin (), it));
}

void CScene::appendLayer (CObject* object) { this->m_objectsByRenderOrder.push_back (object); }

Render::CObject* CScene::buildLayer (JSON layerJson) {
    const int id = this->m_nextDynamicLayerId++;

    layerJson["id"] = id;
    if (!layerJson.contains ("name") || !layerJson["name"].is_string ()) {
	// a layer made by a script without a name has the empty one in WE (live probe api_cases.py misc3)
	layerJson["name"] = "";
    }
    if (!layerJson.contains ("visible")) {
	layerJson["visible"] = true;
    }

    auto objectData = ObjectParser::parse (layerJson, this->getScene ().project);
    Render::CObject* renderObject = this->createObject (*objectData);

    if (renderObject == nullptr) {
	return nullptr;
    }

    this->m_dynamicObjectData.emplace (id, std::move (objectData));
    this->appendLayer (renderObject);

    return renderObject;
}

// scripts write into createLayer()'s result without a null check, so failures get a scriptable, non-rendering
// placeholder
Render::CObject* CScene::createPlaceholderLayer () {
    try {
	const int id = this->m_nextDynamicLayerId++;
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
    // scenescript64 sub_181633290: backslashes become slashes, leading slashes are dropped, the first folder picks the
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

    if (!layerKey.has_value ()) {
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
		    return layer;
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
// (sub_18162EFA0) sends these values through the path resolver, which falls back to the dependency's prefixed copy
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
    // WE (scenescript64 sub_180011340): a config with "color" and no layer type key becomes a solid layer
    static constexpr std::array layerTypes
	= { "model", "particle", "sprite", "image", "text", "light", "sound", "camera" };

    if (config.contains ("color")
	&& std::ranges::none_of (layerTypes, [&config] (const char* key) { return config.contains (key); })) {
	// ortho scenes get the depth tested material (sub_181633290)
	config["image"] = this->getCamera ().isOrthogonal () ? "models/util/solidlayer_depthtest.json"
							     : "models/util/solidlayer.json";
    }

    try {
	return this->buildLayer (config);
    } catch (const std::exception& e) {
	if (const auto aliased = this->workshopAliased (config, { "particle", "sprite", "image", "font", "path" })) {
	    try {
		return this->buildLayer (*aliased);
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

bool CScene::sortLayer (CObject* object, uint32_t index) {
    const auto current = std::ranges::find (this->m_objectsByRenderOrder, object);

    if (current == this->m_objectsByRenderOrder.end ()) {
	return false;
    }

    this->m_objectsByRenderOrder.erase (current);

    // index counts script-visible layers, so place it before whichever layer currently holds that slot; the original
    // reads it as unsigned and puts anything past the end last
    const auto layers = this->getLayers ();
    const auto clampedIndex = std::min<size_t> (index, layers.size ());
    const auto before = clampedIndex < layers.size ()
	? std::ranges::find (this->m_objectsByRenderOrder, layers[clampedIndex])
	: this->m_objectsByRenderOrder.end ();

    this->m_objectsByRenderOrder.insert (before, object);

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
    // semantic of every vertex format bit and of every attribute name WE's shader translation knows (0x140482AF0,
    // 0x140484A90), sub_1400D7B60 only compares semantic names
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

// the program WE compiles for the material by itself (sub_1401A5C40): the pass's combos plus the scene wide defines
// every pass gets
ModelData::Error checkMaterialShader (
    const Project& project, const MaterialPass& pass, const std::string& material, const uint32_t format,
    const bool ortho, const bool hdr
) {
    ComboMap combos = pass.combos;
    const ComboMap overrideCombos;
    const TextureMap overrideTextures;
    static const ShaderConstantMap noConstants;

    if (ortho) {
	combos.insert_or_assign ("SCENE_ORTHO", 1);
    }

    if (hdr) {
	combos.insert_or_assign ("HDR", 1);
    }

    try {
	Shaders::Shader shader (
	    *project.assetLocator, pass.shader, combos, overrideCombos, pass.textures, overrideTextures, noConstants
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
