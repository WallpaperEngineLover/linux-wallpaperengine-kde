#include <catch2/catch_test_macros.hpp>

#include <string>

#include "BareIsolate.h"
#include "WallpaperEngine/Scripting/Builtins.generated.h"

using WallpaperEngine::Scripting::SCENE_SCRIPT_BUILTINS;
using WallpaperEngine::Testing::BareIsolate;

namespace {
std::string evaluate (BareIsolate& isolate, const std::string& source) {
    return isolate.run (source, [&] (v8::Local<v8::Context> context, v8::Local<v8::Value> result) {
	return WallpaperEngine::Scripting::JS::toString (isolate.isolate, result);
    });
}

BareIsolate& withBuiltins (BareIsolate& isolate) {
    REQUIRE (evaluate (isolate, SCENE_SCRIPT_BUILTINS) != "");
    return isolate;
}
}

// live WE 2.8.42 runs a V8 without ICU (tools/wecompare/probes/api_cases.py jsenv1 to jsenv5)
TEST_CASE ("The script environment has no Intl and no WebAssembly") {
    BareIsolate isolate;

    withBuiltins (isolate);
    CHECK (evaluate (isolate, "typeof Intl + ' ' + typeof WebAssembly") == "undefined undefined");
}

TEST_CASE ("localeCompare is the difference of the first differing unit, else of the lengths") {
    BareIsolate isolate;

    withBuiltins (isolate);
    CHECK (
	evaluate (
	    isolate,
	    "['a'.localeCompare('B'), 'a'.localeCompare('ab'), 'abcd'.localeCompare('ab'), "
	    "'a'.localeCompare(), ''.localeCompare('abc'), 'a'.localeCompare('a')].join()"
	)
	== "31,-1,2,-20,-3,0"
    );
    CHECK (
	evaluate (isolate, "['\\ud83d\\ude00'.localeCompare('a'), '\\u00e9'.localeCompare('f')].join()") == "55260,131"
    );
    CHECK (
	evaluate (isolate, "['b', 'a', 'C', '\\u00e4', 'A'].sort((x, y) => x.localeCompare(y)).join('')") == "ACabä"
    );
    CHECK (evaluate (isolate, "String.prototype.localeCompare.call(null, 'a')").starts_with ("throws: TypeError"));
}

TEST_CASE ("normalize checks the form and hands the text back") {
    BareIsolate isolate;

    withBuiltins (isolate);
    CHECK (
	evaluate (
	    isolate,
	    "['\\u00e9'.normalize().length, 'e\\u0301'.normalize('NFC').length, "
	    "'\\u00e9'.normalize('NFKD').length].join()"
	)
	== "1,2,1"
    );
    CHECK (evaluate (isolate, "'x'.normalize('bad')").starts_with ("throws: RangeError"));
}

TEST_CASE ("toLocale methods ignore their locale and options") {
    BareIsolate isolate;

    withBuiltins (isolate);
    CHECK (evaluate (isolate, "new Date(1e12).toLocaleString('de-DE') === new Date(1e12).toString()") == "true");
    CHECK (
	evaluate (
	    isolate,
	    "new Date(1e12).toLocaleDateString('en-US', {weekday: 'long'}) === "
	    "new Date(1e12).toDateString()"
	)
	== "true"
    );
    CHECK (evaluate (isolate, "new Date(1e12).toLocaleTimeString() === new Date(1e12).toTimeString()") == "true");
    CHECK (
	evaluate (
	    isolate,
	    "[(1234567.891).toLocaleString('de-DE'), (-0).toLocaleString(), (255).toLocaleString(16), "
	    "(1e21).toLocaleString(), 123456789012345678901234567890n.toLocaleString()].join(' ')"
	)
	== "1234567.891 0 255 1e+21 123456789012345678901234567890"
    );
    CHECK (evaluate (isolate, "['i'.toLocaleUpperCase('tr'), 'I'.toLocaleLowerCase('tr')].join()") == "I,i");
    CHECK (evaluate (isolate, "Number.prototype.toLocaleString.call('x')")
	       .starts_with ("throws: TypeError: Number.prototype.toLocaleString requires"));
}

TEST_CASE ("The locale replacements keep their name, length and native look") {
    BareIsolate isolate;

    withBuiltins (isolate);
    CHECK (
	evaluate (
	    isolate,
	    "[Date.prototype.toLocaleString.length, String.prototype.localeCompare.length, "
	    "String.prototype.normalize.length, String.prototype.localeCompare.name].join()"
	)
	== "0,1,0,localeCompare"
    );
    CHECK (
	evaluate (isolate, "String(String.prototype.localeCompare) + ' ' + String(Function.prototype.toString)")
	== "function localeCompare() { [native code] } function toString() { [native code] }"
    );
    CHECK (evaluate (isolate, "String(function f() { return 1; })") == "function f() { return 1; }");
}
