#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <limits>
#include <string>

#include "BareIsolate.h"
#include "WallpaperEngine/Data/Model/DynamicValue.h"
#include "WallpaperEngine/Scripting/ScriptEngine.h"

using WallpaperEngine::Data::Model::DynamicValue;
using WallpaperEngine::Scripting::jsToDynamicValue;
using WallpaperEngine::Testing::BareIsolate;

namespace {
bool returns (BareIsolate& isolate, DynamicValue& property, const std::string& expression) {
    bool taken = false;

    isolate.inContext ([&] (v8::Local<v8::Context> context) {
	v8::Local<v8::Script> script;
	v8::Local<v8::Value> result;

	REQUIRE (
	    v8::Script::Compile (context, WallpaperEngine::Scripting::JS::string (isolate.isolate, expression))
		.ToLocal (&script)
	);
	REQUIRE (script->Run (context).ToLocal (&result));

	taken = jsToDynamicValue (isolate.isolate, result, property);
    });

    return taken;
}
}

// WE 2.8.42
TEST_CASE ("A script's number goes to every component of a vector property") {
    BareIsolate isolate;
    DynamicValue vec2 (glm::vec2 (1.0f, 2.0f));
    DynamicValue vec3 (glm::vec3 (1.0f, 2.0f, 3.0f));
    DynamicValue vec4 (glm::vec4 (1.0f, 2.0f, 3.0f, 4.0f));

    CHECK (returns (isolate, vec2, "5"));
    CHECK (returns (isolate, vec3, "0.5"));
    CHECK (returns (isolate, vec4, "-2"));
    CHECK (vec2.getVec2 () == glm::vec2 (5.0f));
    CHECK (vec3.getVec3 () == glm::vec3 (0.5f));
    CHECK (vec4.getVec4 () == glm::vec4 (-2.0f));
    CHECK (vec3.getType () == DynamicValue::Vec3);
}

TEST_CASE ("A script's Vec of the property's size sets the vector") {
    BareIsolate isolate;
    DynamicValue vec3 (glm::vec3 (0.2f, 0.4f, 0.6f));

    CHECK (returns (isolate, vec3, "({ x: 1, y: 0.5, z: 0.25 })"));
    CHECK (vec3.getVec3 () == glm::vec3 (1.0f, 0.5f, 0.25f));

    DynamicValue vec2 (glm::vec2 (0.0f));

    CHECK (returns (isolate, vec2, "({ x: 3, y: 4 })"));
    CHECK (vec2.getVec2 () == glm::vec2 (3.0f, 4.0f));

    DynamicValue vec4 (glm::vec4 (0.0f));

    CHECK (returns (isolate, vec4, "({ x: 1, y: 2, z: 3, w: 4 })"));
    CHECK (vec4.getVec4 () == glm::vec4 (1.0f, 2.0f, 3.0f, 4.0f));
}

TEST_CASE ("A script's Vec with more components than the property keeps the property's size") {
    BareIsolate isolate;
    DynamicValue vec3 (glm::vec3 (0.0f));
    DynamicValue vec2 (glm::vec2 (0.0f));

    CHECK (returns (isolate, vec3, "({ x: 1, y: 2, z: 3, w: 4 })"));
    CHECK (vec3.getType () == DynamicValue::Vec3);
    CHECK (vec3.getVec3 () == glm::vec3 (1.0f, 2.0f, 3.0f));

    CHECK (returns (isolate, vec2, "({ x: 1, y: 2, z: 3 })"));
    CHECK (vec2.getType () == DynamicValue::Vec2);
    CHECK (vec2.getVec2 () == glm::vec2 (1.0f, 2.0f));
}

TEST_CASE ("A script's Vec with too few components leaves the vector as it was") {
    BareIsolate isolate;
    DynamicValue vec3 (glm::vec3 (0.2f, 0.4f, 0.6f));
    DynamicValue vec4 (glm::vec4 (1.0f, 2.0f, 3.0f, 4.0f));

    CHECK_FALSE (returns (isolate, vec3, "({ x: 1, y: 0.5 })"));
    CHECK_FALSE (returns (isolate, vec3, "({ x: 1 })"));
    CHECK_FALSE (returns (isolate, vec3, "({})"));
    CHECK (vec3.getVec3 () == glm::vec3 (0.2f, 0.4f, 0.6f));

    CHECK_FALSE (returns (isolate, vec4, "({ x: 9, y: 9 })"));
    CHECK (vec4.getVec4 () == glm::vec4 (1.0f, 2.0f, 3.0f, 4.0f));
}

TEST_CASE ("A colour held as a Vec4 takes a Vec3 and keeps its alpha") {
    BareIsolate isolate;
    DynamicValue colour (glm::vec4 (0.2f, 0.4f, 0.6f, 0.5f));

    CHECK (returns (isolate, colour, "({ x: 1, y: 0.5, z: 0.25 })"));
    CHECK (colour.getType () == DynamicValue::Vec4);
    CHECK (colour.getVec4 () == glm::vec4 (1.0f, 0.5f, 0.25f, 0.5f));
}

TEST_CASE ("A script's component that is no number leaves the vector as it was") {
    BareIsolate isolate;
    DynamicValue vec3 (glm::vec3 (0.2f, 0.4f, 0.6f));

    CHECK_FALSE (returns (isolate, vec3, "({ x: '1', y: 2, z: 3 })"));
    CHECK_FALSE (returns (isolate, vec3, "({ x: 1, y: null, z: 3 })"));
    CHECK_FALSE (returns (isolate, vec3, "({ x: 1, y: 2, z: undefined })"));
    CHECK (vec3.getVec3 () == glm::vec3 (0.2f, 0.4f, 0.6f));
}

TEST_CASE ("A string for a vector property is ignored like live WE does") {
    BareIsolate isolate;
    DynamicValue vec3 (glm::vec3 (0.2f, 0.4f, 0.6f));
    DynamicValue vec2 (glm::vec2 (7.0f, 8.0f));

    // Vec + number in a script gives such a string (2719499501's firelight flicker)
    for (const char* text : { "'1 0.5 0.25'", "'1 0.5'", "'1'", "''", "'abc'", "'1,0.5,0.25'", "'Infinity 0 0'",
			      "'1 0.76078 0.41961 10.37'" }) {
	CAPTURE (text);
	CHECK_FALSE (returns (isolate, vec3, text));
	CHECK_FALSE (returns (isolate, vec2, text));
    }

    CHECK (vec3.getType () == DynamicValue::Vec3);
    CHECK (vec3.getVec3 () == glm::vec3 (0.2f, 0.4f, 0.6f));
    CHECK (vec2.getVec2 () == glm::vec2 (7.0f, 8.0f));
}

TEST_CASE ("Booleans, arrays and nothing leave a vector property alone") {
    BareIsolate isolate;
    DynamicValue vec3 (glm::vec3 (0.2f, 0.4f, 0.6f));

    for (const char* text : { "true", "false", "[1, 2, 3]", "null", "undefined", "(function () {})" }) {
	CAPTURE (text);
	CHECK_FALSE (returns (isolate, vec3, text));
    }

    CHECK (vec3.getType () == DynamicValue::Vec3);
    CHECK (vec3.getVec3 () == glm::vec3 (0.2f, 0.4f, 0.6f));
}

TEST_CASE ("Scalar properties keep taking what a script returns") {
    BareIsolate isolate;
    DynamicValue number (1.0f);
    DynamicValue flag (false);
    DynamicValue text (std::string ("a"));

    CHECK (returns (isolate, number, "0.25"));
    CHECK (number.getFloat () == 0.25f);
    CHECK (returns (isolate, flag, "true"));
    CHECK (flag.getBool ());
    CHECK (returns (isolate, text, "'b'"));
    CHECK (text.getString () == "b");
}

// live WE (Windows VM, 3598757490's clock hand with `return 300;`): an integer result on a rad2deg effect constant is
// still degrees, the constant is a float uniform whatever the JSON default ("value": 0) made of the value
TEST_CASE ("A rad2deg constant holds an angle for an Int typed value too") {
    using WallpaperEngine::Scripting::holdsAngleConstant;

    CHECK (holdsAngleConstant (DynamicValue (0), true));
    CHECK (holdsAngleConstant (DynamicValue (0.5f), true));
    CHECK_FALSE (holdsAngleConstant (DynamicValue (0), false));
    CHECK_FALSE (holdsAngleConstant (DynamicValue (std::string ("0")), true));
    CHECK_FALSE (holdsAngleConstant (DynamicValue (glm::vec3 (0.0f)), true));
}

// live WE 2.9.74, tools/wecompare/probes/vector_digits.py
TEST_CASE ("A setting's float becomes the decimal number it was written as") {
    using WallpaperEngine::Scripting::decimalOf;

    CHECK (decimalOf (0.42353f) == 0.42353);
    CHECK (decimalOf (-0.1f) == -0.1);
    CHECK (decimalOf (0.0f) == 0.0);
    CHECK (decimalOf (100.0f) == 100.0);
    CHECK (decimalOf (1e-7f) == 1e-7);
    CHECK (decimalOf (16777216.0f) == 16777216.0);
    CHECK (static_cast<float> (decimalOf (0.3333333432674408f)) == 0.3333333432674408f);
    CHECK (std::isinf (decimalOf (std::numeric_limits<float>::infinity ())));
    CHECK (std::isnan (decimalOf (std::numeric_limits<float>::quiet_NaN ())));
}
