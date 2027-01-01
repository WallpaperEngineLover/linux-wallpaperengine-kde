#include "EngineObject.h"
#include "JS.h"
#include "ScriptEngine.h"
#include "WallpaperEngine/Logging/Log.h"

#include "WallpaperEngine/Audio/Drivers/AudioDriver.h"
#include "WallpaperEngine/Audio/Drivers/Recorders/PlaybackRecorder.h"
#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Desktop/UserShortcut.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"
#include "WallpaperEngine/Scripting/Adapters/ScriptableObjectAdapter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace WallpaperEngine::Scripting;

extern float g_Daytime;

namespace {
void engine_animate (const v8::FunctionCallbackInfo<v8::Value>& info);

EngineObject& engineOf (const v8::FunctionCallbackInfo<v8::Value>& info) {
    return ScriptEngine::from (info.GetIsolate ()).getEngineObject ();
}

// rebuilt on every read so scripts always see the current values
void engine_get_user_properties (const v8::FunctionCallbackInfo<v8::Value>& info) {
    if (JS::rejectInModuleBody (info, "userProperties", "accessed")) {
	return;
    }

    auto& engine = ScriptEngine::from (info.GetIsolate ());
    const auto context = engine.getContext ();
    const v8::Local<v8::Object> result = v8::Object::New (info.GetIsolate ());

    for (const auto& [name, property] : engine.getScene ().getUserProperties ()) {
	JS::set (context, result, name, engine.userPropertyToJs (*property));
    }

    info.GetReturnValue ().Set (result);
}

// engine.openUserShortcut (name): only inside cursorDown, cursorUp or cursorClick, one
// command per call of those; the property must hold a usershortcut, the answer is whether it was started
void engine_open_user_shortcut (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& engine = ScriptEngine::from (info.GetIsolate ());

    if (!engine.isInButtonCallback ()) {
	JS::throwSyntaxError (info.GetIsolate (), "Cannot execute user command outside of cursor callbacks.");
	return;
    }

    if (info.Length () < 1 || !info[0]->IsString ()) {
	info.GetReturnValue ().Set (false);
	return;
    }

    if (!engine.takeUserCommand ()) {
	JS::throwSyntaxError (info.GetIsolate (), "Cannot execute more than one user command per cursor click.");
	return;
    }

    const std::string propertyName = JS::toString (info.GetIsolate (), info[0]);
    const auto& properties = engine.getScene ().getUserProperties ();
    const auto property = properties.find (propertyName);

    if (property == properties.end () || !property->second->is<WallpaperEngine::Data::Model::PropertyUserShortcut> ()) {
	sLog.error ("openUserShortcut: no user shortcut property named ", propertyName);
	info.GetReturnValue ().Set (false);
	return;
    }

    const auto shortcut = WallpaperEngine::Desktop::UserShortcut::parse (property->second->getString ());

    if (!shortcut.has_value ()) {
	info.GetReturnValue ().Set (false);
	return;
    }

    sLog.out ("Opening user shortcut ", propertyName, ": ", shortcut->target);
    shortcut->launch ();
    info.GetReturnValue ().Set (true);
}

// scripts only ever hand the result back to layer properties (layer.font = ...), so the path itself is the handle
void engine_register_asset (const v8::FunctionCallbackInfo<v8::Value>& info) {
    if (!ScriptEngine::from (info.GetIsolate ()).isEvaluatingModuleBody ()) {
	JS::throwSyntaxError (info.GetIsolate (), "registerAsset can only be called from global scope.");
	return;
    }

    if (info.Length () < 1 || !info[0]->IsString ()) {
	return;
    }

    info.GetReturnValue ().Set (info[0]);
}

// engine.isRunningInEditor() and friends: fixed answers, this is always a plain desktop wallpaper
void engine_query_flag (const v8::FunctionCallbackInfo<v8::Value>& info, int answer) {
    info.GetReturnValue ().Set (answer != 0);
}

// the scene's own coordinate space (project width/height), not the monitor resolution
void engine_get_canvas_size (const v8::FunctionCallbackInfo<v8::Value>& info) {
    if (JS::rejectInModuleBody (info, "canvasSize", "accessed")) {
	return;
    }

    auto& engine = ScriptEngine::from (info.GetIsolate ());
    const auto& camera = engine.getScene ().getCamera ();

    info.GetReturnValue ().Set (engine.getAdapters ().vec2->create (
	camera.isPerspective () ? glm::vec2 (0.0f) : glm::vec2 (camera.getWidth (), camera.getHeight ())
    ));
}

glm::vec2 engine_screen_size (const ScriptEngine& engine) {
    const auto& screen = engine.getScene ().getScreenSize ();

    if (screen.x > 0 && screen.y > 0) {
	return glm::vec2 (screen);
    }

    const auto& camera = engine.getScene ().getCamera ();
    return { camera.getWidth (), camera.getHeight () };
}

void engine_get_screen_resolution (const v8::FunctionCallbackInfo<v8::Value>& info) {
    if (JS::rejectInModuleBody (info, "screenResolution", "accessed")) {
	return;
    }

    auto& engine = ScriptEngine::from (info.GetIsolate ());

    info.GetReturnValue ().Set (engine.getAdapters ().vec2->create (engine_screen_size (engine)));
}

// magic 1 asks for landscape instead of portrait
void engine_query_orientation (const v8::FunctionCallbackInfo<v8::Value>& info, int landscape) {
    if (JS::rejectInModuleBody (info, landscape != 0 ? "isLandscape" : "isPortrait", "called")) {
	return;
    }

    const auto size = engine_screen_size (ScriptEngine::from (info.GetIsolate ()));

    info.GetReturnValue ().Set (landscape != 0 ? size.x >= size.y : size.y > size.x);
}

void engine_is_object_valid (const v8::FunctionCallbackInfo<v8::Value>& info) {
    info.GetReturnValue ().Set (
	info.Length () > 0
	&& ScriptEngine::from (info.GetIsolate ()).getAdapters ().object->getObject (info[0]) != nullptr
    );
}

void engine_get_frametime (const v8::FunctionCallbackInfo<v8::Value>& info) {
    if (JS::rejectInModuleBody (info, "frametime", "accessed")) {
	return;
    }

    info.GetReturnValue ().Set (
	static_cast<double> (ScriptEngine::from (info.GetIsolate ()).getScene ().getDeltaTime ())
    );
}

void engine_get_runtime (const v8::FunctionCallbackInfo<v8::Value>& info) {
    if (JS::rejectInModuleBody (info, "runtime", "accessed")) {
	return;
    }

    info.GetReturnValue ().Set (
	static_cast<double> (ScriptEngine::from (info.GetIsolate ()).getScene ().getSceneClock ())
    );
}

void engine_get_daytime (const v8::FunctionCallbackInfo<v8::Value>& info) {
    if (JS::rejectInModuleBody (info, "timeOfDay", "accessed")) {
	return;
    }

    info.GetReturnValue ().Set (static_cast<double> (g_Daytime));
}

// the stop function setTimeout/setInterval return, also engine.clearTimeout without a timer bound to it
void engine_clear_timeout (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& engine = ScriptEngine::from (info.GetIsolate ());

    if (JS::rejectInModuleBody (info, "timeout", "cleared") || JS::rejectInEditorDraw (info, "clearTimeout")) {
	return;
    }

    info.GetReturnValue ().Set (
	info.Data ()->IsArray () && engine.getEngineObject ().stopTimer (info.Data ().As<v8::Array> ())
    );
}

// engine.setTimeout (callback, delay) / setInterval (callback, delay): delays are
// milliseconds, a timeout's is optional, an interval needs one above 0
void engine_add_timer (const v8::FunctionCallbackInfo<v8::Value>& info, int interval) {
    if (JS::rejectInModuleBody (info, interval ? "setInterval" : "setTimeout", "called")
	|| JS::rejectInEditorDraw (info, interval ? "setInterval" : "setTimeout")) {
	return;
    }

    // an argument the original refuses answers null
    info.GetReturnValue ().SetNull ();

    if (info.Length () < (interval ? 2 : 1) || !info[0]->IsFunction ()) {
	return;
    }

    float seconds = 0.0f;

    if (info.Length () > 1 && info[1]->IsNumber ()) {
	seconds = static_cast<float> (info[1].As<v8::Number> ()->Value () / 1000.0);
    } else if (interval) {
	return;
    }

    if (interval && seconds <= 0.0f) {
	return;
    }

    info.GetReturnValue ().Set (engineOf (info).addTimer (info[0].As<v8::Function> (), seconds, interval != 0));
}

// engine.registerAudioBuffers(resolution): only from a module's top level
// code, no number argument means 16, anything but 16/32/64 throws. Both errors are SyntaxErrors in live WE.
void engine_register_audio_buffers (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& engine = ScriptEngine::from (info.GetIsolate ());

    if (!engine.isEvaluatingModuleBody ()) {
	JS::throwSyntaxError (info.GetIsolate (), "registerAudioBuffers can only be called from global scope.");
	return;
    }

    int resolution = 16;

    if (info.Length () > 0 && info[0]->IsNumber ()) {
	resolution = info[0]->Int32Value (engine.getContext ()).FromMaybe (0);
    }

    if (resolution != 16 && resolution != 32 && resolution != 64) {
	JS::throwSyntaxError (info.GetIsolate (), "Resolution must be either 16, 32 or 64.");
	return;
    }

    info.GetReturnValue ().Set (engine.getEngineObject ().registerAudioBuffers (resolution));
}
}

EngineObject::EngineObject (ScriptEngine& engine, Render::Wallpapers::CScene& scene) :
    m_scene (scene), m_engine (engine) {
    auto* isolate = engine.getIsolate ();
    const auto context = engine.getContext ();
    const v8::Local<v8::Object> instance = v8::Object::New (isolate);
    const auto accessor = [&] (const char* name, v8::FunctionCallback getter) {
	JS::defineReadOnlyAccessor (context, instance, name, getter);
    };
    const auto method = [&] (const char* name, v8::FunctionCallback callback, int length) {
	JS::define (context, instance, name, JS::function (context, callback, {}, length));
    };

    accessor ("frametime", engine_get_frametime);
    accessor ("runtime", engine_get_runtime);
    accessor ("timeOfDay", engine_get_daytime);
    accessor ("canvasSize", engine_get_canvas_size);
    accessor ("userProperties", engine_get_user_properties);
    for (const int resolution : { 16, 32, 64 }) {
	const std::string constant = "AUDIO_RESOLUTION_" + std::to_string (resolution);
	JS::defineConstant (context, instance, constant, v8::Integer::New (isolate, resolution));
    }
    method ("setInterval", JS::bind<engine_add_timer, 1>, 2);
    method ("setTimeout", JS::bind<engine_add_timer, 0>, 2);
    method ("registerAsset", engine_register_asset, 1);
    method ("openUserShortcut", engine_open_user_shortcut, 1);
    method ("registerAudioBuffers", engine_register_audio_buffers, 1);
    method ("isRunningInEditor", JS::bind<engine_query_flag, 0>, 0);
    method ("isDesktopDevice", JS::bind<engine_query_flag, 1>, 0);
    method ("isMobileDevice", JS::bind<engine_query_flag, 0>, 0);
    method ("isWallpaper", JS::bind<engine_query_flag, 1>, 0);
    method ("isScreensaver", JS::bind<engine_query_flag, 0>, 0);
    accessor ("screenResolution", engine_get_screen_resolution);
    method ("isPortrait", JS::bind<engine_query_orientation, 0>, 0);
    method ("isLandscape", JS::bind<engine_query_orientation, 1>, 0);
    method ("clearTimeout", engine_clear_timeout, 1);
    method ("isObjectValid", engine_is_object_valid, 1);
    method ("animate", engine_animate, 0);

    this->m_instance.Reset (isolate, instance);
}

v8::Local<v8::Object> EngineObject::getInstance () const { return this->m_instance.Get (this->m_engine.getIsolate ()); }

// WE keeps nine buffers per script context and wraps them in new Float32Arrays over a new ArrayBuffer on every call,
// so all registrations of a resolution share their memory
v8::Local<v8::Object> EngineObject::registerAudioBuffers (int resolution) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();
    const int first = 3 * (resolution >> 5);

    for (int index = 0; index < 9; index++) {
	if (this->m_audioBuffers[index] == nullptr) {
	    // not the isolate's allocator: that one refuses a script that holds too much, and a native allocation
	    // failing takes the process down
	    const size_t count = 16u << (index / 3);

	    this->m_audioBuffers[index] = v8::ArrayBuffer::NewBackingStore (
		new float[count](), count * sizeof (float),
		[] (void* data, size_t, void*) { delete[] static_cast<float*> (data); }, nullptr
	    );
	}
    }

    const v8::Local<v8::Object> result = v8::Object::New (isolate);
    static constexpr const char* sections[] = { "left", "right", "average" };

    for (int section = 0; section < 3; section++) {
	const auto buffer = v8::ArrayBuffer::New (isolate, this->m_audioBuffers[first + section]);

	JS::set (context, result, sections[section], v8::Float32Array::New (buffer, 0, resolution));
    }

    return result;
}

v8::Local<v8::Value> EngineObject::addTimer (v8::Local<v8::Function> callback, float seconds, bool interval) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto* owner = this->m_engine.getRunningModule ();

    // timers belong to a script, without one running WE starts none
    if (owner == nullptr) {
	return v8::Undefined (isolate);
    }

    const uint64_t id = ++this->m_nextTimerId;
    const v8::Local<v8::Array> stopData = JS::data (isolate, { v8::Number::New (isolate, static_cast<double> (id)) });

    this->m_timers.push_back (
	{ .id = id,
	  .owner = owner->key,
	  .ownerOrder = owner->order,
	  .remaining = seconds,
	  .duration = seconds,
	  .interval = interval,
	  .callback = v8::Global<v8::Function> (isolate, callback),
	  .stopData = v8::Global<v8::Array> (isolate, stopData) }
    );

    return JS::function (this->m_engine.getContext (), engine_clear_timeout, stopData, 0);
}

// WE disarms the function and then removes the first timer of the script that started this one, not
// necessarily this one (a script stopping its second timer stops its first), which is kept as is
bool EngineObject::stopTimer (v8::Local<v8::Array> data) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();
    const auto value = JS::get (context, data, 0u);

    if (!value->IsNumber ()) {
	return false;
    }

    data->Set (context, 0, v8::Undefined (isolate)).Check ();

    const auto id = static_cast<uint64_t> (value.As<v8::Number> ()->Value ());
    const auto timer = std::ranges::find (this->m_timers, id, &Timer::id);

    if (timer == this->m_timers.end ()) {
	return false;
    }

    const auto first = std::ranges::find (this->m_timers, timer->owner, &Timer::owner);
    this->m_timers.erase (first);

    return true;
}

void EngineObject::tick () {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();

    // WE copies [left | right | average] into the registered buffers before any
    // callback runs, so what scripts write there lasts until the next frame
    if (this->m_audioBuffers[0] != nullptr) {
	const auto& recorder = this->m_scene.getAudioContext ().getDriver ().getRecorder ();
	const float* sources[] = { recorder.audio16, recorder.audio32, recorder.audio64 };

	for (int index = 0; index < 9; index++) {
	    const int bands = 16 << (index / 3);

	    std::copy_n (
		sources[index / 3] + (index % 3) * bands, bands,
		static_cast<float*> (this->m_audioBuffers[index]->Data ())
	    );
	}
    }

    // script by script, each one's timers in the order they were started; timers started by a callback wait for the
    // next frame. Only ids are kept, callbacks stop and start timers
    const float frameTime = this->getScene ().getDeltaTime ();
    std::vector<size_t> order (this->m_timers.size ());
    std::iota (order.begin (), order.end (), 0);
    std::ranges::stable_sort (order, {}, [this] (size_t index) { return this->m_timers[index].ownerOrder; });

    std::vector<uint64_t> ids;
    ids.reserve (order.size ());
    for (const auto index : order) {
	ids.push_back (this->m_timers[index].id);
    }

    for (const auto id : ids) {
	auto timer = std::ranges::find (this->m_timers, id, &Timer::id);

	if (timer == this->m_timers.end ()) {
	    continue;
	}

	timer->remaining -= frameTime;

	if (timer->remaining > 0.0f) {
	    continue;
	}

	const v8::HandleScope handleScope (isolate);
	const v8::TryCatch tryCatch (isolate);
	const bool interval = timer->interval;
	// the callback may start timers, which can move this one
	const std::string owner = timer->owner;

	const bool failed = this->m_engine.callAsModule (owner, timer->callback.Get (isolate)).IsEmpty ();

	if (failed) {
	    logJSException (isolate, tryCatch, interval ? "setInterval" : "setTimeout");
	}

	// the callback may have stopped it
	timer = std::ranges::find (this->m_timers, id, &Timer::id);

	if (timer == this->m_timers.end ()) {
	    continue;
	}

	// a callback that ran away is over, it would only do it again
	if (interval && !(failed && this->m_engine.lastCallStopped ())) {
	    timer->remaining = timer->duration;
	} else {
	    // a finished timeout's stop function does nothing from then on
	    timer->stopData.Get (isolate)->Set (context, 0, v8::Undefined (isolate)).Check ();
	    this->m_timers.erase (timer);
	}
    }

    this->tickAnimations (this->getScene ().getDeltaTime ());
}

namespace {
bool runningScript (ScriptEngine& engine) {
    return engine.getRunningModule () != nullptr && !engine.isEvaluatingModuleBody ();
}

// WE 2.9.72 (`sub_1813644B0`): a finite number, or an instance of Vec2, Vec3 or Vec4 with finite number components; the
// error message otherwise
const char* readAnimationValue (
    v8::Local<v8::Context> context, v8::Local<v8::Value> value, std::array<double, 4>& out, int& components
) {
    static constexpr const char* names[] = { "x", "y", "z", "w" };

    components = 0;

    if (value->IsNumber ()) {
	out[0] = value.As<v8::Number> ()->Value ();
	components = 1;
	return std::isfinite (out[0]) ? nullptr : "Animation values must be finite.";
    }

    // instanceof VecN: baseclasses.js publishes VecN.prototype as globalThis._VecN, the classes themselves are no
    // globals
    for (int count = 2; count <= 4 && components == 0 && value->IsObject (); count++) {
	const auto prototype = JS::get (context, context->Global (), "_Vec" + std::to_string (count));
	v8::Local<v8::Value> link = value.As<v8::Object> ()->GetPrototype ();

	for (int depth = 0; depth < 64 && prototype->IsObject () && link->IsObject (); depth++) {
	    if (link->StrictEquals (prototype)) {
		components = count;
		break;
	    }

	    link = link.As<v8::Object> ()->GetPrototype ();
	}
    }

    if (components == 0) {
	return "Animation values must be numbers or Vec2, Vec3 or Vec4 objects.";
    }

    for (int index = 0; index < components; index++) {
	const auto component = JS::get (context, value, names[index]);

	if (!component->IsNumber () || !std::isfinite (component.As<v8::Number> ()->Value ())) {
	    return "Animation vector components must be finite numbers.";
	}

	out[index] = component.As<v8::Number> ()->Value ();
    }

    return nullptr;
}

// the first of the three option names present; nothing when none is, a negative or non finite value is refused
std::optional<double> readSeconds (
    v8::Local<v8::Context> context, v8::Local<v8::Value> options, const std::array<const char*, 3>& names, bool& bad
) {
    for (int index = 0; index < 3; index++) {
	const auto value = JS::get (context, options, names[index]);

	if (value->IsUndefined ()) {
	    continue;
	}

	const double number = value->IsNumber () ? value.As<v8::Number> ()->Value () : -1.0;

	if (!std::isfinite (number) || number < 0.0) {
	    bad = true;
	    return std::nullopt;
	}

	return index == 1 ? number : number / 1000.0;
    }

    return std::nullopt;
}

double ease (int easing, double t) {
    switch (easing) {
	case 1:
	    return t * t;
	case 2:
	    return (2.0 - t) * t;
	case 3:
	    return t >= 0.5 ? 1.0 - (1.0 - t + 1.0 - t) * (1.0 - t) : (t + t) * t;
	default:
	    return t;
    }
}

void animation_stop (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& engine = ScriptEngine::from (info.GetIsolate ());

    if (!runningScript (engine)) {
	JS::throwTypeError (
	    info.GetIsolate (), "Animations can only be cancelled from a running script event or callback."
	);
	return;
    }

    const auto id = JS::get (engine.getContext (), info.Data (), 0u);

    info.GetReturnValue ().Set (
	id->IsNumber ()
	&& engine.getEngineObject ().cancelAnimation (static_cast<uint64_t> (id.As<v8::Number> ()->Value ()))
    );
}

void animation_then (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& engine = ScriptEngine::from (info.GetIsolate ());

    if (!runningScript (engine)) {
	JS::throwTypeError (
	    info.GetIsolate (),
	    "Animation completion callbacks must be registered from a running script event or callback."
	);
	return;
    }

    if (info.Length () != 1 || !info[0]->IsFunction ()) {
	JS::throwTypeError (info.GetIsolate (), "Animation then requires one callback function.");
	return;
    }

    const auto context = engine.getContext ();
    const auto id = JS::get (context, info.Data (), 0u);

    if (id->IsNumber ()) {
	engine.getEngineObject ().addAnimationCallback (
	    static_cast<uint64_t> (id.As<v8::Number> ()->Value ()), info[0].As<v8::Function> ()
	);
    }

    info.GetReturnValue ().Set (JS::get (context, info.Data (), 1u));
}

void engine_animate (const v8::FunctionCallbackInfo<v8::Value>& info) { engineOf (info).animate (info); }

// a data property marked read only, or a read only accessor of the API (getter with JS::readOnlyMark setter), found on
// the object or its prototypes; WE asks V8 for the property's attributes the same way
bool writable (v8::Local<v8::Context> context, v8::Local<v8::Object> target, v8::Local<v8::Name> name) {
    auto* isolate = context->GetIsolate ();
    v8::Local<v8::Value> at = target;

    for (int depth = 0; depth < 64 && at->IsObject (); depth++) {
	v8::Local<v8::Value> found;

	if (at.As<v8::Object> ()->GetOwnPropertyDescriptor (context, name).ToLocal (&found) && found->IsObject ()) {
	    const auto setter = JS::get (context, found, "set");

	    if (JS::get (context, found, "writable")->IsFalse ()) {
		return false;
	    }

	    return !setter->IsFunction ()
		|| !setter.As<v8::Function> ()->HasPrivate (context, JS::readOnlyMark (isolate)).FromMaybe (false);
	}

	at = at.As<v8::Object> ()->GetPrototype ();
    }

    return true;
}
}

void EngineObject::animate (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto* isolate = info.GetIsolate ();
    const auto context = this->m_engine.getContext ();
    const auto* owner = this->m_engine.getRunningModule ();

    if (!runningScript (this->m_engine) || owner == nullptr) {
	JS::throwTypeError (isolate, "engine.animate must be called from a running script event or callback.");
	return;
    }

    if ((info.Length () != 4 && info.Length () != 5) || !info[info.Length () - 1]->IsObject ()) {
	JS::throwTypeError (
	    isolate,
	    "engine.animate requires a target and property, or getter and setter, followed by [from,] to and options."
	);
	return;
    }

    Animation animation { .id = ++this->m_nextAnimationId, .owner = owner->key };
    const bool accessors = info[0]->IsFunction () && info[1]->IsFunction ();

    if (accessors) {
	animation.getter.Reset (isolate, info[0].As<v8::Function> ());
	animation.setter.Reset (isolate, info[1].As<v8::Function> ());
    } else if (info[0]->IsObject () && (info[1]->IsString () || info[1]->IsNumber ())) {
	const auto target = info[0].As<v8::Object> ();

	// an API object (layer, effect, material, sound, particle instance ...) animates only its own writable number
	// and vector properties; a plain object needs no such property yet, but a read only one is refused (2.9.72
	// engine.animate, probes/api_cases.py animate29, effects_animate29d, spmethods_animate29e)
	const std::string name = JS::toString (isolate, info[1]);

	if (const auto own = this->m_engine.getAdapters ().object->animationTarget (target, name)) {
	    std::array<double, 4> current {};
	    int components = 0;
	    const auto value
		= *own ? target->Get (context, info[1]).FromMaybe (v8::Local<v8::Value> ()) : v8::Local<v8::Value> ();

	    if (value.IsEmpty () || readAnimationValue (context, value, current, components) != nullptr) {
		JS::throwTypeError (isolate, "The animation target must be a writable property.");
		return;
	    }
	} else if (info[1]->IsName () && !writable (context, target, info[1].As<v8::Name> ())) {
	    JS::throwTypeError (isolate, "The animation property is not writable.");
	    return;
	}

	animation.target.Reset (isolate, target);
	animation.property.Reset (isolate, info[1]);
    } else {
	JS::throwTypeError (
	    isolate, "engine.animate requires an object and property name, or getter and setter functions."
	);
	return;
    }

    animation.hasFrom = info.Length () == 5;
    animation.writesStart = animation.hasFrom;

    const auto options = info[info.Length () - 1];

    bool bad = false;
    const auto duration = readSeconds (context, options, { "milliseconds", "seconds", "duration" }, bad);

    if (bad || !duration.has_value ()) {
	JS::throwTypeError (
	    isolate,
	    bad ? "Animation duration must be a finite, nonnegative number."
		: "Animation options require milliseconds, seconds or duration."
	);
	return;
    }

    animation.duration = *duration;
    animation.delay
	= readSeconds (context, options, { "delaymilliseconds", "delayseconds", "delay" }, bad).value_or (0.0);

    if (bad) {
	JS::throwTypeError (isolate, "Animation delay must be a finite, nonnegative number.");
	return;
    }

    for (const auto& [key, slot] :
	 { std::pair<const char*, v8::Global<v8::Function>*> { "onComplete", &animation.onComplete },
	   { "onCancelled", &animation.onCancelled } }) {
	const auto callback = JS::get (context, options, key);

	if (callback->IsUndefined ()) {
	    continue;
	}

	if (!callback->IsFunction ()) {
	    JS::throwTypeError (isolate, "Animation callbacks must be functions.");
	    return;
	}

	slot->Reset (isolate, callback.As<v8::Function> ());
    }

    if (const auto easing = JS::get (context, options, "easing"); !easing->IsUndefined ()) {
	static constexpr const char* easings[] = { "linear", "easeIn", "easeOut", "easeInOut" };
	const std::string name = easing->IsString () ? *v8::String::Utf8Value (isolate, easing) : "";
	const auto found = std::ranges::find (easings, name);

	if (found == std::end (easings)) {
	    JS::throwTypeError (isolate, "Animation easing must be linear, easeIn, easeOut or easeInOut.");
	    return;
	}

	animation.easing = static_cast<int> (found - std::begin (easings));
    }

    // after the options: the end value, then the start one (given, or without a delay the property's value now)
    int components = 0;

    if (const char* error = readAnimationValue (context, info[info.Length () - 2], animation.to, components)) {
	JS::throwTypeError (isolate, error);
	return;
    }

    animation.components = components;

    if (animation.hasFrom || animation.delay <= 0.0) {
	v8::Local<v8::Value> from = info[2];

	if (!animation.hasFrom && !this->currentAnimationValue (animation, from)) {
	    return;
	}

	if (const char* error = readAnimationValue (context, from, animation.from, components)) {
	    JS::throwTypeError (isolate, error);
	    return;
	}

	if (components != animation.components) {
	    JS::throwTypeError (isolate, "Animation endpoints must have the same numeric or vector type.");
	    return;
	}

	animation.hasFrom = true;
    }

    for (const auto& running : this->m_animations) {
	const bool same = accessors
	    ? running.setter.Get (isolate) == animation.setter.Get (isolate)
	    : !running.target.IsEmpty () && running.target.Get (isolate)->StrictEquals (animation.target.Get (isolate))
		&& running.property.Get (isolate)->StrictEquals (animation.property.Get (isolate));

	if (same) {
	    this->finishAnimation (running.id, false);
	    break;
	}
    }

    const uint64_t id = animation.id;
    const auto data = v8::Array::New (isolate, 2);

    data->Set (context, 0, v8::Number::New (isolate, static_cast<double> (id))).Check ();

    const auto stop = JS::function (context, animation_stop, data, 0);

    data->Set (context, 1, stop).Check ();
    JS::set (context, stop, "then", JS::function (context, animation_then, data, 1));

    this->m_animations.push_back (std::move (animation));

    if (this->m_animations.back ().delay <= 0.0 && info.Length () == 5) {
	[[maybe_unused]] const bool applied = this->applyAnimation (id, 0.0);
    }

    info.GetReturnValue ().Set (stop);
}

bool EngineObject::currentAnimationValue (const Animation& animation, v8::Local<v8::Value>& value) const {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();

    return animation.getter.IsEmpty ()
	? animation.target.Get (isolate)->Get (context, animation.property.Get (isolate)).ToLocal (&value)
	: animation.getter.Get (isolate)->Call (context, v8::Undefined (isolate), 0, nullptr).ToLocal (&value);
}

// WE (`sub_1813675E0`) makes the script that started it the running one, for the getter and setter's thisLayer
bool EngineObject::applyAnimation (uint64_t id, double progress) {
    const auto found = std::ranges::find (this->m_animations, id, &Animation::id);

    if (found == this->m_animations.end ()) {
	return false;
    }

    const std::string owner = found->owner;

    return this->m_engine.runAsModule (owner, "engine.animate", [this, id, progress] {
	return this->writeAnimation (id, progress);
    });
}

bool EngineObject::writeAnimation (uint64_t id, double progress) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();
    const v8::TryCatch tryCatch (isolate);
    auto found = std::ranges::find (this->m_animations, id, &Animation::id);

    if (found == this->m_animations.end ()) {
	return false;
    }

    if (!std::exchange (found->started, true) && !found->hasFrom) {
	v8::Local<v8::Value> current;
	std::array<double, 4> from {};
	int components = 0;
	const bool read = this->currentAnimationValue (*found, current)
	    && readAnimationValue (context, current, from, components) == nullptr;

	// the script's getters may have started or stopped animations
	found = std::ranges::find (this->m_animations, id, &Animation::id);

	if (found == this->m_animations.end ()) {
	    return false;
	}

	if (!read || components != found->components) {
	    sLog.error ("engine.animate: Animation endpoints must match the target property's numeric or vector type.");
	    return false;
	}

	found->from = from;
	found->hasFrom = true;
    }

    const Animation& animation = *found;
    std::array<double, 4> value {};

    for (int index = 0; index < animation.components; index++) {
	value[index] = progress <= 0.0 ? animation.from[index]
	    : progress < 1.0           ? animation.to[index] * progress + (1.0 - progress) * animation.from[index]
				       : animation.to[index];
    }

    // everything below can run script code, which may change the list
    const auto target = animation.target.Get (isolate);
    const auto property = animation.property.Get (isolate);
    const auto setter = animation.setter.Get (isolate);
    v8::Local<v8::Value> result;
    const auto& adapters = this->m_engine.getAdapters ();

    switch (animation.components) {
	case 1:
	    result = v8::Number::New (isolate, value[0]);
	    break;
	case 2:
	    result = adapters.vec2->create (glm::vec2 (value[0], value[1]));
	    break;
	case 3:
	    result = adapters.vec3->create (glm::vec3 (value[0], value[1], value[2]));
	    break;
	default:
	    result = adapters.vec4->create (glm::vec4 (value[0], value[1], value[2], value[3]));
	    break;
    }

    // WE 2.9 writes through Reflect.set and cancels the animation when it answers false (a getter without a setter, a
    // proxy refusing the write), where a plain set would pass silently
    bool written = false;

    if (setter.IsEmpty ()) {
	v8::Local<v8::Value> reflect;
	v8::Local<v8::Value> set;
	v8::Local<v8::Value> answer;
	v8::Local<v8::Value> arguments[] = { target, property, result };

	written = context->Global ()->Get (context, JS::string (isolate, "Reflect")).ToLocal (&reflect)
	    && reflect->IsObject ()
	    && reflect.As<v8::Object> ()->Get (context, JS::string (isolate, "set")).ToLocal (&set)
	    && set->IsFunction () && set.As<v8::Function> ()->Call (context, reflect, 3, arguments).ToLocal (&answer)
	    && answer->BooleanValue (isolate);
    } else {
	written = !setter->Call (context, v8::Undefined (isolate), 1, &result).IsEmpty ();
    }

    if (!written && tryCatch.HasCaught () && !tryCatch.HasTerminated ()) {
	logJSException (isolate, tryCatch, "engine.animate");
    }

    return written;
}

bool EngineObject::finishAnimation (uint64_t id, bool completed) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto found = std::ranges::find (this->m_animations, id, &Animation::id);

    if (found == this->m_animations.end ()) {
	return false;
    }

    Animation animation = std::move (*found);

    this->m_animations.erase (found);

    const auto queue = [this, isolate, &animation] (const v8::Global<v8::Function>& callback) {
	this->m_finishedCallbacks.emplace_back (
	    animation.owner, v8::Global<v8::Function> (isolate, callback.Get (isolate))
	);
    };

    if (completed) {
	if (!animation.onComplete.IsEmpty ()) {
	    queue (animation.onComplete);
	}

	for (const auto& callback : animation.completions) {
	    queue (callback);
	}
    } else if (!animation.onCancelled.IsEmpty ()) {
	queue (animation.onCancelled);
    }

    return true;
}

void EngineObject::runFinishedCallbacks () {
    auto* isolate = this->m_engine.getIsolate ();
    const auto callbacks = std::exchange (this->m_finishedCallbacks, {});

    for (const auto& [owner, callback] : callbacks) {
	// the callback before may have ended it
	if (this->m_engine.isDropped (owner)) {
	    continue;
	}

	const v8::TryCatch tryCatch (isolate);

	if (this->m_engine.callAsModule (owner, callback.Get (isolate)).IsEmpty ()) {
	    logJSException (isolate, tryCatch, "engine.animate");
	}
    }
}

bool EngineObject::cancelAnimation (uint64_t id) { return this->finishAnimation (id, false); }

void EngineObject::addAnimationCallback (uint64_t id, v8::Local<v8::Function> callback) {
    const auto found = std::ranges::find (this->m_animations, id, &Animation::id);

    if (found != this->m_animations.end ()) {
	found->completions.emplace_back (this->m_engine.getIsolate (), callback);
    }
}

void EngineObject::dropScript (const std::string& key) {
    std::erase_if (this->m_timers, [&key] (const Timer& timer) { return timer.owner == key; });
    std::erase_if (this->m_animations, [&key] (const Animation& animation) { return animation.owner == key; });
    std::erase_if (this->m_finishedCallbacks, [&key] (const auto& finished) { return finished.first == key; });
}

void EngineObject::dropTarget (const ScriptableObject& object) {
    auto* isolate = this->m_engine.getIsolate ();
    const v8::HandleScope handleScope (isolate);

    std::erase_if (this->m_animations, [&] (const Animation& animation) {
	return !animation.target.IsEmpty ()
	    && this->m_engine.getAdapters ().object->getObject (animation.target.Get (isolate)) == &object;
    });
}

std::vector<uint64_t> EngineObject::animationIds () const {
    std::vector<uint64_t> ids;

    ids.reserve (this->m_animations.size ());
    for (const auto& animation : this->m_animations) {
	ids.push_back (animation.id);
    }

    return ids;
}

void EngineObject::activateAnimations () {
    if (this->m_animations.empty () && this->m_finishedCallbacks.empty ()) {
	return;
    }

    const v8::HandleScope handleScope (this->m_engine.getIsolate ());

    for (const auto id : this->animationIds ()) {
	const auto animation = std::ranges::find (this->m_animations, id, &Animation::id);

	if (animation == this->m_animations.end ()) {
	    continue;
	}

	if (animation->pending) {
	    animation->pending = false;
	    animation->frame = this->m_animationFrame;
	}

	if (animation->writesStart && animation->delay <= 0.0 && animation->frame == this->m_animationFrame
	    && !this->applyAnimation (id, 0.0)) {
	    this->finishAnimation (id, false);
	}
    }

    this->runFinishedCallbacks ();
}

// one pass over the animations running at the start of the frame: a delay counts down first, then the time runs
// on to the duration; callbacks may start and stop animations, so only ids are kept
void EngineObject::tickAnimations (float frameTime) {
    this->m_animationFrame++;

    if ((this->m_animations.empty () && this->m_finishedCallbacks.empty ()) || !std::isfinite (frameTime)) {
	return;
    }

    const v8::HandleScope handleScope (this->m_engine.getIsolate ());

    for (const auto id : this->animationIds ()) {
	auto animation = std::ranges::find (this->m_animations, id, &Animation::id);

	if (animation == this->m_animations.end ()) {
	    continue;
	}

	if (animation->pending && (animation->writesStart || animation->duration > 0.0 || animation->delay > 0.0)) {
	    continue;
	}

	animation->frame = this->m_animationFrame;

	if (animation->delay > 0.0) {
	    if (frameTime <= 0.0f) {
		continue;
	    }

	    animation->delay = std::max (animation->delay - frameTime, 0.0);

	    if (animation->delay > 0.0) {
		continue;
	    }

	    const double progress = animation->hasFrom || animation->duration != 0.0 ? 0.0 : 1.0;

	    if (!this->applyAnimation (id, progress)) {
		this->finishAnimation (id, false);
	    } else if (progress >= 1.0) {
		this->finishAnimation (id, true);
	    }

	    continue;
	}

	animation->writesStart = false;

	if (animation->duration > 0.0 && !(frameTime > 0.0f)) {
	    continue;
	}

	animation->elapsed = std::min (std::max (0.0f, frameTime) + animation->elapsed, animation->duration);

	const double progress = animation->duration <= 0.0 ? 1.0 : animation->elapsed / animation->duration;

	if (!this->applyAnimation (id, ease (animation->easing, progress))) {
	    this->finishAnimation (id, false);
	    continue;
	}

	if (progress >= 1.0) {
	    this->finishAnimation (id, true);
	}
    }

    this->runFinishedCallbacks ();
}
