#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "GLSLContext.h"
#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Render/Shaders/Variables/ShaderVariable.h"
#include "nlohmann/json.hpp"

#include "WallpaperEngine/Data/Model/Types.h"

namespace WallpaperEngine::Render::Shaders {
using JSON = WallpaperEngine::Data::JSON::JSON;
using namespace WallpaperEngine::Assets;
using namespace WallpaperEngine::Data::Model;

class ShaderUnit {
public:
    ShaderUnit (
	GLSLContext::UnitType type, std::string file, std::string content, const AssetLocator& assetLocator,
	const TextureMap& passTextures, const TextureMap& overrideTextures, const ComboMap& combos,
	const ComboMap& overrideCombos
    );
    ~ShaderUnit () = default;

    void linkToUnit (const ShaderUnit* unit);
    void feedGeometryStage ();
    void drawModel ();
    [[nodiscard]] const ShaderUnit* getLinkedUnit () const;

    [[nodiscard]] const std::string& compile ();

    [[nodiscard]] const std::vector<Variables::ShaderVariable*>& getParameters () const;
    [[nodiscard]] const TextureMap& getTextures () const;
    [[nodiscard]] const std::set<int>& getFormatComboSlots () const;
    [[nodiscard]] const std::map<int, std::vector<std::string>>& getComponentCombos () const;
    [[nodiscard]] const ComboMap& getCombos () const;
    [[nodiscard]] const ComboMap& getDiscoveredCombos () const;
    [[nodiscard]] bool declaresCombo (const std::string& name) const;
    [[nodiscard]] bool refersTo (const std::string& identifier) const;
    /** FNV-1a (64 bit) of the file as the wallpaper or the assets ship it, before includes and combos; has to be
     *  asked before the sources are released */
    [[nodiscard]] uint64_t getFileDigest () const;
    [[nodiscard]] const std::map<std::string, int>& getTrimmedVaryingArrays () const;
    void applyVaryingLengths (const std::map<std::string, int>& sizes);
    void releaseSources ();

protected:
    void preprocess ();

private:
    void preprocessVariables ();
    void preprocessIncludes ();
    [[nodiscard]] std::string expandIncludes (const std::string& source, std::set<std::string>& included) const;
    void preprocessRequires ();
    void preprocessSwizzledDeclarations ();
    void preprocessScalarSwizzles ();
    [[nodiscard]] std::string resolveRequireModule (const std::string& moduleName) const;
    [[nodiscard]] std::string generateLightingV1 () const;
    /** Adjusts vertex varyings when a workshop shader declares a narrower vertex type than its fragment peer. */
    [[nodiscard]] std::string applyLinkedVaryingCompatibility (std::string source) const;
    /** The opposite case: the vertex shader writes a wider varying than the fragment reads. The input keeps the
     *  vertex width so it links, the fragment works on a narrower global copy filled from it in main(). */
    [[nodiscard]] std::string applyNarrowFragmentVaryingCompatibility (std::string source) const;
    [[nodiscard]] std::string applyFragmentTexCoordCompatibility (std::string source) const;
    // `#define varying in` makes reassigned varyings read-only, those get a writable copy at the top of main()
    [[nodiscard]] std::string applyFragmentVaryingShadowCompatibility (std::string source) const;
    // HLSL truncates wider vectors on narrowing assignment (`vec2 d = someVec4 * someVec2;`), swizzles them down
    [[nodiscard]] std::string applyVectorTruncationCompatibility (std::string source) const;
    // HLSL takes floats as conditions, rewrites `cond` to `(cond != 0.0)`
    [[nodiscard]] std::string applyFloatConditionCompatibility (std::string source) const;
    // HLSL also turns bools into numbers (`barLeft *= isLeftChannel;`), wraps such a bool in the target type
    [[nodiscard]] std::string applyBoolArithmeticCompatibility (std::string source) const;
    [[nodiscard]] std::string applyVectorBraceInitializerCompatibility (std::string source) const;
    // fxc leaves out the elements of an output array nothing writes, GLSL gives every one a location
    void trimVaryingArrays ();
    void writeCompileHeader ();
    void defineCombos ();
    [[nodiscard]] std::string compatKey () const;
    [[nodiscard]] std::string rewriteForGlsl () const;
    // HLSL lets a shader assign to a global `uniform` (a local copy): the plain global GLSL needs, unless the scene
    // sets it
    [[nodiscard]] std::string applyUniformAssignmentCompatibility (std::string source) const;
    // `vec4 albedo = 0;` splats the scalar in HLSL
    [[nodiscard]] std::string applyScalarVectorInitializerCompatibility (std::string source) const;
    // `!x` on a float or an int
    [[nodiscard]] std::string applyNegationCompatibility (std::string source) const;
    // `(f >= 0) * (f < 1)` multiplies booleans in HLSL
    [[nodiscard]] std::string applyBoolOperandCompatibility (std::string source) const;
    // `vec4 * (vec3 - vec3)` narrows the vec4
    [[nodiscard]] std::string applyVectorOperandNarrowingCompatibility (std::string source) const;
    // an unwritten vertex output reads as zero in Direct3D: every float / vecN varying starts main () at zero
    [[nodiscard]] std::string applyVertexVaryingInitCompatibility (std::string source) const;
    // `if (float < vec2)` compares the first component
    [[nodiscard]] std::string applyScalarVectorComparisonCompatibility (std::string source) const;
    // HLSL allows redefining a macro, GLSL wants an #undef first
    [[nodiscard]] std::string applyMacroRedefinitionCompatibility (std::string source) const;
    // WE compiles every shader as HLSL, so `#if HLSL` / `v_ScreenCoord.y = -v_ScreenCoord.y;` / `#endif` after a read
    // of g_EffectModelViewProjectionMatrix (Direct3D clip space, y up) always flips: the flip is made unconditional
    [[nodiscard]] std::string applyEffectMatrixFlipCompatibility (std::string source) const;
    [[nodiscard]] static std::string morphLayoutCompatibility (std::string source);
    static std::string lightSamplerFallback (std::string source);
    [[nodiscard]] static std::string softBlendDepthCompatibility (const std::string& filename, std::string source);
    // a_Position of WE's quads points up, ours down (the matrices make up for it): a vertex shader that moves the
    // vertex before the matrix multiplication gets WE's direction on the way in and ours on the way out
    [[nodiscard]] std::string applyVertexPositionFlipCompatibility (std::string source) const;
    // the y flip of our scene buffer is in the projection: a model shader that works out gl_Position without one gets
    // it after main ()
    [[nodiscard]] std::string applyModelClipFlipCompatibility (std::string source) const;
    // the translator names the SV_POSITION input of the pixel shader gl_Position, same data as
    // gl_FragCoord
    [[nodiscard]] std::string applyFragmentPositionCompatibility (std::string source) const;
    [[nodiscard]] std::string applyCoverageDitherCompatibility (std::string source) const;
    /** a fragment unit of an alphatocoverage pass, which dithers its alpha on a single sampled target */
    [[nodiscard]] bool ditheredCoverage () const;
    [[nodiscard]] std::string applyConstFunctionReturnCompatibility (std::string source) const;
    // HLSL allows non-constant `const` locals, drops the `const`
    [[nodiscard]] std::string applyNonConstantConstCompatibility (std::string source) const;
    // same for globals: the initializer moves to the top of main() under the declaration's #if branch
    [[nodiscard]] std::string applyNonConstantGlobalConstCompatibility (std::string source) const;
    // strips HLSL flow control attributes (`[loop]`, `[unroll(4)]`, `[branch]`)
    [[nodiscard]] std::string applyHlslAttributeCompatibility (std::string source) const;
    [[nodiscard]] std::string applyPuppetFrameCompatibility (std::string source) const;
    [[nodiscard]] std::string applyPuppetShadowCompatibility (std::string source) const;
    [[nodiscard]] std::string applyHlslRefractionOffsetCompatibility (std::string source) const;
    [[nodiscard]] std::string applyReflectionOffsetCompatibility (std::string source) const;
    [[nodiscard]] std::string applyHlslTangentFlipCompatibility (std::string source) const;
    [[nodiscard]] std::string applyPackedFloatArrayCompatibility (std::string source) const;
    [[nodiscard]] std::string applyGeometryDialect (std::string source) const;
    [[nodiscard]] std::string applyGeometryOutputNames (std::string source) const;
    [[nodiscard]] int defineValue (const std::string& name, const std::string& source) const;
    void noteAssetPatch (std::string_view patch, bool applied) const;

    void parseComboConfiguration (const std::string& content, int defaultValue = 0);
    void parseParameterConfiguration (const std::string& type, const std::string& name, const std::string& content);
    void parseSamplerParameter (const std::string& name, const JSON& data, const std::optional<JSON>& defvalue);
    void discoverTextureCombo (size_t index, const JSON& data, const std::optional<JSON>& defvalue);

    GLSLContext::UnitType m_type;
    std::string m_file;
    std::string m_content;
    mutable std::optional<uint64_t> m_fileDigest;
    std::string m_preprocessed;
    bool m_feedsGeometry { false };
    bool m_drawsModel { false };
    std::string m_final;
    std::map<std::string, int> m_trimmedVaryingArrays;
    bool m_released { false };
    std::map<std::string, bool> m_referenced = {};
    std::vector<std::unique_ptr<Variables::ShaderVariable>> m_ownedParameters = {};
    std::vector<Variables::ShaderVariable*> m_parameters = {};
    const ComboMap& m_combos;
    const ComboMap& m_overrideCombos;
    ComboMap m_discoveredCombos = {};
    std::map<std::string, bool> m_usedCombos = {};
    const TextureMap& m_passTextures;
    const TextureMap& m_overrideTextures;
    TextureMap m_defaultTextures = {};
    std::set<int> m_formatComboSlots = {};
    std::map<int, std::vector<std::string>> m_componentCombos = {};
    const ShaderUnit* m_link;
    const AssetLocator& m_assetLocator;
};
}
