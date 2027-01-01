#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <tuple>

#include "WallpaperEngine/Editor/PanelSchema.h"

using nlohmann::json;
namespace Schema = WallpaperEngine::Editor::PanelSchema;

namespace {
bool rowShown (const char* section, const char* name, const std::string& key, const json& given, Schema::Kind kind) {
    json values = Schema::defaultsOf (section, name);

    values.update (given);

    return std::ranges::any_of (Schema::rowsOf (section, name), [&] (const Schema::Row& row) {
	return row.key == key && row.kind == kind && Schema::shown (row, values);
    });
}
}

TEST_CASE ("every particle element has rows and a default for every row") {
    for (const char* section :
	 { "general", "renderer", "emitter", "initializer", "operator", "controlpoint", "children", "layer" }) {
	const auto names = Schema::namesOf (section);

	REQUIRE_FALSE (names.empty ());

	for (const std::string& name : names) {
	    CAPTURE (section, name);
	    CHECK_FALSE (Schema::rowsOf (section, name).empty ());

	    for (const Schema::Row& row : Schema::rowsOf (section, name)) {
		CAPTURE (row.key);

		if (row.kind != Schema::Kind::Group && row.key != "disabledinstanceoverrides") {
		    CHECK (Schema::defaultsOf (section, name).contains (row.key));
		}

		if (row.kind == Schema::Kind::Select) {
		    CHECK (row.options.size () > 1);
		}
	    }
	}
    }

    CHECK (Schema::rowsOf ("operator", "nothing").empty ());
    CHECK (Schema::defaultsOf ("operator", "nothing").empty ());
}

TEST_CASE ("particle elements have defaults of their own in a 2D scene") {
    const json& flat = Schema::defaultsOf ("operator", "controlpointattract", true);

    CHECK (flat["scale"] == 512);
    CHECK (flat["threshold"] == 512);
    CHECK (flat["deletethreshold"] == 15);
    CHECK (flat["flags"] == 2);
    CHECK (Schema::defaultsOf ("operator", "controlpointattract")["threshold"] == 5);
    CHECK (Schema::defaultsOf ("emitter", "boxrandom", true)["distancemax"] == "256 256 0");
    CHECK (Schema::defaultsOf ("emitter", "boxrandom", true)["rate"] == 10);
    CHECK (Schema::defaultsOf ("operator", "alphafade", true) == Schema::defaultsOf ("operator", "alphafade"));

    for (const char* section : { "emitter", "initializer", "operator" }) {
	for (const std::string& name : Schema::namesOf (section)) {
	    CAPTURE (section, name);
	    CHECK (Schema::defaultsOf (section, name, true).size () == Schema::defaultsOf (section, name).size ());
	}
    }
}

TEST_CASE ("particle rows are shown by the values they depend on") {
    using Schema::Kind;

    CHECK_FALSE (rowShown ("operator", "movementpath", "laps", json::object (), Kind::Number));
    CHECK (rowShown ("operator", "movementpath", "laps", json::object ({ { "travelmode", 2 } }), Kind::Number));
    CHECK_FALSE (
	rowShown ("operator", "movementpath", "speedmin", json::object ({ { "travelmode", 2 } }), Kind::Number)
    );
    CHECK (rowShown ("emitter", "layerpath", "exponent", json::object (), Kind::Number));
    CHECK_FALSE (
	rowShown ("emitter", "layerpath", "exponent", json::object ({ { "sequential", true } }), Kind::Number)
    );
    CHECK (rowShown ("emitter", "layerpath", "sequencecount", json::object ({ { "sequential", true } }), Kind::Number));
    CHECK_FALSE (rowShown ("emitter", "sphererandom", "minperiodicdelay", json::object (), Kind::Number));
    CHECK (rowShown ("emitter", "sphererandom", "minperiodicdelay", json::object ({ { "flags", 4 } }), Kind::Number));
    CHECK (rowShown ("operator", "remapvalue", "inputrangemin", json::object (), Kind::Number));
    CHECK_FALSE (rowShown ("operator", "remapvalue", "inputrangemin", json::object (), Kind::Vector));
    CHECK (
	rowShown ("operator", "remapvalue", "inputrangemin", json::object ({ { "input", "position" } }), Kind::Vector)
    );
    CHECK (rowShown (
	"operator", "remapvalue", "inputcontrolpoint0", json::object ({ { "input", "controlpoint" } }), Kind::Integer
    ));
    CHECK_FALSE (rowShown (
	"operator", "remapvalue", "inputcontrolpoint1", json::object ({ { "input", "controlpoint" } }), Kind::Integer
    ));
    CHECK_FALSE (rowShown ("renderer", "sprite", "axis", json::object (), Kind::Vector));
    CHECK (rowShown ("renderer", "sprite", "axis", json::object ({ { "orientation", "fixed" } }), Kind::Vector));
    CHECK (rowShown ("renderer", "sprite", "axis", json::object ({ { "orientation", "upright" } }), Kind::Vector));
    CHECK_FALSE (rowShown (
	"renderer", "sprite", "axis", json::object ({ { "orientation", "upright" }, { "flags", 1 } }), Kind::Vector
    ));
}

TEST_CASE ("layer panels follow the kind of layer and scene") {
    using Schema::Kind;

    const json spot = { { "light", "lspot" }, { "castvolumetrics", true } };

    CHECK (rowShown ("layer", "light", "outercone", spot, Kind::Slider));
    CHECK (rowShown ("layer", "light", "volumetricsexponent", spot, Kind::Slider));
    CHECK_FALSE (rowShown ("layer", "light", "distance", spot, Kind::Slider));
    CHECK_FALSE (rowShown (
	"layer", "light", "cascadedistance0", { { "light", "ldirectional" }, { "castshadow", false } }, Kind::Slider
    ));
    CHECK (rowShown (
	"layer", "light", "cascadedistance0", { { "light", "ldirectional" }, { "castshadow", true } }, Kind::Slider
    ));

    for (const auto& [mode, width, length, feather, ends] :
	 { std::tuple { 0, true, true, false, true }, std::tuple { 1, true, false, false, false },
	   std::tuple { 2, true, false, true, false }, std::tuple { 3, false, false, false, true } }) {
	const json values = { { "pathdeform", true }, { "pathdeformmode", mode }, { "text", mode == 3 } };

	CAPTURE (mode);
	CHECK (rowShown ("layer", "deform", "pathdeformwidth", values, Kind::Slider) == width);
	CHECK (rowShown ("layer", "deform", "pathdeformlength", values, Kind::Slider) == length);
	CHECK (rowShown ("layer", "deform", "pathdeformfeather", values, Kind::Slider) == feather);
	CHECK (rowShown ("layer", "deform", "pathdeformalignend", values, Kind::Bool) == ends);
	CHECK_FALSE (rowShown ("layer", "deform", "pathdeformorientation", values, Kind::Select));
    }

    for (const Schema::Row& row : Schema::rowsOf ("layer", "light")) {
	if (row.key == "radius") {
	    CHECK (row.high == 30.0);
	    CHECK (row.highFlat == 2048.0);
	}
    }
}

TEST_CASE ("sprite rows hide or lock by the orientation, the sort group by the scene") {
    using Schema::Kind;

    const auto lockedWith = [] (const std::string& key, int orientation) {
	json values = Schema::defaultsOf ("layer", "sprite");

	values["orientation"] = orientation;

	return std::ranges::any_of (Schema::rowsOf ("layer", "sprite"), [&] (const Schema::Row& row) {
	    return row.key == key && Schema::locked (row, values);
	});
    };

    for (const auto& [orientation, axis, rotation, centre] :
	 { std::tuple { 0, false, false, false }, std::tuple { 1, true, true, true },
	   std::tuple { 2, true, false, true } }) {
	const json values { { "orientation", orientation } };

	CAPTURE (orientation);
	CHECK (rowShown ("layer", "sprite", "axis", values, Kind::Vector) == axis);
	CHECK (rowShown ("layer", "sprite", "worldspace", values, Kind::Bool) == axis);
	CHECK (lockedWith ("rotation", orientation) == rotation);
	CHECK (lockedWith ("orienttowardsscreencenter", orientation) == centre);
    }

    CHECK_FALSE (rowShown ("layer", "sprite", "brightness", json::object (), Kind::Slider));
    CHECK (rowShown ("layer", "sprite", "brightness", json { { "hdr", true } }, Kind::Slider));
    CHECK_FALSE (rowShown ("layer", "sort", "sortorder", json::object (), Kind::IntegerSlider));
    CHECK (rowShown ("layer", "sort", "sortorder", json { { "sorted", true } }, Kind::IntegerSlider));
    CHECK (Schema::rowsOf ("layer", "sort").front ().step == 100.0);
}
