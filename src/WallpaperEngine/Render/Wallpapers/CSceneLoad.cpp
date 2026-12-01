#include "WallpaperEngine/Debugging/Profiling.h"
#include "WallpaperEngine/Render/DepthRange.h"
#include "WallpaperEngine/Render/Objects/CCamera.h"
#include "WallpaperEngine/Render/Objects/CImage.h"
#include "WallpaperEngine/Render/Objects/CLight.h"
#include "WallpaperEngine/Render/Objects/CMesh.h"
#include "WallpaperEngine/Render/Objects/CParticle.h"
#include "WallpaperEngine/Render/Objects/CSound.h"
#include "WallpaperEngine/Render/Objects/CText.h"
#include "WallpaperEngine/Render/Objects/PuppetMeshFile.h"

#include "WallpaperEngine/Render/TextureNames.h"
#include "WallpaperEngine/Render/WallpaperState.h"

#include "CScene.h"
#include "WallpaperEngine/Led/LedHub.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Scripting/Adapters/ScriptableObjectAdapter.h"
#include "WallpaperEngine/Scripting/SceneSettings.h"
#include "WallpaperEngine/Scripting/ScriptableObject.h"

#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Data/Parsers/MaterialParser.h"
#include "WallpaperEngine/Data/Parsers/ObjectParser.h"
#include "WallpaperEngine/Render/Shaders/GLSLContext.h"
#include "WallpaperEngine/Render/Shaders/Shader.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <ranges>
#include <set>
#include <string_view>
#include <unordered_map>

extern float g_Time;
extern float g_TimeLast;
extern float g_RealTime;

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Data::Parsers;
using namespace WallpaperEngine::Render::Wallpapers;

namespace {
// general properties go through sub_1401A4DB0 like object ones with the scene as owner, so they run scripts too
class SceneSettingsScripts final : public Scripting::ScriptableObject {
public:
    SceneSettingsScripts (CScene& owner, const Object& object, const Scene& scene) :
	CObject (owner, object), ScriptableObject (owner, object) {
	// scripts run in the order their properties are registered
	static constexpr std::string_view registrationOrder[] = { "ambientcolor",
								  "skylightcolor",
								  "clearcolor",
								  "fogdistance",
								  "fogdistancecolor",
								  "fogdistancestart",
								  "fogdistanceend",
								  "fogdistancestartdensity",
								  "fogdistanceenddensity",
								  "fogheight",
								  "fogheightcolor",
								  "fogheightstart",
								  "fogheightend",
								  "fogheightstartdensity",
								  "fogheightenddensity",
								  "camerafade",
								  "bloom",
								  "bloomstrength",
								  "bloomthreshold",
								  "hdr",
								  "bloomhdrstrength",
								  "bloomhdrthreshold",
								  "bloomhdrfeather",
								  "bloomhdrscatter",
								  "bloomhdriterations",
								  "bloomtint",
								  "cameraparallax",
								  "cameraparallaxamount",
								  "cameraparallaxdelay",
								  "cameraparallaxmouseinfluence",
								  "camerashake",
								  "camerashakeamplitude",
								  "camerashakeroughness",
								  "camerashakespeed",
								  "nearz",
								  "farz",
								  "fov",
								  "perspectiveoverridefov",
								  "zoom",
								  "transparentsorting",
								  "customsortorder",
								  "gravitydirection",
								  "gravitystrength",
								  "windenabled",
								  "winddirection",
								  "windstrength" };

	for (const auto name : registrationOrder) {
	    if (const auto* setting = Scripting::findSceneSetting (name); setting != nullptr) {
		this->registerProperty (std::string (name), *setting->get (scene)->value);
	    }
	}
    }
};
}

namespace {
void collectMaterialTextures (const Material* material, std::vector<std::string>& names) {
    if (material == nullptr) {
	return;
    }

    for (const auto& pass : material->passes) {
	for (const auto& texture : pass->textures | std::views::values) {
	    names.push_back (texture);
	}
    }
}

struct ShaderRequest {
    const Assets::AssetLocator* locator = nullptr;
    std::string name;
    ComboMap combos;
    ComboMap overrideCombos;
    TextureMap textures;
    TextureMap overrideTextures;
};

// the shaders a scene will build, each combo / texture variant once; the variants carry the combos the renderer adds
// on its own (PRELIGHTING, HDR, ALPHATOCOVERAGE, SCENE_ORTHO)
class ShaderRequestSet {
public:
    ShaderRequestSet (const Assets::AssetLocator& locator, const bool orthographic, const bool hdr) :
	m_locator (locator), m_orthographic (orthographic), m_hdr (hdr) { }

    void addMaterial (const Material* material, const ImageEffectPassOverride* override) {
	if (material == nullptr) {
	    return;
	}

	for (const auto& pass : material->passes) {
	    this->addPass (*pass, override);
	}
    }

    void addPass (const MaterialPass& pass, const ImageEffectPassOverride* override) {
	ShaderRequest request;

	request.locator = &this->m_locator;
	request.name
	    = override != nullptr && override->shaderOverride.has_value () ? *override->shaderOverride : pass.shader;
	request.combos = pass.combos;
	request.textures = pass.textures;

	if (override != nullptr) {
	    request.overrideCombos = override->combos;
	    request.overrideTextures = override->textures;
	}

	const auto enabled = [&request] (const std::string& name) {
	    if (const auto found = request.overrideCombos.find (name); found != request.overrideCombos.end ()) {
		return found->second != 0;
	    }

	    const auto found = request.combos.find (name);
	    return found != request.combos.end () && found->second != 0;
	};

	if ((enabled ("LIGHTING") || enabled ("REFLECTION")) && !request.overrideCombos.contains ("PRELIGHTING")) {
	    request.combos.insert_or_assign ("PRELIGHTING", 1);
	}

	if (this->m_hdr) {
	    request.combos.insert_or_assign ("HDR", 1);
	}

	if (pass.blending == BlendingMode_AlphaToCoverage) {
	    request.combos.insert_or_assign ("ALPHATOCOVERAGE", 1);
	}

	if (this->m_orthographic) {
	    request.combos.insert_or_assign ("SCENE_ORTHO", 1);
	}

	std::string key = request.name;

	for (const auto* combos : { &request.combos, &request.overrideCombos }) {
	    key += '\1';

	    for (const auto& [name, value] : *combos) {
		key += name + '=' + std::to_string (value) + ';';
	    }
	}

	for (const auto* textures : { &request.textures, &request.overrideTextures }) {
	    key += '\1';

	    for (const auto& entry : *textures) {
		key += std::to_string (entry.first) + ';';
	    }
	}

	this->m_requests.emplace (std::move (key), std::move (request));
    }

    std::vector<ShaderRequest> take () {
	std::vector<ShaderRequest> result;

	for (auto& request : this->m_requests | std::views::values) {
	    result.push_back (std::move (request));
	}

	return result;
    }

private:
    const Assets::AssetLocator& m_locator;
    bool m_orthographic;
    bool m_hdr;
    std::map<std::string, ShaderRequest> m_requests;
};

std::vector<ShaderRequest> sceneShaderRequests (const Scene& scene, const bool orthographic, const bool hdr) {
    if (!scene.project.assetLocator) {
	return {};
    }

    ShaderRequestSet requests (*scene.project.assetLocator, orthographic, hdr);

    for (const auto& object : scene.objects) {
	if (object->is<Image> ()) {
	    const auto* image = object->as<Image> ();

	    if (image->model) {
		requests.addMaterial (image->model->material.get (), nullptr);
	    }

	    for (const auto& imageEffect : image->effects) {
		const auto& passes = imageEffect->effect->passes;

		for (size_t index = 0; index < passes.size (); index++) {
		    if (!passes[index]->conditions.holds (imageEffect->combos)
			|| !passes[index]->material.has_value ()) {
			continue;
		    }

		    const auto* override = index < imageEffect->passOverrides.size ()
			? imageEffect->passOverrides[index].get ()
			: nullptr;

		    requests.addMaterial (passes[index]->material->get (), override);
		}
	    }
	} else if (object->is<Particle> ()) {
	    const auto* particle = object->as<Particle> ();

	    if (particle->material) {
		requests.addMaterial (particle->material->material.get (), nullptr);
	    }
	}
    }

    return requests.take ();
}

void warmShader (const ShaderRequest& request) {
    LWE_ZONE_TEXT ("shader warm", request.name);
    static const ShaderConstantMap noConstants;

    try {
	Shaders::Shader shader (
	    *request.locator, request.name, request.combos, request.overrideCombos, request.textures,
	    request.overrideTextures, noConstants
	);

	const auto glsl = WallpaperEngine::Render::Shaders::GLSLContext::toGlsl (
	    shader.vertex (), shader.fragment (), request.name, shader.geometry ()
	);

	if (glsl.fragment.empty ()) {
	    sLog.debug ("Shader ", request.name, " has no fragment shader");
	}
    } catch (const std::exception& e) {
	sLog.debug ("Cannot warm up shader ", request.name, ": ", e.what ());
    }
}

bool isTextureFile (const std::string& name) { return !name.empty () && !isFramebufferName (name); }

std::vector<std::string> sceneTextureNames (const Scene& scene) {
    std::vector<std::string> names;

    for (const auto& object : scene.objects) {
	if (object->is<Image> ()) {
	    const auto* image = object->as<Image> ();

	    if (image->model) {
		collectMaterialTextures (image->model->material.get (), names);
	    }

	    for (const auto& imageEffect : image->effects) {
		for (const auto& pass : imageEffect->effect->passes) {
		    if (pass->material.has_value ()) {
			collectMaterialTextures (pass->material->get (), names);
		    }
		}

		for (const auto& override : imageEffect->passOverrides) {
		    for (const auto& texture : override->textures | std::views::values) {
			names.push_back (texture);
		    }
		}
	    }
	} else if (object->is<Particle> ()) {
	    const auto* particle = object->as<Particle> ();

	    if (particle->material) {
		collectMaterialTextures (particle->material->material.get (), names);
	    }
	} else if (object->is<Light> ()) {
	    const auto* light = object->as<Light> ();

	    if (light->type == LightType::Spot && !light->cookie.empty ()) {
		names.push_back (light->cookie);
	    }
	}
    }

    std::erase_if (names, [] (const std::string& name) { return !isTextureFile (name); });

    return names;
}

using LoadedMaterials = std::set<std::string>;

std::vector<std::string> meshTextureNames (
    const Scene& scene, const Mesh& mesh, LoadedMaterials& loaded,
    const std::function<std::shared_ptr<const std::vector<char>> (const std::string&)>& readModel
) {
    LWE_ZONE_TEXT ("model texture names", mesh.model);
    std::vector<std::string> names;

    try {
	const auto file = readModel (mesh.model);

	for (const auto& record : Objects::readMdlvMeshes (*file).meshes) {
	    if (record.materials.empty ()) {
		continue;
	    }

	    const auto& name = record.materials[std::min<size_t> (mesh.skin, record.materials.size () - 1)];

	    if (!loaded.insert (name).second) {
		continue;
	    }

	    for (auto& texture : MaterialParser::textureNames (scene.project, name)) {
		names.push_back (std::move (texture));
	    }
	}
    } catch (const std::exception& e) {
	sLog.debug ("Cannot list the scene's textures: ", e.what ());
    }

    std::erase_if (names, [] (const std::string& name) { return !isTextureFile (name); });

    return names;
}
}

std::optional<glm::vec2>
CScene::firstImageCanvas (const Scene& scene, std::shared_ptr<const TextureProvider>& texture) const {
    for (const auto& object : scene.objects) {
	if (!object->is<Image> ()) {
	    continue;
	}

	const auto* image = object->as<Image> ();
	const auto& model = *image->model;

	// the layer's size as WE has it by the first update (+752 / +756): the scene's "size", the model's
	// width and height when that is missing, the texture's size (a gif's frame size) for an autosize model
	glm::vec2 resolved = image->size;

	if ((resolved.x <= 0.0f || resolved.y <= 0.0f) && model.width.has_value () && model.height.has_value ()) {
	    resolved = { static_cast<float> (*model.width), static_cast<float> (*model.height) };
	}

	if (model.autosize && !model.fullscreen && !model.projectlayer && !model.solidlayer
	    && !model.material->passes.empty ()) {
	    const auto first = model.material->passes.front ()->textures.find (0);

	    if (first != model.material->passes.front ()->textures.end ()) {
		try {
		    texture = this->getContext ().resolveTexture (first->second, scene.project);

		    if (texture != nullptr) {
			resolved = { static_cast<float> (texture->getRealWidth ()),
				     static_cast<float> (texture->getRealHeight ()) };
		    }
		} catch (const std::exception&) { }
	    }
	}

	if (resolved.x <= 0.0f || resolved.y <= 0.0f) {
	    return std::nullopt;
	}

	object->origin->value->update (
	    glm::vec3 (resolved.x * 0.5f, resolved.y * 0.5f, 0.0f), DynamicValue::UpdateSource::Initialization
	);

	return resolved;
    }

    return std::nullopt;
}

void CScene::setupCamera (const Scene& scene) {
    // general.resolution, decided once when the scene loads (sub_140186C90 end, sub_14017E6F0): the output's size
    // here is what WE has at renderer +116/+120, the fixed size is its +132/+136 (0 for "auto")
    this->m_reductionScale = reductionScale (
	this->getContext ().getApp ().getContext ().settings.general.resolution,
	static_cast<float> (this->getContext ().getOutput ().getFullWidth ()),
	static_cast<float> (this->getContext ().getOutput ().getFullHeight ()), !scene.camera.projection.isPerspective,
	scene.camera.projection.isAuto ? 0 : static_cast<int> (scene.camera.projection.width),
	scene.camera.projection.isAuto ? 0 : static_cast<int> (scene.camera.projection.height)
    );
    this->getContext ().setTextureReduction (scene.project, this->m_reductionScale);

    auto width = static_cast<float> (scene.camera.projection.width);
    auto height = static_cast<float> (scene.camera.projection.height);

    // "auto" matches the output resolution in 3D scenes; an orthographic one takes the size of its first image layer
    // as the canvas and moves that layer to the canvas center (sub_14018B2C0, run from the scene update; its other
    // writes are origin z and the cached transform flag sub_1401E0520 resets), the window then shows the canvas like
    // any fixed size one (1151182276: a 500x288 gif that fills the screen in WE)
    std::shared_ptr<const TextureProvider> canvasTexture;

    if (scene.camera.projection.isAuto) {
	width = static_cast<float> (this->getContext ().getOutput ().getFullWidth ());
	height = static_cast<float> (this->getContext ().getOutput ().getFullHeight ());

	if (!scene.camera.projection.isPerspective) {
	    if (const auto canvas = this->firstImageCanvas (scene, canvasTexture)) {
		width = canvas->x;
		height = canvas->y;
	    }
	}
    }

    this->m_cameraParallax = { 0, 0 };
    this->m_parallaxBias = { 0, 0 };
    this->m_parallaxPosition = { 0.5f, 0.5f };

    if (scene.camera.projection.isPerspective) {
	// 3D scenes render at the output's size, the perspective camera stretches to whatever aspect that has
	this->m_camera->setPerspectiveProjection (width, height);
    } else {
	float canvasWidth = width;
	float canvasHeight = height;

	if (this->getContext ().getApp ().getContext ().settings.general.expandCanvas) {
	    this->expandCanvasToContent (scene, width, height, canvasWidth, canvasHeight);
	}

	this->m_camera->setOrthogonalProjection (width, height, canvasWidth, canvasHeight);
    }
}

void CScene::setupHdrAndLighting (const Scene& scene) {
    // HDR rendering needs WE's "ultra" post processing plus bloom and hdr in the scene (sub_14010DF40), then the
    // scene and layer buffers are 16 bit float and bloom is the HDR mip chain (sub_140183610)
    this->m_hdr = this->getContext ().getApp ().getContext ().settings.general.ultraPostProcessing
	&& scene.camera.bloom.enabled->value->getBool () && scene.camera.bloom.hdr->value->getBool ();
    // postprocessing "displayhdr" sets 0x6000 instead of 0x2000 (sub_14010DF40): the same HDR scene with the
    // combine_dhdr_upsample combine
    this->m_displayHDR = this->m_hdr && this->getContext ().getApp ().getContext ().settings.general.displayHDR;
    // HDR combine writes WE's FP16 swapchain format (sub_14012AC60)
    this->setScRGBInput (this->m_hdr);
    this->m_volumetrics = std::make_unique<Volumetrics> (*this);

    // lightconfig as the scene constructor packs it (sub_140186C90): with WE's shadow setting off spotshadowcookie
    // folds into spotcookie and the other shadow counts are dropped. Passes read these when they're built
    const auto& lightConfig = this->getScene ().lightConfig;
    this->m_shadowQuality = this->getContext ().getApp ().getContext ().settings.general.shadowQuality;
    this->m_lightingV1.points = lightConfig.point;
    this->m_lightingV1.spots = lightConfig.spot;
    this->m_lightingV1.tubes = lightConfig.tube;
    this->m_lightingV1.directionals = lightConfig.directional;

    if (this->m_shadowQuality > 0) {
	this->m_lightingV1.spotCookies = lightConfig.spotCookie;
	this->m_lightingV1.spotShadowCookies = lightConfig.spotShadowCookie;
	this->m_lightingV1.spotShadows = lightConfig.spotShadow;
	this->m_lightingV1.directionalShadows = lightConfig.directionalShadow;
	this->m_lightingV1.pointShadows = lightConfig.pointShadow;
    } else {
	this->m_lightingV1.spotCookies = lightConfig.spotCookie | lightConfig.spotShadowCookie;
    }
}

void CScene::setupSceneTargets (const Scene& scene) {
    const bool perspective = scene.camera.projection.isPerspective;
    const bool hasModels
	= std::ranges::any_of (scene.objects, [] (const auto& object) { return object->template is<Mesh> (); });

    this->setupFramebuffers (
	perspective || hasModels, this->m_hdr ? TextureFormat_RGBA16161616f : TextureFormat_ARGB8888
    );

    this->followOutputSize (this->find ("_rt_FullFrameBuffer"), 1);

    // wallpaper64.exe 2.8.42 sub_14010DF40 flags a scene when an object has a "model", only then the device gets the
    // msaa setting's sample count (sub_140110630, sub_14012AC60) and sub_140181AF0 makes the multisampled target
    if (hasModels) {
	this->m_msaaSamples = this->getContext ().getApp ().getContext ().settings.general.msaaSamples;
    }

    // WE creates it on the first frame with shadows at the size the tiles need (sub_140190C80), it only grows
    this->_rt_shadowAtlas
	= this->create ("_rt_shadowAtlas", TextureFormat_D32f, TextureFlags_ClampUVsBorder, 1.0, { 2, 2 }, { 2, 2 });
    this->alias ("_alias_lightCookie", "_rt_shadowAtlas");
    this->m_shadowMapping = std::make_unique<ShadowMapping> (*this, this->_rt_shadowAtlas);

    const glm::vec3 clearColor = scene.colors.clear->value->getVec3 ();

    glClearColor (clearColor.r, clearColor.g, clearColor.b, 1.0f);

    // general section loads before the objects, its scripts update first
    this->m_settingsScriptsData = ObjectParser::parse ({ { "id", -1 }, { "name", "" } }, scene.project);
    this->m_settingsScripts = std::make_unique<SceneSettingsScripts> (*this, *this->m_settingsScriptsData, scene);
}

// a chain of parents that comes back to its start never reaches a root, and every walk along it (a layer's buffer
// name, its world matrix) would go on forever: break it before any object is made
void CScene::breakParentLoops (const Scene& scene) {
    std::unordered_map<int, const Object*> objectsById;

    for (const auto& object : scene.objects) {
	objectsById.emplace (object->id, object.get ());
    }

    for (const auto& object : scene.objects) {
	int steps = 0;

	for (auto current = object->parent; current.has_value () && steps < 4096; steps++) {
	    if (*current == object->id) {
		sLog.error ("Parent loop through object ", object->id, " (", object->name, "), dropping its parent");
		object->parent.reset ();
		object->attachment.reset ();
		break;
	    }

	    const auto next = objectsById.find (*current);

	    if (next == objectsById.end ()) {
		break;
	    }

	    current = next->second->parent;
	}
    }
}

void CScene::prefetchSceneTextures (RenderContext& context, const Scene* scene) {
    context.beginTexturePrefetch (
	scene->project, [this, scene] (const std::function<bool (std::vector<std::string>)>& found) {
	    if (!found (sceneTextureNames (*scene))) {
		return;
	    }

	    LoadedMaterials loaded;
	    std::set<std::string> parsedModels;

	    for (const auto& object : scene->objects) {
		if (object->is<Mesh> () && !object->as<Mesh> ()->model.empty ()) {
		    const auto& model = object->as<Mesh> ()->model;

		    if (!found (
			    meshTextureNames (*scene, *object->as<Mesh> (), loaded, [this] (const std::string& file) {
				return this->readModelFile (file);
			    })
			)) {
			return;
		    }

		    if (parsedModels.insert (model).second) {
			try {
			    this->storeParsedModel (model, Objects::CMesh::parseModel (*this->readModelFile (model)));
			} catch (const std::exception& e) {
			    sLog.debug ("Cannot prefetch model ", model, ": ", e.what ());
			}
		    }
		}
	    }
	}
    );
}

// behind the texture scan: the workers take the queue in order and the scan is what the first objects wait for
void CScene::queueWarmUpTasks (RenderContext& context, const Scene& scene) {
    if (std::getenv ("LWE_NO_SHADER_WARM") == nullptr) {
	for (auto& request : sceneShaderRequests (scene, this->m_camera->isOrthogonal (), this->m_hdr)) {
	    context.queueBackgroundTask ([request = std::move (request)] { warmShader (request); });
	}
    }

    if (std::getenv ("LWE_NO_FONT_WARM") == nullptr) {
	std::set<std::string> fonts { "systemfont_arial" };

	for (const auto& object : scene.objects) {
	    if (object->is<Text> () && object->as<Text> ()->font.starts_with ("systemfont_")) {
		fonts.insert (object->as<Text> ()->font);
	    }
	}

	if (std::ranges::any_of (scene.objects, [] (const auto& object) { return object->template is<Text> (); })) {
	    for (auto& lookup : Objects::CText::fontLookups ({ fonts.begin (), fonts.end () })) {
		context.queueBackgroundTask (std::move (lookup));
	    }
	}
    }
}

void CScene::createSceneObjects (RenderContext& context, const Scene* scene) {
    LWE_ZONE ("create objects");
    // the prefetch reads the scene's data, it has to be over before the constructor is, however that happens
    struct PrefetchGuard {
	const RenderContext& context;
	~PrefetchGuard () { this->context.endTexturePrefetch (); }
    } prefetchGuard { context };

    this->prefetchSceneTextures (context, scene);
    this->queueWarmUpTasks (context, *scene);

    for (const auto& object : scene->objects) {
	this->createObject (*object);
    }
}

void CScene::orderObjects (const Scene& scene) {
    for (const auto& object : scene.objects) {
	if (object->parent.has_value ()) {
	    this->m_children[*object->parent].push_back (object->id);
	}
    }

    // WE draws objects in scene.json array order, by sortorder only when the scene sets customsortorder and not
    // transparentsorting (sub_14018AAC0: flags & 0x3000 == 0x2000, a stable sort); parent/attachment links reorder
    // nothing
    const bool customOrder = scene.customSortOrder->value->getBool () && !scene.transparentSorting->value->getBool ();
    std::vector<std::pair<const Object*, int>> objectsByPaintOrder;
    objectsByPaintOrder.reserve (scene.objects.size ());
    for (int index = 0; index < static_cast<int> (scene.objects.size ()); index++) {
	const Object* object = scene.objects[index].get ();
	objectsByPaintOrder.emplace_back (object, customOrder ? object->sortOrder.value_or (index) : index);
    }
    std::ranges::stable_sort (objectsByPaintOrder, [] (const auto& a, const auto& b) { return a.second < b.second; });

    for (const auto& [object, sortKey] : objectsByPaintOrder) {
	this->addObjectToRenderOrder (*object);
    }
}

// LDR bloom buffers, output sized (sub_14017F1B0); HDR scenes use the mip chain instead
void CScene::createBloomBuffers (uint32_t sceneWidth, uint32_t sceneHeight) {
    if (this->m_hdr) {
	return;
    }

    for (const auto& [name, divisor] : { std::pair<const char*, uint32_t> { "_rt_4FrameBuffer", 4 },
					 { "_rt_8FrameBuffer", 8 },
					 { "_rt_Bloom", 8 } }) {
	const glm::vec2 size (sceneWidth / divisor, sceneHeight / divisor);
	this->followOutputSize (
	    this->create (name, TextureFormat_ARGB8888, TextureFlags_ClampUVs, 1.0, size, size),
	    static_cast<float> (divisor)
	);
    }
}

CScene::CScene (
    const Wallpaper& wallpaper, RenderContext& context, AudioContext& audioContext,
    const WallpaperState::TextureUVsScaling& scalingMode, const uint32_t& clampMode
) : CWallpaper (wallpaper, context, audioContext, scalingMode, clampMode) {
    LWE_ZONE ("scene construct");
    // the caller checks this, std::bad_cast otherwise
    auto scene = wallpaper.as<Scene> ();
    this->m_startTime = g_Time;

    this->m_scriptEngine = std::make_unique<Scripting::ScriptEngine> (*this, context.getMediaSource ());
    this->m_camera = std::make_unique<Camera> (*this, scene->camera);
    // shaders get FOG_DIST/FOG_HEIGHT from the renderer flags set when the scene loads (sub_140186440, sub_1401A5C40)
    this->m_fogDistance = scene->fog.distanceEnabled->value->getBool ();
    this->m_fogHeight = scene->fog.heightEnabled->value->getBool ();

    this->setupCamera (*scene);
    this->setupHdrAndLighting (*scene);
    this->setupSceneTargets (*scene);

    const auto sceneWidth = static_cast<uint32_t> (this->m_camera->getCanvasWidth ());
    const auto sceneHeight = static_cast<uint32_t> (this->m_camera->getCanvasHeight ());

    // a constructor that throws never runs the destructor: the objects made so far (a sound's reader thread among
    // them) would leak and keep running
    struct ObjectsGuard {
	CScene& scene;
	bool armed = true;

	~ObjectsGuard () {
	    if (armed) {
		scene.destroyObjects ();
	    }
	}
    } objectsGuard { *this };

    CScene::breakParentLoops (*scene);
    this->createSceneObjects (context, scene);
    this->orderObjects (*scene);
    this->createBloomBuffers (sceneWidth, sceneHeight);

    this->m_loading = false;
    this->m_modelFiles.clear ();
    this->m_parsedModels.clear ();
    objectsGuard.armed = false;
}

CScene::~CScene () {
    Led::releaseFeed (this);
    Objects::Effects::CPass::dropRecentShaders ();

    if (this->m_nullTexture != GL_NONE) {
	glDeleteTextures (1, &this->m_nullTexture);
    }

    this->destroyObjects ();

    this->releaseMultisample ();
}

void CScene::destroyObjects () {
    for (const auto& val : this->m_objects | std::views::values) {
	delete val;
    }

    for (const auto* object : this->m_destroyedObjects) {
	delete object;
    }

    this->m_destroyedObjects.clear ();

    for (const auto& layer : this->m_releasableLayers) {
	delete layer.object;
    }

    this->m_releasableLayers.clear ();
    this->m_objectsByRenderOrder.clear ();
    this->m_objects.clear ();
}

Render::CObject* CScene::createObject (const Object& object) {
    Render::CObject* renderObject = nullptr;

    if (const auto current = this->m_objects.find (object.id); current != this->m_objects.end ()) {
	return current->second;
    }

    // dependency/parent loops spanning several objects exist in the wild (a model that samples its own child layer's
    // composite, 3734636606's skybox: the child needs the composite's owner as parent), the object further up the
    // stack finishes creating itself once this call unwinds and they render right that way
    if (!this->m_objectsInCreation.insert (object.id).second) {
	sLog.out ("Dependency or parent cycle through object ", object.id, ", ignoring the back reference");
	return nullptr;
    }

    bool dependenciesReady = false;

    try {
	dependenciesReady = this->createObjectDependencies (object);
    } catch (...) {
	this->m_objectsInCreation.erase (object.id);
	throw;
    }

    this->m_objectsInCreation.erase (object.id);

    if (!dependenciesReady) {
	return nullptr;
    }

    {
	LWE_ZONE_TEXT ("create object", object.name);
	renderObject = this->dispatchObjectType (object);
    }

    if (renderObject != nullptr) {
	this->m_objects.emplace (renderObject->getId (), renderObject);
    }

    return renderObject;
}

bool CScene::createObjectDependencies (const Object& object) {
    for (const auto& cur : object.dependencies) {
	if (cur == object.id) {
	    continue;
	}

	const auto dep
	    = std::ranges::find_if (this->getScene ().objects, [&cur] (const auto& o) { return o->id == cur; });

	if (dep != this->getScene ().objects.end ()) {
	    this->createObject (**dep);
	}
    }

    if (object.parent.has_value ()) {
	int parentId = object.parent.value ();

	const auto dep = std::ranges::find_if (this->getScene ().objects, [&parentId] (const auto& o) {
	    return o->id == parentId;
	});

	if (dep == this->getScene ().objects.end ()) {
	    // one object without its parent has nowhere to go, the rest of the scene still loads
	    sLog.error (
		"Cannot find parent ", parentId, " for object ", object.id, " (", object.name, "), skipping it"
	    );
	    return false;
	}

	this->createObject (**dep);
    }

    return true;
}

Render::CObject* CScene::dispatchObjectType (const Object& object) {
    Render::CObject* renderObject = nullptr;
    const auto scriptMark = this->getScriptEngine ().moduleMark ();

    try {
	LWE_ZONE_TEXT ("construct", object.name);
	renderObject = this->constructObject (object);
    } catch (const std::exception& e) {
	// the half built object is gone, the scripts its constructor queued still point at it
	sLog.error ("Failed to create object ", object.id, " (", object.name, "): ", e.what ());
	this->getScriptEngine ().dropModulesSince (scriptMark);

	return nullptr;
    }

    if (renderObject == nullptr) {
	return nullptr;
    }

    try {
	LWE_ZONE_TEXT ("setup", object.name);
	renderObject->setup ();
    } catch (const std::exception& e) {
	sLog.error ("Failed to setup object ", object.id, ": ", e.what ());
	if (auto* scriptable = dynamic_cast<Scripting::ScriptableObject*> (renderObject); scriptable != nullptr) {
	    this->getScriptEngine ().dropObjectScripts (*scriptable);
	}
	std::erase (this->m_sceneCameras, renderObject);
	delete renderObject;
	renderObject = nullptr;
    }

    return renderObject;
}

Render::CObject* CScene::constructObject (const Object& object) {
    Render::CObject* renderObject = nullptr;

    if (object.is<Image> ()) {
	renderObject = new Objects::CImage (*this, *object.as<Image> ());
    } else if (object.is<Sound> ()) {
	renderObject = new Objects::CSound (*this, *object.as<Sound> ());
    } else if (object.is<Text> ()) {
	renderObject = new Objects::CText (*this, *object.as<Text> ());
    } else if (object.is<Light> ()) {
	renderObject = new Objects::CLight (*this, *object.as<Light> (), this->nextFreeLightSlot ());
    } else if (object.is<SceneCamera> ()) {
	auto* camera = new Objects::CCamera (*this, *object.as<SceneCamera> ());
	this->m_sceneCameras.push_back (camera);
	renderObject = camera;
    } else if (object.is<Mesh> ()) {
	renderObject = new Objects::CMesh (*this, *object.as<Mesh> ());
    } else if (object.is<Particle> ()) {
	const auto& particleData = *object.as<Particle> ();

	if (this->getContext ().getApp ().getContext ().settings.general.disableParticles == true) {
	    sLog.debug ("Ignoring particle system (disabled in settings): ", particleData.name);
	    return nullptr;
	}

	if (!particleData.material || !particleData.material->material) {
	    sLog.error ("Ignoring particle system with no usable material: ", particleData.name);
	    return nullptr;
	}

	renderObject = new Objects::CParticle (*this, particleData);
    } else {
	// group/locator nodes can still carry scripts, and the shared-state bootstrap script often lives on one
	sLog.debug ("Creating group object without renderable: ", object.id);
	renderObject = new Scripting::ScriptableObject (*this, object);
    }

    return renderObject;
}

void CScene::addObjectToRenderOrder (const Object& object) {
    const auto obj = this->m_objects.find (object.id);

    if (obj == this->m_objects.end ()) {
	return;
    }

    if (!this->m_objectsInRenderOrderWalk.insert (object.id).second) {
	return;
    }

    for (const auto& dep : object.dependencies) {
	if (dep == object.id) {
	    continue;
	}

	auto depIt = std::ranges::find_if (this->getScene ().objects, [&dep] (const auto& o) { return o->id == dep; });

	if (depIt != this->getScene ().objects.end ()) {
	    this->addObjectToRenderOrder (**depIt);

	    if (const auto created = this->m_objects.find (dep);
		created != this->m_objects.end () && created->second->is<Objects::CImage> ()) {
		created->second->as<Objects::CImage> ()->markAsDependency ();
	    }
	} else {
	    sLog.error ("Cannot find dependency ", dep, " for object ", object.id);
	}
    }

    const auto renderIt = std::ranges::find_if (this->m_objectsByRenderOrder, [&object] (const auto& o) {
	return o->getId () == object.id;
    });

    if (renderIt == this->m_objectsByRenderOrder.end ()) {
	this->m_objectsByRenderOrder.emplace_back (obj->second);
    }

    this->m_objectsInRenderOrderWalk.erase (object.id);
}
