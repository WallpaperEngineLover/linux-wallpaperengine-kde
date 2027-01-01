#include "ScriptEngine.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"
#include "WallpaperEngine/Debugging/Profiling.h"
#include "WallpaperEngine/Maths.h"

#include "WallpaperEngine/Data/Parsers/Localization.h"
#include "WallpaperEngine/Media/ThumbnailPalette.h"

#include "Adapters/ScriptableObjectAdapter.h"
#include "EditorDrawObject.h"
#include "JS.h"
#include "LimitedAllocator.h"
#include "ScriptPropertiesObject.h"
#include "ScriptableObject.h"
#include "WallpaperEngine/Data/Model/Alignment.h"
#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Desktop/UserShortcut.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/EditorDrawing.h"
#include "WallpaperEngine/Render/Objects/CImage.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"
#include "WallpaperEngine/Scripting/Builtins.generated.h"

#include <libplatform/libplatform.h>
#include <span>

#include "WallpaperEngine/Data/Utils/FloatCompare.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace WallpaperEngine::Render::Objects {
class CSound;
}
using namespace WallpaperEngine::Scripting;
using namespace WallpaperEngine::Data::Model;

std::optional<std::string> ScriptEngine::readScriptAsset (const std::string& path) const {
    try {
	return this->m_scene.getAssetLocator ().readString (path);
    } catch (const std::exception& e) {
	sLog.error ("ScriptEngine: cannot read ", path, ": ", e.what ());
	return std::nullopt;
    }
}

namespace {
v8::MaybeLocal<v8::Module> resolveModule (
    v8::Local<v8::Context> context, v8::Local<v8::String> specifier, v8::Local<v8::FixedArray>, v8::Local<v8::Module>
) {
    auto* isolate = v8::Isolate::GetCurrent ();

    return ScriptEngine::from (isolate).importModule (JS::toString (isolate, specifier));
}
}

namespace {
// WE 2.9.72 (scenescript64 `sub_18136BDD0`): no control character or ':', and no empty, "." or ".." part between the
// slashes or backslashes
bool validModulePath (const std::string& path) {
    size_t start = 0;

    for (size_t at = 0; at <= path.size (); at++) {
	const auto c = at < path.size () ? static_cast<unsigned char> (path[at]) : '/';

	if (c < 0x20 || c == ':') {
	    return false;
	}

	if (c != '/' && c != '\\') {
	    continue;
	}

	const std::string_view part (path.data () + start, at - start);

	if (part.empty () || part == "." || part == "..") {
	    return false;
	}

	start = at + 1;
    }

    return true;
}
}

// scenescript64's lookup: the lowercased name under scripts/jsmodules/ plus ".js" unless it ends in it ('WEMath' ->
// wemath.js), one module per name like its resolver
v8::MaybeLocal<v8::Module> ScriptEngine::importModule (const std::string& specifier) {
    if (!validModulePath (specifier)) {
	JS::throwSyntaxError (this->m_isolate, "Invalid SceneScript module path.");
	return {};
    }

    const std::string name = Data::Utils::lowerCase (specifier);

    if (const auto it = this->m_imports.find (name); it != this->m_imports.end ()) {
	return it->second.Get (this->m_isolate);
    }

    std::string path = "scripts/jsmodules/" + name;

    if (!name.ends_with (".js")) {
	path += ".js";
    }

    // a module that is not there is an empty one: the import itself works (live WE 2.9.74, probes/module_paths.py)
    const auto source = this->readScriptAsset (path);

    v8::ScriptCompiler::Source compileSource (
	JS::string (this->m_isolate, source.value_or (std::string ())), JS::origin (this->m_isolate, specifier, true)
    );
    v8::Local<v8::Module> module;

    if (!v8::ScriptCompiler::CompileModule (this->m_isolate, &compileSource).ToLocal (&module)) {
	return {};
    }

    // V8 instantiates and evaluates it along with the module importing it
    this->m_imports[name].Reset (this->m_isolate, module);

    return module;
}

v8::Local<v8::Value> ScriptEngine::dynamicToJs (DynamicValue& value) const {
    switch (value.getType ()) {
	case DynamicValue::Null:
	    return v8::Null (this->m_isolate);
	case DynamicValue::String:
	    return JS::string (this->m_isolate, value.getString ());
	case DynamicValue::Float:
	    return v8::Number::New (this->m_isolate, value.getFloat ());
	case DynamicValue::Int:
	    return v8::Integer::New (this->m_isolate, value.getInt ());
	case DynamicValue::Boolean:
	    return v8::Boolean::New (this->m_isolate, value.getBool ());
	case DynamicValue::Vec2:
	    return this->m_adapters.vec2->instantiate (value);
	case DynamicValue::Vec3:
	    return this->m_adapters.vec3->instantiate (value);
	case DynamicValue::Vec4:
	    return this->m_adapters.vec4->instantiate (value);
	default:
	    return v8::Undefined (this->m_isolate);
    }
}

double WallpaperEngine::Scripting::decimalOf (float value) {
    std::array<char, 64> text {};
    double exact = value;
    const auto written = std::to_chars (text.data (), text.data () + text.size (), value);

    std::from_chars (text.data (), written.ptr, exact);

    return exact;
}

v8::Local<v8::Value> ScriptEngine::settingToJs (DynamicValue& value) const {
    const auto decimals = [] (const glm::vec3& from) {
	return glm::dvec3 (decimalOf (from.x), decimalOf (from.y), decimalOf (from.z));
    };

    switch (value.getType ()) {
	case DynamicValue::Float:
	    return v8::Number::New (this->m_isolate, decimalOf (value.getFloat ()));
	case DynamicValue::Vec3:
	    return this->m_adapters.vec3->create (decimals (value.getVec3 ()));
	case DynamicValue::Vec4:
	    return this->m_adapters.vec3->create (decimals (glm::vec3 (value.getVec4 ())));
	default:
	    return this->dynamicToJs (value);
    }
}

bool ScriptEngine::hasScript (const DynamicValue& value) const {
    return std::ranges::any_of (this->m_scriptModules, [&value] (const auto& entry) {
	return &entry.second.value == &value;
    });
}

v8::Local<v8::Value> ScriptEngine::userPropertyToJs (Property& property) const {
    // same shape the real engine hands scripts (jsclasses/baseclasses.js), never the command itself
    if (property.is<PropertyUserShortcut> ()) {
	const auto shortcut = Desktop::UserShortcut::parse (property.getString ());
	v8::Local<v8::Object> result = v8::Object::New (this->m_isolate);

	JS::set (this->getContext (), result, "isbound", v8::Boolean::New (this->m_isolate, shortcut.has_value ()));

	return result;
    }

    return this->settingToJs (property);
}

// the property keeps its own vector type and takes as many components as it has
static void setVector (DynamicValue& source, const glm::vec4& components) {
    switch (source.getType ()) {
	case DynamicValue::Vec2:
	    source.update (glm::vec2 (components), DynamicValue::UpdateSource::Script);
	    break;
	case DynamicValue::Vec3:
	    source.update (glm::vec3 (components), DynamicValue::UpdateSource::Script);
	    break;
	default:
	    source.update (components, DynamicValue::UpdateSource::Script);
	    break;
    }
}

// a vector property: a number goes to every component, an object needs a
// number for each component of the property's own type, anything else leaves the property as it was
static bool assignVector (v8::Isolate* isolate, v8::Local<v8::Value> val, DynamicValue& source) {
    const auto context = isolate->GetCurrentContext ();
    const auto type = source.getType ();

    // real WE spreads a number returned for a vector property over every component and the property stays a
    // vector, so the next update() still gets a Vec
    if (val->IsNumber ()) {
	setVector (source, glm::vec4 (static_cast<float> (val.As<v8::Number> ()->Value ())));
	return true;
    }

    const size_t count = type == DynamicValue::Vec2 ? 2 : (type == DynamicValue::Vec3 ? 3 : 4);
    glm::vec4 components (0.0f);
    bool complete = val->IsObject ();

    for (size_t i = 0; complete && i < count; i++) {
	static constexpr const char* NAMES[] = { "x", "y", "z", "w" };
	const v8::Local<v8::Value> component = JS::get (context, val, NAMES[i]);

	if (i == 3 && !component->IsNumber ()) {
	    components[3] = source.getVec4 ().w;
	    break;
	}

	complete = component->IsNumber ();

	if (complete) {
	    components[static_cast<glm::length_t> (i)] = static_cast<float> (component.As<v8::Number> ()->Value ());
	}
    }

    if (!complete) {
	static bool reported = false;

	if (!reported) {
	    reported = true;
	    sLog.error (
		"Script returned something that is no number or Vec of the property's size for a vector "
		"property, keeping the previous value"
	    );
	}

	return false;
    }

    setVector (source, components);

    return true;
}

bool WallpaperEngine::Scripting::jsToDynamicValue (
    v8::Isolate* isolate, v8::Local<v8::Value> val, DynamicValue& source
) {
    // undefined from update() means nothing changed this frame; update(source) without a value would zero the property
    // (scale 0, invisible)
    if (val.IsEmpty () || val->IsNullOrUndefined ()) {
	return false;
    }

    if (const auto type = source.getType ();
	type == DynamicValue::Vec2 || type == DynamicValue::Vec3 || type == DynamicValue::Vec4) {
	return assignVector (isolate, val, source);
    }

    const auto context = isolate->GetCurrentContext ();

    if (val->IsInt32 ()) {
	const int32_t number = val.As<v8::Int32> ()->Value ();

	// the property keeps its own type, "alpha = 1" leaves alpha a float
	if (source.getType () == DynamicValue::Float) {
	    source.update (static_cast<float> (number), DynamicValue::UpdateSource::Script);
	} else {
	    source.update (number, DynamicValue::UpdateSource::Script);
	}
	return true;
    }

    if (val->IsBoolean ()) {
	source.update (val->IsTrue (), DynamicValue::UpdateSource::Script);
	return true;
    }

    if (val->IsNumber ()) {
	source.update (static_cast<float> (val.As<v8::Number> ()->Value ()), DynamicValue::UpdateSource::Script);
	return true;
    }

    if (val->IsString ()) {
	const std::string text = JS::toString (isolate, val);

	source.update (text, DynamicValue::UpdateSource::Script);
	return true;
    }

    if (val->IsObject ()) {
	const v8::Local<v8::Value> x = JS::get (context, val, "x");
	const v8::Local<v8::Value> y = JS::get (context, val, "y");
	const v8::Local<v8::Value> z = JS::get (context, val, "z");
	const v8::Local<v8::Value> w = JS::get (context, val, "w");

	// runs every frame, a bad value from one script must not take the whole wallpaper down
	if (!x->IsNumber () || !y->IsNumber ()) {
	    static bool reported = false;

	    if (!reported) {
		reported = true;
		sLog.error ("Script returned a vector without numeric x and y components, keeping the previous value");
	    }

	    return false;
	}

	const double xVal = x.As<v8::Number> ()->Value ();
	const double yVal = y.As<v8::Number> ()->Value ();

	if (!z->IsNumber ()) {
	    source.update (glm::vec2 (xVal, yVal), DynamicValue::UpdateSource::Script);
	    return true;
	}

	const double zVal = z.As<v8::Number> ()->Value ();

	if (!w->IsNumber ()) {
	    source.update (glm::vec3 (xVal, yVal, zVal), DynamicValue::UpdateSource::Script);
	    return true;
	}

	source.update (glm::vec4 (xVal, yVal, zVal, w.As<v8::Number> ()->Value ()), DynamicValue::UpdateSource::Script);
	return true;
    }

    return false;
}

bool WallpaperEngine::Scripting::holdsAngleConstant (const DynamicValue& value, const bool inDegrees) {
    return inDegrees && (value.getType () == DynamicValue::Float || value.getType () == DynamicValue::Int);
}

static DynamicValue scaledAngles (const DynamicValue& value, float factor) {
    switch (value.getType ()) {
	case DynamicValue::Float:
	    return DynamicValue (value.getFloat () * factor);
	case DynamicValue::Vec2:
	    return DynamicValue (value.getVec2 () * factor);
	case DynamicValue::Vec3:
	    return DynamicValue (value.getVec3 () * factor);
	case DynamicValue::Vec4:
	    return DynamicValue (value.getVec4 () * factor);
	default:
	    return value;
    }
}

namespace {
struct PropertyTraits {
    // enum properties are table lookups on the text of the value, anything unknown gives the default entry
    std::span<const std::string_view> enumNames;
    std::string_view enumFallback;
    // objects keep "angles" in radians, scripts get degrees: scenescript64 2.8.42 converts every property whose
    // descriptor has flag 4 on the way in and out, and
    // wallpaper64 only sets that flag on the object "angles" property
    bool degrees = false;
    // an object's colour is held as a Vec4 here and is a Vec3 for scripts in WE (checked in live WE with
    // tools/wecompare/probes/script_types.py: `'w' in value` is false)
    bool color = false;
    // integers in WE, they take ToInt32 of a number: 0.5 gives 0, NaN and Infinity give 0, big values wrap (live WE,
    // propfuzz3); other properties that happen to hold an integer keep their own handling
    bool int32 = false;
};
}

static const PropertyTraits& propertyTraits (std::string_view name) {
    static constexpr auto anchor = [] {
	std::array<std::string_view, Data::Model::ALIGNMENT_NAMES.size () + 1> names { "none" };

	std::ranges::copy (Data::Model::ALIGNMENT_NAMES, names.begin () + 1);

	return names;
    }();
    static constexpr std::string_view horizontal[] = { "left", "center", "right" };
    static constexpr std::string_view vertical[] = { "top", "center", "bottom" };
    static constexpr std::string_view depthTest[] = { "enabled", "disabled" };
    static constexpr std::string_view light[] = { "point", "lpoint", "lspot", "ldirectional", "ltube" };
    static const std::pair<std::string_view, PropertyTraits> table[] = {
	{ "angles", { .degrees = true } },
	{ "color", { .color = true } },
	{ "colorBlendMode", { .int32 = true } },
	{ "sortorder", { .int32 = true } },
	{ "maxrows", { .int32 = true } },
	{ "pathquality", { .int32 = true } },
	{ "alignment", { Data::Model::ALIGNMENT_NAMES, "center" } },
	{ "anchor", { anchor, "none" } },
	{ "horizontalalign", { horizontal, "left" } },
	{ "verticalalign", { vertical, "center" } },
	{ "depthtest", { depthTest, "disabled" } },
	{ "light", { light, "point" } },
    };
    static const PropertyTraits plain;

    for (const auto& [key, traits] : table) {
	if (key == name) {
	    return traits;
	}
    }

    return plain;
}

static std::string enumChoice (const PropertyTraits& traits, const std::string& text) {
    if (traits.enumNames.empty () || std::ranges::find (traits.enumNames, text) != traits.enumNames.end ()) {
	return text;
    }

    return std::string (traits.enumFallback);
}

std::string WallpaperEngine::Scripting::enumPropertyValue (std::string_view property, const std::string& text) {
    return enumChoice (propertyTraits (property), text);
}

v8::Local<v8::Value> ScriptEngine::propertyToJs (DynamicValue& value, std::string_view name, bool inDegrees) const {
    const auto& traits = propertyTraits (name);

    if (traits.color && value.getType () == DynamicValue::Vec4) {
	DynamicValue rgb (glm::vec3 (value.getVec4 ()));

	return this->dynamicToJs (rgb);
    }

    // a JSON string of an enum property went through the same table lookup as a script's write: an unknown name
    // reads back as the table's default (live WE, probes/api_cases.py enumjson)
    if (value.getType () == DynamicValue::String) {
	return JS::string (this->m_isolate, enumChoice (traits, value.getString ()));
    }

    // a float effect constant with "conversion":"rad2deg" is held in radians, its script reads degrees (live WE,
    // probes/angle_script_units.py)
    if (!traits.degrees && !holdsAngleConstant (value, inDegrees)) {
	return this->dynamicToJs (value);
    }

    DynamicValue degrees = value.getType () == DynamicValue::Int ? DynamicValue (value.getFloat () * Maths::RAD_TO_DEG)
								 : scaledAngles (value, Maths::RAD_TO_DEG);

    return this->dynamicToJs (degrees);
}

// scenescript64 converts by the property's type and
// drops a value of the wrong kind: bool properties only take IsBoolean, int/float ones only IsNumber.
// 3509578940's battery fill returns a number from its visible script and stays visible in WE
static bool matchesPropertyType (v8::Local<v8::Value> val, const DynamicValue& target) {
    switch (target.getType ()) {
	case DynamicValue::Boolean:
	    return val->IsBoolean ();
	case DynamicValue::Int:
	case DynamicValue::Float:
	    return val->IsNumber ();
	default:
	    return true;
    }
}

void ScriptEngine::assignPropertyJsValue (
    v8::Local<v8::Value> val, DynamicValue& target, std::string_view name, bool inDegrees
) const {
    if (this->m_editorDrawing != nullptr) {
	JS::throwSyntaxError (this->m_isolate, "Scene properties cannot be changed from editorDraw.");
	return;
    }

    if (val.IsEmpty () || !matchesPropertyType (val, target)) {
	return;
    }

    // an integer result (return 300, or a double that happens to be whole) must not be read as radians because the
    // JSON default made the value an Int: live WE draws `return 300` on a rad2deg angle at 300 degrees (Windows VM)
    if (val->IsNumber () && holdsAngleConstant (target, inDegrees)) {
	target.update (
	    static_cast<float> (val.As<v8::Number> ()->Value ()) * Maths::DEG_TO_RAD, DynamicValue::UpdateSource::Script
	);
	return;
    }

    // enum properties are table lookups on the text of the value: a name that is not in the table (another spelling, a
    // number) sets the table's default entry (live WE probes api_cases.py propfuzz4)
    const auto& traits = propertyTraits (name);

    if (!traits.enumNames.empty ()) {
	if (val->IsNullOrUndefined ()) {
	    return;
	}

	const v8::TryCatch tryCatch (this->m_isolate);
	v8::Local<v8::String> text;

	if (!val->ToString (this->getContext ()).ToLocal (&text)) {
	    return;
	}

	target.update (enumChoice (traits, JS::toString (this->m_isolate, text)), DynamicValue::UpdateSource::Script);
	return;
    }

    // scenescript64 stores ToString of whatever the script assigns, only
    // undefined/null are ignored: 3577513994 sets a text layer to getDate()'s number
    if (target.getType () == DynamicValue::String && !val->IsString () && !val->IsNullOrUndefined ()) {
	v8::TryCatch tryCatch (this->m_isolate);
	v8::Local<v8::String> text;

	if (val->ToString (this->getContext ()).ToLocal (&text)) {
	    target.update (JS::toString (this->m_isolate, text), DynamicValue::UpdateSource::Script);
	}
	return;
    }

    if (traits.int32 && val->IsNumber ()) {
	target.update (val->Int32Value (this->getContext ()).FromMaybe (0), DynamicValue::UpdateSource::Script);
	return;
    }

    // a number goes into every component as it is and is shown multiplied by 57.29578 afterwards, only a vector is
    // converted from degrees on the way in (live WE: angles = 1 reads back 57.29578, angles = Vec3 reads back as given)
    if (!traits.degrees || val->IsNumber ()) {
	jsToDynamicValue (this->m_isolate, val, target);
	return;
    }

    DynamicValue degrees = scaledAngles (target, Maths::RAD_TO_DEG);

    if (!jsToDynamicValue (this->m_isolate, val, degrees)) {
	return;
    }

    const DynamicValue radians = scaledAngles (degrees, Maths::DEG_TO_RAD);

    switch (radians.getType ()) {
	case DynamicValue::Float:
	    target.update (radians.getFloat (), DynamicValue::UpdateSource::Script);
	    break;
	case DynamicValue::Vec2:
	    target.update (radians.getVec2 (), DynamicValue::UpdateSource::Script);
	    break;
	case DynamicValue::Vec3:
	    target.update (radians.getVec3 (), DynamicValue::UpdateSource::Script);
	    break;
	case DynamicValue::Vec4:
	    target.update (radians.getVec4 (), DynamicValue::UpdateSource::Script);
	    break;
	default:
	    target.update (radians, DynamicValue::UpdateSource::Script);
	    break;
    }
}

namespace {
constexpr long DEFAULT_CALL_BUDGET_MS = 0;
constexpr long DEFAULT_HEAP_LIMIT_MB = 0;
constexpr long DEFAULT_BUFFER_LIMIT_MB = 0;
// room V8 gets past the limit to unwind a script it terminated
constexpr size_t HEAP_UNWIND_ROOM = 64 * 1024 * 1024;

long envNumber (const char* name, long fallback) {
    const char* text = std::getenv (name);
    char* end = nullptr;

    if (text == nullptr) {
	return fallback;
    }

    const long value = std::strtol (text, &end, 10);

    return end != text && *end == '\0' && value >= 0 ? value : fallback;
}
}

ScriptEngine::RunLimit::RunLimit (ScriptEngine& engine) : m_engine (engine) {
    if (engine.m_runDepth++ > 0) {
	return;
    }

    engine.m_runawayReported = false;

    if (engine.m_callBudget.count () > 0 && engine.m_watchdog != nullptr) {
	engine.m_watchdog->begin (engine.m_callBudget);
    }
}

ScriptEngine::RunLimit::~RunLimit () {
    if (--this->m_engine.m_runDepth > 0) {
	return;
    }

    // a termination that came in as the call finished is still pending and would stop the next script that runs
    const bool timedOut = this->m_engine.m_watchdog != nullptr && this->m_engine.m_watchdog->end ();

    if (timedOut || this->m_engine.m_heapExhausted) {
	this->m_engine.m_isolate->CancelTerminateExecution ();
	this->m_engine.m_heapExhausted = false;
    }
}

size_t ScriptEngine::nearHeapLimit (void* data, size_t currentLimit, size_t) {
    auto& engine = *static_cast<ScriptEngine*> (data);

    // script code allocates inside a RunLimit, anything else (the engine's own startup) just gets room
    if (engine.m_runDepth > 0) {
	engine.m_heapExhausted = true;
	engine.m_isolate->TerminateExecution ();
    }

    engine.m_heapLimitRaised = true;

    return currentLimit + HEAP_UNWIND_ROOM;
}

void ScriptEngine::stopRunaway (const LoadedModule* culprit, const char* what, std::string_view owner) {
    // our own record of why it was stopped: when V8 clears its termination state differs between versions
    const bool stopped = this->m_heapExhausted || (this->m_watchdog != nullptr && this->m_watchdog->fired ());

    // the innermost call that sees it blames its module, the ones around it only unwind
    if (!stopped || this->m_runawayReported) {
	return;
    }

    this->m_runawayReported = true;

    // looked up by address, the entry may have been rebound while the script ran
    LoadedModule* module = nullptr;

    for (auto& entry : this->m_scriptModules | std::views::values) {
	if (&entry == culprit) {
	    module = &entry;
	    break;
	}
    }

    const std::string limit = this->m_heapExhausted
	? "went over the " + std::to_string (this->m_heapLimit / (1024 * 1024)) + " MB script memory limit"
	: "ran longer than " + std::to_string (this->m_callBudget.count ()) + " ms";

    std::string name (owner.empty () ? "script" : owner);

    if (module != nullptr) {
	name = module->key;
    }

    sLog.error (
	"ScriptEngine [", name, "]: ", what, " ", limit,
	module != nullptr ? ", the script is switched off" : ", it was stopped"
    );

    if (module != nullptr) {
	this->dropScript (module->key);
    }
}

void ScriptEngine::restoreHeapLimit () {
    if (!this->m_heapLimitRaised) {
	return;
    }

    this->m_heapLimitRaised = false;

    // whatever the script held goes before the limit is lowered again, V8 keeps it above what is still alive
    this->m_isolate->LowMemoryNotification ();
    this->m_isolate->RemoveNearHeapLimitCallback (&ScriptEngine::nearHeapLimit, this->m_heapLimit);
    this->m_isolate->AddNearHeapLimitCallback (&ScriptEngine::nearHeapLimit, this);
}

ScriptEngine::Scope::Scope (const ScriptEngine& engine) :
    m_isolateScope (engine.m_isolate), m_handleScope (engine.m_isolate),
    m_contextScope (engine.m_context.Get (engine.m_isolate)) { }

// one isolate and context per scene, like scenescript64's engine
ScriptEngine::ScriptEngine (Wallpapers::CScene& scene, Media::MediaSource& mediaSource) :
    m_scene (scene), m_mediaSource (mediaSource) {
    this->m_animations.setGlobalAnimations (scene.getScene ().globalAnimations);
    this->m_unregisterMediaUpdateCallback
	= mediaSource.addMetadataListener ([this] (const Media::MediaSource::MediaInfo& info) {
	      this->notifyMediaUpdate (info, MediaChange::Metadata);
	  });

    this->m_unregisterAlbumArtUpdateCallback
	= mediaSource.addAlbumArtListener ([this] (const Media::MediaSource::MediaInfo& info) {
	      this->notifyMediaUpdate (info, MediaChange::Thumbnail);
	  });

    JS::platform ();

    this->m_allocator = makeLimitedAllocator (
	static_cast<size_t> (envNumber ("LWE_SCRIPT_BUFFER_MB", DEFAULT_BUFFER_LIMIT_MB)) * 1024 * 1024
    );
    this->m_callBudget = std::chrono::milliseconds (envNumber ("LWE_SCRIPT_TIMEOUT_MS", DEFAULT_CALL_BUDGET_MS));
    this->m_heapLimit = static_cast<size_t> (envNumber ("LWE_SCRIPT_HEAP_MB", DEFAULT_HEAP_LIMIT_MB)) * 1024 * 1024;

    v8::Isolate::CreateParams params;
    params.array_buffer_allocator = this->m_allocator.get ();

    if (this->m_heapLimit > 0) {
	params.constraints.set_max_old_generation_size_in_bytes (this->m_heapLimit);
    }

    this->m_isolate = v8::Isolate::New (params);
    this->m_isolate->SetData (0, this);
    this->m_watchdog = std::make_unique<ScriptWatchdog> (this->m_isolate);

    if (this->m_heapLimit > 0) {
	this->m_isolate->AddNearHeapLimitCallback (&ScriptEngine::nearHeapLimit, this);
    }

    const v8::Isolate::Scope isolateScope (this->m_isolate);
    const v8::HandleScope handleScope (this->m_isolate);
    const v8::Local<v8::Context> context = v8::Context::New (this->m_isolate);
    const v8::Context::Scope contextScope (context);

    this->m_context.Reset (this->m_isolate, context);

    // the host's names come first in live WE's global object, before the classes of baseclasses.js
    for (const char* name : { "thisLayer", "thisObject", "engine", "input", "localStorage", "context" }) {
	JS::define (context, context->Global (), name, v8::Undefined (this->m_isolate));
    }

    // WE's own Vec2/Vec3/Vec4/Mat3/Mat4 classes, the natives below only create instances of them
    if (const auto baseClasses = this->readScriptAsset ("scripts/jsclasses/baseclasses.js"); baseClasses.has_value ()) {
	this->evaluateGlobalScript (*baseClasses, "baseclasses.js");
    }

    this->m_adapters = {
	.vec4 = std::make_unique<Adapters::VectorAdapter<4>> (*this),
	.vec3 = std::make_unique<Adapters::VectorAdapter<3>> (*this),
	.vec2 = std::make_unique<Adapters::VectorAdapter<2>> (*this),
	.object = std::make_unique<Adapters::ScriptableObjectAdapter> (*this),
    };

    this->m_engineObject = std::make_unique<EngineObject> (*this, scene);
    this->m_inputObject = std::make_unique<InputObject> (*this, scene);
    this->m_sceneObject = std::make_unique<SceneObject> (*this, scene);
    this->m_consoleObject = std::make_unique<ConsoleObject> (*this, scene);
    this->m_localStorageObject = std::make_unique<LocalStorageObject> (
	this->m_isolate, context,
	LocalStorageObject::Host {
	    .identity =
		[&scene] {
		    // the editor's preview runs a staged copy: the project's own path keeps the stores of one project
		    // together between runs
		    if (const char* named = std::getenv ("LWE_LOCALSTORAGE_IDENTITY");
			named != nullptr && named[0] != '\0') {
			return std::string (named);
		    }

		    return scene.getSceneFile ().generic_string ();
		},
	    .screen = [&scene] { return scene.getStorageScreen (); },
	    .evaluatingModuleBody = [this] { return this->isEvaluatingModuleBody (); },
	    .drawingInEditor = [this] { return this->m_editorDrawing != nullptr; },
	}
    );
    this->m_scriptPropertiesObject = std::make_unique<ScriptPropertiesObject> (*this, scene);

    this->installBuiltins ();

    const v8::Local<v8::Object> global = context->Global ();

    // WE 2.9.72 takes these out of the scripts' environment
    for (const char* name : { "SharedArrayBuffer", "Atomics", "WeakRef", "FinalizationRegistry" }) {
	global->Delete (context, JS::name (this->m_isolate, name)).Check ();
    }

    const auto buffer = JS::get (context, JS::get (context, global, "ArrayBuffer"), "prototype").As<v8::Object> ();
    for (const char* name : { "resize", "transfer", "transferToFixedLength" }) {
	buffer->Delete (context, JS::name (this->m_isolate, name)).Check ();
    }

    JS::define (context, global, "engine", this->m_engineObject->getInstance ());
    JS::define (context, global, "input", this->m_inputObject->getInstance ());
    // live WE: console is writable and configurable but not enumerable, `context` is an empty plain object
    global
	->DefineOwnProperty (
	    context, JS::name (this->m_isolate, "console"), this->m_consoleObject->getInstance (), v8::DontEnum
	)
	.Check ();
    JS::define (context, global, "localStorage", this->m_localStorageObject->getInstance ());
    JS::define (context, global, "context", v8::Object::New (this->m_isolate));
    JS::define (context, global, "shared", v8::Object::New (this->m_isolate));
    JS::define (context, global, "thisScene", this->m_sceneObject->getInstance ());
}

ScriptEngine::~ScriptEngine () {
    this->m_unregisterMediaUpdateCallback ();
    this->m_unregisterAlbumArtUpdateCallback ();

    // its thread talks to the isolate
    this->m_watchdog.reset ();

    this->m_scriptModules.clear ();
    this->m_animationLayerEndedCallbacks.clear ();
    this->m_imports.clear ();

    this->m_consoleObject.reset ();
    this->m_editorDrawObject.Reset ();
    this->m_localStorageObject.reset ();
    this->m_engineObject.reset ();
    this->m_inputObject.reset ();
    this->m_sceneObject.reset ();
    this->m_scriptPropertiesObject.reset ();

    this->m_adapters.vec4.reset ();
    this->m_adapters.vec3.reset ();
    this->m_adapters.vec2.reset ();
    this->m_adapters.object.reset ();

    this->m_context.Reset ();
    this->m_isolate->Dispose ();
}

namespace {
std::string sourceExcerpt (const std::string& stack, const char* context, const std::string& source) {
    const std::string marker = std::string (context) + ":";
    const auto at = stack.find (marker);

    if (at == std::string::npos) {
	return {};
    }

    int line = 0;
    int column = 0;

    if (std::sscanf (stack.c_str () + at + marker.size (), "%d:%d", &line, &column) < 1 || line < 1) {
	return {};
    }

    size_t begin = 0;

    for (int i = 1; i < line; i++) {
	begin = source.find ('\n', begin);

	if (begin == std::string::npos) {
	    return {};
	}

	begin++;
    }

    const auto lineEnd = source.find ('\n', begin);
    std::string text = source.substr (begin, lineEnd == std::string::npos ? std::string::npos : lineEnd - begin);
    std::ranges::replace (text, '\t', ' ');

    std::string result = std::to_string (line) + ": " + text;

    if (column > 0) {
	result += "\n" + std::string (std::to_string (line).size () + 2 + column - 1, ' ') + "^";
    }

    return result;
}

void logException (
    v8::Isolate* isolate, v8::Local<v8::Value> exception, v8::Local<v8::Message> message, const char* context,
    const std::optional<std::string>& source
) {
    if (exception.IsEmpty ()) {
	sLog.error ("ScriptEngine [", context, "]: script execution was terminated");
	return;
    }

    // toString or a stack getter can throw too
    const v8::TryCatch inner (isolate);
    const auto jsContext = isolate->GetCurrentContext ();
    const std::string text = JS::toString (isolate, exception);
    std::string stack;

    if (const auto value = JS::get (jsContext, exception, "stack"); value->IsString ()) {
	stack = JS::toString (isolate, value);
    } else if (!message.IsEmpty ()) {
	// a thrown non-Error has no stack, the message still knows where it came from
	stack = "    at " + JS::toString (isolate, message->GetScriptResourceName ()) + ":"
	    + std::to_string (message->GetLineNumber (jsContext).FromMaybe (0)) + ":"
	    + std::to_string (message->GetStartColumn (jsContext).FromMaybe (0) + 1);
    }

    // scripts that fail every tick would otherwise print the same error every frame
    std::size_t suppressed = 0;

    if (!ScriptEngine::from (isolate).errorFilter ().admit (context, text + stack, suppressed)) {
	return;
    }

    if (suppressed > 0) {
	sLog.error ("ScriptEngine [", context, "]: ", suppressed, " repeats of earlier errors not shown");
    }

    sLog.error ("ScriptEngine [", context, "]: ", text);

    if (!stack.empty ()) {
	sLog.error ("ScriptEngine [", context, "] stack: ", stack);
    }

    if (source.has_value ()) {
	if (const auto excerpt = sourceExcerpt (stack, context, *source); !excerpt.empty ()) {
	    sLog.error ("ScriptEngine [", context, "] source:\n", excerpt);
	}
    }
}
}

void WallpaperEngine::Scripting::logJSException (
    v8::Isolate* isolate, const v8::TryCatch& tryCatch, const char* context, const std::optional<std::string>& source
) {
    // stopRunaway () reports it, and cancelling the termination leaves nothing in the TryCatch
    if (!tryCatch.HasCaught () && ScriptEngine::from (isolate).lastCallStopped ()) {
	return;
    }

    if (!tryCatch.HasCaught ()) {
	sLog.error ("ScriptEngine [", context, "]: a native call failed without setting an exception");
	return;
    }

    logException (isolate, tryCatch.Exception (), tryCatch.Message (), context, source);
}

void ScriptEngine::evaluateGlobalScript (const std::string& source, const char* name) {
    const v8::TryCatch tryCatch (this->m_isolate);
    const auto context = this->getContext ();
    v8::ScriptOrigin origin = JS::origin (this->m_isolate, name, false);
    v8::Local<v8::Script> script;

    if (!v8::Script::Compile (context, JS::string (this->m_isolate, source), &origin).ToLocal (&script)
	|| script->Run (context).IsEmpty ()) {
	logJSException (this->m_isolate, tryCatch, name, source);
    }
}

void ScriptEngine::installBuiltins () { this->evaluateGlobalScript (SCENE_SCRIPT_BUILTINS, "<scene-script-builtins>"); }

void ScriptEngine::ensureLayerRegistry () {
    if (this->m_layerRegistryReady) {
	return;
    }

    JS::set (this->getContext (), this->getGlobalThis (), "__textLayers", v8::Object::New (this->m_isolate));
    this->m_layerRegistryReady = true;
}

ScriptLayerHandle ScriptEngine::createLayerScript (
    const std::string& scriptSource, std::map<std::string, UserSettingUniquePtr>& initialScriptProps,
    const std::string& initialText
) {
    const Scope scope (*this);
    const auto context = this->getContext ();
    const auto global = this->getGlobalThis ();

    this->ensureLayerRegistry ();

    const v8::Local<v8::Object> seedProps = v8::Object::New (this->m_isolate);

    for (auto& [name, dynVal] : initialScriptProps) {
	JS::set (context, seedProps, name, this->settingToJs (*dynVal->value));
    }

    JS::set (context, global, "__layerSeedProps", seedProps);
    JS::set (context, global, "__layerSeedText", JS::string (this->m_isolate, initialText));

    const ScriptLayerHandle id = this->m_nextLayerId++;

    // WE scripts come as ES6 modules, the text layer sandbox below runs them as a plain script
    std::string body = scriptSource;
    size_t pos;
    while ((pos = body.find ("'use strict';")) != std::string::npos) {
	body.erase (pos, 13);
    }
    while ((pos = body.find ("\"use strict\";")) != std::string::npos) {
	body.erase (pos, 13);
    }
    while ((pos = body.find ("export ")) != std::string::npos) {
	body.erase (pos, 7);
    }

    // an IIFE per layer so their update()/scriptProperties don't clobber each other, hooks are kept in
    // globalThis.__textLayers[id]
    std::ostringstream wrapper;
    wrapper
	<< "(function() {\n"
	<< "  var __id = " << id << ";\n"
	<< "  var __props = Object.assign({}, globalThis.__layerSeedProps || {});\n"
	<< "  var thisLayer = { text: String(globalThis.__layerSeedText || '') };\n"
	<< "  var thisScene = {\n"
	<< "    get time()        { var c = globalThis.__sceneCtx; return c ? c.time : 0; },\n"
	<< "    get currentTime() { var c = globalThis.__sceneCtx; return c ? c.time : 0; },\n"
	<< "    get dt()          { var c = globalThis.__sceneCtx; return c ? c.dt   : 0; },\n"
	<< "    get fps()         { var c = globalThis.__sceneCtx; return c ? c.fps  : 60; },\n"
	<< "  };\n"
	// minimal `engine` shim for text scripts, frametime is what InsertFPS reads
	<< "  var engine = {\n"
	<< "    get frametime() { var c = globalThis.__sceneCtx; return c ? c.dt : 0; },\n"
	<< "    get time()      { var c = globalThis.__sceneCtx; return c ? c.time : 0; },\n"
	<< "  };\n"
	<< "  function createScriptProperties() {\n"
	<< "    var builder = {\n"
	<< "      addSlider:   function(o){ if (!(o.name in __props)) __props[o.name] = o.value; return builder; },\n"
	<< "      addCheckbox: function(o){ if (!(o.name in __props)) __props[o.name] = o.value; return builder; },\n"
	<< "      addCombo:    function(o){ if (!(o.name in __props)) __props[o.name] = o.value; return builder; },\n"
	<< "      addColor:    function(o){ if (!(o.name in __props)) __props[o.name] = o.value; return builder; },\n"
	<< "      addText:     function(o){ if (!(o.name in __props)) __props[o.name] = o.value; return builder; },\n"
	<< "      finish:      function(){ return __props; }\n"
	<< "    };\n"
	<< "    return builder;\n"
	<< "  }\n"
	<< body
	<< "\n"
	// _tick supports both conventions: mutating thisLayer.text or returning the new string
	<< "  globalThis.__textLayers[__id] = {\n"
	<< "    thisLayer: thisLayer,\n"
	<< "    thisScene: thisScene,\n"
	<< "    _init:    (typeof init    === 'function') ? init    : null,\n"
	<< "    _destroy: (typeof destroy === 'function') ? destroy : null,\n"
	<< "    _tick:    (typeof update  === 'function')\n"
	<< "              ? function() {\n"
	<< "                  var r = update(thisLayer.text);\n"
	<< "                  if (typeof r === 'string') thisLayer.text = r;\n"
	<< "                }\n"
	<< "              : null,\n"
	<< "    _scriptProperties: (typeof scriptProperties !== 'undefined') ? scriptProperties : __props\n"
	<< "  };\n"
	<< "})();\n";

    const RunLimit limit (*this);
    const v8::TryCatch tryCatch (this->m_isolate);
    v8::ScriptOrigin origin = JS::origin (this->m_isolate, "<layer-script>", false);
    v8::Local<v8::Script> script;
    const bool ok
	= v8::Script::Compile (context, JS::string (this->m_isolate, wrapper.str ()), &origin).ToLocal (&script)
	&& !script->Run (context).IsEmpty ();

    if (!ok) {
	this->stopRunaway (nullptr, "createLayerScript");
	logJSException (this->m_isolate, tryCatch, "createLayerScript");
    }

    // unset so they don't leak into the next createLayerScript
    JS::set (context, global, "__layerSeedProps", v8::Undefined (this->m_isolate));
    JS::set (context, global, "__layerSeedText", v8::Undefined (this->m_isolate));

    if (!ok) {
	return kInvalidLayerHandle;
    }

    this->m_layerInitialized[id] = false;
    return id;
}

v8::Local<v8::Value> ScriptEngine::textLayer (ScriptLayerHandle handle) const {
    const auto context = this->getContext ();
    const auto layers = JS::get (context, this->getGlobalThis (), "__textLayers");

    return JS::get (context, layers, static_cast<uint32_t> (handle));
}

void ScriptEngine::tickLayer (ScriptLayerHandle handle, double time, double deltaTime, double fps) {
    if (handle == kInvalidLayerHandle) {
	return;
    }

    const Scope scope (*this);
    const auto context = this->getContext ();
    const v8::Local<v8::Object> sceneCtx = v8::Object::New (this->m_isolate);

    JS::set (context, sceneCtx, "time", v8::Number::New (this->m_isolate, time));
    JS::set (context, sceneCtx, "dt", v8::Number::New (this->m_isolate, deltaTime));
    JS::set (context, sceneCtx, "fps", v8::Number::New (this->m_isolate, fps));
    JS::set (context, this->getGlobalThis (), "__sceneCtx", sceneCtx);

    const auto layer = this->textLayer (handle);

    if (!layer->IsObject ()) {
	return;
    }

    const auto callHook = [&] (const char* property, const char* tag) {
	const RunLimit limit (*this);
	const v8::TryCatch tryCatch (this->m_isolate);
	const auto function = JS::get (context, layer, property);

	if (function->IsFunction () && function.As<v8::Function> ()->Call (context, layer, 0, nullptr).IsEmpty ()) {
	    this->stopRunaway (nullptr, tag);

	    if (!this->m_runawayReported) {
		logJSException (this->m_isolate, tryCatch, tag);
		return;
	    }

	    // it would be stopped again every frame
	    JS::set (context, layer.As<v8::Object> (), "_init", v8::Null (this->m_isolate));
	    JS::set (context, layer.As<v8::Object> (), "_tick", v8::Null (this->m_isolate));
	}
    };

    const auto it = this->m_layerInitialized.find (handle);
    if (it != this->m_layerInitialized.end () && !it->second) {
	callHook ("_init", "layer.init");
	it->second = true;
    }
    callHook ("_tick", "layer.update");
}

std::string ScriptEngine::layerText (ScriptLayerHandle handle) {
    if (handle == kInvalidLayerHandle) {
	return {};
    }

    const Scope scope (*this);
    const v8::TryCatch tryCatch (this->m_isolate);
    const auto context = this->getContext ();
    const auto text = JS::get (context, JS::get (context, this->textLayer (handle), "thisLayer"), "text");

    if (text->IsNullOrUndefined ()) {
	return {};
    }

    return JS::toString (this->m_isolate, text);
}

void ScriptEngine::destroyLayer (ScriptLayerHandle handle) {
    if (handle == kInvalidLayerHandle) {
	return;
    }

    const Scope scope (*this);
    const auto context = this->getContext ();
    const auto layer = this->textLayer (handle);

    if (layer->IsObject ()) {
	const RunLimit limit (*this);
	const v8::TryCatch tryCatch (this->m_isolate);
	const auto function = JS::get (context, layer, "_destroy");

	if (function->IsFunction () && function.As<v8::Function> ()->Call (context, layer, 0, nullptr).IsEmpty ()) {
	    this->stopRunaway (nullptr, "layer.destroy");
	    logJSException (this->m_isolate, tryCatch, "layer.destroy");
	}
    }

    if (const auto layers = JS::get (context, this->getGlobalThis (), "__textLayers"); layers->IsObject ()) {
	layers.As<v8::Object> ()->Delete (context, static_cast<uint32_t> (handle)).FromMaybe (false);
    }

    this->m_layerInitialized.erase (handle);
}

v8::MaybeLocal<v8::Value>
ScriptEngine::call (LoadedModule& module, const char* name, int argc, v8::Local<v8::Value> argv[]) {
    if (module.module.IsEmpty () || module.failedExports.contains (std::string_view (name))) {
	return v8::Undefined (this->m_isolate);
    }

    const auto context = this->getContext ();
    const v8::Local<v8::Object> exports = module.module.Get (this->m_isolate);
    v8::Local<v8::Value> function;

    if (!exports->Get (context, JS::name (this->m_isolate, name)).ToLocal (&function)) {
	return {};
    }

    if (!function->IsFunction ()) {
	return v8::Undefined (this->m_isolate);
    }

    const RunLimit limit (*this);
    const auto result = function.As<v8::Function> ()->Call (context, exports, argc, argv);

    if (result.IsEmpty ()) {
	module.failedExports.emplace (name);
	this->stopRunaway (&module, name);
    }

    return result;
}

void ScriptEngine::retireScript (const std::string& key) { this->m_retiredScriptKeys.push_back (key); }

void ScriptEngine::dropScript (const std::string& key) {
    if (const auto module = this->m_scriptModules.find (key); module != this->m_scriptModules.end ()) {
	module->second.dropped = true;
	module->second.object = nullptr;
	this->m_scriptPropertiesObject->release (module->second.value);

	// one of them may be running, tick () removes them
	for (auto& ended : this->m_animationLayerEndedCallbacks) {
	    if (ended.module == &module->second) {
		ended.owner = nullptr;
	    }
	}
    }

    this->m_engineObject->dropScript (key);
    this->m_adapters.object->dropVideoEndedCallbacks (key);
    this->retireScript (key);
}

bool ScriptEngine::isDropped (const std::string& key) const {
    const auto script = this->m_scriptModules.find (key);

    return !key.empty () && (script == this->m_scriptModules.end () || script->second.dropped);
}

void ScriptEngine::destroyObjectScripts (const ScriptableObject& object) {
    {
	const Scope scope (*this);

	for (auto& module : this->m_scriptModules | std::views::values) {
	    if (module.object != &object || !module.initialized || module.dropped) {
		continue;
	    }

	    const v8::TryCatch tryCatch (this->m_isolate);

	    if (this->callEvent (module, "destroy", 0, nullptr).IsEmpty ()) {
		logJSException (this->m_isolate, tryCatch, "destroy", module.value.getScriptSource ());
	    }
	}
    }

    this->dropObjectScripts (object);
}

void ScriptEngine::dropObjectScripts (const ScriptableObject& object) {
    const Scope scope (*this);
    const auto context = this->getContext ();

    this->m_engineObject->dropTarget (object);
    this->m_adapters.object->forget (object);

    for (auto& ended : this->m_animationLayerEndedCallbacks) {
	if (ended.owner == &object) {
	    ended.owner = nullptr;
	}
    }

    for (auto& [key, module] : this->m_scriptModules) {
	if (module.object != &object) {
	    continue;
	}

	this->dropScript (key);
    }

    for (const char* global : { "thisLayer", "thisObject" }) {
	const auto current = JS::get (context, this->getGlobalThis (), global);

	if (this->m_adapters.object->getObject (current) == &object) {
	    JS::set (context, this->getGlobalThis (), global, v8::Undefined (this->m_isolate));
	}
    }
}

void ScriptEngine::dropModulesSince (const uint64_t mark) {
    std::set<const ScriptableObject*> owners;

    for (const auto& module : this->m_scriptModules | std::views::values) {
	if (module.order >= mark && module.object != nullptr) {
	    owners.insert (module.object);
	}
    }

    // the owners are freed already, dropObjectScripts () only compares their addresses
    for (const auto* owner : owners) {
	this->dropObjectScripts (*owner);
    }
}

bool ScriptEngine::rebindScript (const std::string& key, DynamicValue& newValue) {
    const auto it = this->m_scriptModules.find (key);

    if (it == this->m_scriptModules.end () || it->second.value.getScriptSource () != newValue.getScriptSource ()) {
	return false;
    }

    // LoadedModule::value is a reference, so the entry is re-emplaced under the same key (m_runningModule may point at
    // the old one); other owners set their thisObjectFactory again
    const bool running = this->m_runningModule == &it->second;
    LoadedModule replacement { .value = newValue,
			       .module = std::move (it->second.module),
			       .object = it->second.object,
			       .propertyName = it->second.propertyName,
			       .order = it->second.order,
			       .key = key };
    this->m_scriptPropertiesObject->rebind (it->second.value, newValue);
    this->m_scriptModules.erase (it);
    const auto inserted = this->m_scriptModules.emplace (key, std::move (replacement));

    if (running) {
	this->m_runningModule = &inserted.first->second;
    }

    return true;
}

void ScriptEngine::eraseModule (const std::string& key) {
    const auto it = this->m_scriptModules.find (key);

    if (it == this->m_scriptModules.end ()) {
	return;
    }

    // the last one that ran is remembered beyond the frame
    if (this->m_runningModule == &it->second) {
	this->m_runningModule = nullptr;
    }

    this->m_scriptPropertiesObject->release (it->second.value);
    this->m_scriptModules.erase (it);
}

void ScriptEngine::queueScript (
    const std::string& key, DynamicValue& currentValue, ScriptableObject& object, const std::string& propertyName
) {
    const auto source = currentValue.getScriptSource ();

    if (!source.has_value ()) {
	return;
    }

    if (this->m_scriptModules.contains (key)) {
	return;
    }

    const Scope scope (*this);
    const auto context = this->getContext ();
    const v8::TryCatch tryCatch (this->m_isolate);

    // the module's resource name is its key, stack traces and the source excerpt point at it
    v8::ScriptCompiler::Source compileSource (
	JS::string (this->m_isolate, *source), JS::origin (this->m_isolate, key, true)
    );
    v8::Local<v8::Module> compiled;

    if (!v8::ScriptCompiler::CompileModule (this->m_isolate, &compileSource).ToLocal (&compiled)) {
	logJSException (this->m_isolate, tryCatch, key.c_str (), source);
	return;
    }

    // a layer a script is creating leaves the script its place
    std::optional<RunningScope> caller;

    if (this->m_creatingLayer) {
	caller.emplace (*this, nullptr);
    }

    // register and point m_runningModule here before evaluating, top-level `createScriptProperties()...finish()`
    // resolves through getRunningModule()
    auto inserted = this->m_scriptModules.emplace (
	key,
	LoadedModule {
	    .value = currentValue,
	    .object = &object,
	    .propertyName = propertyName,
	    .order = this->m_nextModuleOrder++,
	    .key = key,
	}
    );

    if (!inserted.second) {
	return;
    }

    this->m_runningModule = &inserted.first->second;

    // module top-level code (class bodies, helpers instantiated on load) can already touch thisLayer
    if (!caller.has_value ()) {
	this->bindThisLayer (object, this->m_runningModule);
    }

    const auto fail = [&] (v8::Local<v8::Value> exception) {
	if (this->m_runawayReported) {
	    // stopRunaway () reported it
	} else if (tryCatch.HasCaught ()) {
	    logJSException (this->m_isolate, tryCatch, key.c_str (), source);
	} else {
	    logException (this->m_isolate, exception, {}, key.c_str (), source);
	}

	this->m_runningModule = nullptr;
	this->eraseModule (key);
    };

    // the imports a module names are evaluated while it is instantiated
    const RunLimit limit (*this);

    if (!compiled->InstantiateModule (context, resolveModule).FromMaybe (false)) {
	this->stopRunaway (nullptr, "import", key);
	fail ({});
	return;
    }

    // WE evaluates and then checks the module's status: with top level await V8 returns a promise
    // and keeps a throw in the module instead of raising it
    const bool wasEvaluatingModuleBody = this->m_evaluatingModuleBody;
    this->m_evaluatingModuleBody = true;
    const bool evaluated = !compiled->Evaluate (context).IsEmpty ();
    this->m_evaluatingModuleBody = wasEvaluatingModuleBody;

    if (!evaluated) {
	this->stopRunaway (nullptr, "module body", key);
    }

    // 3378399626's weather widget stores its offsets in shared at the top level from the defaults and only
    // picks the user's location up in applyUserProperties
    this->m_scriptPropertiesObject->deliverValues (currentValue);

    if (!evaluated || compiled->GetStatus () == v8::Module::kErrored) {
	fail (compiled->GetStatus () == v8::Module::kErrored ? compiled->GetException () : v8::Local<v8::Value> ());
	return;
    }

    // the entry may have been rebound or dropped while the body ran
    const auto entry = this->m_scriptModules.find (key);

    if (entry == this->m_scriptModules.end ()) {
	return;
    }

    entry->second.module.Reset (this->m_isolate, compiled->GetModuleNamespace ().As<v8::Object> ());

    if (!caller.has_value ()) {
	this->bindThisLayer (object, &entry->second);
    }

    // init() and the first update() run from tick(), once the whole scene has been constructed
}

ScriptEngine::LayerCreation::LayerCreation (ScriptEngine& engine) :
    m_engine (engine), m_mark (engine.moduleMark ()), m_outer (std::exchange (engine.m_creatingLayer, true)),
    m_layer (JS::get (engine.getContext (), engine.getGlobalThis (), "thisLayer")),
    m_object (JS::get (engine.getContext (), engine.getGlobalThis (), "thisObject")) { }

ScriptEngine::LayerCreation::~LayerCreation () {
    const auto context = this->m_engine.getContext ();
    const auto global = this->m_engine.getGlobalThis ();

    this->m_engine.m_creatingLayer = this->m_outer;
    JS::set (context, global, "thisLayer", this->m_layer);
    JS::set (context, global, "thisObject", this->m_object);
}

void ScriptEngine::LayerCreation::start () {
    auto& engine = this->m_engine;

    engine.m_creatingLayer = false;

    // the scene is not complete while its scripts load
    if (engine.m_evaluatingModuleBody) {
	return;
    }

    const auto created = engine.modulesWhere ([this] (const LoadedModule& module) {
	return module.order >= this->m_mark && !module.initialized;
    });
    const bool runningUpdate = std::exchange (engine.m_runningUpdate, false);

    engine.forModules (created, &ScriptEngine::initializeModule);

    // at the start of the scene the rest comes with everybody else's
    if (!engine.m_startingScene) {
	for (const auto& key : created | std::views::values) {
	    if (const auto entry = engine.m_scriptModules.find (key); entry != engine.m_scriptModules.end ()) {
		entry->second.delivered = true;
	    }
	}

	engine.forModules (created, &ScriptEngine::deliverMediaState);
    }

    engine.m_runningUpdate = runningUpdate;
}

ScriptEngine::ModuleOrder ScriptEngine::modulesWhere (const std::function<bool (const LoadedModule&)>& wanted) const {
    ModuleOrder order;

    for (const auto& [key, module] : this->m_scriptModules) {
	if (!module.dropped && wanted (module)) {
	    order.emplace_back (module.order, key);
	}
    }

    std::ranges::sort (order);

    return order;
}

void ScriptEngine::forModules (const ModuleOrder& order, const ModuleStep step) {
    for (const auto& key : order | std::views::values) {
	const auto entry = this->m_scriptModules.find (key);

	if (entry == this->m_scriptModules.end () || entry->second.dropped) {
	    continue;
	}

	const v8::HandleScope handleScope (this->m_isolate);
	const RunningScope running (*this, &entry->second);

	(this->*step) (key, entry->second);
    }
}

v8::MaybeLocal<v8::Value> ScriptEngine::findAnimation (const std::string& name, std::optional<int> objectId) {
    const auto group = objectId.has_value () ? std::optional ("obj" + std::to_string (*objectId)) : std::nullopt;
    auto* clock = this->m_animations.findByName (name, group);

    if (clock == nullptr) {
	return {};
    }

    return this->m_adapters.object->animation (this->m_animations.getId (), clock->getId ());
}

v8::MaybeLocal<v8::Value> ScriptEngine::findAnimation (const std::string& name, const std::string& group) {
    auto* clock = this->m_animations.findByName (name, group);

    if (clock == nullptr) {
	return {};
    }

    return this->m_adapters.object->animation (this->m_animations.getId (), clock->getId ());
}

ScriptEngine::RunningScope::RunningScope (ScriptEngine& engine, LoadedModule* module) :
    m_engine (engine), m_previous (engine.m_runningModule) {
    if (module == nullptr) {
	return;
    }

    engine.m_runningModule = module;

    if (module->object != nullptr) {
	engine.bindThisLayer (*module->object, module);
    }
}

void ScriptEngine::bindThisLayer (ScriptableObject& object, LoadedModule* module) {
    const auto context = this->getContext ();
    const auto global = this->getGlobalThis ();
    const v8::Local<v8::Value> layer = this->m_adapters.object->instantiate (object);

    JS::set (context, global, "thisLayer", layer);

    // thisObject is the module's owner (WE pushes the object given when the script was
    // created, thisLayer the layer of the call): live WE has thisObject === thisLayer for layer properties
    if (module == nullptr || !module->thisObjectFactory) {
	JS::set (context, global, "thisObject", layer);
	return;
    }

    if (module->thisObject.IsEmpty ()) {
	const auto owner = module->thisObjectFactory (*this);

	if (owner->IsNullOrUndefined ()) {
	    JS::set (context, global, "thisObject", owner);
	    return;
	}

	module->thisObject.Reset (this->m_isolate, owner);
    }

    JS::set (context, global, "thisObject", module->thisObject.Get (this->m_isolate));
}

void ScriptEngine::dispatchAnimationEvents () {
    const auto context = this->getContext ();

    for (const auto& event : this->m_animations.takeEvents ()) {
	const auto* clock = this->m_animations.clock (event.clock);

	if (clock == nullptr) {
	    continue;
	}

	for (auto& [key, module] : this->m_scriptModules) {
	    if (&module.value != &clock->getRootValue () || !module.initialized || module.dropped) {
		continue;
	    }

	    const v8::HandleScope handleScope (this->m_isolate);
	    const v8::TryCatch tryCatch (this->m_isolate);

	    this->m_runningModule = &module;

	    if (module.object != nullptr) {
		this->bindThisLayer (*module.object, &module);
	    }

	    const v8::Local<v8::Object> eventObject = v8::Object::New (this->m_isolate);
	    JS::set (context, eventObject, "frame", v8::Number::New (this->m_isolate, event.frame));
	    JS::set (context, eventObject, "name", JS::string (this->m_isolate, event.name));

	    v8::Local<v8::Value> args[] = { eventObject, this->moduleToJs (module) };
	    v8::Local<v8::Value> result;

	    if (!this->call (module, "animationEvent", 2, args).ToLocal (&result)) {
		logJSException (this->m_isolate, tryCatch, key.c_str (), module.value.getScriptSource ());
	    } else {
		this->assignModuleResult (result, module);
	    }

	    break;
	}
    }
}

void ScriptEngine::initializeModule (const std::string& key, LoadedModule& module) {
    module.initialized = true;

    // init() gets the base value once before update() runs, scripts stash it
    {
	const v8::TryCatch tryCatch (this->m_isolate);
	v8::Local<v8::Value> initArgs[] = { this->moduleToJs (module) };
	const DynamicValue valueBeforeInit (module.value);
	v8::Local<v8::Value> initResult;

	if (!this->call (module, "init", 1, initArgs).ToLocal (&initResult)) {
	    logJSException (this->m_isolate, tryCatch, key.c_str (), module.value.getScriptSource ());
	} else if (
	    valueBeforeInit.getType () == module.value.getType ()
	    && valueBeforeInit.getVec4 () == module.value.getVec4 ()
	    && valueBeforeInit.getString () == module.value.getString ()
	) {
	    // init() may hand back a different starting value, unless something already moved the property meanwhile
	    this->assignModuleResult (initResult, module);
	}
    }
}

void ScriptEngine::deliverUserProperties (const std::string& key, LoadedModule& module) {
    // WE hands every user property to applyUserProperties() once at load, then only changed ones
    {
	const v8::TryCatch tryCatch (this->m_isolate);
	v8::Local<v8::Value> applyArgs[] = { this->initialUserProperties () };

	if (this->call (module, "applyUserProperties", 1, applyArgs).IsEmpty ()) {
	    logJSException (this->m_isolate, tryCatch, key.c_str (), module.value.getScriptSource ());
	}
    }
}

void ScriptEngine::deliverGeneralSettings (const std::string& key, LoadedModule& module) {
    // a script that exports applyGeneralSettings() gets WE's general settings, which hold the interface
    // language only (checked in live WE: one member, `language`, "en-us"; tools/wecompare/probes/general_settings.py)
    {
	const v8::TryCatch tryCatch (this->m_isolate);
	const auto context = this->getContext ();
	const v8::Local<v8::Object> settings = v8::Object::New (this->m_isolate);

	JS::set (
	    context, settings, "language",
	    JS::string (this->m_isolate, Data::Parsers::Localization::interfaceLanguage ())
	);

	v8::Local<v8::Value> settingsArgs[] = { settings };

	if (this->call (module, "applyGeneralSettings", 1, settingsArgs).IsEmpty ()) {
	    logJSException (this->m_isolate, tryCatch, key.c_str (), module.value.getScriptSource ());
	}
    }
}

void ScriptEngine::deliverMediaState (const std::string&, LoadedModule& module) {
    this->notifyMediaUpdate (this->m_mediaSource.getMediaInfo (), MediaChange::Metadata, &module);
}

// the project's properties plus WE's own: WE drops the project's alignment/volume/rate/cameraparallax, adds its
// defaults for the scene's flags (0xD0 plus volume/alignment/cameraparallax) and removes the disabled ones, and adds a
// grey schemecolor. Sorted by name like WE's JSON object
v8::Local<v8::Object> ScriptEngine::initialUserProperties () {
    auto* isolate = this->m_isolate;
    const auto context = this->getContext ();
    const auto& scene = this->m_engineObject->getScene ();
    const auto& flags = scene.getScene ().engineProperties;
    const auto number = [isolate] (int value) -> v8::Local<v8::Value> { return v8::Integer::New (isolate, value); };
    const auto boolean = [isolate] (bool value) -> v8::Local<v8::Value> { return v8::Boolean::New (isolate, value); };

    struct EngineProperty {
	const char* name {};
	v8::Local<v8::Value> value;
	bool enabled {};
	// the project's own value doesn't count
	bool replaces {};
    };

    const auto& settings = this->m_engineObject->getScene ().getContext ().getApp ().getContext ().settings;
    const auto& adjustments = scene.getImageAdjustments ();
    const int volume
	= settings.audio.enabled ? static_cast<int> (std::lround (settings.audio.volume * 100.0 / 128.0)) : 0;
    const int rate = static_cast<int> (std::lround (settings.render.playbackSpeed * 100.0f));

    const EngineProperty engineProperties[] = {
	{ "volume", number (volume), flags.volume, true },
	{ "rate", number (rate), true, true },
	{ "audioprocessing", boolean (settings.audio.audioprocessing),
	  scene.getScene ().project.supportsAudioProcessing, true },
	{ "cameraparallax", boolean (!settings.mouse.disableparallax), flags.cameraParallax, true },
	{ "alignment", number (0), flags.alignment, true },
	{ "alignmentposition", number (50), flags.alignment, false },
	{ "alignmentx", number (50), flags.alignment, false },
	{ "alignmenty", number (50), flags.alignment, false },
	{ "alignmentz", number (100), flags.alignment, false },
	{ "alignmentfliph", boolean (adjustments.flipHorizontal.value_or (false)), true, false },
	{ "wcc_v", JS::string (isolate, adjustments.filter.value_or ("")), true, false },
	{ "wcc_amt", number (static_cast<int> (std::lround (adjustments.filterStrength.value_or (100.0f)))), true,
	  false },
	{ "wec_e", boolean (adjustments.colorEnabled.value_or (false)), true, false },
	{ "wec_brs", number (static_cast<int> (std::lround (adjustments.brightness.value_or (50.0f)))), true, false },
	{ "wec_con", number (static_cast<int> (std::lround (adjustments.contrast.value_or (50.0f)))), true, false },
	{ "wec_sa", number (static_cast<int> (std::lround (adjustments.saturation.value_or (50.0f)))), true, false },
	{ "wec_hue", number (static_cast<int> (std::lround (adjustments.hue.value_or (50.0f)))), true, false },
	{ "schemecolor", this->m_adapters.vec3->create (glm::vec3 (0.5f)), true, false },
    };

    std::map<std::string, v8::Local<v8::Value>> values;

    for (const auto& [name, property] : scene.getUserProperties ()) {
	values.emplace (name, this->userPropertyToJs (*property));
    }

    for (const auto& property : engineProperties) {
	if (!property.enabled) {
	    values.erase (property.name);
	} else if (property.replaces) {
	    values.insert_or_assign (property.name, property.value);
	} else {
	    values.try_emplace (property.name, property.value);
	}
    }

    const v8::Local<v8::Object> result = v8::Object::New (isolate);

    for (const auto& [name, value] : values) {
	JS::set (context, result, name, value);
    }

    return result;
}

namespace {
constexpr const char* CURSOR_HANDLERS[]
    = { "cursorEnter", "cursorLeave", "cursorMove", "cursorDown", "cursorUp", "cursorClick" };
}

std::unordered_set<const ScriptableObject*> ScriptEngine::cursorHandlerObjects () {
    std::unordered_set<const ScriptableObject*> objects;
    const Scope scope (*this);
    const auto context = this->getContext ();

    for (auto& module : this->m_scriptModules | std::views::values) {
	if (!module.initialized || module.dropped || module.module.IsEmpty ()) {
	    continue;
	}

	if (module.cursorHandlers < 0) {
	    const v8::TryCatch tryCatch (this->m_isolate);

	    module.cursorHandlers = 0;

	    for (const char* handler : CURSOR_HANDLERS) {
		if (JS::get (context, module.module.Get (this->m_isolate), handler)->IsFunction ()) {
		    module.cursorHandlers = 1;
		}
	    }
	}

	if (module.cursorHandlers > 0) {
	    objects.insert (module.object);
	}
    }

    return objects;
}

bool ScriptEngine::wantsPointerButtons () {
    if (this->m_buttonStateRead) {
	return true;
    }

    const Scope scope (*this);
    const auto context = this->getContext ();

    for (auto& module : this->m_scriptModules | std::views::values) {
	if (!module.initialized || module.dropped || module.module.IsEmpty ()) {
	    continue;
	}

	if (module.buttonHandlers < 0) {
	    const v8::TryCatch tryCatch (this->m_isolate);

	    module.buttonHandlers = 0;

	    for (const char* handler : { "cursorDown", "cursorUp", "cursorClick" }) {
		if (JS::get (context, module.module.Get (this->m_isolate), handler)->IsFunction ()) {
		    module.buttonHandlers = 1;
		}
	    }
	}

	if (module.buttonHandlers > 0) {
	    return true;
	}
    }

    return false;
}

void ScriptEngine::dispatchCursorEvent (
    const char* handler, ScriptableObject& object, const glm::vec2& worldPosition, const glm::vec3& localPosition,
    const std::optional<std::string>& hitBox
) {
    const Scope scope (*this);
    const auto context = this->getContext ();

    const auto makePosition = [this] (const glm::vec3& value) {
	DynamicValue position (value);

	return this->m_adapters.vec3->instantiate (position);
    };

    for (auto& [key, module] : this->m_scriptModules) {
	if (module.object != &object || !module.initialized || module.dropped || module.cursorHandlers <= 0) {
	    continue;
	}

	const v8::HandleScope handleScope (this->m_isolate);
	const v8::TryCatch tryCatch (this->m_isolate);

	this->m_runningModule = &module;
	this->bindThisLayer (*module.object, &module);

	const v8::Local<v8::Object> event = v8::Object::New (this->m_isolate);
	JS::set (context, event, "button", v8::Integer::New (this->m_isolate, 0));
	JS::set (context, event, "worldPosition", makePosition (glm::vec3 (worldPosition, 0.0f)));
	JS::set (context, event, "localPosition", makePosition (localPosition));

	if (hitBox.has_value ()) {
	    JS::set (context, event, "hitBox", JS::string (this->m_isolate, *hitBox));
	}

	v8::Local<v8::Value> args[] = { event };

	const std::string_view name = handler;

	this->m_inButtonCallback = name == "cursorDown" || name == "cursorUp" || name == "cursorClick";
	this->m_userCommandAvailable = this->m_inButtonCallback;

	if (this->call (module, handler, 1, args).IsEmpty ()) {
	    logJSException (this->m_isolate, tryCatch, key.c_str (), module.value.getScriptSource ());
	}

	this->m_inButtonCallback = false;
	this->m_userCommandAvailable = false;
    }

    this->m_runningModule = nullptr;
}

void ScriptEngine::addAnimationLayerEndedCallback (
    const ScriptableObject& owner, size_t serial, v8::Local<v8::Value> callback
) {
    if (!callback->IsFunction ()) {
	return;
    }

    this->m_animationLayerEndedCallbacks.push_back (
	{ .owner = &owner,
	  .serial = serial,
	  .callback = v8::Global<v8::Function> (this->m_isolate, callback.As<v8::Function> ()),
	  .module = this->m_runningModule }
    );
}

void ScriptEngine::dispatchAnimationLayerEnded (const ScriptableObject& owner, size_t serial) {
    const Scope scope (*this);
    const auto context = this->getContext ();

    // index based, a callback is free to register more callbacks
    for (size_t index = 0; index < this->m_animationLayerEndedCallbacks.size (); index++) {
	const auto& entry = this->m_animationLayerEndedCallbacks[index];

	if (entry.owner != &owner || entry.serial != serial) {
	    continue;
	}

	// the registering module may have been retired since, only a live one gets rebound
	LoadedModule* module = nullptr;
	for (auto& candidate : this->m_scriptModules | std::views::values) {
	    if (&candidate == entry.module && !candidate.dropped && candidate.object != nullptr) {
		module = &candidate;
		break;
	    }
	}

	const v8::HandleScope handleScope (this->m_isolate);
	const RunLimit limit (*this);
	const v8::TryCatch tryCatch (this->m_isolate);
	const v8::Local<v8::Function> callback = entry.callback.Get (this->m_isolate);

	const auto run = [&] {
	    const RunningScope running (*this, module);
	    return !callback->Call (context, v8::Undefined (this->m_isolate), 0, nullptr).IsEmpty ();
	};

	if (run ()) {
	    continue;
	}

	this->stopRunaway (module, "animation layer ended callback");

	if (!this->m_runawayReported) {
	    logJSException (this->m_isolate, tryCatch, "animation layer ended callback");
	    continue;
	}

	// it would run away again at the next end
	this->m_animationLayerEndedCallbacks.erase (
	    this->m_animationLayerEndedCallbacks.begin () + static_cast<long> (index)
	);
	index--;
    }
}

void ScriptEngine::dispatchRigEvents (Render::Objects::PuppetRig& rig, ScriptableObject& owner) {
    for (const auto& payload : rig.takeFiredEvents ()) {
	this->dispatchClipEvent (owner, payload);
    }
    rig.finishEndedLayers ([this, &owner] (size_t serial) { this->dispatchAnimationLayerEnded (owner, serial); });
    for (const auto& removed : rig.takeRemovedLayers ()) {
	owner.unregisterAnimationLayerProperties (removed.serial);

	// a one-shot clip's callbacks end with it, tick () removes them
	for (auto& ended : this->m_animationLayerEndedCallbacks) {
	    if (ended.owner == &owner && ended.serial == removed.serial) {
		ended.owner = nullptr;
	    }
	}
    }
}

void ScriptEngine::dispatchClipEvent (const ScriptableObject& owner, const std::string& payload) {
    this->dispatchObjectEvent (owner, "animationEvent", payload);
}

void ScriptEngine::dispatchObjectEvent (
    const ScriptableObject& owner, const char* handler, const std::string& payload
) {
    const Scope scope (*this);
    const auto context = this->getContext ();

    for (auto& [key, module] : this->m_scriptModules) {
	if (module.object != &owner || !module.initialized || module.dropped || module.module.IsEmpty ()) {
	    continue;
	}

	const v8::HandleScope handleScope (this->m_isolate);
	v8::Local<v8::Value> function;

	if (!module.module.Get (this->m_isolate)->Get (context, JS::name (this->m_isolate, handler)).ToLocal (&function)
	    || !function->IsFunction ()) {
	    continue;
	}

	v8::Local<v8::Value> event = v8::Null (this->m_isolate);
	{
	    const v8::TryCatch parseCatch (this->m_isolate);
	    v8::Local<v8::Value> parsed;

	    if (v8::JSON::Parse (context, JS::string (this->m_isolate, payload)).ToLocal (&parsed)) {
		event = parsed;
	    }
	}

	const v8::TryCatch tryCatch (this->m_isolate);
	const RunningScope running (*this, &module);

	v8::Local<v8::Value> args[] = { event, this->moduleToJs (module) };
	v8::Local<v8::Value> result;

	if (!this->call (module, handler, 2, args).ToLocal (&result)) {
	    logJSException (this->m_isolate, tryCatch, key.c_str (), module.value.getScriptSource ());
	} else {
	    this->assignModuleResult (result, module);
	}
    }
}

bool ScriptEngine::runAsModule (const std::string& key, const char* what, const std::function<bool ()>& code) {
    const auto it = this->m_scriptModules.find (key);
    LoadedModule* module = it == this->m_scriptModules.end () || it->second.dropped ? nullptr : &it->second;
    const RunLimit limit (*this);
    bool done = false;

    {
	const RunningScope running (*this, module);
	done = code ();
    }

    if (!done) {
	this->stopRunaway (module, what);
    }

    return done;
}

v8::MaybeLocal<v8::Value> ScriptEngine::callAsModule (const std::string& key, v8::Local<v8::Function> callback) {
    v8::MaybeLocal<v8::Value> result;

    this->runAsModule (key, "callback", [&] {
	result = callback->Call (this->getContext (), v8::Undefined (this->m_isolate), 0, nullptr);
	return !result.IsEmpty ();
    });

    return result;
}

void ScriptEngine::setPropertyDegreesProbe (const std::string& key, std::function<std::optional<bool> ()> probe) {
    if (const auto it = this->m_scriptModules.find (key); it != this->m_scriptModules.end ()) {
	it->second.degreesProbe = std::move (probe);
	it->second.inDegrees.reset ();
    }
}

bool ScriptEngine::moduleInDegrees (LoadedModule& module) {
    if (!module.inDegrees.has_value () && module.degreesProbe) {
	module.inDegrees = module.degreesProbe ();
    }

    return module.inDegrees.value_or (false);
}

v8::Local<v8::Value> ScriptEngine::moduleToJs (LoadedModule& module) const {
    return this->propertyToJs (module.value, module.propertyName, ScriptEngine::moduleInDegrees (module));
}

void ScriptEngine::assignModuleResult (v8::Local<v8::Value> result, LoadedModule& module) const {
    this->assignPropertyJsValue (result, module.value, module.propertyName, ScriptEngine::moduleInDegrees (module));
}

void ScriptEngine::setThisObjectFactory (
    const std::string& key, std::function<v8::Local<v8::Value> (ScriptEngine&)> factory
) {
    const auto it = this->m_scriptModules.find (key);

    if (it == this->m_scriptModules.end ()) {
	return;
    }

    it->second.thisObjectFactory = std::move (factory);
    it->second.thisObject.Reset ();
}

void ScriptEngine::initializePending () {
    const auto waiting
	= [this] { return this->modulesWhere ([] (const LoadedModule& module) { return !module.delivered; }); };

    if (waiting ().empty ()) {
	return;
    }

    const Scope scope (*this);

    this->m_startingScene = true;

    // live WE finishes each step for every script before the next one starts (probes/script_start_order.py), the
    // scripts of layers an init () creates take part in the later ones
    for (auto started = waiting (); !started.empty (); started = waiting ()) {
	this->forModules (
	    this->modulesWhere ([] (const LoadedModule& module) { return !module.initialized; }),
	    &ScriptEngine::initializeModule
	);

	started = waiting ();

	for (const auto& key : started | std::views::values) {
	    this->m_scriptModules.at (key).delivered = true;
	}

	this->forModules (started, &ScriptEngine::deliverUserProperties);
	this->forModules (started, &ScriptEngine::deliverGeneralSettings);
	this->forModules (started, &ScriptEngine::deliverMediaState);
    }

    this->m_startingScene = false;
}

void ScriptEngine::tick () {
    const Scope scope (*this);

    // tasks V8 posts back to this thread (GC finalization, compile jobs) only run when asked to
    while (v8::platform::PumpMessageLoop (&JS::platform (), this->m_isolate)) { }

    // WE: property animations and their events, timers, engine.animate, updates (probes/api_cases.py animorder29d).
    this->m_animations.tick (this->m_scene.getDeltaTime ());
    this->dispatchAnimationEvents ();

    this->m_engineObject->tick ();

    // collected first, a callback is free to register more callbacks or fetch more video textures
    {
	const v8::HandleScope handleScope (this->m_isolate);

	for (const auto& [owner, callback] : this->m_adapters.object->takeDueVideoEndedCallbacks ()) {
	    // the callback before may have destroyed this one's layer
	    if (this->isDropped (owner)) {
		continue;
	    }

	    const v8::TryCatch tryCatch (this->m_isolate);

	    if (this->callAsModule (owner, callback).IsEmpty () && !this->m_runawayReported) {
		logJSException (this->m_isolate, tryCatch, "video ended callback");
	    }
	}
    }

    // safe to erase retired modules now, nothing is mid-iteration and no queueScript() is on the stack
    for (const auto& key : this->m_retiredScriptKeys) {
	this->eraseModule (key);
    }
    this->m_retiredScriptKeys.clear ();
    std::erase_if (this->m_animationLayerEndedCallbacks, [] (const auto& ended) { return ended.owner == nullptr; });
    this->restoreHeapLimit ();

    // scene order like WE (3444535389's bee reads values an earlier object's script writes, NaN otherwise); keys looked
    // up per module, update() may rebind
    uint64_t known = this->m_nextModuleOrder;
    ModuleOrder order = this->modulesWhere ([] (const LoadedModule&) { return true; });

    for (size_t index = 0; index < order.size () || known != this->m_nextModuleOrder; index++) {
	// the layers this frame's scripts created come last
	if (index == order.size ()) {
	    const auto created
		= this->modulesWhere ([known] (const LoadedModule& module) { return module.order >= known; });

	    known = this->m_nextModuleOrder;
	    order.insert (order.end (), created.begin (), created.end ());

	    if (created.empty ()) {
		break;
	    }
	}

	const std::string key = order[index].second;
	const auto entry = this->m_scriptModules.find (key);
	if (entry == this->m_scriptModules.end () || entry->second.dropped) {
	    continue;
	}
	auto& module = entry->second;

	LWE_ZONE_NAMED (key);
	const v8::HandleScope handleScope (this->m_isolate);

	this->m_runningModule = &module;

	// thisLayer is one global, rebind it to this module's layer
	if (module.object != nullptr) {
	    this->bindThisLayer (*module.object, &module);
	}

	if (!module.initialized) {
	    module.delivered = true;
	    this->initializeModule (key, module);
	    this->deliverUserProperties (key, module);
	    this->deliverGeneralSettings (key, module);
	    this->deliverMediaState (key, module);
	}

	const v8::TryCatch tryCatch (this->m_isolate);
	v8::Local<v8::Value> args[] = { this->moduleToJs (module) };
	v8::Local<v8::Value> result;

	// scenescript64 keeps the index of the export being called (+1580, 1 = update) for IModelData.replaceData
	this->m_runningUpdate = true;
	const bool ok = this->call (module, "update", 1, args).ToLocal (&result);
	this->m_runningUpdate = false;

	if (!ok) {
	    logJSException (this->m_isolate, tryCatch, key.c_str (), module.value.getScriptSource ());
	    continue;
	}

	this->assignModuleResult (result, module);
    }

    this->m_engineObject->activateAnimations ();
}

Media::ThumbnailPalette ScriptEngine::thumbnailPaletteFor (const Media::MediaSource::MediaInfo& media) {
    if (!media.cover.has_value ()) {
	return {};
    }

    if (this->m_palettePath == *media.cover) {
	return this->m_palette;
    }

    this->m_palettePath = *media.cover;
    this->m_palette = Media::loadThumbnailPalette (media.cover->string ());

    return this->m_palette;
}

v8::MaybeLocal<v8::Value>
ScriptEngine::callEvent (LoadedModule& module, const char* name, int argc, v8::Local<v8::Value> argv[]) {
    const RunningScope running (*this, &module);

    return this->call (module, name, argc, argv);
}

void ScriptEngine::editorDraw (Render::EditorDrawing& drawing) {
    if (this->m_scriptModules.empty ()) {
	return;
    }

    const Scope scope (*this);

    if (this->m_editorDrawObject.IsEmpty ()) {
	this->m_editorDrawObject.Reset (this->m_isolate, makeEditorDrawObject (this->getContext ()));
    }

    for (auto& module : this->m_scriptModules | std::views::values) {
	if (module.dropped) {
	    continue;
	}

	const v8::HandleScope handleScope (this->m_isolate);
	const v8::TryCatch tryCatch (this->m_isolate);
	v8::Local<v8::Value> args[] = { this->m_editorDrawObject.Get (this->m_isolate) };

	drawing.beginScript ();
	this->m_editorDrawing = &drawing;
	const bool failed = this->callEvent (module, "editorDraw", 1, args).IsEmpty ();
	this->m_editorDrawing = nullptr;

	if (failed) {
	    drawing.discardScript ();
	    logJSException (this->m_isolate, tryCatch, "editorDraw", module.value.getScriptSource ());
	}
    }
}

void ScriptEngine::notifyResizeScreen (const glm::vec2& size) {
    const Scope scope (*this);
    auto* isolate = this->m_isolate;

    for (auto& module : this->m_scriptModules | std::views::values) {
	if (!module.initialized || module.dropped) {
	    continue;
	}

	const v8::TryCatch tryCatch (isolate);
	v8::Local<v8::Value> args[] = { this->m_adapters.vec2->create (size) };

	if (this->callEvent (module, "resizeScreen", 1, args).IsEmpty ()) {
	    logJSException (isolate, tryCatch, "resizeScreen", module.value.getScriptSource ());
	}
    }
}

void ScriptEngine::notifyUserPropertiesChanged (const std::vector<std::string>& names) {
    const Scope scope (*this);
    this->m_scriptPropertiesObject->userPropertiesChanged (names);
    const auto context = this->getContext ();
    auto* isolate = this->m_isolate;
    const auto& properties = this->m_engineObject->getScene ().getUserProperties ();

    for (auto& module : this->m_scriptModules | std::views::values) {
	if (!module.initialized || module.dropped) {
	    continue;
	}

	const v8::TryCatch tryCatch (isolate);
	const v8::Local<v8::Object> userProps = v8::Object::New (isolate);

	for (const auto& name : names) {
	    if (const auto it = properties.find (name); it != properties.end ()) {
		JS::set (context, userProps, name, this->userPropertyToJs (*it->second));
	    }
	}

	v8::Local<v8::Value> args[] = { userProps };

	if (this->callEvent (module, "applyUserProperties", 1, args).IsEmpty ()) {
	    logJSException (isolate, tryCatch, "applyUserProperties", module.value.getScriptSource ());
	}
    }
}

void ScriptEngine::notifyMediaUpdate (
    const Media::MediaSource::MediaInfo& media, MediaChange change, LoadedModule* only
) {
    const Scope scope (*this);
    const auto context = this->getContext ();
    auto* isolate = this->m_isolate;

    const auto palette = this->thumbnailPaletteFor (media);
    const auto color = [this] (const glm::vec3& value) {
	DynamicValue dynamic (value);

	return this->m_adapters.vec3->instantiate (dynamic);
    };

    // WE cases 14 to 18
    const v8::Local<v8::Object> statusEvent = v8::Object::New (isolate);

    JS::set (context, statusEvent, "enabled", v8::Boolean::New (isolate, true));

    const v8::Local<v8::Object> propertiesEvent = v8::Object::New (isolate);

    // SMTC subtitle and content type have no MPRIS counterpart
    JS::set (context, propertiesEvent, "title", JS::string (isolate, media.title));
    JS::set (context, propertiesEvent, "artist", JS::string (isolate, media.artist));
    JS::set (context, propertiesEvent, "albumArtist", JS::string (isolate, media.albumArtist));
    JS::set (context, propertiesEvent, "albumTitle", JS::string (isolate, media.album));
    JS::set (context, propertiesEvent, "subTitle", JS::string (isolate, ""));
    JS::set (context, propertiesEvent, "genres", JS::string (isolate, media.genres));
    JS::set (context, propertiesEvent, "contentType", JS::string (isolate, ""));

    const v8::Local<v8::Object> playbackEvent = v8::Object::New (isolate);

    JS::set (context, playbackEvent, "state", v8::Integer::New (isolate, media.playbackState));

    const v8::Local<v8::Object> mediaTimelineEvent = v8::Object::New (isolate);

    // MPRIS counts in microseconds, scripts and pages in seconds
    JS::set (context, mediaTimelineEvent, "position", v8::Number::New (isolate, media.position / 1000000.0));
    JS::set (context, mediaTimelineEvent, "duration", v8::Number::New (isolate, media.duration / 1000000.0));

    const v8::Local<v8::Object> mediaThumbnailEvent = v8::Object::New (isolate);

    JS::set (context, mediaThumbnailEvent, "hasThumbnail", v8::Boolean::New (isolate, media.cover.has_value ()));
    JS::set (context, mediaThumbnailEvent, "primaryColor", color (palette.primary));
    JS::set (context, mediaThumbnailEvent, "secondaryColor", color (palette.secondary));
    JS::set (context, mediaThumbnailEvent, "tertiaryColor", color (palette.tertiary));
    JS::set (context, mediaThumbnailEvent, "textColor", color (palette.text));
    JS::set (context, mediaThumbnailEvent, "highContrastColor", color (palette.highContrast));

    std::vector<std::pair<const char*, v8::Local<v8::Value>>> events;

    if (only != nullptr) {
	// on load: status, then playback state, properties, thumbnail and timeline
	events.emplace_back ("mediaStatusChanged", statusEvent);

	if (media.available && media.playbackState != Media::MediaSource::Stopped) {
	    events.emplace_back ("mediaPlaybackChanged", playbackEvent);
	}
	if (media.available && !media.title.empty ()) {
	    events.emplace_back ("mediaPropertiesChanged", propertiesEvent);
	}
	if (media.available && media.cover.has_value ()) {
	    events.emplace_back ("mediaThumbnailChanged", mediaThumbnailEvent);
	}
	if (media.available && WallpaperEngine::Data::Utils::isNonZero (media.duration)) {
	    events.emplace_back ("mediaTimelineChanged", mediaTimelineEvent);
	}
    } else if (change == MediaChange::Thumbnail) {
	events = { { "mediaThumbnailChanged", mediaThumbnailEvent } };
    } else {
	events = {
	    { "mediaPropertiesChanged", propertiesEvent },
	    { "mediaPlaybackChanged", playbackEvent },
	    { "mediaTimelineChanged", mediaTimelineEvent },
	};
    }

    for (auto& module : this->m_scriptModules | std::views::values) {
	// modules that haven't run init() yet get the current media state replayed once they do
	if (!module.initialized || module.dropped || (only != nullptr && only != &module)) {
	    continue;
	}

	for (auto [handler, event] : events) {
	    const v8::TryCatch tryCatch (isolate);
	    v8::Local<v8::Value> args[] = { event };

	    if (this->callEvent (module, handler, 1, args).IsEmpty ()) {
		logJSException (isolate, tryCatch, handler, module.value.getScriptSource ());
	    }
	}
    }
}
