#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Editor/GraphRoute.h"

using namespace WallpaperEngine::Editor;
using nlohmann::json;

namespace {
json state (const char* id, const char* name, const char* source) {
    return { { "id", id }, { "name", name }, { "source", source }, { "flags", 0 } };
}

json way (const json& sources, const char* destination, const json& target, double blend = 0.0, int flags = 0) {
    return { { "sources", sources },
	     { "destination", destination },
	     { "target", target },
	     { "blendduration", blend },
	     { "flags", flags } };
}

// idle (1) -request run-> start (2) -at its end-> run (3); jump (4) has no way on
json machine () {
    return { { "states",
	       { state ("1", "idle", "10"), state ("2", "start", "11"), state ("3", "run", "12"),
		 state ("4", "jump", "13") } },
	     { "targets", { { { "id", "20" }, { "entrystate", "1" } }, { { "id", "21" }, { "entrystate", "3" } } } },
	     { "transitions", { way ({ "1" }, "2", "21"), way ({ "2" }, "3", nullptr) } } };
}
}

TEST_CASE ("A request's route follows its transition and then the ends of the states", "[graphroute]") {
    const auto route = graphRoute (machine (), "1", "21");

    CHECK (route.names == std::vector<std::string> { "idle", "start", "run" });
    CHECK (route.steps == std::set<std::pair<size_t, std::string>> { { 0, "1" }, { 1, "2" } });
    CHECK_FALSE (route.pending);
    CHECK_FALSE (route.branched);
    CHECK (graphRouteText (machine (), "1", "21") == "idle -> start -> run");
}

TEST_CASE ("A route without a way on stays pending", "[graphroute]") {
    CHECK (graphRoute (machine (), "4", "21").pending);
    CHECK (graphRouteText (machine (), "4", "21") == "jump  (request remains pending)");
    CHECK (graphRouteText (machine (), "9", "21").empty ());
    CHECK (graphRouteText (machine (), "1", "99").empty ());
}

TEST_CASE ("The target's own entry state is reached at once", "[graphroute]") {
    const auto route = graphRoute (machine (), "3", "21");

    CHECK (route.names == std::vector<std::string> { "run" });
    CHECK_FALSE (route.pending);
    CHECK_FALSE (route.requested);
}

TEST_CASE ("Several request transitions are alternatives", "[graphroute]") {
    json graph = machine ();

    graph["transitions"].push_back (way ({ "1" }, "3", "21"));

    const auto route = graphRoute (graph, "1", "21");

    CHECK (route.branched);
    CHECK_FALSE (route.pending);
    CHECK (graphRouteText (graph, "1", "21") == "Randomized alternatives may traverse 3 states.");
}

TEST_CASE ("A transition that consumes the request ends the route where it leads", "[graphroute]") {
    json graph = machine ();

    graph["transitions"] = { way ({ "1" }, "4", "21", 0.0, 0x1000) };

    const auto route = graphRoute (graph, "1", "21");

    CHECK (route.names == std::vector<std::string> { "idle", "jump" });
    CHECK_FALSE (route.pending);
}

TEST_CASE ("A blend into another clip waits for that state's end", "[graphroute]") {
    json graph = machine ();

    // start could be asked on to run, but its crossfade lets the request only go on at its end, which it lacks
    graph["transitions"] = { way ({ "1" }, "2", "21", 0.5), way ({ "2" }, "3", "21") };
    CHECK (graphRoute (graph, "1", "21").pending);

    graph["states"][1]["source"] = "10";
    CHECK_FALSE (graphRoute (graph, "1", "21").pending);
}

TEST_CASE ("States that lead into each other for ever do not end the search late", "[graphroute]") {
    json graph = machine ();

    graph["transitions"] = { way ({ "1" }, "2", nullptr), way ({ "2" }, "1", nullptr) };

    const auto route = graphRoute (graph, "1", "21");

    CHECK (route.pending);
    CHECK (route.states == std::set<std::string> { "1", "2" });
}

TEST_CASE ("Focus keeps what a state or a target uses", "[graphroute]") {
    CHECK (graphScopeOfState (machine (), "4").states == std::set<std::string> { "4" });
    CHECK (graphScopeOfState (machine (), "2").states == std::set<std::string> { "1", "2", "3" });
    CHECK (graphScopeOfTarget (machine (), "21").states == std::set<std::string> { "1", "2", "3" });
    CHECK (graphScopeOfTarget (machine (), "20").states == std::set<std::string> { "1" });
}

TEST_CASE ("The trace stops at the first state that comes again", "[graphroute]") {
    GraphTrace trace;

    trace.begin ("a");
    trace.enter ("b");
    trace.enter ("c");
    CHECK (trace.until ("c") == std::vector<std::string> { "a", "b", "c" });
    trace.enter ("b");
    trace.enter ("d");
    CHECK (trace.until ("b") == std::vector<std::string> { "a", "b", "c", "b" });
    CHECK (trace.until ("a") == std::vector<std::string> { "a" });
}

TEST_CASE ("The trace ends after ten changes", "[graphroute]") {
    GraphTrace trace;

    trace.begin ("0");

    for (int at = 1; at < 15; at++) {
	trace.enter (std::to_string (at));
    }

    CHECK (trace.until ("10").size () == 11);
    CHECK (trace.until ("14").size () == 12);
}
