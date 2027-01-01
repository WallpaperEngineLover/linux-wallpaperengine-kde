#include "PathParser.h"

#include <optional>
#include <sstream>
#include <string>

#include <glm/glm.hpp>

using namespace WallpaperEngine::Data::Model;

namespace WallpaperEngine::Data::Parsers {
namespace {
    using Json = WallpaperEngine::Data::JSON::JSON;

    std::optional<glm::vec3> pathVector (const Json* value) {
	while (value != nullptr && value->is_object ()) {
	    const auto inner = value->find ("value");
	    value = inner == value->end () ? nullptr : &*inner;
	}

	if (value == nullptr || !value->is_string ()) {
	    return std::nullopt;
	}

	std::istringstream stream (value->get<std::string> ());
	glm::vec3 result;

	if (!(stream >> result.x >> result.y >> result.z)) {
	    return std::nullopt;
	}

	return result;
    }
}

// WE 2.9: points without a position are dropped, mirrored points take the outgoing handle
std::shared_ptr<const PathData> parsePath (const Json& it) {
    const auto pathIt = it.find ("path");

    if (pathIt == it.end () || !pathIt->is_object ()) {
	return nullptr;
    }

    auto data = std::make_shared<PathData> ();
    const auto closed = pathIt->find ("closed");
    const auto points = pathIt->find ("points");

    data->closed = closed != pathIt->end () && closed->is_boolean () && closed->get<bool> ();

    if (points == pathIt->end () || !points->is_array ()) {
	return data;
    }

    for (const auto& entry : *points) {
	if (!entry.is_object ()) {
	    continue;
	}

	const auto field = [&entry] (const char* key) -> const Json* {
	    const auto found = entry.find (key);
	    return found == entry.end () ? nullptr : &*found;
	};
	const auto position = pathVector (field ("position"));

	if (!position.has_value ()) {
	    continue;
	}

	PathPoint point { .position = *position };
	const Json* outgoing = field ("outgoing");

	point.incoming = pathVector (field ("incoming")).value_or (glm::vec3 (0.0f));
	point.outgoing = pathVector (outgoing).value_or (glm::vec3 (0.0f));

	if (const Json* mode = field ("mode"); mode != nullptr && mode->is_number_integer ()) {
	    const int value = mode->get<int> ();
	    point.mode = value >= 0 && value <= 3 ? value : point.mode;
	}

	if (const Json* id = field ("id"); id != nullptr && id->is_number_unsigned ()) {
	    point.id = id->get<uint64_t> ();
	}

	if (point.mode == 1) {
	    if ((outgoing == nullptr || !outgoing->is_object ())
		&& glm::dot (point.outgoing, point.outgoing) <= 1.1920929e-7f) {
		point.outgoing = -point.incoming;
	    }

	    point.incoming = -point.outgoing;
	}

	data->points.push_back (point);
    }

    return data;
}

// WE 2.9 gives each of them a property of the object named after the point's id ("point3outgoing")
std::vector<PathValue> parsePathValues (const Json& it, const Properties& properties) {
    const auto data = parsePath (it);
    std::vector<PathValue> values;

    if (data == nullptr || data->points.empty ()) {
	return values;
    }

    const Json& points = *it.find ("path")->find ("points");
    size_t index = 0;

    for (const auto& entry : points) {
	const auto place = entry.is_object () ? entry.find ("position") : entry.end ();

	if (!entry.is_object () || place == entry.end () || !pathVector (&*place).has_value ()) {
	    continue;
	}

	const PathPoint& point = data->points[index];
	const auto add = [&] (const char* key, glm::vec3 PathPoint::* part) {
	    std::string name = "point" + std::to_string (point.id) + key;
	    // a layer made by a script may carry the property itself, it wins (live WE 2.9.74)
	    auto value = it.contains (name) ? it.user (name, properties, point.*part)
					    : entry.user (key, properties, point.*part);

	    values.push_back ({ .point = index, .part = part, .key = std::move (name), .value = std::move (value) });
	};

	add ("position", &PathPoint::position);

	if (point.mode == 1 || point.mode == 2) {
	    add ("outgoing", &PathPoint::outgoing);
	}

	if (point.mode == 2) {
	    add ("incoming", &PathPoint::incoming);
	}

	index++;
    }

    return values;
}
}
