#pragma once
#include "WallpaperEngine/Data/Model/Types.h"
#include "WallpaperEngine/Render/CObject.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace WallpaperEngine::Render::Wallpapers {
class CScene;
}

namespace WallpaperEngine::Scripting {
class ScriptableObject : virtual public CObject {
public:
    struct PropertyEntry {
	std::string key;
	DynamicValue& value;
	/** a key of the object in scene.json, not a value inside of an effect, a layer or an override */
	bool sceneKey = true;
    };

    ScriptableObject (Wallpapers::CScene& scene, const Object& object);
    ~ScriptableObject () override = default;

    DynamicValue* tryGetProperty (const std::string& name);

    [[nodiscard]] const std::map<std::string, PropertyEntry>& getProperties () const;

    enum class Playback { Playing, Paused, Stopped };

    void setPlayback (Playback playback) { this->m_playback = playback; }
    virtual void applyPlayback (Playback playback) { this->m_playback = playback; }
    [[nodiscard]] Playback getPlayback () const { return this->m_playback; }

    [[nodiscard]] virtual bool isPlaying () const { return this->m_playback == Playback::Playing; }

    /** thisObject is the IAnimationLayer */
    void registerAnimationLayerProperties (size_t serial, const ImageAnimationLayer& layer);
    void unregisterAnimationLayerProperties (size_t serial);
    void unregisterProperty (const std::string& name);

    void dropScriptSources ();

protected:
    void registerProperty (
	const std::string& name, DynamicValue& value, const std::string& animationGroup = {},
	const std::string& animationKey = {}
    );
    void registerRenderableProperties (
	const RenderableSettings& renderable, const UserSetting& colorBlendMode, const UserSetting& brightness
    );
    void registerPathDeformProperties (const Data::Model::PathDeformData& deform);
    /** Effect pass constants (Radius, Area, ...) only matter to the script engine when they carry a script or animation
     */
    void registerEffectConstants (const std::vector<ImageEffectUniquePtr>& effects);
    std::vector<std::string> registerPassConstants (
	const std::string& prefix, const ShaderConstantMap& constants,
	const std::function<void (const std::string& property)>& configure = {}
    );

private:
    Playback m_playback = Playback::Playing;
    std::map<std::string, PropertyEntry> m_properties;
    std::vector<DynamicValue*> m_replacedValues;
};
}