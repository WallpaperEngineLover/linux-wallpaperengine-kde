#pragma once

#include "Adapters/VectorAdapter.h"
#include "AnimationSystem.h"
#include "ConsoleObject.h"
#include "EngineObject.h"
#include "ErrorRepeatFilter.h"
#include "InputObject.h"
#include "LocalStorageObject.h"
#include "SceneObject.h"
#include "ScriptWatchdog.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "WallpaperEngine/Data/Model/DynamicValue.h"
#include "WallpaperEngine/Data/Model/Types.h"
#include "WallpaperEngine/Media/MediaSource.h"
#include "WallpaperEngine/Media/ThumbnailPalette.h"

#include <v8-array-buffer.h>
#include <v8-context.h>
#include <v8-exception.h>
#include <v8-isolate.h>
#include <v8-local-handle.h>
#include <v8-persistent-handle.h>
#include <v8-script.h>

namespace WallpaperEngine::Media {
class MediaSource;
}

namespace WallpaperEngine::Render {
class EditorDrawing;
}

namespace WallpaperEngine::Render::Wallpapers {
class CScene;
}

namespace WallpaperEngine::Render::Objects {
class CImage;
class PuppetRig;
}

namespace WallpaperEngine::VideoPlayback::MPV {
class GLPlayer;
}

namespace WallpaperEngine::Scripting {
/** The decimal number a float was written as: 0.42353 for 0.42353f, not 0.4235300123691559 */
double decimalOf (float value);

bool jsToDynamicValue (
    v8::Isolate* isolate, v8::Local<v8::Value> val, WallpaperEngine::Data::Model::DynamicValue& source
);

/** A rad2deg effect constant is a float uniform whatever type its JSON default gave the value ("value": 0 is an Int) */
bool holdsAngleConstant (const WallpaperEngine::Data::Model::DynamicValue& value, bool inDegrees);

std::string enumPropertyValue (std::string_view property, const std::string& text);

/** Logs what tryCatch caught, once per distinct error and context since failing scripts throw every frame */
void logJSException (
    v8::Isolate* isolate, const v8::TryCatch& tryCatch, const char* context,
    const std::optional<std::string>& source = std::nullopt
);

class ScriptPropertiesObject;
class ScriptableObject;
namespace Adapters {
    class ScriptableObjectAdapter;
}
using namespace WallpaperEngine::Data::Model;

using ScriptLayerHandle = int;
static constexpr ScriptLayerHandle kInvalidLayerHandle = 0;

class ScriptEngine {
public:
    struct LoadedModule {
	DynamicValue& value;
	v8::Global<v8::Object> module;
	ScriptableObject* object = nullptr;
	// init()/applyUserProperties() wait for the first tick() so every layer of the scene already
	// exists when a script looks its siblings up with thisScene.getLayer()
	bool initialized = false;
	// the user properties, settings and media state of the start went out, or never will: a layer a script makes
	// later gets no applyUserProperties() / applyGeneralSettings()
	bool delivered = false;
	v8::Global<v8::Value> thisObject;
	std::function<v8::Local<v8::Value> (ScriptEngine&)> thisObjectFactory;
	std::string propertyName;
	// effect constants with "conversion":"rad2deg": the pass does not exist yet when the script is queued, so the
	// answer (nothing while it is not known yet) comes from this probe on the first calls
	std::function<std::optional<bool> ()> degreesProbe;
	std::optional<bool> inDegrees;
	int cursorHandlers = -1;
	int buttonHandlers = -1;
	bool dropped = false;
	uint64_t order = 0;
	std::string key;
	/** the exports that threw: WE never calls one of them again, the script's others go on */
	std::set<std::string, std::less<>> failedExports;
    };
    struct JSObjectAdapters {
	std::unique_ptr<Adapters::VectorAdapter<4>> vec4;
	std::unique_ptr<Adapters::VectorAdapter<3>> vec3;
	std::unique_ptr<Adapters::VectorAdapter<2>> vec2;
	std::unique_ptr<Adapters::ScriptableObjectAdapter> object;
    };

    class Scope {
    public:
	explicit Scope (const ScriptEngine& engine);

    private:
	v8::Isolate::Scope m_isolateScope;
	v8::HandleScope m_handleScope;
	v8::Context::Scope m_contextScope;
    };

    ~ScriptEngine ();
    ScriptEngine (Render::Wallpapers::CScene& scene, Media::MediaSource& mediaSource);
    ScriptEngine (const ScriptEngine&) = delete;
    ScriptEngine& operator= (const ScriptEngine&) = delete;

    static ScriptEngine& from (v8::Isolate* isolate) { return *static_cast<ScriptEngine*> (isolate->GetData (0)); }

    [[nodiscard]] v8::Isolate* getIsolate () const { return m_isolate; }
    [[nodiscard]] v8::Local<v8::Context> getContext () const { return m_context.Get (m_isolate); }
    [[nodiscard]] v8::Local<v8::Object> getGlobalThis () const { return this->getContext ()->Global (); }
    [[nodiscard]] LoadedModule* getRunningModule () const { return m_runningModule; }
    [[nodiscard]] bool lastCallStopped () const { return m_runawayReported; }
    ErrorRepeatFilter& errorFilter () { return m_errorFilter; }
    // true while a module's top level code runs, WE calls that the global scope
    [[nodiscard]] bool isEvaluatingModuleBody () const { return m_evaluatingModuleBody; }
    [[nodiscard]] bool isRunningUpdate () const { return m_runningUpdate; }
    [[nodiscard]] bool isInButtonCallback () const { return m_inButtonCallback; }
    bool takeUserCommand () { return std::exchange (m_userCommandAvailable, false); }
    v8::Local<v8::Value> dynamicToJs (DynamicValue& value) const;

    // a user property or script setting: live WE hands these over with the project's own decimals (0.42353) and colours
    // as a Vec3, layer properties as the float they are kept in (0.4235300123691559; probes/vector_digits.py)
    v8::Local<v8::Value> settingToJs (DynamicValue& value) const;
    v8::Local<v8::Value> userPropertyToJs (Property& property) const;
    // dynamicToJs()/assignJsValue() for a named object property: scripts see "angles" in degrees
    // inDegrees: a float effect constant that is held in radians and read by scripts in degrees
    // ("conversion":"rad2deg")
    v8::Local<v8::Value> propertyToJs (DynamicValue& value, std::string_view name, bool inDegrees = false) const;
    void assignPropertyJsValue (
	v8::Local<v8::Value> val, DynamicValue& target, std::string_view name, bool inDegrees = false
    ) const;

    void queueScript (
	const std::string& key, DynamicValue& currentValue, ScriptableObject& object,
	const std::string& propertyName = {}
    );

    void retireScript (const std::string& key);
    void dropScript (const std::string& key);
    /** the script is gone, what it left to be called is not called any more; no key is code without a script */
    [[nodiscard]] bool isDropped (const std::string& key) const;

    void dropObjectScripts (const ScriptableObject& object);
    void destroyObjectScripts (const ScriptableObject& object);

    /**
     * Around a script's createLayer / duplicateLayer, as live WE 2.9.74 does it (probes/api_cases.py createscript): the
     * top level of the new layer's scripts still sees the caller's thisLayer, start () runs their init () once the
     * layer is in its place, afterwards thisLayer is the caller's again. The first update () comes in the same frame.
     */
    class LayerCreation {
    public:
	explicit LayerCreation (ScriptEngine& engine);
	~LayerCreation ();
	LayerCreation (const LayerCreation&) = delete;
	LayerCreation& operator= (const LayerCreation&) = delete;

	void start ();

    private:
	ScriptEngine& m_engine;
	uint64_t m_mark;
	bool m_outer;
	v8::Local<v8::Value> m_layer;
	v8::Local<v8::Value> m_object;
    };

    [[nodiscard]] uint64_t moduleMark () const { return this->m_nextModuleOrder; }
    void dropModulesSince (uint64_t mark);

    /** Rebinds an already-running module under key to newValue in place when its script source is identical, so init()
     * does not run twice. Returns false if nothing was rebound */
    bool rebindScript (const std::string& key, DynamicValue& newValue);

    void tick ();
    /** calls every script's editorDraw, only for the editor's preview; a script that throws draws nothing */
    void editorDraw (Render::EditorDrawing& drawing);
    /** where the running editorDraw draws, nullptr outside of one */
    [[nodiscard]] Render::EditorDrawing* editorDrawing () const { return m_editorDrawing; }

    void initializePending ();

    // WE text scripts mutate thisLayer in place with optional init/update/destroy, so these keep per-layer state across
    // frames

    ScriptLayerHandle createLayerScript (
	const std::string& scriptSource, std::map<std::string, UserSettingUniquePtr>& initialScriptProps,
	const std::string& initialText
    );

    void tickLayer (ScriptLayerHandle handle, double time, double deltaTime, double fps);

    std::string layerText (ScriptLayerHandle handle);

    void destroyLayer (ScriptLayerHandle handle);

    [[nodiscard]] std::unordered_set<const ScriptableObject*> cursorHandlerObjects ();
    [[nodiscard]] bool wantsPointerButtons ();
    void noteButtonStateRead () { this->m_buttonStateRead = true; }
    /**
     * Calls handler (cursorEnter/Leave/Move/Down/Up/Click) on the object's scripts with button (always 0),
     * worldPosition, localPosition and hitBox
     */
    void dispatchCursorEvent (
	const char* handler, ScriptableObject& object, const glm::vec2& worldPosition, const glm::vec3& localPosition,
	const std::optional<std::string>& hitBox
    );

    void addAnimationLayerEndedCallback (const ScriptableObject& owner, size_t serial, v8::Local<v8::Value> callback);
    /** Runs the ended callbacks of that animation layer, from the puppet update like WE */
    void dispatchAnimationLayerEnded (const ScriptableObject& owner, size_t serial);
    /** Puppet clip event -> animationEvent with the payload JSON parsed, null if invalid */
    void dispatchClipEvent (const ScriptableObject& owner, const std::string& payload);
    void dispatchObjectEvent (const ScriptableObject& owner, const char* handler, const std::string& payload);
    void dispatchRigEvents (Render::Objects::PuppetRig& rig, ScriptableObject& owner);
    /** Marks a queued property script as possibly one on a rad2deg effect constant (it reads and writes degrees);
     * the probe answers nothing while the pass is not built yet */
    void setPropertyDegreesProbe (const std::string& key, std::function<std::optional<bool> ()> probe);
    void setThisObjectFactory (const std::string& key, std::function<v8::Local<v8::Value> (ScriptEngine&)> factory);

    AnimationSystem& getAnimations () { return m_animations; }
    [[nodiscard]] EngineObject& getEngineObject () const { return *m_engineObject; }
    [[nodiscard]] ScriptPropertiesObject& getScriptPropertiesObject () const { return *m_scriptPropertiesObject; }
    [[nodiscard]] SceneObject& getSceneObject () const { return *m_sceneObject; }
    [[nodiscard]] bool hasScript (const DynamicValue& value) const;
    [[nodiscard]] const JSObjectAdapters& getAdapters () const { return m_adapters; }
    [[nodiscard]] const Render::Wallpapers::CScene& getScene () const { return m_scene; }
    Render::Wallpapers::CScene& getScene () { return m_scene; }
    /** export 2 with the new render size */
    void notifyResizeScreen (const glm::vec2& size);
    /** export 4 with the changed properties */
    void notifyUserPropertiesChanged (const std::vector<std::string>& names);
    [[nodiscard]] std::optional<std::string> readScriptAsset (const std::string& path) const;

    v8::MaybeLocal<v8::Value> callAsModule (const std::string& key, v8::Local<v8::Function> callback);
    /** code that calls functions of that script: its thisLayer is in place and the limits of a call apply. What code
     * answers, false when a call in it came back empty */
    bool runAsModule (const std::string& key, const char* what, const std::function<bool ()>& code);

    /** The module an import names, compiled, instantiated and evaluated once per engine like scenescript64's
     *  resolver */
    v8::MaybeLocal<v8::Module> importModule (const std::string& specifier);

private:
    /**
     * Gives the JS that runs while it lives a time budget (the outermost one arms the watchdog, a call from a script
     * into another one shares it). A termination can still be pending when the watchdog fired as a call ended, the
     * outermost one cancels it once nothing is left to unwind
     */
    class RunLimit {
    public:
	explicit RunLimit (ScriptEngine& engine);
	~RunLimit ();
	RunLimit (const RunLimit&) = delete;
	RunLimit& operator= (const RunLimit&) = delete;

    private:
	ScriptEngine& m_engine;
    };

    /** the module whose code runs, with its thisLayer; nullptr leaves the current one */
    class RunningScope {
    public:
	RunningScope (ScriptEngine& engine, LoadedModule* module);
	~RunningScope () { m_engine.m_runningModule = m_previous; }
	RunningScope (const RunningScope&) = delete;
	RunningScope& operator= (const RunningScope&) = delete;

    private:
	ScriptEngine& m_engine;
	LoadedModule* m_previous;
    };

    /** After a call into JS came back empty: when V8 was terminating it, say why and switch off its module (nullptr for
     * a call without one, owner then names it in the log) */
    void stopRunaway (const LoadedModule* culprit, const char* what, std::string_view owner = {});
    void restoreHeapLimit ();
    static size_t nearHeapLimit (void* data, size_t currentLimit, size_t initialLimit);

    v8::MaybeLocal<v8::Value> call (LoadedModule& module, const char* name, int argc, v8::Local<v8::Value> argv[]);
    void evaluateGlobalScript (const std::string& source, const char* name);
    [[nodiscard]] v8::Local<v8::Value> textLayer (ScriptLayerHandle handle) const;

    void installBuiltins ();

    Media::ThumbnailPalette thumbnailPaletteFor (const Media::MediaSource::MediaInfo& media);
    v8::MaybeLocal<v8::Value> callEvent (LoadedModule& module, const char* name, int argc, v8::Local<v8::Value> argv[]);
    enum class MediaChange { Metadata, Thumbnail };
    void
    notifyMediaUpdate (const Media::MediaSource::MediaInfo& media, MediaChange change, LoadedModule* only = nullptr);
    using ModuleOrder = std::vector<std::pair<uint64_t, std::string>>;
    using ModuleStep = void (ScriptEngine::*) (const std::string&, LoadedModule&);
    [[nodiscard]] ModuleOrder modulesWhere (const std::function<bool (const LoadedModule&)>& wanted) const;
    void forModules (const ModuleOrder& order, ModuleStep step);
    void initializeModule (const std::string& key, LoadedModule& module);
    void deliverUserProperties (const std::string& key, LoadedModule& module);
    void deliverGeneralSettings (const std::string& key, LoadedModule& module);
    void deliverMediaState (const std::string& key, LoadedModule& module);
    [[nodiscard]] static bool moduleInDegrees (LoadedModule& module);
    [[nodiscard]] v8::Local<v8::Value> moduleToJs (LoadedModule& module) const;
    void assignModuleResult (v8::Local<v8::Value> result, LoadedModule& module) const;
    void bindThisLayer (ScriptableObject& object, LoadedModule* module = nullptr);
    v8::Local<v8::Object> initialUserProperties ();

public:
    v8::MaybeLocal<v8::Value> findAnimation (const std::string& name, std::optional<int> objectId);
    v8::MaybeLocal<v8::Value> findAnimation (const std::string& name, const std::string& group);

private:
    void dispatchAnimationEvents ();

    void ensureLayerRegistry ();

    std::unique_ptr<v8::ArrayBuffer::Allocator> m_allocator;
    v8::Isolate* m_isolate = nullptr;
    // how long one call into a script may run and how much memory its heap may take, 0 is no limit
    std::chrono::milliseconds m_callBudget {};
    size_t m_heapLimit;
    std::unique_ptr<ScriptWatchdog> m_watchdog;
    int m_runDepth = 0;
    // the call in progress, or the last one, was stopped and reported. Reset when the next outermost call starts
    bool m_runawayReported = false;
    ErrorRepeatFilter m_errorFilter;
    // the heap hit its limit during the call in progress, nearHeapLimit() terminated it
    bool m_heapExhausted = false;
    bool m_heapLimitRaised = false;
    v8::Global<v8::Context> m_context;
    std::map<std::string, v8::Global<v8::Module>> m_imports;
    Render::Wallpapers::CScene& m_scene;
    std::unique_ptr<EngineObject> m_engineObject;
    std::unique_ptr<InputObject> m_inputObject;
    std::unique_ptr<SceneObject> m_sceneObject;
    std::unique_ptr<ConsoleObject> m_consoleObject;
    std::unique_ptr<LocalStorageObject> m_localStorageObject;
    std::unique_ptr<ScriptPropertiesObject> m_scriptPropertiesObject;

    void eraseModule (const std::string& key);
    std::map<std::string, LoadedModule> m_scriptModules = {};
    uint64_t m_nextModuleOrder = 0;
    std::vector<std::string> m_retiredScriptKeys = {};

    LoadedModule* m_runningModule = nullptr;
    bool m_evaluatingModuleBody = false;
    bool m_runningUpdate = false;
    bool m_creatingLayer = false;
    bool m_startingScene = false;
    Render::EditorDrawing* m_editorDrawing = nullptr;
    v8::Global<v8::Object> m_editorDrawObject;
    bool m_inButtonCallback = false;
    bool m_userCommandAvailable = false;

    struct AnimationLayerEndedCallback {
	const ScriptableObject* owner;
	size_t serial;
	v8::Global<v8::Function> callback;
	const LoadedModule* module;
    };
    std::vector<AnimationLayerEndedCallback> m_animationLayerEndedCallbacks = {};

    ScriptLayerHandle m_nextLayerId = 1;
    bool m_layerRegistryReady = false;
    std::map<ScriptLayerHandle, bool> m_layerInitialized;
    Media::MediaSource& m_mediaSource;
    std::function<void ()> m_unregisterMediaUpdateCallback;
    std::function<void ()> m_unregisterAlbumArtUpdateCallback;
    std::filesystem::path m_palettePath;
    bool m_buttonStateRead = false;
    Media::ThumbnailPalette m_palette;

    JSObjectAdapters m_adapters;
    AnimationSystem m_animations;
};
}
