#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <zlib.h>

#include "WallpaperEngine/Editor/AnimationGraphWriter.h"

using namespace WallpaperEngine::Editor;

namespace {
uint32_t u32At (const std::vector<uint8_t>& data, size_t offset) {
    uint32_t value = 0;
    std::memcpy (&value, data.data () + offset, sizeof (value));
    return value;
}

size_t find (const std::vector<uint8_t>& data, const std::string& text) {
    const auto found = std::search (data.begin (), data.end (), text.begin (), text.end (), [] (uint8_t byte, char c) {
	return byte == static_cast<uint8_t> (c);
    });
    return found == data.end () ? std::string::npos : static_cast<size_t> (found - data.begin ());
}

const std::vector<GraphClip> twoClips { { 1, 24.0f, 24 }, { 2, 24.0f, 48 } };

const std::string machineA = R"({"id": "100", "name": "main", "defaulttarget": "300",
    "states": [{"id": "101", "name": "A", "source": "1", "playbackrate": 1, "flags": 0, "minimumadditionalrepetitions": 0,
		"maximumadditionalrepetitions": 0, "entryevents": [], "exitevents": []},
	       {"id": "102", "name": "B", "source": "2", "playbackrate": 1, "flags": 0, "minimumadditionalrepetitions": 0,
		"maximumadditionalrepetitions": 0, "entryevents": [], "exitevents": []}],
    "transitions": [{"id": "205", "sources": ["101"], "target": null, "destination": "102", "blendduration": 0.3, "weight": 1, "flags": 0},
		    {"id": "203", "sources": ["101", "102"], "target": "300", "destination": "102", "blendduration": 0.3, "weight": 1, "flags": 0}],
    "targets": [{"id": "300", "name": "t", "entrystate": "101"}]})";
}

TEST_CASE ("The animation graph writer drops what the compiler refuses and keeps the rest", "[editor]") {
    // the second machine has two exit timing bits, the first blend two samples at one threshold
    const std::string editor = R"({"animationstatemachines": [)" + machineA + R"(,
	{"id": "110", "name": "bad", "defaulttarget": "310",
	 "states": [{"id": "111", "name": "X", "source": "1", "playbackrate": 1, "flags": 0, "minimumadditionalrepetitions": 0,
		"maximumadditionalrepetitions": 0, "entryevents": [], "exitevents": []}],
	 "transitions": [{"id": "211", "sources": ["111"], "target": "310", "destination": "111", "blendduration": 0, "weight": 1, "flags": 3}],
	 "targets": [{"id": "310", "name": "u", "entrystate": "111"}]}],
      "blendanimationparameters": [{"id": "500", "name": "speed", "default": 0.5, "minimum": 0, "maximum": 1}],
      "blendanimations": [
	{"id": "600", "name": "walk", "type": 0, "parameters": ["500"], "samples": [{"animation": "1", "threshold": 0}, {"animation": "2", "threshold": 0}]},
	{"id": "601", "name": "run", "type": 0, "parameters": ["500"], "samples": [{"animation": "2", "threshold": 1}, {"animation": "1", "threshold": 0}]}]})";

    const auto out = writeAnimationGraph (editor, twoClips);

    CHECK (u32At (out, 0) == 1);
    CHECK (find (out, "main") != std::string::npos);
    CHECK (find (out, "bad") == std::string::npos);
    CHECK (find (out, "walk") == std::string::npos);

    const size_t run = find (out, "run");
    REQUIRE (run != std::string::npos);
    const size_t header = run + 4;
    CHECK (u32At (out, header) == 0);
    CHECK (u32At (out, header + 12) == 2);
    CHECK (u32At (out, header + 16) == 1);
    CHECK (u32At (out, header + 28) == 0);
    CHECK (u32At (out, header + 40) == 1);
}

TEST_CASE ("A transition with several sources is written once per state, in (target, id) order", "[editor]") {
    const auto out = writeAnimationGraph (R"({"animationstatemachines": [)" + machineA + "]}", twoClips);

    // machine: id 8, "main\0", default target 4, target count 4, state count 4, transition count 2 bytes
    const size_t counts = 8 + 5 + 4;
    REQUIRE (out.size () > counts + 10);
    CHECK (u32At (out, 4 + counts) == 1);
    CHECK (u32At (out, 4 + counts + 4) == 2);
    CHECK ((out[4 + counts + 8] | (out[4 + counts + 9] << 8)) == 3);

    const size_t first = find (out, std::string ("\xcb\x00\x00\x00\x00\x00\x00\x00", 8));
    const size_t second = find (out, std::string ("\xcd\x00\x00\x00\x00\x00\x00\x00", 8));
    REQUIRE (first != std::string::npos);
    REQUIRE (second != std::string::npos);
    CHECK (first < second);
    CHECK (u32At (out, second + 8) == 0xFFFFFFFF);
}

TEST_CASE ("A 2D blend's triangles and outline are the compiler's", "[editor]") {
    // a square with its middle, sorted by x then y: (0 0) (0 1) (.5 .5) (1 0) (1 1)
    const auto shape = triangulateBlend ({ { 0.0, 0.0 }, { 0.0, 1.0 }, { 0.5, 0.5 }, { 1.0, 0.0 }, { 1.0, 1.0 } }, 2);

    REQUIRE (shape.has_value ());
    REQUIRE (shape->triangles.size () == 4);

    for (const auto& triangle : shape->triangles) {
	CHECK (std::ranges::find (triangle, 2u) != triangle.end ());
	CHECK (triangle[0] < triangle[1]);
	CHECK (triangle[0] < triangle[2]);
    }

    CHECK (shape->outline == std::vector<std::array<uint32_t, 2>> { { 0, 3 }, { 3, 4 }, { 4, 1 }, { 1, 0 } });

    const auto split = triangulateBlend ({ { 0.0, 0.0 }, { 0.0, 1.0 }, { 0.5, 0.0 }, { 1.0, 0.0 } }, 0);
    REQUIRE (split.has_value ());
    CHECK (split->outline == std::vector<std::array<uint32_t, 2>> { { 0, 2 }, { 2, 3 }, { 3, 1 }, { 1, 0 } });

    CHECK_FALSE (triangulateBlend ({ { 0.0, 0.0 }, { 0.5, 0.5 }, { 1.0, 1.0 } }, 0).has_value ());
}

TEST_CASE ("State, transition and event fields are written like the compiler's", "[editor]") {
    struct Golden {
	const char* editor;
	size_t size;
	uint32_t crc;
    };

    // the bytes behind the clips in the real compiler's .mdl (cases settings, many_sources, blend_state and blend_grid
    // of tools/wecompare/probes/graph_compile.py)
    const std::vector<Golden> cases {
	{ R"({"animationstatemachines":[{"id":"100","name":"main","defaulttarget":"301","states":[{"id":"101","name":"A","source":"1","playbackrate":2.5,"minimumadditionalrepetitions":3,"maximumadditionalrepetitions":7,"flags":0,"entryevents":[],"exitevents":[]},{"id":"102","name":"B","source":"2","playbackrate":1.25,"minimumadditionalrepetitions":0,"maximumadditionalrepetitions":0,"flags":1,"entryevents":[],"exitevents":[]}],"transitions":[{"id":"201","sources":["101"],"target":"301","destination":"102","blendduration":0.75,"weight":0.5,"flags":272,"exitoffset":0.4,"exitmarker":"","destinationoffset":0.6},{"id":"202","sources":["102"],"target":"300","destination":"101","blendduration":0.3,"weight":1,"flags":4640,"exitoffset":0,"exitmarker":"m","destinationoffset":0.25},{"id":"203","sources":["102"],"target":null,"destination":"101","blendduration":0.3,"weight":2,"flags":1088,"exitoffset":0,"exitmarker":"","destinationoffset":0}],"targets":[{"id":"300","name":"idle","entrystate":"101"},{"id":"301","name":"go","entrystate":"102"}]}]})",
	  259, 0x468E73EA },
	{ R"({"animationstatemachines":[{"id":"100","name":"main","defaulttarget":"300","states":[{"id":"101","name":"A","source":"1","playbackrate":1,"minimumadditionalrepetitions":0,"maximumadditionalrepetitions":0,"flags":0,"entryevents":[{"name":"hi"}],"exitevents":[{"name":"bye"},{"name":"b2"}]},{"id":"102","name":"B","source":"2","playbackrate":1,"minimumadditionalrepetitions":0,"maximumadditionalrepetitions":0,"flags":0,"entryevents":[],"exitevents":[]},{"id":"103","name":"C","source":"1","playbackrate":1,"minimumadditionalrepetitions":0,"maximumadditionalrepetitions":0,"flags":0,"entryevents":[],"exitevents":[{"name":"c"}]}],"transitions":[{"id":"201","sources":["101","103"],"target":"300","destination":"102","blendduration":0.3,"weight":1,"flags":0,"exitoffset":0,"exitmarker":"","destinationoffset":0},{"id":"202","sources":["102"],"target":null,"destination":"103","blendduration":0.3,"weight":1,"flags":0,"exitoffset":0,"exitmarker":"","destinationoffset":0},{"id":"203","sources":["103","101"],"target":"300","destination":"101","blendduration":0.3,"weight":1,"flags":0,"exitoffset":0,"exitmarker":"","destinationoffset":0}],"targets":[{"id":"300","name":"only","entrystate":"101"}]}]})", 624,
	  0x8A2AE379 },
	{ R"({"blendanimationparameters":[{"id":"500","name":"speed","default":0.5,"minimum":0,"maximum":1}],"blendanimations":[{"id":"600","name":"walk","type":0,"parameters":["500"],"samples":[{"animation":"1","threshold":0},{"animation":"2","threshold":1}]}],"animationstatemachines":[{"id":"100","name":"main","defaulttarget":"300","states":[{"id":"101","name":"A","source":"600","playbackrate":1,"minimumadditionalrepetitions":0,"maximumadditionalrepetitions":0,"flags":2,"entryevents":[],"exitevents":[]},{"id":"102","name":"B","source":"2","playbackrate":1,"minimumadditionalrepetitions":0,"maximumadditionalrepetitions":0,"flags":0,"entryevents":[],"exitevents":[]}],"transitions":[{"id":"201","sources":["101"],"target":"301","destination":"102","blendduration":0.3,"weight":1,"flags":0,"exitoffset":0,"exitmarker":"","destinationoffset":0}],"targets":[{"id":"300","name":"idle","entrystate":"101"},{"id":"301","name":"go","entrystate":"102"}]}]})", 275,
	  0x20A0610F },
	{ R"({"blendanimationparameters":[{"id":"500","name":"x","default":0.3,"minimum":0,"maximum":2},{"id":"501","name":"y","default":0.6,"minimum":-1,"maximum":1}],"blendanimations":[{"id":"601","name":"grid","type":1,"parameters":["500","501"],"samples":[{"animation":"1","x":0.0,"y":-1.0},{"animation":"2","x":0.0,"y":-0.5},{"animation":"1","x":0.0,"y":0.0},{"animation":"2","x":0.0,"y":0.5},{"animation":"1","x":0.0,"y":1.0},{"animation":"2","x":0.5,"y":-1.0},{"animation":"1","x":0.5,"y":-0.5},{"animation":"2","x":0.5,"y":0.0},{"animation":"1","x":0.5,"y":0.5},{"animation":"2","x":0.5,"y":1.0},{"animation":"1","x":1.0,"y":-1.0},{"animation":"2","x":1.0,"y":-0.5},{"animation":"1","x":1.0,"y":0.0},{"animation":"2","x":1.0,"y":0.5},{"animation":"1","x":1.0,"y":1.0},{"animation":"2","x":1.5,"y":-1.0},{"animation":"1","x":1.5,"y":-0.5},{"animation":"2","x":1.5,"y":0.0},{"animation":"1","x":1.5,"y":0.5},{"animation":"2","x":1.5,"y":1.0},{"animation":"1","x":2.0,"y":-1.0},{"animation":"2","x":2.0,"y":-0.5},{"animation":"1","x":2.0,"y":0.0},{"animation":"2","x":2.0,"y":0.5},{"animation":"1","x":2.0,"y":1.0}]}],"animationstatemachines":[]})",
	  909, 0xC4D79777 },
    };

    for (const Golden& one : cases) {
	const auto out = writeAnimationGraph (one.editor, twoClips);

	CAPTURE (one.editor);
	CHECK (out.size () == one.size);
	CHECK (crc32 (0, out.data (), static_cast<uInt> (out.size ())) == one.crc);
    }
}

TEST_CASE ("A state machine with settings the compiler refuses is left out", "[editor]") {
    using nlohmann::json;

    struct Refused {
	const char* path;
	json value;
    };

    const std::vector<Refused> cases {
	{ "/targets", json::array () },
	{ "/states", json::array () },
	{ "/defaulttarget", "999" },
	{ "/targets/0/entrystate", "999" },
	{ "/states/0/source", "9" },
	{ "/states/0/flags", 4 },
	{ "/states/0/playbackrate", 0 },
	{ "/states/0/minimumadditionalrepetitions", 2 },
	{ "/states/0/transitions", json::array () },
	{ "/transitions/0/sources", json::array () },
	{ "/transitions/0/sources", { "101", "102" } },
	{ "/transitions/1/sources", { "999" } },
	{ "/transitions/1/sources", { "101", "101" } },
	{ "/transitions/1/target", "999" },
	{ "/transitions/1/destination", "999" },
	{ "/transitions/1/blendduration", -0.1 },
	{ "/transitions/1/weight", 0 },
	{ "/transitions/1/flags", 0x3 },
	{ "/transitions/1/flags", 0x60 },
	{ "/transitions/1/flags", 0x300 },
	{ "/transitions/1/flags", 0x2000 },
	{ "/transitions/1/flags", 8 },
	{ "/transitions/0/flags", 1 },
	{ "/name", " \t" },
	{ "/id", 0 },
	{ "/states/1/name", "A" },
	{ "/states/1/id", "101" },
	{ "/states/0/playbackrate", nullptr },
	{ "/states/0/entryevents", nullptr },
	{ "/transitions", nullptr },
	{ "/transitions/1/id", "205" },
	{ "/transitions/1/exitmarker", true },
    };

    json editor = { { "animationstatemachines", { json::parse (machineA) } } };

    REQUIRE (u32At (writeAnimationGraph (editor.dump (), twoClips), 0) == 1);

    for (const Refused& one : cases) {
	json changed = editor;

	changed["animationstatemachines"][0][json::json_pointer (one.path)] = one.value;
	CAPTURE (one.path, one.value.dump ());
	CHECK (u32At (writeAnimationGraph (changed.dump (), twoClips), 0) == 0);
    }
}

TEST_CASE ("A transition may only leave at a marker or a time its source has", "[editor]") {
    using nlohmann::json;

    const std::vector<GraphClip> clips { { 1,
					   24.0f,
					   24,
					   { { 0.25f, R"({"name":"step","type":1})" },
					     { 0.5f, R"({"name":"own","type":1})" },
					     { 0.5f, R"({"name":"script"})" },
					     { 1.5f, R"({"name":"late","type":1})" } } },
					 { 2, 24.0f, 48, { { 0.5f, R"({"name":"step","type":1})" } } } };
    json editor = { { "animationstatemachines", { json::parse (machineA) } } };
    json& transition = editor["animationstatemachines"][0]["transitions"][1];

    transition["sources"] = { "101" };

    const auto kept = [&] (uint32_t timing, const std::string& marker, float offset) {
	transition["flags"] = timing;
	transition["exitmarker"] = marker;
	transition["exitoffset"] = offset;
	return u32At (writeAnimationGraph (editor.dump (), clips), 0) == 1;
    };

    CHECK (kept (4, "", 0.0f));
    CHECK (kept (8, "own", 0.0f));
    CHECK_FALSE (kept (8, " own ", 0.0f));
    CHECK_FALSE (kept (8, "script", 0.0f));
    CHECK_FALSE (kept (8, "late", 0.0f));
    CHECK (kept (16, "", 1.0f));
    CHECK_FALSE (kept (16, "", 1.01f));

    transition["sources"] = { "102" };
    CHECK_FALSE (kept (8, "own", 0.0f));
    CHECK (kept (16, "", 2.0f));

    // a blend has the length and the markers of the clip its first sample names
    editor["blendanimationparameters"]
	= { { { "id", "500" }, { "name", "p" }, { "default", 0 }, { "minimum", 0 }, { "maximum", 1 } } };
    editor["blendanimations"]
	= { { { "id", "600" },
	      { "name", "walk" },
	      { "type", 0 },
	      { "parameters", { "500" } },
	      { "samples",
		{ { { "animation", "2" }, { "threshold", 1 } }, { { "animation", "1" }, { "threshold", 0 } } } } } };
    editor["animationstatemachines"][0]["states"][1]["source"] = "600";
    editor["animationstatemachines"][0]["states"][1]["flags"] = 2;
    CHECK_FALSE (kept (8, "own", 0.0f));
    CHECK (kept (16, "", 2.0f));
}

TEST_CASE ("Names are trimmed and entries that share a name or an id are all dropped", "[editor]") {
    using nlohmann::json;

    json first = json::parse (machineA);
    json second = first;

    first["name"] = " main ";
    second["id"] = "900";
    second["name"] = "other";

    const auto count = [&] (NameStyle style) {
	const json editor = { { "animationstatemachines", { first, second } } };
	return u32At (writeAnimationGraph (editor.dump (), twoClips, style), 0);
    };
    const json editor = { { "animationstatemachines", { first } } };

    CHECK (find (writeAnimationGraph (editor.dump (), twoClips), " main ") == std::string::npos);
    CHECK (find (writeAnimationGraph (editor.dump (), twoClips, NameStyle::AsWritten), " main ") != std::string::npos);
    CHECK (count (NameStyle::Trimmed) == 2);
    second["name"] = "main";
    CHECK (count (NameStyle::Trimmed) == 0);
    CHECK (count (NameStyle::AsWritten) == 2);
}

// compared with resourcecompiler64 2.9.74
TEST_CASE ("A state machine with more events than its states can count is left out", "[editor]") {
    const auto written = [] (int states) {
	nlohmann::json editor = nlohmann::json::parse (R"({"animationstatemachines": [)" + machineA + "]}");
	nlohmann::json& machine = editor["animationstatemachines"][0];
	nlohmann::json state = machine["states"][0], events = nlohmann::json::array ();

	for (int k = 0; k < 255; k++) {
	    events.push_back ({ { "name", "e" + std::to_string (k) } });
	}

	state["entryevents"] = state["exitevents"] = events;

	for (int k = 0; k < states; k++) {
	    state["id"] = 1000 + k;
	    state["name"] = "S" + std::to_string (k);
	    machine["states"].push_back (state);
	}

	return u32At (writeAnimationGraph (editor.dump (), twoClips), 0);
    };

    CHECK (written (128) == 1);
    CHECK (written (129) == 0);
}
