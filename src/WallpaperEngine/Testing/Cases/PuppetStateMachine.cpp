#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "WallpaperEngine/Render/Objects/PuppetRig.h"
#include "WallpaperEngine/Render/Objects/PuppetStateMachine.h"

using namespace WallpaperEngine::Render::Objects;
using Catch::Approx;

namespace {
PuppetAnimationClip clip (uint64_t id, uint32_t frames, std::vector<PuppetClipEvent> events = {}) {
    PuppetAnimationClip result;
    result.id = id;
    result.fps = 10.0f;
    result.frameCount = frames;

    for (auto& [time, payload] : events) {
	result.addEvent (time, std::move (payload));
    }

    return result;
}

PuppetStateMachine::State state (const std::string& name, int32_t source, uint16_t first, uint16_t count) {
    PuppetStateMachine::State result;
    result.id = 100 + static_cast<uint64_t> (source);
    result.name = name;
    result.source = source;
    result.firstTransition = first;
    result.transitionCount = count;
    return result;
}

PuppetStateMachine::Transition transition (int32_t target, uint32_t destination, float blend, uint32_t flags = 0) {
    PuppetStateMachine::Transition result;
    result.target = target;
    result.destination = destination;
    result.blendDuration = blend;
    result.flags = flags;
    return result;
}

struct Fixture {
    PuppetAnimationGraph graph;
    std::vector<PuppetAnimationClip> clips { clip (1, 10), clip (2, 10) };

    PuppetStateMachine& machine () {
	if (graph.machines.empty ()) {
	    graph.machines.emplace_back ();
	    graph.machines[0].id = 1;
	    graph.machines[0].name = "main";
	}
	return graph.machines[0];
    }

    void target (const std::string& name, int32_t entry) {
	machine ().targets.push_back ({ .id = 300 + machine ().targets.size (), .name = name, .entryState = entry });
    }

    PuppetMachineLayer layer (uint32_t start = 0) {
	REQUIRE (graph.valid (clips.size ()));
	graph.normalize ();
	return { graph, clips, 0, start, 1 };
    }

    PuppetMachineLayer::Frame step (PuppetMachineLayer& layer, float dt, std::vector<std::string>* fired = nullptr) {
	std::vector<std::string> events;
	uint32_t flags = 0;
	auto frame = layer.update (graph, clips, dt, flags, fired != nullptr ? *fired : events);
	return frame;
    }
};

PuppetGraphPlayer blendPlayer (int32_t blend) {
    PuppetGraphPlayer player;
    player.clip = 0;
    player.blend = blend;
    return player;
}
}

TEST_CASE ("A 1D blend weighs the two samples around the value, the heavier one first, a NaN value gives the second") {
    PuppetAnimationGraph graph;
    graph.parameters.push_back ({ .id = 5, .name = "speed", .defaultValue = 0.0f, .minimum = 0.0f, .maximum = 2.0f });
    PuppetBlendAnimation blend;
    blend.parameterX = 0;
    blend.samples = { { .clip = 0, .x = 0.0f }, { .clip = 1, .x = 1.0f }, { .clip = 0, .x = 2.0f } };
    graph.blendAnimations.push_back (blend);
    REQUIRE (graph.valid (2));
    graph.normalize ();

    PuppetBlendValues values;
    values.values.assign (1, std::numeric_limits<float>::quiet_NaN ());
    auto player = blendPlayer (0);

    updatePuppetBlendWeights (graph, values, player);
    REQUIRE (player.weights.size () == 1);
    CHECK (player.weights[0].first == 1);
    CHECK (player.weights[0].second == 1.0f);

    CHECK (values.set (graph, 0, 1.5f));
    updatePuppetBlendWeights (graph, values, player);
    REQUIRE (player.weights.size () == 2);
    CHECK (player.weights[0].first == 2);
    CHECK (player.weights[1].first == 1);
    CHECK (player.weights[1].second == Approx (0.5f));

    CHECK (values.set (graph, 0, 1.25f));
    updatePuppetBlendWeights (graph, values, player);
    REQUIRE (player.weights.size () == 2);
    CHECK (player.weights[0].first == 1);
    CHECK (player.weights[0].second == Approx (0.75f));

    CHECK (values.set (graph, 0, -7.0f));
    CHECK (values.values[0] == 0.0f);
    updatePuppetBlendWeights (graph, values, player);
    REQUIRE (player.weights.size () == 1);
    CHECK (player.weights[0].first == 0);

    CHECK_FALSE (values.set (graph, 0, std::numeric_limits<float>::infinity ()));
}

TEST_CASE ("A 1D blend of one sample always plays it") {
    PuppetAnimationGraph graph;
    graph.parameters.push_back ({ .id = 5, .name = "speed", .defaultValue = 0.0f, .minimum = 0.0f, .maximum = 2.0f });
    PuppetBlendAnimation blend;
    blend.parameterX = 0;
    blend.samples = { { .clip = 0, .x = 1.0f } };
    graph.blendAnimations.push_back (blend);
    REQUIRE (graph.valid (1));
    graph.normalize ();

    for (const float value : { std::numeric_limits<float>::quiet_NaN (), 0.0f, 2.0f }) {
	PuppetBlendValues values;
	values.values.assign (1, value);
	auto player = blendPlayer (0);

	updatePuppetBlendWeights (graph, values, player);
	REQUIRE (player.weights.size () == 1);
	CHECK (player.weights[0].first == 0);
	CHECK (player.weights[0].second == 1.0f);
    }
}

TEST_CASE ("A 2D blend uses the triangle holding the point, outside it the nearest point of the outline") {
    PuppetAnimationGraph graph;
    graph.parameters.push_back ({ .id = 5, .name = "x", .defaultValue = 0.0f, .minimum = 0.0f, .maximum = 1.0f });
    graph.parameters.push_back ({ .id = 6, .name = "y", .defaultValue = 0.0f, .minimum = 0.0f, .maximum = 1.0f });
    PuppetBlendAnimation blend;
    blend.type = PuppetBlendAnimation::Type::Plane;
    blend.parameterX = 0;
    blend.parameterY = 1;
    blend.samples = { { .clip = 0, .x = 0.0f, .y = 0.0f },
		      { .clip = 1, .x = 1.0f, .y = 0.0f },
		      { .clip = 0, .x = 0.0f, .y = 1.0f } };
    blend.triangles = { { 0, 2, 1 } };
    blend.outline = { { 0, 2 }, { 2, 1 }, { 1, 0 } };
    graph.blendAnimations.push_back (blend);
    REQUIRE (graph.valid (2));
    graph.normalize ();

    PuppetBlendValues values;
    values.values.assign (2, 0.25f);
    auto player = blendPlayer (0);

    updatePuppetBlendWeights (graph, values, player);
    REQUIRE (player.weights.size () == 3);
    CHECK (player.weights[0].first == 0);
    CHECK (player.weights[0].second == Approx (0.5f));
    CHECK (player.weights[1].first == 2);
    CHECK (player.weights[1].second == Approx (0.25f));
    CHECK (player.weights[2].first == 1);
    CHECK (player.weights[2].second == Approx (0.25f));

    CHECK (values.set (graph, 0, 1.0f));
    CHECK (values.set (graph, 1, 1.0f));
    updatePuppetBlendWeights (graph, values, player);
    REQUIRE (player.weights.size () == 2);
    CHECK (player.weights[0].first == 2);
    CHECK (player.weights[1].first == 1);
    CHECK (player.weights[1].second == Approx (0.5f));
}

TEST_CASE ("A blend player plays every weighted sample at its phase") {
    PuppetAnimationGraph graph;
    graph.parameters.push_back ({ .id = 5, .name = "x", .defaultValue = 0.0f, .minimum = 0.0f, .maximum = 1.0f });
    PuppetBlendAnimation blend;
    blend.parameterX = 0;
    blend.samples = { { .clip = 0, .x = 0.0f }, { .clip = 1, .x = 1.0f } };
    graph.blendAnimations.push_back (blend);
    graph.normalize ();
    const std::vector<PuppetAnimationClip> clips { clip (1, 10), clip (2, 20) };

    PuppetBlendValues values;
    values.values.assign (1, 0.25f);
    auto player = blendPlayer (0);
    player.time = 0.5f;
    player.end = 1.0f;
    updatePuppetBlendWeights (graph, values, player);

    std::vector<PuppetLayerRecord> records;
    CHECK (appendPuppetPlayerRecords (graph, clips, player, 0.5f, records) == 0);
    REQUIRE (records.size () == 2);
    CHECK (records[0].clip == 0);
    CHECK (records[0].frame0 == 5);
    CHECK (records[0].weight == Approx (0.375f));
    CHECK (records[1].clip == 1);
    CHECK (records[1].frame0 == 10);
    CHECK (records[1].weight == Approx (0.125f));

    // the main record (appearance choices) is the largest share, the later sample on a tie
    values.values.assign (1, 0.5f);
    values.version++;
    updatePuppetBlendWeights (graph, values, player);
    records = { PuppetLayerRecord {} };
    CHECK (appendPuppetPlayerRecords (graph, clips, player, 1.0f, records) == 2);
}

TEST_CASE ("The samples of a blend count their own ends for the root motion", "[rootmotion]") {
    PuppetAnimationGraph graph;
    graph.parameters.push_back ({ .id = 5, .name = "x", .defaultValue = 0.0f, .minimum = 0.0f, .maximum = 1.0f });
    PuppetBlendAnimation blend;
    blend.parameterX = 0;
    blend.samples = { { .clip = 0, .x = 0.0f }, { .clip = 1, .x = 1.0f } };
    graph.blendAnimations.push_back (blend);
    graph.normalize ();
    const std::vector<PuppetAnimationClip> clips { clip (1, 10), clip (2, 20) };

    PuppetBlendValues values;
    values.values.assign (1, 0.25f);
    auto player = blendPlayer (0);
    player.end = 1.0f;
    updatePuppetBlendWeights (graph, values, player);

    // from 0.75 over the end to 0.25, the second clip is twice as long
    std::vector<PuppetClipStep> steps;
    appendPuppetPlayerSteps (graph, clips, player, 0.75f, 0.25f, 1.0f, 0.5f, steps);
    REQUIRE (steps.size () == 2);
    CHECK (steps[0].clip == 0);
    CHECK (steps[0].from == Approx (0.75f));
    CHECK (steps[0].to == Approx (0.25f));
    CHECK (steps[0].laps == 1.0f);
    CHECK (steps[0].weight == Approx (0.375f));
    CHECK (steps[1].clip == 1);
    CHECK (steps[1].from == Approx (1.5f));
    CHECK (steps[1].to == Approx (0.5f));
    CHECK (steps[1].laps == 1.0f);
    CHECK (steps[1].weight == Approx (0.125f));
}

TEST_CASE ("A state machine follows an automatic transition at the clip's end and crossfades into it") {
    Fixture fixture;
    auto& machine = fixture.machine ();
    machine.states = { state ("A", 0, 0, 1), state ("B", 1, 1, 1) };
    machine.states[1].entryEvents = { "enterB" };
    machine.states[0].exitEvents = { "leaveA" };
    machine.transitions = { transition (-1, 1, 0.2f), transition (-1, 0, 0.0f) };
    fixture.target ("idle", 0);
    auto layer = fixture.layer ();

    auto frame = fixture.step (layer, 0.5f);
    CHECK (layer.state () == 0);
    REQUIRE (frame.records.size () == 1);
    CHECK (frame.records[0].clip == 0);
    CHECK (frame.records[0].frame0 == 5);

    std::vector<std::string> fired;
    frame = fixture.step (layer, 0.6f, &fired);
    CHECK (layer.state () == 1);
    CHECK (fired == std::vector<std::string> { "leaveA", "enterB" });
    REQUIRE (frame.records.size () == 2);
    CHECK (frame.records[0].clip == 0);
    CHECK (frame.records[0].weight == Approx (0.5f));
    CHECK (frame.records[1].clip == 1);
    CHECK (frame.records[1].weight == Approx (0.5f));
    CHECK (frame.main == 1);
    CHECK (layer.player ().time == Approx (0.1f));

    // the first half of a linear fade moves the root by a quarter of the new clip
    REQUIRE_FALSE (frame.steps.empty ());
    CHECK (frame.steps.front ().clip == 0);
    CHECK (frame.steps.front ().to == Approx (1.0f));
    CHECK (frame.steps.back ().clip == 1);
    CHECK (frame.steps.back ().to == Approx (0.1f));
    CHECK (frame.steps.back ().weight == Approx (0.25f));

    frame = fixture.step (layer, 0.2f);
    REQUIRE (frame.records.size () == 1);
    CHECK (frame.records[0].clip == 1);
    CHECK (frame.records[0].weight == 1.0f);
}

TEST_CASE ("A state machine replays a state for its repetitions before moving on") {
    Fixture fixture;
    auto& machine = fixture.machine ();
    machine.states = { state ("A", 0, 0, 1), state ("B", 1, 1, 0) };
    machine.states[0].minimumAdditionalRepetitions = 2;
    machine.states[0].maximumAdditionalRepetitions = 2;
    machine.transitions = { transition (-1, 1, 0.0f) };
    fixture.target ("idle", 0);
    auto layer = fixture.layer ();

    for (int i = 0; i < 11; i++) {
	fixture.step (layer, 0.25f);
    }
    CHECK (layer.state () == 0);

    fixture.step (layer, 0.5f);
    CHECK (layer.state () == 1);
}

TEST_CASE ("stop () and play () start a state's repetitions anew") {
    Fixture fixture;
    auto& machine = fixture.machine ();
    machine.states = { state ("A", 0, 0, 1), state ("B", 1, 1, 0) };
    machine.states[0].minimumAdditionalRepetitions = 1;
    machine.states[0].maximumAdditionalRepetitions = 1;
    machine.transitions = { transition (-1, 1, 0.0f) };
    fixture.target ("idle", 0);

    for (const bool stopped : { false, true }) {
	auto layer = fixture.layer ();
	fixture.step (layer, 0.6f);
	fixture.step (layer, 0.6f);

	if (stopped) {
	    layer.stop ();
	    layer.player ().time = 0.0f;
	}
	layer.play (fixture.graph, false);

	fixture.step (layer, 0.6f);
	fixture.step (layer, 0.6f);
	CHECK (layer.state () == (stopped ? 0 : 1));
    }
}

TEST_CASE ("The clips of a layer give a morph weight together") {
    const auto morphing = [] (uint64_t id, uint32_t target, float value) {
	PuppetAnimationClip result = clip (id, 1);
	result.morphTracks.resize (1);
	result.morphTracks[0].enabled = true;
	result.morphTracks[0].tracks.push_back ({ .target = target, .samples = { value, value } });
	return result;
    };
    const PuppetAnimationClip base = morphing (1, 0, 0.5f);
    const PuppetAnimationClip a = morphing (2, 0, 1.0f);
    const PuppetAnimationClip b = morphing (3, 1, 0.8f);

    const auto layer = [&] (float layerWeight, float share, bool additive) {
	return std::vector<PuppetLayerSample> {
	    { .clip = &base, .frame0 = 0, .frame1 = 1, .alpha = 0.0f, .weight = 1.0f, .additive = false },
	    { .clip = &a,
	      .frame0 = 0,
	      .frame1 = 1,
	      .alpha = 0.0f,
	      .weight = layerWeight * (1.0f - share),
	      .additive = additive,
	      .records = 2,
	      .share = 1.0f - share,
	      .layerWeight = layerWeight },
	    { .clip = &b,
	      .frame0 = 0,
	      .frame1 = 1,
	      .alpha = 0.0f,
	      .weight = layerWeight * share,
	      .additive = additive,
	      .records = 2,
	      .share = share,
	      .layerWeight = layerWeight },
	};
    };

    // target 0: clip b has no track for it and counts as the 0.5 so far
    PuppetRig rig;
    rig.updateMorphWeights (layer (1.0f, 0.25f, false));
    REQUIRE (rig.morphWeights.size () == 1);
    CHECK (rig.morphWeights[0].weights[0] == Approx (0.75f * 1.0f + 0.25f * 0.5f));
    CHECK (rig.morphWeights[0].weights[1] == Approx (0.25f * 0.8f));

    rig.updateMorphWeights (layer (0.5f, 0.25f, false));
    CHECK (rig.morphWeights[0].weights[0] == Approx (0.5f * 0.5f + 0.5f * 0.875f));
    CHECK (rig.morphWeights[0].weights[1] == Approx (0.5f * 0.2f));

    // additive: a missing track is 0 and the sum stays between the two values
    rig.updateMorphWeights (layer (1.0f, 0.5f, true));
    CHECK (rig.morphWeights[0].weights[0] == Approx (0.5f));
    CHECK (rig.morphWeights[0].weights[1] == Approx (0.4f));
}

TEST_CASE ("A state machine holds the end of a state without a way on and reports the end once") {
    Fixture fixture;
    auto& machine = fixture.machine ();
    machine.states = { state ("A", 0, 0, 0) };
    fixture.target ("idle", 0);
    auto layer = fixture.layer ();

    CHECK_FALSE (fixture.step (layer, 0.5f).ended);
    CHECK (fixture.step (layer, 0.6f).ended);
    CHECK_FALSE (fixture.step (layer, 0.6f).ended);
    CHECK (layer.player ().time == 1.0f);
}

TEST_CASE ("A queued request waits for its transition's exit timing, a forced one jumps to the entry state") {
    Fixture fixture;
    auto& machine = fixture.machine ();
    machine.states = { state ("A", 0, 0, 2), state ("B", 1, 2, 0) };
    machine.transitions = { transition (1, 1, 0.0f, 1), transition (-1, 0, 0.0f) };
    fixture.target ("idle", 0);
    fixture.target ("go", 1);
    auto layer = fixture.layer ();

    CHECK (layer.availableTargets (fixture.graph, 0) == std::vector<uint32_t> { 1 });

    fixture.step (layer, 0.3f);
    CHECK (layer.request (fixture.graph, fixture.clips, 1, false, -1.0f));
    CHECK (layer.target () == 1);
    fixture.step (layer, 0.5f);
    CHECK (layer.state () == 0);

    fixture.step (layer, 0.3f);
    CHECK (layer.state () == 1);
    CHECK (layer.player ().time == Approx (0.1f));

    CHECK (layer.request (fixture.graph, fixture.clips, 0, true, -1.0f));
    CHECK (layer.state () == 0);
    CHECK (layer.player ().time == 0.0f);
}

TEST_CASE ("A traced machine tells which states it went into, and what a request waits for") {
    Fixture fixture;
    auto& machine = fixture.machine ();
    machine.states = { state ("A", 0, 0, 2), state ("B", 1, 2, 0) };
    machine.transitions = { transition (1, 1, 0.4f, 1), transition (-1, 0, 0.0f) };
    machine.transitions[0].id = 77;
    fixture.target ("idle", 0);
    fixture.target ("go", 1);
    auto layer = fixture.layer ();

    layer.trace ();
    CHECK (layer.request (fixture.graph, fixture.clips, 1, false, -1.0f));
    fixture.step (layer, 0.5f);
    CHECK (layer.status (fixture.graph).requested);
    CHECK (layer.status (fixture.graph).pending == 77);
    CHECK (layer.takeTrace ().empty ());

    fixture.step (layer, 0.6f);

    const auto trace = layer.takeTrace ();

    REQUIRE (trace.size () == 1);
    CHECK (trace[0].state == 1);
    CHECK (trace[0].transition == 77);
    CHECK (trace[0].requested);
    CHECK (layer.takeTrace ().empty ());
    CHECK (layer.status (fixture.graph).outgoing == 0);
    CHECK (layer.status (fixture.graph).progress == Approx (0.25f));

    layer.force (fixture.graph, fixture.clips, 0);
    CHECK (layer.state () == 0);
    CHECK_FALSE (layer.status (fixture.graph).requested);
    CHECK_FALSE (layer.takeTrace ().front ().transition.has_value ());
}

TEST_CASE ("A request with a fixed exit time leaves the clip there") {
    Fixture fixture;
    auto& machine = fixture.machine ();
    machine.states = { state ("A", 0, 0, 2), state ("B", 1, 2, 0) };
    machine.transitions = { transition (1, 1, 0.0f, 16), transition (-1, 0, 0.0f) };
    machine.transitions[0].exitOffset = 0.5f;
    fixture.target ("idle", 0);
    fixture.target ("go", 1);
    auto layer = fixture.layer ();

    fixture.step (layer, 0.1f);
    CHECK (layer.request (fixture.graph, fixture.clips, 1, false, -1.0f));
    fixture.step (layer, 0.3f);
    CHECK (layer.state () == 0);
    fixture.step (layer, 0.2f);
    CHECK (layer.state () == 1);
    CHECK (layer.player ().time == Approx (0.1f));
}

TEST_CASE ("A request leaves at a clip's marker, which scripts do not see") {
    // exit at the marker named "step", at a marker both clips have, and the start laid onto the shared markers
    for (const uint32_t flags : { 8u, 4u, 4u | 0x800u }) {
	Fixture f;
	f.clips = { clip (
			1, 10,
			{ { 0.2f, R"({"frame":2,"name":"blink"})" },
			  { 0.4f, R"({"frame":4,"name":"step","type":1})" },
			  { 0.5f, R"({"frame":5,"name":"","type":1})" } }
		    ),
		    clip (2, 10, { { 0.7f, R"({"frame":7,"name":"step","type":1})" } }) };
	f.machine ().states = { state ("A", 0, 0, 1), state ("B", 1, 1, 0) };
	f.machine ().transitions = { transition (1, 1, 0.0f, flags) };
	f.machine ().transitions[0].exitMarker = "step";
	f.target ("a", 0);
	f.target ("b", 1);

	auto layer = f.layer ();
	std::vector<std::string> fired;

	REQUIRE (f.clips[0].markers.size () == 1);
	CHECK (layer.request (f.graph, f.clips, 1, false, -1.0f));
	f.step (layer, 0.35f, &fired);
	CHECK (layer.state () == 0);
	f.step (layer, 0.1f, &fired);
	CHECK (layer.state () == 1);
	CHECK (fired == std::vector<std::string> { R"({"frame":2,"name":"blink"})" });
	CHECK (layer.player ().time == Approx ((flags & 0x800u) != 0 ? 0.75f : 0.05f).margin (0.001));
    }
}

TEST_CASE ("A transition with a normalized destination offset starts the new clip there") {
    Fixture fixture;
    auto& machine = fixture.machine ();
    machine.states = { state ("A", 0, 0, 1), state ("B", 1, 1, 0) };
    machine.transitions = { transition (1, 1, 0.0f, 0x200) };
    machine.transitions[0].destinationOffset = 0.25f;
    fixture.target ("idle", 0);
    fixture.target ("go", 1);
    auto layer = fixture.layer ();

    CHECK (layer.request (fixture.graph, fixture.clips, 1, false, -1.0f));
    CHECK (layer.state () == 1);
    CHECK (layer.player ().time == Approx (0.25f));
}

TEST_CASE ("A resuming state goes on where it was interrupted") {
    Fixture fixture;
    auto& machine = fixture.machine ();
    machine.states = { state ("A", 0, 0, 1), state ("B", 1, 1, 1) };
    machine.states[0].flags = 1;
    machine.transitions = { transition (1, 1, 0.0f), transition (0, 0, 0.0f) };
    fixture.target ("idle", 0);
    fixture.target ("go", 1);
    auto layer = fixture.layer ();

    fixture.step (layer, 0.4f);
    CHECK (layer.request (fixture.graph, fixture.clips, 1, false, -1.0f));
    CHECK (layer.state () == 1);
    CHECK (layer.request (fixture.graph, fixture.clips, 0, false, -1.0f));
    CHECK (layer.state () == 0);
    CHECK (layer.player ().time == Approx (0.4f));
}

TEST_CASE ("A graph with a parameter outside its range or an index out of range is refused") {
    PuppetAnimationGraph graph;
    graph.parameters.push_back ({ .id = 5, .name = "x", .defaultValue = 3.0f, .minimum = 0.0f, .maximum = 1.0f });
    CHECK_FALSE (graph.valid (1));

    graph.parameters[0].defaultValue = 0.5f;
    CHECK (graph.valid (1));

    graph.machines.emplace_back ();
    graph.machines[0].states = { state ("A", 4, 0, 0) };
    graph.machines[0].targets = { { .id = 1, .name = "t", .entryState = 0 } };
    CHECK_FALSE (graph.valid (1));
}

TEST_CASE ("A graph with a playback rate or repetitions no compiler writes is refused") {
    Fixture fixture;
    auto& entry = fixture.machine ().states.emplace_back (state ("A", 0, 0, 0));
    fixture.target ("idle", 0);
    CHECK (fixture.graph.valid (2));

    for (const float rate : { 0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN () }) {
	entry.playbackRate = rate;
	CHECK_FALSE (fixture.graph.valid (2));
    }

    entry.playbackRate = 1.0f;
    entry.minimumAdditionalRepetitions = 3;
    CHECK_FALSE (fixture.graph.valid (2));
    entry.maximumAdditionalRepetitions = 3;
    CHECK (fixture.graph.valid (2));
}

TEST_CASE ("The repetitions of a clip without a length do not hold up the frame") {
    Fixture fixture;
    fixture.clips[0] = clip (1, 0);
    auto& machine = fixture.machine ();
    machine.states = { state ("A", 0, 0, 1), state ("B", 1, 1, 0) };
    machine.states[0].minimumAdditionalRepetitions = std::numeric_limits<uint32_t>::max ();
    machine.states[0].maximumAdditionalRepetitions = std::numeric_limits<uint32_t>::max ();
    machine.transitions = { transition (-1, 1, 0.0f) };
    fixture.target ("idle", 0);
    auto layer = fixture.layer ();

    fixture.step (layer, 0.1f);
    CHECK (layer.state () == 1);
    CHECK (layer.player ().time == Approx (0.1f));
}

TEST_CASE ("A huge step goes through a loop of states a bounded number of times") {
    Fixture fixture;
    auto& machine = fixture.machine ();
    machine.states = { state ("A", 0, 0, 1), state ("B", 1, 1, 1) };
    machine.transitions = { transition (-1, 1, 0.0f), transition (-1, 0, 0.0f) };
    fixture.target ("idle", 0);
    auto layer = fixture.layer ();

    CHECK (fixture.step (layer, 100000.0f).steps.size () <= 1024);
    CHECK (layer.player ().time <= 1.0f);
}
