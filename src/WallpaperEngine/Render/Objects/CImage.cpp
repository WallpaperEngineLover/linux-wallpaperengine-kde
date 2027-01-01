#include "CImage.h"
#include "CImageDetail.h"
#include "ParallaxClamp.h"
#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Data/Parsers/ObjectParser.h"
#include "WallpaperEngine/Debugging/Profiling.h"
#include "WallpaperEngine/Render/CTexture.h"
#include "WallpaperEngine/Render/DepthRange.h"
#include "WallpaperEngine/Render/DrawStats.h"
#include <strings.h>

#include "CMesh.h"
#include "CRenderable.h"
#include "CoverRect.h"
#include "PuppetMeshFile.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <limits>
#include <optional>
#include <sstream>
#include <tuple>
#include <vector>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/rotate_vector.hpp>
#undef GLM_ENABLE_EXPERIMENTAL

#include "WallpaperEngine/Assets/AssetLoadException.h"
#include "WallpaperEngine/Data/Model/DynamicValue.h"
#include "WallpaperEngine/Data/Model/Material.h"
#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Data/Model/UserSetting.h"
#include "WallpaperEngine/Data/Parsers/MaterialParser.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Scripting/Adapters/ScriptableObjectAdapter.h"
#include "WallpaperEngine/Scripting/ScriptEngine.h"
#include "WallpaperEngine/VideoPlayback/MPV/GLPlayer.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render::Objects;
using namespace WallpaperEngine::Render::Objects::Effects;
using namespace WallpaperEngine::Data::Parsers;
using namespace WallpaperEngine::Data::Builders;
using namespace WallpaperEngine::Data::Utils;

using namespace WallpaperEngine::Render::Objects::ImageDetail;

extern double g_Time;
extern double g_TimeLast;

CImage::CImage (Wallpapers::CScene& scene, const Image& image) :
    CObject (scene, image), CRenderable (scene, image, *image.model->material), ScriptableObject (scene, image),
    m_sceneSpacePosition (GL_NONE), m_copySpacePosition (GL_NONE), m_passSpacePosition (GL_NONE),
    m_texcoordCopy (GL_NONE), m_texcoordPass (GL_NONE), m_modelViewProjectionScreen (),
    m_modelViewProjectionPass (glm::mat4 (1.0)), m_modelViewProjectionCopy (), m_modelViewProjectionScreenInverse (),
    m_modelViewProjectionPassInverse (glm::inverse (m_modelViewProjectionPass)), m_modelViewProjectionCopyInverse (),
    m_modelMatrix (), m_viewProjectionMatrix (), m_image (image), m_pos (), m_initialized (false) {
    this->registerLayerProperties (image);

    glm::vec2 size = this->getSize ();

    // a shape's quad is a square of the scene height (shape load, renderer +136)
    if (this->getImage ().shape) {
	const auto sceneHeight = static_cast<float> (scene.getHeight ());

	size = { sceneHeight, sceneHeight };
    }

    const bool placeholderTexture = this->loadLayerTexture (size);

    size = this->settleLayerSize (size, placeholderTexture);

    // taken after the texture/model/fullscreen fallbacks above, unsized layers would otherwise get 0x0 buffers
    glm::vec2 bufferSize = size;

    // WE sizes the layer buffers by the texture's picture (a sprite sheet's frame), not by the layer: a layer drawn
    // larger or smaller than its texture runs its effects at the texture's resolution (`sub_14026EDE0`, vtable +352);
    // passthrough layers and layers without a texture of their own keep the layer's size
    if (!placeholderTexture && !this->m_image.model->fullscreen && !this->m_image.model->passthrough
	&& std::dynamic_pointer_cast<const CTexture> (this->m_texture) != nullptr
	&& this->m_texture->getRealWidth () > 0 && this->m_texture->getRealHeight () > 0) {
	bufferSize = { static_cast<float> (this->m_texture->getRealWidth ()),
		       static_cast<float> (this->m_texture->getRealHeight ()) };
    }

    if (placeholderTexture) {
	bufferSize = glm::min (bufferSize, glm::vec2 (scene.getCanvasWidth (), scene.getCanvasHeight ()));
    }

    // WE never makes a layer buffer smaller than 4x4, after the reduction division
    bufferSize = glm::max (this->reducedBufferSize (bufferSize), glm::vec2 (4.0f));

    this->updateScenePosition (size);

    this->createLayerBuffers (bufferSize);
    this->uploadQuadBuffers (size);

    this->m_hasPuppetMesh = this->loadPuppetMesh (size);

    this->setupLayerMatrices (size);

    this->m_texture->incrementUsageCount ();
}

void CImage::registerLayerProperties (const Image& image) {
    this->registerProperty ("origin", *image.origin->value);
    this->registerProperty ("scale", *image.scale->value);
    this->registerProperty ("angles", *image.angles->value);
    this->registerProperty ("copybackground", *image.copyBackground->value);
    this->registerProperty ("alpha", *image.alpha->value);
    this->registerProperty ("color", *image.color->value);
    this->registerProperty ("parallaxDepth", *image.parallaxDepth->value);
    this->registerProperty ("alignment", *image.alignmentName->value);
    this->registerProperty ("puppetshadowdepth", *image.puppetShadowDepth->value);
    this->registerRenderableProperties (image.renderable, *image.colorBlendMode, *image.brightness);
    this->registerPathDeformProperties (image.pathDeform);
    this->registerEffectConstants (image.effects);

    // the constants of the object's own material run their animation and script like an effect's (live WE,
    // probes/material_constants.py)
    for (size_t passIndex = 0; passIndex < image.model->material->passes.size (); passIndex++) {
	this->registerPassConstants (
	    "material.p" + std::to_string (passIndex) + ".", image.model->material->passes[passIndex]->constants,
	    [this, passIndex] (const std::string& property) {
		// live WE: the script of such a constant gets that pass's IMaterial as thisObject
		this->getScene ().getScriptEngine ().setThisObjectFactory (
		    this->getProperties ().at (property).key,
		    [id = static_cast<int> (this->getId ()), passIndex] (ScriptEngine& engine) {
			return engine.getAdapters ().object->ownMaterial (id, passIndex);
		    }
		);
	    }
	);
    }

    // animation layers carry their own property scripts, WE runs them with the layer as thisObject (the JSON loader
    // WE binds them to the IAnimationLayer object, WE lists its properties and methods)
    for (size_t layerIndex = 0; layerIndex < image.animationLayers.size (); layerIndex++) {
	this->registerAnimationLayerProperties (layerIndex, *image.animationLayers[layerIndex]);
    }
}

bool CImage::loadLayerTexture (glm::vec2& size) {
    auto& scene = this->getScene ();
    const Image& image = this->m_image;

    try {
	this->detectTexture ();
    } catch (const std::exception& e) {
	// live WE loads the scene anyway and draws the layer empty, a damaged file must not take the layer's scripts
	// and children along either
	sLog.error ("Image ", image.id, " has no texture, drawing it empty: ", e.what ());
    }

    // WE skips "" texture names, the sampler falls back to "error": a 6x6 checker
    // that autosize shrinks the layer to (2282018774). --repair-assets loads materials/.tex instead
    if (this->m_texture == nullptr && !this->m_image.model->solidlayer
	&& !image.model->material->passes.front ()->textures.contains (0)) {
	if (this->getContext ().getApp ().getContext ().settings.general.repairAssets) {
	    try {
		this->m_texture = this->getContext ().resolveTexture ("", scene.getScene ().project);
	    } catch (const Assets::AssetLoadException&) {
		// nothing shipped under the empty name either
	    }
	}

	if (this->m_texture == nullptr) {
	    sLog.error ("Image ", image.id, " material has no albedo texture, drawing the missing texture");
	    this->m_texture = scene.getMissingTexture ();
	}
    }

    const bool placeholderTexture = this->m_texture == nullptr;

    if (this->m_texture == nullptr) {
	if (this->m_image.model->solidlayer && size.x == 0.0f && size.y == 0.0f) {
	    size.x = static_cast<float> (scene.getCanvasWidth ());
	    size.y = static_cast<float> (scene.getCanvasHeight ());
	}

	// a layer that takes its size from the texture has none without it, a buffer needs a pixel
	const auto& model = *this->m_image.model;
	const glm::vec2 modelSize (
	    static_cast<float> (model.width.value_or (1)), static_cast<float> (model.height.value_or (1))
	);
	const glm::vec2 layerSize = glm::max (size.x > 0.0f && size.y > 0.0f ? size : modelSize, glm::vec2 (1.0f));
	// solid layers are often declared far larger than the scene, nothing samples past the canvas
	const glm::vec2 placeholderSize = { std::min (layerSize.x, static_cast<float> (scene.getCanvasWidth ())),
					    std::min (layerSize.y, static_cast<float> (scene.getCanvasHeight ())) };

	this->m_texture = std::make_shared<CFBO> (
	    "", TextureFormat_ARGB8888, TextureFlags_NoFlags, 1, layerSize.x, layerSize.y, placeholderSize.x,
	    placeholderSize.y
	);
    }

    return placeholderTexture;
}

glm::vec2 CImage::settleLayerSize (glm::vec2 size, const bool placeholderTexture) {
    auto& scene = this->getScene ();
    const auto scene_width = static_cast<float> (scene.getWidth ());
    const auto scene_height = static_cast<float> (scene.getHeight ());

    this->fillMissingSize (size);

    // autosize takes the size of the loaded texture (a single frame for sprite sheets) over the
    // declared one, or the scene's for project layers. fullscreen still wins over it
    if (this->getImage ().model->autosize && this->getImage ().model->projectlayer) {
	size = { scene_width, scene_height };
    } else if (
	this->getImage ().model->autosize && !placeholderTexture
	&& std::dynamic_pointer_cast<const CFBO> (this->m_texture) == nullptr
    ) {
	size.x = static_cast<float> (this->m_texture->getRealWidth ());
	size.y = static_cast<float> (this->m_texture->getRealHeight ());
    }

    if (this->getImage ().model->fullscreen) {
	size = { static_cast<float> (scene.getCanvasWidth ()), static_cast<float> (scene.getCanvasHeight ()) };
    }
    this->m_size = size;

    return size;
}

void CImage::createLayerBuffers (const glm::vec2& bufferSize) {
    auto& scene = this->getScene ();

    std::ostringstream nameA, nameB;

    // WE renders layers with LIGHTING or REFLECTION unlit into _rt_imageLayerAlbedo_<id> when they have offscreen
    // passes and lights them last; here the first pass is lit instead, through PRELIGHTING
    nameA << "_rt_imageLayerComposite_" << this->getImage ().id << "_a";
    nameB << "_rt_imageLayerComposite_" << this->getImage ().id << "_b";

    // buffer flags are the object's clampuvs/nointerpolation (else the texture's)
    const auto& renderable = this->getImage ().renderable;
    const bool noInterpolation = renderable.noInterpolation->value->getBool ()
	|| (this->m_texture->getFlags () & TextureFlags_NoInterpolation) != 0;
    // WE 2.9: clampuvs or clampu clamps u, clampuvs or clampv clamps v; both axes are ClampUVs
    const bool clampAll = renderable.clampUVs->value->getBool ();
    const bool clampU = clampAll || renderable.clampU->value->getBool ();
    const bool clampV = clampAll || renderable.clampV->value->getBool ();
    const uint32_t clampFlags = clampU && clampV
	? TextureFlags_ClampUVs
	: (clampU ? TextureFlags_ClampU : 0) | (clampV ? TextureFlags_ClampV : 0);
    const uint32_t compositeFlags = clampFlags | (noInterpolation ? TextureFlags_NoInterpolation : 0);

    // layer buffers are 16 bit float in HDR scene rendering
    const TextureFormat layerFormat = this->getScene ().isHDR () ? TextureFormat_RGBA16161616f : TextureFormat_ARGB8888;
    const auto mainFBO = scene.create (
	nameA.str (), layerFormat, compositeFlags, 1, { bufferSize.x, bufferSize.y }, { bufferSize.x, bufferSize.y }
    );
    const auto subFBO = scene.create (
	nameB.str (), layerFormat, compositeFlags, 1, { bufferSize.x, bufferSize.y }, { bufferSize.x, bufferSize.y }
    );

    if (this->followsOutputSize ()) {
	scene.followOutputSize (mainFBO, 1);
	scene.followOutputSize (subFBO, 1);
    }

    this->m_currentMainFBO = this->m_mainFBO = this->m_namedMainFBO = mainFBO;
    this->m_currentSubFBO = this->m_subFBO = this->m_namedSubFBO = subFBO;
    this->m_layerBufferConfig = { .size = bufferSize, .format = layerFormat, .flags = compositeFlags };
}

CImage::QuadGeometry CImage::quadGeometry (const glm::vec2& size) {
    const auto sceneSpacePosition = sceneQuad (this->m_pos);

    const glm::vec2 uvScale = this->textureUvScale ();
    float width = uvScale.x;
    float height = uvScale.y;

    float x = 0.0f;
    float y = 0.0f;

    this->m_lastUploadedCover = this->userTextureRect (size);

    if (this->m_lastUploadedCover.has_value ()) {
	x = this->m_lastUploadedCover->x;
	y = this->m_lastUploadedCover->y;
	width = this->m_lastUploadedCover->z;
	height = this->m_lastUploadedCover->w;
    }

    GLfloat realWidth = size.x;
    GLfloat realHeight = size.y;
    GLfloat realX = 0.0f;
    GLfloat realY = 0.0f;

    if (this->getImage ().model->passthrough) {
	// Passthrough shaders fill the destination FBO from texcoords and sample the scene using positions.
	// Keep the destination quad full-screen in local FBO space, but pass scene-space positions through.
	x = 0.0f;
	y = 0.0f;
	width = 1.0f;
	height = 1.0f;
	realX = this->m_pos.x;
	realY = this->m_pos.w;
	realWidth = this->m_pos.z;
	realHeight = this->m_pos.y;

	if (this->getImage ().model->fullscreen) {
	    realX = -1.0f;
	    realY = -1.0f;
	    realWidth = 1.0f;
	    realHeight = 1.0f;
	}
    }

    QuadGeometry quad {};

    quad.sceneSpacePosition = sceneSpacePosition;
    quad.texcoordCopy = { x, height, x, y, width, height, width, height, x, y, width, y };
    quad.copySpacePosition = { realX,     realHeight, 0.0f, realX, realY, 0.0f, realWidth, realHeight, 0.0f,
			       realWidth, realHeight, 0.0f, realX, realY, 0.0f, realWidth, realY,      0.0f };
    quad.cover = { x, y, width, height };

    return quad;
}

void CImage::uploadQuadBuffers (const glm::vec2& size) {
    const QuadGeometry quad = this->quadGeometry (size);

    GLfloat texcoordPass[] = { 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f };

    GLfloat passSpacePosition[]
	= { -1.0, 1.0, 0.0f, -1.0, -1.0, 0.0f, 1.0, 1.0, 0.0f, 1.0, 1.0, 0.0f, -1.0, -1.0, 0.0f, 1.0, -1.0, 0.0f };

    glGenBuffers (1, &this->m_sceneSpacePosition);
    glBindBuffer (GL_ARRAY_BUFFER, this->m_sceneSpacePosition);
    glBufferData (GL_ARRAY_BUFFER, sizeof (quad.sceneSpacePosition), quad.sceneSpacePosition.data (), GL_STATIC_DRAW);

    glGenBuffers (1, &this->m_copySpacePosition);
    glBindBuffer (GL_ARRAY_BUFFER, this->m_copySpacePosition);
    glBufferData (GL_ARRAY_BUFFER, sizeof (quad.copySpacePosition), quad.copySpacePosition.data (), GL_STATIC_DRAW);

    glGenBuffers (1, &this->m_passSpacePosition);
    glBindBuffer (GL_ARRAY_BUFFER, this->m_passSpacePosition);
    glBufferData (GL_ARRAY_BUFFER, sizeof (passSpacePosition), passSpacePosition, GL_STATIC_DRAW);

    glGenBuffers (1, &this->m_texcoordCopy);
    glBindBuffer (GL_ARRAY_BUFFER, this->m_texcoordCopy);
    glBufferData (GL_ARRAY_BUFFER, sizeof (quad.texcoordCopy), quad.texcoordCopy.data (), GL_STATIC_DRAW);

    glGenBuffers (1, &this->m_texcoordPass);
    glBindBuffer (GL_ARRAY_BUFFER, this->m_texcoordPass);
    glBufferData (GL_ARRAY_BUFFER, sizeof (texcoordPass), texcoordPass, GL_STATIC_DRAW);

    this->uploadSceneTexCoords (quad.cover);
}

void CImage::setupLayerMatrices (const glm::vec2& size) {
    this->m_modelViewProjectionScreen = this->getViewProjection ();
    // must match m_modelViewProjectionScreen - updateScreenSpacePosition() may skip recomputing it
    this->m_modelViewProjectionScreenInverse = glm::inverse (this->m_modelViewProjectionScreen);
    this->updateEffectTextureProjection ();

    if (this->getImage ().model->passthrough) {
	this->m_modelViewProjectionCopy = this->m_modelViewProjectionScreen;
    } else {
	this->m_modelViewProjectionCopy = DepthRange::toClip (glm::ortho<float> (0.0, size.x, 0.0, size.y));
    }
    this->m_modelViewProjectionCopyInverse = glm::inverse (this->m_modelViewProjectionCopy);
    this->m_modelMatrix = DepthRange::toClip (glm::ortho<float> (0.0, size.x, 0.0, size.y));
    this->m_viewProjectionMatrix = glm::mat4 (1.0);
}

void CImage::updateTextures () const {
    this->getTexture ()->update ();

    for (const auto* pass : this->m_passes) {
	pass->updatePlaybackTextures ();
    }
}

void CImage::idleVideoTextures () const {
    if (const auto texture = this->getTexture (); texture != nullptr && texture->getPlayer () != nullptr) {
	texture->getPlayer ()->setIdle ();
    }

    for (const auto* pass : this->m_passes) {
	pass->idlePlaybackTextures ();
    }
}

void CImage::renderPassthroughChildren (const std::shared_ptr<const CFBO>& buffer) {
    // the buffer holds the layer's quad (m_pos, copy pass texcoords: v = 1 at m_pos.y), children land in it through
    // model = inverse (layer world), view = identity, ortho (-w/2, w/2, -h/2, h/2, -1000, 1000).
    // Fullscreen layers keep the scene's camera
    glm::mat4 transform (1.0f);
    glm::mat4 viewProjection = this->getScene ().getWorldViewProjection ();

    if (!this->getImage ().model->fullscreen) {
	const glm::vec3 center ((this->m_pos.x + this->m_pos.z) / 2.0f, (this->m_pos.y + this->m_pos.w) / 2.0f, 0.0f);
	const glm::vec3 halfExtent (
	    (this->m_pos.z - this->m_pos.x) / 2.0f, (this->m_pos.y - this->m_pos.w) / 2.0f, 1000.0f
	);

	transform = DepthRange::toClip (
	    glm::inverse (glm::scale (glm::translate (this->m_modelViewProjectionScreen, center), halfExtent))
	);

	// lights skip the model stack (volumetricsfront.vert only has g_ViewProjectionMatrix), so they see the bare
	// ortho with the scene's y flip: their world position lands in the layer as if the layer sat at the origin
	const glm::vec2 size = this->getSize ();
	viewProjection
	    = glm::scale (glm::mat4 (1.0f), glm::vec3 (1.0f, -1.0f, 1.0f))
	    * DepthRange::toClip (
		  glm::ortho (-size.x / 2.0f, size.x / 2.0f, -size.y / 2.0f, size.y / 2.0f, -1000.0f, 1000.0f)
	    );
    }

    this->getScene ().renderPassthroughChildren (
	this->getId (),
	{
	    .fbo = buffer,
	    .transform = transform,
	    .alphaMax = !this->m_image.copyBackground->value->getBool (),
	    .viewProjection = viewProjection,
	}
    );
}

bool CImage::usesPooledBuffer () const {
    const int colorBlendMode = this->m_image.colorBlendMode->value->getInt ();

    // puppets only with effects, an animated texture, a blend map or a prelighting material
    const bool namedPuppet = this->m_hasPuppetMesh
	&& (!this->m_image.effects.empty () || (this->m_texture != nullptr && this->m_texture->isAnimated ())
	    || this->m_blendMap.pass != nullptr || this->m_puppetPrelight.pass != nullptr);

    // 0x800000 / 0x1000000 are distance / height fog, dependencies and layerimage sources get 0x1010
    return (colorBlendMode == 0 || colorBlendMode == 31) && !this->m_image.renderable.ledSource->value->getBool ()
	&& !namedPuppet && !this->m_readByOtherLayer && !this->m_emitterImageSource && !this->getScene ().hasFog ();
}

int CImage::effectBufferPasses () const {
    int passes = 0;

    for (const auto& effect : this->m_image.effects) {
	const auto visibility = this->getScene ().getScene ().project.overrides.effectVisibility (
	    static_cast<int> (effect->id), effect->name
	);

	if (!visibility.value_or (effect->visible->value->getBool ())) {
	    continue;
	}

	passes += this->getImage ().shape ? 0 : 1;

	for (const auto& pass : effect->effect->passes) {
	    passes += pass->compose ? 1 : 0;
	}
    }

    return passes;
}

std::string CImage::layerBufferName (const int index) const {
    // flag 0x10 adds a buffer, a passthrough layer with children gets at least one, at most two
    const bool named = !this->usesPooledBuffer ();
    const int passes = this->effectBufferPasses () + (named ? 1 : 0);
    const int buffers = passes == 0 && this->m_hasPassthroughChildren ? 1 : std::min (passes, 2);

    if (index >= buffers) {
	return "";
    }

    // only the first buffer can be named, the second comes from the pool
    if (named && index == 0) {
	return "_rt_imageLayerComposite_" + std::to_string (this->getImage ().id) + "_a";
    }

    const auto& config = this->m_layerBufferConfig;
    const glm::uvec2 size = this->layerBufferSize ();
    const std::string name = "sb." + std::to_string (size.x) + "." + std::to_string (size.y) + "."
	+ ((config.flags & TextureFlags_NoInterpolation) ? "n" : "b") + "."
	+ ((config.flags & TextureFlags_ClampUVs) ? "c" : "r") + ((config.flags & TextureFlags_ClampU) ? "u" : "")
	+ ((config.flags & TextureFlags_ClampV) ? "v" : "") + "." + std::to_string (index);
    int matches = 0;

    // every passthrough ancestor whose last offscreen buffer has this name adds one. Without effects WE reads index -1,
    // never a match
    for (auto parent = this->getImage ().parent; parent.has_value ();) {
	const auto* object = this->getScene ().getObject (*parent);

	if (object == nullptr) {
	    break;
	}

	if (const auto* image = object->is<CImage> () ? object->as<CImage> () : nullptr;
	    image != nullptr && image->m_image.model->passthrough) {
	    const int last = image->effectBufferPasses () - (image->usesPooledBuffer () ? 1 : 0);

	    if (last >= 0 && image->layerBufferName (last % 2) == name) {
		matches++;
	    }
	}

	parent = object->getObject ().parent;
    }

    return matches > 0 ? name + std::to_string (matches) : name;
}

// a fullscreen layer's buffers have the output's size, which is known from the first frame on
glm::uvec2 CImage::layerBufferSize () const {
    const glm::ivec2 output = this->getScene ().getOutputBufferSize ();

    return glm::max (
	glm::uvec2 (this->followsOutputSize () && output.x > 0 ? glm::vec2 (output) : this->m_layerBufferConfig.size),
	glm::uvec2 (4)
    );
}

// layers of the scene's size and fullscreen ones share buffers until the output turns out to have another size
bool CImage::sharedBufferOutgrown () const {
    const glm::uvec2 size = this->layerBufferSize ();

    return std::ranges::any_of (
	std::array { std::pair { &this->m_mainFBO, &this->m_namedMainFBO },
		     std::pair { &this->m_subFBO, &this->m_namedSubFBO } },
	[size] (const auto& buffers) {
	    const auto& [used, named] = buffers;

	    return *used != nullptr && *used != *named
		&& ((*used)->getRealWidth () != size.x || (*used)->getRealHeight () != size.y);
	}
    );
}

void CImage::assignLayerBuffers () {
    if (this->m_namedMainFBO == nullptr) {
	return;
    }

    auto& scene = this->getScene ();
    const auto& config = this->m_layerBufferConfig;
    const auto pooled = [&] (const int index, const std::shared_ptr<const CFBO>& named) -> std::shared_ptr<const CFBO> {
	const std::string name = this->layerBufferName (index);

	// named and _rt_ buffers stay the layer's own
	if (name.empty () || name.starts_with ("_rt_")) {
	    return named;
	}

	const glm::uvec2 size = this->layerBufferSize ();

	if (auto existing = scene.find (name);
	    existing != nullptr && existing->getRealWidth () == size.x && existing->getRealHeight () == size.y) {
	    return existing;
	}

	auto fbo = scene.create (name, config.format, config.flags, 1, size, size);

	if (this->followsOutputSize ()) {
	    scene.followOutputSize (fbo, 1);
	}

	return fbo;
    };

    this->m_mainFBO = pooled (0, this->m_namedMainFBO);
    this->m_subFBO = pooled (1, this->m_namedSubFBO);
}

bool CImage::hitTest (const glm::vec2& ndc) {
    if (this->getImage ().model->fullscreen) {
	return true;
    }

    this->updateScreenSpacePosition ();

    if (this->isPathDeformed ()) {
	this->updatePathDeform ();
	return this->m_pathDeform.mesh.pick (ndc).has_value ();
    }

    const glm::vec3 center ((this->m_pos.x + this->m_pos.z) / 2.0f, (this->m_pos.y + this->m_pos.w) / 2.0f, 0.0f);
    const glm::vec2 half (
	std::abs (this->m_pos.z - this->m_pos.x) / 2.0f, std::abs (this->m_pos.w - this->m_pos.y) / 2.0f
    );

    return Wallpapers::CScene::quadContainsPoint (
	glm::translate (this->m_modelViewProjectionScreen, center), half, ndc
    );
}

glm::vec2 CImage::cursorLocalPosition (const glm::vec2& ndc) {
    this->updateScreenSpacePosition ();

    if (this->isPathDeformed ()) {
	this->updatePathDeform ();
	return this->m_pathDeform.mesh.pick (ndc).value_or (glm::vec2 (0.0f)) * this->m_displaySize;
    }

    const glm::vec3 center ((this->m_pos.x + this->m_pos.z) / 2.0f, (this->m_pos.y + this->m_pos.w) / 2.0f, 0.0f);
    const auto point
	= Wallpapers::CScene::quadPlanePoint (glm::translate (this->m_modelViewProjectionScreen, center), ndc);
    const glm::vec2 extent (this->m_pos.z - this->m_pos.x, this->m_pos.y - this->m_pos.w);

    if (!point.has_value () || extent.x == 0.0f || extent.y == 0.0f) {
	return glm::vec2 (0.0f);
    }

    // m_pos runs y down from the top edge (.w), x from the texture's left edge (.x)
    const glm::vec2 u (
	(point->x + center.x - this->m_pos.x) / extent.x, (point->y + center.y - this->m_pos.w) / extent.y
    );

    return u * this->m_displaySize;
}

std::optional<std::string> CImage::cursorHitBox (const glm::vec2& ndc) const {
    if (!this->m_hasPuppetMesh) {
	return std::nullopt;
    }

    glm::vec3 origin;
    glm::vec3 direction;
    this->getScene ().cursorLine (ndc, this->getImage ().perspective->value->getBool (), origin, direction);

    return this->m_rig.imageHitBox (origin, direction);
}

Effects::CPass* CImage::getOwnMaterialPass (size_t index) const {
    const auto& passes = this->m_allPasses.empty () ? this->m_passes : this->m_allPasses;

    if (this->getImage ().shape || index >= this->getImage ().model->material->passes.size ()
	|| index >= passes.size ()) {
	return nullptr;
    }

    return passes[index];
}

CImage::~CImage () {
    this->m_texture->decrementUsageCount ();

    // delete passes first as they depend on the image's data
    for (auto* pass : this->m_allPasses.empty () ? this->m_passes : this->m_allPasses) {
	delete pass;
    }

    this->m_passes.clear ();
    this->m_allPasses.clear ();

    for (auto* pass : this->m_puppetClipMaskPasses) {
	delete pass;
    }

    delete this->m_puppetClipTargetPass;
    delete this->m_puppetClipComposePass;

    glDeleteBuffers (1, &this->m_sceneSpacePosition);
    glDeleteBuffers (1, &this->m_copySpacePosition);
    glDeleteBuffers (1, &this->m_passSpacePosition);
    glDeleteBuffers (1, &this->m_texcoordCopy);
    glDeleteBuffers (1, &this->m_texcoordPass);
    glDeleteBuffers (1, &this->m_texcoordDirect);
    glDeleteBuffers (1, &this->m_texcoordFinal);
    if (this->m_puppetSpacePosition != GL_NONE) {
	glDeleteBuffers (1, &this->m_puppetSpacePosition);
    }
    if (this->m_puppetTexCoord != GL_NONE) {
	glDeleteBuffers (1, &this->m_puppetTexCoord);
    }
    if (this->m_puppetTexCoordScaled != GL_NONE) {
	glDeleteBuffers (1, &this->m_puppetTexCoordScaled);
    }
    if (this->m_puppetVertexAlphaWeights.id != GL_NONE) {
	glDeleteBuffers (1, &this->m_puppetVertexAlphaWeights.id);
    }
    if (this->m_puppetIndices != GL_NONE) {
	glDeleteBuffers (1, &this->m_puppetIndices);
    }
    delete this->m_blendMap.copyPass;
    delete this->m_blendMap.pass;

    if (this->m_puppetShadowVAO != GL_NONE) {
	glDeleteVertexArrays (1, &this->m_puppetShadowVAO);
    }

    for (const GLuint buffer :
	 { this->m_puppetPrelight.bindPositions, this->m_puppetPrelight.morphedPositions,
	   this->m_puppetPrelight.flatPositions, this->m_puppetPrelight.normals, this->m_puppetPrelight.tangents,
	   this->m_puppetPrelight.blendIndices, this->m_puppetPrelight.blendWeights, this->m_puppetClipIndices,
	   this->m_puppetClipComposePosition, this->m_puppetClipComposeTexCoord, this->m_blendMap.vertices,
	   this->m_blendMap.indices, this->m_blendMap.quad, this->m_puppetFrameNormal.id, this->m_puppetFrameTangent.id,
	   this->m_puppetShadowHeight.id, this->m_puppetShadowPosition.id }) {
	if (buffer != GL_NONE) {
	    glDeleteBuffers (1, &buffer);
	}
    }
}

glm::vec2 CImage::reducedBufferSize (const glm::vec2 size) const {
    const int reduction = this->getScene ().getReductionScale ();

    // a fullscreen layer keeps its size, a sprite sheet's frame size does not count as one
    if (reduction <= 1 || (this->getImage ().model->fullscreen && !this->m_texture->isAnimated ())) {
	return size;
    }

    return { static_cast<float> (static_cast<int> (size.x) / reduction),
	     static_cast<float> (static_cast<int> (size.y) / reduction) };
}

bool CImage::followsOutputSize () const {
    // a fullscreen layer takes its texture's size, which for the usual one is _rt_FullFrameBuffer
    return this->getImage ().model->fullscreen && this->m_texture == this->getScene ().getFBO ();
}

void CImage::addEffectPasses (const ImageEffect& effect) {
    const auto fboProvider = std::make_shared<FBOProvider> (this);
    EffectBuffers buffers;

    for (const auto& fbo : effect.effect->fbos) {
	if (!fbo->conditions.holds (effect.combos)) {
	    continue;
	}

	const auto created
	    = fboProvider->create (*fbo, this->reducedBufferSize (this->getSize ()), this->getScene ().isHDR ());

	if (this->followsOutputSize ()) {
	    this->getScene ().followOutputSize (created, *fbo);
	}

	buffers.emplace_back (fbo.get (), created);
    }

    this->registerEffectBuffers (effect, std::move (buffers));

    for (size_t passIndex = 0; passIndex < effect.effect->passes.size (); passIndex++) {
	auto& effectPass = *effect.effect->passes[passIndex];

	// a failed pass is left out, overrides still go by the effect's pass index
	if (!effectPass.conditions.holds (effect.combos)) {
	    continue;
	}

	if (!effectPass.material.has_value ()) {
	    if (!effectPass.command.has_value ()) {
		sLog.error ("Pass without material and command not supported");
		continue;
	    }

	    if (!effectPass.source.has_value ()) {
		sLog.error ("Pass without material and source not supported");
		continue;
	    }

	    if (!effectPass.target.has_value ()) {
		sLog.error ("Pass without material and target not supported");
		continue;
	    }

	    if (effectPass.command != Command_Copy && effectPass.command != Command_Swap) {
		sLog.error ("Unknown command for a pass without material");
		continue;
	    }

	    // swap: two of the effect's own buffers trade places once the layer is drawn, nothing is drawn; kept out of
	    // the pass list, whose last pass is the one that goes to the scene
	    if (effectPass.command == Command_Swap) {
		this->m_effectSwaps.push_back ({ fboProvider, *effectPass.source, *effectPass.target });
		continue;
	    }

	    auto virtualPass = std::make_unique<MaterialPass> (MaterialPass { .blending = BlendingMode_Normal,
									      .cullmode = CullingMode_Disable,
									      .depthtest = DepthtestMode_Disabled,
									      .depthwrite = DepthwriteMode_Disabled,
									      .shader = "commands/copy",
									      .textures = { { 0, *effectPass.source } },
									      .combos = {},
									      .constants = {} });

	    const auto& config = *this->m_virtualPassess.emplace_back (std::move (virtualPass));

	    this->m_passes.push_back (
		new CPass (*this, fboProvider, config, std::nullopt, std::nullopt, effectPass.target.value ())
	    );

	    continue;
	}

	const auto override = passIndex < effect.passOverrides.size ()
	    ? std::optional<std::reference_wrapper<const ImageEffectPassOverride>> (*effect.passOverrides[passIndex])
	    : std::nullopt;
	const auto target = effectPass.target.has_value ()
	    ? std::optional<std::reference_wrapper<std::string>> (*effectPass.target)
	    : std::nullopt;

	const TextureMap binds = effectPass.activeBinds (effect.combos);

	for (auto& pass : effectPass.material.value ()->passes) {
	    this->m_passes.push_back (new CPass (*this, fboProvider, *pass, override, binds, target));
	    this->registerEffectMaterial (effect, passIndex, this->m_passes.back ());
	}
    }
}

void CImage::scanImageDependencies () {
    LWE_ZONE ("image dependency scan");
    this->m_readByOtherLayer = std::ranges::any_of (this->getScene ().getScene ().objects, [this] (const auto& object) {
	return object->id != this->getImage ().id
	    && std::ranges::find (object->dependencies, this->getImage ().id) != object->dependencies.end ();
    });
    this->m_emitterImageSource
	= this->m_emitterImageSource
	|| std::ranges::any_of (this->getScene ().getScene ().objects, [this] (const auto& object) {
	       return std::ranges::any_of (object->componentDependencies, [this] (const auto& record) {
		   return record.type == "emitterimage" && record.id == this->getImage ().id;
	       });
	   });

    this->m_hasPassthroughChildren = this->m_image.model->passthrough
	&& (this->m_hasPassthroughChildren || this->getScene ().scriptsMayReparent ()
	    || std::ranges::any_of (this->getScene ().getScene ().objects, [this] (const auto& object) {
		   return object->parent == this->getImage ().id;
	       }));
}

void CImage::addBasePasses () {
    LWE_ZONE ("image base passes");
    if (this->m_puppetFrame && this->getImage ().model->material->passes.size () == 1) {
	this->m_materials.puppetFrame = std::make_unique<ImageEffectPassOverride> (ImageEffectPassOverride {
	    .id = -1,
	    .combos = { { "LWE_SKINNED_FRAME", 1 } },
	    .constants = {},
	    .textures = {},
	});
    }

    std::optional<std::reference_wrapper<const ImageEffectPassOverride>> frameOverride;

    if (this->m_materials.puppetFrame) {
	frameOverride = *this->m_materials.puppetFrame;
    }

    for (const auto& cur : this->getImage ().model->material->passes) {
	this->m_passes.push_back (
	    new CPass (*this, std::make_shared<FBOProvider> (this), *cur, frameOverride, std::nullopt, std::nullopt)
	);
    }
}

void CImage::addEffectPassList (
    const std::vector<int>& skipEffects, std::vector<const DynamicValue*>& passVisibility,
    std::vector<bool>& passFromEffect
) {
    LWE_ZONE ("image effect passes");
    for (const auto& cur : this->m_image.effects) {
	if (std::find (skipEffects.begin (), skipEffects.end (), static_cast<int> (cur->id)) != skipEffects.end ()) {
	    continue;
	}

	const auto effectVisibility
	    = this->getScene ().getScene ().project.overrides.effectVisibility (static_cast<int> (cur->id), cur->name);

	// an explicit --disable-effect/--enable-effect override wins over the scene's own visibility
	if (effectVisibility.has_value () && !*effectVisibility) {
	    continue;
	}

	// scripts can toggle hidden effects at runtime; puppets can't, their mesh pass layout
	// depends on the pass count
	const bool followsVisibility = !effectVisibility.has_value () && !this->m_hasPuppetMesh;

	if (!followsVisibility && !effectVisibility.has_value () && !cur->visible->value->getBool ()) {
	    continue;
	}

	const DynamicValue* visibleValue = followsVisibility ? cur->visible->value.get () : nullptr;
	const size_t firstEffectPass = this->m_passes.size ();
	const size_t firstEffectSwap = this->m_effectSwaps.size ();

	try {
	    this->addEffectPasses (*cur);

	    for (size_t i = firstEffectSwap; i < this->m_effectSwaps.size (); i++) {
		this->m_effectSwaps[i].visible = visibleValue;
	    }
	} catch (const std::exception& e) {
	    if (visibleValue == nullptr || visibleValue->getBool ()) {
		throw;
	    }

	    for (size_t i = firstEffectPass; i < this->m_passes.size (); i++) {
		delete this->m_passes[i];
	    }

	    this->m_passes.resize (firstEffectPass);
	    this->m_effectSwaps.resize (firstEffectSwap);
	    sLog.error (
		"Dropping hidden effect ", cur->id, " (", cur->name, ") on ", this->getImage ().name, ": ", e.what ()
	    );
	    continue;
	}

	passVisibility.resize (this->m_passes.size (), visibleValue);
	passFromEffect.resize (this->m_passes.size (), true);
    }
}

void CImage::addCompositeTintPass (const std::vector<int>& skipEffects) {
    const auto magentaCompositeTint = findMagentaCompositeTint (this->m_image, skipEffects);

    if (!magentaCompositeTint.has_value ()) {
	return;
    }

    auto tintOverride = std::make_unique<ImageEffectPassOverride> (ImageEffectPassOverride {
	.id = -1,
	.combos = {
	    { "BLENDMODE", 30 },
	},
	.constants = {},
	.textures = {},
    });
    tintOverride->constants.emplace ("color", UserSettingBuilder::fromValue (magentaCompositeTint.value ()));
    tintOverride->constants.emplace ("alpha", UserSettingBuilder::fromValue (1.0f));

    this->m_materials.compatibilityMaterials.emplace_back (
	MaterialParser::load (this->getScene ().getScene ().project, "materials/effects/tint.json")
    );
    this->keepAlphaToCoverage (*this->m_materials.compatibilityMaterials.back ());
    this->m_materials.compatibilityOverrides.emplace_back (std::move (tintOverride));

    this->m_passes.push_back (new CPass (
	*this, std::make_shared<FBOProvider> (this),
	**this->m_materials.compatibilityMaterials.back ()->passes.begin (),
	*this->m_materials.compatibilityOverrides.back (), std::nullopt, std::nullopt
    ));
}

// a pass that draws an alphatocoverage image onto the scene needs the mode in its shader for the dither of single
// sampled targets, or the transparent parts turn solid (3281559867's score board)
void CImage::keepAlphaToCoverage (Material& material) const {
    const auto& base = this->getImage ().model->material->passes;

    if (!base.empty () && base.front ()->blending == BlendingMode_AlphaToCoverage && !material.passes.empty ()) {
	material.passes.front ()->blending = BlendingMode_AlphaToCoverage;
    }
}

// the layer's buffer composited onto the scene: for a color blend mode, readers of the layer, fog and children
void CImage::addCompositePass (bool baseOnly) {
    const int colorBlendMode = this->m_image.colorBlendMode->value->getInt ();
    // WE keeps the result of a layer another one reads in _a and only copies it to the screen from there,
    // drawing the last effect pass straight to the screen would leave _a one pass behind (or empty)
    const bool copyForReaders = this->copiesForReaders ();

    // fog sends every layer through its buffer and a FOG_COMPUTED composite
    // only a layer whose own shader has the FOG combo (genericimage4, not genericimage2) is fogged in live WE (probe
    // tools/wecompare/probes/generic4_reflection.py --general fogdistance=true ...)
    // (the combo's value is the material's own or the shader's default, so a material that writes FOG: 1 itself is
    // fogged too and FOG: 0 is not, like CPass::addFogCombos decides)
    const auto* baseShader = this->m_passes.empty () ? nullptr : this->m_passes.front ()->getShader ();
    const bool fog = this->getScene ().hasFog () && baseShader != nullptr
	&& (baseShader->getFragment ().declaresCombo ("FOG") || baseShader->getVertex ().declaresCombo ("FOG"))
	&& this->m_passes.front ()->getComboValue ("FOG") != 0;
    this->m_fogPass = nullptr;
    this->m_materials.colorBlendingPass = nullptr;

    const bool ribbon = this->drawsPathRibbon ();

    // children go into the layer's buffer, which then needs a composite onto the scene even without effects, and so
    // does the ribbon that shows the result of an effect
    if (baseOnly || this->getImage ().shape
	|| !(
	    colorBlendMode > 0 || copyForReaders || fog || this->m_hasPassthroughChildren
	    || (ribbon && this->m_passes.size () > 1)
	)) {
	return;
    }

    // scenes from version 3 on composite with genericimage4, the one with fog
    const auto& project = this->getScene ().getScene ().project;
    this->m_materials.colorBlending.material = MaterialParser::loadPassthrough (project);
    this->keepAlphaToCoverage (*this->m_materials.colorBlending.material);
    ComboMap combos;

    // 31 is an additive draw, not a shader blend (configurePassthroughComposite), except for puppets
    if (colorBlendMode > 0 && (colorBlendMode != 31 || this->m_hasPuppetMesh)) {
	combos.emplace ("BLENDMODE", colorBlendMode);
    }
    if (fog) {
	combos.emplace ("FOG_COMPUTED", 1);
    }
    if (ribbon) {
	combos.emplace ("PATHDEFORMATION", 1);
    }
    // draws the warped mesh over the flat texture in the buffer
    if (this->m_hasPuppetMesh) {
	combos.merge (this->puppetVertexAlphaCombos ());
    }

    this->m_materials.colorBlending.override = std::make_unique<ImageEffectPassOverride> (ImageEffectPassOverride {
	.id = -1,
	.combos = combos,
	.constants = {},
	.textures = {},
    });

    this->m_passes.push_back (new CPass (
	*this, std::make_shared<FBOProvider> (this), **this->m_materials.colorBlending.material->passes.begin (),
	*this->m_materials.colorBlending.override, std::nullopt, std::nullopt
    ));
    this->m_materials.colorBlendingPass = this->m_passes.back ();
    // the layer buffer already holds color and alpha, WE draws this composite with a white renderer color
    this->m_passes.back ()->setNeutralColor (true);

    if (fog) {
	this->m_fogPass = this->m_passes.back ();
    }
}

const MaterialPass& CImage::copyBasePass () {
    const auto& base = *this->getImage ().model->material->passes.front ();
    ShaderConstantMap constants;

    for (const auto& [name, setting] : base.constants) {
	auto value = std::make_unique<DynamicValue> ();
	value->connect (setting->value.get ());
	value->setAnimation (setting->value->getAnimation ());
	constants.emplace (
	    name,
	    std::make_unique<UserSetting> (UserSetting {
		.value = std::move (value),
		.property = setting->property,
		.condition = setting->condition,
	    })
	);
    }

    return *this->m_virtualPassess.emplace_back (
	std::make_unique<MaterialPass> (MaterialPass {
	    .blending = base.blending,
	    .cullmode = base.cullmode,
	    .depthtest = base.depthtest,
	    .depthwrite = base.depthwrite,
	    .shader = base.shader,
	    .textures = {},
	    .usertextures = {},
	    .combos = base.combos,
	    .constants = std::move (constants),
	})
    );
}

// lit layer with effects: first pass lights the flat texture, the mesh is drawn by the same
// material with LIGHTING/REFLECTION off and is the only pass with vertex alpha
void CImage::addLitPuppetMeshPass (bool lit) {
    const auto& config = this->copyBasePass ();

    if (lit) {
	auto combos = this->puppetVertexAlphaCombos ();
	combos.insert_or_assign ("LIGHTING", 0);
	combos.insert_or_assign ("REFLECTION", 0);
	this->m_materials.puppetVertexAlpha = std::make_unique<ImageEffectPassOverride> (ImageEffectPassOverride {
	    .id = -1,
	    .combos = combos,
	    .constants = {},
	    .textures = {},
	});
    }

    this->m_puppetMeshPass = this->m_materials.puppetVertexAlpha != nullptr
	? new CPass (
	      *this, std::make_shared<FBOProvider> (this), config, *this->m_materials.puppetVertexAlpha, std::nullopt,
	      std::nullopt
	  )
	: new CPass (*this, std::make_shared<FBOProvider> (this), config, std::nullopt, std::nullopt, std::nullopt);
    this->m_passes.push_back (this->m_puppetMeshPass);
    this->m_puppetMeshPass->setNeutralColor (true);
    this->m_puppetMeshLast = true;
}

bool CImage::isPathDeformed () const {
    return this->getImage ().pathDeform.enabled->value->getBool () && !this->m_hasPuppetMesh
	&& !this->m_image.model->fullscreen && !this->m_image.model->passthrough;
}

// a hidden layer only fills the buffer other layers read, which holds the flat picture
bool CImage::drawsPathRibbon () const { return this->isPathDeformed () && this->shouldRenderFinalPass (true); }

// WE 2.9 draws a path deformed image as a ribbon with PATHDEFORMATION set, also without a path object to build it from
// (nothing is drawn then): the base pass itself when it is the only one, else the composite of the layer's buffer. A
// lit image's first pass is lit where the ribbon lies
void CImage::setupPathDeformPass () {
    this->m_pathDeform.pass = nullptr;
    this->m_pathDeform.prelight = nullptr;

    const bool single = this->m_passes.size () == 1;

    if (!this->drawsPathRibbon () || this->m_passes.empty ()
	|| (!single && this->m_passes.back () != this->m_materials.colorBlendingPass)) {
	return;
    }

    if (single || this->hasLitMaterial ()) {
	this->m_pathDeform.material = std::make_unique<ImageEffectPassOverride> (ImageEffectPassOverride {
	    .id = -1,
	    .combos = { { "PATHDEFORMATION", 1 } },
	    .constants = {},
	    .textures = {},
	});

	auto* first = this->replaceBasePass (*this->m_pathDeform.material);
	this->m_pathDeform.prelight = single ? nullptr : first;
    }

    this->m_pathDeform.pass = this->m_passes.back ();
}

CPass* CImage::replaceBasePass (const ImageEffectPassOverride& material) {
    auto* pass = new CPass (
	*this, std::make_shared<FBOProvider> (this), this->m_passes.front ()->getPass (), material, std::nullopt,
	std::nullopt
    );

    delete this->m_passes.front ();
    this->m_passes.front () = pass;

    return pass;
}

void CImage::updatePathDeform () {
    if (!this->isPathDeformed ()) {
	return;
    }

    auto& mesh = this->m_pathDeform.mesh;
    const auto& deform = this->getImage ().pathDeform;
    const PathCurve* curve = deform.source.has_value () ? this->getScene ().pathCurve (*deform.source) : nullptr;
    const Camera& camera = this->getScene ().getCamera ();
    const auto settings = pathRibbonSettings (deform, camera, [this] { return this->worldMatrix (); });

    // positions are the path's samples in the image's own space, y up like the world
    const glm::mat4 flipY = glm::scale (glm::mat4 (1.0f), glm::vec3 (1.0f, -1.0f, 1.0f));
    mesh.mvp = this->m_modelViewProjectionScreen * flipY;
    mesh.model = this->m_lightingSceneModel * flipY;

    const auto* texture = this->getTexture ().get ();
    mesh.uvScale = glm::vec2 (1.0f);

    if (texture != nullptr && (texture->getFlags () & TextureFlags_IsGif) == 0 && texture->getTextureWidth (0) > 0
	&& texture->getTextureHeight (0) > 0) {
	mesh.uvScale = glm::vec2 (
	    static_cast<float> (texture->getRealWidth ()) / static_cast<float> (texture->getTextureWidth (0)),
	    static_cast<float> (texture->getRealHeight ()) / static_cast<float> (texture->getTextureHeight (0))
	);
    }

    mesh.update (curve, settings, this->m_displaySize);
}

void CImage::choosePuppetMeshPass (size_t passCountBeforeTrailingPasses) {
    this->m_puppetMeshPass = this->m_passes.front ();
    this->m_puppetMeshLast = this->m_passes.size () == 1;
    this->m_materials.puppetVertexAlpha = nullptr;

    if (this->m_puppetVertexAlpha) {
	this->m_materials.puppetVertexAlpha = std::make_unique<ImageEffectPassOverride> (ImageEffectPassOverride {
	    .id = -1,
	    .combos = this->puppetVertexAlphaCombos (),
	    .constants = {},
	    .textures = {},
	});
    }

    // effect masks are laid out over the source texture, so effects run on the flat texture first
    // and the warped mesh is drawn last, sampling their output
    const auto& materialPasses = this->getImage ().model->material->passes;
    const bool hasTrailingPasses = this->m_passes.size () != passCountBeforeTrailingPasses;
    const bool lit = this->hasLitMaterial ();

    if (hasTrailingPasses && this->m_passes.back () == this->m_materials.colorBlendingPass) {
	this->m_puppetMeshPass = this->m_passes.back ();
	this->m_puppetMeshLast = true;
    } else if (
	this->m_passes.size () > 1 && !hasTrailingPasses && materialPasses.size () == 1
	&& (lit || materialPasses.front ()->constants.empty ())
    ) {
	this->addLitPuppetMeshPass (lit);
    } else if (this->m_materials.puppetVertexAlpha != nullptr) {
	auto* pass = this->replaceBasePass (*this->m_materials.puppetVertexAlpha);
	this->m_puppetMeshPass = pass;
    }
}

void CImage::detectMorphShader () {
    // WE sets MORPHING on any shader, only shaders with MORPHING code use it
    this->m_puppetMorphShader = false;

    if (const auto& material = this->getImage ().model->material; material != nullptr && !material->passes.empty ()) {
	const auto pass = std::ranges::find_if (this->m_passes, [&material] (const CPass* candidate) {
	    return candidate->getPass ().shader == material->passes.front ()->shader
		&& candidate->getShader () != nullptr;
	});

	this->m_puppetMorphShader
	    = pass != this->m_passes.end () && (*pass)->getShader ()->getVertex ().refersTo ("MORPHING");
    }
}

void CImage::setup () {
    if (this->m_initialized) {
	return;
    }

    this->scanImageDependencies ();

    // passthrough without effects has nothing to draw unless another layer reads its _rt_imageLayerComposite or it
    // has children to draw into its buffer
    if (this->m_image.model->passthrough && this->m_image.effects.empty () && !this->m_readByOtherLayer
	&& !this->m_hasPassthroughChildren && !this->m_image.renderable.ledSource->value->getBool ()) {
	return;
    }

    const auto& debug = this->getScene ().getContext ().getApp ().getContext ().settings.render.debug;

    // a shape has no image of its own, only its effect is drawn
    if (!this->getImage ().shape) {
	this->addBasePasses ();
    }

    std::vector<const DynamicValue*> passVisibility (this->m_passes.size (), nullptr);
    std::vector<bool> passFromEffect (this->m_passes.size (), false);

    if (!debug.baseOnly && !this->getImage ().effects.empty ()) {
	this->addEffectPassList (debug.skipEffects, passVisibility, passFromEffect);
    }

    const size_t passCountBeforeTrailingPasses = this->m_passes.size ();
    LWE_ZONE ("image passes finish");

    if (!debug.baseOnly && !this->getImage ().shape) {
	this->addCompositeTintPass (debug.skipEffects);
    }

    this->addCompositePass (debug.baseOnly);

    if (this->m_hasPuppetMesh && !this->m_passes.empty ()) {
	this->choosePuppetMeshPass (passCountBeforeTrailingPasses);
    } else {
	this->setupPathDeformPass ();
    }

    this->detectMorphShader ();
    this->setupPuppetPrelight ();
    this->setupPuppetClipping ();
    // offscreen when a visible effect adds passes
    this->setupPuppetBlendMap (std::ranges::find (passFromEffect, true) != passFromEffect.end ());

    passVisibility.resize (this->m_passes.size (), nullptr);
    passFromEffect.resize (this->m_passes.size (), false);

    for (size_t i = 0; i < this->m_passes.size (); i++) {
	this->m_allPassStates.push_back (
	    { passVisibility[i], this->m_passes[i]->getBlendingMode (), passFromEffect[i] }
	);
    }

    this->m_allPasses = this->m_passes;

    CRenderable::setup ();

    this->rebuildActivePasses ();
    this->setupDirectLitPass ();

    for (size_t index = 0; index < this->m_ownMaterialStates.size (); index++) {
	if (auto* pass = this->getOwnMaterialPass (index); pass != nullptr) {
	    pass->restoreScriptState (this->m_ownMaterialStates[index]);
	}
    }

    this->m_setupInputs = this->currentSetupInputs ();
    this->m_initialized = true;
}

CImage::SetupInputs CImage::currentSetupInputs () const {
    SetupInputs inputs {
	.colorBlendMode = this->m_image.colorBlendMode->value->getInt (),
	.copyBackground = this->m_image.copyBackground->value->getBool (),
	.copyForReaders = this->copiesForReaders (),
	.pathRibbon = this->drawsPathRibbon (),
	.virtualDepth = this->puppetVirtualDepth (),
    };

    if (this->m_hasPuppetMesh) {
	const auto& overrides = this->getScene ().getScene ().project.overrides;

	for (const auto& effect : this->m_image.effects) {
	    if (!overrides.effectVisibility (static_cast<int> (effect->id), effect->name).has_value ()) {
		inputs.puppetEffects.push_back (effect->visible->value->getBool ());
	    }
	}
    }

    return inputs;
}

void CImage::releasePasses () {
    // a setup that failed half way has nothing of the scripts in its passes yet
    if (this->m_initialized) {
	this->m_ownMaterialStates.clear ();

	while (const auto* pass = this->getOwnMaterialPass (this->m_ownMaterialStates.size ())) {
	    this->m_ownMaterialStates.push_back (pass->getScriptState ());
	}
    }

    this->releaseEffectMaterials ();
    this->m_effectSwaps.clear ();

    for (auto* pass : this->m_allPasses.empty () ? this->m_passes : this->m_allPasses) {
	delete pass;
    }

    for (auto* pass : this->m_puppetClipMaskPasses) {
	delete pass;
    }

    delete this->m_puppetClipTargetPass;
    delete this->m_puppetClipComposePass;
    delete this->m_blendMap.copyPass;
    delete this->m_blendMap.pass;

    for (GLuint* buffer :
	 { &this->m_puppetClipComposePosition, &this->m_puppetClipComposeTexCoord, &this->m_blendMap.quad }) {
	if (*buffer != GL_NONE) {
	    glDeleteBuffers (1, buffer);
	    *buffer = GL_NONE;
	}
    }

    this->m_passes.clear ();
    this->m_allPasses.clear ();
    this->m_allPassStates.clear ();
    this->m_activePassMask.clear ();
    this->m_virtualPassess.clear ();
    this->m_puppetClipMaskPasses.clear ();
    this->m_puppetClipTargetPass = nullptr;
    this->m_puppetClipComposePass = nullptr;
    this->m_blendMap.copyPass = nullptr;
    this->m_blendMap.pass = nullptr;
    this->m_blendMap.albedo = nullptr;
    this->m_puppetPrelight.pass = nullptr;
    this->m_pathDeform.pass = nullptr;
    this->m_pathDeform.prelight = nullptr;
    this->m_directLitPass = nullptr;
    this->m_materials.directLit = nullptr;
    this->m_puppetMeshPass = nullptr;
    this->m_puppetMeshLast = false;
    this->m_fogPass = nullptr;
    this->m_hasActiveEffectPass = false;
    this->m_materials.colorBlendingPass = nullptr;
    this->m_materials.compatibilityMaterials.clear ();
    this->m_materials.compatibilityOverrides.clear ();
    this->m_materials.clippingOverrides.clear ();
    this->m_initialized = false;
}

bool CImage::effectVisibilityChanged () const {
    for (size_t i = 0; i < this->m_allPassStates.size (); i++) {
	const auto* visible = this->m_allPassStates[i].visible;

	if (visible != nullptr && visible->getBool () != this->m_activePassMask[i]) {
	    return true;
	}
    }

    return false;
}

void CImage::rebuildActivePasses () {
    this->m_passes.clear ();
    this->m_activePassMask.assign (this->m_allPasses.size (), false);
    this->m_hasActiveEffectPass = false;
    this->m_passesDrawToScreen = this->shouldRenderFinalPass (true);

    for (size_t i = 0; i < this->m_allPasses.size (); i++) {
	const auto& state = this->m_allPassStates[i];

	this->m_allPasses[i]->setBlendingMode (state.blending);
	this->m_allPasses[i]->setDepthState (std::nullopt);

	if (state.visible == nullptr || state.visible->getBool ()) {
	    this->m_activePassMask[i] = true;
	    this->m_hasActiveEffectPass |= state.fromEffect;
	    this->m_passes.push_back (this->m_allPasses[i]);
	}
    }

    this->dropChildrenOnlyComposite ();
    this->dropHiddenComposite ();
    this->moveBlendToLastPass ();

    // a hidden layer's last pass only fills the buffer other objects read, unblended like live WE: a layer with alpha 0
    // keeps its colour there (3673650267's cloud floor), and so does a transparent pixel an emitter reads (the left
    // edge of effects/scenes/particleelementpreviews/layerimage is light green, not black)
    if (!this->m_passes.empty () && !this->m_passesDrawToScreen) {
	this->m_passes.back ()->setBlendingMode (BlendingMode_Normal);
    }

    // a shape's last pass goes onto the scene additively (its blend override WE writes 2)
    if (this->getImage ().shape && !this->m_passes.empty ()) {
	this->m_passes.back ()->setBlendingMode (BlendingMode_Additive);
    }

    this->configurePassthroughComposite ();

    // setupPasses() ping-pongs these, every rebuild has to start from the same pair
    this->assignLayerBuffers ();
    this->m_currentMainFBO = this->m_mainFBO;
    this->m_currentSubFBO = this->m_subFBO;

    this->setupPasses ();
}

void CImage::dropChildrenOnlyComposite () {
    // WE skips the children-only composite while an effect runs, the last effect pass draws instead
    if (this->m_hasActiveEffectPass && this->m_hasPassthroughChildren && !this->m_passes.empty ()
	&& this->m_passes.back () == this->m_materials.colorBlendingPass
	&& this->m_image.colorBlendMode->value->getInt () == 0 && !this->copiesForReaders ()
	&& !this->getScene ().hasFog ()) {
	this->dropLastPass ();
    }
}

void CImage::dropLastPass () {
    this->m_activePassMask[std::ranges::find (this->m_allPasses, this->m_passes.back ()) - this->m_allPasses.begin ()]
	= false;
    this->m_passes.pop_back ();
}

void CImage::dropHiddenComposite () {
    // a hidden layer only fills the buffer others read, its blend mode, its fog and a puppet's mesh stay out of it
    // (live WE 2.9.74)
    if (!this->m_passesDrawToScreen && this->m_passes.size () > 1
	&& this->m_passes.back () == this->m_materials.colorBlendingPass) {
	this->dropLastPass ();
    }
}

void CImage::moveBlendToLastPass () {
    // if there's more than one pass the blendmode has to be moved from the beginning to the end
    if (this->m_passes.size () > 1) {
	const auto first = this->m_passes.begin ();
	const auto last = this->m_passes.rbegin ();

	(*last)->setBlendingMode ((*first)->getBlendingMode ());
	(*first)->setBlendingMode (BlendingMode_Normal);

	// the pass that draws the result onto the scene, an effect's or the fog / blend mode composite, also takes the
	// image material's depth test and write: a 3D layer behind a model stays behind it (3453730450's moon_BBB,
	// 3344633036's forest)
	const auto& materialPasses = this->getImage ().model->material->passes;

	if (!this->getImage ().shape && !materialPasses.empty ()) {
	    const auto& base = *materialPasses.front ();
	    (*last)->setDepthState (std::make_pair (base.depthtest, base.depthwrite));
	}
    }
}

void CImage::configurePassthroughComposite () {
    // passthrough with children and no other composite: slot 30 draws it with effectpassthrough or
    // fullscreenlayer.json, colour tints, alpha does nothing (live WE)
    if (this->m_materials.colorBlendingPass != nullptr && !this->m_passes.empty ()
	&& this->m_passes.back () == this->m_materials.colorBlendingPass) {
	const int colorBlendMode = this->m_image.colorBlendMode->value->getInt ();
	const bool childrenComposite = this->m_hasPassthroughChildren && !this->m_hasActiveEffectPass
	    && (colorBlendMode == 0 || colorBlendMode == 31) && !this->copiesForReaders ()
	    && !this->getScene ().hasFog ();
	auto* composite = this->m_passes.back ();

	composite->setNeutralColor (!childrenComposite);

	if (colorBlendMode == 31 && !this->m_hasPuppetMesh && this->m_passesDrawToScreen) {
	    composite->setBlendingMode (BlendingMode_Additive);
	} else if (childrenComposite) {
	    composite->setBlendingMode (
		!this->m_image.copyBackground->value->getBool () || this->getImage ().model->fullscreen
		    ? BlendingMode_Translucent
		    : BlendingMode_Normal
	    );
	}
    }
}

void CImage::setupPasses () {
    // like WE, start on whichever buffer makes the last offscreen pass land in _a, which is what other layers read
    auto offscreenPasses = std::ranges::count_if (this->m_passes, [] (const Effects::CPass* pass) {
	return !pass->getTarget ().has_value ();
    });

    if (!this->m_passes.empty () && !this->m_passes.back ()->getTarget ().has_value () && this->m_passesDrawToScreen) {
	offscreenPasses--;
    }

    if (offscreenPasses % 2 == 0) {
	std::swap (this->m_currentMainFBO, this->m_currentSubFBO);
    }

    std::shared_ptr<const CFBO> drawTo = this->m_currentMainFBO;
    std::shared_ptr<const TextureProvider> asInput = this->getTexture ();
    GLuint texcoord = this->getTexCoordCopy ();

    auto cur = this->m_passes.begin ();
    auto end = this->m_passes.end ();
    bool first = true;
    bool inTargetEffectSequence = false;
    std::shared_ptr<const TextureProvider> effectInput = nullptr;

    for (; cur != end; ++cur) {
	Effects::CPass* pass = *cur;
	std::shared_ptr<const CFBO> prevDrawTo = drawTo;
	bool writesToTarget = false;
	const bool isFirstPass = first;
	const bool isMeshPass = this->m_hasPuppetMesh && pass == this->m_puppetMeshPass;
	GLuint spacePosition = isMeshPass ? this->m_puppetSpacePosition
	    : isFirstPass                 ? this->getCopySpacePosition ()
					  : this->getPassSpacePosition ();
	const glm::mat4* projection
	    = (isFirstPass) ? &this->m_modelViewProjectionCopy : &this->m_modelViewProjectionPass;
	const glm::mat4* inverseProjection
	    = (isFirstPass) ? &this->m_modelViewProjectionCopyInverse : &this->m_modelViewProjectionPassInverse;
	first = false;

	if (isMeshPass) {
	    pass->setBlendingMode (BlendingMode_Translucent);
	    this->setupPuppetGeometryCallback (pass);
	}

	pass->setModelMatrix (&this->m_modelMatrix);
	pass->setViewProjectionMatrix (&this->m_viewProjectionMatrix);
	pass->setLayerModelMatrix (&this->m_layerModelMatrix);
	pass->setEffectTextureProjectionMatrix (
	    &this->m_effectTextureProjection, &this->m_effectTextureProjectionInverse
	);

	writesToTarget = this->configurePassTarget (pass, drawTo, asInput, effectInput, inTargetEffectSequence);
	if (!writesToTarget && this->shouldRenderFinalPass (std::next (cur) == end)) {
	    drawTo = this->getScene ().getFBO ();

	    // a puppet without effects draws its mesh straight into the scene FBO, so it takes the screen projection
	    // like any final pass (m_puppetSpacePosition already holds the scene position, the puppet callback binds it
	    // itself)
	    spacePosition = this->getSceneSpacePosition ();
	    texcoord = isFirstPass ? this->m_texcoordDirect : this->m_texcoordFinal;
	    projection = &this->m_modelViewProjectionScreen;
	    // WE's final pass inverse lands in the layer's local space (origin at its center, unscaled
	    // pixels); older shaders like the bundled xray.vert unproject the pointer through it
	    inverseProjection = &this->m_objectSpaceProjectionInverse;
	}

	pass->setLightingTransform (
	    projection == &this->m_modelViewProjectionCopy ? &this->m_lightingCopyModel : &this->m_lightingSceneModel,
	    &this->m_lightingNormal, &this->m_lightingViewProjection
	);

	if (pass == this->m_puppetPrelight.pass) {
	    pass->setLightingTransform (
		&this->m_puppetPrelight.model, &this->m_puppetPrelight.normal, &this->m_lightingViewProjection
	    );
	}

	if (pass == this->m_directLitPass) {
	    pass->setModelMatrix (&this->m_lightingSceneModel);
	    pass->setViewProjectionMatrix (&this->m_lightingViewProjection);
	}

	// the fog composite measures in WE's world, the lighting model already maps the layer there
	if (pass == this->m_fogPass && projection == &this->m_modelViewProjectionScreen) {
	    pass->setModelMatrix (&this->m_lightingSceneModel);
	    pass->setFogWorld (true);
	}

	pass->setDestination (drawTo);
	pass->setInput (asInput);
	pass->setPreviousInput (inTargetEffectSequence ? effectInput : nullptr);
	pass->setPosition (spacePosition);
	pass->setTexCoord (texcoord);
	pass->setModelViewProjectionMatrix (
	    pass == this->m_puppetPrelight.pass ? &this->m_puppetPrelight.projection : projection
	);
	pass->setModelViewProjectionMatrixInverse (inverseProjection);
	// what WE's intermediate passes see as g_EffectModelViewProjectionMatrix: their geometry where the layer
	// is on screen, the final pass keeps its own MVP
	pass->setEffectModelViewProjectionMatrix (
	    projection == &this->m_modelViewProjectionCopy       ? &this->m_effectModelViewProjectionCopy
		: projection == &this->m_modelViewProjectionPass ? &this->m_effectModelViewProjectionPass
								 : nullptr
	);

	if (pass == this->m_pathDeform.prelight) {
	    pass->setLightingTransform (
		&this->m_pathDeform.mesh.model, &this->m_lightingNormal, &this->m_lightingViewProjection
	    );
	    this->m_pathDeform.mesh.attachPrelight (*pass);
	} else if (pass == this->m_pathDeform.pass) {
	    this->m_pathDeform.mesh.attach (*pass, !isFirstPass);
	}

	texcoord = this->getTexCoordPass ();

	if (writesToTarget) {
	    asInput = drawTo;
	    drawTo = prevDrawTo;
	} else {
	    drawTo = prevDrawTo;
	    this->pinpongFramebuffer (&drawTo, &asInput);
	    inTargetEffectSequence = false;
	    effectInput = nullptr;
	}
    }
}

bool CImage::shouldRenderFinalPass (bool isLastPass) const {
    if (!isLastPass || !this->getScene ().isVisible (*this)) {
	return false;
    }

    const auto& debug = this->getScene ().getContext ().getApp ().getContext ().settings.render.debug;
    return !(debug.noSolidFinal && this->getImage ().model->solidlayer);
}

bool CImage::configurePassTarget (
    Effects::CPass* pass, std::shared_ptr<const CFBO>& drawTo, const std::shared_ptr<const TextureProvider>& asInput,
    std::shared_ptr<const TextureProvider>& effectInput, bool& inTargetEffectSequence
) {
    if (!pass->getTarget ().has_value ()) {
	return false;
    }

    const std::string target = pass->getTarget ().value ();
    std::shared_ptr<const CFBO> resolved = pass->getFBOProvider ()->find (target);
    if (resolved == nullptr) {
	resolved = this->getScene ().find (target);
    }
    if (resolved == nullptr) {
	sLog.error (
	    "Pass target FBO '", target, "' could not be resolved for object ", pass->getRenderable ().getId (),
	    " shader=", pass->getPass ().shader
	);
	return false;
    }

    if (!inTargetEffectSequence) {
	effectInput = asInput;
	inTargetEffectSequence = true;
    }
    drawTo = resolved;
    return true;
}

void CImage::pinpongFramebuffer (std::shared_ptr<const CFBO>* drawTo, std::shared_ptr<const TextureProvider>* asInput) {
    std::shared_ptr<const CFBO> currentMainFBO = this->m_currentMainFBO;
    std::shared_ptr<const CFBO> currentSubFBO = this->m_currentSubFBO;

    if (drawTo != nullptr) {
	*drawTo = currentSubFBO;
    }
    if (asInput != nullptr) {
	*asInput = currentMainFBO;
    }

    this->m_currentMainFBO = currentSubFBO;
    this->m_currentSubFBO = currentMainFBO;
}

void CImage::render () {
    // passes that could not be built again are tried once more when what they are built from changes
    if (!this->m_initialized && (!this->m_rebuildFailed || this->currentSetupInputs () == this->m_setupInputs)) {
	return;
    }

    const auto& appContext = this->getScene ().getContext ().getApp ().getContext ();
    const auto visibility = this->getScene ().visibilityOverride (*this);

    if (this->isHiddenFromRender (visibility)) {
	return;
    }

    if (!this->refreshPasses ()) {
	return;
    }

    if (this->m_image.model->passthrough && !this->m_hasActiveEffectPass && !this->m_readByOtherLayer
	&& !this->m_hasPassthroughChildren && !this->m_image.renderable.ledSource->value->getBool ()) {
	return;
    }

    glColorMask (true, true, true, true);

    this->updateScreenSpacePosition ();
    this->updatePathDeform ();

    if (this->m_hasPuppetMesh) {
	this->updatePuppetSkinning ();

	if (this->puppetVirtualDepth ()) {
	    this->m_puppetShadowTime = -1.0f;
	    this->updatePuppetShadow ();
	}
    }

    if (this->m_blendMap.pass != nullptr) {
	this->m_blendMap.copyPass->render ();
	this->m_blendMap.pass->render ();
    }

#if !NDEBUG
    const std::string str = "Image " + this->getImage ().name + " (" + std::to_string (this->getId ()) + ", "
	+ this->getImage ().model->material->filename + ")";

    glPushDebugGroup (GL_DEBUG_SOURCE_APPLICATION, 0, -1, str.c_str ());
#endif

    this->drawPasses (appContext.settings.general.effectBounds);
    this->runEffectSwaps ();

#if !NDEBUG
    glPopDebugGroup ();
#endif
}

bool CImage::isHiddenFromRender (const std::optional<bool>& visibility) const {
    // a hidden layer another object reads through _rt_imageLayerComposite_<id> (xray's "bloody" twins) still
    // has to fill that FBO every frame, shouldRenderFinalPass() keeps it off the screen
    if (!visibility.value_or (this->getImage ().visible->value->getBool ())
	&& (visibility.has_value () || !this->m_isDependency)) {
	return true;
    }

    // live WE (Windows, 2026-11-18, probes/solid_zero_size.py) draws a solid layer with a zero axis in its size, or
    // none at all, as nothing; the canvas sized placeholder is only there so the layer can still feed other layers
    if (this->m_image.model->solidlayer && !this->m_image.shape && !this->m_isDependency && !this->m_readByOtherLayer
	&& (this->m_image.size.x == 0.0f || this->m_image.size.y == 0.0f)) {
	return true;
    }

    return false;
}

bool CImage::rebuildPasses () {
    this->releasePasses ();
    this->m_rebuildFailed = false;

    // a script or a user property can turn on an effect that does not work, that must not end the wallpaper
    try {
	this->setup ();
    } catch (const std::exception& e) {
	sLog.error ("Cannot draw image ", this->getImage ().name, " (", this->getId (), "): ", e.what ());
	this->releasePasses ();
	this->m_setupInputs = this->currentSetupInputs ();
	this->m_rebuildFailed = true;
    }

    return this->m_initialized;
}

bool CImage::refreshPasses () {
    if (this->currentSetupInputs () != this->m_setupInputs && !this->rebuildPasses ()) {
	return false;
    }

    // the last pass only goes to the screen if the layer was visible when the passes were set up,
    // layers a script shows later (hidden in scene.json) need that redone
    if (this->effectVisibilityChanged () || this->shouldRenderFinalPass (true) != this->m_passesDrawToScreen
	|| this->sharedBufferOutgrown ()) {
	this->rebuildActivePasses ();
    }

    // the lit pass may move into or out of the layer buffer
    return (this->m_directLitPass != nullptr) == this->litDrawsDirect () || this->rebuildPasses ();
}

void CImage::drawPasses (bool effectBounds) {
    // WE: a passthrough layer without copybackground clears its buffer to 0,0,0,0 instead of
    // drawing the scene behind it, so its effects start from a transparent image
    const Effects::CPass* skippedBasePass = this->m_image.model->passthrough
	    && !this->m_image.copyBackground->value->getBool () && !this->m_allPasses.empty ()
	? this->m_allPasses.front ()
	: nullptr;

    auto cur = this->m_passes.begin ();
    const auto end = this->m_passes.end ();
    const bool boundedEffects = effectBounds && !this->m_hasPuppetMesh && !this->m_hasPassthroughChildren
	&& (GLEW_VERSION_4_3 || GLEW_ARB_copy_image);
    bool previousBounded = false;

    for (; cur != end; ++cur) {
	// the scene keeps its own alpha, but a hidden dependency's last pass fills the _a buffer other layers
	// read and needs its alpha (2938612768's audio cover drawn through the background's blend effects)
	if (std::next (cur) == end && this->m_passesDrawToScreen) {
	    glColorMask (true, true, true, false);
	}

	bool drewBounded = false;

	if (*cur == skippedBasePass && (std::next (cur) != end || !this->m_passesDrawToScreen)) {
	    (*cur)->clearDestination ();
	} else if (*cur == this->m_puppetMeshPass && this->m_puppetClipTargetPass != nullptr) {
	    this->renderPuppetClipped (*cur);
	} else if (boundedEffects && this->renderBounded (*cur, previousBounded)) {
	    drewBounded = true;
	} else {
	    (*cur)->render ();
	}

	// only a bounded pass leaves the pair holding the same picture
	previousBounded = drewBounded;

	if (this->m_hasPassthroughChildren && *cur == this->m_allPasses.front () && std::next (cur) != end) {
	    this->renderPassthroughChildren ((*cur)->getDestination ());
	    // the children's final passes leave the scene's rgb only mask behind
	    glColorMask (true, true, true, true);
	}
    }

    // CParticle::render () never resets glColorMask, a disabled mask would leak into the next clear
    glColorMask (true, true, true, true);
}

void CImage::runEffectSwaps () {
    for (auto& swap : this->m_effectSwaps) {
	// a hidden effect's records, its swaps included, are skipped by WE's render loop
	if (swap.visible != nullptr && !swap.visible->getBool ()) {
	    continue;
	}

	if (swap.found != FBOProvider::generation ()) {
	    swap.found = FBOProvider::generation ();
	    swap.firstFbo = swap.provider->find (swap.first);
	    swap.secondFbo = swap.provider->find (swap.second);
	}

	if (swap.firstFbo != nullptr && swap.secondFbo != nullptr && swap.firstFbo != swap.secondFbo) {
	    swap.firstFbo->swapContents (*swap.secondFbo);
	}
    }
}

bool CImage::renderBounded (Effects::CPass* pass, const bool buffersEqual) {
    const auto& written = pass->getDestination ();
    const auto input = std::dynamic_pointer_cast<const CFBO> (pass->getInput ());

    if (written == nullptr || input == nullptr || written == input || this->m_mainFBO == nullptr
	|| this->m_subFBO == nullptr) {
	return false;
    }

    const bool pairWritten = (written == this->m_mainFBO && input == this->m_subFBO)
	|| (written == this->m_subFBO && input == this->m_mainFBO);

    if (!pairWritten || written->getRealWidth () != input->getRealWidth ()
	|| written->getRealHeight () != input->getRealHeight () || written->getFormat () != input->getFormat ()) {
	return false;
    }

    const auto width = static_cast<int> (written->getRealWidth ());
    const auto height = static_cast<int> (written->getRealHeight ());
    const auto regions = pass->effectRegions ({ width, height });

    if (this->getScene ().getContext ().getApp ().getContext ().settings.render.debug.passLog) {
	sLog.out (
	    "Effect bounds object=", this->getId (), " shader=", pass->getPass ().shader, " ",
	    regions != nullptr ? std::to_string (regions->size ()) + " rectangles" : std::string ("whole layer"),
	    " of ", width, "x", height
	);
    }

    if (regions == nullptr
	|| (regions->size () == 1 && regions->front ().width >= width && regions->front ().height >= height)) {
	return false;
    }

    if (!buffersEqual) {
	DrawStats::copyImage (
	    input->getTextureID (0), GL_TEXTURE_2D, 0, 0, 0, 0, written->getTextureID (0), GL_TEXTURE_2D, 0, 0, 0, 0,
	    width, height, 1
	);
    }

    // a mask without a single non-zero texel leaves the picture as it is
    if (regions->empty ()) {
	return true;
    }

    pass->render (regions);

    for (const auto& rect : *regions) {
	if (rect.width > 0 && rect.height > 0) {
	    DrawStats::copyImage (
		written->getTextureID (0), GL_TEXTURE_2D, 0, rect.x, rect.y, 0, input->getTextureID (0), GL_TEXTURE_2D,
		0, rect.x, rect.y, 0, rect.width, rect.height, 1
	    );
	}
    }

    return true;
}

const float& CImage::getBrightness () const { return this->m_image.brightness->value->getFloat (); }

const float& CImage::getUserAlpha () const { return this->getAlpha (); }

const float& CImage::getAlpha () const {
    // some scenes store out-of-range alpha (e.g. 222) - it feeds mix() in blend modes, so it must stay in 0..1
    m_alphaCache = glm::clamp (this->m_image.alpha->value->getFloat (), 0.0f, 1.0f);
    return m_alphaCache;
}

const glm::vec3& CImage::getColor () const {
    // a solid layer showing an image the user picked draws it untinted, its color only tints the plain
    // white fill (checked against WE with 3765586324's local file background, black and white color alike)
    const glm::vec3 color
	= this->showsUserTextureOnSolidLayer () ? glm::vec3 (1.0f) : this->m_image.color->value->getVec3 ();
    // the object's brightness only scales its color in HDR scene rendering
    m_colorCache = color * (this->getScene ().isHDR () ? this->m_image.brightness->value->getFloat () : 1.0f);
    return m_colorCache;
}

const std::string* CImage::userTextureValue () const {
    // WE crops the picture to cover the layer, whether the property comes from an "instanced" model's `instance`
    // or from the material of an ordinary image or puppet (probes/user_texture_cover.py, 3122339805's presets)
    if (this->m_image.model->material->passes.empty ()) {
	return nullptr;
    }

    // only the picture itself, a user's normal map or mask in another slot crops nothing (live WE)
    const auto& userTextures = this->m_image.model->material->passes.front ()->usertextures;
    const auto picture = userTextures.find (0);

    if (picture == userTextures.end ()) {
	return nullptr;
    }

    const auto& properties = this->getScene ().getScene ().project.properties;
    const auto it = properties.find (picture->second);

    if (it == properties.end ()) {
	return nullptr;
    }

    it->second->pin ();

    if (it->second->is<Data::Model::PropertyUserShortcut> () || it->second->getString ().empty ()) {
	return nullptr;
    }

    return &it->second->getString ();
}

bool CImage::showsUserTextureOnSolidLayer () const {
    return this->m_image.model->solidlayer && this->userTextureValue () != nullptr;
}

const glm::vec4& CImage::getColor4 () const {
    // "version" 2 materials take color and alpha together through g_Color4
    m_color4Cache = glm::vec4 (this->getColor (), this->getAlpha ());
    return m_color4Cache;
}

const glm::vec3& CImage::getCompositeColor () const { return this->m_image.color->value->getVec3 (); }

void CImage::fillMissingSize (glm::vec2& size) const {
    if ((size.x == 0.0f || size.y == 0.0f) && this->m_texture != nullptr) {
	size.x = static_cast<float> (this->m_texture->getRealWidth ());
	size.y = static_cast<float> (this->m_texture->getRealHeight ());
    } else if (
	(size.x == 0.0f || size.y == 0.0f) && this->getImage ().model->width.has_value ()
	&& this->getImage ().model->height.has_value ()
    ) {
	size.x = static_cast<float> (this->getImage ().model->width.value ());
	size.y = static_cast<float> (this->getImage ().model->height.value ());
    }
}

std::optional<glm::vec4> CImage::userTextureRect (const glm::vec2& bufferSize) const {
    const std::string* value = this->userTextureValue ();

    if (value == nullptr) {
	return std::nullopt;
    }

    const glm::vec2 layer = this->displaySizeFor (bufferSize);

    // the answer only changes with the pick, the layer's size and the image's size (a video or a media cover brings
    // its own later); a failed load is tried again now and then, not every frame
    auto& cache = this->m_coverCache;

    if (cache.settled && cache.value == *value && cache.layer == layer) {
	if (cache.texture != nullptr) {
	    if (cache.texture->getRealWidth () == cache.width && cache.texture->getRealHeight () == cache.height) {
		return cache.rect;
	    }
	} else if (std::chrono::steady_clock::now () < cache.retryAt) {
	    return std::nullopt;
	}
    }

    cache = {};
    cache.value = *value;
    cache.layer = layer;
    cache.settled = true;

    try {
	cache.texture = this->getContext ().resolveTexture (*value, this->getScene ().getScene ().project);
    } catch (const std::runtime_error&) {
	cache.retryAt = std::chrono::steady_clock::now () + std::chrono::seconds (2);
	return std::nullopt;
    }

    const auto& texture = cache.texture;

    // a video has no size before its first frame, the next frame asks again
    if (texture == nullptr || texture->getRealWidth () == 0 || texture->getRealHeight () == 0) {
	cache.settled = false;
	return std::nullopt;
    }

    cache.width = texture->getRealWidth ();
    cache.height = texture->getRealHeight ();

    if (layer.x <= 0.0f || layer.y <= 0.0f) {
	return std::nullopt;
    }

    // WE scales the image to cover the layer, keeping its aspect, the part that sticks out is cut off evenly
    const float textureAspect = static_cast<float> (cache.width) / static_cast<float> (cache.height);
    const float layerAspect = layer.x / layer.y;
    cache.rect = coverRect (textureAspect, layerAspect, uvScaleOf (*texture));

    return cache.rect;
}

glm::vec2 CImage::uvScaleOf (const TextureProvider& texture) {
    // image size over texture size whether or not the texture is animated (WE reads the header's sizes, the
    // gif frame size only goes into the layer size; WE puts the result at the quad's far corner). An
    // animated texture's atlas is wider than its header says, so its scale comes from the header alone
    if (texture.isAnimated ()) {
	if (const auto* animated = dynamic_cast<const CTexture*> (&texture); animated != nullptr) {
	    return animated->getHeaderUvScale ();
	}
    }

    // the header's size, a texture loaded one level down at render scale 2 keeps it
    const auto& storage = *texture.getResolution ();

    if (storage.x == static_cast<float> (texture.getRealWidth ())
	&& storage.y == static_cast<float> (texture.getRealHeight ())) {
	return { 1.0f, 1.0f };
    }

    return { static_cast<float> (texture.getRealWidth ()) / storage.x,
	     static_cast<float> (texture.getRealHeight ()) / storage.y };
}

glm::vec2 CImage::textureUvScale () const {
    const auto& texture = this->getTexture ();

    return texture == nullptr ? glm::vec2 (1.0f) : uvScaleOf (*texture);
}

// an animated texture only moves through its frames where the material turns SPRITESHEET on (WE uppercases the names
// of the material's combos); without it the layer's copy into an effect chain draws the whole image like
// any other texture (live WE, 1302449230: flagged animated, ten 64x64 frames of a 3840x2160 photo)
bool CImage::materialUsesSpriteSheet () const {
    return std::ranges::any_of (this->getImage ().model->material->passes, [] (const auto& pass) {
	return std::ranges::any_of (pass->combos, [] (const auto& combo) {
	    return combo.second != 0 && strcasecmp (combo.first.c_str (), "SPRITESHEET") == 0;
	});
    });
}

glm::vec2 CImage::resolveGeometrySize () const {
    glm::vec2 size = this->getSize ();

    this->fillMissingSize (size);

    if (this->getImage ().model->fullscreen) {
	size = { static_cast<float> (this->getScene ().getCanvasWidth ()),
		 static_cast<float> (this->getScene ().getCanvasHeight ()) };
    }

    return size;
}

glm::vec2 CImage::displaySizeFor (const glm::vec2& size) const {
    const glm::vec2 declared = this->getImage ().size;
    const auto& model = *this->getImage ().model;

    if (!model.fullscreen && !model.autosize && !model.puppet.has_value () && declared.x > 0.0f && declared.y > 0.0f) {
	return declared;
    }

    return size;
}

void CImage::updateScenePosition (const glm::vec2& size) {
    const glm::vec2 displaySize = this->displaySizeFor (size);
    const auto& model = *this->getImage ().model;

    this->m_displaySize = displaySize;

    // WE's quad is centered on the object, size truncated to int; m_pos is y down
    const glm::vec2 half = (model.fullscreen ? displaySize : glm::trunc (displaySize)) / 2.0f;
    this->m_pos = { -half.x, half.y, half.x, -half.y };
}

void CImage::uploadGeometryBuffers (const glm::vec2& size) {
    const QuadGeometry quad = this->quadGeometry (size);

    glBindBuffer (GL_ARRAY_BUFFER, this->m_sceneSpacePosition);
    glBufferData (GL_ARRAY_BUFFER, sizeof (quad.sceneSpacePosition), quad.sceneSpacePosition.data (), GL_DYNAMIC_DRAW);
    glBindBuffer (GL_ARRAY_BUFFER, this->m_copySpacePosition);
    glBufferData (GL_ARRAY_BUFFER, sizeof (quad.copySpacePosition), quad.copySpacePosition.data (), GL_DYNAMIC_DRAW);
    glBindBuffer (GL_ARRAY_BUFFER, this->m_texcoordCopy);
    glBufferData (GL_ARRAY_BUFFER, sizeof (quad.texcoordCopy), quad.texcoordCopy.data (), GL_DYNAMIC_DRAW);
    this->uploadSceneTexCoords (quad.cover);
    this->uploadShapePointMesh (size);

    this->m_modelViewProjectionCopy = this->getImage ().model->passthrough
	? this->m_modelViewProjectionScreen
	: DepthRange::toClip (glm::ortho<float> (0.0, size.x, 0.0, size.y));
    this->m_modelViewProjectionCopyInverse = glm::inverse (this->m_modelViewProjectionCopy);
    this->m_modelMatrix = DepthRange::toClip (glm::ortho<float> (0.0, size.x, 0.0, size.y));
    // WE's buffer ortho has near -1000 / far 1000, so the mesh keeps its z
    const glm::mat4 placement = glm::translate (glm::mat4 (1.0f), glm::vec3 (size / 2.0f, 0.0f));
    this->m_puppetPrelight.projection = this->getImage ().model->passthrough
	? this->m_modelViewProjectionCopy * glm::scale (placement, glm::vec3 (1.0f, -1.0f, 0.0f))
	: DepthRange::toClip (glm::ortho<float> (0.0, size.x, 0.0, size.y, -1000.0f, 1000.0f))
	    * glm::scale (placement, glm::vec3 (1.0f, -1.0f, 1.0f));
}

// a shape whose last effect pass sets point0..3 (the light shafts' perspective gizmo) swaps its square
// for the quad through those four points, positions (p - 0.5) * size, texcoords = p, triangles (0,1,2) (0,2,3)
void CImage::uploadShapePointMesh (const glm::vec2& size) {
    if (!this->getImage ().shape || this->getImage ().effects.empty ()) {
	return;
    }

    const auto& effect = this->getImage ().effects.back ();

    if (effect->passOverrides.empty ()) {
	return;
    }

    const auto& constants = effect->passOverrides.back ()->constants;
    glm::vec2 points[4];
    const char* names[4] = { "point0", "point1", "point2", "point3" };

    for (int i = 0; i < 4; i++) {
	const auto it = constants.find (names[i]);

	if (it == constants.end () || it->second == nullptr || it->second->value == nullptr) {
	    return;
	}

	points[i] = it->second->value->getVec2 ();
    }

    const int order[6] = { 0, 1, 2, 0, 2, 3 };
    GLfloat positions[18];
    GLfloat texcoords[12];

    for (int i = 0; i < 6; i++) {
	const glm::vec2& point = points[order[i]];
	positions[i * 3] = (point.x - 0.5f) * size.x;
	positions[i * 3 + 1] = (point.y - 0.5f) * size.y;
	positions[i * 3 + 2] = 0.0f;
	texcoords[i * 2] = point.x;
	texcoords[i * 2 + 1] = point.y;
    }

    glBindBuffer (GL_ARRAY_BUFFER, this->m_sceneSpacePosition);
    glBufferData (GL_ARRAY_BUFFER, sizeof (positions), positions, GL_DYNAMIC_DRAW);

    // the shape's only pass is its first pass and reads m_texcoordDirect, the final pass of a longer chain
    // m_texcoordFinal
    for (const GLuint buffer : { this->m_texcoordFinal, this->m_texcoordDirect }) {
	glBindBuffer (GL_ARRAY_BUFFER, buffer);
	glBufferData (GL_ARRAY_BUFFER, sizeof (texcoords), texcoords, GL_DYNAMIC_DRAW);
    }
}

void CImage::updateGeometryBuffers () {
    const glm::vec2 size = this->resolveGeometrySize ();
    this->m_size = size;
    this->updateScenePosition (size);

    // the crop follows the picked image and the layer's size, not only the quad
    const auto cover = this->userTextureRect (size);

    if (this->m_pos != this->m_lastUploadedPos || size != this->m_lastUploadedGeometrySize
	|| cover != this->m_lastUploadedCover) {
	if (this->m_hasPuppetMesh && cover != this->m_lastUploadedCover) {
	    this->uploadPuppetScaledTexCoords (size);
	}
	this->uploadGeometryBuffers (size);
	if (this->m_hasPuppetMesh) {
	    this->updatePuppetPositionBuffer (size);
	}
	this->m_lastUploadedPos = this->m_pos;
	this->m_lastUploadedGeometrySize = size;
    }
}

void CImage::updateScreenSpacePosition () {
    this->updateGeometryBuffers ();

    // WE multiplies the world matrix into the model stack, seen here from y down scene space
    const auto& scene = this->getScene ();
    const glm::mat4 flipY = glm::scale (glm::mat4 (1.0f), glm::vec3 (1.0f, -1.0f, 1.0f));
    const glm::mat4 toScene = flipY
	* glm::translate (glm::mat4 (1.0f),
			  glm::vec3 (
			      static_cast<float> (-scene.getWidth ()) / 2.0f,
			      static_cast<float> (-scene.getHeight ()) / 2.0f, 0.0f
			  ));
    const glm::mat4 objectModel = this->worldMatrix () * flipY;
    glm::mat4 rotModel = toScene * objectModel;

    glm::mat4 mvp = this->getViewProjection () * rotModel;
    std::optional<std::pair<glm::mat4, glm::mat4>> objectTransform;
    const bool fullscreen = this->getImage ().model->fullscreen;
    const auto& camera = scene.getCamera ();

    // WE draws fullscreen layers with an identity transform, camera movement and parallax don't reach them
    if (fullscreen) {
	rotModel = glm::mat4 (1.0f);
	mvp = camera.getFullscreenProjection ();
    } else if (camera.isPerspective ()) {
	const glm::mat4 viewProjection = this->getImage ().perspective->value->getBool ()
	    ? camera.getPerspectiveLayerViewProjection ()
	    : scene.getWorldViewProjection ();

	mvp = viewProjection * objectModel;
	objectTransform.emplace (objectModel, viewProjection);
    }

    // CScene::renderFrame already folds in disableparallax. Ortho scenes only, outside the rotation
    if (scene.getScene ().camera.parallax.enabled->value->getBool () && !fullscreen && !camera.isPerspective ()) {
	glm::vec2 offset = scene.getParallaxOffset (this->getImage ());

	// a texture that isn't UV-clamped repeats, sliding it further is harmless; scene.json "clampuvs" overrides the
	// texture's flag
	const bool textureTiles = !this->getImage ().clampUVs && this->getTexture () != nullptr
	    && (this->getTexture ()->getFlags () & TextureFlags_ClampUVs) == 0;

	if (scene.getContext ().getApp ().getContext ().settings.mouse.clampParallaxToImageSize && !textureTiles) {
	    glm::vec2 low (std::numeric_limits<float>::max ());
	    glm::vec2 high (std::numeric_limits<float>::lowest ());

	    for (const glm::vec2 corner :
		 { glm::vec2 (this->m_pos.x, this->m_pos.y), glm::vec2 (this->m_pos.x, this->m_pos.w),
		   glm::vec2 (this->m_pos.z, this->m_pos.y), glm::vec2 (this->m_pos.z, this->m_pos.w) }) {
		const glm::vec2 point (rotModel * glm::vec4 (corner, 0.0f, 1.0f));
		low = glm::min (low, point);
		high = glm::max (high, point);
	    }

	    const glm::vec4 visible = scene.getVisibleCanvasRegion ();
	    offset.x = clampParallaxAxis (offset.x, low.x, high.x, visible.x, visible.y);
	    offset.y = clampParallaxAxis (offset.y, low.y, high.y, visible.z, visible.w);
	}

	rotModel = glm::translate (glm::mat4 (1.0f), { offset.x, offset.y, 0.0f }) * rotModel;
	mvp = this->getViewProjection () * rotModel;
    }

    this->updateLightingTransform (rotModel, objectTransform, mvp);

    // only the inverse is expensive; skip it when mvp didn't actually change
    if (mvp != this->m_modelViewProjectionScreen) {
	this->m_modelViewProjectionScreenInverse = glm::inverse (mvp);
    }
    this->m_modelViewProjectionScreen = mvp;
    this->m_layerModelMatrix = this->getScene ().objectWorldMatrix (this->getImage ());
    // buffer space (0..size, y = size at m_pos.y like the copy quad) onto the layer's scene quad, then the screen
    const glm::vec2 bufferSize = this->m_size;
    if (bufferSize.x > 0.0f && bufferSize.y > 0.0f) {
	glm::mat4 bufferToScene (1.0f);
	bufferToScene[0][0] = (this->m_pos.z - this->m_pos.x) / bufferSize.x;
	bufferToScene[1][1] = (this->m_pos.y - this->m_pos.w) / bufferSize.y;
	bufferToScene[3][0] = this->m_pos.x;
	bufferToScene[3][1] = this->m_pos.w;
	this->m_effectModelViewProjectionCopy = mvp * bufferToScene;
	// later passes draw WE's unit quad (-1..1), WE scales it by half the layer size first
	glm::mat4 unitToBuffer (1.0f);
	unitToBuffer[0][0] = bufferSize.x * 0.5f;
	unitToBuffer[1][1] = bufferSize.y * 0.5f;
	unitToBuffer[3][0] = bufferSize.x * 0.5f;
	unitToBuffer[3][1] = bufferSize.y * 0.5f;
	this->m_effectModelViewProjectionPass = this->m_effectModelViewProjectionCopy * unitToBuffer;
    }
    this->updateEffectTextureProjection ();
    if (this->getImage ().model->passthrough) {
	this->m_modelViewProjectionCopy = this->m_modelViewProjectionScreen;
	this->m_modelViewProjectionCopyInverse = this->m_modelViewProjectionScreenInverse;
    }
}

glm::mat4 CImage::getViewProjection () const {
    const auto& camera = this->getScene ().getCamera ();

    // "perspective" layers get their own camera in 2D scenes
    if (camera.isOrthogonal () && this->getImage ().perspective->value->getBool ()) {
	return camera.getPerspectiveLayerViewProjection ();
    }

    return camera.getProjection () * camera.getLookAt ();
}

void CImage::updateLightingTransform (
    const glm::mat4& sceneTransform, const std::optional<std::pair<glm::mat4, glm::mat4>>& objectTransform,
    const glm::mat4& screen
) {
    const auto width = static_cast<float> (this->getScene ().getWidth ());
    const auto height = static_cast<float> (this->getScene ().getHeight ());
    const glm::mat4 toWorld = glm::scale (
	glm::translate (glm::mat4 (1.0f), glm::vec3 (width / 2.0f, height / 2.0f, 0.0f)), glm::vec3 (1.0f, -1.0f, 1.0f)
    );
    const glm::mat3 flip = glm::mat3 (glm::scale (glm::mat4 (1.0f), glm::vec3 (1.0f, -1.0f, 1.0f)));

    // WE's normal matrix: model rows at unit length
    const auto inverseLength = [] (const float squared) {
	const auto estimate = std::bit_cast<float> (0x5F375A86u - (std::bit_cast<uint32_t> (squared) >> 1));
	return (1.5f - squared * 0.5f * estimate * estimate) * estimate;
    };
    const glm::mat3 normal
	= objectTransform.has_value () ? glm::mat3 (this->worldMatrix ()) : flip * glm::mat3 (sceneTransform) * flip;

    if (objectTransform.has_value ()) {
	this->m_lightingSceneModel = objectTransform->first;
	this->m_lightingViewProjection = objectTransform->second;
    } else {
	this->m_lightingSceneModel = toWorld * sceneTransform;
	this->m_lightingViewProjection = this->getViewProjection () * glm::inverse (toWorld);
    }

    if (this->getImage ().model->fullscreen) {
	this->m_lightingViewProjection = screen * glm::inverse (this->m_lightingSceneModel);
    }

    for (int axis = 0; axis < 3; axis++) {
	this->m_lightingNormal[axis] = normal[axis] * inverseLength (glm::dot (normal[axis], normal[axis]));
    }

    // the first pass draws into the layer's own buffer, (0, 0) there is the image's top left corner in the scene
    if (this->getImage ().model->passthrough) {
	this->m_lightingCopyModel = this->m_lightingSceneModel;
	return;
    }

    const glm::vec2 size = glm::max (this->getSize (), glm::vec2 (1.0f));
    const glm::mat4 copyToScene = glm::scale (
	glm::translate (glm::mat4 (1.0f), glm::vec3 (this->m_pos.x, this->m_pos.w, 0.0f)),
	glm::vec3 ((this->m_pos.z - this->m_pos.x) / size.x, (this->m_pos.y - this->m_pos.w) / size.y, 1.0f)
    );

    this->m_lightingCopyModel = this->m_lightingSceneModel * copyToScene;

    // prelighting vertices are the puppet's own, moved by half the texture into the buffer
    const glm::mat4 modelToCopy
	= glm::scale (glm::translate (glm::mat4 (1.0f), glm::vec3 (size / 2.0f, 0.0f)), glm::vec3 (1.0f, -1.0f, 1.0f));

    this->m_puppetPrelight.model = this->m_lightingCopyModel * modelToCopy;

    for (int axis = 0; axis < 3; axis++) {
	const glm::vec3 column (this->m_puppetPrelight.model[axis]);
	this->m_puppetPrelight.normal[axis] = column * inverseLength (glm::dot (column, column));
    }
}

void CImage::updateEffectTextureProjection () {
    // the final quad puts texcoord (0, 0) at (m_pos.x, m_pos.w), which is the layer's local (-1, +1) corner;
    // the scene FBO is y-flipped against the screen the pointer position is measured on, hence the flip
    const glm::vec3 center ((this->m_pos.x + this->m_pos.z) / 2.0f, (this->m_pos.y + this->m_pos.w) / 2.0f, 0.0f);
    const glm::vec3 halfSize ((this->m_pos.z - this->m_pos.x) / 2.0f, (this->m_pos.w - this->m_pos.y) / 2.0f, 1.0f);
    const glm::mat4 projection = glm::scale (glm::mat4 (1.0f), glm::vec3 (1.0f, -1.0f, 1.0f))
	* this->m_modelViewProjectionScreen * glm::scale (glm::translate (glm::mat4 (1.0f), center), halfSize);

    if (projection == this->m_effectTextureProjection) {
	return;
    }

    this->m_effectTextureProjection = projection;
    // a zero-sized layer has no inverse, keep the last usable one instead of feeding NaNs to the shader
    if (halfSize.x != 0.0f && halfSize.y != 0.0f) {
	this->m_effectTextureProjectionInverse = glm::inverse (projection);
    }

    const glm::vec2 size = this->getSize ();
    this->m_objectSpaceProjectionInverse = glm::scale (glm::mat4 (1.0f), glm::vec3 (size.x / 2.0f, size.y / 2.0f, 1.0f))
	* this->m_effectTextureProjectionInverse;
}

const Image& CImage::getImage () const { return this->m_image; }

void CImage::markAsDependency () { this->m_isDependency = true; }

void CImage::markAsEmitterSource () {
    if (std::exchange (this->m_emitterImageSource, true)) {
	return;
    }

    this->m_isDependency = true;

    if (this->m_initialized) {
	this->rebuildPasses ();
    }
}

void CImage::takePassthroughChild () {
    if (this->m_image.model->passthrough && !std::exchange (this->m_hasPassthroughChildren, true)) {
	this->rebuildPasses ();
    }
}

bool CImage::copiesForReaders () const {
    return this->m_readByOtherLayer || this->m_image.renderable.ledSource->value->getBool ();
}

glm::vec2 CImage::getSize () const {
    if (this->m_texture == nullptr) {
	return this->getImage ().size;
    }

    // compose layers sample the whole scene, but effect masks map over the layer's own size
    if (this->getImage ().model->passthrough && this->getImage ().size.x > 0.0f && this->getImage ().size.y > 0.0f) {
	return this->getImage ().size;
    }

    // solid layers use a stock white texture, the real footprint is declared by the scene
    if (this->getImage ().model->solidlayer && this->getImage ().size.x > 0.0f && this->getImage ().size.y > 0.0f) {
	return this->getImage ().size;
    }

    return { this->m_texture->getRealWidth (), this->m_texture->getRealHeight () };
}

GLuint CImage::getSceneSpacePosition () const { return this->m_sceneSpacePosition; }

GLuint CImage::getCopySpacePosition () const { return this->m_copySpacePosition; }

GLuint CImage::getPassSpacePosition () const { return this->m_passSpacePosition; }

GLuint CImage::getTexCoordCopy () const { return this->m_texcoordCopy; }

GLuint CImage::getTexCoordPass () const { return this->m_texcoordPass; }

// texcoords 0.15 texel in from every edge, on the plain draw unless
// fullscreen/nopadding/passthrough/solidlayer and the last effect pass unless fullscreen/passthrough/solidlayer. Texel
// = the texture's storage size, else the object's size
void CImage::uploadSceneTexCoords (const glm::vec4& copy) {
    const auto& model = *this->getImage ().model;
    const auto texture = this->getTexture ();
    const glm::vec2 texel = texture != nullptr ? glm::vec2 (texture->getResolution ()->x, texture->getResolution ()->y)
					       : glm::trunc (this->getSize ());
    const glm::vec2 inset = 0.15000001f / glm::max (texel, glm::vec2 (1.0f));
    const bool excluded = model.fullscreen || model.passthrough || model.solidlayer;

    const auto upload = [&inset] (GLuint& buffer, glm::vec4 rect, const bool apply) {
	if (apply) {
	    rect += glm::vec4 (inset, -inset);
	}

	const GLfloat texcoords[]
	    = { rect.x, rect.w, rect.x, rect.y, rect.z, rect.w, rect.z, rect.w, rect.x, rect.y, rect.z, rect.y };

	if (buffer == GL_NONE) {
	    glGenBuffers (1, &buffer);
	}

	glBindBuffer (GL_ARRAY_BUFFER, buffer);
	glBufferData (GL_ARRAY_BUFFER, sizeof (texcoords), texcoords, GL_DYNAMIC_DRAW);
    };

    upload (this->m_texcoordDirect, copy, !excluded && !model.nopadding);
    upload (this->m_texcoordFinal, { 0.0f, 0.0f, 1.0f, 1.0f }, !excluded);
}
