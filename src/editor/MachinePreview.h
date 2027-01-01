#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Editor/AnimationGraphWriter.h"
#include "WallpaperEngine/Render/Objects/PuppetRig.h"

namespace Editor {
// A state machine of the Model Editor played by the engine's own runtime on the poses the compiler made
class MachinePreview {
public:
    using Pose = std::vector<std::array<float, 16>>;

    struct Clip {
	uint64_t id = 0;
	float fps = 30.0f;
	int start = 0;
	int length = 0;
	const std::vector<Pose>* poses = nullptr;
	std::vector<std::pair<int, std::string>> events;
	// the bone whose way moves the model, and along what (`motionflags`)
	int rootBone = -1;
	uint32_t motionFlags = 0;

	[[nodiscard]] bool moves () const {
	    return rootBone >= 0 && (motionFlags & 0x1F800u) != 0 && poses != nullptr && !poses->empty ();
	}
    };

    struct Parameter {
	std::string id;
	std::string name;
	float minimum = 0.0f;
	float maximum = 1.0f;
	float value = 0.0f;
    };

    static std::vector<WallpaperEngine::Editor::GraphClip> graphClips (const std::vector<Clip>& clips);

    MachinePreview (const nlohmann::json& editor, std::vector<Clip> clips, std::vector<int> parents);

    // false for a machine or target the compiler would drop
    bool start (const std::string& machine, const std::string& target);
    void step (float seconds);
    bool request (const std::string& target, bool force);
    void setParameter (const std::string& id, float value);

    void force (const std::string& state);
    void restart ();
    void setPaused (bool on) { m_paused = on; }
    [[nodiscard]] bool paused () const { return m_paused; }
    void setRootMotion (bool on);

    struct Entry {
	std::string state;
	std::string transition;
    };

    struct Status {
	std::string state;
	std::string requestedTarget;
	std::string pendingTransition;
	std::string outgoing;
	float progress = 0.0f;
	float frame = 0.0f;
	uint32_t repetitions = 0;
	bool requested = false;
	bool ended = false;
    };

    [[nodiscard]] Status status () const;
    [[nodiscard]] std::vector<Entry> takeTrace ();

    // a blend animation alone, repeated; false for one the compiler would drop
    bool startBlend (const std::string& blend);
    [[nodiscard]] float phase () const;
    [[nodiscard]] std::vector<std::pair<uint64_t, float>> weights () const;

    struct Mixed {
	uint64_t clip = 0;
	double x = 0.0;
	double y = 0.0;
    };

    [[nodiscard]] std::vector<Mixed> mixed () const;

    // a model carried further than this starts at its place again, so the view keeps it; 0 lets it go
    float reach = 0.0f;

    [[nodiscard]] Pose pose () const;
    [[nodiscard]] std::string state () const;
    [[nodiscard]] std::vector<Parameter> parameters () const;

private:
    [[nodiscard]] int targetIndex (const std::string& id) const;
    [[nodiscard]] WallpaperEngine::Render::Objects::PuppetBlendValues* values ();
    void stepBlend (float seconds);
    void move (const std::vector<WallpaperEngine::Render::Objects::PuppetClipStep>& steps);
    [[nodiscard]] glm::mat4
    pulled (const Pose& pose, const glm::mat4& first, const glm::mat4& last, const Clip& clip) const;
    void reset ();
    [[nodiscard]] glm::mat4 rootAt (const Clip& clip, float frame) const;

    std::vector<Clip> m_sources;
    std::vector<int> m_parents;
    std::vector<WallpaperEngine::Render::Objects::PuppetAnimationClip> m_clips;
    WallpaperEngine::Render::Objects::PuppetAnimationGraph m_graph;
    std::unique_ptr<WallpaperEngine::Render::Objects::PuppetMachineLayer> m_layer;
    WallpaperEngine::Render::Objects::PuppetMachineLayer::Frame m_frame;
    std::string m_machine;
    std::string m_target;
    std::optional<WallpaperEngine::Render::Objects::PuppetGraphPlayer> m_blend;
    WallpaperEngine::Render::Objects::PuppetBlendValues m_blendValues;
    std::array<float, 3> m_offset {};
    float m_yaw = 0.0f;
    bool m_rootMotion = true;
    bool m_paused = false;
    bool m_ended = false;
};
}
