#include <catch2/catch_test_macros.hpp>

#include "BareIsolate.h"

using WallpaperEngine::Testing::BareIsolate;
namespace JS = WallpaperEngine::Scripting::JS;

namespace {
void getNumber (const v8::FunctionCallbackInfo<v8::Value>& info) { info.GetReturnValue ().Set (0.5); }
}

// engine.animate refuses such a property ("The animation property is not writable.", live WE 2.9.74 for
// engine.timeOfDay, engine.frametime and input.cursorWorldPosition: probes/api_cases.py effects_animate29d)
TEST_CASE ("the API's read only accessors carry the mark engine.animate looks for", "[scripting]") {
    BareIsolate bare;

    bare.inContext ([&bare] (v8::Local<v8::Context> context) {
	const auto object = v8::Object::New (bare.isolate);

	JS::defineReadOnlyAccessor (context, object, "timeOfDay", getNumber);
	JS::define (context, object, "plain", v8::Number::New (bare.isolate, 1));

	v8::Local<v8::Value> descriptor;

	REQUIRE (
	    object->GetOwnPropertyDescriptor (context, JS::name (bare.isolate, "timeOfDay")).ToLocal (&descriptor)
	);

	const auto setter = JS::get (context, descriptor, "set");

	REQUIRE (setter->IsFunction ());
	CHECK (setter.As<v8::Function> ()->HasPrivate (context, JS::readOnlyMark (bare.isolate)).FromJust ());
	CHECK (JS::get (context, object, "timeOfDay")->NumberValue (context).FromJust () == 0.5);

	REQUIRE (object->GetOwnPropertyDescriptor (context, JS::name (bare.isolate, "plain")).ToLocal (&descriptor));
	CHECK (JS::get (context, descriptor, "set")->IsUndefined ());
    });
}
