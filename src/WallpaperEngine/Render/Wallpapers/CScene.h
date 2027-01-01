#pragma once

#include <limits>

#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Render/Camera.h"
#include "WallpaperEngine/Render/DepthResolve.h"
#include "WallpaperEngine/Render/ModelData.h"
#include "WallpaperEngine/Render/PathCurve.h"

#include "WallpaperEngine/Render/CWallpaper.h"
#include "WallpaperEngine/Render/EditorDrawPass.h"
#include "WallpaperEngine/Render/FrameClock.h"
#include "WallpaperEngine/Render/FrameMaterial.h"
#include "WallpaperEngine/Render/LedFrameGrabber.h"
#include "WallpaperEngine/Render/Shaders/ClusteredLighting.h"
#include "WallpaperEngine/Render/ShadowMapping.h"
#include "WallpaperEngine/Render/Ssao.h"
#include "WallpaperEngine/Render/Volumetrics.h"
#include "WallpaperEngine/Scripting/ScriptEngine.h"

#include "WallpaperEngine/Debugging/ThreadSafety.h"
#include <chrono>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <set>
#include <unordered_map>
#include <utility>

namespace WallpaperEngine::Render {
class Camera;
class CObject;
namespace Objects {
    struct ParsedModel;
    struct PuppetRopeEnvironment;
    class CLight;
    namespace Effects {
	class CPass;
    }
}
}

namespace WallpaperEngine::Render::Wallpapers {
using namespace WallpaperEngine::Data::Model;

class CScene final : public CWallpaper {
public:
    int nextPathEntryId () { return this->m_nextPathEntryId++; }
    CScene (
	const Wallpaper& wallpaper, RenderContext& context, AudioContext& audioContext,
	const WallpaperState::TextureUVsScaling& scalingMode, const uint32_t& clampMode, const SoundStart& sounds
    );
    // what a sound made now plays at: the screen's audio policy
    [[nodiscard]] std::optional<int> soundVolumeOverride () const { return this->m_soundVolumeOverride; }
    /** a sound made now waits like the others: the scene is hidden, silenced for a switch or paused */
    [[nodiscard]] bool soundsHeld () const { return this->m_soundsHushed || this->m_soundsPaused; }

    ~CScene () override;

    [[nodiscard]] const Data::Model::Properties& getUserProperties () const;

    [[nodiscard]] Scripting::ScriptEngine& getScriptEngine () const;
    [[nodiscard]] Camera& getCamera () const;

    [[nodiscard]] const Scene& getScene () const;

    // _rt_MipMappedFrameBuffer, made on first use: last frame's scene with mips for
    // REFLECTION's roughness LOD
    std::shared_ptr<const CFBO> requireMipMappedFrameBuffer ();
    // _rt_Reflection, output sized with depth, made on first use
    std::shared_ptr<const CFBO> requireReflectionFrameBuffer ();
    // _rt_FullAlphaMask(Intermediate), R8 at half the output size, made by the first puppet drawing one
    std::shared_ptr<const CFBO> requireAlphaMaskFrameBuffer (bool intermediate);
    /** An object whose program samples _rt_Reflection, it stays out of the reflection pass (object flag 8) */
    void addReflectionReceiver (int id);
    /** WE's _rt_FullDepthBuffer: a copy of the scene depth, made once a frame for the objects that sample it (soft
     *  blending) */
    [[nodiscard]] std::shared_ptr<const CFBO> requireFullDepthBuffer ();
    void addDepthReader (int id) { this->m_depthReaders.insert (id); }
    /** g_DepthLinearizeParams: a depth sample to the distance along the view (common_depth.h) */
    [[nodiscard]] const glm::vec4& getDepthLinearizeParams () const { return this->m_depthLinearizeParams; }
    [[nodiscard]] bool isRenderingReflection () const { return this->m_renderingReflection; }
    void followOutputSize (const std::shared_ptr<CFBO>& fbo, float divisor);
    void followOutputSize (const std::shared_ptr<CFBO>& fbo, const FBO& base);

    [[nodiscard]] int getWidth () const override;
    [[nodiscard]] int getHeight () const override;
    [[nodiscard]] int getCanvasWidth () const override;
    [[nodiscard]] int getCanvasHeight () const override;

    /** The time since this scene's last frame, not the main loop's step: outputs draw at their own pace on Wayland */
    [[nodiscard]] float getDeltaTime () const { return this->m_deltaTime; }
    [[nodiscard]] float getFps () const;
    /** Seconds since the scene was loaded, what wallpaper64.exe keeps in its renderer (+320) and resets past 432000 */
    [[nodiscard]] float getSceneClock () const { return static_cast<float> (this->getSceneSeconds ()); }
    /** The same without a float's rounding, what steps are measured with */
    [[nodiscard]] double getSceneSeconds () const;
    /** The clock of the frame being drawn, for the g_Time uniform */
    [[nodiscard]] const float* getFrameTime () const { return &this->m_frameTime; }
    [[nodiscard]] Objects::PuppetRopeEnvironment getRopeEnvironment () const;
    [[nodiscard]] uint32_t getFrameCounter () const;

    /** g_PointerPosition: the cursor over the output (y from the top), not mirrored by a horizontal flip */
    const glm::vec2* getPointerPosition () const;
    const glm::vec2* getPointerPositionLast () const;
    /** g_PointerState (renderer +164): (button, button, button pressed this frame, 0) */
    const glm::vec4* getPointerState () const;
    /** the cursor in clip space, what the objects' matrices project to */
    [[nodiscard]] glm::vec2 cursorNdc () const;
    [[nodiscard]] glm::vec3 unprojectCursor () const;
    /**
     * The ray through the cursor in the space of unprojectCursor, as WE 2.9's cursor attraction takes it: from the eye
     * in perspective, else from one depth range before the near plane; the direction is normalized
     */
    [[nodiscard]] std::pair<glm::vec3, glm::vec3> cursorRay () const;
    /** Script input.cursorWorldPosition: unprojectCursor in WE's world (y up from the bottom left, z 0 in 2D) */
    [[nodiscard]] glm::vec3 getCursorWorldPosition () const;
    /** Script input.cursorScreenPosition: output pixels from the top left, mirrored like the projection when flipped */
    [[nodiscard]] glm::vec2 getCursorPixelPosition () const;
    [[nodiscard]] glm::vec4 getVisibleUVs () const;
    [[nodiscard]] glm::vec4 getVisibleMargins () const;
    [[nodiscard]] glm::vec4 getVisibleCanvasRegion () const;
    [[nodiscard]] float getOutputAspect () const;
    [[nodiscard]] bool rendersAtOutputSize () const override { return true; }
    [[nodiscard]] bool supersamples () const override { return true; }
    // the camera applies the zoom and offset
    [[nodiscard]] bool zoomsOutputFrame () const override { return false; }
    [[nodiscard]] glm::ivec2 getOutputSize () const { return this->m_outputSize; }
    /** What the buffers that follow the output are sized for, 0 before the first frame */
    [[nodiscard]] glm::ivec2 getOutputBufferSize () const { return this->m_outputBufferSize; }
    [[nodiscard]] int getReductionScale () const { return this->m_reductionScale; }
    [[nodiscard]] const float* getFrameDuration () const { return &this->m_realClock.delta; }
    /** the setting is 0 full, 1 half, 2 quarter */
    [[nodiscard]] static int reductionScale (
	int resolution, float outputWidth, float outputHeight, bool orthographic, int fixedWidth, int fixedHeight
    );
    /** 1 and 0.5 over the client size, refreshed every frame */
    [[nodiscard]] const glm::vec2* getTexelSize () const { return &this->m_texelSize; }
    [[nodiscard]] const glm::vec2* getTexelSizeHalf () const { return &this->m_texelSizeHalf; }
    [[nodiscard]] bool isCursorLeftDown () const { return this->m_cursorLeftDown; }
    const glm::vec2* getParallaxPosition () const;
    [[nodiscard]] glm::vec2 getParallaxOffset (const Data::Model::Object& object) const;
    [[nodiscard]] static glm::mat4 objectLocalMatrix (const Data::Model::Object& object);
    /** T * Rz * Ry * Rx * S down the parent chain, WE's object world matrix */
    [[nodiscard]] glm::mat4 objectWorldMatrix (const Data::Model::Object& object) const;
    /** the same for a layer bent along a path: the path object stands in for its parent (its children don't notice) */
    [[nodiscard]] glm::mat4
    bentWorldMatrix (const Data::Model::Object& object, const Data::Model::PathDeformData& deform) const;
    /** Without scale */
    [[nodiscard]] glm::mat4 objectFrameMatrix (const Data::Model::Object& object) const;
    /** ILayer.setParent. False is WE's "Invalid parent configuration.", the object loses its parent */
    bool setObjectParent (CObject& object, const CObject* parent, int attachment, bool adjustTransforms);
    /** WE's children list order (object +408) */
    [[nodiscard]] std::vector<CObject*> childrenOf (int id) const;
    /** removed after this frame's scripts, lookups skip it until then */
    bool queueDestroyLayer (CObject& object);
    [[nodiscard]] bool isPendingDestroy (const CObject& object) const;
    /** a layer of the scene file a script destroyed in an earlier frame */
    [[nodiscard]] bool isDestroyed (int id) const;
    [[nodiscard]] size_t getPendingDestroyCount () const { return this->m_pendingDestroy.size (); }
    [[nodiscard]] bool scriptsMayReparent () const;

    [[nodiscard]] const std::vector<CObject*>& getObjectsByRenderOrder () const;
    /** Seconds until the first image layer's next sprite frame, nullopt without the flag */
    [[nodiscard]] std::optional<float> spriteSheetSyncDelay () const;
    /** g_Fog* uniforms. Height params come in two versions: WE's world (y up from the bottom) and
     *  the space 2D objects are laid out in here (y down from the center), the same in 3D scenes */
    struct FogUniforms {
	glm::vec3 distanceColor { 0.0f };
	glm::vec4 distanceParams { 0.0f };
	glm::vec3 heightColor { 0.0f };
	glm::vec4 heightParamsWorld { 0.0f };
	glm::vec4 heightParamsLocal { 0.0f };
	glm::vec3 eyeWorld { 0.0f };
	glm::vec3 eyeLocal { 0.0f };
	/** g_ViewForward / g_ViewRight / g_ViewUp (renderer +352 / +364 / +376, WE ids 0x1A to 0x1C): the
	 *  camera's axes in the world, the 2D scenes' camera looks down -z with x right and y up */
	glm::vec3 viewForward { 0.0f, 0.0f, -1.0f };
	glm::vec3 viewRight { 1.0f, 0.0f, 0.0f };
	glm::vec3 viewUp { 0.0f, 1.0f, 0.0f };
    };
    /** HDR scene rendering (WE's renderer flag 0x2000): float buffers, HDR define, object brightness, HDR bloom */
    [[nodiscard]] bool isHDR () const { return this->m_hdr; }
    /** the --msaa sample count the scene draws with, 0 or 1 without */
    [[nodiscard]] int getMsaaSamples () const { return this->m_msaaSamples; }
    [[nodiscard]] DepthResolve& getDepthResolve () { return this->m_depthResolve; }
    [[nodiscard]] bool hasDistanceFog () const { return this->m_fogDistance; }
    [[nodiscard]] bool hasHeightFog () const { return this->m_fogHeight; }
    [[nodiscard]] bool hasFog () const { return this->m_fogDistance || this->m_fogHeight; }
    [[nodiscard]] const FogUniforms& getFog () const { return this->m_fog; }
    [[nodiscard]] glm::ivec2 getOutputResolution () const;
    [[nodiscard]] glm::mat4 getWorldViewProjection (bool perspectiveLayer = false) const;
    void cursorLine (const glm::vec2& ndc, bool perspectiveLayer, glm::vec3& origin, glm::vec3& direction) const;
    /** With WE's depth range (renderer +0x930), for model culling */
    [[nodiscard]] glm::mat4 getCullViewProjection () const;
    [[nodiscard]] const CObject* getObject (int id) const;
    [[nodiscard]] CObject* getObject (int id);
    [[nodiscard]] CObject* getLayerById (long id) const;
    /** Whether the quad (-half..half, z 0) drawn through mvp covers the clip space point ndc. A planar quad stays
     *  convex under projection, so this is WE's ray test done after projecting */
    [[nodiscard]] static bool quadContainsPoint (const glm::mat4& mvp, const glm::vec2& half, const glm::vec2& ndc);
    [[nodiscard]] static std::optional<glm::vec2> quadPlanePoint (const glm::mat4& mvp, const glm::vec2& ndc);
    /** A passthrough layer's buffer while it draws the objects under it, passes that would draw onto
     *  the scene go there instead */
    struct LayerTarget {
	std::shared_ptr<const CFBO> fbo;
	glm::mat4 transform;
	/** copybackground off: alpha blends with MAX (renderer state flag 0x10) */
	bool alphaMax = false;
	glm::mat4 viewProjection;
	/** WE only recomputes the cached view projection lights read once something marks the renderer dirty (+458);
	 *  the layer doesn't, its first drawn child that isn't a light does */
	bool viewProjectionApplied = false;
    };
    [[nodiscard]] const LayerTarget* getLayerTarget () const;
    [[nodiscard]] GLuint getSceneDrawFramebuffer () const;
    bool copyMultisampleDepth (GLuint source, GLuint target, glm::ivec2 size);
    /** Resolves the multisampled objects into the scene buffer, for anything about to read it */
    void resolveMultisample () const;
    void executeEffectFunction (const ImageEffect& effect, const std::string& name) const;
    [[nodiscard]] Objects::Effects::CPass* findEffectMaterial (const ImageEffect& effect, size_t passIndex) const;
    [[nodiscard]] bool isDrawnByPassthroughLayer (const CObject& object) const;
    void renderPassthroughChildren (int layerId, const LayerTarget& target);
    void renderLightVolume (const Objects::CLight& object, const glm::mat4& viewProjection);
    [[nodiscard]] bool isHiddenByAncestor (const CObject& object) const;
    [[nodiscard]] std::optional<bool> visibilityOverride (const CObject& object) const;
    /** the visibility an override gives it, else its own */
    [[nodiscard]] bool isVisible (const CObject& object) const;
    [[nodiscard]] bool isShown (const CObject& object) const;

    [[nodiscard]] const glm::vec3* getLightsPosition () const { return this->m_lightsPosition; }
    [[nodiscard]] const glm::vec4* getLightsColorPremultiplied () const { return this->m_lightsColorPremultiplied; }
    [[nodiscard]] const glm::vec4* getLightsColorRadius () const { return this->m_lightsColorRadius; }
    /**
     * LightingV1 uniforms: up to 15 lights per type in the order lit materials index them, and the
     * counts their LIGHTS_* defines get. The shadow counts stay 0 with shadows off (--shadows disabled)
     */
    struct LightLayout : Shaders::LightCounts {
	// WE 2.9's loop (its common_pbr_2.h in the assets): point and spot lights, then tubes, in one list with their
	// shadow and cookie flags per light, refilled every frame; the arrays per kind stay as they are
	bool clustered = false;
	int clusterCapacity = Shaders::kClusterLightStep;
    };
    struct LightingV1 : LightLayout {
	glm::vec4 pointColor[Shaders::kLightsPerKind] = {};
	glm::vec4 pointOrigin[Shaders::kLightsPerKind] = {};
	glm::vec4 spotColor[Shaders::kLightsPerKind] = {};
	glm::vec4 spotOrigin[Shaders::kLightsPerKind] = {};
	glm::vec4 spotDirection[Shaders::kLightsPerKind] = {};
	glm::vec4 spotExponent[Shaders::kLightsPerKind] = {};
	glm::vec4 tubeColor[Shaders::kLightsPerKind] = {};
	glm::vec4 tubeOriginA[Shaders::kLightsPerKind] = {};
	glm::vec4 tubeOriginB[Shaders::kLightsPerKind] = {};
	glm::vec4 directionalColor[Shaders::kLightsPerKind] = {};
	glm::vec4 directionalDirection[Shaders::kLightsPerKind] = {};
	glm::mat4 featureProjection[Shaders::kFeatureProjections] = {};
	glm::vec4 featureProjectionTransform[Shaders::kFeatureProjections] = {};
	glm::vec4 pointShadowProjection[3] = {};
	glm::vec4 pointShadowProjectionTransform[3] = {};
	glm::vec4 clusterOrigin[Shaders::kClusterLights] = {};
	glm::vec4 clusterColor[Shaders::kClusterLights] = {};
	glm::vec4 clusterDirection[Shaders::kClusterLights] = {};
	glm::vec4 clusterExtra[Shaders::kClusterLights] = {};
	glm::mat4 clusterProjection[Shaders::kClusterProjections] = {};
	glm::vec4 clusterProjectionTransform[Shaders::kClusterProjections] = {};
	glm::vec4 clusterPointProjection[Shaders::kClusterProjections] = {};
	glm::vec4 clusterCounts = {};
	glm::vec4 featureShadowParams[Shaders::kFeatureProjections] = {};
    };
    [[nodiscard]] const LightingV1& getLightingV1 () const { return this->m_lightingV1; }
    /** another number after every change of the light arrays, never one that another scene had */
    [[nodiscard]] uint64_t getLightingSerial () const { return this->m_lightingSerial; }
    /** light counts the LightingV1 module is generated for: WE 2.9 rules, see CSceneLoad.cpp */
    [[nodiscard]] static Shaders::LightCounts lightingV1Counts (const Data::Model::Scene& scene, bool shadows);
    /** the same with assets from before WE 2.9 */
    [[nodiscard]] static Shaders::LightCounts lightConfigCounts (const Data::Model::Scene& scene, bool shadows);
    /** a script may add lights or change their kind while the scene runs, WE 2.9 lights with those as well */
    [[nodiscard]] static bool scriptsMakeLights (const Data::Model::SceneData& scene);
    /** whether the assets' common_pbr_2.h is WE 2.9's, which needs its own LightingV1 loop */
    [[nodiscard]] static bool usesClusteredLighting (const Assets::AssetLocator& assets);
    /** the combos a pass gets from its blending: NATIVEBLENDPREP, with assets from before 2.9 ADDITIVE /
     * ALPHATOCOVERAGE */
    static void addBlendingCombos (Data::Model::ComboMap& combos, Data::Model::BlendingMode blending, bool current);
    /** WE's shadow setting (renderer +428): 0 off, 1 low .. 4 ultra, LIGHTS_SHADOW_MAPPING_QUALITY */
    [[nodiscard]] int getShadowQuality () const { return this->m_shadowQuality; }
    /** WE 2.9's PCSS: the pcss setting with shadow quality high or ultra (renderer +479, +476 >= 3) */
    [[nodiscard]] bool usesPcss () const { return this->m_pcss; }
    [[nodiscard]] const std::shared_ptr<const CFBO>& getShadowAtlas () const { return this->_rt_shadowAtlas; }
    [[nodiscard]] ShadowMapping& getShadowMapping () const { return *this->m_shadowMapping; }
    [[nodiscard]] const Ssao& getSsao () const { return *this->m_ssao; }
    /** WE 2.9's SSAO prepass draws it: a visible model that no passthrough layer draws */
    [[nodiscard]] bool isSsaoOccluder (const CObject& object) const;
    [[nodiscard]] bool isShadowCasterVisible (const CObject& object) const;
    [[nodiscard]] std::shared_ptr<const TextureProvider> getLightCookie () const;
    /** a light's "cookie" or the stock one, the missing texture for a file that is not there */
    [[nodiscard]] std::shared_ptr<const TextureProvider> cookieTexture (const std::string& cookie) const;
    /** the same while a frame is drawn: looked up once per view, until the lights or a script change it */
    [[nodiscard]] std::shared_ptr<const TextureProvider> getDrawnLightCookie () const;
    void forgetLightCookie () const { this->m_drawnCookie.reset (); }
    [[nodiscard]] std::shared_ptr<const TextureProvider> getMissingTexture () const;
    [[nodiscard]] GLuint getNullTexture () const;
    [[nodiscard]] bool hasNamedLayerBuffer (int id) const;
    [[nodiscard]] std::vector<CObject*> getLayers () const;
    [[nodiscard]] int getObjectIndex (const CObject* object) const;
    /** the layer a script means by a number, nullptr past the end */
    [[nodiscard]] CObject* getLayerAt (uint32_t index) const;

    void setAudioPolicy (bool muted, std::optional<int> ambientVolume) override;
    void setAudioHushed (bool hushed) override;
    void setPause (bool newState) override;
    void setStaged (bool staged) override;
    [[nodiscard]] bool wantsPointerButtons () const override;

    void setSoundPlaying (int id, bool playing);
    [[nodiscard]] std::optional<bool> getSoundPlayRequest (int id) const;
    void pauseSound (int id);
    [[nodiscard]] bool isSoundPlaying (int id, bool startSilent) const;

    Render::CObject* createLayer (const std::string& scriptPath);
    [[nodiscard]] static std::optional<std::pair<std::string, std::string>>
    createLayerKey (const std::string& scriptPath);
    Render::CObject* createLayerFromConfig (Data::JSON::JSON config);
    /** WE 2.9 IScene.setActiveCamera: a visible camera layer of the scene or null for the automatic one */
    bool setActiveCamera (CObject* camera);
    [[nodiscard]] CObject* getActiveCamera () const { return this->m_activeCamera; }
    /** WE 2.9 IScene.duplicateLayer: the layer and everything under it as they are now, null over WE's object limit */
    Render::CObject* duplicateLayer (const Render::CObject& layer);

    bool sortLayer (CObject* object, uint32_t index);

    // WE's static scene camera (scene +280 eye, +292 center, +304 up, +316 zoom): get/setCameraTransforms (engine slots
    // 13 / 14), used without a camera object or path
    struct StaticCamera {
	glm::vec3 eye { 2.0f };
	glm::vec3 center { 0.0f };
	glm::vec3 up { 0.0f, 1.0f, 0.0f };
	float zoom = 1.0f;
    };
    StaticCamera& getStaticCamera () { return this->m_staticCamera; }

    uint32_t createModelData (const ModelData::Config& config, ModelData::Error& error);
    void applyModelData (uint32_t token, const ModelData::Config& config, bool replace, ModelData::Error& error);
    void destroyModelData (uint32_t token);
    /** A model layer's reference, released with releaseModelData */
    std::shared_ptr<ModelData::Model> acquireModelData (int token);
    void releaseModelData (uint32_t token);
    /** Read once per scene load and shared, like WE's model map */
    [[nodiscard]] std::shared_ptr<const std::vector<char>> readModelFile (const std::string& filename);
    void storeParsedModel (const std::string& filename, std::shared_ptr<Objects::ParsedModel> parsed);
    [[nodiscard]] std::shared_ptr<Objects::ParsedModel> takeParsedModel (const std::string& filename);

protected:
    void appendLayer (CObject* object);
    /** The program check: the material's first pass shader against a vertex format */
    ModelData::Error checkModelDataMaterial (const std::string& material, uint32_t format);
    void loadStaticCamera ();
    void renderFrame (const glm::ivec4& viewport) override;
    void renderFrameSteps (const glm::ivec4& viewport);
    void feedLeds ();
    void updateMouse (const glm::ivec4& viewport);
    void dispatchCursorEvents ();

    friend class CWallpaper;

private:
    [[nodiscard]] std::optional<Data::JSON::JSON>
    workshopAliased (const Data::JSON::JSON& config, std::initializer_list<const char*> keys) const;
    [[nodiscard]] std::optional<glm::vec2>
    firstImageCanvas (const Scene& scene, std::shared_ptr<const TextureProvider>& texture) const;
    Render::CObject* buildLayer (Data::JSON::JSON layerJson, bool keepScriptId = false);
    [[nodiscard]] int scriptLayerId (const Data::JSON::JSON& layerJson) const;
    void pointAtCopies (const std::map<int, int>& copies);
    void markEmitterSources (const Object& object);
    [[nodiscard]] bool layerLimitReached () const;
    int allocateLayerId ();
    Render::CObject* createPlaceholderLayer ();

    void setupCamera (const Scene& scene);
    void setupHdrAndLighting (const Scene& scene);
    void setupSceneTargets (const Scene& scene);
    static void breakParentLoops (const Scene& scene);
    void prefetchSceneTextures (RenderContext& context, const Scene* scene);
    void queueWarmUpTasks (RenderContext& context, const Scene& scene);
    void createSceneObjects (RenderContext& context, const Scene* scene);
    void orderObjects (const Scene& scene);
    void createBloomBuffers (uint32_t sceneWidth, uint32_t sceneHeight);

    void expandCanvasToContent (
	const Scene& scene, float width, float height, float& canvasWidth, float& canvasHeight
    ) const;

    /** Refreshes the light slots from the light objects after scripts ran */
    void updateLights ();
    void updateLightingV1 ();
    [[nodiscard]] bool isDrawn (const CObject& object) const;
    struct LightingSlots {
	int pointsLeft {};
	int pointSlot[2] {};
	int pointShadowsLeft {};
	int pointShadow = 0;
	int spotsLeft {};
	int spotShadowsLeft[2] {};
	int spotCookiesLeft {};
	int spotSlot[4] {};
	int featureSlot[4] {};
	int featuresLeft {};
	int tube = 0;
	int directionalSlot[2] {};
	int directionalEnd[2] {};
    };
    struct LightingFrame {
	glm::vec3 eye;
	glm::vec3 forward;
	bool orthographic;
	bool shadows;
	int tile;
	int featureCapacity;
    };
    struct LightInput {
	const Light& light;
	const glm::mat4& world;
	glm::vec3 color;
	float radius;
	float exponent;
	glm::vec3 origin;
	bool shadowed;
    };
    void placePointLight (const LightInput& input, LightingSlots& slots, const LightingFrame& frame);
    void addPointShadow (
	const Light& light, const glm::mat4& projection, const glm::vec3& origin, int tile, glm::vec4& pointProjection,
	glm::vec4& transform
    );
    void addSpotShadow (const Light& light, const glm::mat4& projection, int tile, glm::vec4& transform);
    void placeSpotLight (const LightInput& input, LightingSlots& slots, const LightingFrame& frame);
    void placeTubeLight (const LightInput& input, LightingSlots& slots, const LightingFrame& frame);
    void placeDirectionalLight (const LightInput& input, LightingSlots& slots, const LightingFrame& frame);
    void updateClusteredLighting (const std::vector<const Light*>& lights, const LightingFrame& frame);
    [[nodiscard]] glm::mat4 pointShadowProjection (const Light& light, float radius, bool orthographic) const;
    [[nodiscard]] float pcssPenumbra (const Light& light) const;
    [[nodiscard]] std::vector<const Light*> sortedLightingV1Lights () const;
    void updateCamera ();
    void updateCameraPath (float dt, glm::vec3& eye, glm::vec3& center, glm::vec3& up, float& zoom);
    void renderPostProcessing ();
    [[nodiscard]] glm::ivec2 backBufferSize () const;
    void renderCameraFade ();
    [[nodiscard]] bool drawsImageAdjustments () const override { return true; }
    void renderBloom ();
    void renderHDRBloom ();
    [[nodiscard]] glm::vec2 combineRenderVar () const;
    void updateMipMappedFrameBuffer () const;
    void renderReflection ();
    bool prepareMultisample ();
    void releaseMultisample ();
    void paintLetterbox () const;
    void updateFog (const glm::vec3& eye);
    void updateParallax ();
    [[nodiscard]] int nextFreeLightSlot () const;
    void renderSceneObject (CObject* cur);
    /** Draw call of an object under a passthrough layer, WE walks the rest of the subtree depth first */
    void renderPassthroughSubtree (int parentId, int depth);
    void renderPassthroughChild (CObject* object);
    [[nodiscard]] glm::mat4 parentChainMatrix (const Data::Model::Object& object, bool scaled) const;
    [[nodiscard]] std::optional<glm::mat4>
    pathFollowMatrix (const Data::Model::Object& follower, const CObject& path) const;

public:
    [[nodiscard]] const PathCurve* pathCurve (int id) const;

private:
    void holdSounds () const;
    void idleVideoTextures () const;
    void stepClock ();
    struct SampledPath {
	std::shared_ptr<const Data::Model::PathData> data;
	int quality;
	PathCurve curve;
    };
    mutable std::map<int, SampledPath> m_pathCurves;
    [[nodiscard]] int passthroughDepth (const CObject& object, int level = 0) const;
    void walkParents (const CObject& object, const CObject* parent, int& parentDepth, int& steps, bool& loops) const;
    void keepWorldPlace (
	CObject& object, const CObject* parent, int attachment, const std::optional<std::string>& attachmentName
    );
    /** Back to front along the camera's view direction, WE's transparent sort */
    [[nodiscard]] std::vector<CObject*> sortedByDepth (std::vector<CObject*> objects) const;
    /** transparentsorting list membership, decided when the object is created (object flag 0x100) */
    [[nodiscard]] bool isTransparentSorted (const CObject& object);

    Render::CObject* createObject (const Object& object);
    void createObjectDependencies (const Object& object);
    /** Deletes every render object, the constructor does it too when it fails (the destructor doesn't run then) */
    void destroyObjects ();
    Render::CObject* dispatchObjectType (const Object& object);
    Render::CObject* constructObject (const Object& object);
    void addObjectToRenderOrder (const Object& object);

    std::unique_ptr<Scripting::ScriptEngine> m_scriptEngine;
    ObjectUniquePtr m_settingsScriptsData;
    std::unique_ptr<Scripting::ScriptableObject> m_settingsScripts;
    std::unique_ptr<Camera> m_camera;
    std::map<int, CObject*> m_objects = {};
    std::set<int> m_objectsInCreation = {};
    std::set<int> m_objectsInRenderOrderWalk = {};
    std::map<int, bool> m_soundPlayRequests = {};
    ModelData::Store m_modelData;
    Debugging::Mutex m_modelFilesMutex;
    std::map<std::string, std::shared_ptr<const std::vector<char>>> m_modelFiles LWE_GUARDED_BY (m_modelFilesMutex)
	= {};
    std::map<std::string, std::shared_ptr<Objects::ParsedModel>> m_parsedModels LWE_GUARDED_BY (m_modelFilesMutex) = {};
    bool m_loading = true;
    std::optional<int> m_soundVolumeOverride;
    StaticCamera m_staticCamera;
    bool m_staticCameraLoaded = false;
    std::map<std::pair<std::string, uint32_t>, ModelData::Error> m_modelDataMaterialChecks = {};
    [[nodiscard]] size_t layerSlot (uint32_t index) const;

    std::vector<CObject*> m_objectsByRenderOrder = {};
    std::vector<CObject*> m_sceneCameras = {};
    CObject* m_scriptedCamera = nullptr;
    mutable std::optional<std::pair<glm::vec3, std::shared_ptr<const TextureProvider>>> m_drawnCookie;
    /** the camera layer the view came from last frame, for cameraactivated / cameradeactivated */
    CObject* m_activeCamera = nullptr;
    [[nodiscard]] bool cameraUsable (const CObject& camera) const;
    glm::vec2 m_cameraEye = {};
    int m_pathIndex = 0;
    int m_pathKey = 0;
    float m_pathTime = 0.0f;
    float m_cameraFade = 0.0f;
    FogUniforms m_fog;
    std::unique_ptr<Volumetrics> m_volumetrics;
    std::unique_ptr<LedFrameGrabber> m_ledGrabber;
    std::vector<uint8_t> m_ledFrame;
    std::chrono::steady_clock::time_point m_ledNext = {};
    bool m_fogDistance = false;
    bool m_fogHeight = false;
    bool m_hdr = false;
    bool m_displayHDR = false;
    struct FrameMaterials {
	std::unique_ptr<FrameMaterial> combine;
	std::unique_ptr<FrameMaterial> combineWithoutBloom;
	std::unique_ptr<FrameMaterial> downsampleQuarterBloom;
	std::unique_ptr<FrameMaterial> downsampleEighthBlurV;
	std::unique_ptr<FrameMaterial> blurHBloom;
	std::unique_ptr<FrameMaterial> hdrDownsampleBloom;
	std::unique_ptr<FrameMaterial> hdrDownsample;
	std::unique_ptr<FrameMaterial> hdrUpsample;
	std::unique_ptr<FrameMaterial> hdrUpsampleCubic;
	std::unique_ptr<FrameMaterial> fade;
    };
    std::unique_ptr<FrameMaterials> m_frameMaterials;
    std::vector<std::shared_ptr<CFBO>> m_hdrBloomLevels;
    // backs createLayer() objects, must outlive them
    std::map<int, ObjectUniquePtr> m_dynamicObjectData = {};
    // WE's id counter after the load, script made layers take the next ones
    Data::Model::ObjectIds m_ids = {};
    int m_unreachableLayerId = std::numeric_limits<int>::min ();
    std::map<std::string, std::string> m_createLayerAliases = {};
    glm::vec2 m_mousePosition = {};
    glm::vec2 m_pointerPosition = {};
    glm::vec2 m_pointerPositionLast = {};
    glm::vec4 m_pointerState = {};
    glm::vec2 m_mousePositionNormalized = {};
    glm::vec2 m_cursorScreen = {};
    glm::vec2 m_mousePositionViewport = {};
    glm::ivec2 m_outputSize = {};
    int m_reductionScale = 1;
    glm::vec2 m_texelSize = { 1.0f, 1.0f };
    glm::vec2 m_texelSizeHalf = { 0.5f, 0.5f };
    glm::vec2 m_cameraParallax = {};
    glm::vec2 m_parallaxPosition = { 0.5f, 0.5f };
    glm::vec2 m_parallaxBias = {};
    bool m_cursorLeftDown = false;
    double m_startTime = 0.0;
    std::optional<double> m_drawnAt;
    float m_deltaTime = 0.0f;
    bool m_soundsHushed = false;
    bool m_soundsPaused = false;
    float m_frameTime = 0.0f;
    uint32_t m_frameCounter { 0 };
    /** WE 2.9 numbers camera path entries across the scene in load order, from 2 (live probe) */
    int m_nextPathEntryId = 2;
    FrameClock m_realClock;
    glm::vec3 m_lightsPosition[4] = {};
    glm::vec4 m_lightsColorPremultiplied[3] = {};
    glm::vec4 m_lightsColorRadius[4] = {};
    LightingV1 m_lightingV1;
    uint64_t m_lightingSerial = 0;
    /** the light arrays hold lights, or were never filled */
    bool m_lightsPacked = true;
    void touchLighting ();
    int m_shadowQuality = 0;
    bool m_pcss = false;
    std::vector<ShadowMapping::Entry> m_shadowEntries = {};
    std::unordered_map<const Data::Model::Light*, Volumetrics::Shadow> m_volumeShadows = {};
    std::unique_ptr<ShadowMapping> m_shadowMapping;
    std::unique_ptr<Ssao> m_ssao;
    std::unique_ptr<EditorDrawPass> m_editorDraw;
    EditorDrawPass& editorDrawPass ();
    glm::vec2 m_cursorLastScenePosition = {};
    std::set<int> m_cursorInside = {};
    std::set<int> m_cursorPressed = {};
    std::vector<LayerTarget> m_layerTargets = {};
    std::map<const CObject*, bool> m_transparentSorted = {};
    std::shared_ptr<const CFBO> _rt_shadowAtlas = nullptr;
    std::shared_ptr<const CFBO> _rt_MipMappedFrameBuffer = nullptr;
    std::shared_ptr<CFBO> _rt_Reflection = nullptr;
    std::shared_ptr<CFBO> _rt_FullAlphaMask = nullptr;
    std::shared_ptr<CFBO> _rt_FullAlphaMaskIntermediate = nullptr;
    std::set<int> m_reflectionReceivers = {};
    std::shared_ptr<CFBO> _rt_FullDepthBuffer = nullptr;
    std::set<int> m_depthReaders = {};
    bool m_depthCopied = false;
    glm::vec4 m_depthLinearizeParams = glm::vec4 (0.0f, 1.0f, 1.0f, 0.0f);
    void updateDepthLinearizeParams ();
    void copyFullDepth ();
    int m_msaaSamples = 0;
    bool m_msaaActive = false;
    GLuint m_msaaFramebuffer = GL_NONE;
    GLuint m_msaaColor = GL_NONE;
    GLuint m_msaaDepth = GL_NONE;
    DepthResolve m_depthResolve;
    int m_msaaFirstSample = 0;
    glm::ivec2 m_msaaSize = {};
    bool m_renderingReflection = false;
    struct OutputSizedBuffer {
	std::weak_ptr<CFBO> fbo;
	float divisor = 1.0f;
	const FBO* base = nullptr;

	[[nodiscard]] glm::uvec2 sizeFor (glm::ivec2 output) const;
    };
    std::vector<OutputSizedBuffer> m_outputSizedBuffers = {};
    glm::ivec2 m_outputBufferSize = {};
    void resizeOutputBuffers (glm::ivec2 size);
    mutable std::optional<bool> m_scriptsMayReparent = std::nullopt;
    /** WE's order (object +408) */
    std::unordered_map<int, std::vector<int>> m_children = {};
    void attachChild (const CObject& child);
    void detachChild (const CObject& child);
    std::set<CObject*> m_pendingDestroy = {};
    std::vector<CObject*> m_destroyedObjects = {};
    struct DestroyedLayer {
	CObject* object;
	uint32_t frame;
    };
    std::vector<DestroyedLayer> m_releasableLayers = {};
    [[nodiscard]] bool isReleasable (const CObject& object) const;
    void releaseDestroyedLayers ();
    void releaseLayerModel (int id);
    void destroyPendingLayers ();
    /** a layer that goes leaves every list that is read without it */
    void forgetObject (const CObject& object);
    mutable std::shared_ptr<const TextureProvider> m_missingTexture = nullptr;
    mutable std::set<std::string> m_missingCookies = {};
    /** by name, each counted as used: a video or GIF one plays while a light projects it */
    struct Cookie {
	std::shared_ptr<const TextureProvider> texture;
	uint32_t drawnFrame = 0;
    };
    mutable std::map<std::string, Cookie> m_cookies = {};
    mutable GLuint m_nullTexture = GL_NONE;
};
}
