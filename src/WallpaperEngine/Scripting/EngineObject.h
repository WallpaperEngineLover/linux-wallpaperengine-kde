#pragma once

#include <v8-array-buffer.h>
#include <v8-function-callback.h>
#include <v8-local-handle.h>
#include <v8-persistent-handle.h>

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace v8 {
class Array;
class Function;
class Object;
}

namespace WallpaperEngine::Render::Wallpapers {
class CScene;
}
namespace WallpaperEngine::Scripting {
class ScriptEngine;
class ScriptableObject;
class EngineObject {
public:
    EngineObject (ScriptEngine& engine, Render::Wallpapers::CScene& scene);

    [[nodiscard]] const Render::Wallpapers::CScene& getScene () const { return m_scene; }
    [[nodiscard]] v8::Local<v8::Object> getInstance () const;
    [[nodiscard]] ScriptEngine& getEngine () const { return m_engine; }

    v8::Local<v8::Value> addTimer (v8::Local<v8::Function> callback, float seconds, bool interval);
    bool stopTimer (v8::Local<v8::Array> data);

    void tick ();
    /** After the updates (wallpaper64 2.9.72 `sub_1401A4030`, scenescript64 `sub_181368C50`) */
    void activateAnimations ();
    v8::Local<v8::Object> registerAudioBuffers (int resolution);

    void animate (const v8::FunctionCallbackInfo<v8::Value>& info);
    /** the stop function an animation returns: true when it was still running */
    bool cancelAnimation (uint64_t id);
    void addAnimationCallback (uint64_t id, v8::Local<v8::Function> callback);
    /** scenescript64 2.9.72 `sub_18136CDB0`: a script takes its timers and animations along, none of their callbacks
     * run */
    void dropScript (const std::string& key);
    /** the animations of a destroyed object end the same way, whichever script started them */
    void dropTarget (const ScriptableObject& object);

protected:
    // scenescript64 2.8.42: seconds counted down by the
    // frame time, an interval goes back to its full duration after each call
    struct Timer {
	uint64_t id;
	std::string owner;
	uint64_t ownerOrder;
	float remaining;
	float duration;
	bool interval;
	v8::Global<v8::Function> callback;
	v8::Global<v8::Array> stopData;
    };

    // scenescript64 2.9.23 engine.animate: a property or a getter / setter pair driven from one value to another
    struct Animation {
	uint64_t id = 0;
	std::string owner;
	v8::Global<v8::Object> target;
	v8::Global<v8::Value> property;
	v8::Global<v8::Function> getter;
	v8::Global<v8::Function> setter;
	bool hasFrom = false;
	int components = 1;
	std::array<double, 4> from {};
	std::array<double, 4> to {};
	double duration = 0.0;
	double delay = 0.0;
	double elapsed = 0.0;
	int easing = 0;
	bool started = false;
	/** not stepped before the frame's activateAnimations */
	bool pending = true;
	/** a given start value is written once more after the updates, until the first step */
	bool writesStart = false;
	uint64_t frame = 0;
	v8::Global<v8::Function> onComplete;
	v8::Global<v8::Function> onCancelled;
	std::vector<v8::Global<v8::Function>> completions;
    };

    void tickAnimations (float frameTime);
    bool applyAnimation (uint64_t id, double progress);
    bool writeAnimation (uint64_t id, double progress);
    // callbacks may start and stop animations, so a pass over them keeps only the ids
    [[nodiscard]] std::vector<uint64_t> animationIds () const;
    bool currentAnimationValue (const Animation& animation, v8::Local<v8::Value>& value) const;
    bool finishAnimation (uint64_t id, bool completed);
    /** WE runs a finished or cancelled animation's callbacks after the tick's loop (`sub_181368440`) */
    void runFinishedCallbacks ();

    std::vector<Animation> m_animations;
    std::vector<std::pair<std::string, v8::Global<v8::Function>>> m_finishedCallbacks;
    uint64_t m_nextAnimationId = 0;
    uint64_t m_animationFrame = 0;
    std::vector<Timer> m_timers;
    uint64_t m_nextTimerId = 0;
    Render::Wallpapers::CScene& m_scene;
    ScriptEngine& m_engine;

    v8::Global<v8::Object> m_instance;
    std::array<std::shared_ptr<v8::BackingStore>, 9> m_audioBuffers;
};
}
