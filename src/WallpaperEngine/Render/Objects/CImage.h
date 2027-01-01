#pragma once

#include "CRenderable.h"
#include "WallpaperEngine/Render/CObject.h"
#include "WallpaperEngine/Render/Objects/Effects/CPass.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"

#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Render/Shaders/Shader.h"

#include "../TextureProvider.h"
#include "PuppetCasterLocations.h"
#include "PuppetClipping.h"
#include "PuppetRig.h"
#include "WallpaperEngine/Render/Objects/PathRibbonMesh.h"
#include "WallpaperEngine/Render/PathRibbon.h"
#include "WallpaperEngine/Scripting/ScriptableObject.h"

#include <array>
#include <chrono>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <limits>
#include <optional>
#include <set>
#include <vector>

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Scripting;
namespace WallpaperEngine::Render::Objects::Effects {
class CMaterial;
class CPass;
}

namespace WallpaperEngine::Render::Objects {
struct PuppetBlendMesh {
    std::string material;
    uint32_t rows = 0;
    uint32_t format = 0;
    size_t vertices = 0;
    uint32_t vertexBytes = 0;
    size_t indices = 0;
    uint32_t indexBytes = 0;
};

struct DynamicBuffer {
    GLuint id = GL_NONE;
    GLsizeiptr capacity = 0;
};

struct PuppetMeshFile;

struct PuppetMorphTargets {
    float scale = 0.0f;
    uint32_t vertexCount = 0;
    std::vector<glm::vec4> texels;
    bool alpha = false;
    /** mesh flag 0x2000 (MORPHING_MODIFIERS): bone, 1 for an axis rule, smoothstep edges */
    struct BoneRule {
	uint32_t bone = 0;
	float axis = 0.0f;
	float edge0 = 0.0f;
	float edge1 = 0.0f;
    };
    std::vector<BoneRule> boneRules;
    std::vector<std::string> names;
};

class CImage final : public CRenderable, public ScriptableObject {
    friend CObject;

public:
    CImage (Wallpapers::CScene& scene, const Image& image);
    ~CImage () override;

    void setup () override;
    void render () override;

    void updateTextures () const override;
    void idleVideoTextures () const override;
    /** Cursor hit test: the layer's quad as it is drawn, rotation and parallax included, ndc in the
     *  scene buffer's clip space. Fullscreen layers are always hit */
    [[nodiscard]] bool hitTest (const glm::vec2& ndc);
    /** A cursor event's localPosition: (u * width, (1 - v) * height) of the unscaled layer, from its top left, where
     *  the cursor meets the quad's plane, off the quad too. Zero when it doesn't meet the plane */
    [[nodiscard]] glm::vec2 cursorLocalPosition (const glm::vec2& ndc);
    /** hitBox: puppet bone box under the cursor */
    [[nodiscard]] std::optional<std::string> cursorHitBox (const glm::vec2& ndc) const;
    void renderPassthroughChildren (const std::shared_ptr<const CFBO>& buffer);
    /**
     * --effect-bounds: draws an effect pass only over the part of the layer buffer its mask can change. The pass
     * reads one buffer of the ping-pong pair and writes the other; both hold the same picture first (`buffersEqual`,
     * one full copy when they don't yet), the pass draws its region into the written one, and the region is copied
     * back, so the pair holds the new picture and nothing outside the region was touched. False when the pass has
     * to be drawn the usual way.
     */
    bool renderBounded (Effects::CPass* pass, bool buffersEqual);
    /** only layers with renderable flag 0x10 get a named _a buffer, the rest and every _b are pooled */
    [[nodiscard]] bool usesPooledBuffer () const;
    /** renderable +800: 1 per visible effect (0 for shapes) plus its compose passes */
    [[nodiscard]] int effectBufferPasses () const;
    /** WE's buffer name for index, empty when WE has no such buffer */
    [[nodiscard]] std::string layerBufferName (int index) const;
    [[nodiscard]] const Image& getImage () const;
    [[nodiscard]] Effects::CPass* getOwnMaterialPass (size_t index) const;
    [[nodiscard]] glm::vec2 getSize () const;
    /** Another object samples this layer's composite FBO, so its passes run even while it's hidden */
    void markAsDependency ();
    /** a particle layer made by a script emits from this image, which then draws into its buffer while hidden too */
    void markAsEmitterSource ();
    /** a script gave this layer its first child, which a passthrough layer draws into its buffer */
    void takePassthroughChild ();
    [[nodiscard]] bool copiesForReaders () const;
    [[nodiscard]] bool drawsPassthroughChildren () const { return this->m_hasPassthroughChildren; }

    [[nodiscard]] GLuint getSceneSpacePosition () const;
    [[nodiscard]] GLuint getCopySpacePosition () const;
    [[nodiscard]] GLuint getPassSpacePosition () const;
    [[nodiscard]] GLuint getTexCoordCopy () const;
    [[nodiscard]] GLuint getTexCoordPass () const;
    /** copy is x, y, right, bottom */
    void uploadSceneTexCoords (const glm::vec4& copy);

    [[nodiscard]] const float& getBrightness () const override;
    [[nodiscard]] const float& getUserAlpha () const override;
    [[nodiscard]] const float& getAlpha () const override;
    [[nodiscard]] const glm::vec3& getColor () const override;
    [[nodiscard]] bool showsUserTextureOnSolidLayer () const;
    [[nodiscard]] const glm::vec4& getColor4 () const override;
    [[nodiscard]] const glm::vec3& getCompositeColor () const override;

    /** WE 2.9 object flags 0x1800: castshadow on a puppet layer that can be drawn into shadow maps */
    [[nodiscard]] bool castsPuppetShadow () const;
    /** shadowcasterpuppet into the bound shadow viewport, with WE's virtual depth when the layer has it */
    void renderPuppetShadowCaster (
	const PuppetCasterLocations& at, const glm::mat4& viewProjection, const glm::mat4& direct3D
    );
    [[nodiscard]] static PuppetCasterLocations puppetCasterLocations (GLuint program);

    void pinpongFramebuffer (std::shared_ptr<const CFBO>* drawTo, std::shared_ptr<const TextureProvider>* asInput);

    /** Bone matrix times the attachment point's matrix in puppet space */
    [[nodiscard]] std::optional<glm::mat4> getAttachmentMatrix (const std::string& name) const;

    /** Per frame puppet update (WE's image update): animation, physics and the bone matrices, before
     *  the scripts run so they read and change this frame's pose */
    void updatePuppetPose ();

    // IImageLayer bone access (2.8.42): glm column-vector matrices, same memory as WE's; scene = object
    // world * bone, local = relative to the parent bone. Valid while hasPuppetPose()
    [[nodiscard]] bool hasPuppetPose () const;
    /** first target of that name, -1 for none */
    [[nodiscard]] int getBlendShapeIndex (const std::string& name) const;
    /** 0 out of range */
    [[nodiscard]] float getBlendShapeWeight (int target) const;
    /** holds until the next update resets the weights */
    void setBlendShapeWeight (int target, float weight);
    [[nodiscard]] const std::vector<PuppetBone>& getPuppetBones () const { return this->m_rig.bones; }
    [[nodiscard]] PuppetRig& getRig () { return this->m_rig; }
    [[nodiscard]] const PuppetRig& getRig () const { return this->m_rig; }
    /** WE's image world (vtable slot 16): the object's world moved by the alignment offset */
    [[nodiscard]] glm::mat4 worldMatrix () const;
    [[nodiscard]] int findPuppetBone (const std::string& name) const;
    [[nodiscard]] const glm::mat4& getPuppetBoneTransform (int bone) const;
    void setPuppetBoneTransform (int bone, const glm::mat4& transform);
    [[nodiscard]] const glm::mat4& getPuppetLocalBoneTransform (int bone) const;
    void setPuppetLocalBoneTransform (int bone, const glm::mat4& transform);
    void applyPuppetBonePhysicsImpulse (int bone, const glm::vec3& directional, const glm::vec3& angularDegrees);
    void resetPuppetBonePhysics (int bone);

    // ITextureAnimation (2.8.42): a layer's own clock for its animated texture; pause, stop, setFrame and
    // rate != 1 detach it from the shared clock, join reattaches
    struct TextureAnimation {
	/** +72 */
	bool detached = false;
	/** +224 */
	bool playing = true;
	/** +228 */
	float rate = 1.0f;
	/** +232/+236: the frame and the time spent in it */
	int frame = 0;
	float time = 0.0f;
    };

    [[nodiscard]] TextureAnimation* getTextureAnimation ();
    [[nodiscard]] std::pair<int, float> sharedTextureFrame () const;
    [[nodiscard]] int getTextureFrameCount () const;
    [[nodiscard]] float getTextureDuration () const;
    /** WE's tail: a detached, playing animation moves by frametime * rate, before scripts run */
    void updateTextureAnimation (float frametime);
    [[nodiscard]] std::optional<int> getTextureFrameOverride () const override;

protected:
    void setupPasses ();
    void rebuildActivePasses ();
    /** Fullscreen layers over the scene buffer keep their buffers at the output's size */
    [[nodiscard]] bool followsOutputSize () const;
    /** general.resolution: the size of the layer's buffers when the scene halves them */
    [[nodiscard]] glm::vec2 reducedBufferSize (glm::vec2 size) const;
    void addEffectPasses (const ImageEffect& effect);
    [[nodiscard]] bool effectVisibilityChanged () const;

    void updateScreenSpacePosition ();
    void updateEffectTextureProjection ();
    void updateLightingTransform (
	const glm::mat4& sceneTransform, const std::optional<std::pair<glm::mat4, glm::mat4>>& objectTransform,
	const glm::mat4& screen
    );

    [[nodiscard]] glm::mat4 getViewProjection () const;

private:
    Effects::CPass* m_fogPass = nullptr;

private:
    bool loadPuppetMesh (const glm::vec2& size);
    void uploadPuppetScaledTexCoords (const glm::vec2& size);
    void readPuppetPartRanges (const std::vector<char>& data, const PuppetMeshFile& mesh);
    void readPuppetClippingMasks (const std::vector<char>& data, const PuppetMeshFile& mesh);
    void loadPuppetSkeleton (const std::vector<char>& data, const PuppetMeshFile& mesh, const std::string& name);
    void updatePuppetPositionBuffer (const glm::vec2& size);
    void updatePuppetSkinning ();
    [[nodiscard]] ComboMap puppetVertexAlphaCombos () const;
    void updatePuppetVertexAlpha (const std::vector<float>& morphAlpha);
    void setupPuppetGeometryCallback (Effects::CPass* pass) const;
    [[nodiscard]] bool litDrawsDirect () const;
    void scanImageDependencies ();
    void addBasePasses ();
    void addEffectPassList (
	const std::vector<int>& skipEffects, std::vector<const DynamicValue*>& passVisibility,
	std::vector<bool>& passFromEffect
    );
    void addCompositeTintPass (const std::vector<int>& skipEffects);
    void addCompositePass (bool baseOnly);
    void keepAlphaToCoverage (Material& material) const;
    void addLitPuppetMeshPass (bool lit);
    [[nodiscard]] const Data::Model::MaterialPass& copyBasePass ();
    [[nodiscard]] bool isPathDeformed () const;
    [[nodiscard]] bool drawsPathRibbon () const;
    void setupPathDeformPass ();
    void updatePathDeform ();
    Effects::CPass* replaceBasePass (const Data::Model::ImageEffectPassOverride& material);
    void choosePuppetMeshPass (size_t passCountBeforeTrailingPasses);
    void detectMorphShader ();
    void setupDirectLitPass ();
    void setupPuppetPrelight ();
    void uploadPuppetPrelightBuffers ();
    void setupPuppetClipping ();
    /** At the end of WE's update: sorts the parts by order + their bone's animated draw order, rebuilds the indices */
    void updatePuppetDrawOrder ();
    bool showPuppetAppearance (std::vector<uint16_t> choices);
    void rebuildPuppetPartIndices ();
    /** The mesh pass's draw split up like WE's command list */
    void renderPuppetClipped (Effects::CPass* meshPass);
    /** one record's mask into _rt_FullAlphaMask, or multiplied into it through the intermediate */
    void renderPuppetClipMask (const Effects::CPass& meshPass, int record, int draw, bool intermediate);
    void selectPuppetDraw (int draw);
    void loadPuppetBlendMesh (const std::vector<char>& data);
    /** the blend map mesh, drawn into an albedo buffer of the layer's own */
    void setupPuppetBlendMap (bool offscreen);
    void setBlendMapMatrices (Effects::CPass* pass, const glm::mat4* projection);
    void createBlendMapCopyPass (
	const std::shared_ptr<FBOProvider>& fboProvider, const std::shared_ptr<const TextureProvider>& texture
    );
    void createBlendMapPass (
	const std::shared_ptr<FBOProvider>& fboProvider, const std::shared_ptr<const TextureProvider>& texture
    );
    [[nodiscard]] bool hasLitMaterial () const;
    void updateGeometryBuffers ();
    [[nodiscard]] glm::vec2 resolveGeometrySize () const;
    void fillMissingSize (glm::vec2& size) const;
    [[nodiscard]] glm::vec2 textureUvScale () const;
    [[nodiscard]] static glm::vec2 uvScaleOf (const TextureProvider& texture);
    [[nodiscard]] bool materialUsesSpriteSheet () const;
    [[nodiscard]] std::optional<glm::vec4> userTextureRect (const glm::vec2& bufferSize) const;
    [[nodiscard]] const std::string* userTextureValue () const;
    [[nodiscard]] glm::vec2 displaySizeFor (const glm::vec2& size) const;
    void updateScenePosition (const glm::vec2& size);
    void uploadGeometryBuffers (const glm::vec2& size);
    void uploadShapePointMesh (const glm::vec2& size);
    [[nodiscard]] bool shouldRenderFinalPass (bool isLastPass) const;
    bool configurePassTarget (
	Effects::CPass* pass, std::shared_ptr<const CFBO>& drawTo,
	const std::shared_ptr<const TextureProvider>& asInput, std::shared_ptr<const TextureProvider>& effectInput,
	bool& inTargetEffectSequence
    );

    GLuint m_sceneSpacePosition;
    GLuint m_copySpacePosition;
    GLuint m_passSpacePosition;
    GLuint m_texcoordCopy;
    GLuint m_texcoordPass;
    GLuint m_texcoordDirect = GL_NONE;
    GLuint m_texcoordFinal = GL_NONE;
    GLuint m_puppetSpacePosition = GL_NONE;
    GLuint m_puppetTexCoord = GL_NONE;
    GLuint m_puppetTexCoordScaled = GL_NONE;
    GLuint m_puppetIndices = GL_NONE;
    GLsizei m_puppetIndexCount = 0;
    bool m_hasPuppetMesh = false;
    Effects::CPass* m_puppetMeshPass = nullptr;
    struct PathDeformDraw {
	Effects::CPass* pass = nullptr;
	Effects::CPass* prelight = nullptr;
	std::unique_ptr<Data::Model::ImageEffectPassOverride> material;
	PathRibbonMesh mesh;
    } m_pathDeform;
    bool m_puppetMeshLast = false;
    GLuint m_puppetDrawBuffer = GL_NONE;
    GLsizei m_puppetDrawOffset = 0;
    GLsizei m_puppetDrawCount = 0;
    bool m_puppetDrawKeep = false;
    std::optional<PuppetClipping> m_puppetClipping = std::nullopt;
    GLuint m_puppetClipIndices = GL_NONE;
    std::vector<PuppetClipping::Part> m_puppetParts = {};
    std::vector<uint32_t> m_puppetPartOrder = {};
    std::vector<uint16_t> m_puppetAppearanceDefaults = {};
    std::vector<uint16_t> m_puppetAppearance = {};
    std::vector<uint32_t> m_puppetPartOwners = {};
    std::vector<bool> m_puppetHiddenParts = {};
    std::vector<uint16_t> m_puppetMeshIndices = {};
    /** WE 2.9 a_PuppetShadowData, two floats per vertex */
    std::vector<GLfloat> m_puppetShadowData = {};
    std::vector<GLfloat> m_puppetShadowHeightData = {};
    DynamicBuffer m_puppetShadowHeight = {};
    float m_puppetShadowHeightScale = 0.0f;
    std::vector<GLfloat> m_puppetShadowPositionData = {};
    DynamicBuffer m_puppetShadowPosition = {};
    GLuint m_puppetShadowVAO = GL_NONE;
    double m_puppetShadowTime = -1.0;
    /** set by the pose update, cleared once the CPU skinning ran on it (shadow pass or draw, whichever is first) */
    bool m_puppetSkinPending = true;
    [[nodiscard]] bool puppetShadowEligible () const;
    [[nodiscard]] glm::vec2 puppetModelSize () const;
    [[nodiscard]] bool puppetVirtualDepth () const;
    void updatePuppetShadow ();
    std::vector<Effects::CPass*> m_puppetClipMaskPasses = {};
    Effects::CPass* m_puppetClipTargetPass = nullptr;
    Effects::CPass* m_puppetClipComposePass = nullptr;
    GLuint m_puppetClipComposePosition = GL_NONE;
    GLuint m_puppetClipComposeTexCoord = GL_NONE;
    glm::vec4 m_puppetClipRenderVar0 { 0.0f };
    glm::vec4 m_puppetClipClearColor { 0.0f };
    glm::mat4 m_puppetClipIdentity { 1.0f };
    float m_puppetClipComposeAlpha = 1.0f;
    struct {
	GLuint vertices = GL_NONE;
	GLuint indices = GL_NONE;
	GLsizei indexCount = 0;
	uint32_t format = 0;
	uint32_t stride = 0;
	uint32_t rows = 0;
	std::string material;
	std::shared_ptr<CFBO> albedo = nullptr;
	GLuint quad = GL_NONE;
	glm::mat4 projection { 1.0f };
	Effects::CPass* copyPass = nullptr;
	Effects::CPass* pass = nullptr;
    } m_blendMap;
    /** WE's prelighting draw for lit puppets whose mesh a later pass draws */
    struct {
	Effects::CPass* pass = nullptr;
	GLuint bindPositions = GL_NONE;
	GLuint morphedPositions = GL_NONE;
	GLuint flatPositions = GL_NONE;
	GLuint normals = GL_NONE;
	GLuint tangents = GL_NONE;
	GLuint blendIndices = GL_NONE;
	GLuint blendWeights = GL_NONE;
	std::vector<GLfloat> auxPositions = {};
	std::vector<GLfloat> normalData = {};
	std::vector<GLfloat> tangentData = {};
	std::vector<GLfloat> morphedData = {};
	std::vector<GLfloat> bones = {};
	glm::mat4 model { 1.0f };
	glm::mat3 normal { 1.0f };
	glm::mat4 projection { 1.0f };
    } m_puppetPrelight;
    /** WE's model material draw for lit layers that need no buffer, nullptr otherwise */
    Effects::CPass* m_directLitPass = nullptr;
    mutable bool m_puppetDrawDiagnosticLogged = false;
    mutable bool m_puppetDrawErrorChecked = false;
    bool m_puppetPositionDiagnosticLogged = false;
    std::vector<GLfloat> m_puppetRawPositions = {};
    std::vector<GLfloat> m_puppetRawTexCoords = {};
    std::vector<glm::uvec4> m_puppetBlendIndices = {};
    std::vector<glm::vec4> m_puppetBlendWeights = {};

    PuppetRig m_rig;
    std::vector<GLfloat> m_puppetSkinnedPositions = {};
    uint32_t m_puppetMeshFlags = 0;
    uint32_t m_puppetMeshFormat = 0;
    std::optional<PuppetMorphTargets> m_puppetMorph = std::nullopt;
    bool m_puppetMorphShader = false;
    std::vector<std::optional<uint32_t>> m_puppetMorphIndices = {};
    bool m_puppetVertexAlpha = false;
    DynamicBuffer m_puppetVertexAlphaWeights = {};
    std::vector<GLfloat> m_puppetVertexAlphaData = {};
    bool m_puppetFrame = false;
    DynamicBuffer m_puppetFrameNormal = {};
    DynamicBuffer m_puppetFrameTangent = {};
    std::vector<GLfloat> m_puppetFrameNormals = {};
    std::vector<GLfloat> m_puppetFrameTangents = {};

    glm::mat4 m_modelViewProjectionScreen = {};
    glm::mat4 m_modelViewProjectionPass = {};
    glm::mat4 m_effectModelViewProjectionCopy { 1.0f };
    /** WE's object world matrix (y up, scene pixels), shaders read g_LayerModelMatrix for the layer's scale */
    glm::mat4 m_layerModelMatrix { 1.0f };
    glm::mat4 m_effectModelViewProjectionPass { 1.0f };
    glm::mat4 m_modelViewProjectionCopy = {};
    glm::mat4 m_modelViewProjectionScreenInverse = {};
    glm::mat4 m_modelViewProjectionPassInverse = {};
    glm::mat4 m_modelViewProjectionCopyInverse = {};
    /** Maps the layer quad's own -1..1 space (+y = texture top) to screen clip space, effects like xray and
     *  cursorripple use its inverse to bring g_PointerPosition into the layer's texture space */
    glm::mat4 m_effectTextureProjection = glm::mat4 (1.0);
    glm::mat4 m_effectTextureProjectionInverse = glm::mat4 (1.0);
    glm::mat4 m_objectSpaceProjectionInverse = glm::mat4 (1.0);

    glm::mat4 m_modelMatrix = {};
    glm::mat4 m_viewProjectionMatrix = {};

    std::shared_ptr<const CFBO> m_mainFBO = nullptr;
    std::shared_ptr<const CFBO> m_subFBO = nullptr;
    std::shared_ptr<const CFBO> m_namedMainFBO = nullptr;
    std::shared_ptr<const CFBO> m_namedSubFBO = nullptr;
    struct LayerBufferConfig {
	glm::vec2 size {};
	TextureFormat format = TextureFormat_ARGB8888;
	uint32_t flags = 0;
    } m_layerBufferConfig;
    [[nodiscard]] glm::uvec2 layerBufferSize () const;
    [[nodiscard]] bool sharedBufferOutgrown () const;
    void assignLayerBuffers ();
    std::shared_ptr<const CFBO> m_currentMainFBO = nullptr;
    std::shared_ptr<const CFBO> m_currentSubFBO = nullptr;

    const Image& m_image;
    mutable glm::vec3 m_colorCache {};
    mutable glm::vec4 m_color4Cache {};
    mutable float m_alphaCache = 1.0f;

    std::vector<Effects::CPass*> m_passes = {};
    struct EffectSwap {
	std::shared_ptr<const FBOProvider> provider;
	std::string first;
	std::string second;
	// the effect's visible value while it can change, the effect's records only run while it is on
	const DynamicValue* visible = nullptr;
	// the two buffers as `find` gave them when FBOProvider::generation () was `found`
	std::shared_ptr<CFBO> firstFbo;
	std::shared_ptr<CFBO> secondFbo;
	uint64_t found = ~uint64_t (0);
    };
    std::vector<EffectSwap> m_effectSwaps = {};
    std::vector<Effects::CPass*> m_allPasses = {};
    struct PassState {
	const DynamicValue* visible;
	BlendingMode blending;
	bool fromEffect;
    };
    std::vector<PassState> m_allPassStates = {};
    struct SetupInputs {
	std::vector<bool> puppetEffects;
	int colorBlendMode = 0;
	bool copyBackground = false;
	bool copyForReaders = false;
	bool pathRibbon = false;
	bool virtualDepth = false;

	bool operator== (const SetupInputs&) const = default;
    };
    [[nodiscard]] SetupInputs currentSetupInputs () const;
    void releasePasses ();
    SetupInputs m_setupInputs = {};
    /** what scripts wrote to the passes of its own material, while those are built again */
    std::vector<Effects::CPass::ScriptState> m_ownMaterialStates = {};
    void registerLayerProperties (const Image& image);
    [[nodiscard]] bool loadLayerTexture (glm::vec2& size);
    [[nodiscard]] glm::vec2 settleLayerSize (glm::vec2 size, bool placeholderTexture);
    void createLayerBuffers (const glm::vec2& bufferSize);
    struct QuadGeometry {
	std::array<GLfloat, 18> sceneSpacePosition;
	std::array<GLfloat, 12> texcoordCopy;
	std::array<GLfloat, 18> copySpacePosition;
	glm::vec4 cover;
    };
    [[nodiscard]] QuadGeometry quadGeometry (const glm::vec2& size);
    void uploadQuadBuffers (const glm::vec2& size);
    void setupLayerMatrices (const glm::vec2& size);
    void dropChildrenOnlyComposite ();
    void dropHiddenComposite ();
    void dropLastPass ();
    void moveBlendToLastPass ();
    void configurePassthroughComposite ();
    [[nodiscard]] bool isHiddenFromRender (const std::optional<bool>& visibility) const;
    [[nodiscard]] bool refreshPasses ();
    bool rebuildPasses ();
    void drawPasses (bool effectBounds);
    void runEffectSwaps ();
    std::vector<bool> m_activePassMask = {};
    bool m_hasActiveEffectPass = false;
    bool m_passesDrawToScreen = false;
    std::vector<MaterialPassUniquePtr> m_virtualPassess = {};

    glm::vec4 m_pos = {};
    glm::vec2 m_displaySize = {};
    std::optional<TextureAnimation> m_textureAnimation = std::nullopt;
    double m_textureAnimationClock = -1.0;
    /** Lit passes: scene/copy space vertices -> WE world (y up, bottom left origin), see CPass::setLightingTransform */
    glm::mat4 m_lightingSceneModel { 1.0f };
    glm::mat4 m_lightingCopyModel { 1.0f };
    glm::mat3 m_lightingNormal { 1.0f };
    glm::mat4 m_lightingViewProjection { 1.0f };
    glm::vec2 m_size = {};

    glm::vec4 m_lastUploadedPos = glm::vec4 (std::numeric_limits<float>::quiet_NaN ());
    glm::vec2 m_lastUploadedGeometrySize = glm::vec2 (std::numeric_limits<float>::quiet_NaN ());
    std::optional<glm::vec4> m_lastUploadedCover;
    struct CoverCache {
	std::string value;
	glm::vec2 layer { 0.0f };
	bool settled = false;
	std::shared_ptr<const TextureProvider> texture;
	uint32_t width = 0;
	uint32_t height = 0;
	std::optional<glm::vec4> rect;
	std::chrono::steady_clock::time_point retryAt;
    };
    mutable CoverCache m_coverCache;

    bool m_initialized = false;
    bool m_rebuildFailed = false;
    bool m_isDependency = false;
    bool m_readByOtherLayer = false;
    bool m_emitterImageSource = false;
    bool m_hasPassthroughChildren = false;

    struct {
	struct {
	    MaterialUniquePtr material;
	    ImageEffectPassOverrideUniquePtr override;
	} colorBlending;
	Effects::CPass* colorBlendingPass = nullptr;
	std::vector<MaterialUniquePtr> compatibilityMaterials = {};
	std::vector<ImageEffectPassOverrideUniquePtr> compatibilityOverrides = {};
	MaterialUniquePtr clippingMask;
	MaterialUniquePtr clippingCompose;
	std::vector<ImageEffectPassOverrideUniquePtr> clippingOverrides = {};
	ImageEffectPassOverrideUniquePtr puppetVertexAlpha;
	ImageEffectPassOverrideUniquePtr puppetFrame;
	ImageEffectPassOverrideUniquePtr puppetPrelight;
	ImageEffectPassOverrideUniquePtr directLit;
	MaterialUniquePtr blendMap;
	ImageEffectPassOverrideUniquePtr blendMapOverride;
    } m_materials;
};
}
