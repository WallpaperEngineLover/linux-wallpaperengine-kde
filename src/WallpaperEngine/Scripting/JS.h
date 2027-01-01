#pragma once

#include <v8.h>

#include <initializer_list>
#include <string>
#include <string_view>

// V8 helpers, plus calls whose signature changed between distro V8 versions (10.2 in Ubuntu 24.04's libnode up to 14.x)
namespace WallpaperEngine::Scripting::JS {
v8::Platform& platform ();

// sets TZ to the local IANA zone when unset or a path, ICU loses DST otherwise; call before other threads start
void useNamedTimeZone ();

inline v8::Local<v8::String> string (v8::Isolate* isolate, std::string_view text) {
    return v8::String::NewFromUtf8 (isolate, text.data (), v8::NewStringType::kNormal, static_cast<int> (text.size ()))
	.ToLocalChecked ();
}

inline v8::Local<v8::String> name (v8::Isolate* isolate, std::string_view text) {
    return v8::String::NewFromUtf8 (
	       isolate, text.data (), v8::NewStringType::kInternalized, static_cast<int> (text.size ())
    )
	.ToLocalChecked ();
}

inline std::string toString (v8::Isolate* isolate, v8::Local<v8::Value> value) {
    const v8::String::Utf8Value text (isolate, value);

    return *text == nullptr ? std::string () : std::string (*text, text.length ());
}

inline v8::Local<v8::External> external (v8::Isolate* isolate, void* pointer) {
#if V8_MAJOR_VERSION > 14 || (V8_MAJOR_VERSION == 14 && V8_MINOR_VERSION >= 6)
    return v8::External::New (isolate, pointer, v8::kExternalPointerTypeTagDefault);
#else
    return v8::External::New (isolate, pointer);
#endif
}

template <typename T> T* unwrap (v8::Local<v8::Value> value) {
    if (value.IsEmpty () || !value->IsExternal ()) {
	return nullptr;
    }

#if V8_MAJOR_VERSION > 14 || (V8_MAJOR_VERSION == 14 && V8_MINOR_VERSION >= 6)
    return static_cast<T*> (value.As<v8::External> ()->Value (v8::kExternalPointerTypeTagDefault));
#else
    return static_cast<T*> (value.As<v8::External> ()->Value ());
#endif
}

inline v8::Local<v8::Array> data (v8::Isolate* isolate, std::initializer_list<v8::Local<v8::Value>> values) {
    // Array::New wants a mutable pointer
    v8::Local<v8::Value> elements[8];
    size_t count = 0;

    for (const auto& value : values) {
	elements[count++] = value;
    }

    return v8::Array::New (isolate, elements, count);
}

inline v8::Local<v8::Value> dataAt (const v8::FunctionCallbackInfo<v8::Value>& info, uint32_t index) {
    return info.Data ().As<v8::Array> ()->Get (info.GetIsolate ()->GetCurrentContext (), index).ToLocalChecked ();
}

/**
 * The callback with a net around it: scripts call native code through generated code the unwinder cannot cross, so a
 * C++ exception that leaves a callback ends the process. The returned stand-in turns it into a JavaScript Error (and
 * logs it). One per distinct callback, taken from a fixed pool; past the pool the callback is returned as it is.
 */
v8::FunctionCallback guard (v8::FunctionCallback callback);

/** A native function the way scenescript64 hands them out: no name, length as given (0 for WE's own methods) */
inline v8::Local<v8::Function> function (
    v8::Local<v8::Context> context, v8::FunctionCallback callback, v8::Local<v8::Value> data = {}, int length = 0
) {
    return v8::Function::New (context, guard (callback), data, length, v8::ConstructorBehavior::kThrow)
	.ToLocalChecked ();
}

template <void (*Callback) (const v8::FunctionCallbackInfo<v8::Value>&, int), int Magic>
void bind (const v8::FunctionCallbackInfo<v8::Value>& info) {
    Callback (info, Magic);
}

inline void
set (v8::Local<v8::Context> context, v8::Local<v8::Object> object, std::string_view key, v8::Local<v8::Value> value) {
    object->Set (context, name (v8::Isolate::GetCurrent (), key), value).Check ();
}

inline void define (
    v8::Local<v8::Context> context, v8::Local<v8::Object> object, std::string_view key, v8::Local<v8::Value> value
) {
    object->CreateDataProperty (context, name (v8::Isolate::GetCurrent (), key), value).Check ();
}

inline void defineConstant (
    v8::Local<v8::Context> context, v8::Local<v8::Object> object, std::string_view key, v8::Local<v8::Value> value
) {
    object
	->DefineOwnProperty (
	    context, name (v8::Isolate::GetCurrent (), key), value,
	    static_cast<v8::PropertyAttribute> (v8::ReadOnly | v8::DontEnum | v8::DontDelete)
	)
	.Check ();
}

inline v8::Local<v8::Value> get (v8::Local<v8::Context> context, v8::Local<v8::Value> object, std::string_view key) {
    if (!object->IsObject ()) {
	return v8::Undefined (v8::Isolate::GetCurrent ());
    }

    v8::Local<v8::Value> result;

    if (!object.As<v8::Object> ()->Get (context, name (v8::Isolate::GetCurrent (), key)).ToLocal (&result)) {
	return v8::Undefined (v8::Isolate::GetCurrent ());
    }

    return result;
}

inline v8::Local<v8::Value> get (v8::Local<v8::Context> context, v8::Local<v8::Value> object, uint32_t index) {
    v8::Local<v8::Value> result;

    if (!object->IsObject () || !object.As<v8::Object> ()->Get (context, index).ToLocal (&result)) {
	return v8::Undefined (v8::Isolate::GetCurrent ());
    }

    return result;
}

inline double toNumber (v8::Local<v8::Context> context, v8::Local<v8::Value> value, double fallback = 0.0) {
    return value->NumberValue (context).FromMaybe (fallback);
}

inline void
setPrototype (v8::Local<v8::Context> context, v8::Local<v8::Object> object, v8::Local<v8::Value> prototype) {
#if V8_MAJOR_VERSION > 13 || (V8_MAJOR_VERSION == 13 && V8_MINOR_VERSION >= 6)
    object->SetPrototypeV2 (context, prototype).Check ();
#else
    object->SetPrototype (context, prototype).Check ();
#endif
}

inline v8::Local<v8::Value> prototypeOf (const v8::Local<v8::Value> object) {
#if V8_MAJOR_VERSION > 13 || (V8_MAJOR_VERSION == 13 && V8_MINOR_VERSION >= 6)
    return object.As<v8::Object> ()->GetPrototypeV2 ();
#else
    return object.As<v8::Object> ()->GetPrototype ();
#endif
}

inline void throwTypeError (v8::Isolate* isolate, std::string_view message) {
    isolate->ThrowException (v8::Exception::TypeError (string (isolate, message)));
}

inline void throwSyntaxError (v8::Isolate* isolate, std::string_view message) {
    isolate->ThrowException (v8::Exception::SyntaxError (string (isolate, message)));
}

inline void throwRangeError (v8::Isolate* isolate, std::string_view message) {
    isolate->ThrowException (v8::Exception::RangeError (string (isolate, message)));
}

inline void throwReferenceError (v8::Isolate* isolate, std::string_view message) {
    isolate->ThrowException (v8::Exception::ReferenceError (string (isolate, message)));
}

/** While a module's top level code runs: throws "<name> cannot be <verb> from global scope." and returns true */
bool rejectInModuleBody (const v8::FunctionCallbackInfo<v8::Value>& info, std::string_view name, std::string_view verb);

/** While an editorDraw export runs: throws "<name> cannot be called from editorDraw." and returns true */
bool rejectInEditorDraw (const v8::FunctionCallbackInfo<v8::Value>& info, std::string_view name = "This function");

/** Setter of a read only data property (the callback's data is its name): V8's own TypeError of a strict script */
void throwReadOnly (const v8::FunctionCallbackInfo<v8::Value>& info);

/** A property with a getter and a setter that only throws, WE's read only members of scene objects */
// marks the setters of defineReadOnlyAccessor: such a property counts as not writable (engine.animate)
inline v8::Local<v8::Private> readOnlyMark (v8::Isolate* isolate) {
    return v8::Private::ForApi (isolate, v8::String::NewFromUtf8Literal (isolate, "lwe.readOnly"));
}

inline void defineReadOnlyAccessor (
    v8::Local<v8::Context> context, v8::Local<v8::Object> object, std::string_view key, v8::FunctionCallback getter
) {
    auto* isolate = v8::Isolate::GetCurrent ();

    const auto setter = function (context, throwReadOnly, name (isolate, key), 1);

    setter->SetPrivate (context, readOnlyMark (isolate), v8::True (isolate)).Check ();
    object->SetAccessorProperty (name (isolate, key), function (context, getter), setter);
}

inline v8::ScriptOrigin origin (v8::Isolate* isolate, std::string_view resource, bool module) {
    // V8 12 added the constructor without the isolate, 13 dropped the old one
#if V8_MAJOR_VERSION >= 12
    return { string (isolate, resource), 0, 0, false, -1, {}, false, false, module };
#else
    return { isolate, string (isolate, resource), 0, 0, false, -1, {}, false, false, module };
#endif
}
}
