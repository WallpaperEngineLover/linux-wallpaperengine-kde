#include <catch2/catch_test_macros.hpp>

#include <string>

#include "BareIsolate.h"
#include "WallpaperEngine/Scripting/Builtins.generated.h"

using WallpaperEngine::Scripting::SCENE_SCRIPT_BUILTINS;
using WallpaperEngine::Testing::BareIsolate;

namespace {
std::string evaluate (BareIsolate& isolate, const std::string& source) {
    return isolate.run (source, [&] (v8::Local<v8::Context>, v8::Local<v8::Value> result) {
	return WallpaperEngine::Scripting::JS::toString (isolate.isolate, result);
    });
}

BareIsolate& withBuiltins (BareIsolate& isolate) {
    REQUIRE (evaluate (isolate, SCENE_SCRIPT_BUILTINS) != "");
    return isolate;
}
}

// V8 14.7 of live WE 2.8.42 has these, the system's V8 may not (tools/wecompare/probes/api_cases.py jsenv8)
TEST_CASE ("Map and WeakMap getOrInsert keep an existing value") {
    BareIsolate isolate;

    withBuiltins (isolate);
    CHECK (
	evaluate (
	    isolate,
	    "const m = new Map([[1, 'a']]); [m.getOrInsert(1, 'x'), m.getOrInsert(2, 'y'), m.size, "
	    "m.getOrInsertComputed(3, k => 'c' + k), m.getOrInsertComputed(3, k => 'z'), m.size].join()"
	)
	== "a,y,2,c3,c3,3"
    );
    CHECK (evaluate (isolate, "new WeakMap().getOrInsert(1, 2)").starts_with ("throws: TypeError"));
    CHECK (
	evaluate (isolate, "new Map().getOrInsertComputed(1, 5)")
	== "throws: TypeError: Map.prototype.getOrInsertComputed is not a function"
    );
}

TEST_CASE ("Math.sumPrecise sums exactly") {
    BareIsolate isolate;

    withBuiltins (isolate);
    CHECK (
	evaluate (
	    isolate,
	    "[Math.sumPrecise([0.1, 0.2, 0.3]), Math.sumPrecise([1e20, 0.1, -1e20]), "
	    "Math.sumPrecise([1e308, 1e308, -1e308]), Math.sumPrecise([5e-324, 5e-324]), "
	    "Math.sumPrecise([Number.MAX_VALUE, Number.MAX_VALUE]), Math.sumPrecise([Infinity, -Infinity])]"
	    ".join(' ')"
	)
	== "0.6 0.1 1e+308 1e-323 Infinity NaN"
    );
    CHECK (
	evaluate (isolate, "Object.is(Math.sumPrecise([-0, -0]), -0) && Object.is(Math.sumPrecise([]), -0)") == "true"
    );
    CHECK (
	evaluate (isolate, "Math.sumPrecise([1, '2'])")
	== "throws: TypeError: Type of 'Iterator value' must be 'number', found 'string'"
    );
}

TEST_CASE ("Math.sumPrecise rounds ties to even and keeps tiny parts") {
    BareIsolate isolate;

    withBuiltins (isolate);
    CHECK (
	evaluate (
	    isolate,
	    "[Math.sumPrecise([2 ** 53, 1]), Math.sumPrecise([2 ** 53, 1, 1]), "
	    "Math.sumPrecise([2 ** 53, 1, 2 ** -20]), Math.sumPrecise([1, 2 ** -53]), "
	    "Math.sumPrecise([1, 2 ** -53, 2 ** -105]), Math.sumPrecise([1e16, 1, 1, 1, 1, -1e16])].join(' ')"
	)
	== "9007199254740992 9007199254740994 9007199254740994 1 1.0000000000000002 4"
    );
}

TEST_CASE ("Uint8Array hex and base64 conversions") {
    BareIsolate isolate;

    withBuiltins (isolate);
    CHECK (
	evaluate (
	    isolate,
	    "[Uint8Array.fromHex('00ff10').join(), new Uint8Array([0, 255, 16]).toHex(), "
	    "new Uint8Array([104, 105]).toBase64(), Uint8Array.fromBase64('aGk=').join(), "
	    "new Uint8Array([251, 255]).toBase64({alphabet: 'base64url'}), "
	    "new Uint8Array([104]).toBase64({omitPadding: true})].join(' ')"
	)
	== "0,255,16 00ff10 aGk= 104,105 -_8= aA"
    );
    CHECK (evaluate (isolate, "Uint8Array.fromBase64('a')").starts_with ("throws: SyntaxError"));
    CHECK (
	evaluate (isolate, "Uint8Array.fromBase64('aGk==')")
	== "throws: SyntaxError: Found a character that cannot be part of a valid base64 string."
    );
    CHECK (
	evaluate (isolate, "Uint8Array.fromBase64('aGl=', {lastChunkHandling: 'strict'})")
	== "throws: SyntaxError: The base64 input terminates with non-zero padding bits."
    );
    CHECK (
	evaluate (isolate, "Uint8Array.fromBase64('aGk=', {alphabet: 'nope'})")
	== "throws: TypeError: invalid option nope"
    );
    CHECK (
	evaluate (isolate, "const u = new Uint8Array(4); JSON.stringify([u.setFromHex('0102'), [...u]])")
	== "[{\"read\":4,\"written\":2},[1,2,0,0]]"
    );
}

TEST_CASE ("Iterator.concat chains iterables") {
    BareIsolate isolate;

    withBuiltins (isolate);
    CHECK (
	evaluate (isolate, "[...Iterator.concat([1, 2], new Set([3]), (function* () { yield 4; })())].join()")
	== "1,2,3,4"
    );
    CHECK (evaluate (isolate, "Iterator.concat(5)") == "throws: TypeError: Iterator.concat called on non-object");
    CHECK (evaluate (isolate, "Iterator.concat({})") == "throws: TypeError: #<Object> is not iterable");
    CHECK (evaluate (isolate, "Object.prototype.toString.call(Iterator.concat([1]))") == "[object Iterator Helper]");
}
