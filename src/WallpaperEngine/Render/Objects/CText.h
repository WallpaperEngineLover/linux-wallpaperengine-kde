#pragma once

#include <functional>
#include <string>
#include <vector>

#include <GL/glew.h>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "WallpaperEngine/Render/Objects/CRenderable.h"
#include "WallpaperEngine/Render/Objects/Effects/CPass.h"
#include "WallpaperEngine/Render/Objects/PathRibbonMesh.h"
#include "WallpaperEngine/Render/Objects/TextLayout.h"
#include "WallpaperEngine/Render/PathText.h"
#include "WallpaperEngine/Scripting/ScriptEngine.h"
#include "WallpaperEngine/Scripting/ScriptableObject.h"

namespace WallpaperEngine::Render {
class TextureProvider;
}

namespace WallpaperEngine::Render::Wallpapers {
class CScene;
}

namespace WallpaperEngine::Render::Objects {
using namespace WallpaperEngine::Data::Model;

class CText final : public CRenderable, public Scripting::ScriptableObject {
    friend CObject;

public:
    CText (Wallpapers::CScene& scene, const Text& text);
    ~CText () override;

    /** The fontconfig lookups a text object makes (the fonts WE falls back to, and the match for each of fonts), one
     * call each. They are cached, so running them before the objects are built takes the process spawns off the
     * loading thread. Safe on any thread */
    static std::vector<std::function<void ()>> fontLookups (const std::vector<std::string>& fonts);

    void setup () override;
    void render () override;
    void updateTextures () const override;
    void idleVideoTextures () const override;
    /** another object reads its buffer, which a hidden text fills too then */
    void markAsDependency () { m_isDependency = true; }

    [[nodiscard]] const float& getBrightness () const override;
    [[nodiscard]] const float& getUserAlpha () const override;
    [[nodiscard]] const float& getAlpha () const override;
    [[nodiscard]] const glm::vec3& getColor () const override;
    [[nodiscard]] const glm::vec4& getColor4 () const override;
    [[nodiscard]] const glm::vec3& getCompositeColor () const override;
    [[nodiscard]] const Text& getText () const { return m_text; }
    [[nodiscard]] bool hitTest (const glm::vec2& ndc);
    [[nodiscard]] glm::vec2 cursorLocalPosition (const glm::vec2& ndc);
    /** the layout box, plus padding when buffered, 2 x 2 before layout */
    [[nodiscard]] glm::vec2 measuredSize () const;
    [[nodiscard]] glm::vec2 hitBoxHalf () const;
    /** WE's text world (vtable slot 16): the object's world moved by the alignment anchor */
    [[nodiscard]] glm::mat4 worldMatrix () const;

private:
    struct PassLayout {
	bool msdf = false;
	bool outline = false;
	bool blur = false;
	bool dropShadow = false;
	bool background = false;
	bool color = false;
	bool depth = false;
	bool buffered = false;
	/** flag 0x10: blend mode, fog or a dependent object */
	bool passthrough = false;
	int blendMode = 0;
	bool onPath = false;
	/** pathdeform on: the glyphs of a buffered text go through _rt_PathText_ */
	bool pathTarget = false;
	/** pathdeform in modes 0..2: the buffer is drawn as a ribbon along the path */
	bool ribbon = false;
	glm::ivec2 bufferSize = { 0, 0 };
	std::vector<bool> effects = {};

	bool operator== (const PassLayout&) const = default;
    };

    [[nodiscard]] TextLayoutParams currentParams () const;
    [[nodiscard]] PassLayout currentPassLayout () const;
    [[nodiscard]] glm::vec2 currentPadding () const;
    [[nodiscard]] glm::vec2 screenAnchorOffset () const;
    [[nodiscard]] glm::vec2 alignmentAnchor () const;
    void updateTransform ();
    void updateBufferMatrix ();
    void updatePathRibbon ();
    /** path deformation modes 3 / 4 with a path to follow: 1 glyph by glyph, 2 word by word, else 0 */
    [[nodiscard]] int pathMode () const;
    /** WE flag 0x40000 on a text: pathdeform */
    [[nodiscard]] bool pathDeformActive () const;
    [[nodiscard]] bool pathRibbon () const;
    [[nodiscard]] const PathCurve* pathDeformCurve () const;
    /** min x, min y, max x, max y of what the text covers in its own space, y up: the laid out box or on a path the
     * path's extent grown by the glyphs' reach */
    [[nodiscard]] glm::vec4 textBox () const;
    [[nodiscard]] glm::vec4 pathBox (bool padded) const;
    bool updatePath ();
    void relayout (const std::string& text);
    void uploadGeometry ();
    void updateRenderVars ();
    bool loadFontMaterials ();
    void buildDirectPasses ();
    void buildBufferedBase (const glm::vec2& fboSize);
    void buildEffectPasses (
	const glm::vec2& fboSize, std::shared_ptr<const TextureProvider>& asInput, Effects::CPass*& lastEffectPass,
	bool& lastWritesToTarget
    );
    void redirectLastEffectPass (Effects::CPass* lastEffectPass);
    void addCompositePasses (const std::shared_ptr<const TextureProvider>& asInput);
    void buildPasses ();
    void destroyPasses ();
    Effects::CPass* createFontPass (const std::shared_ptr<const CFBO>& destination, const glm::mat4* mvp, bool color);

    bool loadFont ();
    void initScriptLayer ();

    const Text& m_text;
    std::string m_lastRenderedText;
    TextLayoutParams m_params;
    TextLayout m_layout;
    TextLayoutResult m_result;
    PassLayout m_passLayout;
    bool m_onPath = false;
    PathRibbonMesh m_pathRibbon;
    PathTextSettings m_pathSettings;
    std::vector<PathTextPlacement> m_pathPlacements;
    /** the curve the glyphs of this layout were placed on, 0 for none */
    uint64_t m_placedCurve = 0;
    glm::vec4 m_pathBounds { 0.0f };
    Scripting::ScriptLayerHandle m_layerHandle = Scripting::kInvalidLayerHandle;

    DynamicValue m_font;
    std::string m_loadedFont;

    std::shared_ptr<TextureProvider> m_atlas;
    std::shared_ptr<TextureProvider> m_colorAtlas;
    /** MSDF mode: the colour glyphs' colours at the layout's colour scale, g_Texture1 of the colour pass */
    std::shared_ptr<TextureProvider> m_colorTexture;
    MaterialUniquePtr m_fontMaterial;
    MaterialUniquePtr m_colorFontMaterial;
    MaterialUniquePtr m_backgroundMaterial;
    MaterialUniquePtr m_clearAlphaMaterial;
    MaterialUniquePtr m_pathPassthroughMaterial;
    MaterialUniquePtr m_passthroughMaterial;
    ImageEffectPassOverride m_passthroughOverride = { .id = -1 };
    ImageEffectPassOverride m_fontOverride = { .id = -1 };

    GLuint m_glyphPositions = 0;
    GLuint m_glyphTexcoords = 0;
    GLsizei m_glyphVertexCount = 0;
    GLuint m_colorGlyphPositions = 0;
    GLuint m_colorGlyphTexcoords = 0;
    GLsizei m_colorGlyphVertexCount = 0;
    GLuint m_backgroundPositions = 0;
    GLuint m_passSpacePosition = 0;
    GLuint m_compositePosition = 0;
    GLuint m_quadTexcoords = 0;
    GLuint m_compositeTexcoords = 0;
    /** 0.15 texel in from every edge */
    GLuint m_finalTexcoords = 0;

    std::vector<Effects::CPass*> m_passes = {};
    size_t m_compositePassCount = 0;
    bool m_isDependency = false;
    bool m_msdfAssets = true;

    std::shared_ptr<const CFBO> m_currentMainFBO = nullptr;
    std::shared_ptr<const CFBO> m_currentSubFBO = nullptr;

    glm::mat4 m_glyphSceneMatrix = glm::mat4 (1.0f);
    glm::mat4 m_glyphSceneMatrixInverse = glm::mat4 (1.0f);
    glm::mat4 m_glyphBufferMatrix = glm::mat4 (1.0f);
    glm::mat4 m_compositeMatrix = glm::mat4 (1.0f);
    glm::mat4 m_compositeMatrixInverse = glm::mat4 (1.0f);
    glm::mat4 m_modelViewProjectionPass = glm::mat4 (1.0f);
    glm::mat4 m_modelMatrix = glm::mat4 (1.0f);
    glm::mat4 m_compositeModel = glm::mat4 (1.0f);
    glm::mat4 m_viewProjectionMatrix = glm::mat4 (1.0f);

    glm::vec4 m_renderVars[4] = {};
    glm::vec3 m_backgroundColor = { 0.0f, 0.0f, 0.0f };
    float m_backgroundAlpha = 1.0f;
    glm::vec4 m_backgroundColor4 = { 0.0f, 0.0f, 0.0f, 1.0f };
    const glm::vec4 m_white = { 1.0f, 1.0f, 1.0f, 1.0f };
    const glm::vec4 m_transparent = { 0.0f, 0.0f, 0.0f, 0.0f };
    /** on a path WE draws the glyphs opaque and applies the alpha when it copies them into the buffer */
    glm::vec4 m_pathGlyphColor4 = { 1.0f, 1.0f, 1.0f, 1.0f };
    glm::vec4 m_pathColor4 = { 1.0f, 1.0f, 1.0f, 1.0f };

    mutable glm::vec3 m_colorCache {};
    mutable glm::vec4 m_color4Cache = { 1.0f, 1.0f, 1.0f, 1.0f };

    bool m_initialized = false;
};
}
