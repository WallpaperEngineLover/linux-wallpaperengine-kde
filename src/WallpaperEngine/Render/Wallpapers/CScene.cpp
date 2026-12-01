#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"
#include "WallpaperEngine/Debugging/Profiling.h"
#include "WallpaperEngine/Render/DepthRange.h"
#include "WallpaperEngine/Render/DrawStats.h"
#include "WallpaperEngine/Render/MissingTexture.h"
#include "WallpaperEngine/Render/Objects/CCamera.h"
#include "WallpaperEngine/Render/Objects/CImage.h"
#include "WallpaperEngine/Render/Objects/CLight.h"
#include "WallpaperEngine/Render/Objects/CMesh.h"
#include "WallpaperEngine/Render/Objects/CParticle.h"
#include "WallpaperEngine/Render/Objects/CSound.h"
#include "WallpaperEngine/Render/Objects/CText.h"
#include "WallpaperEngine/Render/Objects/PuppetIK.h"
#include "WallpaperEngine/Render/Objects/PuppetMeshFile.h"

#include "WallpaperEngine/Render/TextureNames.h"
#include "WallpaperEngine/Render/WallpaperState.h"

#include "CScene.h"
#include "MouseMapping.h"
#include "WallpaperEngine/Led/LedHub.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/LedFrameGrabber.h"
#include "WallpaperEngine/Scripting/Adapters/ScriptableObjectAdapter.h"
#include "WallpaperEngine/Scripting/SceneSettings.h"
#include "WallpaperEngine/Scripting/ScriptableObject.h"
#include "WallpaperEngine/VideoPlayback/MPV/GLPlayer.h"

#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Data/Parsers/MaterialParser.h"
#include "WallpaperEngine/Data/Parsers/ObjectParser.h"
#include "WallpaperEngine/Render/Shaders/GLSLContext.h"
#include "WallpaperEngine/Render/Shaders/Shader.h"

#include "WallpaperEngine/Data/Utils/FloatCompare.h"
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <limits>
#include <ranges>
#include <regex>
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

ScriptEngine& CScene::getScriptEngine () const { return *this->m_scriptEngine; }
Camera& CScene::getCamera () const { return *this->m_camera; }

namespace {
// with LWE_FRAME_STATS set, any single step of a scene frame slower than this is logged by name, LWE_FRAME_STALL_MS
// changes it (0 logs every step)
double stallThresholdMs () {
    const char* value = std::getenv ("LWE_FRAME_STALL_MS");
    char* end = nullptr;
    const double ms = value ? std::strtod (value, &end) : 0.0;

    return end != value && ms >= 0.0 ? ms : 15.0;
}

template <typename Step> void timeStep (const std::string& label, Step&& step) {
    LWE_ZONE_NAMED (label);
    static const bool enabled = std::getenv ("LWE_FRAME_STATS") != nullptr;
    static const double threshold = stallThresholdMs ();

    if (!enabled) {
	step ();
	return;
    }

    GLuint queries[2];
    glGenQueries (2, queries);
    glFinish ();
    const auto start = std::chrono::steady_clock::now ();
    glQueryCounter (queries[0], GL_TIMESTAMP);
    step ();
    glQueryCounter (queries[1], GL_TIMESTAMP);
    glFinish ();
    const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now () - start).count ();
    GLuint64 gpuStart = 0, gpuEnd = 0;
    glGetQueryObjectui64v (queries[0], GL_QUERY_RESULT, &gpuStart);
    glGetQueryObjectui64v (queries[1], GL_QUERY_RESULT, &gpuEnd);
    glDeleteQueries (2, queries);

    if (ms >= threshold) {
	sLog.out ("FRAME-STALL ", label, ": ", ms, "ms (gpu ", static_cast<double> ((gpuEnd - gpuStart)) / 1e6, "ms)");
    }
}
}

int CScene::reductionScale (
    const int resolution, const float outputWidth, const float outputHeight, const bool orthographic,
    const int fixedWidth, const int fixedHeight
) {
    if (resolution <= 0) {
	return 1;
    }

    // quarter always, half by the output's area for a 3D scene and by the scene's for an orthographic one (an "auto"
    // scene has no fixed size, so half never reduces it)
    if (resolution >= 2) {
	return 2;
    }

    const float outputArea = outputHeight * outputWidth;

    if (orthographic) {
	const auto sceneArea
	    = static_cast<int32_t> (static_cast<uint32_t> (fixedWidth) * static_cast<uint32_t> (fixedHeight));

	return static_cast<float> (sceneArea) > outputArea * 3.9000001f ? 2 : 1;
    }

    return outputArea < 1969920.0f ? 2 : 1;
}

void CScene::renderFrame (const glm::ivec4& viewport) {
    // WE draws its scenes with a reversed float depth buffer, so does this where the driver can map clip z to 0..1
    const DepthRange::Scope depthRange;

    timeStep ("renderFrame total", [&] { this->renderFrameSteps (viewport); });
}

void CScene::renderFrameSteps (const glm::ivec4& viewport) {
    // --ssaa only scales the buffers, cursor/visible region/scripts stay in output pixels
    this->m_outputSize = glm::ivec2 (viewport.z, viewport.w) * this->getSupersampling ();
    this->m_texelSize = 1.0f / glm::max (glm::vec2 (this->m_outputSize), glm::vec2 (2.0f));
    this->m_texelSizeHalf = 0.5f * this->m_texelSize;
    this->resizeOutputBuffers (this->m_outputSize);
    // wallpaper64.exe sub_14017FA70 counts every frame (scene render object +340, zeroed by sub_14017C6D0) before
    // anything is simulated, boids pick their sample block with it
    this->m_realClock.update (g_RealTime, 0.25f);

    this->m_frameCounter++;
    VideoPlayback::MPV::GLPlayer::advanceFrame ();
    timeStep ("updateMouse", [&] { this->updateMouse (this->cursorViewport ()); });

    // WE: init () while loading, then the static camera (sub_140186C90), then the first update
    this->getScriptEngine ().initializePending ();
    this->loadStaticCamera ();

    // WE updates every object before cursor events and scripts (sub_1401891A0 from sub_14017FA70), so scripts read
    // and change this frame's puppet bones and the render draws what they left
    for (const auto& cur : this->m_objectsByRenderOrder) {
	if (cur->is<Objects::CImage> ()) {
	    cur->as<Objects::CImage> ()->updatePuppetPose ();
	    cur->as<Objects::CImage> ()->updateTextureAnimation (
		WallpaperEngine::Render::Wallpapers::CScene::getDeltaTime ()
	    );
	} else if (cur->is<Objects::CMesh> ()) {
	    cur->as<Objects::CMesh> ()->updateAnimation ();
	} else if (cur->is<Objects::CParticle> ()) {
	    const bool timed = Render::DrawStats::collecting ();
	    const auto simulationStart
		= timed ? std::chrono::steady_clock::now () : std::chrono::steady_clock::time_point {};

	    cur->as<Objects::CParticle> ()->simulate ();

	    if (timed) {
		cur->as<Objects::CParticle> ()->noteStats (
		    std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now () - simulationStart)
			.count ()
		);
	    }
	} else if (cur->is<Objects::CSound> ()) {
	    cur->as<Objects::CSound> ()->update (WallpaperEngine::Render::Wallpapers::CScene::getDeltaTime ());
	}
    }

    // after the tick, so a layer a script moves this frame (e.g. onto input.cursorWorldPosition) is hit tested where it
    // is now
    timeStep ("script tick", [&] {
	const bool timed = Render::DrawStats::collecting ();
	const auto scriptStart = timed ? std::chrono::steady_clock::now () : std::chrono::steady_clock::time_point {};

	this->getScriptEngine ().tick ();

	if (timed) {
	    Render::DrawStats::scriptTime (
		static_cast<uint64_t> (std::chrono::duration_cast<std::chrono::nanoseconds> (
					   std::chrono::steady_clock::now () - scriptStart
		)
					   .count ())
	    );
	}
    });
    // WE runs the object updates first, then the camera, then the parallax camera
    this->updateCamera ();
    this->updateParallax ();
    timeStep ("cursor events", [&] { this->dispatchCursorEvents (); });
    // sub_14018B390: layers the scripts destroyed go before drawing
    this->destroyPendingLayers ();
    this->updateLights ();
    this->updateLightingV1 ();
    timeStep ("shadows", [&] { this->m_shadowMapping->render (this->m_shadowEntries); });

    for (const auto& cur : this->m_objectsByRenderOrder) {
	if (!cur->is<Objects::CImage> ()) {
	    continue;
	}

	const Objects::CImage* image = cur->as<Objects::CImage> ();

#if !NDEBUG
	const std::string message = "Updating texture " + image->getImage ().model->filename;

	glPushDebugGroup (GL_DEBUG_SOURCE_APPLICATION, 0, -1, message.c_str ());
#endif

	timeStep ("updateTextures " + image->getObject ().name, [&] { image->updateTextures (); });

#if !NDEBUG
	glPopDebugGroup ();
#endif
    }

    glBindVertexArray (this->m_vaoBuffer);
    this->renderReflection ();
    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_sceneFBO->getFramebuffer ());
    glViewport (
	0, 0, static_cast<GLsizei> (this->m_sceneFBO->getRealWidth ()),
	static_cast<GLsizei> (this->m_sceneFBO->getRealHeight ())
    );

    // sub_140183550: the objects draw into _rt_FullFrameBufferMultiSampled, which resolves into the scene buffer
    // once they are done
    this->m_msaaActive = this->m_msaaSamples > 1 && this->prepareMultisample ();

    if (this->m_msaaActive) {
	DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_msaaFramebuffer);
    }

    // passes leave their depthwrite and color mask behind and glClear skips masked channels; composites write rgb only,
    // so alpha would never reset and fullscreen layers would vanish
    glDepthMask (GL_TRUE);
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const glm::vec3 clearColor = this->getScene ().colors.clear->value->getVec3 ();
    glClearColor (clearColor.r, clearColor.g, clearColor.b, 1.0f);
    glClear (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    this->paintLetterbox ();

    // transparentsorting only does something in 3D scenes (render flags & 0x1008 == 0x1000, sub_14018AAC0): the rest
    // goes first in list order, then the transparent objects back to front
    if (this->getCamera ().isPerspective () && this->getScene ().transparentSorting->value->getBool ()) {
	std::vector<CObject*> transparent;

	for (auto* cur : std::vector (this->m_objectsByRenderOrder)) {
	    if (this->isTransparentSorted (*cur)) {
		transparent.push_back (cur);
	    } else {
		this->renderSceneObject (cur);
	    }
	}

	for (auto* cur : this->sortedByDepth (std::move (transparent))) {
	    this->renderSceneObject (cur);
	}
    } else {
	for (const auto& cur : this->m_objectsByRenderOrder) {
	    this->renderSceneObject (cur);
	}
    }

    this->m_volumetrics->composite ();

    if (this->m_msaaActive) {
	this->resolveMultisample ();
	this->m_msaaActive = false;
	DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_sceneFBO->getFramebuffer ());
    }

    this->updateMipMappedFrameBuffer ();

    // after every object (sub_14017FA70)
    timeStep ("post processing", [&] { this->renderPostProcessing (); });
    this->feedLeds ();
}

void CScene::feedLeds () {
    auto& output = Led::sharedOutput ();

    if (!this->acceptsLedFeed (this->getContext ().getApp ().getContext ().settings.leds.scene)) {
	return;
    }

    using namespace std::chrono_literals;
    const auto now = std::chrono::steady_clock::now ();

    // wallpaper64.exe asks for a frame every 1/30 s
    if (now < this->m_ledNext) {
	return;
    }

    this->m_ledNext = now + 33ms;

    std::shared_ptr<const CFBO> source = this->m_sceneFBO;

    for (const auto& object : this->getScene ().objects) {
	const bool led = object->is<Image> ()
	    ? object->as<Image> ()->renderable.ledSource->value->getBool ()
	    : object->is<Text> () && object->as<Text> ()->renderable.ledSource->value->getBool ();

	if (!led) {
	    continue;
	}

	if (auto layer = this->find ("_rt_imageLayerComposite_" + std::to_string (object->id) + "_a");
	    layer != nullptr) {
	    source = std::move (layer);
	    break;
	}
    }

    if (this->m_ledGrabber == nullptr) {
	this->m_ledGrabber = std::make_unique<LedFrameGrabber> ();
    }

    if (this->m_ledGrabber->grab (
	    source->getTextureID (0), static_cast<int> (source->getRealWidth ()),
	    static_cast<int> (source->getRealHeight ()), this->m_ledFrame
	)) {
	output.submit (this->m_ledFrame);
    }
}

void CScene::paintLetterbox () const {
    // the bars a fit/center/free alignment leaves are part of WE's scene buffer (sub_140183A70 widens the projection
    // over them) and only get the clear color, whatever is drawn there shows (text screen anchors move into them).
    // --corner-color (with the border clamp) takes the clear color's place there, right after the clear
    if (this->getState ().getClampingMode () != TextureFlags_ClampUVsBorder || this->m_camera->isPerspective ()) {
	return;
    }

    glm::vec4 margins = this->getVisibleMargins ();

    if (margins.x >= 0.0f && margins.y >= 0.0f && margins.z >= 0.0f && margins.w >= 0.0f) {
	return;
    }

    // alignmentfliph mirrors the projection, the left bar ends up on the right
    if (this->isFlippedHorizontally ()) {
	std::swap (margins.x, margins.y);
    }

    const auto width = static_cast<float> (this->getCanvasWidth ());
    const auto height = static_cast<float> (this->getCanvasHeight ());
    const float visibleWidth = width - margins.x - margins.y;
    const float visibleHeight = height - margins.z - margins.w;
    const auto bufferWidth = static_cast<float> (this->m_sceneFBO->getRealWidth ());
    const auto bufferHeight = static_cast<float> (this->m_sceneFBO->getRealHeight ());
    // scene units to buffer pixels, the buffer's rows run from the bottom of the scene up
    const auto columnOf = [&] (const float x) {
	return static_cast<GLint> (std::lround ((x - margins.x) / visibleWidth * bufferWidth));
    };
    const auto rowOf = [&] (const float y) {
	return static_cast<GLint> (std::lround ((y - margins.z) / visibleHeight * bufferHeight));
    };
    const GLint left = std::clamp (columnOf (0.0f), 0, static_cast<GLint> (bufferWidth));
    const GLint right = std::clamp (columnOf (width), 0, static_cast<GLint> (bufferWidth));
    const GLint bottom = std::clamp (rowOf (0.0f), 0, static_cast<GLint> (bufferHeight));
    const GLint top = std::clamp (rowOf (height), 0, static_cast<GLint> (bufferHeight));
    const glm::vec4& color = this->getCornerColor ();

    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->getSceneDrawFramebuffer ());
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor (color.r, color.g, color.b, color.a);
    glEnable (GL_SCISSOR_TEST);

    const auto fill = [] (const GLint x, const GLint y, const GLint w, const GLint h) {
	if (w > 0 && h > 0) {
	    glScissor (x, y, w, h);
	    glClear (GL_COLOR_BUFFER_BIT);
	}
    };

    fill (0, 0, left, static_cast<GLint> (bufferHeight));
    fill (right, 0, static_cast<GLint> (bufferWidth) - right, static_cast<GLint> (bufferHeight));
    fill (left, 0, right - left, bottom);
    fill (left, top, right - left, static_cast<GLint> (bufferHeight) - top);

    glDisable (GL_SCISSOR_TEST);
}

bool CScene::isShadowCasterVisible (const CObject& object) const {
    // the object's visible check (vtable +104) and flag 2 (under a passthrough layer), like renderSceneObject
    const auto visibility = this->getContext ().getApp ().getContext ().resolveObjectVisibility (
	object.getId (), object.getObject ().name
    );

    if (visibility.has_value () && !visibility.value ()) {
	return false;
    }

    if (this->isHiddenByAncestor (object) || this->isDrawnByPassthroughLayer (object)) {
	return false;
    }

    if (!object.is<Objects::CMesh> ()) {
	return true;
    }

    // casters have object flags 0xC00: "castshadow" (0x800) and a normal or alphatocoverage material (0x400)
    const auto& mesh = object.as<Objects::CMesh> ()->getMesh ();
    return mesh.groupVisible->value->getBool () && mesh.castShadow->value->getBool ();
}

void CScene::renderSceneObject (CObject* cur) {
    const auto& debug = this->getContext ().getApp ().getContext ().settings.render.debug;
    if (debug.objectFilter.has_value () && cur->getId () != debug.objectFilter.value ()) {
	return;
    }
    if (std::ranges::find (debug.skipObjects, cur->getId ()) != debug.skipObjects.end ()) {
	return;
    }

    const auto visibility
	= this->getContext ().getApp ().getContext ().resolveObjectVisibility (cur->getId (), cur->getObject ().name);
    if (visibility.has_value () && !visibility.value ()) {
	return;
    }

    if (this->isHiddenByAncestor (*cur)) {
	return;
    }

    // a passthrough layer above it draws it into its own buffer (object flag 2, skipped by sub_14018AAC0)
    if (this->isDrawnByPassthroughLayer (*cur)) {
	return;
    }

    // lights draw their volumes into the light buffer, which goes onto the scene before the next other object
    if (cur->is<Objects::CLight> ()) {
	this->renderLightVolume (*cur->as<Objects::CLight> (), this->getWorldViewProjection ());
	return;
    }

    this->m_volumetrics->composite ();

    timeStep ("render " + cur->getObject ().name, [&] { cur->render (); });
}

namespace {
// sub_1400D2C60 with flag 0x10: max (1, min (log2 (np2 (w) / 2), log2 (np2 (h) / 2)) - 2) levels, np2 = the next power
// of two, 8 for a 1920x1058 buffer
uint32_t mipMappedLevels (const uint32_t width, const uint32_t height) {
    const auto halfPowerOfTwo
	= [] (const uint32_t value) { return std::bit_width (std::bit_ceil (std::max (value, 2u)) >> 1) - 1; };

    return static_cast<uint32_t> (
	std::max (1, static_cast<int> (std::min (halfPowerOfTwo (width), halfPowerOfTwo (height))) - 2)
    );
}
}

void CScene::followOutputSize (const std::shared_ptr<CFBO>& fbo, const float divisor) {
    if (fbo == nullptr) {
	return;
    }

    const auto& buffer = this->m_outputSizedBuffers.emplace_back (OutputSizedBuffer { .fbo = fbo, .divisor = divisor });

    if (this->m_outputBufferSize.x > 0) {
	const auto size = buffer.sizeFor (this->m_outputBufferSize);
	fbo->resize (size.x, size.y);
    }
}

void CScene::followOutputSize (const std::shared_ptr<CFBO>& fbo, const FBO& base) {
    if (fbo == nullptr) {
	return;
    }

    const auto& buffer
	= this->m_outputSizedBuffers.emplace_back (OutputSizedBuffer { .fbo = fbo, .divisor = 1.0f, .base = &base });

    if (this->m_outputBufferSize.x > 0) {
	const auto size = buffer.sizeFor (this->m_outputBufferSize);
	fbo->resize (size.x, size.y);
    }
}

glm::uvec2 CScene::OutputSizedBuffer::sizeFor (const glm::ivec2 output) const {
    if (this->base != nullptr) {
	return this->base->bufferSize (output);
    }

    return { std::max (static_cast<uint32_t> (static_cast<float> (output.x) / this->divisor), 2u),
	     std::max (static_cast<uint32_t> (static_cast<float> (output.y) / this->divisor), 2u) };
}

void CScene::resizeOutputBuffers (const glm::ivec2 size) {
    if (size == this->m_outputBufferSize || size.x <= 0 || size.y <= 0) {
	return;
    }

    const bool resized = this->m_outputBufferSize != glm::ivec2 (0);
    this->m_outputBufferSize = size;
    std::erase_if (this->m_outputSizedBuffers, [] (const auto& buffer) { return buffer.fbo.expired (); });

    for (const auto& buffer : this->m_outputSizedBuffers) {
	const auto bufferSize = buffer.sizeFor (size);
	buffer.fbo.lock ()->resize (bufferSize.x, bufferSize.y);
    }

    if (this->_rt_MipMappedFrameBuffer != nullptr) {
	const auto width = static_cast<uint32_t> (size.x);
	const auto height = static_cast<uint32_t> (size.y);
	this->find ("_rt_MipMappedFrameBuffer")->resize (width, height, mipMappedLevels (width, height));
    }

    if (resized) {
	this->getScriptEngine ().notifyResizeScreen (glm::vec2 (size / this->getSupersampling ()));
    }
}

std::shared_ptr<const CFBO> CScene::requireMipMappedFrameBuffer () {
    if (this->_rt_MipMappedFrameBuffer != nullptr) {
	return this->_rt_MipMappedFrameBuffer;
    }

    const uint32_t width = this->m_sceneFBO->getRealWidth ();
    const uint32_t height = this->m_sceneFBO->getRealHeight ();

    this->_rt_MipMappedFrameBuffer = this->create (
	"_rt_MipMappedFrameBuffer", this->m_sceneFBO->getFormat (), TextureFlags_ClampUVs, 1.0, { width, height },
	{ width, height }, { 0.0f, 0.0f, 0.0f, 1.0f }, mipMappedLevels (width, height)
    );

    return this->_rt_MipMappedFrameBuffer;
}

std::shared_ptr<const CFBO> CScene::requireReflectionFrameBuffer () {
    if (this->_rt_Reflection != nullptr) {
	return this->_rt_Reflection;
    }

    // output size, format 1 (8 bit even in HDR scenes), a depth buffer, no mips (sub_140181AF0)
    const uint32_t width = this->m_sceneFBO->getRealWidth ();
    const uint32_t height = this->m_sceneFBO->getRealHeight ();

    this->_rt_Reflection = this->create (
	"_rt_Reflection", TextureFormat_ARGB8888, TextureFlags_ClampUVs, 1.0, { width, height }, { width, height }
    );
    this->_rt_Reflection->attachDepthBuffer ();
    this->followOutputSize (this->_rt_Reflection, 1);

    return this->_rt_Reflection;
}

std::shared_ptr<const CFBO> CScene::requireAlphaMaskFrameBuffer (const bool intermediate) {
    auto& buffer = intermediate ? this->_rt_FullAlphaMaskIntermediate : this->_rt_FullAlphaMask;

    if (buffer != nullptr) {
	return buffer;
    }

    // sub_1401AADB0 with divisor 2, no depth
    const uint32_t width = std::max (this->m_sceneFBO->getRealWidth () / 2, 2u);
    const uint32_t height = std::max (this->m_sceneFBO->getRealHeight () / 2, 2u);

    buffer = this->create (
	intermediate ? "_rt_FullAlphaMaskIntermediate" : "_rt_FullAlphaMask", TextureFormat_R8, TextureFlags_ClampUVs,
	1.0, { width, height }, { width, height }
    );
    this->followOutputSize (buffer, 2);

    return buffer;
}

void CScene::addReflectionReceiver (const int id) { this->m_reflectionReceivers.insert (id); }

void CScene::renderReflection () {
    // sub_14017FA70: with _rt_Reflection sampled and the reflection setting on, the scene is drawn again first,
    // mirrored on world y = 0 (view * diag (1, -1, 1, 1)); WE's extra projection y flip only offsets Direct3D's row
    // order, here the mirror alone flips the winding, so culling is inverted
    if (this->m_reflectionReceivers.empty () || this->_rt_Reflection == nullptr) {
	return;
    }

    auto& camera = this->getCamera ();
    const glm::mat4 view = camera.getWorldView ();
    const glm::mat4 mirrored = view * glm::scale (glm::mat4 (1.0f), glm::vec3 (1.0f, -1.0f, 1.0f));

    if (camera.isPerspective ()) {
	camera.setPerspectiveView (mirrored, camera.getViewFov ());
    } else {
	camera.setWorldView (mirrored);
	camera.updatePerspectiveLayers ();
    }

    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->_rt_Reflection->getFramebuffer ());
    glViewport (
	0, 0, static_cast<GLsizei> (this->_rt_Reflection->getRealWidth ()),
	static_cast<GLsizei> (this->_rt_Reflection->getRealHeight ())
    );
    glDepthMask (GL_TRUE);
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const glm::vec3 clearColor = this->getScene ().colors.clear->value->getVec3 ();
    glClearColor (clearColor.r, clearColor.g, clearColor.b, 1.0f);
    glClear (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // everything the scene draws goes into the reflection target, like a passthrough layer's buffer
    this->m_layerTargets.push_back (
	{
	    .fbo = this->_rt_Reflection,
	    .transform = glm::mat4 (1.0f),
	    .alphaMax = false,
	    .viewProjection = this->getWorldViewProjection (),
	    .viewProjectionApplied = true,
	}
    );
    this->m_renderingReflection = true;

    // scene +456 (sub_14018FF60): images, models, text and particles in creation order, minus the ones that sample the
    // reflection themselves and the ones with "reflected" false; no lights, sounds, cameras or groups
    for (auto* cur : this->m_objectsByRenderOrder) {
	if (cur->is<Objects::CLight> () || cur->is<Objects::CSound> () || cur->is<Objects::CCamera> ()) {
	    continue;
	}

	if (!cur->getObject ().reflected || this->m_reflectionReceivers.contains (cur->getId ())) {
	    continue;
	}

	this->renderSceneObject (cur);
    }

    this->m_renderingReflection = false;
    this->m_layerTargets.pop_back ();

    if (camera.isPerspective ()) {
	camera.setPerspectiveView (view, camera.getViewFov ());
    } else {
	camera.setWorldView (view);
	camera.updatePerspectiveLayers ();
    }
}

void CScene::executeEffectFunction (const ImageEffect& effect, const std::string& name) const {
    for (const auto* object : this->m_objects | std::views::values) {
	if (object->is<Objects::CRenderable> ()
	    && object->as<Objects::CRenderable> ()->executeEffectFunction (effect, name)) {
	    return;
	}
    }
}

Objects::Effects::CPass* CScene::findEffectMaterial (const ImageEffect& effect, size_t passIndex) const {
    for (const auto* object : this->m_objects | std::views::values) {
	if (object->is<Objects::CRenderable> ()) {
	    if (auto* pass = object->as<Objects::CRenderable> ()->getEffectMaterial (effect, passIndex)) {
		return pass;
	    }
	}
    }

    return nullptr;
}

GLuint CScene::getSceneDrawFramebuffer () const {
    return this->m_msaaActive ? this->m_msaaFramebuffer : this->m_sceneFBO->getFramebuffer ();
}

bool CScene::prepareMultisample () {
    const glm::ivec2 size (this->m_sceneFBO->getRealWidth (), this->m_sceneFBO->getRealHeight ());

    if (this->m_msaaFramebuffer != GL_NONE && size == this->m_msaaSize) {
	return true;
    }

    this->releaseMultisample ();
    this->m_msaaSize = size;

    // same color format as the scene buffer (sub_140181AF0: RGBA8, RGBA16F in HDR), a resolve needs it
    GLint colorFormat = GL_RGBA8;
    GLint maxSamples = 0;
    glBindTexture (GL_TEXTURE_2D, this->m_sceneFBO->getTextureID (0));
    glGetTexLevelParameteriv (GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &colorFormat);
    glGetIntegerv (GL_MAX_SAMPLES, &maxSamples);

    // the device check (CheckMultisampleQualityLevels in sub_14012AC60) falls back to one sample, no MSAA
    if (this->m_msaaSamples > maxSamples) {
	sLog.error (
	    "MSAA x", this->m_msaaSamples, " is not supported here (at most ", maxSamples, "), drawing without"
	);
	this->m_msaaSamples = 0;
	return false;
    }

    glGenRenderbuffers (1, &this->m_msaaColor);
    glBindRenderbuffer (GL_RENDERBUFFER, this->m_msaaColor);
    glRenderbufferStorageMultisample (GL_RENDERBUFFER, this->m_msaaSamples, colorFormat, size.x, size.y);

    if (this->m_sceneFBO->getDepthbuffer () != GL_NONE) {
	glGenRenderbuffers (1, &this->m_msaaDepth);
	glBindRenderbuffer (GL_RENDERBUFFER, this->m_msaaDepth);
	glRenderbufferStorageMultisample (GL_RENDERBUFFER, this->m_msaaSamples, GL_DEPTH_COMPONENT32F, size.x, size.y);
    }

    glBindRenderbuffer (GL_RENDERBUFFER, 0);
    glGenFramebuffers (1, &this->m_msaaFramebuffer);
    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_msaaFramebuffer);
    glFramebufferRenderbuffer (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, this->m_msaaColor);

    if (this->m_msaaDepth != GL_NONE) {
	glFramebufferRenderbuffer (GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, this->m_msaaDepth);
    }

    const bool complete = glCheckFramebufferStatus (GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_sceneFBO->getFramebuffer ());

    if (!complete) {
	sLog.error ("Cannot create the MSAA x", this->m_msaaSamples, " scene buffer, drawing without");
	this->releaseMultisample ();
	this->m_msaaSamples = 0;
	return false;
    }

#if !NDEBUG
    glObjectLabel (GL_FRAMEBUFFER, this->m_msaaFramebuffer, -1, "_rt_FullFrameBufferMultiSampled");
#endif

    return true;
}

void CScene::releaseMultisample () {
    if (this->m_msaaFramebuffer != GL_NONE) {
	glDeleteFramebuffers (1, &this->m_msaaFramebuffer);
    }

    if (this->m_msaaColor != GL_NONE) {
	glDeleteRenderbuffers (1, &this->m_msaaColor);
    }

    if (this->m_msaaDepth != GL_NONE) {
	glDeleteRenderbuffers (1, &this->m_msaaDepth);
    }

    this->m_msaaFramebuffer = this->m_msaaColor = this->m_msaaDepth = GL_NONE;
}

void CScene::resolveMultisample () const {
    if (!this->m_msaaActive) {
	return;
    }

    GLint readFramebuffer = 0;
    GLint drawFramebuffer = 0;
    glGetIntegerv (GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer);
    glGetIntegerv (GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer);

    const GLbitfield mask = GL_COLOR_BUFFER_BIT | (this->m_msaaDepth != GL_NONE ? GL_DEPTH_BUFFER_BIT : 0);

    DrawStats::bindFramebuffer (GL_READ_FRAMEBUFFER, this->m_msaaFramebuffer);
    DrawStats::bindFramebuffer (GL_DRAW_FRAMEBUFFER, this->m_sceneFBO->getFramebuffer ());
    DrawStats::blit (
	0, 0, this->m_msaaSize.x, this->m_msaaSize.y, 0, 0, this->m_msaaSize.x, this->m_msaaSize.y, mask, GL_NEAREST
    );
    DrawStats::bindFramebuffer (GL_READ_FRAMEBUFFER, readFramebuffer);
    DrawStats::bindFramebuffer (GL_DRAW_FRAMEBUFFER, drawFramebuffer);
}

void CScene::updateMipMappedFrameBuffer () const {
    // the renderer's reflection flag (0x80 of +280): without it the buffer is never copied into
    if (this->_rt_MipMappedFrameBuffer == nullptr
	|| !this->getContext ().getApp ().getContext ().settings.general.reflections) {
	return;
    }

    const auto width = static_cast<GLint> (this->m_sceneFBO->getRealWidth ());
    const auto height = static_cast<GLint> (this->m_sceneFBO->getRealHeight ());

    this->resolveMultisample ();
    DrawStats::bindFramebuffer (GL_READ_FRAMEBUFFER, this->m_sceneFBO->getFramebuffer ());
    DrawStats::bindFramebuffer (GL_DRAW_FRAMEBUFFER, this->_rt_MipMappedFrameBuffer->getFramebuffer ());
    DrawStats::blit (0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    this->_rt_MipMappedFrameBuffer->generateMipmaps ();
    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->getSceneDrawFramebuffer ());
}

glm::ivec2 CScene::getOutputResolution () const {
    return { std::max (this->getFramebufferWidth (), 1), std::max (this->getFramebufferHeight (), 1) };
}

glm::mat4 CScene::getWorldViewProjection (const bool perspectiveLayer) const {
    const auto& camera = this->getCamera ();

    if (!camera.isOrthogonal ()) {
	return camera.getPerspective () * camera.getView ();
    }

    const glm::vec3 center (
	static_cast<float> (this->getWidth ()) * 0.5f, static_cast<float> (this->getHeight ()) * 0.5f, 0.0f
    );
    // "perspective" objects get the perspective layer camera (sub_1401E5B60), models too (sub_1402222A0)
    const glm::mat4 viewProjection = perspectiveLayer ? camera.getPerspectiveLayerViewProjection ()
						      : camera.getProjection () * camera.getLookAt ();

    return viewProjection * glm::scale (glm::mat4 (1.0f), glm::vec3 (1.0f, -1.0f, 1.0f))
	* glm::translate (glm::mat4 (1.0f), -center);
}

void CScene::cursorLine (
    const glm::vec2& ndc, const bool perspectiveLayer, glm::vec3& origin, glm::vec3& direction
) const {
    const glm::mat4 toWorld = glm::inverse (this->getWorldViewProjection (perspectiveLayer));
    const glm::vec4 nearPoint = toWorld * glm::vec4 (ndc, DepthRange::nearClip (), 1.0f);
    const glm::vec4 farPoint = toWorld * glm::vec4 (ndc, DepthRange::farClip (), 1.0f);

    origin = glm::vec3 (nearPoint) / nearPoint.w;
    direction = glm::vec3 (farPoint) / farPoint.w - origin;
}

glm::mat4 CScene::getCullViewProjection () const {
    // the culling test wants WE's clip z: perspective 0 at the near plane and 1 at the far one, 2D ortho (w - z) / 2
    // of GL's. Both come out of the scene matrices from a depth remap, which reversed ones already have for 2D ortho
    const bool reversed = DepthRange::supported ();

    if (reversed && this->getCamera ().isOrthogonal ()) {
	return this->getWorldViewProjection ();
    }

    const float direction = reversed ? -1.0f : (this->getCamera ().isOrthogonal () ? -0.5f : 0.5f);
    glm::mat4 depth (1.0f);
    depth[2][2] = direction;
    depth[3][2] = reversed ? 1.0f : 0.5f;

    return depth * this->getWorldViewProjection ();
}

void CScene::renderPostProcessing () {
    this->m_presentBackBuffer = false;

    const bool postProcessing = !this->getContext ().getApp ().getContext ().settings.general.postProcessingDisabled;

    if (this->m_frameMaterials == nullptr) {
	auto materials = std::make_unique<FrameMaterials> ();
	const auto load = [this] (const char* file) {
	    return std::make_unique<FrameMaterial> (*this, this->getScene ().project, file);
	};

	materials->combine = load (
	    this->m_displayHDR ? "materials/util/combine_dhdr_upsample.json"
		: this->m_hdr  ? "materials/util/combine_hdr_upsample.json"
			       : "materials/util/combine_ldr.json"
	);

	if (this->m_hdr) {
	    // combine_video_hdr.json needs renderer flag 0x10000, never set here
	    materials->combineWithoutBloom = load ("materials/util/combine_srgb.json");
	    materials->hdrDownsample = load ("materials/util/hdr_downsample.json");
	    materials->hdrDownsampleBloom = load ("materials/util/hdr_downsample_bloom.json");
	    materials->hdrUpsample = load ("materials/util/hdr_upsample.json");
	    materials->hdrUpsampleCubic = load ("materials/util/hdr_upsample_cubic.json");
	} else if (postProcessing) {
	    materials->downsampleQuarterBloom = load ("materials/util/downsample_quarter_bloom.json");
	    materials->downsampleEighthBlurV = load ("materials/util/downsample_eighth_blur_v.json");
	    materials->blurHBloom = load ("materials/util/blur_h_bloom.json");
	}

	this->m_frameMaterials = std::move (materials);
    }

    // post processing not disabled, scene bloom on, something in the scene; checked every frame
    const bool bloom = postProcessing && this->getScene ().camera.bloom.enabled->value->getBool ()
	&& !this->m_objectsByRenderOrder.empty ();

    // HDR scenes go through combine_srgb even without bloom
    if (bloom || this->m_hdr) {
	if (bloom) {
	    if (this->m_hdr) {
		this->renderHDRBloom ();
	    } else {
		this->renderBloom ();
	    }
	}

	// ours draw into _rt_FullFrameBuffer and combine into their own back buffer, WE copies its back buffer there
	// first
	this->prepareBackBuffer (this->backBufferSize (), this->m_hdr ? GL_RGBA16F : GL_RGBA8);

	FrameMaterial& combine
	    = bloom || !this->m_hdr ? *this->m_frameMaterials->combine : *this->m_frameMaterials->combineWithoutBloom;

	combine.setUniform ("g_TexelSize", *this->getTexelSize ());
	// slot 1 is _rt_2FrameBuffer
	if (this->m_hdr && bloom && !this->m_hdrBloomLevels.empty ()) {
	    combine.setTexture (1, this->m_hdrBloomLevels.front ()->getTextureID (0));
	}
	combine.setUniform ("g_RenderVar0", glm::vec4 (this->combineRenderVar (), 0.0f, 0.0f));
	combine.draw (this->m_backBuffer.framebuffer, this->m_backBuffer.size);
	this->m_presentBackBuffer = true;
    }

    this->renderImageAdjustments (this->backBufferSize (), this->m_hdr ? GL_RGBA16F : GL_RGBA8);
    this->renderCameraFade ();
}

glm::ivec2 CScene::backBufferSize () const {
    return { this->m_sceneFBO->getRealWidth (), this->m_sceneFBO->getRealHeight () };
}

void CScene::renderCameraFade () {
    // sub_14017FA70: fade alpha goes to g_Alpha, fade.json blends over the back buffer
    if (this->m_cameraFade <= 0.0f) {
	return;
    }

    auto& materials = *this->m_frameMaterials;

    if (materials.fade == nullptr) {
	materials.fade = std::make_unique<FrameMaterial> (*this, this->getScene ().project, "materials/util/fade.json");
    }

    // project schemecolor -> "tint" (sub_140154480)
    const auto& properties = this->getUserProperties ();

    if (const auto scheme = properties.find ("schemecolor"); scheme != properties.end () && scheme->second != nullptr) {
	materials.fade->setConstant ("tint", scheme->second->getVec3 ());
    }

    this->prepareBackBuffer (this->backBufferSize (), this->m_hdr ? GL_RGBA16F : GL_RGBA8);

    if (!this->m_presentBackBuffer) {
	DrawStats::bindFramebuffer (GL_READ_FRAMEBUFFER, this->m_sceneFBO->getFramebuffer ());
	DrawStats::bindFramebuffer (GL_DRAW_FRAMEBUFFER, this->m_backBuffer.framebuffer);
	DrawStats::blit (
	    0, 0, this->m_backBuffer.size.x, this->m_backBuffer.size.y, 0, 0, this->m_backBuffer.size.x,
	    this->m_backBuffer.size.y, GL_COLOR_BUFFER_BIT, GL_NEAREST
	);
	this->m_presentBackBuffer = true;
    }

    materials.fade->setUniform ("g_Alpha", this->m_cameraFade);
    materials.fade->draw (this->m_backBuffer.framebuffer, this->m_backBuffer.size);
}

void CScene::renderBloom () {
    const auto& materials = *this->m_frameMaterials;
    const auto& settings = this->getScene ().camera.bloom;

    // sub_140184020 / sub_14017F1B0
    materials.downsampleQuarterBloom->setConstant ("bloomstrength", settings.strength->value->getFloat ());
    materials.downsampleQuarterBloom->setConstant ("bloomthreshold", settings.threshold->value->getFloat ());
    materials.downsampleQuarterBloom->setConstant ("bloomtint", settings.tint->value->getVec3 ());

    // sub_140183610: _rt_FullFrameBuffer -> _rt_4FrameBuffer -> _rt_8FrameBuffer -> _rt_Bloom
    for (const auto& [material, target] :
	 { std::pair<FrameMaterial*, const char*> { materials.downsampleQuarterBloom.get (), "_rt_4FrameBuffer" },
	   { materials.downsampleEighthBlurV.get (), "_rt_8FrameBuffer" },
	   { materials.blurHBloom.get (), "_rt_Bloom" } }) {
	material->setUniform ("g_TexelSize", *this->getTexelSize ());
	material->draw (*this->find (target));
    }
}

void CScene::renderHDRBloom () {
    const auto& materials = *this->m_frameMaterials;
    const auto& settings = this->getScene ().camera.bloom;

    // sub_14017F1B0: a level per halving of the smaller side, 8 at most
    const glm::ivec2 client = glm::max (this->m_outputSize, glm::ivec2 (2));
    int available = 0;

    for (int side = std::min (client.x, client.y) / 2; side > 0 && available < 8; side /= 2) {
	available++;
    }

    while (static_cast<int> (this->m_hdrBloomLevels.size ()) < available) {
	const int divisor = 2 << this->m_hdrBloomLevels.size ();
	const glm::vec2 size = glm::max (glm::vec2 (client / divisor), glm::vec2 (1.0f));
	auto fbo = this->create (
	    "_rt_" + std::to_string (divisor) + "FrameBuffer", TextureFormat_RGBA16161616f, TextureFlags_ClampUVs, 1.0,
	    size, size
	);
	this->followOutputSize (fbo, static_cast<float> (divisor));
	this->m_hdrBloomLevels.push_back (std::move (fbo));
    }

    if (available == 0) {
	return;
    }

    // sub_140184020
    const int levels = std::max (std::min (available, settings.hdrIterations->value->getInt ()), 1);
    const float scatter = settings.hdrScatter->value->getFloat ();
    const float threshold = settings.hdrThreshold->value->getFloat ();
    const float knee = threshold * settings.hdrFeather->value->getFloat ();

    materials.hdrDownsampleBloom->setConstant (
	"bloomstrength",
	settings.hdrStrength->value->getFloat ()
	    / (std::pow (scatter, static_cast<float> (std::max (levels, 2) - 2)) + 1.0f)
    );
    materials.hdrDownsampleBloom->setConstant (
	"blend", glm::vec4 (threshold, threshold - knee, knee + knee, 0.25f / (knee + 0.0000099999997f))
    );
    materials.hdrDownsampleBloom->setConstant ("bloomtint", settings.tint->value->getVec3 ());
    materials.hdrUpsample->setConstant ("scatter", scatter);
    materials.hdrUpsampleCubic->setConstant ("scatter", scatter);

    // sub_140183610: g_RenderVar0 = (1, 1, -1, -1) / client size * step
    const glm::vec2 texel = 1.0f / glm::vec2 (client);
    const auto draw = [&] (FrameMaterial& material, const GLuint source, const CFBO& target, const float step) {
	material.setTexture (0, source);
	material.setUniform ("g_RenderVar0", glm::vec4 (texel * step, -texel * step));
	material.setUniform ("g_TexelSize", *this->getTexelSize ());
	material.draw (target);
    };

    draw (*materials.hdrDownsampleBloom, this->m_sceneFBO->getTextureID (0), *this->m_hdrBloomLevels[0], 1.0f);

    for (int level = 1; level < levels; level++) {
	draw (
	    *materials.hdrDownsample, this->m_hdrBloomLevels[level - 1]->getTextureID (0),
	    *this->m_hdrBloomLevels[level], static_cast<float> (1 << level)
	);
    }

    for (int level = levels - 1; level > 0; level--) {
	draw (
	    level < levels - 2 ? *materials.hdrUpsample : *materials.hdrUpsampleCubic,
	    this->m_hdrBloomLevels[level]->getTextureID (0), *this->m_hdrBloomLevels[level - 1],
	    static_cast<float> (2 << (level - 1))
	);
    }
}

glm::vec2 CScene::combineRenderVar () const {
    // (white, peak - white) / 80 in WE's scRGB (sub_14012AC60), relative to the output's reference white here
    const glm::vec2& luminance = this->getOutputLuminance ();

    if (!this->isOutputHDR () || luminance.x <= 0.0f) {
	return glm::vec2 (1.0f);
    }

    const float peak = std::max (luminance.y, 80.0f);
    const float white = std::max (std::min (luminance.x, peak), 80.0f);
    return glm::vec2 (white, peak - white) / luminance.x;
}

void CScene::updateParallax () {
    if (this->getScene ().camera.parallax.enabled->value->getBool ()) {
	// the wallpaper's position goes through the mouse parallax depth/clamp, halved to match its range; only x keeps
	// WallpaperState's sign flip, y is applied after the y-up conversion
	const glm::vec2 positionBias
	    = { -this->getState ().getOffsetX () * 0.5f, this->getState ().getOffsetY () * 0.5f };

	if (this->getContext ().getApp ().getContext ().settings.mouse.disableparallax) {
	    this->m_parallaxBias = positionBias;
	    this->m_cameraParallax = { 0.0f, 0.0f };
	} else {
	    const float influence = this->getScene ().camera.parallax.mouseInfluence->value->getFloat ();
	    const float amount = this->getScene ().camera.parallax.amount->value->getFloat ();
	    const float delay = this->getScene ().camera.parallax.delay->value->getFloat ();

	    this->m_parallaxBias = positionBias * amount * influence;

	    // WE's easing: no delay snaps to the mouse, else a fast exponential follow. A camera object's eye moves it
	    // too, before the smoothing (sub_1401891A0); y up, the cursor is flipped, the eye isn't
	    const glm::vec2 eye = { this->m_cameraEye.x / static_cast<float> (this->getWidth ()),
				    this->m_cameraEye.y / static_cast<float> (this->getHeight ()) };
	    const glm::vec2 cursor
		= glm::clamp (glm::vec2 (this->m_mousePosition.x, 1.0f - this->m_mousePosition.y), 0.0f, 1.0f);
	    const glm::vec2 target = (cursor - glm::vec2 (0.5f, 0.5f)) * influence + eye;
	    if (delay <= 0.0f) {
		this->m_cameraParallax = target;
	    } else {
		const float dt = std::max (g_Time - g_TimeLast, 0.0f);
		const float follow = std::min (1.0f, (1.0f - delay / 3.0f) * 10.0f * dt);
		this->m_cameraParallax += (target - this->m_cameraParallax) * follow;
	    }
	}

	this->m_parallaxPosition = glm::clamp (glm::vec2 (0.5f) + this->m_cameraParallax, 0.0f, 1.0f);
    }
}

glm::mat4 CScene::objectLocalMatrix (const Object& object) {
    // images and particles keep their own (scriptable) scale and angles next to the base object's copy
    glm::vec3 scale = object.groupScale->value->getVec3 ();
    glm::vec3 angles = object.groupAngles->value->getVec3 ();

    if (object.is<Image> ()) {
	scale = object.as<Image> ()->scale->value->getVec3 ();
	angles = object.as<Image> ()->angles->value->getVec3 ();
    } else if (object.is<Particle> ()) {
	scale = object.as<Particle> ()->scale->value->getVec3 ();
	angles = object.as<Particle> ()->angles->value->getVec3 ();
    } else if (object.is<Text> ()) {
	scale = object.as<Text> ()->scale->value->getVec3 ();
    }

    glm::mat4 transform = glm::translate (glm::mat4 (1.0f), object.origin->value->getVec3 ());
    transform = glm::rotate (transform, angles.z, glm::vec3 (0.0f, 0.0f, 1.0f));
    transform = glm::rotate (transform, angles.y, glm::vec3 (0.0f, 1.0f, 0.0f));
    transform = glm::rotate (transform, angles.x, glm::vec3 (1.0f, 0.0f, 0.0f));
    return glm::scale (transform, scale);
}

namespace {
// sub_1401DD630, without the scale
glm::mat4 objectFrameLocal (const Object& object) {
    const glm::vec3 angles = object.is<Image> () ? object.as<Image> ()->angles->value->getVec3 ()
	: object.is<Particle> ()                 ? object.as<Particle> ()->angles->value->getVec3 ()
						 : object.groupAngles->value->getVec3 ();

    glm::mat4 transform = glm::translate (glm::mat4 (1.0f), object.origin->value->getVec3 ());
    transform = glm::rotate (transform, angles.z, glm::vec3 (0.0f, 0.0f, 1.0f));
    transform = glm::rotate (transform, angles.y, glm::vec3 (0.0f, 1.0f, 0.0f));
    return glm::rotate (transform, angles.x, glm::vec3 (1.0f, 0.0f, 0.0f));
}

bool isPassthroughImage (const CObject& object) {
    return object.is<Objects::CImage> () && object.as<Objects::CImage> ()->getImage ().model->passthrough;
}
}

glm::mat4 CScene::parentChainMatrix (const Object& object, bool scaled) const {
    glm::mat4 chain (1.0f);
    const Object* current = &object;

    for (int depth = 0; current->parent.has_value () && depth < 64; depth++) {
	const CObject* parent = this->getObject (current->parent.value ());

	if (parent == nullptr) {
	    break;
	}

	// sub_1401850A0: onto the parent's attachment point first
	if (current->attachment.has_value ()) {
	    std::optional<glm::mat4> attachment;

	    if (parent->is<Objects::CMesh> ()) {
		attachment = parent->as<Objects::CMesh> ()->getAttachmentMatrix (*current->attachment);
	    } else if (parent->is<Objects::CImage> ()) {
		attachment = parent->as<Objects::CImage> ()->getAttachmentMatrix (*current->attachment);
	    }

	    if (attachment.has_value ()) {
		chain = *attachment * chain;
	    }
	}

	current = &parent->getObject ();
	chain = (scaled ? objectLocalMatrix (*current) : objectFrameLocal (*current)) * chain;
    }

    return chain;
}

glm::mat4 CScene::objectWorldMatrix (const Object& object) const {
    return this->parentChainMatrix (object, true) * objectLocalMatrix (object);
}

glm::mat4 CScene::objectFrameMatrix (const Object& object) const {
    return this->parentChainMatrix (object, false) * objectFrameLocal (object);
}

bool CScene::queueDestroyLayer (CObject& object) {
    if (std::ranges::find (this->m_objectsByRenderOrder, &object) == this->m_objectsByRenderOrder.end ()) {
	return false;
    }

    this->m_pendingDestroy.insert (&object);
    return true;
}

bool CScene::isPendingDestroy (const CObject& object) const {
    return this->m_pendingDestroy.contains (const_cast<CObject*> (&object));
}

// a layer's own buffers and render object are what a script that keeps creating and destroying layers piles up (two
// layer sized framebuffers each, which the scene's name map and the output follower list never let go)
bool CScene::isReleasable (const CObject& object) {
    // only what scripts made while running: nothing in the scene file can name them. Cameras, lights and models are
    // listed elsewhere too (m_sceneCameras, the light slots, the shadow casters)
    return object.getId () >= DYNAMIC_LAYER_ID_BASE && !object.is<Objects::CMesh> () && !object.is<Objects::CLight> ()
	&& !object.is<Objects::CCamera> ();
}

void CScene::releaseDestroyedLayers () {
    // destroyed in an earlier frame: the lists, the script handles (forgotten) and the render order let go of it then
    constexpr uint32_t gracePeriod = 2;
    const auto due = std::ranges::stable_partition (this->m_releasableLayers, [this] (const DestroyedLayer& layer) {
	return this->m_frameCounter - layer.frame < gracePeriod;
    });

    for (const auto& layer : due) {
	const int id = layer.object->getId ();

	this->m_transparentSorted.erase (layer.object);

	// the text a layer was made from is most of what the model costs, and the model has to stay: animation clocks
	// and script handles may still point into it
	if (auto* scriptable = dynamic_cast<Scripting::ScriptableObject*> (layer.object); scriptable != nullptr) {
	    scriptable->dropScriptSources ();
	}

	delete layer.object;
	this->remove ("_rt_imageLayerComposite_" + std::to_string (id) + "_a");
	this->remove ("_rt_imageLayerComposite_" + std::to_string (id) + "_b");
	this->releaseLayerModel (id);
    }

    if (due.empty ()) {
	return;
    }

    this->m_releasableLayers.erase (due.begin (), due.end ());
    std::erase_if (this->m_outputSizedBuffers, [] (const OutputSizedBuffer& buffer) { return buffer.fbo.expired (); });
}

void CScene::releaseLayerModel (int id) {
    const auto data = this->m_dynamicObjectData.find (id);

    if (data == this->m_dynamicObjectData.end ()) {
	return;
    }

    // the timelines of its values go first, they write into them every frame
    this->getScriptEngine ().getAnimations ().removeObject (id);

    // an IEffect or IMaterial a script holds points into the model for good, those layers keep it
    if (this->getScriptEngine ().getAdapters ().object->hasEffectHandles (*data->second)) {
	std::string ().swap (data->second->initialConfig);
	return;
    }

    this->m_dynamicObjectData.erase (data);
}

void CScene::destroyPendingLayers () {
    this->releaseDestroyedLayers ();

    // sub_1401909C0: children keep their transforms but lose the parent, scripts get destroy (). A scene's own layer
    // stays allocated until the scene goes, others may hold its buffers
    const auto pending = std::exchange (this->m_pendingDestroy, {});

    for (auto* object : pending) {
	for (auto* child : this->childrenOf (object->getId ())) {
	    child->getObject ().parent.reset ();
	    child->getObject ().attachment.reset ();
	}

	this->m_children.erase (object->getId ());
	this->detachChild (*object);
	object->getObject ().parent.reset ();

	if (auto* scriptable = dynamic_cast<Scripting::ScriptableObject*> (object)) {
	    this->getScriptEngine ().destroyObjectScripts (*scriptable);
	}

	std::erase (this->m_objectsByRenderOrder, object);
	this->m_objects.erase (object->getId ());
	this->m_cursorInside.erase (object->getId ());
	this->m_cursorPressed.erase (object->getId ());

	if (WallpaperEngine::Render::Wallpapers::CScene::isReleasable (*object)) {
	    this->m_releasableLayers.push_back ({ object, this->m_frameCounter });
	} else {
	    this->m_destroyedObjects.push_back (object);
	}
    }
}

bool CScene::scriptsMayReparent () const {
    if (!this->m_scriptsMayReparent.has_value ()) {
	this->m_scriptsMayReparent = std::ranges::any_of (this->getScene ().objects, [] (const auto& object) {
	    return object->initialConfig.find ("setParent") != std::string::npos;
	});
    }

    return *this->m_scriptsMayReparent;
}

int CScene::passthroughDepth (const CObject& object, const int level) const {
    const int own = isPassthroughImage (object) ? 1 : 0;
    int depth = own;

    if (level >= 64) {
	return depth;
    }

    for (const auto* child : this->childrenOf (object.getId ())) {
	depth = std::max (depth, this->passthroughDepth (*child, level + 1) + own);
    }

    return depth;
}

namespace {
// an index without a point keeps the identity like WE
std::optional<std::string> attachmentNameOf (const CObject* parent, int attachment) {
    if (parent == nullptr || attachment < 0) {
	return std::nullopt;
    }

    const Objects::PuppetRig* rig = parent->is<Objects::CImage> () ? &parent->as<Objects::CImage> ()->getRig ()
	: parent->is<Objects::CMesh> ()                            ? &parent->as<Objects::CMesh> ()->getRig ()
								   : nullptr;

    if (rig != nullptr && static_cast<size_t> (attachment) < rig->attachmentPoints.size ()) {
	return rig->attachmentPoints[attachment].name;
    }

    return std::nullopt;
}
}

// the chain of parents ends at a root, unless it comes back to the object (or loops among others, which only the step
// count stops: a loop of plain groups never raises parentDepth)
void CScene::walkParents (
    const CObject& object, const CObject* parent, int& parentDepth, int& steps, bool& loops
) const {
    parentDepth = 0;
    steps = 0;
    loops = false;

    for (const CObject* ancestor = parent; ancestor != nullptr && parentDepth < 64 && steps < 1024; steps++) {
	loops = loops || ancestor == &object;
	parentDepth += isPassthroughImage (*ancestor) ? 1 : 0;
	const auto& next = ancestor->getObject ().parent;
	ancestor = next.has_value () ? this->getObject (*next) : nullptr;
    }
}

bool CScene::setObjectParent (CObject& object, const CObject* parent, int attachment, bool adjustTransforms) {
    const Object& data = object.getObject ();
    const CObject* current = data.parent.has_value () ? this->getObject (*data.parent) : nullptr;
    const std::optional<std::string> attachmentName = attachmentNameOf (parent, attachment);

    if (current == parent && (parent == nullptr || data.attachment == attachmentName)) {
	return true;
    }

    // itself, or more than 3 passthrough layers deep: WE drops the parent and reports the error
    int parentDepth = 0;
    int steps = 0;
    bool loops = false;

    this->walkParents (object, parent, parentDepth, steps, loops);
    this->detachChild (object);

    if (parent != nullptr && (loops || steps >= 1024)) {
	sLog.error (
	    "Cannot make object ", object.getId (), " a child of ", parent->getId (), ", the parents would loop"
	);
    }

    if (parent == &object || loops || steps >= 1024 || parentDepth + this->passthroughDepth (object) > 3) {
	data.parent.reset ();
	data.attachment.reset ();
	return false;
    }

    if (adjustTransforms) {
	this->keepWorldPlace (object, parent, attachment, attachmentName);
    } else {
	data.parent = parent != nullptr ? std::optional (parent->getId ()) : std::nullopt;
	data.attachment = attachmentName;
	this->attachChild (object);
    }

    return true;
}

void CScene::keepWorldPlace (
    CObject& object, const CObject* parent, int attachment, const std::optional<std::string>& attachmentName
) {
    const Object& data = object.getObject ();
    auto* scriptable = dynamic_cast<Scripting::ScriptableObject*> (&object);
    DynamicValue* origin = scriptable != nullptr ? scriptable->tryGetProperty ("origin") : nullptr;
    DynamicValue* angles = scriptable != nullptr ? scriptable->tryGetProperty ("angles") : nullptr;
    DynamicValue* scale = scriptable != nullptr ? scriptable->tryGetProperty ("scale") : nullptr;

    if (origin == nullptr || angles == nullptr || scale == nullptr) {
	data.parent = parent != nullptr ? std::optional (parent->getId ()) : std::nullopt;
	data.attachment = attachmentName;
	this->attachChild (object);

	return;
    }

    const glm::mat4 world = this->objectWorldMatrix (data);
    const glm::mat4 frame = this->objectFrameMatrix (data);
    const glm::mat4 unscaledWorld = this->parentChainMatrix (data, true) * objectFrameLocal (data);
    const glm::vec3 savedScale = scale->getVec3 ();

    data.parent = parent != nullptr ? std::optional (parent->getId ()) : std::nullopt;
    data.attachment = attachmentName;
    this->attachChild (object);

    if (parent != nullptr && attachment >= 0) {
	origin->update (glm::vec3 (0.0f), DynamicValue::UpdateSource::Script);
	angles->update (glm::vec3 (0.0f), DynamicValue::UpdateSource::Script);

	return;
    }

    const glm::mat4 parentWorld = parent != nullptr ? this->objectWorldMatrix (parent->getObject ()) : glm::mat4 (1.0f);
    const glm::mat4 parentFrame = parent != nullptr ? this->objectFrameMatrix (parent->getObject ()) : glm::mat4 (1.0f);
    const glm::mat4 local = glm::inverse (parentWorld) * world;
    const glm::mat4 rotation = glm::inverse (parentFrame) * frame;
    const float* m = glm::value_ptr (rotation);
    const float z = std::atan2 (m[1], m[0]);
    const float y = std::atan2 (-m[2], std::sqrt (m[6] * m[6] + m[10] * m[10]));
    const float x = std::atan2 (std::sin (z) * m[8] - std::cos (z) * m[9], std::cos (z) * m[5] - std::sin (z) * m[4]);

    origin->update (glm::vec3 (local[3]), DynamicValue::UpdateSource::Script);
    angles->update (glm::vec3 (x, y, z), DynamicValue::UpdateSource::Script);

    const glm::mat4 newUnscaledWorld = this->parentChainMatrix (data, true) * objectFrameLocal (data);
    glm::vec3 adjusted;

    for (int axis = 0; axis < 3; axis++) {
	const float length = glm::length (newUnscaledWorld[axis]);

	adjusted[axis]
	    = savedScale[axis] * glm::length (unscaledWorld[axis]) * (length > 1.1920929e-7f ? 1.0f / length : 1.0f);
    }

    scale->update (adjusted, DynamicValue::UpdateSource::Script);
}

void CScene::updateCameraPath (const float dt, glm::vec3& eye, glm::vec3& center, glm::vec3& up, float& zoom) {
    // sub_1401891A0: the keys of one path at a time, cubic Hermite between two keys with tangents of half their
    // difference, then the next path once the last key is done
    const auto& paths = this->getScene ().camera.paths;
    this->m_pathIndex %= static_cast<int> (paths.size ());
    const auto& path = paths[this->m_pathIndex];

    if (path.keys.empty ()) {
	this->m_pathIndex = (this->m_pathIndex + 1) % static_cast<int> (paths.size ());
	return;
    }

    const int count = static_cast<int> (path.keys.size ());
    this->m_pathKey = std::min (this->m_pathKey, count - 1);
    const auto& key = path.keys[this->m_pathKey];
    const float time = this->m_pathTime;
    float until;

    eye = key.eye;
    center = key.center;
    up = key.up;
    zoom = key.zoom;

    if (time < key.time) {
	until = (this->m_pathKey + 1 < count ? path.keys[this->m_pathKey + 1].time : 0.0f) + key.time;
    } else if (this->m_pathKey + 1 < count) {
	const auto& next = path.keys[this->m_pathKey + 1];
	// two keys at one time (an editor can write them) are a jump to the second, not a division by zero
	const float s = next.time > key.time ? (time - key.time) / (next.time - key.time) : 1.0f;
	const float s2 = s * s;
	const float s3 = s2 * s;
	const float h00 = 2.0f * s3 - 3.0f * s2 + 1.0f;
	const float h10 = s3 - 2.0f * s2 + s;
	const float h01 = 3.0f * s2 - 2.0f * s3;
	const float h11 = s3 - s2;
	const auto hermite = [&] (const auto& a, const auto& b) {
	    const auto tangent = (b - a) * 0.5f;
	    return a * h00 + tangent * h10 + b * h01 + tangent * h11;
	};

	eye = hermite (key.eye, next.eye);
	center = hermite (key.center, next.center);
	up = hermite (key.up, next.up);
	zoom = hermite (key.zoom, next.zoom);
	until = next.time;
    } else {
	until = path.duration - key.time;
    }

    this->m_pathTime = time + dt;

    if (this->m_pathTime > until) {
	if (this->m_pathKey + 1 >= count || path.duration <= path.keys[this->m_pathKey + 1].time) {
	    this->m_pathIndex = (this->m_pathIndex + 1) % static_cast<int> (paths.size ());
	    this->m_pathKey = 0;
	    this->m_pathTime = 0.0f;
	} else {
	    this->m_pathKey++;
	}
    }

    // camerafade darkens the first and last half second of every path (sub_14017FA70)
    if (this->getScene ().camera.fade->value->getBool ()) {
	const auto& current = paths[this->m_pathIndex];
	const float left = current.duration - this->m_pathTime;

	if (left < 0.5f) {
	    this->m_cameraFade = 1.0f - 2.0f * left;
	} else if (left > current.duration - 0.5f) {
	    this->m_cameraFade = 1.0f - 2.0f * (current.duration - left);
	}
    }
}

void CScene::updateFog (const glm::vec3& eye) {
    const auto& fog = this->getScene ().fog;
    const auto params = [] (const auto& start, const auto& end, const auto& startDensity, const auto& endDensity) {
	const float from = start->value->getFloat ();
	const float density = startDensity->value->getFloat ();
	return glm::vec4 (from, end->value->getFloat () - from, density, endDensity->value->getFloat () - density);
    };

    this->m_fog.distanceColor = fog.distanceColor->value->getVec3 ();
    this->m_fog.distanceParams
	= params (fog.distanceStart, fog.distanceEnd, fog.distanceStartDensity, fog.distanceEndDensity);
    this->m_fog.heightColor = fog.heightColor->value->getVec3 ();
    this->m_fog.heightParamsWorld
	= params (fog.heightStart, fog.heightEnd, fog.heightStartDensity, fog.heightEndDensity);
    this->m_fog.heightParamsLocal = this->m_fog.heightParamsWorld;
    this->m_fog.eyeWorld = eye;
    this->m_fog.eyeLocal = eye;

    if (this->m_camera->isPerspective ()) {
	const glm::mat4& view = this->m_camera->getView ();
	this->m_fog.viewForward = -glm::vec3 (view[0][2], view[1][2], view[2][2]);
	this->m_fog.viewRight = glm::vec3 (view[0][0], view[1][0], view[2][0]);
	this->m_fog.viewUp = glm::vec3 (view[0][1], view[1][1], view[2][1]);
    } else {
	this->m_fog.viewForward = glm::vec3 (0.0f, 0.0f, -1.0f);
	this->m_fog.viewRight = glm::vec3 (1.0f, 0.0f, 0.0f);
	this->m_fog.viewUp = glm::vec3 (0.0f, 1.0f, 0.0f);

	// 2D scenes: WE's eye sits 2000 units out over the scene center plus the camera (end of sub_1401891A0), and
	// a height of y here is H/2 - y there
	const auto height = static_cast<float> (this->getHeight ());
	this->m_fog.eyeWorld
	    = glm::vec3 (static_cast<float> (this->getWidth ()) * 0.5f + eye.x, height * 0.5f + eye.y, 2000.0f);
	this->m_fog.eyeLocal = glm::vec3 (eye.x, -eye.y, 2000.0f);
	this->m_fog.heightParamsLocal.x = height * 0.5f - this->m_fog.heightParamsWorld.x;
	this->m_fog.heightParamsLocal.y = -this->m_fog.heightParamsWorld.y;
    }
}

void CScene::updateCamera () {
    const auto& appContext = this->getContext ().getApp ().getContext ();
    Objects::CCamera* active = nullptr;

    for (CObject* object : this->m_sceneCameras) {
	const auto override = appContext.resolveObjectVisibility (object->getId (), object->getObject ().name);

	if (override.value_or (object->getObject ().groupVisible->value->getBool ())
	    && !this->isHiddenByAncestor (*object)) {
	    active = object->as<Objects::CCamera> ();
	}
    }

    const float dt = std::max (g_Time - g_TimeLast, 0.0f);

    // without a camera object or path the camera is the static one, which scripts can move
    const bool perspective = this->m_camera->isPerspective ();
    const StaticCamera& base = this->getStaticCamera ();
    glm::vec3 eye = base.eye;
    glm::vec3 center = base.center;
    glm::vec3 up = base.up;
    float fov = this->m_camera->getFov ();
    float zoom = base.zoom;
    this->m_cameraFade = 0.0f;

    if (active != nullptr) {
	glm::mat4 world = this->objectWorldMatrix (active->getObject ());
	zoom = active->getCamera ().zoom->value->getFloat ();
	fov = active->getCamera ().fov->value->getFloat ();

	// a camera path file drives the camera's transform, zoom and fov (sub_1401F2AD0)
	const auto& data = active->getObject ();
	const CObject* parent = data.parent.has_value () ? this->getObject (data.parent.value ()) : nullptr;
	const glm::mat4 parentWorld
	    = parent != nullptr ? this->objectWorldMatrix (parent->getObject ()) : glm::mat4 (1.0f);

	if (const auto pose = active->updateTimeline (dt, world, parentWorld); pose.has_value ()) {
	    world = pose->world;
	    zoom = pose->zoom;
	    fov = pose->fov;
	}

	// eye at the camera's position, looking down its -z axis, its y axis up
	eye = glm::vec3 (world[3]);
	center = eye - glm::vec3 (world[2]);
	up = glm::vec3 (world[1]);
    } else if (!this->getScene ().camera.paths.empty ()) {
	this->updateCameraPath (dt, eye, center, up, zoom);
    }

    if (this->getScene ().camera.shake.enabled->value->getBool ()) {
	// sub_140199580: speed and roughness shape a cos/sin wobble on the scene clock, it moves eye and center alike
	const auto& shake = this->getScene ().camera.shake;
	const float roughness = std::pow (shake.roughness->value->getFloat (), 3.0f);
	const float speed = shake.speed->value->getFloat ();
	const float time = speed * speed * this->getSceneClock ();
	glm::vec3 offset (std::cos (time), std::sin (time * 1.333f), perspective ? std::sin (time) : 0.0f);
	float amplitude = shake.amplitude->value->getFloat () * 0.1f;

	if (!perspective) {
	    amplitude *= static_cast<float> (this->getHeight ()) * 0.1f;
	}

	if (roughness > 0.001f && !WallpaperEngine::Data::Utils::sameFloat (roughness, 1.0f)) {
	    const float length = glm::length (offset);

	    if (length > 0.0f) {
		offset *= std::pow (length, roughness) / length;
	    }
	}

	eye += offset * amplitude;
	center += offset * amplitude;
    }

    const glm::mat4 view = glm::lookAt (eye, center, up);
    this->m_cameraEye = perspective ? glm::vec2 (0.0f) : glm::vec2 (eye);
    this->updateFog (eye);

    if (perspective) {
	this->m_camera->setVisibleRegion ({}, this->getOutputAspect ());
	this->m_camera->setPerspectiveView (view, fov);
	return;
    }

    this->m_camera->setWorldView (view);
    this->m_camera->setZoom (this->getScene ().camera.projection.zoom->value->getFloat () * zoom);

    this->m_camera->setVisibleRegion (this->getVisibleMargins (), this->getOutputAspect ());
    this->m_camera->updatePerspectiveLayers ();
}

namespace {
struct CursorTarget {
    Scripting::ScriptableObject* scriptable = nullptr;
    bool hit = false;
    bool visible = false;
    // the event's localPosition is whatever the object's hit test left behind (sub_14019DBB0 / sub_140185520), quads
    // fill it in off the quad too
    glm::vec3 local {};
    std::optional<std::string> hitBox;
};

CursorTarget
cursorTargetOf (CObject& cur, const glm::vec2& ndc, bool wantsHitBox, const glm::vec2& mousePositionViewport) {
    CursorTarget target;

    if (cur.is<Objects::CImage> ()) {
	auto* image = cur.as<Objects::CImage> ();

	target.scriptable = image;
	target.hit = image->hitTest (ndc);
	// fullscreen layers get the cursor in window pixels: WE stores ScreenToClient / client size and multiplies it
	// back by the client size (sub_140110630, sub_14017F1B0)
	target.local = image->getImage ().model->fullscreen ? glm::vec3 (mousePositionViewport, 0.0f)
							    : glm::vec3 (image->cursorLocalPosition (ndc), 0.0f);
	target.visible = image->getImage ().visible->value->getBool ();

	if (wantsHitBox) {
	    target.hitBox = image->cursorHitBox (ndc);
	}
    } else if (cur.is<Objects::CText> ()) {
	auto* text = cur.as<Objects::CText> ();

	target.scriptable = text;
	target.hit = text->hitTest (ndc);
	target.local = glm::vec3 (text->cursorLocalPosition (ndc), 0.0f);
	target.visible = text->getText ().visible->value->getBool ();
    } else if (cur.is<Objects::CMesh> ()) {
	auto* mesh = cur.as<Objects::CMesh> ();

	target.scriptable = mesh;
	target.hit = mesh->hitTest (ndc);
	target.local = mesh->cursorLocalPosition (ndc);
	target.visible = mesh->getMesh ().groupVisible->value->getBool ();

	if (wantsHitBox) {
	    target.hitBox = mesh->cursorHitBox (ndc, target.local);
	}
    }

    return target;
}
}

void CScene::dispatchCursorEvents () {
    if (!this->getContext ().getApp ().getContext ().settings.mouse.enabled) {
	return;
    }

    const bool down = this->cursorLeftClick () == Input::MouseClickStatus::Clicked;
    const bool pressed = down && !this->m_cursorLeftDown;
    const bool released = !down && this->m_cursorLeftDown;
    this->m_cursorLeftDown = down;

    const glm::vec2 scenePosition = { this->m_mousePositionNormalized.x * static_cast<float> (this->getWidth ()),
				      this->m_mousePositionNormalized.y * static_cast<float> (this->getHeight ()) };
    const bool moved = scenePosition != this->m_cursorLastScenePosition;
    this->m_cursorLastScenePosition = scenePosition;

    auto& engine = this->getScriptEngine ();
    const auto withHandlers = engine.cursorHandlerObjects ();
    // handlers are free to create layers, which would move things around under a live iteration. 3D scenes walk a
    // copy sorted by depth like the transparent pass (sub_1401865C0), 2D ones the creation order
    const auto objects = this->getCamera ().isPerspective () ? this->sortedByDepth (this->m_objectsByRenderOrder)
							     : this->m_objectsByRenderOrder;
    // WE (sub_140189E10) checks for a drag before the pass: while the button is held on something pressed,
    // only the pressed objects hear about it, and only through cursorMove
    const bool dragging = down && !this->m_cursorPressed.empty ();
    const bool wantsHitBox = !this->m_cursorPressed.empty () || pressed || released;
    // scene buffer clip space, what the objects' matrices project to (clip y grows towards the bottom of the screen);
    // m_cursorScreen.y is mirrored on flipped outputs, the hover zones of 3599498791 picked the opposite weekday on
    // Wayland
    const glm::vec2 ndc { this->m_cursorScreen.x * 2.0f - 1.0f,
			  cursorClipY (this->m_cursorScreen.y, this->getState ().isVFlipped ()) };

    // topmost first, like WE. Hidden objects are hit tested and get events too, they just can't stop propagation.
    // Images and text (object types 1 and 4) test their quad, models (type 5) their bounds
    for (auto cur : std::views::reverse (objects)) {
	if (!cur->getObject ().solid->value->getBool ()) {
	    continue;
	}

	const auto target = cursorTargetOf (*cur, ndc, wantsHitBox, this->m_mousePositionViewport);

	if (target.scriptable == nullptr) {
	    continue;
	}

	Scripting::ScriptableObject* const scriptable = target.scriptable;
	const bool hit = target.hit;
	const bool visible = target.visible;
	const glm::vec3 local = target.local;
	const std::optional<std::string>& hitBox = target.hitBox;

	const int id = cur->getId ();
	const bool handlers = withHandlers.contains (scriptable);
	const auto dispatch = [&] (const char* event) {
	    if (handlers) {
		engine.dispatchCursorEvent (event, *scriptable, scenePosition, local, hitBox);
	    }
	};

	if (dragging) {
	    if (moved && this->m_cursorPressed.contains (id)) {
		dispatch ("cursorMove");
	    }

	    continue;
	}

	if (!hit) {
	    if (released && this->m_cursorPressed.contains (id)) {
		dispatch ("cursorUp");
	    }

	    if (this->m_cursorInside.erase (id) > 0) {
		dispatch ("cursorLeave");
	    }

	    continue;
	}

	if (this->m_cursorInside.insert (id).second) {
	    dispatch ("cursorEnter");
	}

	if (moved) {
	    dispatch ("cursorMove");
	}

	if (pressed) {
	    dispatch ("cursorDown");
	    this->m_cursorPressed.insert (id);
	} else if (released) {
	    dispatch ("cursorUp");

	    if (this->m_cursorPressed.contains (id)) {
		dispatch ("cursorClick");
	    }
	}

	if (!cur->getObject ().disablePropagation->value->getBool ()) {
	    continue;
	}

	const auto visibility
	    = this->getContext ().getApp ().getContext ().resolveObjectVisibility (id, cur->getObject ().name);

	if (visibility.value_or (visible) && !this->isHiddenByAncestor (*cur)) {
	    break;
	}
    }

    if (!down) {
	this->m_cursorPressed.clear ();
    }
}

void CScene::updateMouse (const glm::ivec4& viewport) {
    const glm::dvec2 position = this->cursorPosition ();

    this->m_pointerPositionLast = this->m_pointerPosition;
    this->m_mousePositionViewport = glm::vec2 (position.x - viewport.x, position.y - viewport.y);

    // not clamped: WE stores ScreenToClient over the client size as is (sub_140110630, renderer +140/+144), so a
    // pointer off the window or on another monitor reaches scripts, events and g_PointerPosition outside 0..1; only
    // the parallax clamps it (sub_1401891A0)
    double mouseX = (position.x - viewport.x) / viewport.z;

    // WE flips by mirroring its projection, so the cursor lands on what is shown under it
    if (this->isFlippedHorizontally ()) {
	mouseX = 1.0 - mouseX;
    }

    double normalizedMouseY = (position.y - viewport.y) / viewport.w;

    const glm::vec4 output = this->getOutputUVs ();
    const glm::vec4 visible = this->getVisibleUVs ();

    this->m_cursorScreen.x = static_cast<float> (output.x + mouseX * (output.y - output.x));
    this->m_cursorScreen.y = static_cast<float> (output.z + normalizedMouseY * (output.w - output.z));
    this->m_mousePositionNormalized.x = static_cast<float> (visible.x + mouseX * (visible.y - visible.x));
    this->m_mousePositionNormalized.y = static_cast<float> (visible.z + normalizedMouseY * (visible.w - visible.z));

    // WE's renderer +140/+144: client coords, y from the top
    this->m_mousePosition.x = this->m_cursorScreen.x;
    this->m_mousePosition.y = static_cast<float> (1.0 - normalizedMouseY);
    // g_PointerPosition is ScreenToClient over the client size, never mirrored by alignmentfliph (sub_140110630,
    // uniform 105 reads renderer +140 in sub_1400D8300)
    const float pointerX = this->isFlippedHorizontally () ? 1.0f - this->m_mousePosition.x : this->m_mousePosition.x;
    this->m_pointerPosition = { pointerX, this->m_mousePosition.y };

    // WE keeps the button in bit 0 and "was down at the end of the last frame" in bit 1 of renderer +164
    // (sub_14010DAB0, sub_14017FA70); the uniform is 1 in z only on the frame the press lands
    const bool down = this->cursorLeftClick () == Input::MouseClickStatus::Clicked;
    const float button = down ? 1.0f : 0.0f;

    const bool wasDown = this->m_pointerState.x != 0.0f;

    this->m_pointerState = { button, button, down && !wasDown ? 1.0f : 0.0f, 0.0f };
}

glm::vec4 CScene::getVisibleUVs () const {
    const auto& state = this->getState ();

    // 3D scenes keep the whole view, the perspective takes the output's aspect instead
    if (this->m_camera->isPerspective () || state.getViewportWidth () <= 0 || state.getViewportHeight () <= 0) {
	return this->getOutputUVs ();
    }

    const auto uvs = state.getTextureUVs ();
    return { uvs.ustart, uvs.uend, uvs.vstart, uvs.vend };
}

glm::vec4 CScene::getVisibleMargins () const {
    const glm::vec4 uvs = this->getVisibleUVs ();
    const auto width = static_cast<float> (this->getCanvasWidth ());
    const auto height = static_cast<float> (this->getCanvasHeight ());
    const bool vflip = this->getState ().isVFlipped ();

    // v runs top down in a flipped state, bottom up otherwise
    return { uvs.x * width, (1.0f - uvs.y) * width, (vflip ? 1.0f - uvs.w : uvs.w) * height,
	     (vflip ? uvs.z : 1.0f - uvs.z) * height };
}

glm::vec4 CScene::getVisibleCanvasRegion () const {
    glm::vec4 margins = glm::max (this->getVisibleMargins (), glm::vec4 (0.0f));
    const float halfWidth = static_cast<float> (this->getCanvasWidth ()) / 2.0f;
    const float halfHeight = static_cast<float> (this->getCanvasHeight ()) / 2.0f;

    // the margins are on screen, a mirrored projection puts the left one on the canvas' right
    if (this->isFlippedHorizontally ()) {
	std::swap (margins.x, margins.y);
    }

    return { -halfWidth + margins.x, halfWidth - margins.y, -halfHeight + margins.w, halfHeight - margins.z };
}

const Data::Model::Properties& CScene::getUserProperties () const {
    return this->getWallpaperData ().project.properties;
}

const Scene& CScene::getScene () const { return *this->getWallpaperData ().as<Scene> (); }

void CScene::expandCanvasToContent (
    const Scene& scene, const float width, const float height, float& canvasWidth, float& canvasHeight
) const {
    // keeps the expanded canvas within what the GPU is guaranteed to be able to allocate for a framebuffer
    constexpr float maxCanvasSize = 8192.0f;

    float extentX = width / 2.0f;
    float extentY = height / 2.0f;

    for (const auto& object : scene.objects) {
	if (!object->is<Image> ()) {
	    continue;
	}

	const auto* image = object->as<Image> ();

	// children are positioned relative to their parent, and a layer with no declared size takes its
	// texture's, which isn't known this early
	if (image->parent.has_value () || image->size.x <= 0.0f || image->size.y <= 0.0f || image->origin == nullptr
	    || image->scale == nullptr) {
	    continue;
	}

	const auto visibility
	    = this->getContext ().getApp ().getContext ().resolveObjectVisibility (image->id, image->name);

	if (visibility.has_value () && !visibility.value ()) {
	    continue;
	}

	if (image->visible != nullptr && !image->visible->value->getBool ()) {
	    continue;
	}

	const glm::vec3 origin = image->origin->value->getVec3 ();
	const glm::vec3 scale = image->scale->value->getVec3 ();

	// rotation is ignored on purpose, a rotated layer just keeps the extent its unrotated box has
	extentX = std::max (extentX, std::abs (origin.x - width / 2.0f) + std::abs (scale.x) * image->size.x / 2.0f);
	extentY = std::max (extentY, std::abs (origin.y - height / 2.0f) + std::abs (scale.y) * image->size.y / 2.0f);
    }

    canvasWidth = std::min (std::ceil (extentX * 2.0f), std::max (width, maxCanvasSize));
    canvasHeight = std::min (std::ceil (extentY * 2.0f), std::max (height, maxCanvasSize));

    if (!WallpaperEngine::Data::Utils::sameFloat (canvasWidth, width)
	|| !WallpaperEngine::Data::Utils::sameFloat (canvasHeight, height)) {
	sLog.out ("Expanded scene canvas from ", width, "x", height, " to ", canvasWidth, "x", canvasHeight);
    }
}

int CScene::getWidth () const { return static_cast<int> (this->m_camera->getWidth ()); }

int CScene::getHeight () const { return static_cast<int> (this->m_camera->getHeight ()); }

int CScene::getCanvasWidth () const { return static_cast<int> (this->m_camera->getCanvasWidth ()); }

int CScene::getCanvasHeight () const { return static_cast<int> (this->m_camera->getCanvasHeight ()); }

float CScene::getTime () { return g_Time; }

float CScene::getDeltaTime () { return g_Time - g_TimeLast; }

Objects::PuppetRopeEnvironment CScene::getRopeEnvironment () const {
    const auto& physics = this->getScene ().physics;

    return {
	.gravity = physics.gravityDirection->value->getVec3 () * physics.gravityStrength->value->getFloat (),
	.wind = physics.windEnabled->value->getBool (),
	.windDirection = physics.windDirection->value->getVec3 (),
	.windStrength = physics.windStrength->value->getFloat (),
	.clock = this->getSceneClock (),
	// 0 for perspective scenes (sub_140186C90)
	.width = this->getScene ().camera.projection.isPerspective ? 0.0f : static_cast<float> (this->getWidth ()),
    };
}

float CScene::getSceneClock () const {
    // wallpaper64.exe sub_14017FA70 starts over at 0 once it passes 432000 (the frame crossing it is dropped there)
    return std::fmod (std::max (g_Time - this->m_startTime, 0.0f), 432000.0f);
}

uint32_t CScene::getFrameCounter () const { return this->m_frameCounter; }

float CScene::getFps () {
    const float dt = g_Time - g_TimeLast;
    if (dt <= 1e-6f) {
	return 60.0f;
    }
    return 1.0f / dt;
}

const glm::vec2* CScene::getPointerPosition () const { return &this->m_pointerPosition; }

const glm::vec2* CScene::getPointerPositionLast () const { return &this->m_pointerPositionLast; }

const glm::vec4* CScene::getPointerState () const { return &this->m_pointerState; }

glm::vec3 CScene::unprojectCursor () const {
    // WE unprojects the cursor (x, 1 - y) through the view and projection on top of the renderer's stacks, with glm's
    // unProject (depth 0.5 -> NDC 0) for scripts (sub_14018E070 -> sub_14019DF90) and NDC depth 0 for particle control
    // points (sub_14022E3E0). Its projections are Direct3D ones, so NDC depth 0 is the near plane
    const glm::vec2 ndc { this->m_cursorScreen.x * 2.0f - 1.0f,
			  cursorClipY (this->m_cursorScreen.y, this->getState ().isVFlipped ()) };
    const auto& camera = this->getCamera ();

    if (camera.isPerspective ()) {
	const glm::vec4 world = glm::inverse (camera.getPerspective () * camera.getView ())
	    * glm::vec4 (ndc, DepthRange::nearClip (), 1.0f);

	return glm::vec3 (world) / world.w;
    }

    return glm::vec3 (
	glm::inverse (camera.getProjection () * camera.getLookAt ()) * glm::vec4 (ndc, DepthRange::middleClip (), 1.0f)
    );
}

glm::vec3 CScene::getCursorWorldPosition () const {
    const glm::vec3 position = this->unprojectCursor ();

    if (this->getCamera ().isPerspective ()) {
	return position;
    }

    // the 2D layout is WE's world moved to the scene center and flipped vertically (Camera::setWorldView); WE zeroes z
    // in orthographic scenes (renderer flag 0x400)
    return { position.x + static_cast<float> (this->getWidth ()) / 2.0f,
	     static_cast<float> (this->getHeight ()) / 2.0f - position.y, 0.0f };
}

glm::vec2 CScene::getCursorPixelPosition () const {
    // sub_14018E070 with its screen flag: g_PointerPosition times the window client size, x mirrored on renderer flag
    // 0x800 (horizontal flip). m_mousePosition is already mirrored
    const auto& state = this->getState ();

    return { this->m_mousePosition.x * static_cast<float> (state.getViewportWidth ()),
	     this->m_mousePosition.y * static_cast<float> (state.getViewportHeight ()) };
}

float CScene::getOutputAspect () const {
    const auto& state = this->getState ();

    if (state.getViewportWidth () <= 0 || state.getViewportHeight () <= 0) {
	return static_cast<float> (this->getCanvasWidth ()) / static_cast<float> (this->getCanvasHeight ());
    }

    return static_cast<float> (state.getViewportWidth ()) / static_cast<float> (state.getViewportHeight ());
}

const glm::vec2* CScene::getParallaxPosition () const { return &this->m_parallaxPosition; }

glm::vec2 CScene::getParallaxOffset (const Object& object) const {
    if (!this->getScene ().camera.parallax.enabled->value->getBool ()) {
	return { 0.0f, 0.0f };
    }

    // every object has a parallaxDepth, (1, 1) unless set (base object constructor sub_14016BE90)
    const auto depthOf = [] (const Object& candidate) -> glm::vec2 {
	if (candidate.is<Image> ()) {
	    return candidate.as<Image> ()->parallaxDepth->value->getVec2 ();
	}
	if (candidate.is<Text> ()) {
	    return candidate.as<Text> ()->parallaxDepth->value->getVec2 ();
	}
	if (candidate.is<Particle> ()) {
	    return candidate.as<Particle> ()->parallaxDepth->value->getVec2 ();
	}
	return candidate.groupParallaxDepth->value->getVec2 ();
    };

    // the topmost ancestor moves its whole subtree, guarded against a malformed parent loop
    constexpr int maxParentDepth = 32;
    const Object* anchor = &object;
    for (int i = 0; i < maxParentDepth && anchor->parent.has_value (); ++i) {
	const CObject* parent = this->getObject (anchor->parent.value ());
	if (parent == nullptr) {
	    break;
	}
	anchor = &parent->getObject ();
    }

    const std::optional<glm::vec2> depth = depthOf (*anchor);

    const float amount = this->getScene ().camera.parallax.amount->value->getFloat ();
    const auto width = static_cast<float> (this->getWidth ());
    const auto height = static_cast<float> (this->getHeight ());
    glm::vec2 shift = (*depth + amount) * this->m_parallaxBias * width;

    if (!this->getContext ().getApp ().getContext ().settings.mouse.disableparallax) {
	// real engine: (origin - cameraPosition) * amount * depth in its y up world (sub_14018AAC0), the camera
	// sitting at the mouse-driven point of the scene. This space is y down, hence the negated y
	const glm::vec3 origin = anchor->origin->value->getVec3 ();
	shift.x += (origin.x - width * 0.5f - this->m_cameraParallax.x * width) * amount * depth->x;
	shift.y -= (origin.y - height * 0.5f - this->m_cameraParallax.y * height) * amount * depth->y;
    }

    return shift;
}

const std::vector<CObject*>& CScene::getObjectsByRenderOrder () const { return this->m_objectsByRenderOrder; }

std::shared_ptr<const TextureProvider> CScene::getMissingTexture () const {
    if (this->m_missingTexture == nullptr) {
	this->m_missingTexture = std::make_shared<MissingTexture> ();
    }

    return this->m_missingTexture;
}

GLuint CScene::getNullTexture () const {
    if (this->m_nullTexture == GL_NONE) {
	constexpr uint8_t transparent[4] = { 0, 0, 0, 0 };
	glGenTextures (1, &this->m_nullTexture);
	glBindTexture (GL_TEXTURE_2D, this->m_nullTexture);
	glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, transparent);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }

    return this->m_nullTexture;
}

bool CScene::hasNamedLayerBuffer (int id) const {
    if (const auto* created = this->getObject (id); created != nullptr && created->is<Objects::CImage> ()) {
	return !created->as<Objects::CImage> ()->usesPooledBuffer ();
    }

    const auto& objects = this->getScene ().objects;
    const auto model = std::ranges::find_if (objects, [id] (const auto& object) { return object->id == id; });

    if (model == objects.end ()) {
	return false;
    }

    const bool dependency = std::ranges::any_of (objects, [id] (const auto& object) {
	return std::ranges::find (object->dependencies, id) != object->dependencies.end ();
    });
    const auto blended = [] (const auto& colorBlendMode) {
	const int mode = colorBlendMode->value->getInt ();
	return mode != 0 && mode != 31;
    };

    if (dependency || this->hasDistanceFog () || this->hasHeightFog ()) {
	return (*model)->template is<Image> () || (*model)->template is<Text> ();
    }

    if ((*model)->template is<Image> ()) {
	const auto* image = (*model)->template as<Image> ();
	return blended (image->colorBlendMode) || image->renderable.ledSource->value->getBool ()
	    || (image->model->puppet.has_value () && !image->effects.empty ());
    }

    if ((*model)->template is<Text> ()) {
	const auto* text = (*model)->template as<Text> ();
	return blended (text->colorBlendMode) || text->renderable.ledSource->value->getBool ();
    }

    return false;
}

std::shared_ptr<const TextureProvider> CScene::getLightCookie () const {
    // one cookie for every lit material: the last cookie spot the packing takes (sub_140190C80), its "cookie" or
    // cookie/flashlight1 (sub_14025D080); passes are built before the objects exist, so this goes by the scene data in
    // the packing's order
    const auto& camera = this->getCamera ();
    const glm::vec3 forward = camera.isOrthogonal ()
	? glm::vec3 (0.0f, 0.0f, -1.0f)
	: -glm::vec3 (camera.getView ()[0][2], camera.getView ()[1][2], camera.getView ()[2][2]);
    std::vector<const Light*> spots;

    for (const auto& object : this->getScene ().objects) {
	if (!object->is<Light> ()) {
	    continue;
	}

	const auto* light = object->as<Light> ();
	const auto override
	    = this->getContext ().getApp ().getContext ().resolveObjectVisibility (light->id, light->name);

	if (light->type == LightType::Spot
	    && (override.has_value () ? override.value () : light->visible->value->getBool ())) {
	    spots.push_back (light);
	}
    }

    std::ranges::stable_sort (spots, [&forward] (const Light* a, const Light* b) {
	const int flagsA = (a->castShadow->value->getBool () ? 1 : 0) | (a->useCookie->value->getBool () ? 2 : 0);
	const int flagsB = (b->castShadow->value->getBool () ? 1 : 0) | (b->useCookie->value->getBool () ? 2 : 0);

	if (flagsA != flagsB) {
	    return flagsA > flagsB;
	}
	return glm::dot (a->origin->value->getVec3 (), forward) < glm::dot (b->origin->value->getVec3 (), forward);
    });

    const Light* last = nullptr;

    for (int i = 0; i < static_cast<int> (spots.size ()) && i < this->m_lightingV1.spots; i++) {
	if (spots[i]->useCookie->value->getBool ()) {
	    last = spots[i];
	}
    }

    // without a cookie spot nothing samples it
    return this->getContext ().resolveTexture (
	last == nullptr || last->cookie.empty () ? "cookie/flashlight1" : last->cookie, this->getScene ().project
    );
}

const CScene::LayerTarget* CScene::getLayerTarget () const {
    return this->m_layerTargets.empty () ? nullptr : &this->m_layerTargets.back ();
}

bool CScene::isDrawnByPassthroughLayer (const CObject& object) const {
    const Object* current = &object.getObject ();

    // set when the parent has flag 2 or 4 (sub_1401DD9A0), so any passthrough ancestor
    for (int depth = 0; current->parent.has_value () && depth < 64; depth++) {
	const auto* parent = this->getObject (current->parent.value ());

	if (parent == nullptr) {
	    return false;
	}

	if (isPassthroughImage (*parent)) {
	    return parent->as<Objects::CImage> ()->drawsPassthroughChildren ();
	}

	current = &parent->getObject ();
    }

    return false;
}

std::vector<CObject*> CScene::childrenOf (int id) const {
    std::vector<CObject*> children;
    const auto list = this->m_children.find (id);

    if (list != this->m_children.end ()) {
	for (const int child : list->second) {
	    if (const auto it = this->m_objects.find (child);
		it != this->m_objects.end () && it->second->getObject ().parent == id) {
		children.push_back (it->second);
	    }
	}
    }

    for (auto* object : this->m_objectsByRenderOrder) {
	if (object->getObject ().parent == id && std::ranges::find (children, object) == children.end ()) {
	    children.push_back (object);
	}
    }

    return children;
}

void CScene::detachChild (const CObject& child) {
    if (const auto& parent = child.getObject ().parent; parent.has_value ()) {
	if (const auto list = this->m_children.find (*parent); list != this->m_children.end ()) {
	    std::erase (list->second, child.getId ());
	}
    }
}

void CScene::attachChild (const CObject& child) {
    const auto& parent = child.getObject ().parent;

    if (!parent.has_value ()) {
	return;
    }

    // sub_1401DDA60 / sub_140196C40: after the parent's existing children in scene order, at the end when the child
    // comes first or a root object is met
    auto& list = this->m_children[*parent];
    std::erase (list, child.getId ());
    const auto layers = this->getLayers ();
    const auto from
	= std::ranges::find_if (layers, [&parent] (const CObject* cur) { return cur->getId () == *parent; });
    size_t position = list.size ();

    if (from != layers.end ()) {
	size_t count = 0;

	for (auto it = std::next (from); it != layers.end (); ++it) {
	    if (*it == &child) {
		position = std::min (count, list.size ());
		break;
	    }

	    const auto& itsParent = (*it)->getObject ().parent;

	    if (itsParent == parent) {
		count++;
	    } else if (!itsParent.has_value ()) {
		break;
	    }
	}
    }

    list.insert (list.begin () + static_cast<std::ptrdiff_t> (position), child.getId ());
}

void CScene::renderPassthroughChildren (int layerId, const LayerTarget& target) {
    this->m_layerTargets.push_back (target);

    // direct children only when visible (slot 13), their subtrees unless they are passthrough layers themselves,
    // which draw their own (sub_1401ECB20)
    for (auto* child : this->childrenOf (layerId)) {
	this->renderPassthroughChild (child);

	if (!isPassthroughImage (*child)) {
	    this->renderPassthroughSubtree (child->getId (), 1);
	}
    }

    this->m_layerTargets.pop_back ();
}

void CScene::renderPassthroughSubtree (int parentId, int depth) {
    if (depth >= 64) {
	return;
    }

    for (auto* child : this->childrenOf (parentId)) {
	this->renderPassthroughChild (child);

	if (!isPassthroughImage (*child)) {
	    this->renderPassthroughSubtree (child->getId (), depth + 1);
	}
    }
}

void CScene::renderPassthroughChild (CObject* object) {
    const auto& debug = this->getContext ().getApp ().getContext ().settings.render.debug;
    if (debug.objectFilter.has_value () && object->getId () != debug.objectFilter.value ()) {
	return;
    }
    if (std::ranges::find (debug.skipObjects, object->getId ()) != debug.skipObjects.end ()) {
	return;
    }

    const auto visibility = this->getContext ().getApp ().getContext ().resolveObjectVisibility (
	object->getId (), object->getObject ().name
    );
    if ((visibility.has_value () && !visibility.value ()) || this->isHiddenByAncestor (*object)) {
	return;
    }

    // lights go into the shared light buffer (sub_140196CE0 from sub_1401ECB20), added onto the scene before the next
    // non-light top level object; a light before any other child still sees the scene's view projection (live WE)
    if (object->is<Objects::CLight> ()) {
	const auto& target = this->m_layerTargets.back ();

	this->renderLightVolume (
	    *object->as<Objects::CLight> (),
	    target.viewProjectionApplied ? target.viewProjection : this->getWorldViewProjection ()
	);
	return;
    }

    timeStep ("render " + object->getObject ().name, [&] { object->render (); });
    // nested layers push and pop their own targets while rendering, look it up again
    this->m_layerTargets.back ().viewProjectionApplied = true;
}

void CScene::renderLightVolume (const Objects::CLight& object, const glm::mat4& viewProjection) {
    const auto& light = object.getLight ();

    // WE sends every light through the same code, but only point and spot lights get a volume matrix
    // (sub_14025D420). Tubes and directional lights would draw the cone through a matrix nothing sets, left out
    if ((light.type != LightType::Point && light.type != LightType::Spot) || !light.castVolumetrics->value->getBool ()
	|| !light.visible->value->getBool ()) {
	return;
    }

    timeStep ("volumetrics " + light.name, [&] {
	const auto shadow = this->m_volumeShadows.find (&light);

	this->m_volumetrics->renderLight (
	    light, this->objectWorldMatrix (light), viewProjection,
	    shadow != this->m_volumeShadows.end () ? &shadow->second : nullptr
	);
    });
}

bool CScene::isTransparentSorted (const CObject& object) {
    const auto cached = this->m_transparentSorted.find (&object);

    if (cached != this->m_transparentSorted.end ()) {
	return cached->second;
    }

    bool sorted = false;

    // particles, lights and text always, images by their material's blending or as passthrough layers without
    if (object.is<Objects::CParticle> () || object.is<Objects::CLight> () || object.is<Objects::CText> ()) {
	sorted = true;
    } else if (object.is<Objects::CImage> ()) {
	const auto& image = object.as<Objects::CImage> ()->getImage ();
	const auto& passes = image.model->material->passes;
	const BlendingMode blending = passes.empty () ? BlendingMode_Normal : passes.front ()->blending;

	sorted = blending == BlendingMode_Translucent || blending == BlendingMode_Additive
	    || (image.model->passthrough && !image.copyBackground->value->getBool ());
    }

    this->m_transparentSorted.emplace (&object, sorted);
    return sorted;
}

std::vector<CObject*> CScene::sortedByDepth (std::vector<CObject*> objects) const {
    // key = origin . view direction, the renderer keeps -row 2 of the view matrix for it (sub_14017FA70); fullscreen
    // and project layers (object flag 0x200) get -inf. Stable, largest key first
    const glm::mat4& view = this->getCamera ().getView ();
    const glm::vec3 forward = -glm::vec3 (view[0][2], view[1][2], view[2][2]);
    std::vector<std::pair<float, CObject*>> keyed;

    keyed.reserve (objects.size ());

    for (auto* object : objects) {
	float key = glm::dot (object->getObject ().origin->value->getVec3 (), forward);

	if (object->is<Objects::CImage> ()) {
	    const auto& model = *object->as<Objects::CImage> ()->getImage ().model;

	    if (model.fullscreen || model.projectlayer) {
		key = -std::numeric_limits<float>::infinity ();
	    }
	}

	keyed.emplace_back (key, object);
    }

    std::ranges::stable_sort (keyed, [] (const auto& a, const auto& b) { return a.first > b.first; });

    for (size_t i = 0; i < keyed.size (); i++) {
	objects[i] = keyed[i].second;
    }

    return objects;
}

bool CScene::quadContainsPoint (const glm::mat4& mvp, const glm::vec2& half, const glm::vec2& ndc) {
    const glm::vec2 corners[] = { { -half.x, -half.y }, { half.x, -half.y }, { half.x, half.y }, { -half.x, half.y } };
    glm::vec2 projected[4];

    for (int i = 0; i < 4; i++) {
	const glm::vec4 clip = mvp * glm::vec4 (corners[i], 0.0f, 1.0f);

	if (clip.w <= 0.0f) {
	    return false;
	}

	projected[i] = glm::vec2 (clip) / clip.w;
    }

    bool positive = false;
    bool negative = false;

    for (int i = 0; i < 4; i++) {
	const glm::vec2 edge = projected[(i + 1) % 4] - projected[i];
	const glm::vec2 toPoint = ndc - projected[i];
	const float cross = edge.x * toPoint.y - edge.y * toPoint.x;

	positive |= cross > 0.0f;
	negative |= cross < 0.0f;
    }

    // a quad seen edge on has no area and nothing to hit
    const glm::vec2 diagonalA = projected[2] - projected[0];
    const glm::vec2 diagonalB = projected[3] - projected[1];

    return !(positive && negative) && (diagonalA.x * diagonalB.y - diagonalA.y * diagonalB.x) != 0.0f;
}

std::optional<glm::vec2> CScene::quadPlanePoint (const glm::mat4& mvp, const glm::vec2& ndc) {
    // clip = x * col0 + y * col1 + col3, and the point lands on ndc when clip.xy = ndc * clip.w
    const glm::vec4& ax = mvp[0];
    const glm::vec4& ay = mvp[1];
    const glm::vec4& at = mvp[3];
    const float a = ax.x - ndc.x * ax.w;
    const float b = ay.x - ndc.x * ay.w;
    const float c = ax.y - ndc.y * ax.w;
    const float d = ay.y - ndc.y * ay.w;
    const float det = a * d - b * c;

    if (std::abs (det) <= 1.1920929e-7f) {
	return std::nullopt;
    }

    const float ex = ndc.x * at.w - at.x;
    const float ey = ndc.y * at.w - at.y;
    const glm::vec2 point = { (ex * d - b * ey) / det, (a * ey - ex * c) / det };

    if (point.x * ax.w + point.y * ay.w + at.w <= 0.0f) {
	return std::nullopt;
    }

    return point;
}

bool CScene::isHiddenByAncestor (const CObject& object) const {
    const auto& appContext = this->getContext ().getApp ().getContext ();
    const Object* current = &object.getObject ();

    // objects nest through "parent"; a child is only shown while every group above it is, whatever
    // its own visible property says (the guard keeps a malformed parent loop from spinning)
    for (int depth = 0; current->parent.has_value () && depth < 64; depth++) {
	const auto* parent = this->getObject (current->parent.value ());

	if (parent == nullptr) {
	    return false;
	}

	const Object& data = parent->getObject ();
	const auto override = appContext.resolveObjectVisibility (parent->getId (), data.name);
	bool visible;

	if (override.has_value ()) {
	    visible = override.value ();
	} else if (data.is<Image> ()) {
	    visible = data.as<Image> ()->visible->value->getBool ();
	} else if (data.is<Text> ()) {
	    visible = data.as<Text> ()->visible->value->getBool ();
	} else if (data.is<Particle> ()) {
	    visible = data.as<Particle> ()->visible->value->getBool ();
	} else {
	    visible = data.groupVisible->value->getBool ();
	}

	if (!visible) {
	    return true;
	}

	current = &data;
    }

    return false;
}

const CObject* CScene::getObject (int id) const {
    const auto object = this->m_objects.find (id);
    return object == this->m_objects.end () ? nullptr : object->second;
}

CObject* CScene::getObject (int id) {
    const auto object = this->m_objects.find (id);
    return object == this->m_objects.end () ? nullptr : object->second;
}

void CScene::setSoundPlaying (int id, bool playing) {
    this->m_soundPlayRequests[id] = playing;

    const auto object = this->m_objects.find (id);

    if (object == this->m_objects.end () || !object->second->is<Objects::CSound> ()) {
	return;
    }

    auto* sound = object->second->as<Objects::CSound> ();

    if (playing) {
	sound->play ();
    } else {
	sound->stop ();
    }
}

void CScene::pauseSound (int id) {
    if (auto* sound = this->getObject (id); sound != nullptr && sound->is<Objects::CSound> ()) {
	sound->as<Objects::CSound> ()->pause ();
    }
}

bool CScene::isSoundPlaying (int id, bool startSilent) const {
    if (const auto* sound = this->getObject (id); sound != nullptr && sound->is<Objects::CSound> ()) {
	return sound->as<Objects::CSound> ()->isPlaying ();
    }

    return this->getSoundPlayRequest (id).value_or (!startSilent);
}

std::optional<bool> CScene::getSoundPlayRequest (int id) const {
    const auto request = this->m_soundPlayRequests.find (id);

    return request == this->m_soundPlayRequests.end () ? std::nullopt : std::optional<bool> (request->second);
}

std::optional<float> CScene::spriteSheetSyncDelay () const {
    if (!this->getScene ().spriteSheetRefreshSync) {
	return std::nullopt;
    }

    // only the first image object, animated or not
    for (const auto* object : this->getLayers ()) {
	if (!object->is<Objects::CImage> ()) {
	    continue;
	}

	const auto* image = object->as<Objects::CImage> ();
	const auto texture = image->getTexture ();

	if (texture == nullptr || !texture->isAnimated () || texture->getFrames ().empty ()) {
	    return 0.0f;
	}

	const auto [frame, elapsed] = image->sharedTextureFrame ();
	return std::max (static_cast<float> (texture->getFrames ()[frame]->frametime) - elapsed, 0.0f);
    }

    return 0.0f;
}

void CScene::loadStaticCamera () {
    if (this->m_staticCameraLoaded) {
	return;
    }

    this->m_staticCameraLoaded = true;

    // 2D scenes without camera paths get the reset camera, the others scene.json's (sub_140186C90); zoom stays
    if (!this->m_camera->isPerspective () && this->getScene ().camera.paths.empty ()) {
	this->m_staticCamera.eye = glm::vec3 (0.0f);
	this->m_staticCamera.center = glm::vec3 (0.0f, 0.0f, -1.0f);
	this->m_staticCamera.up = glm::vec3 (0.0f, 1.0f, 0.0f);
    } else {
	this->m_staticCamera.eye = this->m_camera->getConfiguredEye ();
	this->m_staticCamera.center = this->m_camera->getCenter ();
	this->m_staticCamera.up = this->m_camera->getUp ();
    }
}

bool CScene::wantsPointerButtons () const {
    return this->m_scriptEngine != nullptr && this->m_scriptEngine->wantsPointerButtons ();
}

void CScene::setAudioPolicy (bool muted, std::optional<int> ambientVolume) {
    const std::optional<int> volume = muted ? std::optional<int> (0) : ambientVolume;

    for (const auto& entry : this->m_objects) {
	if (entry.second->is<Objects::CSound> ()) {
	    entry.second->as<Objects::CSound> ()->setVolumeOverride (volume);
	}
    }
}

void CScene::setAudioHushed (bool hushed) {
    for (const auto& entry : this->m_objects) {
	if (entry.second->is<Objects::CSound> ()) {
	    entry.second->as<Objects::CSound> ()->setHushed (hushed);
	}
    }
}
