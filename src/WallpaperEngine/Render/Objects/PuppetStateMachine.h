#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace WallpaperEngine::Render::Objects {
/** MDLA v7 (WE 2.9) records after the clips: the model editor's animation state machines, blend parameters and
 *  1D / 2D blend animations, compiled from the model json's editor.animationstatemachines / blendanimationparameters /
 *  blendanimations. Indices point into the lists of the same section, -1 is none */
struct PuppetStateMachine {
    struct Target {
	uint64_t id = 0;
	std::string name;
	int32_t entryState = -1;
    };

    struct State {
	uint64_t id = 0;
	std::string name;
	/** a clip, or with flags & 2 a blend animation */
	int32_t source = -1;
	float playbackRate = 1.0f;
	uint32_t minimumAdditionalRepetitions = 0;
	uint32_t maximumAdditionalRepetitions = 0;
	uint32_t flags = 0;
	/** the state's outgoing transitions, one copy per source state, sorted by target with the automatic ones
	 *  (target -1) last */
	uint16_t firstTransition = 0;
	uint16_t transitionCount = 0;
	/** JSON objects {lifecycle, name, state, statemachine} */
	std::vector<std::string> entryEvents;
	std::vector<std::string> exitEvents;
    };

    struct Transition {
	uint64_t id = 0;
	int32_t target = -1;
	uint32_t destination = 0;
	float blendDuration = 0.0f;
	float weight = 1.0f;
	uint32_t flags = 0;
	float destinationOffset = 0.0f;
	float exitOffset = 0.0f;
	std::string exitMarker;
    };

    uint64_t id = 0;
    std::string name;
    int32_t defaultTarget = -1;
    std::vector<Target> targets;
    std::vector<State> states;
    std::vector<Transition> transitions;
};

struct PuppetBlendParameter {
    uint64_t id = 0;
    std::string name;
    float defaultValue = 0.0f;
    float minimum = 0.0f;
    float maximum = 1.0f;
};

struct PuppetBlendAnimation {
    enum class Type : int32_t {
	Linear = 0,
	Plane = 1,
    };

    struct Sample {
	uint32_t clip = 0;
	float x = 0.0f;
	float y = 0.0f;
    };

    uint64_t id = 0;
    std::string name;
    Type type = Type::Linear;
    int32_t parameterX = -1;
    int32_t parameterY = -1;
    /** sorted by the compiler */
    std::vector<Sample> samples;
    /** the sample whose clip gives a player of this blend its fps and length */
    uint32_t referenceSample = 0;
    /** 2D: the compiler's triangulation of the samples and its outline, as sample indices */
    std::vector<std::array<uint32_t, 3>> triangles;
    std::vector<std::array<uint32_t, 2>> outline;
};

struct PuppetAnimationGraph {
    std::vector<PuppetStateMachine> machines;
    std::vector<PuppetBlendParameter> parameters;
    std::vector<PuppetBlendAnimation> blendAnimations;
    /** per blend animation sample, x and y mapped onto the parameters' 0..1 ranges (y 0 for 1D) */
    std::vector<std::vector<std::array<float, 2>>> normalizedSamples;

    /** what WE's loader refuses: parameters with min >= max or a default outside, indices out of range */
    [[nodiscard]] bool valid (size_t clipCount) const;
    void normalize ();
    /** the records after an MDLA v7 section's clips, normalized; nothing for a graph valid () refuses */
    static std::optional<PuppetAnimationGraph> read (const std::vector<uint8_t>& bytes, size_t clipCount);
};

struct PuppetAnimationClip;

/** one clip of a layer this frame, a layer may give up to six (a crossfade of two blends) */
struct PuppetLayerRecord {
    uint32_t clip = 0;
    uint32_t frame0 = 0;
    uint32_t frame1 = 0;
    float alpha = 0.0f;
    float weight = 1.0f;
    bool fadingOut = false;
};

/** how far one clip went in a step, for its root motion: laps are ends it passed, weight its share of the layer */
struct PuppetClipStep {
    uint32_t clip = 0;
    float from = 0.0f;
    float to = 0.0f;
    float laps = 0.0f;
    float weight = 1.0f;
};

/** a clip at a frame position: frame0 below the last frame, frame1 by the clip's end rule */
[[nodiscard]] PuppetLayerRecord
puppetRecordAt (const PuppetAnimationClip& clip, uint32_t index, float frame, float weight);

struct PuppetGraphPlayer {
    /** the clip giving fps and length: the state's clip or its blend's reference sample */
    int32_t clip = -1;
    int32_t blend = -1;
    float frameTime = 1.0f;
    float time = 0.0f;
    float end = 0.0f;
    uint32_t flags = 0;
    /** sample, weight; rebuilt when the parameter values change */
    std::vector<std::pair<uint32_t, float>> weights;
    int64_t weightsVersion = -1;
};

/** a layer's blend parameter values (NaN until set, like WE) and their version */
struct PuppetBlendValues {
    std::vector<float> values;
    int64_t version = 0;

    bool set (const PuppetAnimationGraph& graph, size_t parameter, float value);
};

/** WE 2.9's blend weights: 1D the two samples around the value, 2D the triangle holding it or the nearest point of
 *  the outline */
void updatePuppetBlendWeights (
    const PuppetAnimationGraph& graph, const PuppetBlendValues& values, PuppetGraphPlayer& player
);

/** the records of a player: one clip, or every weighted sample of its blend at the player's phase. Returns the index
 *  of its main record (the largest share, the later one on a tie), whose sample picks the appearances */
size_t appendPuppetPlayerRecords (
    const PuppetAnimationGraph& graph, const std::vector<PuppetAnimationClip>& clips, const PuppetGraphPlayer& player,
    float weight, std::vector<PuppetLayerRecord>& records
);

/** the clip steps of a player that went from one time to another, wholeLaps as its clock counted them */
void appendPuppetPlayerSteps (
    const PuppetAnimationGraph& graph, const std::vector<PuppetAnimationClip>& clips, const PuppetGraphPlayer& player,
    float from, float to, float wholeLaps, float weight, std::vector<PuppetClipStep>& steps
);

/** An animation layer playing a state machine of the model (WE's controller at layer +256) */
class PuppetMachineLayer {
public:
    PuppetMachineLayer (
	const PuppetAnimationGraph& graph, const std::vector<PuppetAnimationClip>& clips, uint32_t machine,
	uint32_t target, uint32_t seed
    );

    struct Frame {
	std::vector<PuppetLayerRecord> records;
	/** the record that picks the appearances: the current state's once its fade in is at least half way */
	size_t main = 0;
	/** the machine holds the end of a state without a way on */
	bool ended = false;
	std::vector<PuppetClipStep> steps;
    };

    /** steps the machine by dt, layerFlags are the layer's paused / stopped / frame set bits */
    Frame update (
	const PuppetAnimationGraph& graph, const std::vector<PuppetAnimationClip>& clips, float dt,
	uint32_t& layerFlags, std::vector<std::string>& fired
    );

    /** requestTarget (): queued waits for the transitions, forced jumps to the target's entry state */
    bool request (
	const PuppetAnimationGraph& graph, const std::vector<PuppetAnimationClip>& clips, uint32_t target, bool force,
	float blend
    );

    /** stop () of a script: the resume points are gone and the next play () starts the repetitions anew */
    void stop ();
    void play (const PuppetAnimationGraph& graph, bool layerStopped);
    void force (
	const PuppetAnimationGraph& graph, const std::vector<PuppetAnimationClip>& clips, uint32_t state,
	float blend = 0.0f
    );

    /** a state the machine went into, and what took it there (no transition: a forced one) */
    struct Entry {
	uint32_t state = 0;
	uint32_t target = 0;
	std::optional<uint64_t> transition;
	bool requested = false;
    };

    struct Status {
	bool requested = false;
	std::optional<uint64_t> pending;
	uint32_t repetitions = 0;
	std::optional<uint32_t> outgoing;
	float progress = 0.0f;
    };

    [[nodiscard]] Status status (const PuppetAnimationGraph& graph) const;
    void trace () { this->m_traced = true; }
    [[nodiscard]] std::vector<Entry> takeTrace () { return std::exchange (this->m_trace, {}); }

    [[nodiscard]] const PuppetStateMachine& machine (const PuppetAnimationGraph& graph) const;
    [[nodiscard]] uint32_t target () const { return this->m_target; }
    [[nodiscard]] int32_t state () const { return this->m_state; }
    /** the targets the current state (or another one) has transitions for, in transition order */
    [[nodiscard]] std::vector<uint32_t> availableTargets (const PuppetAnimationGraph& graph, int32_t state) const;
    /** the layer weight's fades: the machine's play time and whether a fade out may run */
    [[nodiscard]] float elapsed () const { return this->m_elapsed; }
    [[nodiscard]] bool mayFadeOut (const PuppetAnimationGraph& graph) const;
    [[nodiscard]] PuppetGraphPlayer& player () { return this->m_current; }
    [[nodiscard]] const PuppetGraphPlayer& player () const { return this->m_current; }
    /** the old state's player while the crossfade lasts, else nullptr */
    [[nodiscard]] const PuppetGraphPlayer* fadingPlayer () const {
	return this->m_fadeDuration > this->m_fadeElapsed ? &this->m_previous : nullptr;
    }

    PuppetBlendValues values;

private:
    struct Resume {
	uint32_t state = 0;
	float time = -1.0f;
	uint32_t repetitions = 0;
    };

    enum Request : uint8_t {
	RequestNone = 0,
	RequestQueued = 1,
	RequestRouting = 2,
    };

    using Clips = std::vector<PuppetAnimationClip>;

    void enter (
	const PuppetAnimationGraph& graph, const Clips& clips, uint32_t state,
	const PuppetStateMachine::Transition* transition, float blend, int mode, std::vector<std::string>* events
    );
    int evaluate (const PuppetAnimationGraph& graph, const Clips& clips, int phase, std::vector<std::string>* events);
    [[nodiscard]] bool exitPoint (const PuppetAnimationGraph& graph, const Clips& clips, float& at) const;
    void start (const PuppetAnimationGraph& graph, const Clips& clips, PuppetGraphPlayer& player, uint32_t state) const;
    void step (
	const PuppetAnimationGraph& graph, const Clips& clips, PuppetGraphPlayer& player, float delta, float stopAt,
	bool atExit, std::vector<std::string>* events, float weight, std::vector<PuppetClipStep>& steps
    ) const;
    [[nodiscard]] bool
    matchMarkers (const Clips& clips, int32_t fromClip, float fromTime, float fromEnd, float& time) const;
    [[nodiscard]] std::pair<uint32_t, uint32_t>
    transitionsTo (const PuppetStateMachine& machine, uint32_t target) const;
    [[nodiscard]] uint32_t pick (const PuppetStateMachine& machine, std::pair<uint32_t, uint32_t> range);
    [[nodiscard]] uint32_t drawRepetitions (const PuppetStateMachine::State& state);
    void clearRequest ();

    uint32_t m_machine = 0;
    int32_t m_state = -1;
    uint32_t m_target = 0;
    int32_t m_pending = -1;
    float m_requestBlend = -1.0f;
    Request m_request = RequestNone;
    uint32_t m_repetitions = 0;
    float m_elapsed = 0.0f;
    bool m_ended = false;
    bool m_scriptStopped = false;
    PuppetGraphPlayer m_current;
    PuppetGraphPlayer m_previous;
    void endFade ();
    float m_fadeElapsed = 0.0f;
    float m_fadeDuration = 0.0f;
    uint32_t m_curve = 0;
    std::vector<Resume> m_resume;
    std::vector<std::string> m_queued;
    std::mt19937 m_random;
    bool m_traced = false;
    int32_t m_outgoing = -1;
    std::vector<Entry> m_trace;
};
}
