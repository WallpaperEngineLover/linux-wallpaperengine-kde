#pragma once

#include <set>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace WallpaperEngine::Editor {
// Which states a request for a target can lead through from a state, without the time they take (the route inspector of
// WE 2.9's Model Editor)
struct GraphRoute {
    std::set<std::string> states;
    // position in the machine's `transitions`, id of the state it is taken from
    std::set<std::pair<size_t, std::string>> steps;
    std::vector<std::string> names;
    bool branched = false;
    bool pending = false;
    bool requested = false;
};

GraphRoute graphRoute (const nlohmann::json& machine, const std::string& state, const std::string& target);

// "idle -> walk -> run", what the inspector says about a route; empty when the state or the target is missing
std::string graphRouteText (const nlohmann::json& machine, const std::string& state, const std::string& target);

// the entry state of a target, empty without one
std::string graphEntryState (const nlohmann::json& machine, const std::string& target);

struct GraphScope {
    std::set<std::string> states;
    std::set<std::pair<size_t, std::string>> steps;
};

// what stays bright while a state (its neighbours and every route through it) or a target (every route a request for it
// takes) is focused
GraphScope graphScopeOfState (const nlohmann::json& machine, const std::string& state);
GraphScope graphScopeOfTarget (const nlohmann::json& machine, const std::string& target);

// The states a previewed machine went through since the last request: it stops at the first one that comes again, or
// after ten changes
class GraphTrace {
public:
    void begin (const std::string& state);
    void enter (const std::string& state);
    [[nodiscard]] std::vector<std::string> until (const std::string& state) const;

private:
    std::vector<std::string> m_states;
    std::set<std::string> m_seen;
    int m_changes = 0;
    bool m_complete = false;
};
}
