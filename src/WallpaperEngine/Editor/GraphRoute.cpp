#include "GraphRoute.h"

#include "AssetJson.h"

#include <algorithm>
#include <deque>
#include <tuple>

using nlohmann::json;

namespace WallpaperEngine::Editor {
namespace {
    constexpr int CONSUMES_REQUEST = 0x1000;
    constexpr int STATE_BLENDS = 2;

    std::string idOf (const json& object, const char* key) {
	const auto found = object.find (key);

	if (found == object.end () || found->is_null ()) {
	    return {};
	}

	return found->is_string () ? found->get<std::string> () : found->dump ();
    }

    const json* entryOf (const json& machine, const char* list, const std::string& id) {
	if (id.empty ()) {
	    return nullptr;
	}

	for (const json& entry : listField (machine, list)) {
	    if (entry.is_object () && idOf (entry, "id") == id) {
		return &entry;
	    }
	}

	return nullptr;
    }

    std::vector<std::string> sourcesOf (const json& transition) {
	std::vector<std::string> sources;

	for (const json& source : listField (transition, "sources")) {
	    sources.push_back (source.is_string () ? source.get<std::string> () : source.dump ());
	}

	return sources;
    }

    struct Way {
	size_t transition = 0;
	std::string destination;
	int flags = 0;
	double blend = 0.0;
    };

    struct Ways {
	std::map<std::pair<std::string, std::string>, std::vector<Way>> requests;
	std::map<std::string, std::vector<Way>> completions;
    };

    Ways waysOf (const json& machine) {
	Ways ways;

	const json& transitions = listField (machine, "transitions");

	for (size_t at = 0; at < transitions.size (); at++) {
	    const json& entry = transitions[at];

	    const Way way { at, idOf (entry, "destination"), intField (entry, "flags"),
			    numberField (entry, "blendduration", 0.0) };

	    for (const std::string& from : sourcesOf (entry)) {
		if (entry.contains ("target") && entry["target"].is_null ()) {
		    ways.completions[from].push_back (way);
		} else {
		    ways.requests[{ from, idOf (entry, "target") }].push_back (way);
		}
	    }
	}

	return ways;
    }

    struct Step {
	std::string state;
	bool waits = false;
	bool initial = false;
	bool consumed = false;
    };

    class Search {
    public:
	Search (const json& machine, std::string target) :
	    m_machine (machine), m_ways (waysOf (machine)), m_target (std::move (target)),
	    m_entry (graphEntryState (machine, m_target)) { }

	GraphRoute run (const std::string& state) {
	    m_open.push_back ({ state, false, true, false });

	    while (!m_open.empty ()) {
		const Step step = m_open.front ();

		m_open.pop_front ();
		visit (step);
	    }

	    m_route.pending = m_route.pending || !m_arrived;

	    return std::move (m_route);
	}

    private:
	void visit (const Step& step) {
	    const json* state = entryOf (m_machine, "states", step.state);

	    if (state == nullptr) {
		m_route.pending = true;

		return;
	    }

	    if (m_route.states.insert (step.state).second) {
		const std::string text = stringField (*state, "name");

		m_route.names.push_back (text.empty () ? step.state : text);
	    }

	    if (step.consumed) {
		m_arrived = true;

		return;
	    }

	    static const std::vector<Way> none;
	    const auto asked = m_ways.requests.find ({ step.state, m_target });
	    const auto& requests = !step.waits && asked != m_ways.requests.end () ? asked->second : none;

	    if (step.state == m_entry && !(step.initial && !requests.empty ())) {
		m_arrived = true;

		return;
	    }

	    if (!m_seen.insert ({ step.state, step.waits, step.initial }).second) {
		m_route.pending = true;

		return;
	    }

	    if (requests.empty ()) {
		complete (step.state, true);

		return;
	    }

	    m_route.branched = m_route.branched || requests.size () > 1;
	    m_route.requested = true;

	    for (const Way& way : requests) {
		request (*state, step.state, way);
	    }
	}

	void request (const json& state, const std::string& id, const Way& way) {
	    m_route.steps.insert ({ way.transition, id });

	    if ((way.flags & CONSUMES_REQUEST) != 0) {
		m_open.push_back ({ way.destination, false, false, true });

		return;
	    }

	    if (way.destination == id) {
		complete (id, false);

		return;
	    }

	    const json* next = entryOf (m_machine, "states", way.destination);

	    if (next == nullptr) {
		m_route.pending = true;

		return;
	    }

	    const std::string source = idOf (state, "source");
	    const bool same = !source.empty () && idOf (*next, "source") == source
		&& (intField (*next, "flags") & STATE_BLENDS) == (intField (state, "flags") & STATE_BLENDS);

	    m_open.push_back ({ way.destination, way.blend > 0.0 && !same, false, false });
	}

	void complete (const std::string& id, const bool known) {
	    const auto found = m_ways.completions.find (id);

	    if (found == m_ways.completions.end ()) {
		m_route.pending = true;

		return;
	    }

	    m_route.branched = m_route.branched || found->second.size () > 1;

	    for (const Way& way : found->second) {
		m_route.steps.insert ({ way.transition, id });

		if (known && entryOf (m_machine, "states", way.destination) == nullptr) {
		    m_route.pending = true;
		} else {
		    m_open.push_back ({ way.destination, false, false, false });
		}
	    }
	}

	const json& m_machine;
	Ways m_ways;
	std::string m_target;
	std::string m_entry;
	std::deque<Step> m_open;
	std::set<std::tuple<std::string, bool, bool>> m_seen;
	bool m_arrived = false;
	GraphRoute m_route;
    };
}

std::string graphEntryState (const json& machine, const std::string& target) {
    const json* entry = entryOf (machine, "targets", target);

    return entry != nullptr ? idOf (*entry, "entrystate") : std::string ();
}

GraphRoute graphRoute (const json& machine, const std::string& state, const std::string& target) {
    if (entryOf (machine, "targets", target) == nullptr || entryOf (machine, "states", state) == nullptr) {
	GraphRoute none;

	none.pending = true;

	return none;
    }

    return Search (machine, target).run (state);
}

namespace {
    std::vector<std::string> idsOf (const json& machine, const char* list) {
	std::vector<std::string> ids;

	for (const json& entry : listField (machine, list)) {
	    if (entry.is_object ()) {
		ids.push_back (idOf (entry, "id"));
	    }
	}

	return ids;
    }

    void widen (GraphScope& scope, const GraphRoute& route) {
	scope.states.insert (route.states.begin (), route.states.end ());
	scope.steps.insert (route.steps.begin (), route.steps.end ());
    }
}

GraphScope graphScopeOfState (const json& machine, const std::string& state) {
    GraphScope scope { { state }, {} };

    const json& transitions = listField (machine, "transitions");

    for (size_t at = 0; at < transitions.size (); at++) {
	const std::vector<std::string> sources = sourcesOf (transitions[at]);
	const std::string destination = idOf (transitions[at], "destination");

	if (!sources.empty () && (destination == state || std::ranges::find (sources, state) != sources.end ())) {
	    scope.states.insert (destination);

	    for (const std::string& source : sources) {
		scope.states.insert (source);
		scope.steps.insert ({ at, source });
	    }
	}
    }

    for (const std::string& target : idsOf (machine, "targets")) {
	widen (scope, graphRoute (machine, state, target));

	for (const std::string& from : idsOf (machine, "states")) {
	    if (const GraphRoute route = graphRoute (machine, from, target); route.states.contains (state)) {
		widen (scope, route);
	    }
	}
    }

    return scope;
}

GraphScope graphScopeOfTarget (const json& machine, const std::string& target) {
    GraphScope scope;

    if (const std::string entry = graphEntryState (machine, target); !entry.empty ()) {
	scope.states.insert (entry);
    }

    for (const std::string& from : idsOf (machine, "states")) {
	if (const GraphRoute route = graphRoute (machine, from, target); route.requested) {
	    widen (scope, route);
	}
    }

    return scope;
}

void GraphTrace::begin (const std::string& state) {
    *this = {};

    if (!state.empty ()) {
	m_states.push_back (state);
	m_seen.insert (state);
    }
}

void GraphTrace::enter (const std::string& state) {
    if (m_complete) {
	return;
    }

    if (!m_states.empty ()) {
	m_changes++;
    }

    m_states.push_back (state);
    m_complete = !m_seen.insert (state).second || m_changes >= 10;
}

std::vector<std::string> GraphTrace::until (const std::string& state) const {
    const auto last = std::find (m_states.rbegin (), m_states.rend (), state);
    std::vector<std::string> out (m_states.begin (), last == m_states.rend () ? m_states.end () : last.base ());

    if (last == m_states.rend () && !state.empty ()) {
	out.push_back (state);
    }

    return out;
}

std::string graphRouteText (const json& machine, const std::string& state, const std::string& target) {
    const GraphRoute route = graphRoute (machine, state, target);

    if (route.names.empty ()) {
	return {};
    }

    std::string text;

    if (route.branched) {
	text = "Randomized alternatives may traverse " + std::to_string (route.states.size ()) + " states.";
    } else {
	for (const std::string& name : route.names) {
	    text += (text.empty () ? "" : " -> ") + name;
	}
    }

    return route.pending ? text + "  (request remains pending)" : text;
}
}
