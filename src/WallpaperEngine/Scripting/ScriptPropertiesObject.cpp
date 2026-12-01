#include "ScriptPropertiesObject.h"

#include "JS.h"
#include "ScriptEngine.h"
#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"

#include <algorithm>

using namespace WallpaperEngine::Scripting;

namespace {
ScriptPropertiesObject& objectOf (const v8::FunctionCallbackInfo<v8::Value>& info) {
    return ScriptEngine::from (info.GetIsolate ()).getScriptPropertiesObject ();
}

// V8's own message for reading a member of null or undefined; true when it was thrown
bool throwIfNullish (v8::Isolate* isolate, const v8::Local<v8::Value> value, const char* property) {
    if (!value->IsNullOrUndefined ()) {
	return false;
    }

    JS::throwTypeError (
	isolate,
	std::string ("Cannot read properties of ") + (value->IsNull () ? "null" : "undefined") + " (reading '"
	    + property + "')"
    );

    return true;
}

void scriptproperty_get (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto* isolate = info.GetIsolate ();
    auto* instance = objectOf (info).instanceAt (JS::unwrap<void> (JS::dataAt (info, 0)));
    const std::string name = JS::toString (isolate, JS::dataAt (info, 1));

    if (instance == nullptr) {
	return;
    }

    if (const auto it = instance->assigned.find (name); it != instance->assigned.end ()) {
	info.GetReturnValue ().Set (it->second.Get (isolate));
	return;
    }

    try {
	const auto& properties = instance->value->getProperties ();
	if (const auto it = properties.find (name); it != properties.end ()) {
	    info.GetReturnValue ().Set (ScriptEngine::from (isolate).dynamicToJs (*it->second->value));
	}
    } catch (const std::exception& e) {
	JS::throwTypeError (isolate, "scriptProperties." + name + ": " + e.what ());
    }
}

void scriptproperty_set (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto* isolate = info.GetIsolate ();
    auto* instance = objectOf (info).instanceAt (JS::unwrap<void> (JS::dataAt (info, 0)));

    if (instance != nullptr && info.Length () > 0) {
	instance->assigned[JS::toString (isolate, JS::dataAt (info, 1))].Reset (isolate, info[0]);
    }
}

// WE's baseclasses.js createScriptProperties: vars[name] = options.value (a combo takes its first option's value) and
// vars[name + '_config'] = { order, label, ... }. Run against live WE (probes/api_cases.py sprops): a missing options
// argument is V8's own TypeError, a string argument gives the name "undefined", a name added twice keeps the last value
// kind: 0 slider, 1 combo, 2 checkbox, text and color
void scriptpropertiescreator_add (const v8::FunctionCallbackInfo<v8::Value>& info, int kind) {
    auto* isolate = info.GetIsolate ();
    const auto context = isolate->GetCurrentContext ();
    auto* creator = objectOf (info).creatorOf (info.This ());

    if (creator == nullptr) {
	info.GetReturnValue ().Set (info.This ());
	return;
    }

    const v8::Local<v8::Value> options = info.Length () > 0 ? info[0] : v8::Undefined (isolate).As<v8::Value> ();

    if (throwIfNullish (isolate, options, "name")) {
	return;
    }

    const auto name = JS::get (context, options, "name");
    v8::Local<v8::Value> value;

    if (kind == 1) {
	const auto list = JS::get (context, options, "options");

	if (throwIfNullish (isolate, list, "0")) {
	    return;
	}

	const auto first = JS::get (context, list, 0u);

	if (throwIfNullish (isolate, first, "value")) {
	    return;
	}

	value = JS::get (context, first, "value");
    } else {
	value = JS::get (context, options, "value");
    }

    const v8::Local<v8::Object> config = v8::Object::New (isolate);

    JS::set (context, config, "order", v8::Integer::New (isolate, creator->order++));
    JS::set (context, config, "label", JS::get (context, options, "label"));

    if (kind == 0) {
	JS::set (context, config, "min", JS::get (context, options, "min"));
	JS::set (context, config, "max", JS::get (context, options, "max"));
	JS::set (
	    context, config, "mode",
	    JS::get (context, options, "integer")->IsTrue () ? JS::string (isolate, "int").As<v8::Value> ()
							     : v8::Undefined (isolate).As<v8::Value> ()
	);
    } else if (kind == 1) {
	JS::set (context, config, "options", JS::get (context, options, "options"));
	JS::set (context, config, "mode", JS::string (isolate, "combo"));
    }

    JS::set (context, info.This (), "order", v8::Integer::New (isolate, creator->order));

    const std::string key = JS::toString (isolate, name);
    const auto existing = std::ranges::find (creator->defaults, key, &ScriptPropertiesObject::Setting::name);

    if (existing != creator->defaults.end ()) {
	existing->value.Reset (isolate, value);
	existing->config.Reset (isolate, config);
    } else {
	creator->defaults.push_back (
	    { key, v8::Global<v8::Value> (isolate, value), v8::Global<v8::Value> (isolate, config) }
	);
    }

    info.GetReturnValue ().Set (info.This ());
}

void scriptpropertiescreator_finish (const v8::FunctionCallbackInfo<v8::Value>& info) {
    auto* isolate = info.GetIsolate ();
    const auto context = isolate->GetCurrentContext ();
    auto& object = objectOf (info);
    auto* creator = object.creatorOf (info.This ());
    const auto* module = object.getEngine ().getRunningModule ();

    if (creator == nullptr) {
	return;
    }

    if (!creator->result.IsEmpty ()) {
	info.GetReturnValue ().Set (creator->result.Get (isolate));
	return;
    }

    if (module == nullptr) {
	sLog.error ("scriptpropertiescreator_finish: no running module - scriptProperties will be undefined");
	return;
    }

    auto& instance = object.newInstance (module->value);

    // a plain object like WE's createScriptProperties: settings are own enumerable properties holding the add*()
    const v8::Local<v8::Object> result = v8::Object::New (isolate);

    for (auto& setting : creator->defaults) {
	const auto& name = setting.name;

	if (!instance.assigned.contains (name)) {
	    instance.assigned[name].Reset (isolate, setting.value.Get (isolate));
	}

	const auto data = JS::data (isolate, { JS::external (isolate, instance.handle), JS::string (isolate, name) });

	// WE stores the value with a plain assignment, which for `__proto__` is the prototype setter: a number there
	// changes nothing and no own key appears (live probe api_cases.py sprops3_4)
	if (name != "__proto__") {
	    result->SetAccessorProperty (
		JS::name (isolate, name), JS::function (context, scriptproperty_get, data),
		JS::function (context, scriptproperty_set, data, 1)
	    );
	}
	JS::set (context, result, name + "_config", setting.config.Get (isolate));
    }

    creator->result.Reset (isolate, result);
    info.GetReturnValue ().Set (result);
}

void scriptpropertiescreator_create (const v8::FunctionCallbackInfo<v8::Value>& info) {
    info.GetReturnValue ().Set (objectOf (info).newCreator ());
}
}

void ScriptPropertiesObject::deliverValues (Data::Model::DynamicValue& value) {
    std::erase_if (this->m_undelivered, [&] (Instance* instance) {
	if (instance->value != &value) {
	    return false;
	}

	for (const auto& [name, unused] : value.getProperties ()) {
	    instance->assigned.erase (name);
	}

	return true;
    });
}

void ScriptPropertiesObject::release (const Data::Model::DynamicValue& value) {
    std::erase_if (this->m_undelivered, [&] (const Instance* instance) { return instance->value == &value; });

    std::erase_if (this->m_instances, [&] (const std::unique_ptr<Instance>& instance) {
	if (instance->value != &value) {
	    return false;
	}

	this->m_instanceHandles.release (instance->handle);
	return true;
    });

    std::erase_if (this->m_creators, [&] (const std::unique_ptr<Creator>& creator) {
	if (creator->owner != &value) {
	    return false;
	}

	this->m_creatorHandles.release (creator->handle);
	return true;
    });
}

void ScriptPropertiesObject::rebind (const Data::Model::DynamicValue& from, Data::Model::DynamicValue& to) {
    for (const auto& instance : this->m_instances) {
	if (instance->value == &from) {
	    instance->value = &to;
	}
    }

    for (const auto& creator : this->m_creators) {
	if (creator->owner == &from) {
	    creator->owner = &to;
	}
    }
}

void ScriptPropertiesObject::userPropertiesChanged (const std::vector<std::string>& names) {
    for (const auto& instance : this->m_instances) {
	for (const auto& [name, setting] : instance->value->getProperties ()) {
	    if (setting != nullptr && setting->property != nullptr
		&& std::ranges::find (names, setting->property->name) != names.end ()) {
		instance->assigned.erase (name);
	    }
	}
    }
}

ScriptPropertiesObject::ScriptPropertiesObject (ScriptEngine& engine, Render::Wallpapers::CScene& scene) :
    m_scene (scene), m_engine (engine) {
    auto* isolate = engine.getIsolate ();
    const auto context = engine.getContext ();
    const v8::Local<v8::Object> prototype = v8::Object::New (isolate);

    JS::define (
	context, prototype, "addSlider", JS::function (context, JS::bind<scriptpropertiescreator_add, 0>, {}, 1)
    );
    JS::define (
	context, prototype, "addCheckbox", JS::function (context, JS::bind<scriptpropertiescreator_add, 2>, {}, 1)
    );
    JS::define (context, prototype, "addText", JS::function (context, JS::bind<scriptpropertiescreator_add, 2>, {}, 1));
    JS::define (
	context, prototype, "addCombo", JS::function (context, JS::bind<scriptpropertiescreator_add, 1>, {}, 1)
    );
    JS::define (
	context, prototype, "addColor", JS::function (context, JS::bind<scriptpropertiescreator_add, 2>, {}, 1)
    );
    JS::define (context, prototype, "finish", JS::function (context, scriptpropertiescreator_finish));

    this->m_creatorPrototype.Reset (isolate, prototype);
    this->m_creatorKey.Reset (isolate, v8::Private::New (isolate, JS::string (isolate, "IScriptPropertiesCreator")));

    // replaces the one baseclasses.js defines, ours is wired to the scene's property values
    JS::define (
	context, engine.getGlobalThis (), "createScriptProperties",
	JS::function (context, scriptpropertiescreator_create)
    );
}

v8::Local<v8::Object> ScriptPropertiesObject::newCreator () {
    auto* isolate = this->m_engine.getIsolate ();
    const auto context = this->m_engine.getContext ();
    const v8::Local<v8::Object> creator = v8::Object::New (isolate);
    const auto* module = this->m_engine.getRunningModule ();
    auto& state = *this->m_creators.emplace_back (std::make_unique<Creator> ());

    state.owner = module == nullptr ? nullptr : &module->value;
    state.handle = this->m_creatorHandles.insert (&state);

    // own enumerable members in the order of WE's object literal: order, addSlider, addCheckbox, addText, addCombo,
    // addColor, finish
    const auto prototype = this->m_creatorPrototype.Get (isolate);

    JS::define (context, creator, "order", v8::Integer::New (isolate, 0));

    for (const char* member : { "addSlider", "addCheckbox", "addText", "addCombo", "addColor", "finish" }) {
	JS::define (context, creator, member, JS::get (context, prototype, member));
    }

    creator->SetPrivate (context, this->m_creatorKey.Get (isolate), JS::external (isolate, state.handle)).Check ();

    return creator;
}

ScriptPropertiesObject::Creator* ScriptPropertiesObject::creatorOf (v8::Local<v8::Value> value) {
    if (!value->IsObject ()) {
	return nullptr;
    }

    auto* isolate = this->m_engine.getIsolate ();
    v8::Local<v8::Value> state;

    if (!value.As<v8::Object> ()
	     ->GetPrivate (this->m_engine.getContext (), this->m_creatorKey.Get (isolate))
	     .ToLocal (&state)) {
	return nullptr;
    }

    return this->m_creatorHandles.find (JS::unwrap<void> (state));
}

ScriptPropertiesObject::Instance& ScriptPropertiesObject::newInstance (Data::Model::DynamicValue& value) {
    auto& instance = *this->m_instances.emplace_back (std::make_unique<Instance> (Instance { .value = &value }));

    instance.handle = this->m_instanceHandles.insert (&instance);
    this->m_undelivered.push_back (&instance);

    return instance;
}
