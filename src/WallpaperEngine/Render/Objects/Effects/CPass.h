#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>

#include <functional>
#include <glm/gtc/type_ptr.hpp>
#include <utility>

#include "../../TextureProvider.h"
#include "EffectBounds.h"
#include "WallpaperEngine/Data/Model/Material.h"
#include "WallpaperEngine/Render/CFBO.h"
#include "WallpaperEngine/Render/FBOProvider.h"
#include "WallpaperEngine/Render/Helpers/ContextAware.h"
#include "WallpaperEngine/Render/Shaders/Shader.h"
#include "WallpaperEngine/Render/Shaders/Variables/ShaderVariable.h"

namespace WallpaperEngine::Render::Objects {
class CRenderable;
}

namespace WallpaperEngine::Render::Objects::Effects {
using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Render::Shaders::Variables;
using namespace WallpaperEngine::Data::Model;

class CPass final : public Helpers::ContextAware {
public:
    static void dropRecentShaders ();

    CPass (
	CRenderable& renderable, std::shared_ptr<const FBOProvider> fboProvider, const MaterialPass& pass,
	std::optional<std::reference_wrapper<const ImageEffectPassOverride>> override,
	std::optional<std::reference_wrapper<const TextureMap>> binds,
	std::optional<std::reference_wrapper<std::string>> target
    );
    ~CPass () override;

    void render (const std::vector<EffectBounds::Rect>* scissors = nullptr);
    void clearDestination () const;
    void updatePlaybackTextures () const;
    void idlePlaybackTextures () const;

    void copyBindings (const CPass& other);
    void setDestination (std::shared_ptr<const CFBO> drawTo);
    void setInput (std::shared_ptr<const TextureProvider> input);
    void setPreviousInput (std::shared_ptr<const TextureProvider> input);
    void setTexture (int index, std::shared_ptr<const TextureProvider> texture);
    void setTexCoord (GLuint texcoord);
    void setPosition (GLuint position);
    void setModelViewProjectionMatrix (const glm::mat4* projection);
    void setEffectModelViewProjectionMatrix (const glm::mat4* projection);
    void setModelViewProjectionMatrixInverse (const glm::mat4* projection);
    void setModelMatrix (const glm::mat4* model);
    /** g_LayerModelMatrix, the layer's world matrix (WE fills it for every pass of an image) */
    void setLayerModelMatrix (const glm::mat4* model);
    /** The pass draws in WE's world space (the fog composite of image layers), fog measures from WE's own eye then */
    void setFogWorld (bool world);
    void setViewProjectionMatrix (const glm::mat4* viewProjection);
    // where a lit pass's vertices are in WE's scene coordinates (y up); lit passes use PRELIGHTING so lighting goes
    // through these
    void setLightingTransform (const glm::mat4* model, const glm::mat3* normal, const glm::mat4* viewProjection);
    void setEffectTextureProjectionMatrix (const glm::mat4* projection, const glm::mat4* inverse);
    void setClearColor (const glm::vec4* color);
    void setKeepDestination (bool keep);
    /** Take the matrices of a passthrough layer drawing its children while drawing into a private destination, for
     *  passes that sample the scene at their on-screen position (text's clearalpha fill) */
    void setFollowLayerTarget (bool follow);
    /** g_Color4 stays opaque white, for composites of a buffer that already carries the object's color and alpha */
    void setNeutralColor (bool neutral);
    void setBlendingMode (BlendingMode blendingmode);
    [[nodiscard]] BlendingMode getBlendingMode () const;
    void setDepthState (std::optional<std::pair<DepthtestMode, DepthwriteMode>> state);

    /** what scripts wrote to the pass's IMaterial, each member on its own */
    struct ScriptMaterial {
	std::optional<BlendingMode> blending;
	std::optional<DepthtestMode> depthtest;
	std::optional<DepthwriteMode> depthwrite;
	std::optional<CullingMode> culling;
	std::optional<bool> colorWrite;
    };
    struct ScriptState {
	ScriptMaterial material;
	std::map<std::string, DynamicValue> constants;
    };
    [[nodiscard]] ScriptMaterial& getScriptMaterial () { return this->m_scriptMaterial; }
    [[nodiscard]] ScriptState getScriptState () const;
    void restoreScriptState (const ScriptState& state);

    /** Uniforms with a "material" name, last to first like WE lists them */
    [[nodiscard]] std::vector<std::string> getMaterialConstantNames () const;
    [[nodiscard]] const DynamicValue* getMaterialConstant (const std::string& name) const;
    [[nodiscard]] int getMaterialConstantSize (const std::string& name) const;
    /** rad2deg: scripts use degrees */
    [[nodiscard]] bool isMaterialConstantInDegrees (const std::string& name) const;
    [[nodiscard]] int getInstanceCount () const;
    [[nodiscard]] std::optional<int> findComboValue (const std::string& name) const;
    [[nodiscard]] CullingMode getCulling () const {
	return this->m_scriptMaterial.culling.value_or (this->m_pass.cullmode);
    }
    [[nodiscard]] bool writesColor () const {
	return this->m_scriptMaterial.colorWrite.value_or (this->m_pass.colorWrite);
    }
    [[nodiscard]] int getComboValue (const std::string& name) const;
    /** genericimage, and genericimage2 without the version combo, keep the material's own g_UserAlpha and g_Brightness
     * in WE (live probe, tools/wecompare/probes/version_combo.py); with the combo the object's color and alpha arrive
     * in g_Color4 */
    [[nodiscard]] static bool
    imageAlphaIsMaterialConstant (const std::string& shader, const ComboMap& overrideCombos, const ComboMap& combos);
    [[nodiscard]] DynamicValue* getScriptConstant (const std::string& name);
    [[nodiscard]] std::shared_ptr<const CFBO> resolveFBO (const std::string& name) const;
    [[nodiscard]] bool bindsPrevious (const std::string& name) const;
    void bindMissingTexture (int index);
    void chainTexture (int index, std::shared_ptr<const TextureProvider> texture);
    void bindNamedTexture (int index, const std::string& textureName, bool track);
    [[nodiscard]] std::shared_ptr<const TextureProvider> resolveNamedTexture (const std::string& name) const;

    [[nodiscard]] std::shared_ptr<const FBOProvider> getFBOProvider () const;
    [[nodiscard]] const CRenderable& getRenderable () const;
    [[nodiscard]] const MaterialPass& getPass () const;
    [[nodiscard]] std::optional<std::reference_wrapper<std::string>> getTarget () const;
    [[nodiscard]] const std::shared_ptr<const CFBO>& getDestination () const { return this->m_drawTo; }
    [[nodiscard]] const std::shared_ptr<const TextureProvider>& getInput () const { return this->m_input; }
    [[nodiscard]] const std::vector<EffectBounds::Rect>* effectRegions (glm::ivec2 target);
    [[nodiscard]] Render::Shaders::Shader* getShader () const;
    [[nodiscard]] GLuint getProgramID () const;
    [[nodiscard]] bool hasGeometryStage () const;

    using GeometryCallback = std::function<void ()>;
    void
    setGeometryCallback (GeometryCallback setupAttribs, GeometryCallback drawGeometry, GeometryCallback cleanupAttribs);

    void addUniform (const std::string& name, const float* value, int count = 1);
    void addUniform (const std::string& name, const glm::vec3* value);
    void addUniform (const std::string& name, const glm::vec2* value);
    void addUniform (const std::string& name, const glm::vec4* value);
    void addUniform (const std::string& name, const glm::mat3* value);
    void addUniform (const std::string& name, const glm::mat4* value);

private:
    struct TextureChainEntry {
	std::shared_ptr<const TextureProvider> texture;
	std::shared_ptr<TextureChainEntry> next;
	/** the scene's light cookie, which follows the lights: `texture` is the one from when the pass was built */
	bool lightCookie = false;
    };

    enum UniformType {
	Float = 0,
	Matrix3 = 1,
	Matrix4 = 2,
	Integer = 3,
	Vector2 = 4,
	Vector3 = 5,
	Vector4 = 6,
	Double = 7
    };

    class UniformEntry {
    public:
	UniformEntry (
	    const GLint id, std::string name, UniformType type, const void* value, int count, bool owned = false
	) : id (id), name (std::move (name)), type (type), value (value), count (count), owned (owned) { }
	~UniformEntry ();

	const GLint id;
	std::string name;
	UniformType type;
	const void* value;
	int count;
	// value is a heap copy from the by-value addUniform overload, only those are freed
	bool owned;
	/** points into the scene's LightingV1 arrays */
	bool sceneLights = false;
    };

    class ReferenceUniformEntry {
    public:
	ReferenceUniformEntry (const GLint id, std::string name, UniformType type, const void** value) :
	    id (id), name (std::move (name)), type (type), value (value) { }

	const GLint id;
	std::string name;
	UniformType type;
	const void** value;
    };

    class AttribEntry {
    public:
	AttribEntry (const GLint id, std::string name, GLint type, GLint elements, const GLuint* value) :
	    id (id), name (std::move (name)), type (type), elements (elements), value (value) { }

	const GLint id;
	std::string name;
	GLint type;
	GLint elements;
	const GLuint* value;
    };

    struct TextureAnimationState {
	uint32_t currentTexture = 0;
	glm::vec2 translation = { 0.0f, 0.0f };
	glm::vec4 rotation = { 0.0f, 0.0f, 0.0f, 0.0f };
    };

    static GLuint compileShader (const char* shader, GLuint type);
    static GLuint linkProgram (
	const std::string& vertex, const std::string& fragment, const std::string& geometry,
	const std::string& shaderName
    );

    struct SharedProgram {
	GLuint program = GL_NONE;
	int users = 0;
	/** CScene::getLightingSerial () of the light uniforms it holds */
	uint64_t lights = UINT64_MAX;
    };
    static std::unordered_map<std::string, SharedProgram>& sharedPrograms ();
    bool releaseSharedProgram ();

    struct CompiledShader {
	ComboMap combos;
	ComboMap overrideCombos;
	TextureMap passTextures;
	TextureMap overrideTextures;
	std::unique_ptr<Render::Shaders::Shader> shader;
	std::string vertex;
	std::string fragment;
	std::string geometry;
	/** digest of the sources the program was linked from, set with the first link (they are freed then) */
	std::string programKey;
	bool hasGeometry = false;
	bool xrayRevealPatched = false;
	bool released = false;
	const EffectBounds::Rule* boundsRule = nullptr;
    };
    static std::unordered_map<std::string, std::weak_ptr<CompiledShader>>& sharedShaders ();
    static std::deque<std::shared_ptr<CompiledShader>>& recentShaders ();
    std::shared_ptr<CompiledShader> compileShaderSources (
	const std::string& shaderName, const TextureMap& passTextures, const TextureMap& overrideTextures,
	bool fresh = false
    );
    void setupShaders ();
    void bindShaderTextures ();
    void bindPassTextures ();
    void bindOverrideTextures ();
    void chainBoundTextures ();
    void addTextureResolutionUniforms ();
    void registerReflectionReceiver ();
    [[nodiscard]] bool samplesSlot (int index) const;
    struct ShaderRequest {
	std::string name;
	TextureMap passTextures;
	TextureMap overrideTextures;
    };
    void addSceneCombos ();
    [[nodiscard]] ShaderRequest makeShaderRequest ();
    void compileRequest (const ShaderRequest& request, bool fresh = false);
    [[nodiscard]] bool addLightingCombos ();
    [[nodiscard]] bool addFogCombos ();
    void acquireProgram (const std::string& shaderName);
    void bindTextureUnits ();
    bool applyFormatCombos (const TextureMap& passTextures, const TextureMap& overrideTextures);
    void refreshRenderableUniforms ();
    void setupShaderVariables ();
    [[nodiscard]] bool objectAlphaIsMaterialConstant () const;
    [[nodiscard]] GLenum getDeclaredUniformType (const std::string& name) const;
    /** A parameter's declaration from a stage that actually uses it, like WE's reflection check */
    [[nodiscard]] ShaderVariable* findActiveParameter (const std::string& name) const;
    /** Uploads a constant, a lone number fills only the first component like WE */
    void addConstantUniform (ShaderVariable* var, const UserSetting& setting);
    void setupUniforms ();
    void setupTextureUniforms ();
    void setupAttributes ();
    void addAttribute (const std::string& name, GLint type, GLint elements, const GLuint* value);
    void addUniform (ShaderVariable* value);
    void addUniform (const ShaderVariable* value, const DynamicValue* setting);
    void addUniform (const std::string& name, int value);
    void addUniform (const std::string& name, float value);
    void addUniform (const std::string& name, glm::vec3 value);
    void addUniform (const std::string& name, glm::vec4 value);
    void addUniform (const std::string& name, const glm::mat3& value);
    void addUniform (const std::string& name, const int* value, int count = 1);
    void addUniform (const std::string& name, const glm::mat3** value);
    void addUniform (const std::string& name, const glm::mat4** value);
    template <typename T> void addUniform (const std::string& name, UniformType type, T value);
    template <typename T> void addUniform (const std::string& name, UniformType type, T* value, int count = 1);
    template <typename T> void addUniform (const std::string& name, UniformType type, T** value);

    void setupRenderFramebuffer (const std::vector<EffectBounds::Rect>* scissors) const;
    void setupRenderTexture ();
    [[nodiscard]] std::shared_ptr<const TextureProvider> resolveTexture0 ();
    [[nodiscard]] TextureAnimationState
    resolveTextureAnimationState (const std::shared_ptr<const TextureProvider>& texture) const;
    void bindTextureUnit (int index, const std::shared_ptr<const TextureProvider>& texture, uint32_t frame) const;
    void bindTextureOverrides (uint32_t currentTexture, std::shared_ptr<const TextureProvider>& texture0) const;
    void setupRenderUniforms ();
    void setupRenderReferenceUniforms ();
    void setupRenderAttributes () const;
    void renderGeometry () const;
    void cleanupRenderSetup ();

    std::shared_ptr<const TextureProvider> resolveTexture (
	std::shared_ptr<const TextureProvider> expected, int index,
	const std::shared_ptr<const TextureProvider>& previous = nullptr
    );

    // usertextures entries name a "scenetexture" property, the texture is what the user set it to; nullopt when the
    // slot is left unset
    [[nodiscard]] std::optional<std::string> resolveUserTextureName (const std::string& propertyName) const;

    CRenderable& m_renderable;
    std::shared_ptr<const FBOProvider> m_fboProvider;
    const MaterialPass& m_pass;
    TextureMap m_binds;
    const ImageEffectPassOverride& m_override;
    std::optional<std::reference_wrapper<std::string>> m_target;
    std::map<int, std::shared_ptr<const CFBO>> m_fbos = {};
    std::map<std::string, int> m_combos = {};
    std::vector<AttribEntry*> m_attribs = {};
    std::map<std::string, UniformEntry*> m_uniforms = {};
    const glm::vec4* m_clearColor = nullptr;
    bool m_keepDestination = false;
    bool m_followLayerTarget = false;
    bool m_neutralColor = false;
    mutable GLuint m_boundTargetTexture = GL_NONE;
    std::set<std::string> m_constantUniforms;
    std::map<std::string, const DynamicValue*> m_materialConstants;
    std::map<std::string, std::unique_ptr<DynamicValue>> m_scriptConstants;
    ScriptMaterial m_scriptMaterial = {};
    std::deque<glm::vec4> m_paddedConstants;
    std::map<std::string, ReferenceUniformEntry*> m_referenceUniforms = {};
    BlendingMode m_blendingmode = BlendingMode_Normal;
    std::optional<std::pair<DepthtestMode, DepthwriteMode>> m_depthState = std::nullopt;
    const glm::mat4* m_modelViewProjectionMatrix = nullptr;
    const glm::mat4* m_effectModelViewProjectionOverride = nullptr;
    const glm::mat4* m_effectModelViewProjectionMatrix = nullptr;
    glm::mat4 m_effectModelViewProjectionDirect3D = glm::mat4 (1.0f);
    const glm::mat4* m_modelViewProjectionMatrixInverse = nullptr;
    const glm::mat4* m_modelMatrix = nullptr;
    const glm::mat4* m_layerModelMatrix = &s_identity;
    static const glm::mat4 s_identity;
    const glm::mat4* m_lightingModelMatrix;
    bool m_fogWorld = false;
    const glm::mat3* m_lightingNormalMatrix;
    const glm::mat4* m_lightingViewProjectionMatrix;
    const glm::mat4* m_viewProjectionMatrix = nullptr;
    const glm::mat4* m_effectTextureProjectionMatrix;
    const glm::mat4* m_effectTextureProjectionMatrixInverse;
    glm::mat4 m_layerModelViewProjection = glm::mat4 (1.0f);
    glm::mat4 m_layerModelViewProjectionInverse = glm::mat4 (1.0f);
    glm::mat4 m_layerViewProjection = glm::mat4 (1.0f);

    // g_XrayReveal: -1 follow mouse, 1 full, 0 disabled
    float m_xrayReveal = -1.0f;
    bool m_xrayRevealPatched = false;

    std::map<int, std::shared_ptr<TextureChainEntry>> m_textures = {};
    std::vector<std::shared_ptr<const TextureProvider>> m_playbackTextures = {};

    void trackPlayback (const std::shared_ptr<const TextureProvider>& texture);

    struct MaskScan {
	GLuint texture = GL_NONE;
	uint64_t version = 0;
	EffectBounds::TileMap tiles;
    };
    MaskScan m_maskScan;
    struct RegionCache {
	GLuint mask = GL_NONE;
	uint64_t maskVersion = 0;
	glm::vec2 maskSize { 0.0f };
	float reach = 0.0f;
	glm::ivec2 target { 0 };
	std::vector<EffectBounds::Rect> rects;
    };
    std::optional<RegionCache> m_regionCache;

    [[nodiscard]] const EffectBounds::TileMap* scanMaskTexture (const TextureProvider& mask);
    [[nodiscard]] const EffectBounds::Rule* regionRule () const;
    [[nodiscard]] std::shared_ptr<const TextureProvider> regionMask (const EffectBounds::Rule& rule) const;

    std::shared_ptr<CompiledShader> m_compiled = nullptr;
    Render::Shaders::Shader* m_shader = nullptr;
    bool m_objectAlphaIsMaterialConstant = false;

    std::shared_ptr<const CFBO> m_drawTo = nullptr;
    std::shared_ptr<const TextureProvider> m_input = nullptr;
    std::shared_ptr<const TextureProvider> m_previousInput = nullptr;
    glm::vec4 m_texture0Resolution = {};
    /** of the picture a "previous" bind reads, which is only known when the pass draws */
    glm::vec4 m_previousResolution = {};
    std::map<int, glm::vec4> m_texels = {};
    std::map<int, const glm::vec4*> m_texelSources = {};

    GLuint m_programID {};
    std::string m_programKey;

    GLint g_Texture0Rotation {};
    GLint g_Texture0Translation {};
    /** WE 2.9's PCSS reads the shadow atlas a second time without the depth compare (RawShadowAtlas) */
    enum class SceneSampler { RawShadowAtlas, Ssao, ShadowAtlas, LightCookie };
    [[nodiscard]] bool samples (SceneSampler sampler) const {
	return this->m_sceneSamplers[static_cast<size_t> (sampler)];
    }
    [[nodiscard]] GLuint sceneTexture (SceneSampler sampler) const;
    void bindSceneSamplers () const;
    void unbindSceneSamplers () const;
    std::array<bool, 4> m_sceneSamplers {};
    SharedProgram* m_shared = nullptr;
    GLint m_shadowAtlasTexel = -1;
    GLint m_coverageDither = -1;
    GLuint a_TexCoord = 0;
    GLuint a_Position = 0;
    GLuint m_vao;

    GeometryCallback m_setupAttribsCallback;
    GeometryCallback m_drawGeometryCallback;
    GeometryCallback m_cleanupAttribsCallback;
};
}
