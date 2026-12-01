#include "InputObject.h"

#include "JS.h"
#include "ScriptEngine.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"

using namespace WallpaperEngine::Scripting;

namespace {
const WallpaperEngine::Render::Wallpapers::CScene& sceneOf (const v8::FunctionCallbackInfo<v8::Value>& info) {
    return ScriptEngine::from (info.GetIsolate ()).getScene ();
}

void get_cursor_world_position (const v8::FunctionCallbackInfo<v8::Value>& info) {
    if (JS::rejectInModuleBody (info, "cursorWorldPosition", "accessed")) {
	return;
    }

    const auto& scene = sceneOf (info);

    info.GetReturnValue ().Set (
	ScriptEngine::from (info.GetIsolate ()).getAdapters ().vec3->create (scene.getCursorWorldPosition ())
    );
}

void get_cursor_screen_position (const v8::FunctionCallbackInfo<v8::Value>& info) {
    if (JS::rejectInModuleBody (info, "cursorScreenPosition", "accessed")) {
	return;
    }

    const auto& scene = sceneOf (info);

    info.GetReturnValue ().Set (
	ScriptEngine::from (info.GetIsolate ()).getAdapters ().vec2->create (scene.getCursorPixelPosition ())
    );
}

void get_cursor_left_down (const v8::FunctionCallbackInfo<v8::Value>& info) {
    if (JS::rejectInModuleBody (info, "cursorLeftDown", "accessed")) {
	return;
    }

    ScriptEngine::from (info.GetIsolate ()).noteButtonStateRead ();
    info.GetReturnValue ().Set (sceneOf (info).isCursorLeftDown ());
}
}

InputObject::InputObject (ScriptEngine& engine, Render::Wallpapers::CScene& scene) :
    m_scene (scene), m_engine (engine) {
    auto* isolate = engine.getIsolate ();
    const auto context = engine.getContext ();
    const v8::Local<v8::Object> instance = v8::Object::New (isolate);
    const auto accessor = [&] (const char* name, v8::FunctionCallback getter) {
	JS::defineReadOnlyAccessor (context, instance, name, getter);
    };

    accessor ("cursorWorldPosition", get_cursor_world_position);
    accessor ("cursorScreenPosition", get_cursor_screen_position);
    accessor ("cursorLeftDown", get_cursor_left_down);

    this->m_instance.Reset (isolate, instance);
}

v8::Local<v8::Object> InputObject::getInstance () const { return this->m_instance.Get (this->m_engine.getIsolate ()); }
