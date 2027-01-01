#pragma once

#include "WallpaperEngine/Render/CObject.h"
#include "WallpaperEngine/Render/FBOProvider.h"
#include "WallpaperEngine/Render/Objects/Effects/CPass.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"
#include <optional>

#include "WallpaperEngine/Render/Shaders/Shader.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render;

namespace WallpaperEngine::Render::Objects {
class CRenderable : virtual public CObject, public FBOProvider {
    friend CObject;

public:
    CRenderable (Wallpapers::CScene& scene, const Object& object, const Material& material);

    [[nodiscard]] std::shared_ptr<const TextureProvider> getTexture () const;

    [[nodiscard]] double getAnimationTime () const;
    /** WE when every frame time is 0: each rendered frame moves on one frame (back when the clock runs backwards), a
     *  clock that did not move keeps it */
    [[nodiscard]] int zeroLengthTextureFrame (int count) const;

    void setup () override;

    [[nodiscard]] virtual const float& getBrightness () const = 0;
    [[nodiscard]] virtual const float& getUserAlpha () const = 0;
    [[nodiscard]] virtual const float& getAlpha () const = 0;
    [[nodiscard]] virtual const glm::vec3& getColor () const = 0;
    [[nodiscard]] virtual const glm::vec4& getColor4 () const = 0;
    [[nodiscard]] virtual const glm::vec3& getCompositeColor () const = 0;
    /** 3D models draw with the camera's matrices, layers with quads of their own */
    [[nodiscard]] virtual bool isModel () const { return false; }
    /** Frame (index in the texture's frame list) every animated texture shows while this draws, instead of the
     *  shared clock (renderer +4908) */
    [[nodiscard]] virtual std::optional<int> getTextureFrameOverride () const { return std::nullopt; }

    using EffectBuffers = std::vector<std::pair<const FBO*, std::shared_ptr<CFBO>>>;
    void registerEffectBuffers (const ImageEffect& effect, EffectBuffers buffers);
    // IEffect.executeMaterialFunction (2.8.42): "clear" clears as many buffers as it names, always the
    // first ones, each to its clear color; false when the effect isn't ours
    [[nodiscard]] bool executeEffectFunction (const ImageEffect& effect, const std::string& name) const;
    /** WE only keeps a material's first pass, what IEffect.getMaterial hands out */
    void registerEffectMaterial (const ImageEffect& effect, size_t passIndex, Effects::CPass* pass);
    [[nodiscard]] Effects::CPass* getEffectMaterial (const ImageEffect& effect, size_t passIndex) const;
    void releaseEffectMaterials ();

protected:
    void detectTexture ();
    /** the same for models and particles, which WE draws with the missing texture when theirs cannot be loaded */
    void detectTextureOrMissing ();

    double m_animationTime = 0.0;
    mutable int m_zeroLengthFrame = 0;
    mutable std::optional<double> m_zeroLengthClock = std::nullopt;

    std::shared_ptr<const TextureProvider> m_texture = nullptr;
    const Material& m_material;
    std::map<const ImageEffect*, EffectBuffers> m_effectBuffers = {};
    std::map<const ImageEffect*, std::vector<Effects::CPass*>> m_effectMaterials = {};
    std::map<std::pair<const ImageEffect*, size_t>, Effects::CPass::ScriptState> m_releasedScriptStates = {};
};
}
