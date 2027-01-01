#include "SceneObject.h"

#include "Adapters/ScriptableObjectAdapter.h"
#include "JS.h"
#include "SceneSettings.h"
#include "ScriptEngine.h"
#include "ScriptableObject.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>

using namespace WallpaperEngine::Scripting;
using JSON = WallpaperEngine::Data::JSON::JSON;

namespace {
SceneObject& sceneOf (const v8::FunctionCallbackInfo<v8::Value>& info) {
    return ScriptEngine::from (info.GetIsolate ()).getSceneObject ();
}

void scene_get_value (const v8::FunctionCallbackInfo<v8::Value>& info, int index) {
    auto& container = sceneOf (info);
    const auto& entry = SCENE_SETTINGS[index];
    const auto* setting = entry.get (container.getScene ().getScene ());

    if (setting == nullptr) {
	return;
    }

    switch (entry.kind) {
	case SceneSettingKind::Bool:
	    info.GetReturnValue ().Set (setting->value->getBool ());
	    return;
	case SceneSettingKind::Vec3:
	    info.GetReturnValue ().Set (container.getEngine ().getAdapters ().vec3->instantiate (*setting->value));
	    return;
	case SceneSettingKind::Int:
	    info.GetReturnValue ().Set (static_cast<double> (setting->value->getInt ()));
	    return;
	case SceneSettingKind::Float:
	    info.GetReturnValue ().Set (static_cast<double> (setting->value->getFloat ()));
	    return;
    }
}

void scene_set_value (const v8::FunctionCallbackInfo<v8::Value>& info, int index) {
    auto& container = sceneOf (info);
    const auto& entry = SCENE_SETTINGS[index];
    auto* setting = entry.get (container.getScene ().getScene ());

    if (info.Length () < 1 || entry.readOnly || setting == nullptr || setting->value == nullptr) {
	return;
    }

    // the same descriptors as a layer's: a boolean setting takes only a boolean, a number only a number (live probe
    // api_cases.py sceneset)
    container.getEngine ().assignPropertyJsValue (info[0], *setting->value, entry.name);
}

template <int index> void bindSceneSetting (SceneObject& scene, v8::Local<v8::Object> instance) {
    auto* isolate = scene.getEngine ().getIsolate ();
    const auto context = scene.getEngine ().getContext ();

    instance->SetAccessorProperty (
	JS::name (isolate, SCENE_SETTINGS[index].name), JS::function (context, JS::bind<scene_get_value, index>),
	JS::function (context, JS::bind<scene_set_value, index>, {}, 1)
    );
}

template <int... indices>
void bindSceneSettings (SceneObject& scene, v8::Local<v8::Object> instance, std::integer_sequence<int, indices...>) {
    (bindSceneSetting<indices> (scene, instance), ...);
}

// a sound that doesn't exist yet (init () runs mid-build) is a handle with only the playback calls, by id; data is [id,
// startsilent]
void sound_layer_call (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto& scene = sceneOf (info).getScene ();
    const auto context = info.GetIsolate ()->GetCurrentContext ();
    const int id = JS::dataAt (info, 0)->Int32Value (context).FromMaybe (0);
    const bool startsilent = JS::dataAt (info, 1)->IsTrue ();

    switch (call) {
	case 0:
	    scene.setSoundPlaying (id, true);
	    return;
	case 1:
	    scene.setSoundPlaying (id, false);
	    return;
	case 3:
	    scene.pauseSound (id);
	    return;
	default:
	    info.GetReturnValue ().Set (scene.isSoundPlaying (id, startsilent));
	    return;
    }
}

v8::Local<v8::Value> instantiate_sound_layer (ScriptEngine& engine, const Sound& sound) {
    auto* isolate = engine.getIsolate ();
    const auto context = engine.getContext ();
    const v8::Local<v8::Object> handle = v8::Object::New (isolate);
    const auto data = JS::data (
	isolate,
	{ v8::Integer::New (isolate, sound.id), v8::Boolean::New (isolate, sound.startsilent->value->getBool ()) }
    );

    JS::set (context, handle, "play", JS::function (context, JS::bind<sound_layer_call, 0>, data));
    JS::set (context, handle, "stop", JS::function (context, JS::bind<sound_layer_call, 1>, data));
    JS::set (context, handle, "pause", JS::function (context, JS::bind<sound_layer_call, 3>, data));
    JS::set (context, handle, "isPlaying", JS::function (context, JS::bind<sound_layer_call, 2>, data));

    return handle;
}

v8::Local<v8::Value> instantiate_layer (ScriptEngine& engine, WallpaperEngine::Render::CObject* object) {
    if (object == nullptr || !object->is<ScriptableObject> ()) {
	return v8::Undefined (engine.getIsolate ());
    }

    return engine.getAdapters ().object->instantiate (*object->as<ScriptableObject> ());
}

// WE takes the text as C's strtol (base 10) does: leading blanks, a sign and the digits it
// finds, the rest is ignored. The id is a 64 bit number there, so one that does not fit in 32 bits matches nothing
WallpaperEngine::Render::CObject* layer_by_id_text (SceneObject& container, const std::string& text) {
    const long long id = std::strtoll (text.c_str (), nullptr, 10);

    if (id < std::numeric_limits<int>::min () || id > std::numeric_limits<int>::max ()) {
	return nullptr;
    }

    auto* object = container.getScene ().getLayerById (static_cast<int> (id));

    return object != nullptr && object->is<ScriptableObject> () && !container.getScene ().isPendingDestroy (*object)
	? object
	: nullptr;
}

void return_layer (const v8::FunctionCallbackInfo<v8::Value>& info, WallpaperEngine::Render::CObject* object) {
    if (object != nullptr) {
	info.GetReturnValue ().Set (instantiate_layer (sceneOf (info).getEngine (), object));
    } else {
	info.GetReturnValue ().SetNull ();
    }
}

WallpaperEngine::Render::CObject*
layer_by_name (const WallpaperEngine::Render::Wallpapers::CScene& scene, const std::string& name) {
    for (auto* object : scene.getObjectsByRenderOrder ()) {
	if (object->getName () == name && object->is<ScriptableObject> () && !scene.isPendingDestroy (*object)) {
	    return object;
	}
    }

    return nullptr;
}

// a sound of the file that is not in the render order: the scene is still being built, or it could not be made
const Sound* unplaced_sound (const WallpaperEngine::Render::Wallpapers::CScene& scene, const std::string& name) {
    for (const auto& data : scene.getScene ().objects) {
	if (data->name != name || !data->is<Sound> () || scene.isDestroyed (data->id)) {
	    continue;
	}

	if (const auto* sound = scene.getObject (data->id); sound == nullptr || !scene.isPendingDestroy (*sound)) {
	    return data->as<Sound> ();
	}
    }

    return nullptr;
}

// what getLayer, getLayerIndex and sortLayer accept for a layer: a layer object, a number (render order
// index, cut to 32 bits) or a string (a name, else an id)
WallpaperEngine::Render::CObject* layer_from_argument (SceneObject& container, v8::Local<v8::Value> value) {
    auto& engine = container.getEngine ();
    const auto& scene = container.getScene ();

    if (value->IsNumber ()) {
	const int index = value->Int32Value (engine.getContext ()).FromMaybe (0);

	return scene.getLayerAt (static_cast<uint32_t> (index));
    }

    if (value->IsString ()) {
	const std::string name = JS::toString (engine.getIsolate (), value);
	auto* named = layer_by_name (scene, name);

	return named != nullptr ? named : layer_by_id_text (container, name);
    }

    return engine.getAdapters ().object->getObject (value);
}

// real WE: a number is a render-order index, a string is a name and falls back to an id,
// a layer is handed back as is, anything else is undefined
void get_layer (const v8::FunctionCallbackInfo<v8::Value>& info) {
    if (info.Length () < 1) {
	return;
    }

    info.GetReturnValue ().SetNull ();

    auto& container = sceneOf (info);
    auto& engine = container.getEngine ();
    const auto layer = info[0];

    if (layer->IsString ()) {
	auto& scene = container.getScene ();
	const std::string name = JS::toString (info.GetIsolate (), layer);

	if (const auto* data = layer_by_name (scene, name) == nullptr ? unplaced_sound (scene, name) : nullptr) {
	    auto* sound = scene.getObject (data->id);

	    info.GetReturnValue ().Set (
		sound != nullptr ? instantiate_layer (engine, sound) : instantiate_sound_layer (engine, *data)
	    );
	    return;
	}
    }

    if (layer->IsNumber () || layer->IsString ()) {
	return_layer (info, layer_from_argument (container, layer));
	return;
    }

    if (engine.getAdapters ().object->getObject (layer) != nullptr) {
	info.GetReturnValue ().Set (layer);
    }
}

// only a string works (a number, an array or a String object gives null), read like strtol, no name
// lookup.
void get_layer_by_id_call (const v8::FunctionCallbackInfo<v8::Value>& info) {
    if (info.Length () < 1) {
	return;
    }

    info.GetReturnValue ().SetNull ();

    if (!info[0]->IsString ()) {
	return;
    }

    auto& container = sceneOf (info);

    return_layer (info, layer_by_id_text (container, JS::toString (info.GetIsolate (), info[0])));
}

void get_layer_count (const v8::FunctionCallbackInfo<v8::Value>& info) {
    // pending ones are already off the count
    const auto& scene = sceneOf (info).getScene ();
    info.GetReturnValue ().Set (
	static_cast<int32_t> (scene.getObjectsByRenderOrder ().size () - scene.getPendingDestroyCount ())
    );
}

void enumerate_layers (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& container = sceneOf (info);
    const auto context = info.GetIsolate ()->GetCurrentContext ();
    const v8::Local<v8::Array> result = v8::Array::New (info.GetIsolate ());
    uint32_t count = 0;

    for (auto* object : container.getScene ().getLayers ()) {
	// a layer queued for destruction is already gone for the list
	if (object->is<ScriptableObject> () && !container.getScene ().isPendingDestroy (*object)) {
	    result->Set (context, count++, instantiate_layer (container.getEngine (), object)).Check ();
	}
    }

    info.GetReturnValue ().Set (result);
}

void get_layer_index (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& container = sceneOf (info);
    auto* layer = info.Length () >= 1 ? layer_from_argument (container, info[0]) : nullptr;

    info.GetReturnValue ().Set (layer == nullptr ? -1 : container.getScene ().getObjectIndex (layer));
}

// WE turns a configuration object into scene.json object form with _Internal.stringifyConfig from baseclasses.js
std::optional<JSON> stringify_layer_config (v8::Isolate* isolate, v8::Local<v8::Value> config) {
    const auto context = isolate->GetCurrentContext ();
    const v8::TryCatch tryCatch (isolate);
    const auto internal = JS::get (context, context->Global (), "_Internal");
    const auto stringify = JS::get (context, internal, "stringifyConfig");
    v8::Local<v8::Value> result;

    if (!stringify->IsFunction ()
	|| !stringify.As<v8::Function> ()->Call (context, internal, 1, &config).ToLocal (&result)
	|| !result->IsString ()) {
	return std::nullopt;
    }

    JSON parsed = JSON::parse (JS::toString (isolate, result), nullptr, false);

    if (!parsed.is_object ()) {
	return std::nullopt;
    }

    return parsed;
}

// IModelData, scenescript64 2.8.42: config parsing, createModelData,
// applyData / replaceData, destroyModelData. Every error is a SyntaxError
namespace ModelDataScript {
    using namespace WallpaperEngine::Render;

    template <typename T> bool readTypedArray (v8::Local<v8::Value> value, bool matches, std::vector<T>& out) {
	if (!matches) {
	    return false;
	}

	const auto view = value.As<v8::ArrayBufferView> ();
	out.resize (view->ByteLength () / sizeof (T));

	if (!out.empty ()) {
	    view->CopyContents (out.data (), out.size () * sizeof (T));
	}

	return true;
    }

    bool parseShape (v8::Isolate* isolate, v8::Local<v8::Value> value, bool create, ModelData::ShapeConfig& shape) {
	static const std::map<std::string, uint32_t> formats = {
	    { "position", ModelData::FORMAT_POSITION },
	    { "normal", ModelData::FORMAT_NORMAL },
	    { "tangentSigned", ModelData::FORMAT_TANGENT_SIGNED },
	    { "uv", ModelData::FORMAT_UV },
	    { "uvVec4", ModelData::FORMAT_UV_VEC4 },
	    { "color", ModelData::FORMAT_COLOR },
	};

	const auto context = isolate->GetCurrentContext ();

	if (!value->IsObject ()) {
	    shape.deleteShape = value->IsNull ();
	    return true;
	}

	const auto vertexBuffer = JS::get (context, value, "vertexBuffer");
	shape.hasVertices = readTypedArray (vertexBuffer, vertexBuffer->IsFloat32Array (), shape.vertices);

	if (!shape.hasVertices && create) {
	    JS::throwSyntaxError (isolate, "Vertex buffer missing.");
	    return false;
	}

	const auto indexBuffer = JS::get (context, value, "indexBuffer");

	if (readTypedArray (indexBuffer, indexBuffer->IsUint16Array (), shape.indices16)) {
	    shape.hasIndices16 = true;
	} else if (readTypedArray (indexBuffer, indexBuffer->IsUint32Array (), shape.indices32)) {
	    shape.hasIndices32 = true;
	} else {
	    shape.deleteIndices = indexBuffer->IsNull ();
	}

	if (const auto vertexFormat = JS::get (context, value, "vertexFormat"); vertexFormat->IsArray ()) {
	    const auto array = vertexFormat.As<v8::Array> ();
	    uint32_t last = 0;

	    // WE 2.9 (scenescript64 2.9.72 `sub_181359140`): the known names in rising order, UV and UV_VEC4 not both
	    for (uint32_t i = 0; i < array->Length (); i++) {
		const auto entry = JS::get (context, array, i);

		if (!entry->IsString ()) {
		    break;
		}

		if (const auto format = formats.find (JS::toString (isolate, entry)); format != formats.end ()) {
		    if (format->second <= last) {
			JS::throwSyntaxError (isolate, "Vertex format in incorrect order.");
			return false;
		    }

		    shape.format |= format->second;
		    last = format->second;
		}
	    }

	    if ((shape.format & 0x28) == 0x28) {
		JS::throwSyntaxError (isolate, "Choose either UV or UV_VEC4.");
		return false;
	    }
	}

	if (create && shape.format == 0) {
	    JS::throwSyntaxError (isolate, "Vertex format missing.");
	    return false;
	}

	if (const auto material = JS::get (context, value, "material"); material->IsString ()) {
	    shape.material = JS::toString (isolate, material).substr (0, 255);
	} else if (create) {
	    JS::throwSyntaxError (isolate, "Material missing.");
	    return false;
	}

	for (const auto& [name, target] :
	     { std::pair<const char*, bool*> { "isVertexBufferDynamic", &shape.vertexDynamic },
	       std::pair<const char*, bool*> { "isIndexBufferDynamic", &shape.indexDynamic } }) {
	    if (const auto flag = JS::get (context, value, name); flag->IsBoolean ()) {
		*target = flag->IsTrue ();
	    }
	}

	return true;
    }

    std::optional<glm::vec3> readVec3 (v8::Isolate* isolate, v8::Local<v8::Value> object, const char* name) {
	const auto context = isolate->GetCurrentContext ();
	const auto value = JS::get (context, object, name);

	if (!value->IsObject ()) {
	    return std::nullopt;
	}

	glm::vec3 vector (0.0f);

	for (int axis = 0; axis < 3; axis++) {
	    vector[axis] = static_cast<float> (
		JS::toNumber (context, JS::get (context, value, std::array { "x", "y", "z" }[axis]))
	    );
	}

	return vector;
    }

    bool parseConfig (v8::Isolate* isolate, v8::Local<v8::Value> value, bool create, ModelData::Config& config) {
	const auto context = isolate->GetCurrentContext ();
	const auto shapes = JS::get (context, value, "shapes");
	bool ok = true;

	if (shapes->IsArray ()) {
	    const auto array = shapes.As<v8::Array> ();

	    for (uint32_t i = 0; i < array->Length () && ok; i++) {
		ok = parseShape (isolate, JS::get (context, array, i), create, config.shapes.emplace_back ());
	    }
	} else {
	    ok = parseShape (isolate, value, create, config.shapes.emplace_back ());
	}

	if (!ok) {
	    return false;
	}

	// WE 2.9 reads it for createModelData only
	if (const auto retain = JS::get (context, value, "retainTriangleData"); create && retain->IsBoolean ()) {
	    config.retainTriangleData = retain->IsTrue ();
	}

	const auto boundsMin = readVec3 (isolate, value, "boundingBoxMins");
	const auto boundsMax = readVec3 (isolate, value, "boundingBoxMaxs");

	if (boundsMin.has_value () && boundsMax.has_value ()) {
	    config.boundsMin = boundsMin;
	    config.boundsMax = boundsMax;
	}

	if (config.shapes.empty ()) {
	    JS::throwSyntaxError (isolate, "Shapes missing.");
	    return false;
	}

	return true;
    }

    void throwError (v8::Isolate* isolate, ModelData::Error error) {
	JS::throwSyntaxError (isolate, ModelData::errorMessage (error));
    }

    void applyOrReplace (const v8::FunctionCallbackInfo<v8::Value>& info, int replace) {
	auto* isolate = info.GetIsolate ();
	auto& container = sceneOf (info);
	const auto token = container.modelDataToken (info.This ());

	if (!token.has_value () || info.Length () < 1) {
	    return;
	}

	if (replace != 0 && container.getEngine ().isRunningUpdate ()) {
	    JS::throwSyntaxError (isolate, "IModelData.replaceData cannot be called in update.");
	    return;
	}

	ModelData::Config config;

	if (!parseConfig (isolate, info[0], false, config)) {
	    return;
	}

	ModelData::Error error = ModelData::Error::None;
	container.getScene ().applyModelData (*token, config, replace != 0, error);

	if (error != ModelData::Error::None) {
	    throwError (isolate, error);
	}
    }
}

// a string is a name (the first layer with it), falling back to strtol as an id, a
// number is an index, a layer object is itself
WallpaperEngine::Render::CObject* resolve_layer_object_any (SceneObject& container, v8::Local<v8::Value> value) {
    auto* isolate = container.getEngine ().getIsolate ();
    const auto& layers = container.getScene ().getObjectsByRenderOrder ();

    if (value->IsString ()) {
	const std::string text = JS::toString (isolate, value);

	for (auto* layer : layers) {
	    if (layer->getName () == text && !container.getScene ().isPendingDestroy (*layer)) {
		return layer;
	    }
	}

	return container.getScene ().getLayerById (std::strtol (text.c_str (), nullptr, 10));
    }

    if (value->IsNumber ()) {
	const int32_t index = value->Int32Value (container.getEngine ().getContext ()).FromMaybe (0);

	return container.getScene ().getLayerAt (static_cast<uint32_t> (index));
    }

    return container.getEngine ().getAdapters ().object->getObject (value);
}

// skips layers destroyed this frame
WallpaperEngine::Render::CObject* resolve_layer_object (SceneObject& container, v8::Local<v8::Value> value) {
    auto* object = resolve_layer_object_any (container, value);

    return object != nullptr && container.getScene ().isPendingDestroy (*object) ? nullptr : object;
}

// removed after this frame's scripts, not from a module's top level
void destroy_layer (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& container = sceneOf (info);

    auto* object = info.Length () < 1 ? nullptr : resolve_layer_object (container, info[0]);

    info.GetReturnValue ().Set (object != nullptr && container.getScene ().queueDestroyLayer (*object));
}

void get_initial_layer_config (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto* isolate = info.GetIsolate ();
    auto& container = sceneOf (info);

    const auto* object = info.Length () < 1 ? nullptr : resolve_layer_object (container, info[0]);

    info.GetReturnValue ().SetNull ();

    if (object == nullptr) {
	return;
    }

    const v8::TryCatch tryCatch (isolate);
    v8::Local<v8::Value> parsed;

    if (v8::JSON::Parse (isolate->GetCurrentContext (), JS::string (isolate, object->getObject ().initialConfig))
	    .ToLocal (&parsed)) {
	info.GetReturnValue ().Set (parsed);
    }
}

// the static scene camera as {eye, center, up, zoom}, a plain object with Vec3s
void get_camera_transforms (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto* isolate = info.GetIsolate ();
    auto& container = sceneOf (info);

    const auto context = isolate->GetCurrentContext ();
    const auto& camera = container.getScene ().getStaticCamera ();
    const auto& adapters = container.getEngine ().getAdapters ();
    const v8::Local<v8::Object> result = v8::Object::New (isolate);

    JS::set (context, result, "eye", adapters.vec3->create (camera.eye));
    JS::set (context, result, "center", adapters.vec3->create (camera.center));
    JS::set (context, result, "up", adapters.vec3->create (camera.up));
    JS::set (context, result, "zoom", v8::Number::New (isolate, camera.zoom));

    info.GetReturnValue ().Set (result);
}

// WE 2.9: the perspective override camera of a 2D scene and the canvas corners on its plane, null in 3D scenes
void get_perspective_canvas (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto* isolate = info.GetIsolate ();
    auto& container = sceneOf (info);

    const auto canvas = container.getScene ().getCamera ().perspectiveCanvas ();

    if (!canvas.has_value ()) {
	info.GetReturnValue ().SetNull ();
	return;
    }

    const auto context = isolate->GetCurrentContext ();
    const auto& adapters = container.getEngine ().getAdapters ();
    const v8::Local<v8::Object> result = v8::Object::New (isolate);

    JS::set (context, result, "eye", adapters.vec3->create (canvas->eye));
    JS::set (context, result, "bottomLeft", adapters.vec3->create (canvas->bottomLeft));
    JS::set (context, result, "bottomRight", adapters.vec3->create (canvas->bottomRight));
    JS::set (context, result, "topLeft", adapters.vec3->create (canvas->topLeft));
    JS::set (context, result, "distance", v8::Number::New (isolate, canvas->distance));

    info.GetReturnValue ().Set (result);
}

void get_animation (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto* isolate = info.GetIsolate ();
    auto& container = sceneOf (info);

    info.GetReturnValue ().SetNull ();

    if (info.Length () == 0 || !info[0]->IsString ()) {
	return;
    }

    v8::Local<v8::Value> animation;

    if (container.getEngine ().findAnimation (JS::toString (isolate, info[0]), std::nullopt).ToLocal (&animation)) {
	info.GetReturnValue ().Set (animation);
    }
}

// sets whichever of eye, center, up (objects) and zoom (a number) are there, true when given an object
void set_camera_transforms (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto* isolate = info.GetIsolate ();
    auto& container = sceneOf (info);

    if (info.Length () < 1 || !info[0]->IsObject ()) {
	info.GetReturnValue ().Set (false);
	return;
    }

    auto& camera = container.getScene ().getStaticCamera ();

    for (const auto& [name, target] : { std::pair<const char*, glm::vec3*> { "eye", &camera.eye },
					std::pair<const char*, glm::vec3*> { "center", &camera.center },
					std::pair<const char*, glm::vec3*> { "up", &camera.up } }) {
	if (const auto value = ModelDataScript::readVec3 (isolate, info[0], name); value.has_value ()) {
	    *target = *value;
	}
    }

    if (const auto zoom = JS::get (isolate->GetCurrentContext (), info[0], "zoom"); zoom->IsNumber ()) {
	camera.zoom = static_cast<float> (zoom.As<v8::Number> ()->Value ());
    }

    info.GetReturnValue ().Set (true);
}

void create_model_data (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto* isolate = info.GetIsolate ();
    auto& container = sceneOf (info);

    // no configuration object gives null
    info.GetReturnValue ().SetNull ();

    if (info.Length () < 1 || !info[0]->IsObject ()) {
	return;
    }

    WallpaperEngine::Render::ModelData::Config config;

    if (!ModelDataScript::parseConfig (isolate, info[0], true, config)) {
	return;
    }

    auto error = WallpaperEngine::Render::ModelData::Error::None;
    const uint32_t token = container.getScene ().createModelData (config, error);

    if (error != WallpaperEngine::Render::ModelData::Error::None) {
	ModelDataScript::throwError (isolate, error);
	return;
    }

    info.GetReturnValue ().Set (container.newModelData (token));
}

// takes the token as a number (V8 IsUint32 + Int32Value), anything else does nothing
void destroy_model_data (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& container = sceneOf (info);

    if (info.Length () < 1 || !info[0]->IsUint32 ()) {
	return;
    }

    container.getScene ().destroyModelData (info[0].As<v8::Uint32> ()->Value ());
}

// createLayer's second argument (WE 2.9): a layer index, 'before' / 'after' (IScene.BEFORE / AFTER, next to thisLayer),
// or nothing for the end. False for anything else and for a relative place without a layer
bool insertion_index (
    SceneObject& container, v8::Isolate* isolate, v8::Local<v8::Value> value, std::optional<uint32_t>& index
) {
    if (value->IsUndefined ()) {
	return true;
    }

    if (value->IsNumber ()) {
	const double number = value.As<v8::Number> ()->Value ();

	if (number >= 0.0 && number < 4294967295.0) {
	    index = static_cast<uint32_t> (number);
	}

	return true;
    }

    const std::string place = value->IsString () ? JS::toString (isolate, value) : "";

    if (place != "before" && place != "after") {
	return false;
    }

    const auto context = container.getEngine ().getContext ();
    auto* layer
	= container.getEngine ().getAdapters ().object->getObject (JS::get (context, context->Global (), "thisLayer"));
    const int current = layer == nullptr ? -1 : container.getScene ().getObjectIndex (layer);

    if (current < 0) {
	return false;
    }

    index = static_cast<uint32_t> (current) + (place == "after" ? 1 : 0);
    return true;
}

void create_layer (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto* isolate = info.GetIsolate ();
    auto& container = sceneOf (info);
    auto& engine = container.getEngine ();
    auto& scene = container.getScene ();
    std::optional<uint32_t> index;
    WallpaperEngine::Render::CObject* object = nullptr;

    info.GetReturnValue ().SetNull ();

    if (!insertion_index (container, isolate, info[1], index)) {
	return;
    }

    ScriptEngine::LayerCreation creation (engine);

    if (info[0]->IsUndefined ()) {
	object = scene.createLayerFromConfig (JSON::object ());
    } else if (info[0]->IsObject ()) {
	v8::Local<v8::Value> configuration = info[0];

	// an IModelData on its own is a model layer of it
	if (container.modelDataToken (info[0]).has_value ()) {
	    const v8::Local<v8::Object> wrapper = v8::Object::New (isolate);
	    JS::set (engine.getContext (), wrapper, "model", info[0]);
	    configuration = wrapper;
	}

	if (const auto config = stringify_layer_config (isolate, configuration); config.has_value ()) {
	    object = scene.createLayerFromConfig (*config);
	}
    } else if (info[0]->IsString ()) {
	object = scene.createLayer (JS::toString (isolate, info[0]));
    }

    if (object == nullptr || !object->is<ScriptableObject> ()) {
	return;
    }

    if (index.has_value ()) {
	scene.sortLayer (object, *index);
    }

    creation.start ();

    info.GetReturnValue ().Set (engine.getAdapters ().object->instantiate (*object->as<ScriptableObject> ()));
}

void get_active_camera (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& container = sceneOf (info);
    auto* camera = container.getScene ().getActiveCamera ();

    if (camera != nullptr && camera->is<ScriptableObject> ()) {
	info.GetReturnValue ().Set (
	    container.getEngine ().getAdapters ().object->instantiate (*camera->as<ScriptableObject> ())
	);
    } else {
	info.GetReturnValue ().SetNull ();
    }
}

void set_active_camera (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& container = sceneOf (info);

    if (info.Length () < 1 || info[0]->IsNullOrUndefined ()) {
	info.GetReturnValue ().Set (container.getScene ().setActiveCamera (nullptr));
	return;
    }

    auto* camera = resolve_layer_object (container, info[0]);

    info.GetReturnValue ().Set (camera != nullptr && container.getScene ().setActiveCamera (camera));
}

void duplicate_layer (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& container = sceneOf (info);
    auto& engine = container.getEngine ();
    const auto* layer = info.Length () < 1 ? nullptr : resolve_layer_object (container, info[0]);
    ScriptEngine::LayerCreation creation (engine);
    auto* copy = layer == nullptr ? nullptr : container.getScene ().duplicateLayer (*layer);

    if (copy != nullptr && copy->is<ScriptableObject> ()) {
	creation.start ();
	info.GetReturnValue ().Set (engine.getAdapters ().object->instantiate (*copy->as<ScriptableObject> ()));
    } else {
	info.GetReturnValue ().SetNull ();
    }
}

// a layer in any form getLayerIndex takes and a number, true when the layer was moved. The host
//  reads the index as unsigned, so a negative one or one past the end puts the layer last
void sort_layer (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& container = sceneOf (info);

    if (info.Length () < 2 || !info[1]->IsNumber ()) {
	info.GetReturnValue ().Set (false);
	return;
    }

    auto* layer = layer_from_argument (container, info[0]);

    if (layer == nullptr) {
	info.GetReturnValue ().Set (false);
	return;
    }

    const auto index
	= static_cast<uint32_t> (info[1]->Int32Value (info.GetIsolate ()->GetCurrentContext ()).FromMaybe (0));

    info.GetReturnValue ().Set (container.getScene ().sortLayer (layer, index));
}

struct SceneMethod {
    const char* name;
    // the name in the message of a refused call, WE's own text: two methods give another one's
    const char* refusedAs;
    bool refusedInEditorDraw;
    v8::FunctionCallback callback;
    int length;
};

constexpr SceneMethod SCENE_METHODS[] = {
    { "getLayer", "getLayer", false, get_layer, 1 },
    { "getLayerByID", "getLayer", false, get_layer_by_id_call, 1 },
    { "getLayerCount", "getLayerCount", false, get_layer_count, 0 },
    { "enumerateLayers", "enumerateLayers", false, enumerate_layers, 0 },
    { "getLayerIndex", "getLayerIndex", false, get_layer_index, 1 },
    { "createLayer", "createLayer", true, create_layer, 1 },
    { "duplicateLayer", "duplicateLayer", true, duplicate_layer, 1 },
    { "getActiveCamera", "getActiveCamera", false, get_active_camera, 0 },
    { "setActiveCamera", "setActiveCamera", true, set_active_camera, 1 },
    { "sortLayer", "sortLayer", true, sort_layer, 2 },
    { "getInitialLayerConfig", "destroyLayer", true, get_initial_layer_config, 1 },
    { "destroyLayer", "destroyLayer", true, destroy_layer, 1 },
    { "getCameraTransforms", "getCameraTransforms", false, get_camera_transforms, 0 },
    { "getPerspectiveCanvas", "getPerspectiveCanvas", false, get_perspective_canvas, 0 },
    { "setCameraTransforms", "setCameraTransforms", true, set_camera_transforms, 1 },
    { "getAnimation", "getAnimation", false, get_animation, 0 },
    { "createModelData", "createModelData", true, create_model_data, 1 },
    { "destroyModelData", "destroyModelData", true, destroy_model_data, 1 },
};

void scene_call (const v8::FunctionCallbackInfo<v8::Value>& info, int index) {
    const SceneMethod& method = SCENE_METHODS[index];

    if (JS::rejectInModuleBody (info, method.refusedAs, "called")
	|| (method.refusedInEditorDraw && JS::rejectInEditorDraw (info, method.refusedAs))) {
	return;
    }

    method.callback (info);
}

template <int... indices>
void bindSceneMethods (SceneObject& scene, v8::Local<v8::Object> instance, std::integer_sequence<int, indices...>) {
    const auto context = scene.getEngine ().getContext ();

    (JS::define (
	 context, instance, SCENE_METHODS[indices].name,
	 JS::function (context, JS::bind<scene_call, indices>, {}, SCENE_METHODS[indices].length)
     ),
     ...);
}
}

SceneObject::SceneObject (ScriptEngine& engine, Render::Wallpapers::CScene& scene) :
    m_scene (scene), m_engine (engine) {
    auto* isolate = engine.getIsolate ();
    const v8::Local<v8::Object> instance = v8::Object::New (isolate);
    bindSceneSettings (*this, instance, std::make_integer_sequence<int, SCENE_SETTINGS.size ()> ());
    bindSceneMethods (*this, instance, std::make_integer_sequence<int, std::size (SCENE_METHODS)> ());

    this->m_instance.Reset (isolate, instance);
    this->m_modelDataKey.Reset (isolate, v8::Private::New (isolate, JS::string (isolate, "IModelData")));
}

v8::Local<v8::Object> SceneObject::getInstance () const { return this->m_instance.Get (this->m_engine.getIsolate ()); }

v8::Local<v8::Object> SceneObject::newModelData (uint32_t token) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();
    const v8::Local<v8::Object> object = v8::Object::New (isolate);

    // prototype: baseclasses.js IModelData (constants, toConfigString returning __modelDataToken)
    if (const auto prototype = JS::get (context, JS::get (context, context->Global (), "IModelData"), "prototype");
	prototype->IsObject ()) {
	JS::setPrototype (context, object, prototype);
    }

    object->SetPrivate (context, this->m_modelDataKey.Get (isolate), v8::Integer::NewFromUnsigned (isolate, token))
	.Check ();
    JS::define (
	context, object, "applyData", JS::function (context, JS::bind<ModelDataScript::applyOrReplace, 0>, {}, 1)
    );
    JS::define (
	context, object, "replaceData", JS::function (context, JS::bind<ModelDataScript::applyOrReplace, 1>, {}, 1)
    );
    JS::defineConstant (context, object, "__modelDataToken", v8::Integer::NewFromUnsigned (isolate, token));

    return object;
}

std::optional<uint32_t> SceneObject::modelDataToken (v8::Local<v8::Value> value) const {
    if (!value->IsObject ()) {
	return std::nullopt;
    }

    auto* isolate = this->m_engine.getIsolate ();
    v8::Local<v8::Value> token;

    if (!value.As<v8::Object> ()
	     ->GetPrivate (this->m_engine.getContext (), this->m_modelDataKey.Get (isolate))
	     .ToLocal (&token)
	|| !token->IsUint32 ()) {
	return std::nullopt;
    }

    return token.As<v8::Uint32> ()->Value ();
}
