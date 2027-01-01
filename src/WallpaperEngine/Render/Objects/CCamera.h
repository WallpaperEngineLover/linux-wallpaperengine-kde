#pragma once

#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include <glm/mat4x4.hpp>

#include "WallpaperEngine/Render/Objects/PuppetRig.h"
#include "WallpaperEngine/Scripting/ScriptableObject.h"

namespace WallpaperEngine::Scripting {
class AnimationClock;
}

namespace WallpaperEngine::Render::Objects {
using namespace WallpaperEngine::Data::Model;

// draws nothing, the last visible one sets the view: eye at its position, looking down its -z with y up; with a "path"
// file it plays those entries as WE 2.9's sequence
class CCamera final : public Scripting::ScriptableObject {
public:
    struct Pose {
	glm::mat4 world;
	float zoom;
	float fov;
    };

    /** what a sequence step wants the scripts to hear, in order: the handler (cameraEvent or animationEvent) and
     * the event as JSON */
    using Events = std::vector<std::pair<const char*, std::string>>;

    CCamera (Wallpapers::CScene& scene, const SceneCamera& camera);

    [[nodiscard]] const SceneCamera& getCamera () const;

    std::optional<Pose> updateTimeline (float dt, const glm::mat4& world, const glm::mat4& parent, bool active);
    Events takeEvents ();

    [[nodiscard]] int getPathCount () const;
    [[nodiscard]] const std::string& getPathId (int index) const { return this->m_camera.timelines[index].id; }
    [[nodiscard]] const std::string& getPathName (int index) const { return this->m_entries[index].name; }
    void setPathName (int index, const std::string& name) { this->m_entries[index].name = name; }
    [[nodiscard]] bool isPathVisible (int index) const { return this->m_entries[index].visible; }
    /** WE 2.9.72 (`sub_140252B00`): a hidden entry leaves the bag, the queue and the screen at once, a shown one can be
     *  drawn again */
    void setPathVisible (int index, bool visible);
    [[nodiscard]] int getCurrentPath () const;
    [[nodiscard]] int findPath (const std::string& nameOrId) const;
    bool queuePath (int index);
    void skipPath ();
    void restartSequence ();
    [[nodiscard]] bool isSequenceFinished () const;
    /** the id scripts see on the entry's object */
    [[nodiscard]] int getPathRuntimeId (int index) const { return this->m_entries[index].runtimeId; }
    [[nodiscard]] bool hasPathEntry (int index, int runtimeId) const {
	return index >= 0 && index < this->getPathCount () && this->m_entries[index].runtimeId == runtimeId;
    }
    /** WE 2.9.72 (`sub_1402513E0`): play () and playPath () go on from where the entry is, from the start when it had
     *  stopped or with fromStart (restart ()); an entry that was not running takes over at the next step */
    bool playEntry (int index, bool fromStart);
    void pauseEntry (int index);
    void stopEntry (int index);
    void setEntryFrame (int index, float frame);
    /** back to the first frame, an entry that ended waits there */
    void resetEntry (int index);
    /** what play () moves an entry with a clock of its own by; a linked one only shows it */
    [[nodiscard]] float pathRate (int index) const { return this->m_entries[index].rate; }
    void setPathRate (int index, float rate);
    /** a linked entry whose global animation is not there answers 0 frames */
    [[nodiscard]] bool hasClock (int index) const;
    [[nodiscard]] const char* clockSource (int index) const;
    /** WE 2.9 (`sub_14024F0E0`): what an entry's isPlaying () answers */
    [[nodiscard]] bool isPathPlaying (int index) const;
    /** WE 2.9 (`sub_14024F1F0`): what an entry's getFrame () answers */
    [[nodiscard]] float pathFrame (int index) const;

private:
    struct Entry {
	int runtimeId = 0;
	PuppetActiveAnimation clock;
	std::string name;
	bool visible = true;
	float rate = 1.0f;
	bool played = false;
	bool timeOfDayStarted = false;
	/** linked entries: the global clock's step the entry was last shown for */
	uint64_t globalStep = 0;
    };

    [[nodiscard]] bool repeats () const;
    /** the global animation clock a linked entry plays on, nullptr for an entry with its own clock or a missing one */
    [[nodiscard]] Scripting::AnimationClock* globalClock (int index) const;
    [[nodiscard]] bool stopped (int index) const;
    [[nodiscard]] PuppetActiveAnimation* ownClock (int index);
    [[nodiscard]] bool globalChanged (int index) const;
    void entryMoved (int index);
    /** WE 2.9 (`sub_140250CF0`): a linked entry is still shown for the step its global clock stopped in */
    [[nodiscard]] bool endsNow (int index) const;
    [[nodiscard]] int pickNext ();
    [[nodiscard]] bool pickable (int index) const;
    void resetClock (int index);
    void start (int index);
    void finish ();
    PuppetClockStep stepClock (int index, float dt);
    [[nodiscard]] Pose sample (int index, const glm::mat4& world, const glm::mat4& parent) const;
    void pathEvent (const char* type, int index);

    const SceneCamera& m_camera;
    std::vector<Entry> m_entries;
    bool m_active = false;
    int m_current = -1;
    /** playEntry (): taken over at the next step */
    int m_play = -1;
    /** queuePath (): follows when the current entry ends */
    int m_queued = -1;
    bool m_skip = false;
    bool m_finished = false;
    /** a script moved the shown entry: a linked one waits for its global clock's next step, a finished sequence takes
     *  the new pose */
    bool m_moved = false;
    std::vector<int> m_bag;
    std::optional<int> m_last;
    std::minstd_rand m_random;
    std::optional<Pose> m_pose;
    Events m_events;
};
}
