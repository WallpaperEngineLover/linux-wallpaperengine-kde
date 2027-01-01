#include "ScriptableObjectAdapter.h"
#include "WallpaperEngine/Maths.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <ranges>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/gtc/quaternion.hpp>

#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Data/Model/DynamicValue.h"
#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Data/Utils/FloatCompare.h"
#include "WallpaperEngine/Render/Objects/CCamera.h"
#include "WallpaperEngine/Render/Objects/CImage.h"
#include "WallpaperEngine/Render/Objects/CMesh.h"
#include "WallpaperEngine/Render/Objects/CParticle.h"
#include "WallpaperEngine/Render/Objects/CSound.h"
#include "WallpaperEngine/Render/Objects/CText.h"
#include "WallpaperEngine/Scripting/AnimationSystem.h"
#include "WallpaperEngine/Scripting/JS.h"
#include "WallpaperEngine/Scripting/ScriptEngine.h"
#include "WallpaperEngine/Scripting/ScriptableObject.h"
#include "WallpaperEngine/VideoPlayback/MPV/GLPlayer.h"

using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Scripting;
using namespace WallpaperEngine::Scripting::Adapters;
using WallpaperEngine::Render::Objects::CImage;
using WallpaperEngine::Render::Objects::CMesh;
using WallpaperEngine::Render::Objects::CParticle;
using WallpaperEngine::Render::Objects::CSound;
using WallpaperEngine::Render::Objects::CText;
using WallpaperEngine::Render::Objects::PuppetActiveAnimation;
using WallpaperEngine::Render::Objects::PuppetAnimationGraph;
using WallpaperEngine::Render::Objects::PuppetBlendValues;
using WallpaperEngine::Render::Objects::PuppetMachineLayer;
using WallpaperEngine::Render::Objects::PuppetRig;
using WallpaperEngine::Render::Objects::PuppetStateMachine;
using WallpaperEngine::Render::Objects::Effects::CPass;

namespace {
ScriptEngine& engineOf (const v8::FunctionCallbackInfo<v8::Value>& info) {
    return ScriptEngine::from (info.GetIsolate ());
}

Layer* layerFor (v8::Isolate* isolate, v8::Local<v8::Value> data) {
    return ScriptEngine::from (isolate).getAdapters ().object->layerAt (JS::unwrap<void> (data));
}

ScriptableObject* layerObject (v8::Isolate* isolate, v8::Local<v8::Value> data) {
    const auto* layer = layerFor (isolate, data);

    return layer == nullptr ? nullptr : layer->object;
}

// scenescript64's dispatcher only takes a number as an index (flag 8) when V8 sees an int32
std::optional<int32_t> int32Argument (v8::Local<v8::Value> value) {
    if (!value->IsNumber ()) {
	return std::nullopt;
    }

    const double number = value.As<v8::Number> ()->Value ();

    if (!WallpaperEngine::Data::Utils::sameFloat (number, std::trunc (number)) || number < INT32_MIN
	|| number > INT32_MAX) {
	return std::nullopt;
    }

    return static_cast<int32_t> (number);
}

// WE's own Mat4 from baseclasses.js: m[i] is float i of the native matrix
v8::Local<v8::Object> makeMat4 (const ScriptEngine& engine, const glm::mat4& matrix) {
    auto* isolate = engine.getIsolate ();
    const auto context = engine.getContext ();
    const v8::Local<v8::Object> result = v8::Object::New (isolate);

    if (const auto prototype = JS::get (context, engine.getGlobalThis (), "_Mat4"); prototype->IsObject ()) {
	JS::setPrototype (context, result, prototype);
    }

    const v8::Local<v8::Array> values = v8::Array::New (isolate, 16);
    const float* floats = glm::value_ptr (matrix);
    for (uint32_t i = 0; i < 16; i++) {
	values->Set (context, i, v8::Number::New (isolate, floats[i])).Check ();
    }
    JS::set (context, result, "m", values);

    return result;
}

v8::Local<v8::Object> makeMat3 (const ScriptEngine& engine, const std::array<float, 9>& matrix) {
    auto* isolate = engine.getIsolate ();
    const auto context = engine.getContext ();
    const v8::Local<v8::Object> result = v8::Object::New (isolate);

    if (const auto prototype = JS::get (context, engine.getGlobalThis (), "_Mat3"); prototype->IsObject ()) {
	JS::setPrototype (context, result, prototype);
    }

    const v8::Local<v8::Array> values = v8::Array::New (isolate, 9);
    for (uint32_t i = 0; i < 9; i++) {
	values->Set (context, i, v8::Number::New (isolate, matrix[i])).Check ();
    }
    JS::set (context, result, "m", values);

    return result;
}

// elements that aren't numbers keep the identity's value
glm::mat4 readMat4 (v8::Local<v8::Context> context, v8::Local<v8::Value> value) {
    glm::mat4 result (1.0f);
    float* floats = glm::value_ptr (result);
    const auto values = JS::get (context, value, "m");

    if (!values->IsObject ()) {
	return result;
    }

    for (uint32_t i = 0; i < 16; i++) {
	if (const auto element = JS::get (context, values, i); element->IsNumber ()) {
	    floats[i] = static_cast<float> (element.As<v8::Number> ()->Value ());
	}
    }

    return result;
}

glm::vec3 readVec3 (v8::Local<v8::Context> context, v8::Local<v8::Value> value) {
    glm::vec3 result (0.0f);

    if (!value->IsObject ()) {
	return result;
    }

    const char* names[] = { "x", "y", "z" };
    for (int i = 0; i < 3; i++) {
	if (const auto component = JS::get (context, value, names[i]); component->IsNumber ()) {
	    result[i] = static_cast<float> (component.As<v8::Number> ()->Value ());
	}
    }

    return result;
}

v8::Local<v8::Object> makeVec3 (const ScriptEngine& engine, const glm::vec3& vector) {
    return engine.getAdapters ().vec3->create (vector);
}

// an index-or-name argument (flags 0x208): an int32 is an index, a string a name, and anything else (missing
// included) becomes an empty name, since the dispatcher's default for a mask with 0x200 is an empty string
struct IndexOrName {
    std::optional<int32_t> index;
    std::string name;
};

IndexOrName indexOrNameArgument (v8::Isolate* isolate, v8::Local<v8::Value> value) {
    if (const auto index = int32Argument (value)) {
	return { .index = index };
    }

    IndexOrName result;

    if (value->IsString ()) {
	result.name = JS::toString (isolate, value);
    }

    return result;
}

void playback_call (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto* object = layerObject (info.GetIsolate (), info.Data ());

    if (object == nullptr) {
	return;
    }

    if (call == 2) {
	info.GetReturnValue ().Set (object->isPlaying ());
	return;
    }

    using Playback = ScriptableObject::Playback;

    object->applyPlayback (call == 0 ? Playback::Playing : call == 1 ? Playback::Paused : Playback::Stopped);
}

// only scriptable layers can be handed to scripts, a plain group parent comes back as null
void hierarchy_call (const v8::FunctionCallbackInfo<v8::Value>& info, int children) {
    auto& engine = engineOf (info);
    auto* object = layerObject (info.GetIsolate (), info.Data ());
    const auto& scene = engine.getScene ();

    if (object == nullptr) {
	return;
    }

    if (children == 0) {
	info.GetReturnValue ().SetNull ();

	const auto& parentId = object->getObject ().parent;

	if (!parentId.has_value ()) {
	    return;
	}

	const auto* parent = scene.getObject (*parentId);

	if (parent != nullptr && parent->is<ScriptableObject> ()) {
	    info.GetReturnValue ().Set (engine.getAdapters ().object->instantiate (
		const_cast<ScriptableObject&> (*parent->as<ScriptableObject> ())
	    ));
	}

	return;
    }

    const auto context = engine.getContext ();
    const v8::Local<v8::Array> result = v8::Array::New (info.GetIsolate ());
    uint32_t index = 0;

    for (const auto* candidate : scene.childrenOf (object->getObject ().id)) {
	if (!candidate->is<ScriptableObject> ()) {
	    continue;
	}

	result
	    ->Set (
		context, index++,
		engine.getAdapters ().object->instantiate (
		    const_cast<ScriptableObject&> (*candidate->as<ScriptableObject> ())
		)
	    )
	    .Check ();
    }

    info.GetReturnValue ().Set (result);
}

const std::vector<ImageEffectUniquePtr>* effectsOf (const Object& object) {
    if (object.is<Image> ()) {
	return &object.as<Image> ()->effects;
    }

    if (object.is<Text> ()) {
	return &object.as<Text> ()->effects;
    }

    return nullptr;
}

// getEffectCount / getEffect: an index or an effect name (flags 0x208), null for anything else
void effect_call (const v8::FunctionCallbackInfo<v8::Value>& info, int get) {
    auto& engine = engineOf (info);
    auto* object = layerObject (info.GetIsolate (), info.Data ());
    const auto* effects = object == nullptr ? nullptr : effectsOf (object->getObject ());

    if (get == 0) {
	info.GetReturnValue ().Set (effects == nullptr ? 0 : static_cast<int32_t> (effects->size ()));
	return;
    }

    info.GetReturnValue ().SetNull ();

    if (effects == nullptr) {
	return;
    }

    const auto [index, name] = indexOrNameArgument (info.GetIsolate (), info[0]);

    if (index.has_value ()) {
	if (*index >= 0 && static_cast<size_t> (*index) < effects->size ()) {
	    info.GetReturnValue ().Set (engine.getAdapters ().object->effect (*(*effects)[*index]));
	}
	return;
    }

    for (const auto& effect : *effects) {
	if (!name.empty () && effect->name == name) {
	    info.GetReturnValue ().Set (engine.getAdapters ().object->effect (*effect));
	    return;
	}
    }
}

// the layer's video player, null once the layer or its texture is gone
WallpaperEngine::VideoPlayback::MPV::GLPlayer* videoPlayerOf (const Layer& layer) {
    if (layer.object == nullptr || !layer.object->is<CImage> ()) {
	return nullptr;
    }

    const auto texture = layer.object->as<CImage> ()->getTexture ();

    return texture == nullptr ? nullptr : texture->getPlayer ();
}

enum VideoTextureCall {
    VideoPlay,
    VideoPause,
    VideoStop,
    VideoIsPlaying,
    VideoSetCurrentTime,
    VideoGetCurrentTime,
    VideoAddEndedCallback,
};

void videotexture_call (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto* layer = layerFor (info.GetIsolate (), info.Data ());
    const auto context = info.GetIsolate ()->GetCurrentContext ();

    if (layer == nullptr || layer->videoTextureState == nullptr) {
	return;
    }

    auto* player = videoPlayerOf (*layer);

    if (player == nullptr) {
	return;
    }

    auto& state = *layer->videoTextureState;

    switch (call) {
	case VideoPlay:
	    if (player->hasEnded ()) {
		player->seek (0.0);
	    }

	    player->clearPaused ();
	    return;
	case VideoPause:
	    player->setPaused ();
	    return;
	case VideoStop:
	    // a looping video would see the jump back as a wrap
	    if (state.loop) {
		state.armed = false;
	    }

	    player->setPaused ();
	    player->seek (0.0);
	    return;
	case VideoIsPlaying:
	    info.GetReturnValue ().Set (!player->isPaused () && !player->hasEnded ());
	    return;
	case VideoSetCurrentTime:
	    if (double seconds = 0.0; info.Length () > 0 && info[0]->NumberValue (context).To (&seconds)) {
		if (state.loop) {
		    state.armed = false;
		}

		player->seek (std::max (static_cast<double> (static_cast<float> (seconds)), 0.0));
	    }
	    return;
	case VideoGetCurrentTime:
	    info.GetReturnValue ().Set (static_cast<float> (player->getPlaybackPosition ()));
	    return;
	case VideoAddEndedCallback:
	    if (info.Length () > 0 && info[0]->IsFunction ()) {
		const auto* script = engineOf (info).getRunningModule ();

		state.endedCallbacks.emplace_back (
		    script != nullptr ? script->key : std::string (),
		    v8::Global<v8::Function> (info.GetIsolate (), info[0].As<v8::Function> ())
		);
	    }
	    return;
	default:
	    return;
    }
}

enum TextureAnimationCall {
    TexturePlay,
    TexturePause,
    TextureStop,
    TextureIsPlaying,
    TextureSetFrame,
    TextureGetFrame,
    TextureJoin,
    TextureGetAnimation,
};

// pause and a rate other than 1 carry on from where the texture's own clock is
void detachTextureAnimation (CImage& image, CImage::TextureAnimation& animation) {
    const auto [frame, time] = image.sharedTextureFrame ();
    animation.frame = frame;
    animation.time = time;
    animation.detached = true;
}

CImage* imageOf (v8::Isolate* isolate, v8::Local<v8::Value> data) {
    auto* object = layerObject (isolate, data);

    return object != nullptr && object->is<CImage> () ? object->as<CImage> () : nullptr;
}

void textureanimation_call (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto* image = imageOf (info.GetIsolate (), info.Data ());

    if (image == nullptr || call == TextureGetAnimation) {
	return;
    }

    auto* animation = image->getTextureAnimation ();

    if (animation == nullptr) {
	return;
    }

    switch (call) {
	case TexturePlay:
	    animation->playing = true;
	    break;
	case TexturePause:
	    if (!animation->detached) {
		detachTextureAnimation (*image, *animation);
	    }
	    animation->playing = false;
	    break;
	case TextureStop:
	    animation->frame = 0;
	    animation->time = 0.0f;
	    animation->detached = true;
	    animation->playing = false;
	    break;
	case TextureIsPlaying:
	    info.GetReturnValue ().Set (!animation->detached || animation->playing);
	    break;
	case TextureSetFrame:
	    if (image->getTextureFrameCount () == 0) {
		break;
	    }

	    animation->frame = std::clamp (int32Argument (info[0]).value_or (0), 0, image->getTextureFrameCount () - 1);
	    animation->time = 0.0f;

	    if (!animation->detached) {
		animation->detached = true;
		animation->playing = true;
	    }
	    break;
	case TextureGetFrame:
	    info.GetReturnValue ().Set (animation->detached ? animation->frame : image->sharedTextureFrame ().first);
	    break;
	case TextureJoin:
	    animation->detached = false;
	    break;
	default:
	    break;
    }
}

enum EffectCall {
    EffectGetMaterialCount,
    EffectGetAnimation,
    EffectExecuteMaterialFunction,
    EffectGetMaterial,
    EffectSetMaterialProperty,
};

// getMaterial takes an index or file name (last match, empty matches all)
void effect_get_material (const v8::FunctionCallbackInfo<v8::Value>& info, ImageEffect& effect, size_t count) {
    auto& engine = engineOf (info);

    info.GetReturnValue ().SetNull ();

    // int or name, anything else is an empty name
    if (info[0]->IsInt32 () && !info[0]->IsString ()) {
	const int index = info[0].As<v8::Int32> ()->Value ();

	if (index >= 0 && static_cast<size_t> (index) < count) {
	    info.GetReturnValue ().Set (engine.getAdapters ().object->material (effect, index));
	}

	return;
    }

    const std::string name = info[0]->IsString () ? JS::toString (info.GetIsolate (), info[0]) : std::string ();
    std::optional<size_t> found;

    for (size_t index = 0; index < count; index++) {
	const auto& material = effect.effect->passes[index]->material;

	if (material.has_value () && (name.empty () || (*material)->filename == name)
	    && engine.getScene ().findEffectMaterial (effect, index) != nullptr) {
	    found = index;
	}
    }

    if (found.has_value ()) {
	info.GetReturnValue ().Set (engine.getAdapters ().object->material (effect, *found));
    }
}

// setMaterialProperty writes every material with that constant; scenescript's dispatcher: int32 is an
// int, other numbers floats, objects a vec2 of x/y, so a Vec3 never changes a vec3 constant (live WE)
void effect_set_material_property (const v8::FunctionCallbackInfo<v8::Value>& info, ImageEffect& effect, size_t count) {
    auto& engine = engineOf (info);
    const std::string name = info[0]->IsString () ? JS::toString (info.GetIsolate (), info[0]) : std::string ();
    const auto context = engine.getContext ();
    const v8::Local<v8::Value> value = info[1];
    std::optional<float> number;
    std::optional<glm::vec2> vector;

    if (value->IsNumber ()) {
	number = value->IsInt32 () ? static_cast<float> (value.As<v8::Int32> ()->Value ())
				   : static_cast<float> (value.As<v8::Number> ()->Value ());
    } else if (value->IsObject ()) {
	glm::vec2 read (0.0f);
	const auto object = value.As<v8::Object> ();

	for (int axis = 0; axis < 2; axis++) {
	    const auto component = JS::get (context, object, axis == 0 ? "x" : "y");

	    if (component->IsNumber ()) {
		read[axis] = static_cast<float> (component.As<v8::Number> ()->Value ());
	    }
	}

	vector = read;
    }

    for (size_t index = 0; index < count && (number.has_value () || vector.has_value ()); index++) {
	auto* pass = engine.getScene ().findEffectMaterial (effect, index);
	const int size = pass != nullptr ? pass->getMaterialConstantSize (name) : 0;

	auto* target = size == 1 || size == 2 ? pass->getScriptConstant (name) : nullptr;

	// rad2deg constants take degrees
	if (target != nullptr && size == 1 && number.has_value ()) {
	    const float factor = pass->isMaterialConstantInDegrees (name) ? Maths::DEG_TO_RAD : 1.0f;
	    target->update (*number * factor, DynamicValue::UpdateSource::Script);
	} else if (target != nullptr && size == 2 && vector.has_value ()) {
	    target->update (*vector, DynamicValue::UpdateSource::Script);
	}
    }
}

void effect_method (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto* effect = JS::unwrap<ImageEffect> (info.Data ());
    const size_t count = effect->effect != nullptr ? effect->effect->passes.size () : 0;

    if (call == EffectGetMaterialCount) {
	info.GetReturnValue ().Set (static_cast<int32_t> (count));
    } else if (call == EffectExecuteMaterialFunction && effect->effect != nullptr) {
	const std::string name = info[0]->IsString () ? JS::toString (info.GetIsolate (), info[0]) : std::string ();

	engineOf (info).getScene ().executeEffectFunction (*effect, name);
    } else if (call == EffectGetMaterial) {
	effect_get_material (info, *effect, count);
    } else if (call == EffectSetMaterialProperty) {
	effect_set_material_property (info, *effect, count);
    }
}

enum BlendShapeCall { GetBlendShapeIndex, GetBlendShapeWeight, SetBlendShapeWeight };

// non-puppets read -1 / 0 and ignore writes
void blend_shape_call (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto* image = imageOf (info.GetIsolate (), info.Data ());

    if (call == GetBlendShapeIndex) {
	const std::string name = info[0]->IsString () ? JS::toString (info.GetIsolate (), info[0]) : std::string ();
	info.GetReturnValue ().Set (image != nullptr ? image->getBlendShapeIndex (name) : -1);
	return;
    }

    const auto [index, name] = indexOrNameArgument (info.GetIsolate (), info[0]);
    const int target = image == nullptr ? -1 : index.has_value () ? *index : image->getBlendShapeIndex (name);

    if (call == GetBlendShapeWeight) {
	info.GetReturnValue ().Set (
	    static_cast<double> (image != nullptr ? image->getBlendShapeWeight (target) : 0.0f)
	);
    } else if (image != nullptr) {
	const float weight = info[1]->IsNumber () ? static_cast<float> (info[1].As<v8::Number> ()->Value ()) : 0.0f;
	image->setBlendShapeWeight (target, weight);
    }
}

void material_get_animation (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& engine = engineOf (info);
    const std::string group = JS::toString (info.GetIsolate (), info.Data ());
    std::string name = info[0]->IsString () ? JS::toString (info.GetIsolate (), info[0]) : std::string ();

    if (name.empty () && engine.getRunningModule () != nullptr) {
	name = engine.getRunningModule ()->propertyName;
    }

    v8::Local<v8::Value> animation;

    if (engine.findAnimation (name, group).ToLocal (&animation)) {
	info.GetReturnValue ().Set (animation);
    }
}

// each a byte with its own name table, a boolean without one; in live WE 2.9's order
struct MaterialEnum {
    const char* name;
    size_t byte;
    std::vector<std::pair<const char*, uint8_t>> values;
};

const std::array<MaterialEnum, 8> MaterialEnums = { {
    { "castshadow", 6, {} },
    { "depthwrite", 3, { { "disabled", 1 }, { "enabled", 0 } } },
    { "castshadowalphatocoverage", 7, {} },
    { "depthtest", 2, { { "disabled", 1 }, { "enabled", 0 } } },
    { "cullmode", 4, { { "normal", 0 }, { "nocull", 1 } } },
    { "alphawriting", 1, { { "default", 0 }, { "disabled", 2 }, { "enabled", 1 } } },
    { "colorwrite", 5, { { "enabled", 1 }, { "disabled", 0 } } },
    { "blending",
      0,
      { { "normal", 0 },
	{ "translucent", 1 },
	{ "additive", 2 },
	{ "alphatocoverage", 3 },
	{ "screen", 4 },
	{ "multiply", 5 },
	{ "subtractive", 6 },
	{ "exclusion", 7 },
	{ "lighten", 8 },
	{ "darken", 9 },
	{ "modulate2x", 10 },
	{ "negativetint", 11 },
	{ "inversemultiply", 12 },
	{ "modulatedadditive", 13 } } },
} };

// what the first pass sets on load, missing keys stay 0
std::array<uint8_t, 8> materialState (const WallpaperEngine::Data::Model::MaterialPass& pass) {
    std::array<uint8_t, 8> state {};

    state[0] = static_cast<uint8_t> (weBlendingIndex (pass.blending));
    state[1] = pass.alphawriting == "enabled" ? 1 : pass.alphawriting == "disabled" ? 2 : 0;
    state[2] = pass.depthtest == DepthtestMode_Disabled ? 1 : 0;
    state[3] = pass.depthwrite == DepthwriteMode_Disabled ? 1 : 0;
    state[4] = pass.cullmode == CullingMode_Disable ? 1 : 0;
    state[5] = pass.colorWrite ? 1 : 0;
    state[6] = pass.castShadow ? 1 : 0;
    state[7] = pass.castShadowAlphaToCoverage ? 1 : 0;
    return state;
}

// the member a script wrote and no other: the drawn pass may blend or test depth in another way than its material says
void applyMaterialByte (CPass& pass, const size_t byte, const uint8_t value) {
    auto& material = pass.getScriptMaterial ();

    switch (byte) {
	case 0:
	    material.blending = blendingFromWeIndex (value);
	    break;
	case 2:
	    material.depthtest = value == 1 ? DepthtestMode_Disabled : DepthtestMode_Enabled;
	    break;
	case 3:
	    material.depthwrite = value == 1 ? DepthwriteMode_Disabled : DepthwriteMode_Enabled;
	    break;
	case 4:
	    material.culling = value == 1 ? CullingMode_Disable : CullingMode_Normal;
	    break;
	case 5:
	    material.colorWrite = value != 0;
	    break;
	default:
	    break;
    }
}

// emitParticles (an int argument, flag 8, the dispatcher's 0 otherwise) and getAnimation on IParticleSystemInstance
void particle_call (const v8::FunctionCallbackInfo<v8::Value>& info, int emit) {
    auto* object = layerObject (info.GetIsolate (), info.Data ());

    if (emit != 0 && object != nullptr && object->is<CParticle> ()) {
	object->as<CParticle> ()->emitParticles (int32Argument (info[0]).value_or (0));
    }
}

using WallpaperEngine::Render::Objects::CCamera;

enum CameraPathCall {
    CameraPathCount,
    CameraPathGet,
    CameraPathCurrent,
    CameraPathPlay,
    CameraPathQueue,
    CameraPathSkip,
    CameraPathRestart,
    CameraPathFinished,
};

// a path entry handed to scripts: its name, id and place in the camera's list
enum CameraEntryCall {
    EntryPlay,
    EntryIsPlaying,
    EntryStop,
    EntryPause,
    EntrySetFrame,
    EntryReset,
    EntryGetFrame,
    EntryRestart,
    EntryGetAnimation,
};

// scripts keep an entry after its camera is destroyed, and a new layer can take the camera's id
CCamera* entryCamera (ScriptEngine& engine, const int objectId, const int index, const int runtimeId) {
    auto* object = engine.getScene ().getObject (objectId);
    auto* camera = object != nullptr && object->is<CCamera> () ? object->as<CCamera> () : nullptr;

    return camera != nullptr && camera->hasPathEntry (index, runtimeId) ? camera : nullptr;
}

// the entry's clock is a 2.9 clip clock like an animation layer's, the calls act on it the same way
void camera_entry_call (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto* isolate = info.GetIsolate ();
    const auto context = isolate->GetCurrentContext ();
    const auto part
	= [&] (uint32_t at) { return JS::get (context, info.Data (), at)->Int32Value (context).FromMaybe (-1); };
    const int index = part (1);
    auto* owner = entryCamera (engineOf (info), part (0), index, part (2));

    if (owner == nullptr) {
	return;
    }

    auto& camera = *owner;

    switch (call) {
	case EntryPlay:
	    camera.playEntry (index, false);
	    break;
	case EntryPause:
	    camera.pauseEntry (index);
	    break;
	case EntryStop:
	    camera.stopEntry (index);
	    break;
	case EntryIsPlaying:
	    info.GetReturnValue ().Set (camera.isPathPlaying (index));
	    break;
	case EntryGetFrame:
	    info.GetReturnValue ().Set (static_cast<double> (camera.pathFrame (index)));
	    break;
	case EntrySetFrame:
	    if (info[0]->IsNumber ()) {
		camera.setEntryFrame (index, static_cast<float> (info[0].As<v8::Number> ()->Value ()));
	    }
	    break;
	case EntryReset:
	    camera.resetEntry (index);
	    break;
	case EntryRestart:
	    camera.playEntry (index, true);
	    break;
	case EntryGetAnimation:
	    info.GetReturnValue ().SetNull ();
	    break;
	default:
	    break;
    }
}

int cameraPathIndex (v8::Isolate* isolate, const CCamera& camera, v8::Local<v8::Value> value) {
    const auto context = isolate->GetCurrentContext ();

    if (value->IsNumber ()) {
	return value->Int32Value (context).FromMaybe (-1);
    }

    if (value->IsString ()) {
	return camera.findPath (JS::toString (isolate, value));
    }

    // WE takes a script object as JSON: its "id" string (decimal digits, no leading zero) names the entry
    if (value->IsObject ()) {
	v8::Local<v8::Value> id;

	if (!value.As<v8::Object> ()->Get (context, JS::name (isolate, "id")).ToLocal (&id) || !id->IsString ()) {
	    return -1;
	}

	const std::string text = JS::toString (isolate, id);

	if (text.empty () || text.front () == '0'
	    || !std::ranges::all_of (text, [] (const char c) { return c >= '0' && c <= '9'; })) {
	    return -1;
	}

	for (int index = 0; index < camera.getPathCount (); index++) {
	    if (camera.getPathId (index) == text) {
		return index;
	    }
	}
    }

    return -1;
}

void camera_path_call (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto* isolate = info.GetIsolate ();
    auto* object = layerObject (isolate, info.Data ());

    if (object == nullptr || !object->is<CCamera> ()) {
	return;
    }

    auto& camera = *object->as<CCamera> ();

    switch (call) {
	case CameraPathCount:
	    info.GetReturnValue ().Set (camera.getPathCount ());
	    break;
	case CameraPathGet:
	    info.GetReturnValue ().Set (
		engineOf (info).getAdapters ().object->cameraPath (camera, cameraPathIndex (isolate, camera, info[0]))
	    );
	    break;
	case CameraPathCurrent:
	    info.GetReturnValue ().Set (
		engineOf (info).getAdapters ().object->cameraPath (camera, camera.getCurrentPath ())
	    );
	    break;
	case CameraPathPlay:
	    info.GetReturnValue ().Set (camera.playEntry (cameraPathIndex (isolate, camera, info[0]), false));
	    break;
	case CameraPathQueue:
	    info.GetReturnValue ().Set (camera.queuePath (cameraPathIndex (isolate, camera, info[0])));
	    break;
	case CameraPathSkip:
	    camera.skipPath ();
	    break;
	case CameraPathRestart:
	    camera.restartSequence ();
	    break;
	case CameraPathFinished:
	    info.GetReturnValue ().Set (camera.isSequenceFinished ());
	    break;
	default:
	    break;
    }
}

enum AnimationCall {
    AnimationPlay,
    AnimationIsPlaying,
    AnimationStop,
    AnimationPause,
    AnimationSetFrame,
    AnimationGetFrame,
    AnimationGetAnimation,
};

AnimationClock* animationClock (v8::Local<v8::Context> context, v8::Local<v8::Value> data) {
    const int systemId = JS::get (context, data, 0u)->Int32Value (context).FromMaybe (0);
    const int clockId = JS::get (context, data, 1u)->Int32Value (context).FromMaybe (0);
    auto* system = AnimationSystem::find (systemId);

    return system == nullptr ? nullptr : system->clock (clockId);
}

// IAnimation methods. Frames are the
// timeline's time over its frame time, fractions included
void animation_call (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto* clock = animationClock (info.GetIsolate ()->GetCurrentContext (), info.Data ());

    if (clock == nullptr || call == AnimationGetAnimation) {
	return;
    }

    switch (call) {
	case AnimationPlay:
	    clock->play ();
	    break;
	case AnimationPause:
	    clock->pause ();
	    break;
	case AnimationStop:
	    clock->stop ();
	    break;
	case AnimationIsPlaying:
	    info.GetReturnValue ().Set (clock->isPlaying ());
	    break;
	case AnimationGetFrame:
	    info.GetReturnValue ().Set (static_cast<double> (clock->getFrame ()));
	    break;
	case AnimationSetFrame:
	    clock->setFrame (info[0]->IsNumber () ? static_cast<float> (info[0].As<v8::Number> ()->Value ()) : 0.0f);
	    break;
	default:
	    break;
    }
}

enum AnimationLayerCall {
    LayerPlay,
    LayerPause,
    LayerStop,
    LayerIsPlaying,
    LayerGetFrame,
    LayerSetFrame,
    LayerAddEndedCallback,
    LayerGetFps,
    LayerGetFrameCount,
    LayerGetDuration,
    LayerGetName,
    LayerGetVisible,
    LayerSetVisible,
    LayerGetRate,
    LayerSetRate,
    LayerGetBlend,
    LayerSetBlend,
    LayerGetBlendTime,
    LayerSetBlendTime,
};

// the serial rides on the handle as a private value: WE's layer objects have no such member
v8::Local<v8::Private> animationLayerSerialKey (v8::Isolate* isolate) {
    return v8::Private::ForApi (isolate, JS::string (isolate, "lwe.animationLayerSerial"));
}
constexpr uint32_t LayerFrameSet = 0x2000000;
constexpr uint32_t LayerPaused = 0x20000000;
constexpr uint32_t LayerStopped = 0x40000000;

WallpaperEngine::Render::Objects::PuppetRig* animationRig (ScriptableObject& object) {
    if (object.is<CImage> ()) {
	return &object.as<CImage> ()->getRig ();
    }

    if (object.is<CMesh> ()) {
	return &object.as<CMesh> ()->getRig ();
    }

    return nullptr;
}

// a bool descriptor takes only a boolean
void assignBool (v8::Isolate* isolate, v8::Local<v8::Value> value, bool& target) {
    if (value->IsBoolean ()) {
	target = value->BooleanValue (isolate);
    }
}

struct AnimationLayerHandle {
    ScriptableObject* object = nullptr;
    size_t serial = 0;
    // null when the layer was destroyed, or is a scene layer without a clip (WE never creates one)
    PuppetActiveAnimation* clock = nullptr;
};

AnimationLayerHandle animationLayerOf (const v8::FunctionCallbackInfo<v8::Value>& info) {
    const auto context = engineOf (info).getContext ();
    AnimationLayerHandle handle;

    handle.object = layerObject (info.GetIsolate (), JS::get (context, info.Data (), 0u));
    handle.serial = static_cast<size_t> (JS::get (context, info.Data (), 1u)->IntegerValue (context).FromMaybe (0));

    auto* rig = handle.object == nullptr ? nullptr : animationRig (*handle.object);
    auto* clock = rig == nullptr ? nullptr : rig->findLayer (handle.serial);

    handle.clock = clock == nullptr || clock->clip.fps <= 0.0f ? nullptr : clock;

    return handle;
}

// additive, blendin and blendout: a bool descriptor takes only a boolean (live WE, api_cases.py animlayer)
template <bool WallpaperEngine::Render::Objects::PuppetActiveAnimation::* Flag>
void animation_layer_flag (const v8::FunctionCallbackInfo<v8::Value>& info, int write) {
    auto* clock = animationLayerOf (info).clock;

    if (clock == nullptr) {
	return;
    }

    if (write != 0) {
	assignBool (info.GetIsolate (), info[0], clock->*Flag);
    } else {
	info.GetReturnValue ().Set (clock->*Flag);
    }
}

// IAnimationLayer methods and its read only numbers (fps, frameCount, duration)
void animation_layer_call (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto& engine = engineOf (info);
    const auto [object, serial, clock] = animationLayerOf (info);

    if (clock == nullptr) {
	if (call == LayerIsPlaying) {
	    info.GetReturnValue ().Set (false);
	}
	return;
    }

    const auto& layer = *clock->layer;

    switch (call) {
	case LayerGetName:
	    info.GetReturnValue ().Set (JS::string (info.GetIsolate (), layer.name));
	    return;
	case LayerGetVisible:
	    info.GetReturnValue ().Set (engine.propertyToJs (*layer.visible->value, ""));
	    return;
	case LayerSetVisible:
	    engine.assignPropertyJsValue (info[0], *layer.visible->value, "");
	    return;
	case LayerGetRate:
	    info.GetReturnValue ().Set (engine.propertyToJs (*layer.rate->value, ""));
	    return;
	case LayerSetRate:
	    engine.assignPropertyJsValue (info[0], *layer.rate->value, "");
	    return;
	case LayerGetBlend:
	    info.GetReturnValue ().Set (engine.propertyToJs (*layer.blend->value, ""));
	    return;
	case LayerSetBlend:
	    engine.assignPropertyJsValue (info[0], *layer.blend->value, "");
	    return;
	// the float descriptor takes only a number (live WE, api_cases.py animlayer)
	case LayerGetBlendTime:
	    info.GetReturnValue ().Set (static_cast<double> (clock->blendTime));
	    return;
	case LayerSetBlendTime:
	    if (info[0]->IsNumber ()) {
		clock->blendTime = static_cast<float> (info[0].As<v8::Number> ()->Value ());
	    }
	    return;
	default:
	    break;
    }

    // a state machine's numbers are the ones of the state it is in
    const auto* player = clock->machine.has_value () ? &clock->machine->player () : nullptr;
    const auto* rig = animationRig (*object);

    if (rig == nullptr) {
	return;
    }

    const auto& clip = player == nullptr ? clock->clip : rig->clips[static_cast<size_t> (player->clip)];
    const float frameTime = player == nullptr ? puppetFrameTime (clip) : player->frameTime;

    switch (call) {
	case LayerPlay:
	    if (clock->machine.has_value ()) {
		clock->machine->play (rig->animationGraph, (clock->flags & LayerStopped) != 0);
	    }
	    if ((clock->flags & LayerStopped) != 0) {
		clock->time = 0.0f;
	    }
	    clock->flags &= ~(LayerPaused | LayerStopped);
	    return;
	case LayerPause:
	    clock->flags |= LayerPaused;
	    return;
	case LayerStop:
	    // WE leaves it paused at 0, the stopped and backwards bits cleared
	    if (clock->machine.has_value ()) {
		clock->machine->stop ();
	    }
	    clock->time = 0.0f;
	    clock->flags = (clock->flags | LayerPaused) & 0x3FFFFFFF;
	    return;
	case LayerIsPlaying:
	    info.GetReturnValue ().Set ((clock->flags & (LayerPaused | LayerStopped)) == 0);
	    return;
	case LayerGetFrame:
	    info.GetReturnValue ().Set (static_cast<double> (clock->time / frameTime));
	    return;
	case LayerSetFrame:
	    // anything but a number is frame 0 (live WE: 'x', true, [7], null and undefined all read back 0)
	    clock->time
		= frameTime * (info[0]->IsNumber () ? static_cast<float> (info[0].As<v8::Number> ()->Value ()) : 0.0f);
	    clock->flags |= LayerFrameSet;
	    return;
	case LayerAddEndedCallback:
	    if (info.Length () > 0) {
		engine.addAnimationLayerEndedCallback (*object, serial, info[0]);
	    }
	    return;
	case LayerGetFps:
	    info.GetReturnValue ().Set (
		static_cast<double> (static_cast<float> (1.0 / static_cast<double> (frameTime)))
	    );
	    return;
	case LayerGetFrameCount:
	    info.GetReturnValue ().Set (static_cast<int32_t> (clip.frameCount));
	    return;
	case LayerGetDuration:
	    info.GetReturnValue ().Set (static_cast<double> (player == nullptr ? puppetDuration (clip) : player->end));
	    return;
	default:
	    return;
    }
}
enum AnimationGraphCall {
    LayerRequestTarget,
    LayerGetTarget,
    LayerGetState,
    LayerGetAvailableTargetRequests,
    LayerSetBlendParameter,
    LayerGetBlendParameter,
    LayerResetBlendParameter,
    LayerResetBlendParameters,
};

// a blend parameter by name, else by its id written as a number
std::optional<size_t> blendParameterOf (const PuppetAnimationGraph& graph, const std::string& name) {
    for (size_t index = 0; index < graph.parameters.size (); index++) {
	if (graph.parameters[index].name == name) {
	    return index;
	}
    }

    uint64_t id = 0;
    const auto* end = name.data () + name.size ();
    if (const auto parsed = std::from_chars (name.data (), end, id); parsed.ec != std::errc () || parsed.ptr != end) {
	return std::nullopt;
    }

    for (size_t index = 0; index < graph.parameters.size (); index++) {
	if (graph.parameters[index].id == id) {
	    return index;
	}
    }

    return std::nullopt;
}

std::optional<size_t> machineTargetOf (const PuppetStateMachine& machine, const std::string& name) {
    for (size_t index = 0; index < machine.targets.size (); index++) {
	if (machine.targets[index].name == name) {
	    return index;
	}
    }

    return std::nullopt;
}

// requestTarget (name, {policy: "queue" | "force", blend}): false for an unknown target, a policy WE doesn't know
// or a blend that is not a finite number >= 0; without a blend the transitions' own blend times
bool requestMachineTarget (
    const v8::FunctionCallbackInfo<v8::Value>& info, const PuppetRig& rig, const PuppetStateMachine& definition
) {
    auto* isolate = info.GetIsolate ();
    const auto context = isolate->GetCurrentContext ();

    if (info.Length () < 1 || !info[0]->IsString ()) {
	return false;
    }

    const auto target = machineTargetOf (definition, JS::toString (isolate, info[0]));
    if (!target.has_value ()) {
	return false;
    }

    bool force = false;
    float blend = -1.0f;

    // options that are not an object count as none (live WE: requestTarget ('toC', 5) is a queued request)
    if (info.Length () > 1 && info[1]->IsObject ()) {
	const auto options = info[1].As<v8::Object> ();
	const auto policy = JS::get (context, options, "policy");

	if (policy->IsString ()) {
	    const auto text = JS::toString (isolate, policy);
	    if (text == "force") {
		force = true;
	    } else if (text != "queue") {
		return false;
	    }
	} else if (!policy->IsUndefined () && !policy->IsNull ()) {
	    return false;
	}

	const auto value = JS::get (context, options, "blend");

	if (value->IsNumber ()) {
	    blend = static_cast<float> (value.As<v8::Number> ()->Value ());
	    if (!std::isfinite (blend) || blend < 0.0f) {
		return false;
	    }
	} else if (!value->IsUndefined () && !value->IsNull ()) {
	    return false;
	}
    }

    // a getter of the options is free to add and remove layers
    auto* clock = animationLayerOf (info).clock;
    if (clock == nullptr || !clock->machine.has_value ()) {
	return false;
    }

    // the layer's clock is the machine's player: what scripts did to it goes in, a state change shows there right away
    constexpr uint32_t scripted = LayerPaused | LayerStopped;
    auto& player = clock->machine->player ();
    player.time = clock->time;
    player.flags = (player.flags & ~scripted) | (clock->flags & scripted);

    const bool taken
	= clock->machine->request (rig.animationGraph, rig.clips, static_cast<uint32_t> (*target), force, blend);

    clock->time = player.time;
    clock->flags = (clock->flags & ~LayerStopped) | (player.flags & LayerStopped);
    return taken;
}

PuppetMachineLayer* machineOf (PuppetActiveAnimation* layer) {
    return layer != nullptr && layer->machine.has_value () ? &*layer->machine : nullptr;
}

PuppetBlendValues* blendValuesOf (PuppetActiveAnimation* layer) {
    if (auto* machine = machineOf (layer); machine != nullptr) {
	return &machine->values;
    }

    return layer != nullptr && layer->blendPlayer.blend >= 0 ? &layer->blendValues : nullptr;
}

v8::Local<v8::Array> nameArray (v8::Isolate* isolate, const std::vector<std::string>& names) {
    const auto context = isolate->GetCurrentContext ();
    auto array = v8::Array::New (isolate, static_cast<int> (names.size ()));

    for (size_t index = 0; index < names.size (); index++) {
	std::ignore = array->Set (context, static_cast<uint32_t> (index), JS::string (isolate, names[index]));
    }

    return array;
}

// WE 2.9's state machine and blend parameter calls; a layer without a machine answers false / nothing
void animation_layer_graph_call (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto* isolate = info.GetIsolate ();
    const auto [object, serial, clock] = animationLayerOf (info);
    auto* rig = object == nullptr ? nullptr : animationRig (*object);
    // what WE answers when there is nothing to say: false, an empty string or an empty array (live WE)
    if (call == LayerGetTarget || call == LayerGetState) {
	info.GetReturnValue ().Set (JS::string (isolate, ""));
    } else if (call == LayerGetAvailableTargetRequests) {
	info.GetReturnValue ().Set (v8::Array::New (isolate));
    } else if (call != LayerGetBlendParameter) {
	info.GetReturnValue ().Set (false);
    }

    if (clock == nullptr || rig == nullptr) {
	return;
    }

    const auto& graph = rig->animationGraph;
    auto* machine = machineOf (clock);
    auto* values = blendValuesOf (clock);
    const auto parameter = [&] () -> std::optional<size_t> {
	if (values == nullptr || info.Length () < 1) {
	    return std::nullopt;
	}

	const auto found = blendParameterOf (graph, JS::toString (isolate, info[0]));
	// the name's toString () is free to add and remove layers
	values = blendValuesOf (animationLayerOf (info).clock);
	return found.has_value () && values != nullptr && *found < values->values.size () ? found : std::nullopt;
    };

    switch (call) {
	case LayerRequestTarget:
	    if (machine != nullptr) {
		info.GetReturnValue ().Set (requestMachineTarget (info, *rig, machine->machine (graph)));
	    }
	    return;
	case LayerGetTarget:
	    if (machine != nullptr) {
		info.GetReturnValue ().Set (
		    JS::string (isolate, machine->machine (graph).targets[machine->target ()].name)
		);
	    }
	    return;
	case LayerGetState:
	    if (machine != nullptr) {
		const auto& states = machine->machine (graph).states;
		info.GetReturnValue ().Set (JS::string (isolate, states[static_cast<size_t> (machine->state ())].name));
	    }
	    return;
	case LayerGetAvailableTargetRequests:
	    {
		if (machine == nullptr) {
		    return;
		}

		const auto& definition = machine->machine (graph);
		int32_t state = machine->state ();

		if (info.Length () > 0 && !info[0]->IsUndefined ()) {
		    const auto target = machineTargetOf (definition, JS::toString (isolate, info[0]));
		    if (!target.has_value ()) {
			return;
		    }
		    state = definition.targets[*target].entryState;
		    machine = machineOf (animationLayerOf (info).clock);

		    if (machine == nullptr) {
			return;
		    }
		}

		std::vector<std::string> names;
		for (const auto target : machine->availableTargets (graph, state)) {
		    names.push_back (definition.targets[target].name);
		}

		info.GetReturnValue ().Set (nameArray (isolate, names));
		return;
	    }
	case LayerSetBlendParameter:
	    {
		const auto index = parameter ();
		if (index.has_value () && info.Length () > 1 && info[1]->IsNumber ()) {
		    const auto value = static_cast<float> (info[1].As<v8::Number> ()->Value ());
		    info.GetReturnValue ().Set (values->set (graph, *index, value));
		}
		return;
	    }
	case LayerGetBlendParameter:
	    {
		const auto index = parameter ();
		if (!index.has_value ()) {
		    isolate->ThrowException (
			v8::Exception::Error (
			    JS::string (isolate, "Blend parameter does not exist on this animation layer.")
			)
		    );
		    return;
		}
		info.GetReturnValue ().Set (static_cast<double> (values->values[*index]));
		return;
	    }
	case LayerResetBlendParameter:
	    {
		const auto index = parameter ();
		if (index.has_value ()) {
		    values->set (graph, *index, graph.parameters[*index].defaultValue);
		    info.GetReturnValue ().Set (true);
		}
		return;
	    }
	case LayerResetBlendParameters:
	    if (values != nullptr) {
		for (size_t index = 0; index < values->values.size (); index++) {
		    values->set (graph, index, graph.parameters[index].defaultValue);
		}
		info.GetReturnValue ().Set (true);
	    }
	    return;
	default:
	    return;
    }
}

// getAnimation on an animation layer's own properties, by animation or property name
void animation_layer_get_animation (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& engine = engineOf (info);
    const auto [object, serial, clock] = animationLayerOf (info);
    std::string name;

    if (object == nullptr) {
	return;
    }

    if (info.Length () > 0 && info[0]->IsString ()) {
	name = JS::toString (info.GetIsolate (), info[0]);
    } else if (engine.getRunningModule () != nullptr) {
	name = engine.getRunningModule ()->propertyName;
    }

    v8::Local<v8::Value> animation;

    if (engine
	    .findAnimation (name, WallpaperEngine::Scripting::Adapters::animationLayerGroup (object->getId (), serial))
	    .ToLocal (&animation)) {
	info.GetReturnValue ().Set (animation);
    }
}
}

std::string WallpaperEngine::Scripting::Adapters::animationLayerGroup (int objectId, size_t serial) {
    return "animationlayer" + std::to_string (objectId) + "[" + std::to_string (serial) + "]";
}

v8::Local<v8::Value> WallpaperEngine::Scripting::Adapters::makeAnimationLayerHandle (
    ScriptEngine& engine, ScriptableObject& object, size_t serial
) {
    auto* isolate = engine.getIsolate ();
    const auto context = engine.getContext ();
    const v8::Local<v8::Object> handle = v8::Object::New (isolate);
    const auto data = JS::data (
	isolate,
	{ JS::external (isolate, engine.getAdapters ().object->layerOf (object).handle),
	  v8::Number::New (isolate, static_cast<double> (serial)) }
    );

    const auto method = [&] (const char* name, v8::FunctionCallback callback, int length) {
	JS::set (context, handle, name, JS::function (context, callback, data, length));
    };
    const auto accessor = [&] (const char* name, v8::FunctionCallback getter, v8::FunctionCallback setter) {
	handle->SetAccessorProperty (
	    JS::name (isolate, name), JS::function (context, getter, data),
	    setter == nullptr ? v8::Local<v8::Function> () : JS::function (context, setter, data, 1)
	);
    };

    method ("play", JS::bind<animation_layer_call, LayerPlay>, 0);
    method ("pause", JS::bind<animation_layer_call, LayerPause>, 0);
    method ("stop", JS::bind<animation_layer_call, LayerStop>, 0);
    method ("isPlaying", JS::bind<animation_layer_call, LayerIsPlaying>, 0);
    method ("getFrame", JS::bind<animation_layer_call, LayerGetFrame>, 0);
    method ("setFrame", JS::bind<animation_layer_call, LayerSetFrame>, 1);
    method ("addEndedCallback", JS::bind<animation_layer_call, LayerAddEndedCallback>, 1);
    method ("requestTarget", JS::bind<animation_layer_graph_call, LayerRequestTarget>, 2);
    method ("getTarget", JS::bind<animation_layer_graph_call, LayerGetTarget>, 0);
    method ("getState", JS::bind<animation_layer_graph_call, LayerGetState>, 0);
    method ("getAvailableTargetRequests", JS::bind<animation_layer_graph_call, LayerGetAvailableTargetRequests>, 1);
    method ("setBlendParameter", JS::bind<animation_layer_graph_call, LayerSetBlendParameter>, 2);
    method ("getBlendParameter", JS::bind<animation_layer_graph_call, LayerGetBlendParameter>, 1);
    method ("resetBlendParameter", JS::bind<animation_layer_graph_call, LayerResetBlendParameter>, 1);
    method ("resetBlendParameters", JS::bind<animation_layer_graph_call, LayerResetBlendParameters>, 0);
    accessor ("fps", JS::bind<animation_layer_call, LayerGetFps>, nullptr);
    accessor ("frameCount", JS::bind<animation_layer_call, LayerGetFrameCount>, nullptr);
    accessor ("duration", JS::bind<animation_layer_call, LayerGetDuration>, nullptr);
    accessor ("name", JS::bind<animation_layer_call, LayerGetName>, nullptr);
    accessor (
	"visible", JS::bind<animation_layer_call, LayerGetVisible>, JS::bind<animation_layer_call, LayerSetVisible>
    );
    accessor ("rate", JS::bind<animation_layer_call, LayerGetRate>, JS::bind<animation_layer_call, LayerSetRate>);
    accessor ("blend", JS::bind<animation_layer_call, LayerGetBlend>, JS::bind<animation_layer_call, LayerSetBlend>);
    accessor (
	"additive", JS::bind<animation_layer_flag<&PuppetActiveAnimation::additive>, 0>,
	JS::bind<animation_layer_flag<&PuppetActiveAnimation::additive>, 1>
    );
    accessor (
	"blendin", JS::bind<animation_layer_flag<&PuppetActiveAnimation::blendIn>, 0>,
	JS::bind<animation_layer_flag<&PuppetActiveAnimation::blendIn>, 1>
    );
    accessor (
	"blendout", JS::bind<animation_layer_flag<&PuppetActiveAnimation::blendOut>, 0>,
	JS::bind<animation_layer_flag<&PuppetActiveAnimation::blendOut>, 1>
    );
    accessor (
	"blendtime", JS::bind<animation_layer_call, LayerGetBlendTime>,
	JS::bind<animation_layer_call, LayerSetBlendTime>
    );
    method ("getAnimation", animation_layer_get_animation, 0);

    handle
	->SetPrivate (
	    context, animationLayerSerialKey (isolate), v8::Number::New (isolate, static_cast<double> (serial))
	)
	.Check ();

    return handle;
}

namespace {
enum ImageAnimationLayerCall {
    GetAnimationLayerCount,
    GetAnimationLayer,
    CreateAnimationLayer,
    PlaySingleAnimation,
    DestroyAnimationLayer,
};

// scenescript64 hands objects over as JSON text; a string in the config slot is parsed as JSON text too
WallpaperEngine::Data::JSON::JSON
animationLayerArgument (v8::Isolate* isolate, v8::Local<v8::Value> value, bool parseStrings) {
    using WallpaperEngine::Data::JSON::JSON;

    if (value->IsString () && !parseStrings) {
	return JSON (JS::toString (isolate, value));
    }

    std::string text;

    if (value->IsString ()) {
	text = JS::toString (isolate, value);
    } else if (value->IsObject ()) {
	const v8::TryCatch tryCatch (isolate);
	v8::Local<v8::String> json;

	if (v8::JSON::Stringify (isolate->GetCurrentContext (), value).ToLocal (&json)) {
	    text = JS::toString (isolate, json);
	}
    }

    return JSON::parse (text, nullptr, false);
}

// IImageLayer animation layer calls: get, count, create, playSingle (create + removed once it ends) and destroy
void layer_animation_layer_call (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto* isolate = info.GetIsolate ();
    auto& engine = engineOf (info);
    const auto context = engine.getContext ();
    auto* object = layerObject (info.GetIsolate (), info.Data ());
    auto* rig = object == nullptr ? nullptr : animationRig (*object);
    const auto handleFor = [&] (std::optional<size_t> serial) -> v8::Local<v8::Value> {
	return serial.has_value () ? makeAnimationLayerHandle (engine, *object, *serial)
				   : v8::Null (isolate).As<v8::Value> ();
    };

    switch (call) {
	case GetAnimationLayerCount:
	    info.GetReturnValue ().Set (rig == nullptr ? 0 : static_cast<int32_t> (rig->getLayerCount ()));
	    return;
	case GetAnimationLayer:
	    info.GetReturnValue ().SetNull ();

	    if (rig == nullptr || info.Length () < 1) {
		return;
	    }
	    // an int32 only: 0.5, -0, NaN and big numbers find nothing (live WE, api_cases.py animlayer)
	    if (info[0]->IsInt32 ()) {
		info.GetReturnValue ().Set (
		    handleFor (rig->getLayerAt (info[0]->IntegerValue (context).FromMaybe (-1)))
		);
	    } else if (info[0]->IsString ()) {
		info.GetReturnValue ().Set (handleFor (rig->findLayerByName (JS::toString (isolate, info[0]))));
	    }
	    return;
	case CreateAnimationLayer:
	case PlaySingleAnimation:
	    {
		info.GetReturnValue ().SetNull ();

		if (rig == nullptr || info.Length () < 1) {
		    return;
		}

		const auto animation = animationLayerArgument (isolate, info[0], false);
		const auto config = info.Length () > 1 ? animationLayerArgument (isolate, info[1], true)
						       : WallpaperEngine::Data::JSON::JSON ();

		const auto serial = rig->createLayer (
		    animation, config, call == PlaySingleAnimation, object->getScene ().getScene ().project
		);

		// through the scene loader's property handler, scripts included
		if (const auto* layer = serial.has_value () ? rig->findLayer (*serial) : nullptr; layer != nullptr) {
		    object->registerAnimationLayerProperties (*serial, *layer->layer);
		}

		info.GetReturnValue ().Set (handleFor (serial));
		return;
	    }
	case DestroyAnimationLayer:
	    {
		info.GetReturnValue ().Set (false);

		if (rig == nullptr || info.Length () < 1) {
		    return;
		}
		if (info[0]->IsNumber ()) {
		    const auto serial = rig->getLayerAt (info[0]->IntegerValue (context).FromMaybe (-1));
		    info.GetReturnValue ().Set (serial.has_value () && rig->destroyLayer (*serial));
		} else if (info[0]->IsString ()) {
		    info.GetReturnValue ().Set (rig->destroyLayersByName (JS::toString (isolate, info[0])));
		} else if (info[0]->IsObject ()) {
		    v8::Local<v8::Value> serial;
		    if (!info[0]
			     .As<v8::Object> ()
			     ->GetPrivate (context, animationLayerSerialKey (isolate))
			     .ToLocal (&serial)) {
			return;
		    }
		    info.GetReturnValue ().Set (
			serial->IsNumber ()
			&& rig->destroyLayer (static_cast<size_t> (serial->IntegerValue (context).FromMaybe (0)))
		    );
		}
		return;
	    }
	default:
	    return;
    }
}

// scripts call this on image layers whose material is a video (mp4 texture), everything else gets null
void video_texture_call (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto* layer = layerFor (info.GetIsolate (), info.Data ());

    info.GetReturnValue ().SetNull ();

    if (layer != nullptr && videoPlayerOf (*layer) != nullptr) {
	info.GetReturnValue ().Set (engineOf (info).getAdapters ().object->videoTexture (*layer));
    }
}

enum BoneCall {
    GetBoneCount,
    GetBoneTransform,
    SetBoneTransform,
    GetLocalBoneTransform,
    SetLocalBoneTransform,
    GetLocalBoneAngles,
    SetLocalBoneAngles,
    GetLocalBoneOrigin,
    SetLocalBoneOrigin,
    GetBoneIndex,
    GetBoneParentIndex,
    ApplyBonePhysicsImpulse,
    ResetBonePhysicsSimulation,
};

// getLocalBoneAngles, on WE's row-major floats
glm::vec3 localBoneAngles (const glm::mat4& local) {
    const float* m = glm::value_ptr (local);
    const float z = std::atan2 (m[1], m[0]);
    const float y = std::atan2 (-m[2], std::sqrt (m[6] * m[6] + m[10] * m[10]));
    const float sz = std::sin (z);
    const float cz = std::cos (z);
    const float x = std::atan2 (sz * m[8] - cz * m[9], cz * m[5] - sz * m[4]);

    return { x, y, z };
}

// setLocalBoneAngles: the rotation rows are replaced, scale dropped, the origin kept
void setLocalBoneAngles (glm::mat4& local, const glm::vec3& angles) {
    const float cx = std::cos (angles.x), sx = std::sin (angles.x);
    const float cy = std::cos (angles.y), sy = std::sin (angles.y);
    const float cz = std::cos (angles.z), sz = std::sin (angles.z);
    float* m = glm::value_ptr (local);

    m[0] = cy * cz;
    m[1] = cy * sz;
    m[2] = -sy;
    m[3] = 0.0f;
    m[4] = sy * cz * sx - cx * sz;
    m[5] = sy * sz * sx + cx * cz;
    m[6] = sx * cy;
    m[7] = 0.0f;
    m[8] = cx * cz * sy + sx * sz;
    m[9] = cx * sz * sy - sx * cz;
    m[10] = cx * cy;
    m[11] = 0.0f;
}

// what a bone call returns when the method leaves its result alone is the dispatcher's initial value for the return
// type: identity Mat4, zero Vec3, 0
void bone_unset (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto& engine = engineOf (info);

    switch (call) {
	case GetBoneCount:
	    info.GetReturnValue ().Set (0);
	    return;
	// both index lookups write -1 before looking at the layer
	case GetBoneIndex:
	case GetBoneParentIndex:
	    info.GetReturnValue ().Set (-1);
	    return;
	case GetBoneTransform:
	case GetLocalBoneTransform:
	    info.GetReturnValue ().Set (makeMat4 (engine, glm::mat4 (1.0f)));
	    return;
	case GetLocalBoneAngles:
	case GetLocalBoneOrigin:
	    info.GetReturnValue ().Set (makeVec3 (engine, glm::vec3 (0.0f)));
	    return;
	default:
	    return;
    }
}

int resolve_bone (CImage& image, const std::optional<int>& index, const std::string& name) {
    if (index.has_value ()) {
	return *index;
    }

    return !name.empty () ? image.findPuppetBone (name) : -1;
}

void bone_pose_call (const v8::FunctionCallbackInfo<v8::Value>& info, CImage& imageRef, int bone, int call) {
    auto& engine = engineOf (info);
    const auto context = engine.getContext ();
    auto* image = &imageRef;
    const auto value = info[1];

    switch (call) {
	case GetBoneTransform:
	    info.GetReturnValue ().Set (makeMat4 (engine, image->getPuppetBoneTransform (bone)));
	    break;
	case SetBoneTransform:
	    image->setPuppetBoneTransform (bone, readMat4 (context, value));
	    break;
	case GetLocalBoneTransform:
	    info.GetReturnValue ().Set (makeMat4 (engine, image->getPuppetLocalBoneTransform (bone)));
	    break;
	case SetLocalBoneTransform:
	    image->setPuppetLocalBoneTransform (bone, readMat4 (context, value));
	    break;
	case GetLocalBoneAngles:
	    info.GetReturnValue ().Set (makeVec3 (engine, localBoneAngles (image->getPuppetLocalBoneTransform (bone))));
	    break;
	case SetLocalBoneAngles:
	    {
		glm::mat4 local = image->getPuppetLocalBoneTransform (bone);
		setLocalBoneAngles (local, readVec3 (context, value));
		image->setPuppetLocalBoneTransform (bone, local);
		break;
	    }
	case GetLocalBoneOrigin:
	    info.GetReturnValue ().Set (makeVec3 (engine, glm::vec3 (image->getPuppetLocalBoneTransform (bone)[3])));
	    break;
	case SetLocalBoneOrigin:
	    {
		// floats 12..14, the rest stays
		glm::mat4 local = image->getPuppetLocalBoneTransform (bone);
		local[3] = glm::vec4 (readVec3 (context, value), local[3].w);
		image->setPuppetLocalBoneTransform (bone, local);
		break;
	    }
	default:
	    break;
    }
}

// thisLayer bone calls (wallpaper64 2.8.42 image methods). A bone is an index or a name, see
// indexOrNameArgument
void bone_call (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto& engine = engineOf (info);
    const auto context = engine.getContext ();
    auto* image = imageOf (info.GetIsolate (), info.Data ());

    if (image == nullptr) {
	bone_unset (info, call);
	return;
    }

    const auto& bones = image->getPuppetBones ();
    const int count = static_cast<int> (bones.size ());

    if (count == 0) {
	bone_unset (info, call);
	return;
    }

    if (call == GetBoneCount) {
	info.GetReturnValue ().Set (count);
	return;
    }

    const auto [index, name] = indexOrNameArgument (info.GetIsolate (), info[0]);

    if (call == GetBoneIndex) {
	// names only (flag 0x200): an index becomes a string the lookup won't find, an empty name finds nothing
	if (index.has_value () || name.empty ()) {
	    bone_unset (info, call);
	    return;
	}

	info.GetReturnValue ().Set (image->findPuppetBone (name));
	return;
    }

    if (call == GetBoneParentIndex) {
	// by name the first bone of that name that has a parent
	for (int bone = 0; bone < count; bone++) {
	    const bool matches = index.has_value () ? bone == *index : !name.empty () && bones[bone].name == name;

	    if (matches && bones[bone].parent != -1) {
		info.GetReturnValue ().Set (bones[bone].parent);
		return;
	    }
	}

	bone_unset (info, call);
	return;
    }

    if (call == ApplyBonePhysicsImpulse || call == ResetBonePhysicsSimulation) {
	// without a bone every one of them is meant (2.8: the first)
	const bool all = !index.has_value () && name.empty ();
	const int first = all ? 0 : resolve_bone (*image, index, name);
	const int last = all ? count - 1 : first;

	for (int bone = first; bone >= 0 && bone <= last; bone++) {
	    if (call == ResetBonePhysicsSimulation) {
		image->resetPuppetBonePhysics (bone);
	    } else {
		image->applyPuppetBonePhysicsImpulse (bone, readVec3 (context, info[1]), readVec3 (context, info[2]));
	    }
	}
	return;
    }

    const int bone = resolve_bone (*image, index, name);

    if (bone < 0 || bone >= count) {
	bone_unset (info, call);
	return;
    }

    if (!image->hasPuppetPose ()) {
	bone_unset (info, call);
	return;
    }

    bone_pose_call (info, *image, bone, call);
}

// IObject.getAnimation: by name, or without a string the property whose script runs,
// among this layer's animated properties (engine slot 15). undefined when there is none
void get_animation_call (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& engine = engineOf (info);
    auto* object = layerObject (info.GetIsolate (), info.Data ());
    std::string name;

    if (object == nullptr) {
	return;
    }

    if (info[0]->IsString ()) {
	name = JS::toString (info.GetIsolate (), info[0]);
    }

    if (name.empty () && engine.getRunningModule () != nullptr) {
	name = engine.getRunningModule ()->propertyName;
    }

    v8::Local<v8::Value> animation;

    if (engine.findAnimation (name, object->getId ()).ToLocal (&animation)) {
	info.GetReturnValue ().Set (animation);
    }
}

void texture_animation_call (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto* layer = layerFor (info.GetIsolate (), info.Data ());

    info.GetReturnValue ().SetNull ();

    if (layer != nullptr && layer->object != nullptr && layer->object->is<CImage> ()) {
	info.GetReturnValue ().Set (engineOf (info).getAdapters ().object->textureAnimation (*layer));
    }
}

enum TransformCall {
    GetTransformMatrix,
    RotateObjectSpace,
    LookAt,
    LookAtYaw,
    LookAtSmooth,
    LookAtYawSmooth,
    GetAttachmentIndex,
    GetAttachmentMatrix,
    GetAttachmentOrigin,
    GetAttachmentAngles,
};

// vtable slot 16 of WE's objects: images move by their alignment, text by its anchor, the rest is the base world
glm::mat4 layerWorld (const ScriptableObject& object) {
    using namespace WallpaperEngine::Render::Objects;

    if (object.is<CImage> ()) {
	return object.as<CImage> ()->worldMatrix ();
    }

    if (object.is<CText> ()) {
	return object.as<CText> ()->worldMatrix ();
    }

    return object.getScene ().objectWorldMatrix (object.getObject ());
}

// renderable +752. Uses the data model since scripted properties can update from the ScriptableObject constructor
std::optional<glm::vec2> renderableSize (const ScriptableObject& object) {
    const auto& model = object.getObject ();

    if (model.is<Image> ()) {
	// the layer constructor starts the size at 1 x 1, a missing key leaves it there
	const glm::vec2 size = model.as<Image> ()->size;

	return size == glm::vec2 (0.0f) ? glm::vec2 (1.0f) : size;
    }

    if (const auto* text = dynamic_cast<const CText*> (&object); text != nullptr) {
	return text->measuredSize ();
    }

    if (model.is<Text> ()) {
	return glm::vec2 (2.0f);
    }

    return std::nullopt;
}

// puppet images and models have attachment points (slots 14/15), every other object has none
const WallpaperEngine::Render::Objects::PuppetRig* layerRig (const ScriptableObject& object) {
    if (object.is<CImage> ()) {
	return &object.as<CImage> ()->getRig ();
    }

    if (object.is<CMesh> ()) {
	return &object.as<CMesh> ()->getRig ();
    }

    return nullptr;
}

// the object's rotation matrix (+332) as WE builds it from the angles, WE's rows in m[row * 3 + column]
std::array<float, 9> rotationRows (const glm::vec3& angles) {
    glm::mat4 rotation (1.0f);
    setLocalBoneAngles (rotation, angles);
    const float* m = glm::value_ptr (rotation);

    return { m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10] };
}

// back to angles the way WE does it, the same atan2s as getLocalBoneAngles
glm::vec3 rowsToAngles (const std::array<float, 9>& m) {
    glm::mat4 rotation (1.0f);
    float* floats = glm::value_ptr (rotation);

    for (int row = 0; row < 3; row++) {
	for (int column = 0; column < 3; column++) {
	    floats[row * 4 + column] = m[row * 3 + column];
	}
    }

    return localBoneAngles (rotation);
}

// lookAt/lookAtYaw: WE builds a right handed view matrix, the angles are read off its transpose. Anything but a camera
// turns its back to the target, the eye is the object's origin
std::optional<glm::mat3> lookAtRotation (
    const ScriptableObject& object, const glm::vec3& origin, const glm::vec3& direction, const glm::vec3& up
) {
    if (glm::dot (direction, direction) <= 1.1920929e-7f) {
	return std::nullopt;
    }

    const bool camera = object.is<WallpaperEngine::Render::Objects::CCamera> ();
    const glm::vec3 target = camera ? origin + direction : origin - direction;

    return glm::mat3 (glm::transpose (glm::lookAtRH (origin, target, up)));
}

std::optional<glm::vec3> lookAtAngles (
    const ScriptableObject& object, const glm::vec3& origin, const glm::vec3& direction, const glm::vec3& up
) {
    const auto rotation = lookAtRotation (object, origin, direction, up);

    return rotation ? std::optional (localBoneAngles (glm::mat4 (*rotation))) : std::nullopt;
}

// lookAtSmooth / lookAtYawSmooth (WE 2.9): turn from the rotation the angles give towards the look-at one by at most
// turnSpeed degrees a second of frame time, all the way when that covers the rest
std::optional<glm::vec3>
smoothLookAt (const glm::vec3& angles, const glm::mat3& target, float turnSpeed, float frameTime) {
    if (!(turnSpeed > 0.0f) || !(frameTime > 0.0f)) {
	return std::nullopt;
    }

    glm::mat4 current (1.0f);
    setLocalBoneAngles (current, angles);

    const glm::quat from = glm::quat_cast (glm::mat3 (current));
    const glm::quat to = glm::quat_cast (target);
    const float rest = std::acos (std::min (1.0f, std::max (0.0f, std::fabs (glm::dot (from, to))))) * 2.0f;
    const float step = turnSpeed * 0.017453292f * frameTime;

    if (!(step < rest)) {
	return localBoneAngles (glm::mat4 (target));
    }

    return localBoneAngles (
	glm::mat4 (glm::mat3_cast (glm::normalize (Render::Objects::quatSlerp (from, to, step / rest))))
    );
}

// a layer object, list index or name; an unknown name is read as an id
const CObject* layerArgument (ScriptEngine& engine, v8::Local<v8::Value> value) {
    auto& scene = engine.getScene ();
    const CObject* layer = engine.getAdapters ().object->getObject (value);

    if (value->IsInt32 ()) {
	if (const auto* at = scene.getLayerAt (static_cast<uint32_t> (value.As<v8::Int32> ()->Value ()));
	    at != nullptr) {
	    layer = at;
	}
    } else if (value->IsString ()) {
	const std::string name = JS::toString (engine.getIsolate (), value);

	for (const auto* candidate : scene.getObjectsByRenderOrder ()) {
	    if (candidate->getName () == name && candidate->is<ScriptableObject> ()
		&& !scene.isPendingDestroy (*candidate)) {
		layer = candidate;
		break;
	    }
	}

	if (layer == nullptr) {
	    const auto* byId = scene.getLayerById (std::strtol (name.c_str (), nullptr, 10));
	    layer = byId != nullptr && byId->is<ScriptableObject> () ? byId : nullptr;
	}
    }

    return layer;
}

void set_parent_call (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& engine = engineOf (info);
    auto* object = layerObject (info.GetIsolate (), info.Data ());

    if (object == nullptr) {
	return;
    }

    auto* isolate = info.GetIsolate ();
    auto& scene = engine.getScene ();
    const CObject* parent = layerArgument (engine, info[0]);

    const bool adjust = (info[1]->IsBoolean () && info[1]->IsTrue ()) || (info[2]->IsBoolean () && info[2]->IsTrue ());
    int attachment = -1;

    if (parent != nullptr && info[1]->IsInt32 ()) {
	attachment = info[1].As<v8::Int32> ()->Value ();
    } else if (parent != nullptr && info[1]->IsString ()) {
	const auto* scriptable = dynamic_cast<const ScriptableObject*> (parent);
	const auto* rig = scriptable != nullptr ? layerRig (*scriptable) : nullptr;

	attachment = rig != nullptr ? rig->findAttachment (JS::toString (isolate, info[1])) : -1;
    }

    if (!scene.setObjectParent (*object, parent, attachment, adjust)) {
	isolate->ThrowException (v8::Exception::Error (JS::string (isolate, "Invalid parent configuration.")));
    }
}

// thisLayer transform and attachment calls (wallpaper64 2.8.42 object methods). Matrices follow
// the bone calls: glm column-vector, the same 16 floats as WE's row-vector ones
void transform_call (const v8::FunctionCallbackInfo<v8::Value>& info, int call) {
    auto& engine = engineOf (info);
    const auto context = engine.getContext ();
    auto* object = layerObject (info.GetIsolate (), info.Data ());

    if (object == nullptr) {
	return;
    }

    auto* angles = object->tryGetProperty ("angles");
    const auto setAngles = [angles] (const glm::vec3& value) {
	if (angles != nullptr) {
	    angles->update (value, DynamicValue::UpdateSource::Script);
	}
    };

    switch (call) {
	case GetTransformMatrix:
	    info.GetReturnValue ().Set (makeMat4 (engine, layerWorld (*object)));
	    return;
	case RotateObjectSpace:
	    {
		// z, y, then x, each an axis-angle rotation in front of the rotation rows
		const glm::vec3 rotation = readVec3 (context, info[0]);
		auto m = rotationRows (angles != nullptr ? angles->getVec3 () : glm::vec3 (0.0f));

		for (const int axis : { 2, 1, 0 }) {
		    glm::vec3 a (0.0f);
		    a[axis] = 1.0f;
		    const float c = std::cos (rotation[axis]);
		    const float sn = std::sin (rotation[axis]);
		    const float t = 1.0f - c;
		    const float r[9] = {
			t * a.x * a.x + c,        t * a.x * a.y + a.z * sn, t * a.x * a.z - a.y * sn,
			t * a.x * a.y - a.z * sn, t * a.y * a.y + c,        t * a.y * a.z + a.x * sn,
			t * a.x * a.z + a.y * sn, t * a.y * a.z - a.x * sn, t * a.z * a.z + c,
		    };
		    std::array<float, 9> rotated {};

		    for (int row = 0; row < 3; row++) {
			for (int column = 0; column < 3; column++) {
			    rotated[row * 3 + column] = r[row * 3] * m[column] + r[row * 3 + 1] * m[3 + column]
				+ r[row * 3 + 2] * m[6 + column];
			}
		    }

		    m = rotated;
		}

		setAngles (rowsToAngles (m));
		return;
	    }
	case LookAt:
	case LookAtYaw:
	    {
		// a missing up (flag below 0) is +y, the dispatcher's zero vector for a missing center
		const glm::vec3 origin = object->getObject ().origin->value->getVec3 ();
		const glm::vec3 up = info[1]->IsObject () ? readVec3 (context, info[1]) : glm::vec3 (0.0f, 1.0f, 0.0f);
		glm::vec3 direction = readVec3 (context, info[0]) - origin;

		// the yaw version drops the part along up, which it doesn't normalize
		if (call == LookAtYaw) {
		    direction -= up * glm::dot (up, direction);
		}

		if (const auto result = lookAtAngles (*object, origin, direction, up)) {
		    setAngles (*result);
		}

		return;
	    }
	case LookAtSmooth:
	case LookAtYawSmooth:
	    {
		// (target, turnSpeed = 360 degrees a second, up = +y); live WE 2.9 takes a turn speed that is no number
		// as the default, only numbers are checked
		const float turnSpeed
		    = info[1]->IsNumber () ? static_cast<float> (info[1].As<v8::Number> ()->Value ()) : 360.0f;

		if (!std::isfinite (turnSpeed) || turnSpeed < 0.0f) {
		    info.GetIsolate ()->ThrowException (
			v8::Exception::Error (
			    JS::string (info.GetIsolate (), "Turn speed must be a finite non-negative number.")
			)
		    );
		    return;
		}

		const glm::vec3 origin = object->getObject ().origin->value->getVec3 ();
		const glm::vec3 up = info[2]->IsObject () ? readVec3 (context, info[2]) : glm::vec3 (0.0f, 1.0f, 0.0f);
		glm::vec3 direction = readVec3 (context, info[0]) - origin;

		if (call == LookAtYawSmooth) {
		    direction -= up * glm::dot (up, direction);
		}

		const auto target = lookAtRotation (*object, origin, direction, up);

		if (!target.has_value ()) {
		    return;
		}

		if (const auto result = smoothLookAt (
			angles != nullptr ? angles->getVec3 () : glm::vec3 (0.0f), *target, turnSpeed,
			object->getScene ().getDeltaTime ()
		    )) {
		    setAngles (*result);
		}

		return;
	    }
	case GetAttachmentIndex:
	    {
		// names only (flag 0x200), the base slot 14 is -1
		const auto* rig = layerRig (*object);
		const std::string name
		    = info[0]->IsString () ? JS::toString (info.GetIsolate (), info[0]) : std::string ();

		info.GetReturnValue ().Set (rig != nullptr ? rig->findAttachment (name) : -1);
		return;
	    }
	default:
	    break;
    }

    // the attachment point (identity when there is none) in front of the world
    const auto [index, name] = indexOrNameArgument (info.GetIsolate (), info[0]);
    glm::mat4 attachment (1.0f);

    if (const auto* rig = layerRig (*object)) {
	if (const auto point = rig->attachmentMatrix (index.has_value () ? *index : rig->findAttachment (name))) {
	    attachment = *point;
	}
    }

    const glm::mat4 matrix = layerWorld (*object) * attachment;

    switch (call) {
	case GetAttachmentMatrix:
	    info.GetReturnValue ().Set (makeMat4 (engine, matrix));
	    return;
	case GetAttachmentOrigin:
	    info.GetReturnValue ().Set (makeVec3 (engine, glm::vec3 (matrix[3])));
	    return;
	case GetAttachmentAngles:
	    info.GetReturnValue ().Set (makeVec3 (engine, localBoneAngles (matrix) * Maths::RAD_TO_DEG));
	    return;
	default:
	    return;
    }
}

// in WE's y up world, with the perspective layer camera or camera parallax
glm::mat4 layerViewProjection (const ScriptableObject& object) {
    const auto& scene = object.getScene ();
    const auto& perspective = object.getObject ().perspective;
    glm::mat4 viewProjection = scene.getWorldViewProjection (perspective != nullptr && perspective->value->getBool ());

    if (!scene.getCamera ().isPerspective () && scene.getScene ().camera.parallax.enabled->value->getBool ()) {
	const glm::vec2 offset = scene.getParallaxOffset (object.getObject ());
	viewProjection = glm::translate (viewProjection, glm::vec3 (offset.x, -offset.y, 0.0f));
    }

    return viewProjection;
}

// the other layer's attachment point and a point 100 units along its x go to the screen and back onto
// this layer's plane. Returns a Mat3 of texture direction and position
void transform_attachment_to_texture_call (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto& engine = engineOf (info);
    auto* object = layerObject (info.GetIsolate (), info.Data ());
    const auto* other = dynamic_cast<const ScriptableObject*> (layerArgument (engine, info[0]));
    std::array<float, 9> result = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };

    // WE crashes on a missing layer, return the identity
    if (object == nullptr || other == nullptr) {
	info.GetReturnValue ().Set (makeMat3 (engine, result));
	return;
    }

    const auto [index, name] = indexOrNameArgument (info.GetIsolate (), info[1]);
    glm::mat4 attachment (1.0f);

    if (const auto* rig = layerRig (*other)) {
	if (const auto point = rig->attachmentMatrix (index.has_value () ? *index : rig->findAttachment (name))) {
	    attachment = *point;
	}
    }

    const glm::mat4 toScreen = layerViewProjection (*other) * layerWorld (*other) * attachment;
    const glm::mat4 fromScreen = glm::inverse (layerViewProjection (*object));
    const glm::mat4 toLocal = glm::inverse (layerWorld (*object));
    const glm::vec2 size = renderableSize (*object).value_or (glm::vec2 (0.0f));

    // barycentrics of the line against (0,0,0) (1,0,0) (0,1,0) are local x/y, then into texture space
    const auto texturePoint = [&] (const glm::vec4& local) {
	const glm::vec4 clip = toScreen * local;
	const glm::vec2 ndc = glm::vec2 (clip) / clip.w;
	const glm::vec4 nearPoint = fromScreen * glm::vec4 (ndc, -1.0f, 1.0f);
	const glm::vec4 farPoint = fromScreen * glm::vec4 (ndc, 1.0f, 1.0f);
	const glm::vec3 origin = toLocal * (nearPoint / nearPoint.w);
	const glm::vec3 direction = glm::vec3 (toLocal * (farPoint / farPoint.w)) - origin;
	glm::vec2 uv (0.0f);

	if (std::abs (direction.z) > 1.1920929e-7f) {
	    const float t = -origin.z / direction.z;
	    uv = glm::vec2 (origin) + glm::vec2 (direction) * t;
	}

	return glm::vec2 ((uv.x - 0.5f) / size.x + 0.5f, 0.5f - (uv.y - 0.5f) / size.y);
    };

    const glm::vec2 position = texturePoint (glm::vec4 (0.0f, 0.0f, 0.0f, 1.0f));
    const glm::vec2 along = texturePoint (glm::vec4 (100.0f, 0.0f, 0.0f, 1.0f));
    const float length = glm::length (along - position);
    const glm::vec2 direction = length <= 1.1920929e-7f ? glm::vec2 (0.0f) : (along - position) / length;

    result = { direction.x, direction.y, 0.0f, direction.y, -direction.x, 0.0f, position.x, position.y, 1.0f };
    info.GetReturnValue ().Set (makeMat3 (engine, result));
}

// the members WE's layer objects have, wallpaper64's static tables: object under renderable under image / text,
// particles, models, lights and cameras on object; Object.keys () order as live WE lists them (image and text redone on
// 2.9.50): type, renderable and object properties, then the object's, renderable's and type's methods and getAnimation
constexpr std::string_view ObjectProperties[] = {
    "disablepropagation", "solid",         "name",      "pathalign", "origin", "pathprogress", "scale", "angles",
    "pathfollow",         "parallaxDepth", "sortorder",
};
constexpr std::string_view ObjectMethods[] = {
    "lookAtYawSmooth",     "getTransformMatrix",  "lookAtSmooth",
    "rotateObjectSpace",   "setParent",           "lookAt",
    "lookAtYaw",           "getParent",           "getChildren",
    "getAttachmentIndex",  "getAttachmentMatrix", "getAttachmentOrigin",
    "getAttachmentAngles",
};
constexpr std::string_view RenderableProperties[] = {
    "ledsource",
    "clampv",
    "clampu",
    "nointerpolation",
    "copybackground",
    "castshadow",
    "perspective",
    "visible",
    "brightness",
    "alpha",
    "color",
    "pathdeformfeather",
    "pathdeformalignend",
    "pathdeformwidth",
    "pathdeformorientation",
    "pathdeformmode",
    "size",
    "clampuvs",
    "pathdeformprogress",
    "colorBlendMode",
    "pathdeformalignstart",
    "pathdeform",
    "pathdeformlength",
};
constexpr std::string_view RenderableMethods[] = { "transformAttachmentToTexture", "getEffect", "getEffectCount" };
constexpr std::string_view GroupProperties[] = { "visible" };
constexpr std::string_view ImageProperties[] = { "alignment", "puppetshadowdepth" };
constexpr std::string_view ImageMethods[] = {
    "getBoneCount",
    "getTextureAnimation",
    "getVideoTexture",
    "getAnimationLayer",
    "getAnimationLayerCount",
    "setLocalBoneOrigin",
    "destroyAnimationLayer",
    "createAnimationLayer",
    "playSingleAnimation",
    "getBoneTransform",
    "setBoneTransform",
    "getLocalBoneTransform",
    "setLocalBoneTransform",
    "getLocalBoneAngles",
    "setLocalBoneAngles",
    "getLocalBoneOrigin",
    "getBlendShapeIndex",
    "getBlendShapeWeight",
    "getBoneParentIndex",
    "setBlendShapeWeight",
    "getBoneIndex",
    "applyBonePhysicsImpulse",
    "resetBonePhysicsSimulation",
};
constexpr std::string_view TextProperties[] = {
    "anchor",
    "verticalalign",
    "horizontalalign",
    "depthtest",
    "dropshadowoffset",
    "dropshadowcolor",
    "blursize",
    "outlinethickness",
    "dropshadowopacity",
    "dropshadow",
    "outline",
    "msdf",
    "maxrows",
    "maxwidth",
    "spacing",
    "text",
    "pointsize",
    "blockalign",
    "limituseellipsis",
    "limitrows",
    "dropshadowsize",
    "opaquebackground",
    "padding",
    "backgroundbrightness",
    "pathdeformalign",
    "blur",
    "limitwidth",
    "font",
    "backgroundcolor",
    "outlinecolor",
};
constexpr std::string_view ParticleProperties[] = { "instance", "visible" };
constexpr std::string_view ParticleMethods[] = { "play", "emitParticles", "isPlaying", "stop", "pause" };
constexpr std::string_view ModelProperties[] = {
    "rootMotionDeltaYaw", "rootmotion", "castshadow", "rootMotionDeltaTranslation", "perspective", "visible",
};
constexpr std::string_view ModelMethods[] = {
    "getAnimationLayer",    "getAnimationLayerCount", "destroyAnimationLayer",
    "createAnimationLayer", "playSingleAnimation",
};
constexpr std::string_view LightProperties[] = {
    "castvolumetrics",  "usecookie",
    "castshadow",       "light",
    "controlpoint",     "penumbra",
    "cascadedistance2", "cascadedistance1",
    "distance",         "volumetricsexponent",
    "visible",          "volumetricsscattering",
    "outercone",        "exponent",
    "cascadedistance0", "radius",
    "lightsourcesize",  "density",
    "intensity",        "color",
    "innercone",
};
constexpr std::string_view SpriteProperties[] = {
    "size",
    "occlusion",
    "pivot",
    "rotation",
    "axis",
    "worldspace",
    "orienttowardsscreencenter",
    "camerarelative",
    "brightness",
    "alpha",
    "color",
    "occlusiontestscale",
    "orientation",
    "visible",
};
constexpr std::string_view CameraProperties[] = {
    "disableaftercompletion", "repeatsequence", "backgroundplay", "queuemode", "zoom", "fov", "visible",
};
constexpr std::string_view CameraMethods[] = {
    "queuePath", "getCurrentPath",  "getPathCount", "getPath",
    "playPath",  "restartSequence", "skipPath",     "isSequenceFinished",
};
// order and the missing "visible" as live WE lists them
constexpr std::string_view SoundProperties[] = {
    "spatialization", "mindistance", "maxtime",      "mintime", "muteineditor",
    "startsilent",    "attenuation", "playbackmode", "volume",
};
constexpr std::string_view SoundMethods[] = { "play", "isPlaying", "pause", "stop" };

struct LayerMember {
    std::string_view name;
    bool method = false;
    bool readOnly = false;
};

// by the data model's type: a layer's JS object can be made while the base ScriptableObject constructor still runs
// (a script on one of its base properties), before the render object is its final type
std::vector<LayerMember> layerMembers (const ScriptableObject& object) {
    const auto& model = object.getObject ();
    std::vector<LayerMember> members;
    const auto add = [&members] (const auto& list, bool method) {
	for (const auto& name : list) {
	    members.push_back ({ name, method });
	}
    };
    const auto build = [&] (const auto& properties, bool renderable, const auto& methods) {
	add (properties, false);
	if (renderable) {
	    add (RenderableProperties, false);
	}
	add (ObjectProperties, false);
	add (ObjectMethods, true);
	if (renderable) {
	    add (RenderableMethods, true);
	}
	add (methods, true);
	members.push_back ({ "getAnimation", true });
    };
    constexpr std::array<std::string_view, 0> none {};

    if (model.is<Image> ()) {
	build (ImageProperties, true, ImageMethods);
    } else if (model.is<Text> ()) {
	build (TextProperties, true, none);
    } else if (model.is<Particle> ()) {
	build (ParticleProperties, false, ParticleMethods);
    } else if (model.is<Mesh> () && model.as<Mesh> ()->sprite.has_value ()) {
	build (SpriteProperties, false, none);
    } else if (model.is<Mesh> ()) {
	build (ModelProperties, false, ModelMethods);
    } else if (model.is<Light> ()) {
	build (LightProperties, false, none);
    } else if (model.is<SceneCamera> ()) {
	build (CameraProperties, false, CameraMethods);
    } else if (model.is<Sound> ()) {
	build (SoundProperties, false, SoundMethods);
    } else {
	if (model.path != nullptr) {
	    // the points' own values first, like live WE 2.9.74 lists a path layer
	    for (const auto& value : std::views::reverse (model.pathValues)) {
		members.push_back ({ value.key, false });
	    }

	    members.push_back ({ "path", false });
	    members.push_back ({ "pathquality", false });
	}

	build (GroupProperties, false, none);
    }

    // read only in WE (+96 = 2)
    for (auto& member : members) {
	member.readOnly = member.name == "instance" || member.name == "path"
	    || member.name.starts_with ("rootMotionDelta")
	    || (member.name == "size" && (model.is<Image> () || model.is<Text> ()));
    }

    return members;
}

// a member without a native is there but undefined
struct LayerMethod {
    std::string_view name;
    v8::FunctionCallback callback;
};

// editorDraw may ask for transforms, the hierarchy and camera paths, WE refuses it every other method of a layer
template <v8::FunctionCallback Callback> void outsideEditorDraw (const v8::FunctionCallbackInfo<v8::Value>& info) {
    if (!JS::rejectInEditorDraw (info)) {
	Callback (info);
    }
}

constexpr LayerMethod LayerMethods[] = {
    { "play", outsideEditorDraw<JS::bind<playback_call, 0>> },
    { "pause", outsideEditorDraw<JS::bind<playback_call, 1>> },
    { "stop", outsideEditorDraw<JS::bind<playback_call, 3>> },
    { "isPlaying", outsideEditorDraw<JS::bind<playback_call, 2>> },
    { "getParent", JS::bind<hierarchy_call, 0> },
    { "setParent", outsideEditorDraw<set_parent_call> },
    { "getBlendShapeIndex", outsideEditorDraw<JS::bind<blend_shape_call, GetBlendShapeIndex>> },
    { "getBlendShapeWeight", outsideEditorDraw<JS::bind<blend_shape_call, GetBlendShapeWeight>> },
    { "setBlendShapeWeight", outsideEditorDraw<JS::bind<blend_shape_call, SetBlendShapeWeight>> },
    { "getChildren", JS::bind<hierarchy_call, 1> },
    { "getEffectCount", outsideEditorDraw<JS::bind<effect_call, 0>> },
    { "getEffect", outsideEditorDraw<JS::bind<effect_call, 1>> },
    { "transformAttachmentToTexture", outsideEditorDraw<transform_attachment_to_texture_call> },
    { "getAnimationLayerCount", outsideEditorDraw<JS::bind<layer_animation_layer_call, GetAnimationLayerCount>> },
    { "getAnimationLayer", outsideEditorDraw<JS::bind<layer_animation_layer_call, GetAnimationLayer>> },
    { "createAnimationLayer", outsideEditorDraw<JS::bind<layer_animation_layer_call, CreateAnimationLayer>> },
    { "playSingleAnimation", outsideEditorDraw<JS::bind<layer_animation_layer_call, PlaySingleAnimation>> },
    { "destroyAnimationLayer", outsideEditorDraw<JS::bind<layer_animation_layer_call, DestroyAnimationLayer>> },
    { "getTransformMatrix", JS::bind<transform_call, GetTransformMatrix> },
    { "rotateObjectSpace", outsideEditorDraw<JS::bind<transform_call, RotateObjectSpace>> },
    { "lookAt", outsideEditorDraw<JS::bind<transform_call, LookAt>> },
    { "lookAtYaw", outsideEditorDraw<JS::bind<transform_call, LookAtYaw>> },
    { "lookAtSmooth", outsideEditorDraw<JS::bind<transform_call, LookAtSmooth>> },
    { "lookAtYawSmooth", outsideEditorDraw<JS::bind<transform_call, LookAtYawSmooth>> },
    { "getAttachmentIndex", JS::bind<transform_call, GetAttachmentIndex> },
    { "getAttachmentMatrix", JS::bind<transform_call, GetAttachmentMatrix> },
    { "getAttachmentOrigin", JS::bind<transform_call, GetAttachmentOrigin> },
    { "getAttachmentAngles", JS::bind<transform_call, GetAttachmentAngles> },
    { "getBoneCount", outsideEditorDraw<JS::bind<bone_call, GetBoneCount>> },
    { "getBoneTransform", outsideEditorDraw<JS::bind<bone_call, GetBoneTransform>> },
    { "setBoneTransform", outsideEditorDraw<JS::bind<bone_call, SetBoneTransform>> },
    { "getLocalBoneTransform", outsideEditorDraw<JS::bind<bone_call, GetLocalBoneTransform>> },
    { "setLocalBoneTransform", outsideEditorDraw<JS::bind<bone_call, SetLocalBoneTransform>> },
    { "getLocalBoneAngles", outsideEditorDraw<JS::bind<bone_call, GetLocalBoneAngles>> },
    { "setLocalBoneAngles", outsideEditorDraw<JS::bind<bone_call, SetLocalBoneAngles>> },
    { "getLocalBoneOrigin", outsideEditorDraw<JS::bind<bone_call, GetLocalBoneOrigin>> },
    { "setLocalBoneOrigin", outsideEditorDraw<JS::bind<bone_call, SetLocalBoneOrigin>> },
    { "getBoneIndex", outsideEditorDraw<JS::bind<bone_call, GetBoneIndex>> },
    { "getBoneParentIndex", outsideEditorDraw<JS::bind<bone_call, GetBoneParentIndex>> },
    { "applyBonePhysicsImpulse", outsideEditorDraw<JS::bind<bone_call, ApplyBonePhysicsImpulse>> },
    { "resetBonePhysicsSimulation", outsideEditorDraw<JS::bind<bone_call, ResetBonePhysicsSimulation>> },
    { "emitParticles", outsideEditorDraw<JS::bind<particle_call, 1>> },
    { "getPathCount", JS::bind<camera_path_call, CameraPathCount> },
    { "getPath", JS::bind<camera_path_call, CameraPathGet> },
    { "getCurrentPath", JS::bind<camera_path_call, CameraPathCurrent> },
    { "playPath", outsideEditorDraw<JS::bind<camera_path_call, CameraPathPlay>> },
    { "queuePath", outsideEditorDraw<JS::bind<camera_path_call, CameraPathQueue>> },
    { "skipPath", outsideEditorDraw<JS::bind<camera_path_call, CameraPathSkip>> },
    { "restartSequence", outsideEditorDraw<JS::bind<camera_path_call, CameraPathRestart>> },
    { "isSequenceFinished", JS::bind<camera_path_call, CameraPathFinished> },
    { "getAnimation", outsideEditorDraw<get_animation_call> },
    { "getTextureAnimation", outsideEditorDraw<texture_animation_call> },
    { "getVideoTexture", outsideEditorDraw<video_texture_call> },
};

// layer properties: the object's DynamicValue when it has one, the few that aren't one, undefined otherwise
void layer_get (v8::Local<v8::Name> property, const v8::PropertyCallbackInfo<v8::Value>& info) {
    auto* isolate = info.GetIsolate ();
    auto* layer = layerFor (info.GetIsolate (), info.Data ());

    if (layer == nullptr || layer->object == nullptr) {
	return;
    }

    auto& engine = ScriptEngine::from (isolate);
    auto& object = *layer->object;
    const std::string name = JS::toString (isolate, property);

    if (auto* value = object.tryGetProperty (name); value != nullptr) {
	// vec2 descriptors filled by a JSON number
	const bool scalar = value->getType () == DynamicValue::Float || value->getType () == DynamicValue::Int;

	if (scalar
	    && (name == "padding" || name == "spacing" || name == "dropshadowoffset" || name == "parallaxDepth")) {
	    info.GetReturnValue ().Set (engine.getAdapters ().vec2->create (glm::vec2 (value->getFloat ())));
	    return;
	}

	info.GetReturnValue ().Set (engine.propertyToJs (*value, name));
	return;
    }

    if (name == "name") {
	info.GetReturnValue ().Set (JS::string (isolate, object.getName ()));
    } else if (name == "instance" && object.is<CParticle> ()) {
	info.GetReturnValue ().Set (engine.getAdapters ().object->particleInstance (*layer));
    } else if (name == "playbackmode" && object.getObject ().is<Sound> ()) {
	constexpr const char* modes[] = { "single", "loop", "random" };

	info.GetReturnValue ().Set (JS::string (isolate, modes[object.getObject ().as<Sound> ()->playbackmode]));
    } else if (name == "rootMotionDeltaTranslation" && object.is<CMesh> ()) {
	// WE 2.9: read only, this frame's root motion step in world space and its turn in degrees
	info.GetReturnValue ().Set (
	    engine.getAdapters ().vec3->create (object.as<CMesh> ()->getRig ().rootMotionDelta)
	);
    } else if (name == "rootMotionDeltaYaw" && object.is<CMesh> ()) {
	info.GetReturnValue ().Set (
	    static_cast<double> (object.as<CMesh> ()->getRig ().rootMotionYawDelta * 57.29578f)
	);
    } else if (name == "size") {
	if (const auto size = renderableSize (object)) {
	    info.GetReturnValue ().Set (engine.getAdapters ().vec2->create (*size));
	}
    } else if (name == "path") {
	const auto config = Data::JSON::JSON::parse (object.getObject ().initialConfig, nullptr, false);

	info.GetReturnValue ().Set (
	    JS::string (isolate, config.is_object () && config.contains ("path") ? config["path"].dump () : "")
	);
    }
}

// writes go to the real property; members without a DynamicValue drop the write, throwing would abort the strict mode
// script
void layer_set (v8::Local<v8::Name> property, v8::Local<v8::Value> value, const v8::PropertyCallbackInfo<void>& info) {
    auto* isolate = info.GetIsolate ();
    auto* layer = layerFor (info.GetIsolate (), info.Data ());

    if (layer == nullptr || layer->object == nullptr) {
	return;
    }

    const std::string name = JS::toString (isolate, property);

    if (auto* target = layer->object->tryGetProperty (name); target != nullptr) {
	const bool pathPoint
	    = std::ranges::any_of (layer->object->getObject ().pathValues, [&name] (const auto& value) {
		  return value.key == name;
	      });
	const glm::vec3 before = pathPoint ? target->getVec3 () : glm::vec3 (0.0f);

	ScriptEngine::from (isolate).assignPropertyJsValue (value, *target, name);

	if (pathPoint && !Data::Model::storablePathValue (target->getVec3 ())) {
	    target->update (before, DynamicValue::UpdateSource::Script);
	}

	if (name == "volume" && layer->object->is<CSound> ()) {
	    layer->object->as<CSound> ()->refreshVolume ();
	}
    } else if (name == "name" && !value->IsNullOrUndefined ()) {
	// layers can be renamed, anything but null and undefined is turned into text (live WE 2.8.42)
	layer->object->setName (JS::toString (isolate, value));
    }
}

void native_get (v8::Local<v8::Name>, const v8::PropertyCallbackInfo<v8::Value>& info) {
    if (const auto* property
	= ScriptEngine::from (info.GetIsolate ()).getAdapters ().object->nativeAt (JS::unwrap<void> (info.Data ()));
	property != nullptr && property->get) {
	info.GetReturnValue ().Set (property->get ());
    }
}

void native_set (v8::Local<v8::Name>, v8::Local<v8::Value> value, const v8::PropertyCallbackInfo<void>& info) {
    if (const auto* property
	= ScriptEngine::from (info.GetIsolate ()).getAdapters ().object->nativeAt (JS::unwrap<void> (info.Data ()));
	property != nullptr && property->set) {
	property->set (value);
    }
}
}

ScriptableObjectAdapter::ScriptableObjectAdapter (ScriptEngine& engine) : m_engine (engine) {
    auto* isolate = engine.getIsolate ();
    const auto context = engine.getContext ();

    this->m_layerKey.Reset (isolate, v8::Private::New (isolate, JS::string (isolate, "ILayer")));
    this->m_animatableKey.Reset (isolate, v8::Private::New (isolate, JS::string (isolate, "animatable")));
    this->m_layerConstructor.Reset (
	isolate, v8::FunctionTemplate::New (isolate)->GetFunction (context).ToLocalChecked ()
    );
    this->m_nativeConstructor.Reset (
	isolate, v8::FunctionTemplate::New (isolate)->GetFunction (context).ToLocalChecked ()
    );
}

Layer& ScriptableObjectAdapter::layerOf (ScriptableObject& object) {
    auto& layer = this->m_layers[&object];

    if (layer == nullptr) {
	layer = std::make_unique<Layer> (Layer { .object = &object });
	layer->handle = this->m_layerHandles.insert (layer.get ());
    }

    return *layer;
}

v8::Local<v8::Object> ScriptableObjectAdapter::instantiate (ScriptableObject& object) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();
    auto& layer = this->layerOf (object);

    if (!layer.instance.IsEmpty ()) {
	return layer.instance.Get (isolate);
    }

    const v8::Local<v8::Object> result
	= this->m_layerConstructor.Get (isolate)->NewInstance (context).ToLocalChecked ();
    const auto data = JS::external (isolate, layer.handle);
    const auto members = layerMembers (object);

    result->SetPrivate (context, this->m_layerKey.Get (isolate), data).Check ();

    const auto defineMethod = [&] (std::string_view name, v8::PropertyAttribute attributes) {
	const auto method = std::ranges::find (LayerMethods, name, &LayerMethod::name);
	const v8::Local<v8::Value> value = method == std::end (LayerMethods)
	    ? v8::Undefined (isolate).As<v8::Value> ()
	    : JS::function (context, method->callback, data).As<v8::Value> ();

	result->DefineOwnProperty (context, JS::name (isolate, name), value, attributes).Check ();
    };

    // own enumerable members like WE's (template accessors and functions without DontEnum), so `in`,
    // hasOwnProperty, getOwnPropertyDescriptor and Object.keys see them next to whatever scripts store on the layer
    for (const auto& [name, method, readOnly] : members) {
	if (method) {
	    defineMethod (name, v8::None);
	    continue;
	}

	result
	    ->SetNativeDataProperty (
		context, JS::name (isolate, name), layer_get, readOnly ? nullptr : layer_set, data,
		readOnly ? v8::ReadOnly : v8::None
	    )
	    .Check ();
    }

    layer.instance.Reset (isolate, result);
    return result;
}

void ScriptableObjectAdapter::forget (const ScriptableObject& object) {
    const auto it = this->m_layers.find (&object);

    if (it == this->m_layers.end ()) {
	return;
    }

    auto& layer = *it->second;

    for (void* handle : layer.nativeHandles) {
	this->m_nativeHandles.release (handle);
    }

    const auto ofLayer = [&layer] (const auto& entry) { return entry.first.first == &layer; };
    std::erase_if (this->m_materials, ofLayer);
    std::erase_if (this->m_materialStates, ofLayer);

    this->m_layerHandles.release (layer.handle);
    layer.instance.Reset ();
    layer.textureAnimation.Reset ();
    layer.particleInstance.Reset ();
    layer.videoTexture.Reset ();
    this->m_layers.erase (it);
}

void ScriptableObjectAdapter::forgetAnimations (AnimationSystem& system) {
    std::erase_if (this->m_animations, [&] (const auto& entry) {
	if (system.clock (entry.first) != nullptr) {
	    return false;
	}

	for (void* handle : entry.second.nativeHandles) {
	    this->m_nativeHandles.release (handle);
	}

	return true;
    });
}

std::optional<bool>
ScriptableObjectAdapter::animationTarget (v8::Local<v8::Object> target, const std::string& name) const {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();

    if (const auto* object = this->getObject (target)) {
	const auto members = layerMembers (*object);
	const auto found = std::ranges::find (members, name, &LayerMember::name);

	return found != members.end () && !found->method && !found->readOnly;
    }

    v8::Local<v8::Value> list;

    if (!target->HasPrivate (context, this->m_animatableKey.Get (isolate)).FromMaybe (false)
	|| !target->GetPrivate (context, this->m_animatableKey.Get (isolate)).ToLocal (&list) || !list->IsArray ()) {
	return std::nullopt;
    }

    const auto names = list.As<v8::Array> ();

    for (uint32_t index = 0; index < names->Length (); index++) {
	v8::Local<v8::Value> entry;

	if (names->Get (context, index).ToLocal (&entry) && JS::toString (isolate, entry) == name) {
	    return true;
	}
    }

    return false;
}

ScriptableObject* ScriptableObjectAdapter::getObject (v8::Local<v8::Value> value) const {
    if (value.IsEmpty () || !value->IsObject ()) {
	return nullptr;
    }

    auto* isolate = this->m_engine.getIsolate ();
    v8::Local<v8::Value> data;

    if (!value.As<v8::Object> ()
	     ->GetPrivate (this->m_engine.getContext (), this->m_layerKey.Get (isolate))
	     .ToLocal (&data)) {
	return nullptr;
    }

    return layerObject (isolate, data);
}

v8::Local<v8::Object> ScriptableObjectAdapter::makeNativeObject (
    std::vector<NativeProperty> properties, const std::vector<std::pair<std::string, v8::Local<v8::Function>>>& methods,
    Layer* owner
) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();
    const v8::Local<v8::Object> result
	= this->m_nativeConstructor.Get (isolate)->NewInstance (context).ToLocalChecked ();
    auto& storage = owner == nullptr ? this->m_nativeMembers : owner->natives;
    auto& members = *storage.emplace_back (std::make_unique<std::vector<NativeProperty>> (std::move (properties)));
    const v8::Local<v8::Array> animatable = v8::Array::New (isolate);

    for (const auto& property : members) {
	if (property.set && property.reflected) {
	    animatable->Set (context, animatable->Length (), JS::string (isolate, property.name)).Check ();
	}
    }

    result->SetPrivate (context, this->m_animatableKey.Get (isolate), animatable).Check ();

    for (auto& property : members) {
	void* handle = this->m_nativeHandles.insert (&property);

	if (owner != nullptr) {
	    owner->nativeHandles.push_back (handle);
	}

	result
	    ->SetNativeDataProperty (
		context, JS::name (isolate, property.name), native_get, property.set ? native_set : nullptr,
		JS::external (isolate, handle), property.set ? v8::None : v8::ReadOnly
	    )
	    .Check ();
    }

    for (const auto& [name, function] : methods) {
	JS::define (context, result, name, function);
    }

    return result;
}

v8::Local<v8::Value> ScriptableObjectAdapter::textureAnimation (Layer& layer) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();
    auto* image = layer.object == nullptr || !layer.object->is<CImage> () ? nullptr : layer.object->as<CImage> ();

    if (image == nullptr || image->getTextureAnimation () == nullptr) {
	return v8::Null (isolate);
    }

    if (!layer.textureAnimation.IsEmpty ()) {
	return layer.textureAnimation.Get (isolate);
    }

    // the members in the order WE's object lists them: properties, then methods, then IObject's getAnimation.
    // frameCount and duration are read only (+96 = 2)
    const auto alive = [this, handle = layer.handle] () -> CImage* {
	const auto* current = this->layerAt (handle);
	return current != nullptr && current->object != nullptr ? current->object->as<CImage> () : nullptr;
    };
    std::vector<NativeProperty> properties = {
	{ .name = "frameCount",
	  .get = [isolate, alive] () -> v8::Local<v8::Value> {
	      if (auto* current = alive ()) {
		  return v8::Integer::New (isolate, current->getTextureFrameCount ());
	      }
	      return v8::Undefined (isolate);
	  } },
	{ .name = "duration",
	  .get = [isolate, alive] () -> v8::Local<v8::Value> {
	      if (auto* current = alive ()) {
		  return v8::Number::New (isolate, current->getTextureDuration ());
	      }
	      return v8::Undefined (isolate);
	  } },
	{ .name = "rate",
	  .get = [isolate, alive] () -> v8::Local<v8::Value> {
	      if (auto* current = alive (); current != nullptr && current->getTextureAnimation () != nullptr) {
		  return v8::Number::New (isolate, current->getTextureAnimation ()->rate);
	      }
	      return v8::Undefined (isolate);
	  },
	  .set =
	      [alive] (v8::Local<v8::Value> value) {
		  auto* current = alive ();
		  auto* animation = current == nullptr ? nullptr : current->getTextureAnimation ();

		  if (animation == nullptr) {
		      return;
		  }

		  if (value->IsNumber ()) {
		      animation->rate = static_cast<float> (value.As<v8::Number> ()->Value ());
		  }

		  if (animation->rate != 1.0f && !animation->detached) {
		      detachTextureAnimation (*current, *animation);
		  }
	      } },
    };

    const auto data = JS::external (isolate, layer.handle);
    // every method reports length 0, like WE's
    const std::vector<std::pair<std::string, v8::Local<v8::Function>>> methods = {
	{ "play", JS::function (context, JS::bind<textureanimation_call, TexturePlay>, data) },
	{ "isPlaying", JS::function (context, JS::bind<textureanimation_call, TextureIsPlaying>, data) },
	{ "stop", JS::function (context, JS::bind<textureanimation_call, TextureStop>, data) },
	{ "pause", JS::function (context, JS::bind<textureanimation_call, TexturePause>, data) },
	{ "setFrame", JS::function (context, JS::bind<textureanimation_call, TextureSetFrame>, data) },
	{ "getFrame", JS::function (context, JS::bind<textureanimation_call, TextureGetFrame>, data) },
	{ "join", JS::function (context, JS::bind<textureanimation_call, TextureJoin>, data) },
	{ "getAnimation", JS::function (context, JS::bind<textureanimation_call, TextureGetAnimation>, data) },
    };

    const auto result = this->makeNativeObject (std::move (properties), methods, &layer);
    layer.textureAnimation.Reset (isolate, result);
    return result;
}

v8::Local<v8::Value> ScriptableObjectAdapter::videoTexture (Layer& layer) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();

    if (!layer.videoTexture.IsEmpty ()) {
	return layer.videoTexture.Get (isolate);
    }

    layer.videoTextureState = std::make_unique<VideoTexture> ();

    // the properties keep their own values like WE's typed members: a float only takes numbers, a bool only booleans,
    // the change callback runs after every write either way. duration is read only (+96 = 2)
    const auto owner = [this, handle = layer.handle] () { return this->layerAt (handle); };
    std::vector<NativeProperty> properties = {
	{ .name = "rate",
	  .get = [isolate, owner] () -> v8::Local<v8::Value> {
	      const auto* current = owner ();
	      return v8::Number::New (
		  isolate, current != nullptr && current->videoTextureState ? current->videoTextureState->rate : 0.0f
	      );
	  },
	  .set =
	      [owner] (v8::Local<v8::Value> value) {
		  auto* current = owner ();

		  if (current == nullptr || current->videoTextureState == nullptr) {
		      return;
		  }

		  auto* player = videoPlayerOf (*current);

		  if (player == nullptr) {
		      return;
		  }

		  auto& state = *current->videoTextureState;

		  if (value->IsNumber ()) {
		      state.rate = static_cast<float> (value.As<v8::Number> ()->Value ());
		  }

		  // WE hands any rate to the media engine, mpv only plays forwards
		  if (state.rate > 0.0f) {
		      player->setSpeed (state.rate);
		  }
	      } },
	{ .name = "loop",
	  .get = [isolate, owner] () -> v8::Local<v8::Value> {
	      const auto* current = owner ();
	      return v8::Boolean::New (
		  isolate, current != nullptr && current->videoTextureState && current->videoTextureState->loop
	      );
	  },
	  .set =
	      [owner] (v8::Local<v8::Value> value) {
		  auto* current = owner ();

		  if (current == nullptr || current->videoTextureState == nullptr) {
		      return;
		  }

		  auto* player = videoPlayerOf (*current);

		  if (player == nullptr) {
		      return;
		  }

		  if (value->IsBoolean ()) {
		      current->videoTextureState->loop = value.As<v8::Boolean> ()->Value ();
		  }

		  player->setLoop (current->videoTextureState->loop);
	      } },
	{ .name = "duration",
	  .get = [isolate, owner] () -> v8::Local<v8::Value> {
	      const auto* current = owner ();
	      auto* player = current == nullptr ? nullptr : videoPlayerOf (*current);
	      return v8::Number::New (isolate, player == nullptr ? 0.0f : static_cast<float> (player->getDuration ()));
	  } },
    };

    const auto data = JS::external (isolate, layer.handle);
    const std::vector<std::pair<std::string, v8::Local<v8::Function>>> methods = {
	{ "play", JS::function (context, JS::bind<videotexture_call, VideoPlay>, data) },
	{ "pause", JS::function (context, JS::bind<videotexture_call, VideoPause>, data) },
	{ "stop", JS::function (context, JS::bind<videotexture_call, VideoStop>, data) },
	{ "isPlaying", JS::function (context, JS::bind<videotexture_call, VideoIsPlaying>, data) },
	{ "setCurrentTime", JS::function (context, JS::bind<videotexture_call, VideoSetCurrentTime>, data) },
	{ "getCurrentTime", JS::function (context, JS::bind<videotexture_call, VideoGetCurrentTime>, data) },
	{ "addEndedCallback", JS::function (context, JS::bind<videotexture_call, VideoAddEndedCallback>, data) },
    };

    const auto result = this->makeNativeObject (std::move (properties), methods, &layer);
    layer.videoTexture.Reset (isolate, result);
    return result;
}

std::vector<std::pair<std::string, v8::Local<v8::Function>>> ScriptableObjectAdapter::takeDueVideoEndedCallbacks () {
    auto* isolate = this->m_engine.getIsolate ();
    std::vector<std::pair<std::string, v8::Local<v8::Function>>> due;

    for (const auto& [object, layer] : this->m_layers) {
	auto* player = videoPlayerOf (*layer);

	if (player == nullptr || layer->videoTextureState == nullptr) {
	    continue;
	}

	auto& state = *layer->videoTextureState;
	bool fire = false;

	// looping: the time going back is the end, unless stop () or setCurrentTime () disarmed it this frame
	if (state.loop) {
	    const auto time = static_cast<float> (player->getPlaybackPosition ());

	    fire = !state.endedCallbacks.empty () && state.lastTime > time && state.armed;
	    state.armed = true;
	    state.lastTime = time;
	} else if (player->hasEnded ()) {
	    fire = state.armed && !state.endedCallbacks.empty ();
	    state.armed = false;
	} else {
	    state.armed = true;
	}

	if (fire) {
	    for (const auto& [script, callback] : state.endedCallbacks) {
		due.emplace_back (script, callback.Get (isolate));
	    }
	}
    }

    return due;
}

void ScriptableObjectAdapter::dropVideoEndedCallbacks (const std::string& script) {
    for (const auto& layer : this->m_layers | std::views::values) {
	if (layer->videoTextureState != nullptr) {
	    std::erase_if (layer->videoTextureState->endedCallbacks, [&script] (const auto& added) {
		return added.first == script;
	    });
	}
    }
}

// live WE 2.9: keys rate frameCount duration id clockSource fps name visible, then play isPlaying stop pause setFrame
// reset getFrame restart getAnimation; id is the scene wide entry number, getAnimation answers null
v8::Local<v8::Value> ScriptableObjectAdapter::cameraPath (CCamera& camera, const int index) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();
    const auto& timelines = camera.getCamera ().timelines;

    if (index < 0 || index >= static_cast<int> (timelines.size ())) {
	return v8::Null (isolate);
    }

    const int objectId = camera.getId ();
    const int runtimeId = camera.getPathRuntimeId (index);

    if (const auto it = this->m_cameraPaths.find (runtimeId); it != this->m_cameraPaths.end ()) {
	return it->second.Get (isolate);
    }

    const auto cameraOf = [&engine = this->m_engine, objectId, index, runtimeId] {
	return entryCamera (engine, objectId, index, runtimeId);
    };
    const auto number = [isolate, cameraOf, index] (const std::function<double (const CameraTimeline&)>& read) {
	return [isolate, cameraOf, index, read] () -> v8::Local<v8::Value> {
	    const auto* owner = cameraOf ();

	    if (owner == nullptr) {
		return v8::Undefined (isolate);
	    }

	    return v8::Number::New (
		isolate, owner->hasClock (index) ? read (owner->getCamera ().timelines[index]) : 0.0
	    );
	};
    };

    std::vector<NativeProperty> properties = {
	{ .name = "rate",
	  .get = [isolate, cameraOf, index] () -> v8::Local<v8::Value> {
	      const auto* owner = cameraOf ();
	      return owner == nullptr ? v8::Undefined (isolate).As<v8::Value> ()
				      : v8::Number::New (isolate, owner->pathRate (index)).As<v8::Value> ();
	  },
	  .set =
	      [cameraOf, index] (v8::Local<v8::Value> value) {
		  if (auto* owner = cameraOf (); owner != nullptr && value->IsNumber ()) {
		      owner->setPathRate (index, static_cast<float> (value.As<v8::Number> ()->Value ()));
		  }
	      } },
	{ .name = "frameCount", .get = number ([] (const CameraTimeline& t) {
				    return static_cast<double> (static_cast<int32_t> (t.length));
				}) },
	{ .name = "duration",
	  .get = number ([] (const CameraTimeline& t) {
	      return static_cast<double> (static_cast<float> (static_cast<int32_t> (t.length)) / t.fps);
	  }) },
	{ .name = "id",
	  .get = [isolate, runtimeId] () -> v8::Local<v8::Value> {
	      return JS::string (isolate, std::to_string (runtimeId));
	  } },
	{ .name = "clockSource",
	  .get = [isolate, cameraOf, index] () -> v8::Local<v8::Value> {
	      const auto* owner = cameraOf ();
	      return JS::string (isolate, owner == nullptr ? "local" : owner->clockSource (index));
	  } },
	{ .name = "fps",
	  .get = number ([] (const CameraTimeline& t) { return static_cast<double> (1.0f / (1.0f / t.fps)); }) },
	{ .name = "name",
	  .get = [isolate, cameraOf, index] () -> v8::Local<v8::Value> {
	      const auto* owner = cameraOf ();
	      return owner == nullptr ? v8::Undefined (isolate).As<v8::Value> ()
				      : JS::string (isolate, owner->getPathName (index)).As<v8::Value> ();
	  },
	  .set =
	      [isolate, cameraOf, index] (v8::Local<v8::Value> value) {
		  if (value->IsNullOrUndefined ()) {
		      return;
		  }

		  const std::string name = JS::toString (isolate, value);

		  if (auto* owner = cameraOf (); owner != nullptr) {
		      owner->setPathName (index, name);
		  }
	      } },
	{ .name = "visible",
	  .get = [isolate, cameraOf, index] () -> v8::Local<v8::Value> {
	      const auto* owner = cameraOf ();
	      return v8::Boolean::New (isolate, owner != nullptr && owner->isPathVisible (index));
	  },
	  .set =
	      [cameraOf, index] (v8::Local<v8::Value> value) {
		  if (auto* owner = cameraOf (); owner != nullptr && value->IsBoolean ()) {
		      owner->setPathVisible (index, value->IsTrue ());
		  }
	      } },
    };

    const auto data = JS::data (
	isolate,
	{ v8::Integer::New (isolate, objectId), v8::Integer::New (isolate, index),
	  v8::Integer::New (isolate, runtimeId) }
    );
    const std::vector<std::pair<std::string, v8::Local<v8::Function>>> methods = {
	{ "play", JS::function (context, JS::bind<camera_entry_call, EntryPlay>, data) },
	{ "isPlaying", JS::function (context, JS::bind<camera_entry_call, EntryIsPlaying>, data) },
	{ "stop", JS::function (context, JS::bind<camera_entry_call, EntryStop>, data) },
	{ "pause", JS::function (context, JS::bind<camera_entry_call, EntryPause>, data) },
	{ "setFrame", JS::function (context, JS::bind<camera_entry_call, EntrySetFrame>, data) },
	{ "reset", JS::function (context, JS::bind<camera_entry_call, EntryReset>, data) },
	{ "getFrame", JS::function (context, JS::bind<camera_entry_call, EntryGetFrame>, data) },
	{ "restart", JS::function (context, JS::bind<camera_entry_call, EntryRestart>, data) },
	{ "getAnimation", JS::function (context, JS::bind<camera_entry_call, EntryGetAnimation>, data) },
    };

    const auto result = this->makeNativeObject (std::move (properties), methods);
    this->m_cameraPaths[runtimeId].Reset (isolate, result);
    return result;
}

v8::Local<v8::Value> ScriptableObjectAdapter::animation (int systemId, int clockId) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();

    if (const auto it = this->m_animations.find (clockId); it != this->m_animations.end ()) {
	return it->second.instance.Get (isolate);
    }

    auto* system = AnimationSystem::find (systemId);
    auto* clock = system == nullptr ? nullptr : system->clock (clockId);

    if (clock == nullptr) {
	return v8::Null (isolate);
    }

    // looked up by id on every access, the timeline may be gone by then
    const auto clockOf = [systemId, clockId] () -> AnimationClock* {
	auto* current = AnimationSystem::find (systemId);
	return current == nullptr ? nullptr : current->clock (clockId);
    };
    const auto number = [isolate, clockOf] (const std::function<double (AnimationClock&)>& read) {
	return [isolate, clockOf, read] () -> v8::Local<v8::Value> {
	    auto* current = clockOf ();
	    return current == nullptr ? v8::Undefined (isolate).As<v8::Value> ()
				      : v8::Number::New (isolate, read (*current)).As<v8::Value> ();
	};
    };

    // frame time 1 / fps and duration length / fps, as floats
    std::vector<NativeProperty> properties = {
	{ .name = "name",
	  .get = [isolate, clockOf] () -> v8::Local<v8::Value> {
	      auto* current = clockOf ();
	      return current == nullptr ? v8::Undefined (isolate).As<v8::Value> ()
					: JS::string (isolate, current->getName ()).As<v8::Value> ();
	  } },
	{ .name = "frameCount", .get = number ([] (AnimationClock& c) {
				    return static_cast<double> (static_cast<int32_t> (c.getDefinition ().length));
				}) },
	{ .name = "duration",
	  .get = number ([] (AnimationClock& c) {
	      const auto& d = c.getDefinition ();
	      return d.fps > 0.0f ? static_cast<double> (static_cast<float> (static_cast<int32_t> (d.length)) / d.fps)
				  : 0.0;
	  }) },
	{ .name = "fps", .get = number ([] (AnimationClock& c) {
			     return static_cast<double> (1.0f / (1.0f / c.getDefinition ().fps));
			 }) },
	{ .name = "rate",
	  .get = number ([] (AnimationClock& c) { return static_cast<double> (c.getRate ()); }),
	  .set =
	      [clockOf] (v8::Local<v8::Value> value) {
		  if (auto* current = clockOf (); current != nullptr && value->IsNumber ()) {
		      current->setRate (static_cast<float> (value.As<v8::Number> ()->Value ()));
		  }
	      } },
    };

    const auto data = JS::data (isolate, { v8::Integer::New (isolate, systemId), v8::Integer::New (isolate, clockId) });
    const std::vector<std::pair<std::string, v8::Local<v8::Function>>> methods = {
	{ "play", JS::function (context, JS::bind<animation_call, AnimationPlay>, data) },
	{ "isPlaying", JS::function (context, JS::bind<animation_call, AnimationIsPlaying>, data) },
	{ "stop", JS::function (context, JS::bind<animation_call, AnimationStop>, data) },
	{ "pause", JS::function (context, JS::bind<animation_call, AnimationPause>, data) },
	{ "setFrame", JS::function (context, JS::bind<animation_call, AnimationSetFrame>, data) },
	{ "getFrame", JS::function (context, JS::bind<animation_call, AnimationGetFrame>, data) },
	{ "getAnimation", JS::function (context, JS::bind<animation_call, AnimationGetAnimation>, data) },
    };

    auto& entry = this->m_animations[clockId];
    const auto result = this->makeNativeObject (std::move (properties), methods, &entry);
    entry.instance.Reset (isolate, result);
    return result;
}

bool ScriptableObjectAdapter::hasEffectHandles (const Object& object) const {
    const auto* effects = effectsOf (object);

    if (effects == nullptr) {
	return false;
    }

    return std::ranges::any_of (*effects, [this] (const ImageEffectUniquePtr& effect) {
	// the state entry comes first when a material handle is made, so it covers m_materials as well
	const auto material = this->m_materialStates.lower_bound ({ effect.get (), 0 });

	return this->m_effects.contains (effect.get ())
	    || (material != this->m_materialStates.end () && material->first.first == effect.get ());
    });
}

v8::Local<v8::Value> ScriptableObjectAdapter::effect (ImageEffect& effect) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();

    if (const auto it = this->m_effects.find (&effect); it != this->m_effects.end ()) {
	return it->second.Get (isolate);
    }

    // IEffect in live WE's order
    auto& engine = this->m_engine;
    std::vector<NativeProperty> properties = {
	{ .name = "name",
	  .get = [isolate, &effect] () -> v8::Local<v8::Value> { return JS::string (isolate, effect.name); },
	  .set =
	      [isolate, &effect] (v8::Local<v8::Value> value) {
		  const v8::TryCatch tryCatch (isolate);
		  v8::Local<v8::String> text;

		  if (value->ToString (isolate->GetCurrentContext ()).ToLocal (&text)) {
		      effect.name = JS::toString (isolate, text);
		  }
	      } },
	{ .name = "visible",
	  .get = [isolate, &effect] () -> v8::Local<v8::Value> {
	      return v8::Boolean::New (isolate, effect.visible->value->getBool ());
	  },
	  .set =
	      [&effect, &engine] (v8::Local<v8::Value> value) {
		  // the same bool descriptor as a layer's: only a boolean is taken (live probe api_cases.py effects1)
		  engine.assignPropertyJsValue (value, *effect.visible->value, "visible");
	      } },
    };

    const auto data = JS::external (isolate, &effect);
    const std::vector<std::pair<std::string, v8::Local<v8::Function>>> methods = {
	{ "getMaterial", JS::function (context, JS::bind<effect_method, EffectGetMaterial>, data) },
	{ "executeMaterialFunction",
	  JS::function (context, JS::bind<effect_method, EffectExecuteMaterialFunction>, data) },
	{ "getMaterialCount", JS::function (context, JS::bind<effect_method, EffectGetMaterialCount>, data) },
	{ "setMaterialProperty", JS::function (context, JS::bind<effect_method, EffectSetMaterialProperty>, data) },
	{ "getAnimation", JS::function (context, JS::bind<effect_method, EffectGetAnimation>, data) },
    };

    const auto result = this->makeNativeObject (std::move (properties), methods);
    this->m_effects[&effect].Reset (isolate, result);
    return result;
}

v8::Local<v8::Value> ScriptableObjectAdapter::material (ImageEffect& effect, size_t passIndex) {
    auto& engine = this->m_engine;
    const auto passOf
	= [&engine, &effect, passIndex] { return engine.getScene ().findEffectMaterial (effect, passIndex); };

    const auto groupOf = [&engine, &effect, passIndex] {
	std::string group;

	for (const auto* object : engine.getScene ().getObjectsByRenderOrder ()) {
	    const auto* effects = effectsOf (object->getObject ());

	    if (effects == nullptr) {
		continue;
	    }

	    for (size_t index = 0; index < effects->size (); index++) {
		if ((*effects)[index].get () != &effect) {
		    continue;
		}

		const auto& passes = effect.effect->passes;
		const auto materialIndex = std::count_if (
		    passes.begin (), passes.begin () + static_cast<long> (passIndex),
		    [] (const auto& cur) { return cur->material.has_value (); }
		);
		group = "obj" + std::to_string (object->getId ()) + "/fx" + std::to_string (index) + ".p"
		    + std::to_string (materialIndex) + ".";
	    }
	}

	return group;
    };

    return this->materialObject (&effect, passIndex, passOf, groupOf);
}

v8::Local<v8::Value> ScriptableObjectAdapter::ownMaterial (int objectId, size_t passIndex) {
    auto& engine = this->m_engine;
    const auto imageOf = [&engine, objectId] () -> CImage* {
	auto* object = engine.getScene ().getObject (objectId);

	return object != nullptr && object->is<CImage> () ? object->as<CImage> () : nullptr;
    };
    const auto passOf = [imageOf, passIndex] () -> CPass* {
	const auto* image = imageOf ();

	return image != nullptr ? image->getOwnMaterialPass (passIndex) : nullptr;
    };
    auto* image = imageOf ();

    if (image == nullptr) {
	return v8::Null (this->m_engine.getIsolate ());
    }

    const auto groupOf = [objectId, passIndex] {
	return "obj" + std::to_string (objectId) + "/material.p" + std::to_string (passIndex) + ".";
    };
    auto& layer = this->layerOf (*image);

    return this->materialObject (&layer, passIndex, passOf, groupOf, &layer);
}

v8::Local<v8::Value> ScriptableObjectAdapter::materialObject (
    const void* owner, size_t passIndex, const std::function<CPass*()>& passOf,
    const std::function<std::string ()>& groupOf, Layer* layer
) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();
    const auto key = std::make_pair (owner, passIndex);
    auto& engine = this->m_engine;
    auto* pass = passOf ();

    if (pass == nullptr) {
	return v8::Null (isolate);
    }

    if (const auto it = this->m_materials.find (key); it != this->m_materials.end ()) {
	return it->second.Get (isolate);
    }

    auto& state = this->m_materialStates.try_emplace (key, materialState (pass->getPass ())).first->second;
    std::vector<NativeProperty> properties;

    // own constants first, then the static IMaterial members
    for (const auto& name : pass->getMaterialConstantNames ()) {
	properties.push_back (
	    { .name = name,
	      .get = [isolate, &engine, passOf, name] () -> v8::Local<v8::Value> {
		  auto* current = passOf ();

		  if (current == nullptr) {
		      return v8::Undefined (isolate);
		  }

		  const auto* value = current->getMaterialConstant (name);
		  const int size = current->getMaterialConstantSize (name);

		  if (value == nullptr || size == 0) {
		      return v8::Undefined (isolate);
		  }

		  const bool scalar
		      = value->getType () == DynamicValue::Float || value->getType () == DynamicValue::Int;
		  const glm::vec4 vector
		      = scalar ? glm::vec4 (value->getFloat (), 0.0f, 0.0f, 0.0f) : value->getVec4 ();
		  // flag 4 floats and vec3s in degrees
		  const float factor = current->isMaterialConstantInDegrees (name) ? Maths::RAD_TO_DEG : 1.0f;

		  switch (size) {
		      case 2:
			  return engine.getAdapters ().vec2->create (glm::vec2 (vector));
		      case 3:
			  return engine.getAdapters ().vec3->create (glm::vec3 (vector) * factor);
		      case 4:
			  return engine.getAdapters ().vec4->create (vector);
		      default:
			  return v8::Number::New (isolate, static_cast<double> (value->getFloat ()) * factor);
		  }
	      },
	      .set =
		  [&engine, passOf, name] (v8::Local<v8::Value> value) {
		      auto* current = passOf ();

		      if (current == nullptr) {
			  return;
		      }

		      auto* target = current->getScriptConstant (name);

		      if (target == nullptr) {
			  return;
		      }

		      const bool inDegrees = current->isMaterialConstantInDegrees (name);

		      if (!inDegrees || target->getType () != DynamicValue::Vec3) {
			  engine.assignPropertyJsValue (value, *target, "", inDegrees);
			  return;
		      }

		      // over a copy: a value that is refused must not be converted a second time
		      const glm::vec3 before = target->getVec3 () * Maths::RAD_TO_DEG;
		      DynamicValue degrees (before);
		      engine.assignPropertyJsValue (value, degrees, "");

		      if (degrees.getVec3 () != before) {
			  target->update (degrees.getVec3 () * Maths::DEG_TO_RAD, DynamicValue::UpdateSource::Script);
		      }
		  },
	      .reflected = false }
	);
    }

    for (const auto& member : MaterialEnums) {
	if (member.values.empty ()) {
	    properties.push_back (
		{ .name = member.name,
		  .get = [isolate, &state, &member] () -> v8::Local<v8::Value> {
		      return v8::Boolean::New (isolate, state[member.byte] != 0);
		  },
		  .set =
		      [&state, &member] (v8::Local<v8::Value> value) {
			  if (value->IsBoolean ()) {
			      state[member.byte] = value->IsTrue () ? 1 : 0;
			  }
		      } }
	    );
	    continue;
	}

	properties.push_back (
	    { .name = member.name,
	      .get = [isolate, &state, &member] () -> v8::Local<v8::Value> {
		  v8::Local<v8::Value> result = v8::Undefined (isolate);

		  for (const auto& [text, value] : member.values) {
		      if (value == state[member.byte]) {
			  result = JS::string (isolate, text);
		      }
		  }

		  return result;
	      },
	      // unknown names are the first entry
	      .set =
		  [isolate, &state, &member, passOf] (v8::Local<v8::Value> value) {
		      const std::string text = JS::toString (isolate, value);
		      const auto entry = std::ranges::find_if (member.values, [&text] (const auto& cur) {
			  return text == cur.first;
		      });

		      state[member.byte]
			  = entry != member.values.end () ? entry->second : member.values.front ().second;

		      if (auto* current = passOf ()) {
			  applyMaterialByte (*current, member.byte, state[member.byte]);
		      }
		  } }
	);
    }

    const std::vector<std::pair<std::string, v8::Local<v8::Function>>> methods = {
	{ "getAnimation", JS::function (context, material_get_animation, JS::string (isolate, groupOf ())) },
    };

    const auto result = this->makeNativeObject (std::move (properties), methods, layer);
    this->m_materials[key].Reset (isolate, result);
    return result;
}

v8::Local<v8::Value> ScriptableObjectAdapter::particleInstance (Layer& layer) {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();

    if (layer.object == nullptr || !layer.object->is<CParticle> ()) {
	return v8::Undefined (isolate);
    }

    if (!layer.particleInstance.IsEmpty ()) {
	return layer.particleInstance.Get (isolate);
    }

    auto& engine = this->m_engine;
    const auto alive = [this, handle = layer.handle] () -> CParticle* {
	const auto* current = this->layerAt (handle);
	return current != nullptr && current->object != nullptr ? current->object->as<CParticle> () : nullptr;
    };
    const auto& instanceOverride = alive ()->getParticle ().instanceOverride;
    std::vector<NativeProperty> properties;

    const auto addFloat = [&] (const char* name, DynamicValue& value) {
	properties.push_back (
	    { .name = name,
	      .get = [&engine, &value, isolate, alive] () -> v8::Local<v8::Value> {
		  return alive () == nullptr ? v8::Undefined (isolate).As<v8::Value> ()
					     : engine.propertyToJs (value, "");
	      },
	      .set =
		  [&engine, &value, alive] (v8::Local<v8::Value> js) {
		      if (alive () != nullptr) {
			  engine.assignPropertyJsValue (js, value, "");
		      }
		  } }
	);
    };

    // every write only marks the struct dirty, the particle reads it live. The order is live WE's
    for (size_t i = 8; i-- > 0;) {
	for (const bool angle : { true, false }) {
	    properties.push_back (
		{ .name = (angle ? "controlpointangle" : "controlpoint") + std::to_string (i),
		  .get = [&engine, isolate, alive, i, angle] () -> v8::Local<v8::Value> {
		      auto* particle = alive ();
		      return particle == nullptr
			  ? v8::Undefined (isolate).As<v8::Value> ()
			  : makeVec3 (engine, particle->getInstanceControlPoint (i, angle)).As<v8::Value> ();
		  },
		  .set =
		      [alive, isolate, i, angle] (v8::Local<v8::Value> js) {
			  if (auto* particle = alive ()) {
			      particle->setInstanceControlPoint (
				  i, angle, readVec3 (isolate->GetCurrentContext (), js)
			      );
			  }
		      } }
	    );
	}
    }

    addFloat ("rate", *instanceOverride.rate->value);
    addFloat ("brightness", *instanceOverride.brightness->value);
    properties.push_back (
	{ .name = "colorn",
	  .get = [&engine, isolate, alive] () -> v8::Local<v8::Value> {
	      auto* particle = alive ();
	      return particle == nullptr ? v8::Undefined (isolate).As<v8::Value> ()
					 : makeVec3 (engine, particle->getInstanceColor ()).As<v8::Value> ();
	  },
	  .set =
	      [alive, isolate] (v8::Local<v8::Value> js) {
		  if (auto* particle = alive ()) {
		      particle->setInstanceColor (readVec3 (isolate->GetCurrentContext (), js));
		  }
	      } }
    );
    addFloat ("lifetime", *instanceOverride.lifetime->value);
    addFloat ("speed", *instanceOverride.speed->value);
    addFloat ("size", *instanceOverride.size->value);
    addFloat ("count", *instanceOverride.count->value);
    addFloat ("alpha", *instanceOverride.alpha->value);

    const std::vector<std::pair<std::string, v8::Local<v8::Function>>> methods = {
	{ "getAnimation", JS::function (context, JS::bind<particle_call, 0>, JS::external (isolate, layer.handle)) },
    };

    const auto result = this->makeNativeObject (std::move (properties), methods, &layer);
    layer.particleInstance.Reset (isolate, result);
    return result;
}
