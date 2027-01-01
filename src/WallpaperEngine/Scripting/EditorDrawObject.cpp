#include "EditorDrawObject.h"

#include <cmath>
#include <optional>
#include <string_view>
#include <vector>

#include "JS.h"
#include "ScriptEngine.h"
#include "WallpaperEngine/Render/EditorDrawing.h"

using namespace WallpaperEngine::Scripting;
using WallpaperEngine::Render::EditorDrawing;

namespace {
using Info = v8::FunctionCallbackInfo<v8::Value>;
using Result = EditorDrawing::Result;

std::optional<float> numberOf (v8::Local<v8::Value> value) {
    if (!value->IsNumber ()) {
	return std::nullopt;
    }

    const auto number = static_cast<float> (value.As<v8::Number> ()->Value ());

    return std::isfinite (number) ? std::optional (number) : std::nullopt;
}

template <int components>
std::optional<glm::vec<components, float>> vectorOf (const Info& info, v8::Local<v8::Value> value) {
    if (!value->IsObject ()) {
	return std::nullopt;
    }

    glm::vec<components, float> out {};

    for (int i = 0; i < components; i++) {
	const auto number = numberOf (
	    JS::get (info.GetIsolate ()->GetCurrentContext (), value, std::string_view ("xyzw").substr (i, 1))
	);

	if (!number) {
	    return std::nullopt;
	}

	out[i] = *number;
    }

    return out;
}

std::optional<std::vector<glm::vec3>> pointsOf (const Info& info, v8::Local<v8::Value> value) {
    if (!value->IsArray ()) {
	return std::nullopt;
    }

    const auto array = value.As<v8::Array> ();
    std::vector<glm::vec3> out;

    // more than the budget holds is refused by the shape anyway
    for (uint32_t i = 0; i < array->Length () && i <= EditorDrawing::SCRIPT_BUDGET; i++) {
	v8::Local<v8::Value> element;

	if (!array->Get (info.GetIsolate ()->GetCurrentContext (), i).ToLocal (&element)) {
	    return std::nullopt;
	}

	const auto point = vectorOf<3> (info, element);

	if (!point) {
	    return std::nullopt;
	}

	out.push_back (*point);
    }

    return out;
}

// one centre or a list of them
std::optional<std::vector<glm::vec3>> centresOf (const Info& info) {
    if (info[0]->IsArray ()) {
	return pointsOf (info, info[0]);
    }

    const auto one = vectorOf<3> (info, info[0]);

    return one ? std::optional (std::vector { *one }) : std::nullopt;
}

std::optional<bool> flagOf (const Info& info, const int index, const bool fallback) {
    if (info[index]->IsUndefined ()) {
	return fallback;
    }

    return info[index]->IsBoolean () ? std::optional (info[index]->IsTrue ()) : std::nullopt;
}

std::optional<int> subdivisionsOf (const Info& info, const int index, const int fallback) {
    if (info[index]->IsUndefined ()) {
	return fallback;
    }

    const auto number = numberOf (info[index]);

    if (!number || std::trunc (*number) != *number || *number < 3.0f || *number > 256.0f) {
	return std::nullopt;
    }

    return static_cast<int> (*number);
}

std::optional<EditorDrawing::Style> styleOf (const Info& info, const int color, const int depth) {
    const auto rgba = vectorOf<4> (info, info[color]);
    const auto test = flagOf (info, depth, true);

    return rgba && test ? std::optional (EditorDrawing::Style { *rgba, *test }) : std::nullopt;
}

std::optional<float> lengthOf (const Info& info, const int index) {
    const auto number = numberOf (info[index]);

    return number && *number > 0.0f ? number : std::nullopt;
}

std::optional<glm::vec3> sizeOf (const Info& info, const int index) {
    const auto size = vectorOf<3> (info, info[index]);

    return size && size->x > 0.0f && size->y > 0.0f && size->z > 0.0f ? size : std::nullopt;
}

template <typename Draw> Result each (const std::vector<glm::vec3>& centres, const Draw& draw) {
    for (const auto& centre : centres) {
	if (const auto result = draw (centre); result != Result::Done) {
	    return result;
	}
    }

    return Result::Done;
}

Result line (const Info& info, EditorDrawing& to) {
    const auto start = vectorOf<3> (info, info[0]);
    const auto end = vectorOf<3> (info, info[1]);
    const auto style = styleOf (info, 2, 3);

    return start && end && style ? to.line (*start, *end, *style) : Result::Invalid;
}

Result polyline (const Info& info, EditorDrawing& to) {
    const auto points = pointsOf (info, info[0]);
    const auto closed = flagOf (info, 2, false);
    const auto style = styleOf (info, 1, 3);

    return points && closed && style ? to.polyline (*points, *closed, *style) : Result::Invalid;
}

Result wireBox (const Info& info, EditorDrawing& to) {
    const auto centres = centresOf (info);
    const auto style = styleOf (info, 2, 3);

    if (!centres || !style) {
	return Result::Invalid;
    }

    if (info[1]->IsNumber ()) {
	const auto pixels = lengthOf (info, 1);

	return pixels ? each (*centres, [&] (const auto& at) { return to.wireBox (at, *pixels, *style); })
		      : Result::Invalid;
    }

    const auto size = sizeOf (info, 1);

    return size ? each (*centres, [&] (const auto& at) { return to.wireBox (at, *size, *style); }) : Result::Invalid;
}

Result wireCircle (const Info& info, EditorDrawing& to) {
    const auto centre = vectorOf<3> (info, info[0]);
    const auto radius = lengthOf (info, 1);
    const auto count = subdivisionsOf (info, 3, 32);
    const auto style = styleOf (info, 2, 4);

    return centre && radius && count && style ? to.wireCircle (*centre, *radius, *count, *style) : Result::Invalid;
}

template <bool shaded> Result box (const Info& info, EditorDrawing& to) {
    const auto centres = centresOf (info);
    const auto size = sizeOf (info, 1);
    const auto style = styleOf (info, 2, 3);

    return centres && size && style
	? each (*centres, [&] (const auto& at) { return to.box (at, *size, shaded, *style); })
	: Result::Invalid;
}

enum class SphereKind { Wire, Filled, Shaded };

template <SphereKind kind> Result sphere (const Info& info, EditorDrawing& to) {
    const auto centres = centresOf (info);
    const auto radius = lengthOf (info, 1);
    const auto longitudes = subdivisionsOf (info, 3, 8);
    const auto latitudes = subdivisionsOf (info, 4, 4);
    const auto style = styleOf (info, 2, 5);

    if (!centres || !radius || !longitudes || !latitudes || !style) {
	return Result::Invalid;
    }

    const EditorDrawing::Sphere shape { *radius, *longitudes, *latitudes };

    return each (*centres, [&] (const auto& at) {
	return kind == SphereKind::Wire ? to.wireSphere (at, shape, *style)
					: to.sphere (at, shape, kind == SphereKind::Shaded, *style);
    });
}

Result fillLine (const Info& info, EditorDrawing& to) {
    const auto start = vectorOf<3> (info, info[0]);
    const auto end = vectorOf<3> (info, info[1]);
    const auto thickness = lengthOf (info, 3);
    const auto style = styleOf (info, 2, 4);

    return start && end && thickness && style ? to.ribbon (std::array { *start, *end }, *thickness, false, *style)
					      : Result::Invalid;
}

Result fillPolyline (const Info& info, EditorDrawing& to) {
    const auto points = pointsOf (info, info[0]);
    const auto thickness = lengthOf (info, 2);
    const auto closed = flagOf (info, 3, false);
    const auto style = styleOf (info, 1, 4);

    return points && thickness && closed && style ? to.ribbon (*points, *thickness, *closed, *style) : Result::Invalid;
}

template <Result (*Draw) (const Info&, EditorDrawing&)> void command (const Info& info) {
    auto* isolate = info.GetIsolate ();
    auto* drawing = ScriptEngine::from (isolate).editorDrawing ();

    if (drawing == nullptr) {
	JS::throwSyntaxError (isolate, "Editor draw commands can only be used during editorDraw.");
	return;
    }

    Result result;

    {
	// a getter of an argument may throw, that error is the one to show
	v8::TryCatch tryCatch (isolate);

	result = Draw (info, *drawing);

	if (tryCatch.HasCaught ()) {
	    tryCatch.ReThrow ();
	    return;
	}
    }

    switch (result) {
	case Result::Done:
	    return;
	case Result::Invalid:
	    JS::throwTypeError (isolate, "Invalid argument");
	    return;
	case Result::ScriptBudget:
	    JS::throwRangeError (isolate, "EditorDraw per-script vertex budget exceeded");
	    return;
	case Result::FrameBudget:
	    JS::throwRangeError (isolate, "EditorDraw shared frame vertex budget exceeded");
	    return;
    }
}
}

v8::Local<v8::Object> WallpaperEngine::Scripting::makeEditorDrawObject (v8::Local<v8::Context> context) {
    const auto object = v8::Object::New (v8::Isolate::GetCurrent ());
    const auto define = [&] (const char* name, v8::FunctionCallback callback) {
	JS::define (context, object, name, JS::function (context, callback));
    };

    define ("line", command<line>);
    define ("polyline", command<polyline>);
    define ("wireBox", command<wireBox>);
    define ("wireCircle", command<wireCircle>);
    define ("wireSphere", command<sphere<SphereKind::Wire>>);
    define ("fillBox", command<box<false>>);
    define ("fillSphere", command<sphere<SphereKind::Filled>>);
    define ("fillLine", command<fillLine>);
    define ("fillPolyline", command<fillPolyline>);
    define ("shadedBox", command<box<true>>);
    define ("shadedSphere", command<sphere<SphereKind::Shaded>>);

    return object;
}
