#pragma once

#include "PuppetIK.h"
#include "PuppetPhysics.h"
#include "PuppetRootMotion.h"

#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Data/Model/Object.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace WallpaperEngine::Data::Model {
struct Project;
}

namespace WallpaperEngine::Render::Objects {
struct PuppetBone {
    std::string name;
    int parent = -1;
    glm::mat4 bindLocal { 1.0f };
    glm::mat4 restLocal { 1.0f };
    glm::mat4 inverseBindWorld { 1.0f };
    PuppetBonePhysics physics {};
    uint32_t type = 0;
    PuppetBoneIK ik {};
    /** blend rules (bone +216) */
    std::vector<PuppetConstraintRule> rules;
    /** IK chain this bone starts (bone +212) */
    int chain = -1;
    /** The bone's collision capsule (MDLS, what collisionmodel particles hit): extents, and its frame in bone space */
    bool hasCapsule = false;
    glm::vec3 capsuleExtents { 0.0f };
    glm::mat4 capsule { 1.0f };
};

struct PuppetExtra {
    uint32_t bone = 0;
    uint32_t type = 0;
    glm::mat4 restLocal { 1.0f };
};

struct PuppetKeyframe {
    glm::vec3 position {};
    glm::vec3 rotation {};
    glm::vec3 scale { 1.0f };
    /** rotation as WE blends it, Rz * Ry * Rx */
    glm::quat orientation { 1.0f, 0.0f, 0.0f, 0.0f };
};

/** MDLA clip event, time in seconds */
struct PuppetClipEvent {
    float time = 0.0f;
    std::string payload;
};

struct PuppetAnimationClip {
    uint64_t id = 0;
    std::string name;
    std::string mode;
    float fps = 30.0f;
    uint32_t frameCount = 0;
    std::vector<std::vector<PuppetKeyframe>> boneTracks;
    /** per bone, false when its track flags have bit 0 set: the clip leaves that bone alone */
    std::vector<bool> boneAnimated;
    /** per bone, the raw track flags; the float tracks below skip a bone when (flags & 3) == 1 */
    std::vector<uint32_t> boneFlags;
    /** MDLA v2, [extra][sample] */
    std::vector<std::vector<PuppetKeyframe>> extraTracks;
    std::vector<bool> extraAnimated;
    /** MDLA v6, [bone][sample]: what gets added to the parts' draw order of that bone (mesh flag 8) */
    std::vector<std::vector<float>> drawOrderTracks;
    /** MDLA v3, [bone][sample]: g_BonesAlpha */
    std::vector<std::vector<float>> boneAlphaTracks;
    /** MDLA v2, [constraint][sample]: blend rule weights, flags bit 0 skips */
    std::vector<std::vector<float>> constraintTracks;
    std::vector<uint32_t> constraintFlags;
    /** MDLA v3, [track][sample]: g_BlendMap */
    std::vector<std::vector<float>> blendTracks;
    /** clip +288 */
    std::vector<PuppetClipEvent> events;
    /** MDLA v5 clip box */
    glm::vec3 boundsMin = glm::vec3 (0.0f);
    glm::vec3 boundsMax = glm::vec3 (0.0f);

    struct MorphTrack {
	uint16_t target = 0;
	std::vector<float> samples;
    };
    /** MDLA v4+, per mesh of the model: whether the clip drives its morph weights and the tracks doing it */
    struct MeshMorphTracks {
	bool enabled = false;
	std::vector<MorphTrack> tracks;
    };
    std::vector<MeshMorphTracks> morphTracks;
    /** the clip's flags: 1 has the record below, 0x400 the record refers to this clip itself, 0x800/0x1000/0x2000
     *  root motion along x/y/z, 0x8000 root rotation (0x1F800 any root motion); MDLA v7 (WE 2.9): 4 or 8 store
     *  frameCount samples instead of frameCount + 1, past the last one 4 goes on with sample 0 and 8 holds */
    uint32_t flags = 0;

    /** flags & 1 (MDLA): models play another clip's frames from frameStart on, and
     *  root motion measures the root bone against two of its frames */
    struct RootMotion {
	uint16_t clip = 0;
	uint32_t frameStart = 0;
	uint32_t frameEnd = 0;
	uint32_t startOffset = 0;
	int bone = -1;
	PuppetRootMotionFrames frames;
    };
    std::optional<RootMotion> rootMotion;
};

/** One mesh's morph target weights this frame (WE model state +96: a bit per active target and the weights) */
struct PuppetMorphWeights {
    uint64_t active = 0;
    std::vector<float> weights;
};

struct PuppetAttachmentPoint {
    std::string name;
    int boneIndex = -1;
    /** Transform of the point relative to its bone, in the same convention as PuppetBone::bindLocal */
    glm::mat4 localTransform { 1.0f };
};

/** The clip clock's frame time and duration: 1 / fps and frameCount / fps (330 frames at 30 fps are
 * 11 s exactly) */
[[nodiscard]] inline float puppetFrameTime (const PuppetAnimationClip& clip) {
    return static_cast<float> (1.0 / static_cast<double> (clip.fps));
}

[[nodiscard]] inline float puppetDuration (const PuppetAnimationClip& clip) {
    return static_cast<float> (clip.frameCount) / clip.fps;
}

constexpr uint32_t PuppetClipWrapsToFirst = 4;
constexpr uint32_t PuppetClipNoEndSample = PuppetClipWrapsToFirst | 8;

[[nodiscard]] inline uint32_t puppetSampleCount (uint32_t frameCount, uint32_t flags) {
    return frameCount + ((flags & PuppetClipNoEndSample) == 0 ? 1 : 0);
}

[[nodiscard]] inline uint32_t puppetSampleCount (const PuppetAnimationClip& clip) {
    return puppetSampleCount (clip.frameCount, clip.flags);
}

/** the sample after `frame`: past the last one a v7 loop goes on with sample 0, everything else holds the last */
[[nodiscard]] inline uint32_t puppetNextSample (const PuppetAnimationClip& clip, uint32_t frame) {
    const uint32_t samples = puppetSampleCount (clip);

    if (frame + 1 < samples) {
	return frame + 1;
    }

    return (clip.flags & PuppetClipWrapsToFirst) != 0 || samples == 0 ? 0 : samples - 1;
}

/** One of an object's animationlayers[] entries, paired with the baked clip it plays and its own clock (WE's layer
 *  timeline) */
struct PuppetActiveAnimation {
    PuppetAnimationClip clip;
    const WallpaperEngine::Data::Model::ImageAnimationLayer* layer = nullptr;
    /** layers made by createAnimationLayer()/playSingleAnimation() own their settings (a copied rig shares them) */
    std::shared_ptr<WallpaperEngine::Data::Model::ImageAnimationLayer> ownedLayer = nullptr;
    /** stable handle for scripts: the index in the object's animationlayers[] for scene layers, counted on from
     *  there for created ones */
    size_t serial = 0;
    /** fade flags (+208 bits 4 and 8), blendin drops once a non-single clip has faded in */
    bool blendIn = false;
    bool blendOut = false;
    bool additive = false;
    float blendTime = 0.5f;
    /** playSingleAnimation(): removed once it ends (0x8000000) */
    bool autoRemove = false;
    float time = 0.0f;
    /** 1 mirror, 2 single, 0x2000000 frame set by a script, 0x20000000 paused, 0x40000000 stopped, sign bit mirror
     *  playing backwards */
    uint32_t flags = 0;
    bool ended = false;
    PuppetRootMotionState rootMotion;
};

class PuppetRootMotionHost {
public:
    virtual ~PuppetRootMotionHost () = default;
    /** "rootmotion" (model +784) */
    [[nodiscard]] virtual bool rootMotionEnabled () const = 0;
    [[nodiscard]] virtual glm::mat4 rootMotionWorld () const = 0;
    virtual void rootMotionMove (const glm::vec3& origin) = 0;
    [[nodiscard]] virtual glm::vec3 rootMotionAngles () const = 0;
    virtual void rootMotionTurn (const glm::vec3& angles) = 0;
};

struct PuppetLayerSample {
    const PuppetAnimationClip* clip;
    uint32_t frame0;
    uint32_t frame1;
    float alpha;
    float weight;
    bool additive;
};

/** A bone in model space at a point of a clip, how WE's clip sampling builds it */
[[nodiscard]] glm::mat4 samplePuppetBoneChain (
    const std::vector<PuppetBone>& bones, const PuppetAnimationClip& clip, int bone, uint32_t frame0, uint32_t frame1,
    float alpha
);

// skeleton, animation layers and bone physics of a puppet or 3D model, the same pose update in 2.8.42 (images
// models): rest pose, layer blends, physics on scene transforms
class PuppetRig {
public:
    /** Reads MDLS at mdlsOffset and the MDAT/MDLA sections it leads to. Throws on a broken file */
    void load (const std::vector<char>& data, size_t sections, uint32_t meshCount, const std::string& name);
    void clear ();

    [[nodiscard]] PuppetActiveAnimation* findLayer (size_t serial);
    /** plays the clip whose id is the layer's "animation", false without one */
    bool addLayer (
	const Data::Model::ImageAnimationLayer& layer, Data::Model::ImageAnimationLayerUniquePtr owned, size_t serial,
	bool autoRemove
    );
    void addSceneLayers (const std::vector<Data::Model::ImageAnimationLayerUniquePtr>& layers);
    [[nodiscard]] size_t getLayerCount () const;
    [[nodiscard]] std::optional<size_t> getLayerAt (int64_t index) const;
    [[nodiscard]] std::optional<size_t> findLayerByName (const std::string& name) const;
    std::optional<size_t> createLayer (
	const Data::JSON::JSON& animation, const Data::JSON::JSON& config, bool autoRemove,
	const Data::Model::Project& project
    );
    bool destroyLayersByName (const std::string& name);
    bool destroyLayer (size_t serial);
    std::vector<PuppetActiveAnimation> takeRemovedLayers ();
    [[nodiscard]] std::vector<std::string> takeFiredEvents ();
    void finishEndedLayers (const std::function<void (size_t)>& dispatch);

    // time: the scene clock the layers step by, frameStep: the frame's step for the physics and ropes
    void updatePose (const glm::mat4& objectWorld, float time, float frameStep, PuppetRootMotionHost* host = nullptr);
    struct PoseChannel;
    [[nodiscard]] std::vector<PuppetLayerSample>
    blendLayers (float dt, PoseChannel& boneChannel, PoseChannel& extraChannel, PuppetRootMotionHost* host);
    void updateMorphWeights (const std::vector<PuppetLayerSample>& samples);
    /** WE for meshes with flag 8: every bone's draw order from MDLS, moved by the layers' v6 tracks */
    void updateDrawOrder (const std::vector<PuppetLayerSample>& samples);
    /** mesh flag 4 */
    void updateBoneAlpha (const std::vector<PuppetLayerSample>& samples);
    /** mesh flag 2 */
    void updateBlendMap (const std::vector<PuppetLayerSample>& samples);
    void updateConstraintWeights (const std::vector<PuppetLayerSample>& samples);
    /** WE for one model layer after its blend, rest is what the layers above leave of it */
    void applyRootMotion (
	PuppetActiveAnimation& layer, const PuppetLayerSample& sample, std::vector<glm::vec3>& positions,
	std::vector<glm::quat>& orientations, float rest, PuppetRootMotionHost& host
    ) const;
    void composePose (
	const std::vector<int>& parents, const std::vector<glm::mat4>& locals, const glm::mat4& objectWorld,
	float frameStep
    );

    [[nodiscard]] bool hasPose () const;
    [[nodiscard]] int findBone (const std::string& name) const;
    /** First attachment point of that name, -1 without one (image/model vtable slot 14) */
    [[nodiscard]] int findAttachment (const std::string& name) const;
    /** An attachment point in model space, its bone's model matrix times the point (slot 15); nothing for an index out
     * of range or before the bones exist */
    [[nodiscard]] std::optional<glm::mat4> attachmentMatrix (int index) const;
    [[nodiscard]] const glm::mat4& getBoneTransform (int bone) const;
    /** first bone box in reverse hit order, name or index */
    [[nodiscard]] std::optional<std::string> imageHitBox (const glm::vec3& origin, const glm::vec3& direction) const;
    /** the box the line enters first, local gets the entry point in its space */
    [[nodiscard]] std::optional<std::string> modelHitBox (
	const glm::vec3& origin, const glm::vec3& direction, const glm::mat4& objectWorld, glm::vec3& local
    ) const;
    [[nodiscard]] std::string hitBoxName (int bone) const;
    void setBoneTransform (int bone, const glm::mat4& transform, const glm::mat4& objectWorld);
    [[nodiscard]] const glm::mat4& getLocalBoneTransform (int bone) const;
    void setLocalBoneTransform (int bone, const glm::mat4& transform, const glm::mat4& objectWorld);
    void applyBonePhysicsImpulse (int bone, const glm::vec3& directional, const glm::vec3& angularDegrees);
    void resetBonePhysics (int bone);
    [[nodiscard]] std::vector<glm::mat4> skinMatrices () const;
    /** union of the visible layers' MDLA v5 boxes, false when none has one */
    [[nodiscard]] bool clipBounds (glm::vec3& min, glm::vec3& max) const;
    [[nodiscard]] size_t getMorphSection () const { return this->morphSection; }

    std::vector<PuppetBone> bones = {};
    std::vector<PuppetAnimationClip> clips = {};
    std::vector<PuppetAttachmentPoint> attachmentPoints = {};
    std::vector<PuppetActiveAnimation> layers = {};
    /** per mesh, rebuilt by every updatePose */
    std::vector<PuppetMorphWeights> morphWeights = {};
    /** models clamp blended layer weights to 0..1, images don't */
    bool morphBlendClamped = true;
    /** mesh flag 4, instance +616 */
    bool boneAlphaEnabled = false;
    std::vector<float> boneAlpha = {};
    /** instance +848, four g_BlendMap rows */
    std::array<float, 16> blendMap = {};
    size_t morphSection = 0;
    /** MDLS v3+ per bone order (instance +496), added to the order of every part of that bone */
    std::vector<int> boneDrawOrder = {};
    /** walked from the end */
    std::vector<int> boneHitOrder = {};
    /** set by the image for a mesh with flag 8: the pose update then keeps drawOrder (instance +640) */
    bool drawOrderEnabled = false;
    std::vector<float> drawOrder = {};
    /** a layer wrote drawOrder this frame, the parts get sorted again */
    bool drawOrderTouched = false;
    std::vector<PuppetExtra> extras = {};
    PuppetIKRig ik = {};
    /** bind pose in model space (P+808) */
    std::vector<glm::mat4> bindModel = {};
    std::vector<glm::mat4> layerImageBindLocal = {};
    /** MDLE0002 locals if any, else MDLS's */
    [[nodiscard]] std::vector<glm::mat4> layerImageBindModel () const;
    /** P+736 */
    std::vector<glm::mat4> extraModel = {};
    bool hasIK = false;
    /** the bones in model space (WE images P+712), starts at the bind pose */
    std::vector<glm::mat4> boneModel = {};
    /** this frame's local matrices (P+784) and scene matrices (P+832), empty until the first update */
    std::vector<glm::mat4> boneLocal = {};
    std::vector<glm::mat4> boneScene = {};
    std::vector<PuppetBonePhysicsState> physicsState = {};
    std::vector<glm::mat4> physicsPreviousScene = {};
    /** P+952 */
    std::vector<PuppetRopeJoint> ropeJoints = {};
    /** puppet +592 */
    std::vector<float> constraintWeights = {};
    PuppetRopeEnvironment ropeEnvironment = {};
    bool hasPhysics = false;
    /** The rest pose isn't the bind pose, the mesh needs skinning even when nothing moves */
    bool hasRestPose = false;
    size_t nextLayerSerial = 0;
    size_t removeLayers (const std::function<bool (const PuppetActiveAnimation&)>& predicate);
    std::vector<PuppetActiveAnimation> removedLayers = {};
    std::vector<std::string> firedEvents = {};
    /** g_Time of the last clock step, so a scene drawn on several outputs steps once per frame */
    float clockTime = -1.0f;
    /** a script wrote bone matrices, the mesh has to be skinned from then on */
    bool poseScripted = false;
    bool poseAnimated = false;
};
}
