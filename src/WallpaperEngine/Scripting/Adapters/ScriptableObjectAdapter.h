#pragma once

#include <v8-local-handle.h>
#include <v8-persistent-handle.h>

#include "WallpaperEngine/Scripting/HandleTable.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace v8 {
class Function;
class Object;
class Private;
}

namespace WallpaperEngine::Data::Model {
struct ImageEffect;
class Object;
}

namespace WallpaperEngine::Render::Objects {
class CCamera;
class CImage;
class CParticle;
}

namespace WallpaperEngine::Render::Objects::Effects {
class CPass;
}

namespace WallpaperEngine::Scripting {
class AnimationSystem;
class ScriptEngine;
class ScriptableObject;
}

namespace WallpaperEngine::Scripting::Adapters {
struct NativeProperty {
    std::string name;
    std::function<v8::Local<v8::Value> ()> get;
    std::function<void (v8::Local<v8::Value>)> set = nullptr;
    // one of the class's own (reflected) properties, which engine.animate may drive; a material's shader constants are
    // not
    bool reflected = true;
};

/** IVideoTexture state (WE: +232..+264 of the object it keeps at layer +1216) */
struct VideoTexture {
    float rate = 1.0f;
    bool loop = true;
    float lastTime = 0.0f;
    bool armed = true;
    /** with the key of the script that added it: a callback runs as that script and goes with it */
    std::vector<std::pair<std::string, v8::Global<v8::Function>>> endedCallbacks = {};
};

struct Layer {
    ScriptableObject* object = nullptr;
    void* handle = nullptr;
    // one JS object per layer like scenescript64, scripts compare layers, key maps by them and tag them (3378399626's
    // widget, 3577513994's icon.clicked)
    v8::Global<v8::Object> instance;
    v8::Global<v8::Object> textureAnimation;
    v8::Global<v8::Object> particleInstance;
    v8::Global<v8::Object> videoTexture;
    std::unique_ptr<VideoTexture> videoTextureState;
    std::vector<std::unique_ptr<std::vector<NativeProperty>>> natives;
    std::vector<void*> nativeHandles;
};

/** IAnimationLayer for the puppet animation layer with that serial */
v8::Local<v8::Value> makeAnimationLayerHandle (ScriptEngine& engine, ScriptableObject& object, size_t serial);

/** Animation group of an animation layer's own properties, which WE keys by the layer's own id */
std::string animationLayerGroup (int objectId, size_t serial);

class ScriptableObjectAdapter {
public:
    explicit ScriptableObjectAdapter (ScriptEngine& engine);

    v8::Local<v8::Object> instantiate (ScriptableObject& object);

    ScriptableObject* getObject (v8::Local<v8::Value> value) const;
    /** For engine.animate: nullopt for a plain object, else whether `name` is one of the API object's own writable
     * properties (WE checks its native class's reflection) */
    std::optional<bool> animationTarget (v8::Local<v8::Object> target, const std::string& name) const;
    Layer& layerOf (ScriptableObject& object);
    [[nodiscard]] Layer* layerAt (void* handle) const { return m_layerHandles.find (handle); }
    [[nodiscard]] NativeProperty* nativeAt (void* handle) const { return m_nativeHandles.find (handle); }

    void forget (const ScriptableObject& object);
    /** lets go of the IAnimation objects whose timeline is gone, scripts create animated layers without end */
    void forgetAnimations (AnimationSystem& system);

    v8::Local<v8::Value> textureAnimation (Layer& layer);
    v8::Local<v8::Value> particleInstance (Layer& layer);
    v8::Local<v8::Value> videoTexture (Layer& layer);
    /** Steps every IVideoTexture's ended state for this frame, returns the callbacks due now */
    std::vector<std::pair<std::string, v8::Local<v8::Function>>> takeDueVideoEndedCallbacks ();
    void dropVideoEndedCallbacks (const std::string& script);
    /** Whether a script ever got an IEffect or IMaterial of one of the object's effects: those keep raw references into
     * the object's model for as long as the engine lives */
    [[nodiscard]] bool hasEffectHandles (const Data::Model::Object& object) const;
    v8::Local<v8::Value> effect (Data::Model::ImageEffect& effect);
    v8::Local<v8::Value> material (Data::Model::ImageEffect& effect, size_t passIndex);
    v8::Local<v8::Value> ownMaterial (int objectId, size_t passIndex);
    /** IAnimation of an animated property's timeline, one JS object per timeline */
    v8::Local<v8::Value> animation (int systemId, int clockId);
    /** WE 2.9 camera path entry: an animation object, the same one every time */
    v8::Local<v8::Value> cameraPath (Render::Objects::CCamera& camera, int index);
    // a script object like scenescript64 builds WE's natives: own enumerable data properties with live values,
    // properties before methods, read only writes throw
    v8::Local<v8::Object> makeNativeObject (
	std::vector<NativeProperty> properties,
	const std::vector<std::pair<std::string, v8::Local<v8::Function>>>& methods, Layer* owner = nullptr
    );

    ScriptEngine& getEngine () const { return m_engine; }

private:
    v8::Local<v8::Value> materialObject (
	const void* owner, size_t passIndex, const std::function<Render::Objects::Effects::CPass*()>& passOf,
	const std::function<std::string ()>& groupOf, Layer* layer = nullptr
    );
    ScriptEngine& m_engine;

    std::unordered_map<const ScriptableObject*, std::unique_ptr<Layer>> m_layers;
    HandleTable<Layer> m_layerHandles;
    HandleTable<NativeProperty> m_nativeHandles;
    // by the clock's id, each with the members its object reads through
    std::unordered_map<int, Layer> m_animations;
    // by the entry's runtime id
    std::unordered_map<int, v8::Global<v8::Object>> m_cameraPaths;
    std::unordered_map<const Data::Model::ImageEffect*, v8::Global<v8::Object>> m_effects;
    // by the effect, or by the Layer whose own material it is
    std::map<std::pair<const void*, size_t>, v8::Global<v8::Object>> m_materials;
    // blending, alphawriting, depthtest, depthwrite, cullmode, colorwrite, castshadow, castshadowalphatocoverage
    std::map<std::pair<const void*, size_t>, std::array<uint8_t, 8>> m_materialStates;
    std::vector<std::unique_ptr<std::vector<NativeProperty>>> m_nativeMembers;
    v8::Global<v8::Private> m_layerKey;
    v8::Global<v8::Private> m_animatableKey;
    v8::Global<v8::Function> m_layerConstructor;
    v8::Global<v8::Function> m_nativeConstructor;
};
}
