#pragma once

#include <cstdint>
#include <glm/vec4.hpp>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "WallpaperEngine/Data/Model/DynamicValue.h"
#include "WallpaperEngine/Data/Model/PropertyAnimation.h"

namespace WallpaperEngine::Scripting {
using namespace WallpaperEngine::Data::Model;

float sampleAnimationFrame (const std::vector<AnimationKeyframe>& keys, int frame);
float evaluateAnimationCurve (const std::vector<AnimationKeyframe>& keys, float frame, float fps, int frameCount);

// one timeline shared by a root animated property and every property naming it as parent (origin driving scale, a
// shader's Radius driving Size)
class AnimationClock {
public:
    struct Binding {
	DynamicValue* value;
	std::shared_ptr<const PropertyAnimation> data;
    };

    struct FiredEvent {
	std::string name;
	float frame;
    };

    /** the frames a step went over, several when it wrapped or turned around */
    struct Span {
	float from;
	float to;
	bool backwards;
	bool includeFrom;
	bool includeTo;
	[[nodiscard]] bool contains (float frame) const;
    };

    /** WE 2.9 keeps every global player's last step (its +164): camera path entries on it take their events and their
     *  end from there */
    struct Step {
	uint64_t serial = 0;
	std::vector<Span> spans;
	bool done = false;
    };

    /** a property linked to a global animation has a clock of its own that shows and moves the global one (nullptr when
     *  the scene has no such animation), with its own name, rate (which moves nothing) and events */
    AnimationClock (
	int id, DynamicValue& rootValue, std::shared_ptr<const PropertyAnimation> definition,
	AnimationClock* global = nullptr
    );

    [[nodiscard]] int getId () const { return m_id; }
    [[nodiscard]] DynamicValue& getRootValue () const { return *m_rootValue; }
    [[nodiscard]] const PropertyAnimation& getDefinition () const;
    [[nodiscard]] const std::string& getName () const { return m_definition->name; }
    [[nodiscard]] float getFrame () const;
    [[nodiscard]] bool isPlaying () const;
    [[nodiscard]] float getRate () const { return m_rate; }

    struct State {
	float frame;
	float rate;
	float direction;
	bool playing;
	bool ended;
	bool operator== (const State&) const = default;
    };

    [[nodiscard]] State state () const { return { m_frame, m_rate, m_direction, m_playing, m_ended }; }
    void restore (const State& state);
    /** as the last step left it, what a camera path entry on a global animation shows even after a script moved it */
    [[nodiscard]] const State& stepped () const { return m_stepped; }
    [[nodiscard]] bool changedSinceStep () const { return this->state () != m_stepped; }

    void addBinding (DynamicValue& value, std::shared_ptr<const PropertyAnimation> data);
    void removeBinding (const DynamicValue& value);
    [[nodiscard]] const Step& lastStep () const { return m_step; }
    [[nodiscard]] const std::vector<Binding>& getBindings () const { return m_bindings; }
    void play ();
    void pause ();
    void stop ();
    /** back to the first frame, playing on only when it was playing */
    void rewind ();
    /** setFrame () of a global animation: unlike a property's own, one that ended plays on from there */
    void jump (float frame);
    void setRate (float rate) { m_rate = rate; }
    void setFrame (float frame);
    void seek (float seconds, bool playing);
    std::vector<FiredEvent> tick (float deltaSeconds);
    void applyCurrentFrame ();

private:
    [[nodiscard]] bool linked () const { return m_definition->globalAnimation.has_value (); }
    std::vector<FiredEvent> step (float deltaSeconds);
    void hitEvents (const Span& span, std::vector<FiredEvent>& out) const;
    void collectEvents (const Span& span, std::vector<FiredEvent>& out);
    void applyBinding (const Binding& binding) const;

    int m_id;
    DynamicValue* m_rootValue;
    std::shared_ptr<const PropertyAnimation> m_definition;
    std::vector<Binding> m_bindings;
    float m_frame = 0.0f;
    float m_rate = 1.0f;
    // only ever flips for mirror mode
    float m_direction = 1.0f;
    bool m_playing = true;
    /** a single animation reached its end (timeline flag 0x40000000) */
    bool m_ended = false;
    bool m_timeOfDayStarted = false;
    Step m_step;
    State m_stepped {};
    AnimationClock* m_global = nullptr;
};

class AnimationSystem {
public:
    struct PendingEvent {
	int clock;
	std::string name;
	float frame;
    };

    AnimationSystem ();
    ~AnimationSystem ();
    AnimationSystem (const AnimationSystem&) = delete;
    AnimationSystem& operator= (const AnimationSystem&) = delete;

    [[nodiscard]] int getId () const { return m_id; }
    static AnimationSystem* find (int id);

    // group scopes the parent/children links (one object's transform, or one effect pass's constants)
    void add (const std::string& group, const std::string& key, DynamicValue& value);
    void remove (const DynamicValue& value);
    void removeObject (int objectId);
    void tick (float deltaSeconds);

    struct Preview {
	float seconds = 0.0f;
	bool playing = false;
    };

    /** the editor's playhead: every timeline goes there and stays, or plays on from there; nothing lets them go again
     */
    static void setPreview (std::optional<Preview> preview);

    std::vector<PendingEvent> takeEvents ();
    AnimationClock* clockOf (const DynamicValue& value);
    AnimationClock* clock (int id);
    // getAnimation (name) like 2.8.42's engine slot 15: the first animated property, in load order,
    // whose animation or property is name, in objectGroup ("obj<id>") or any object without one
    AnimationClock* findByName (const std::string& name, const std::optional<std::string>& objectGroup);
    void setGlobalAnimations (const std::map<int, std::shared_ptr<const PropertyAnimation>>& animations);
    /** the global animation's clock, made on first use; nullptr when the scene has no such entry */
    [[nodiscard]] AnimationClock* globalClock (int id);

private:
    struct Entry {
	std::string group;
	std::string key;
	DynamicValue* value;
	// the state of the timeline this value was bound to when its root was removed, for the timeline it becomes the
	// root of at the next link; it goes away with the entry
	std::optional<AnimationClock::State> inherited;
    };

    void link ();

    int m_id;
    bool m_linked = false;
    int m_previewSeen = 0;
    std::vector<Entry> m_pending;
    std::vector<Entry> m_entries;
    std::map<std::string, std::map<std::string, DynamicValue*>> m_groups;
    std::set<const DynamicValue*> m_bound;
    std::vector<std::unique_ptr<AnimationClock>> m_clocks;
    std::map<const DynamicValue*, AnimationClock*> m_byValue;
    std::vector<PendingEvent> m_events;
    std::map<int, std::shared_ptr<const PropertyAnimation>> m_globalDefinitions;
    /** the global timelines' roots: no property, only the clock's definition */
    std::map<int, std::unique_ptr<DynamicValue>> m_globalRoots;
    std::map<int, AnimationClock*> m_globalClocks;
};
}
