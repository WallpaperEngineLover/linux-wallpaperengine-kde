#pragma once

#include "CRenderable.h"
#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Render/Objects/Effects/CPass.h"
#include "WallpaperEngine/Render/Objects/ParticlePath.h"
#include "WallpaperEngine/Render/Objects/ParticleRenderers.h"
#include "WallpaperEngine/Render/Objects/ParticleSphereCollision.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"
#include "WallpaperEngine/Scripting/ScriptableObject.h"

#include "WallpaperEngine/Data/Utils/FloatCompare.h"
#include <array>
#include <deque>
#include <functional>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <vector>

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Data::Model;

namespace WallpaperEngine::Render::Objects {
class CImage;
class PuppetRig;

constexpr uint32_t DEFAULT_MAX_PARTICLES = 1000;
// no installed system has more than 100000, a count a file claims past this would only be an allocation
constexpr uint32_t MAX_PARTICLES = 1000000;
// the vertex data a system may hold (400 MB), a rope trail keeps several quads per particle
constexpr size_t MAX_VERTEX_FLOATS = 100000000;

struct ParticleInstance {
    glm::vec3 position { 0.0f };
    /** Where the particle was when this frame's operators started, collisionquad tests the step in between */
    glm::vec3 previousPosition { 0.0f };
    glm::vec3 checkedPosition { 0.0f };
    glm::vec3 velocity { 0.0f };
    glm::vec3 acceleration { 0.0f };

    glm::vec3 rotation { 0.0f };
    glm::vec3 angularVelocity { 0.0f };
    glm::vec3 angularAcceleration { 0.0f };

    glm::vec3 color { 1.0f };
    float alpha { 1.0f };
    float size { 20.0f };
    float frame { 0.0f };

    float lifetime { 1.0f };
    float age { 0.0f };

    struct {
	glm::vec3 color { 1.0f };
	float alpha { 1.0f };
	float size { 20.0f };
	float lifetime { 1.0f };
    } initial;

    /** Random 0..1 picked at spawn, WE's turbulence operator uses it for the particle's phase and speed */
    float seed { 0.0f };

    struct {
	/** fraction of the path, below 0 until the particle is put on the path */
	float progress { -1.0f };
	/** units per second, percent per second or path fractions per second by the travel mode */
	float speed { 0.0f };
	glm::vec3 point { 0.0f };
	/** mode 1: the path's motion of this frame, or the particle's own velocity while it is added in */
	glm::vec3 velocity { 0.0f };
	uint32_t flags { 0 };
    } path;

    /** Unique per system, eventfollow children find the particle they follow by it (indices shift on compaction) */
    uint32_t id { 0 };
    /** WE's pool slot: the lowest one free at spawn, what orders particles handed to child control points */
    uint32_t slot { 0 };

    bool alive { false };

    [[nodiscard]] float getLifetimePos () const { return lifetime > 0.0f ? (age / lifetime) : 1.0f; }

    // WE kills a particle once lifetime < age, so it is still drawn on the frame it reaches its lifetime
    [[nodiscard]] bool isAlive () const {
	return alive && WallpaperEngine::Data::Utils::isNonZero (lifetime) && !(lifetime < age);
    }
};

struct ControlPointData {
    glm::vec3 position { 0.0f };
    glm::mat3 orientation { 1.0f };
    glm::vec3 offset { 0.0f };
    bool linkMouse { false };
    bool worldSpace { false };
    bool followParent { false };
    /** Flag 8: takes the parent's control point as it is, without moving it into this system's space */
    bool copyUntransformed { false };
    /** Written by a remap component, the engine leaves it alone (WE's loader flag 0x10000) */
    bool remapOutput { false };
    int parentIndex { 0 };
    glm::vec3 velocity { 0.0f };
    /** How far it moved since the last update (wallpaper64.exe keeps last frame's matrix at +64) */
    glm::vec3 movement { 0.0f };
    glm::vec3 previousPosition { 0.0f };
    bool hasPreviousPosition { false };
};

using EmitterFunc = std::function<void (std::vector<ParticleInstance>&, uint32_t&, float)>;

/** An emitter's timers, the runtime part of its record */
struct EmitterClock {
    float delay { 0.0f };
    /** Counts down while > 0, -1 once it ran out */
    float duration { 0.0f };
    float accumulator { 0.0f };
    /** Periodic emitters: > 0 emitting for that long, < 0 waiting */
    float period { 0.0f };
    int emittedInPeriod { 0 };
    uint32_t pendingBurst { 0 };
    bool finished { false };
    /** layerpath: the spot the next sequential particle takes and which way the sequence walks */
    double sequence { 0.0 };
    float sequenceDirection { 1.0f };
};

using InitializerFunc = std::function<void (ParticleInstance&)>;

using OperatorFunc = std::function<
    void (std::vector<ParticleInstance>&, uint32_t, const std::vector<ControlPointData>&, float, float)>;

class CParticle final : public CRenderable, public Scripting::ScriptableObject {
    friend CObject;

public:
    CParticle (Wallpapers::CScene& scene, const Particle& particle);
    ~CParticle () override;

    void noteStats (double milliseconds) const;
    [[nodiscard]] std::optional<std::array<float, 6>> liveBox () const;

    void setup () override;
    void render () override;
    void updateTextures () const override;
    void idleVideoTextures () const override;
    /** before scripts */
    void simulate ();
    void update (float dt);

    [[nodiscard]] const Particle& getParticle () const;

    [[nodiscard]] const float& getBrightness () const override;
    [[nodiscard]] const float& getUserAlpha () const override;
    [[nodiscard]] const float& getAlpha () const override;
    [[nodiscard]] const glm::vec3& getColor () const override;
    [[nodiscard]] const glm::vec4& getColor4 () const override;
    [[nodiscard]] const glm::vec3& getCompositeColor () const override;
    [[nodiscard]] bool isPlaying () const override;
    void applyPlayback (Playback playback) override;
    /** IParticleSystem.emitParticles: every emitter spawns count more right away, 0 is one */
    void emitParticles (int count);
    /** Emitter clocks finished or running again, static children too */
    void finishEmitters ();
    void resumeEmitters ();

    // IParticleSystemInstance (instance override at +1912) beyond the scene's instanceoverride: colorn
    // -1 and control point x FLT_MAX until written; angle picks controlpointangleN
    [[nodiscard]] glm::vec3 getInstanceColor () const;
    void setInstanceColor (const glm::vec3& color);
    [[nodiscard]] glm::vec3 getInstanceControlPoint (size_t index, bool angle) const;
    void setInstanceControlPoint (size_t index, bool angle, const glm::vec3& value);

protected:
    void setupEmitters ();
    void setupInitializers ();
    void setupOperators ();

    EmitterFunc createBoxEmitter (const ParticleEmitter& emitter);
    EmitterFunc createSphereEmitter (const ParticleEmitter& emitter);
    uint32_t emitCount (EmitterClock& clock, const ParticleEmitter& emitter, float dt);
    void advanceEmitterPeriod (EmitterClock& clock, const ParticleEmitter& emitter, float dt, float& emitRate);
    static uint32_t accumulateEmission (
	EmitterClock& clock, const ParticleEmitter& emitter, float emitRate, float dt, uint32_t toEmit, int maxPerPeriod
    );
    static void advanceEmitterLifetime (EmitterClock& clock, const ParticleEmitter& emitter, float rate, float dt);
    [[nodiscard]] int emitterControlPoint (const ParticleEmitter& emitter) const;
    [[nodiscard]] const ControlPointData* controlPointAt (int index) const;
    void startSpawn (ParticleInstance& p, const glm::vec3& color, float lifetime);
    void placeSpawn (
	ParticleInstance& p, const ControlPointData* cp, int controlPointIndex, const glm::vec3& origin,
	glm::vec3& offset
    );

    [[nodiscard]] float
    sampleAudio (int mode, const glm::vec2& bounds, float exponent, int frequencyStart, int frequencyEnd) const;

    InitializerFunc createColorRandomInitializer (const ColorRandomInitializer& init);
    InitializerFunc createSizeRandomInitializer (const SizeRandomInitializer& init);
    InitializerFunc createAlphaRandomInitializer (const AlphaRandomInitializer& init);
    InitializerFunc createLifetimeRandomInitializer (const LifetimeRandomInitializer& init);
    InitializerFunc createVelocityRandomInitializer (const VelocityRandomInitializer& init);
    InitializerFunc createRotationRandomInitializer (const RotationRandomInitializer& init);
    InitializerFunc createAngularVelocityRandomInitializer (const AngularVelocityRandomInitializer& init);
    InitializerFunc createTurbulentVelocityRandomInitializer (const TurbulentVelocityRandomInitializer& init);
    InitializerFunc
    createMapSequenceAroundControlPointInitializer (const MapSequenceAroundControlPointInitializer& init);
    InitializerFunc createInheritInitialValueFromEventInitializer (const InheritInitialValueFromEventInitializer& init);
    InitializerFunc createInheritControlPointVelocityInitializer (const InheritControlPointVelocityInitializer& init);
    InitializerFunc createHsvColorRandomInitializer (const HsvColorRandomInitializer& init);
    InitializerFunc createColorListInitializer (const ColorListInitializer& init);
    InitializerFunc createPositionOffsetRandomInitializer (const PositionOffsetRandomInitializer& init);
    InitializerFunc
    createMapSequenceBetweenControlPointsInitializer (const MapSequenceBetweenControlPointsInitializer& init);
    InitializerFunc createRemapInitialValueInitializer (const RemapInitialValueInitializer& init);
    [[nodiscard]] glm::vec3 remapInitialValue (
	const ParticleRemap& remap, const glm::vec3& inputRange, const glm::vec3& outputRange, ParticleInstance& p
    );
    void remapStoreInitial (const ParticleRemap& remap, ParticleInstance& p, const glm::vec3& value);

    OperatorFunc createMovementOperator (const MovementOperator& op);
    OperatorFunc createCursorAttractOperator (const ControlPointAttractOperator& op);
    /** nullptr when flag 0x10 of the particle or the operator takes it off the instance's speed */
    [[nodiscard]] DynamicValue* speedOverride (uint32_t overrideFlags) const {
	return ((m_particle.flags | overrideFlags) & 0x10) == 0 ? m_particle.instanceOverride.speed->value.get ()
								: nullptr;
    }
    OperatorFunc createMovementPathOperator (const MovementPathOperator& op);
    OperatorFunc createForcePathOperator (const ForcePathOperator& op);
    EmitterFunc createLayerPathEmitter (const ParticleEmitter& emitter);

    [[nodiscard]] std::optional<ParticlePath::Frame> pathFrame () const;
    /** what WE's spawn does for movementpath after the initializers; progress is NaN unless layerpath picked one */
    void startPathState (ParticleInstance& p, float progress);
    /** what every emitter ends a particle's spawn with */
    void finishSpawn (ParticleInstance& p, uint32_t& count, float progress = std::numeric_limits<float>::quiet_NaN ());
    static bool attachToPath (
	ParticleInstance& p, const MovementPathOperator& op, const ParticlePath::Frame& frame, float low, float high
    );
    /** mode 1: the operators before and after the others that keep the path's motion out of their velocity */
    static OperatorFunc createMovementPathHold ();
    static OperatorFunc createMovementPathRelease ();
    OperatorFunc createAngularMovementOperator (const AngularMovementOperator& op);
    OperatorFunc createAlphaFadeOperator (const AlphaFadeOperator& op);
    OperatorFunc createSizeChangeOperator (const SizeChangeOperator& op);
    OperatorFunc createAlphaChangeOperator (const AlphaChangeOperator& op);
    OperatorFunc createColorChangeOperator (const ColorChangeOperator& op);
    OperatorFunc createTurbulenceOperator (const TurbulenceOperator& op);
    OperatorFunc createVortexOperator (const VortexOperator& op);
    OperatorFunc createControlPointAttractOperator (const ControlPointAttractOperator& op);
    OperatorFunc createOscillateAlphaOperator (const OscillateAlphaOperator& op);
    OperatorFunc createOscillateSizeOperator (const OscillateSizeOperator& op);
    OperatorFunc createOscillatePositionOperator (const OscillatePositionOperator& op);
    OperatorFunc createInheritValueFromEventOperator (const InheritValueFromEventOperator& op);
    OperatorFunc createCapVelocityOperator (const CapVelocityOperator& op);
    OperatorFunc createBoidsOperator (const BoidsOperator& op);
    OperatorFunc createRemapValueOperator (const RemapValueOperator& op);
    OperatorFunc createMaintainDistanceToControlPointOperator (const MaintainDistanceToControlPointOperator& op);
    static OperatorFunc
    createMaintainDistanceBetweenControlPointsOperator (const MaintainDistanceBetweenControlPointsOperator& op);
    OperatorFunc createReduceMovementNearControlPointOperator (const ReduceMovementNearControlPointOperator& op);
    OperatorFunc createCollisionOperator (const CollisionOperator& op);

    /** A remap input as wallpaper64.exe reads it during the simulation, in its y-up space */
    [[nodiscard]] glm::vec3 remapOperatorInput (const ParticleRemap& remap, const ParticleInstance& p) const;
    /** The same for remapinitialvalue, which reads the particle's base values */
    [[nodiscard]] glm::vec3 remapInitialInput (const ParticleRemap& remap, ParticleInstance& p);
    [[nodiscard]] glm::vec3 remapLayerOrigin () const;
    [[nodiscard]] glm::mat4 localControlPointMatrix (size_t index) const;
    /** Operators scale some forces by how long frames take: dt * min(1, 0.025 / frame time)^0.7 */
    [[nodiscard]] float frameScaledDelta (float dt) const;
    [[nodiscard]] int frameRateSetting () const;
    /** wallpaper64.exe's time since the layer became visible (+1904), the remap input layertime */
    [[nodiscard]] float layerTime () const;

    /** the vertices the renderers of one kind share, built once a frame */
    struct RendererGeometry {
	std::vector<float> vertices;
	GLuint vbo { 0 };
	GLuint ebo { 0 };
	/** what glDraw gets: the indices of the quads, or points for a geometry shader */
	GLsizei count { 0 };
	bool points { false };
    };
    struct RendererDraw {
	ParticleDetail::RendererPlan plan;
	RendererGeometry& geometry;
	std::unique_ptr<ImageEffectPassOverride> passOverride;
	std::unique_ptr<Effects::CPass> pass;
	GLuint vao { 0 };
	GLint previousVao { 0 };
    };
    void renderParticles ();
    void buildSprites ();
    static void uploadGeometry (RendererGeometry& geometry, uint32_t vertices, int floatsPerVertex);
    /** REFRACT: fills the _rt_FullFrameBuffer copy, like WE's copy of the bound target */
    void copyRefractSource () const;
    /** The copies of this system and of its children, taken before anything of the object is drawn (a refract child
     * never sees what its parent drew first: in live WE the dripping water preset's refract ribbons cover the parent's)
     */
    void copyRefractSources () const;
    void buildRopeTrail ();
    void buildRopeSegments ();

    [[nodiscard]] std::vector<SphereCollision::Capsule> collisionCapsules (int index) const;
    [[nodiscard]] glm::mat4 worldToParticles () const;
    [[nodiscard]] const CObject* componentDependency (const char* type, int index) const;
    /** the layer's own system, child systems share its pause, its time and what it is connected to */
    [[nodiscard]] const CParticle& root () const;

    struct ImagePixel {
	uint8_t r = 0, g = 0, b = 0;
	int16_t x = 0, y = 0;
	uint8_t bone = 0xFF;
    };
    struct ImageEmitter {
	int index = 0;
	std::vector<ImagePixel> pixels;
	bool flagged { false };
	bool requested { false };
	uint32_t requestFrame { 0 };
	/** 0 nothing, 1 downsampled into staging, 2 pixels ready */
	int stage { 0 };
	std::vector<ImagePixel> staged;
	glm::ivec2 size { 0 };
	glm::ivec2 stagedSize { 0 };
	float refreshTimer { 0.0f };
	glm::mat4 world { 1.0f };
	glm::mat4 previousWorld { 1.0f };
	std::shared_ptr<const TextureProvider> mask;
	std::vector<glm::mat4> boneInverseBind;
    };
    std::vector<ImageEmitter> m_imageEmitters;
    EmitterFunc createImageEmitter (const ParticleEmitter& emitter);
    bool readImagePixels (ImageEmitter& state, const CObject& layer);
    // flag 0x20000 re-reads the picture every second
    static void tickImageRefresh (ImageEmitter& state, const ParticleEmitter& emitter, float dt);
    void emitImagePixels (
	ImageEmitter& state, const ParticleEmitter& emitter, uint32_t toEmit, const CImage* image,
	std::vector<ParticleInstance>& particles, uint32_t& count
    );
    static void downsampleLayerBuffer (ImageEmitter& state, const CFBO& buffer);
    static void assignImagePixelBones (ImageEmitter& state, const PuppetRig& rig);
    OperatorFunc createCollisionModelOperator (const CollisionOperator& op);
    OperatorFunc createStaticCollisionOperator (const CollisionOperator& op);
    int m_collisionModels { 0 };
    int m_staticCollisionModels { 0 };
    /** WE 2.9 ops 51 / 52: the cursor attract marks the particles it moved (a bit each, groups of four) for the
     *  precision sliced static collision */
    bool m_markAttractMoves { false };
    std::vector<uint8_t> m_attractMoved;
    double m_attractMarkTime { -1.0 };
    /** the marks count only in the frame they were made (WE: no 51 / 52 this run, no list) */
    [[nodiscard]] bool attractMoved (uint32_t index) const;
    [[nodiscard]] bool anyAttractMoved () const;
    [[nodiscard]] std::pair<float, float> ropeUVLayout () const;
    void allocateGeometry ();
    void setupPasses ();
    void setupPass (RendererDraw& draw, const MaterialPass& firstPass);
    [[nodiscard]] std::unique_ptr<ImageEffectPassOverride> passOverrideFor (const RendererDraw& draw) const;
    void setupRefractCopy ();
    static void setupRopeAttributes (GLuint program);
    static void setupSpriteAttributes (GLuint program);
    void addParticleUniforms (Effects::CPass& pass);
    void updateMatrices ();
    void updateParticleViewProjection ();
    /** g_OrientationForward/Right/Up from the renderer's orientation */
    void updateOrientation (const ParticleRenderer& renderer);
    void updateRenderVar0 (const ParticleDetail::RendererPlan& plan);
    void updateRenderVar1 ();

    void prewarm (double now);
    void draw (const glm::mat4& base);

    /** The object's transform (origin, parallax, angles, scale), what WE keeps at +928 for top level systems */
    [[nodiscard]] glm::mat4 objectMatrix () const;
    /** WE's world to the camera's space: the 2D scene space, identity in 3D */
    [[nodiscard]] glm::mat4 sceneMatrix () const;
    [[nodiscard]] bool isShown () const;
    /** The matrix stack top WE simulates this system with */
    void updateFrame ();
    void updateControlPoints ();
    [[nodiscard]] DynamicValue* emitterCountOverride () const;
    /** whether the instanceoverride color applies, and how */
    void refreshColorOverride ();
    void ageAndCompactParticles (float dt);
    void moveControlPoints (float dt);
    void resetFromSpawnValues ();
    void updateSpriteFrames ();
    void pushTrailHistory (float dt);
    [[nodiscard]] glm::mat4 eventPlacement (const ParticleChild& child, const glm::vec3& position) const;

    CParticle (CParticle& parent, const ParticleChild& child);
    void setupChildren ();
    void updateChildren (float dt);
    void spawnEventChildren (ParticleChildType type, const ParticleInstance& particle, bool alive);
    void clearEventChildren ();
    void placeChild (const glm::mat4& placement);
    [[nodiscard]] const ParticleInstance* findParticle (uint32_t id) const;
    void passControlPoints (CParticle& child, const ParticleChild& definition) const;
    void restart ();
    /** timers, sequences and emitters back to their start, particles are kept */
    void restartEmission ();
    void startEmitterPeriod ();
    [[nodiscard]] bool isFinished () const;
    [[nodiscard]] bool emittersExhausted () const;

private:
    const Particle& m_particle;

    std::vector<ParticleInstance> m_particles;
    uint32_t m_particleCount { 0 };
    uint32_t m_maxParticles { DEFAULT_MAX_PARTICLES };

    std::vector<EmitterFunc> m_emitters;
    std::vector<InitializerFunc> m_initializers;
    std::vector<OperatorFunc> m_operators;

    std::vector<ControlPointData> m_controlPoints;

    double m_time { 0.0 };
    bool m_prewarmed { false };

    // Mouse-linked systems run on unscaled real time so cursor trails track 1:1 regardless of --speed
    bool m_hasMouseControlPoint { false };

    ParticleDetail::RenderersPlan m_plan;
    RendererGeometry m_sprites;
    RendererGeometry m_rope;
    RendererGeometry m_ropeTrail;
    std::shared_ptr<FBOProvider> m_passFBOProvider;
    TextureMap m_passBinds;
    /** one per renderer of the file, their callbacks keep references */
    std::deque<RendererDraw> m_draws;

    bool m_hasRefract { false };
    std::shared_ptr<CFBO> m_refractFBO;

    glm::mat4 m_modelMatrix { 1.0f };
    glm::mat4 m_worldModelMatrix { 1.0f };
    glm::mat4 m_modelMatrixInverse { 1.0f };
    glm::mat4 m_mvpMatrix { 1.0f };
    glm::mat4 m_mvpMatrixInverse { 1.0f };
    glm::mat4 m_viewProjectionMatrix { 1.0f };
    glm::vec3 m_orientationUp { 0.0f, 1.0f, 0.0f };
    glm::vec3 m_orientationRight { 1.0f, 0.0f, 0.0f };
    glm::vec3 m_orientationForward { 0.0f, 0.0f, 1.0f };
    glm::vec3 m_viewUp { 0.0f, 1.0f, 0.0f };
    glm::vec3 m_viewRight { 1.0f, 0.0f, 0.0f };
    glm::vec3 m_eyePosition { 0.0f, 0.0f, 1000.0f };
    glm::vec4 m_renderVar0 { 0.0f };
    glm::vec4 m_renderVar1 { 0.0f };

    int m_spritesheetFrames { 0 };
    bool m_randomFrame = false;
    [[nodiscard]] float dayFraction () const;
    mutable uint32_t m_dayFractionFrame = ~0u;
    mutable float m_dayFraction = 0.0f;
    std::vector<ParticleInstance*> m_boidSlots;
    std::vector<uint8_t> m_boidAlive;

    float m_overbright { 1.0f };
    float m_refractAmount { 0.05f };

    glm::vec4 m_nearFadePlane { 0.0f, 0.0f, 0.0f, 1.0f };
    /** the first emitter rate and the first lifetimerandom mean that are not 0, read at load (2.9 rope UV length) */
    float m_ropeEmitterRate { 0.0f };
    float m_ropeMeanLifetime { 0.0f };
    uint32_t m_ropeDeaths { 0 };
    std::vector<glm::vec3> m_trailHistory;
    std::vector<uint16_t> m_trailCount;
    std::vector<uint16_t> m_trailScroll;
    /** Counts down to the next history push, WE starts it at 0 so the first update pushes */
    float m_trailTimer { 0.0f };
    float m_trailInterval { 1.0f };

    static constexpr int SPRITE_FLOATS_PER_VERTEX = 17;
    static constexpr int ROPE_FLOATS_PER_VERTEX = 26;

    std::mt19937 m_rng;
    /** for the "randomframe" pictures alone, so picking one leaves everything else a system draws as it is */
    std::mt19937 m_frameRng;
    /** the system's movementpath operator, its spawn state is set up after the initializers */
    const MovementPathOperator* m_movementPath = nullptr;
    bool m_firstHalfStep = false;
    /** Only drawn when an operator needs it, so systems without one keep the same random sequence */
    bool m_usesParticleSeed = false;

    bool m_initialized { false };

    struct EventChildSlot {
	const ParticleChild* child = nullptr;
	std::vector<std::unique_ptr<CParticle>> active;
	std::vector<std::unique_ptr<CParticle>> pool;
	/** it could not be set up, nothing spawns from it any more */
	bool broken = false;
    };

    CParticle* m_parent { nullptr };
    const ParticleChild* m_childDefinition { nullptr };
    /**
     * WE's +928 matrix. Top level: the object's transform. Static children: the child transform. Event children:
     * the spawning particle's position and the child transform, in the parent's space or the world (eventPlacement)
     */
    glm::mat4 m_placement { 1.0f };
    glm::mat4 m_frame { 1.0f };
    bool m_worldSpace { false };
    [[nodiscard]] float distanceToCamera (const glm::vec3& position) const;
    glm::mat3 m_emitOrientation { 1.0f };
    std::optional<uint32_t> m_eventId;
    ParticleInstance m_eventParticle;
    bool m_hasEventParticle { false };
    bool m_following { false };
    bool m_emissionStopped { false };
    /** Particles emitParticles  adds to what each emitter spawns, WE's count argument */
    uint32_t m_forcedEmission { 0 };
    bool m_scriptColor { false };
    std::array<std::optional<glm::vec3>, 8> m_scriptControlPoints {};
    std::array<std::optional<glm::vec3>, 8> m_scriptControlPointAngles {};

    void registerNewParticles (uint32_t firstNew);
    /** Child systems inherit the root's pause (wallpaper64.exe copies +0x3F7 down) */
    [[nodiscard]] bool emissionPaused () const;
    std::vector<EmitterClock> m_emitterClocks;

    /** Where a mapsequence initializer is in its sequence, WE keeps it in the initializer's record (+4, +8) */
    struct SequenceCounter {
	float step = 0.0f;
	float sequence { 0.0f };
	/** Starts over with every new emitter period (flag 0x20 between two control points, 2 around one) */
	bool periodReset { false };
    };
    std::deque<SequenceCounter> m_sequences;

    std::vector<std::unique_ptr<CParticle>> m_staticChildren;
    std::vector<EventChildSlot> m_eventChildren;
    bool m_hasBirthEvents { false };
    bool m_hasDeathEvents { false };
    /** No events while prewarming, like WE */
    bool m_prewarming { false };
    uint32_t m_nextParticleId { 0 };
    std::vector<uint8_t> m_slotUsed;
    std::vector<uint32_t> m_births;
    std::vector<ParticleInstance> m_deaths;

    /** Slots handed out since the last restart, wallpaper64.exe's particle count (+832), the boids sample stride */
    uint32_t m_slotExtent { 0 };
    /**
     * wallpaper64.exe never clears a dead pool slot: movement keeps integrating it and boids still reads it as a
     * neighbor (see createBoidsOperator). Kept per slot for systems with boids, the only operator that reads others
     */
    std::vector<ParticleInstance> m_ghosts;
    std::vector<uint8_t> m_ghostUsed;
    bool m_hasBoids { false };
    /** wallpaper64.exe +1008: simulated time since the system started, the remapinitialvalue particlesystemtime */
    double m_systemTime { 0.0 };
    double m_layerTime { 0.0 };
    FrameClock m_realClock;
    struct ColorOverride {
	/** override color given and further than 0.9/255 from the particle file's reference color */
	bool active = false;
	/** spawn color every particle starts from, the override color itself only in tint mode */
	glm::vec3 tint = glm::vec3 (1.0f);
	glm::vec3 hsv = glm::vec3 (0.0f);
	glm::vec3 shift = glm::vec3 (0.0f);
    };
    ColorOverride m_colorOverride {};
    /** System flag 2 in wallpaper64.exe: angularvelocityrandom or angularmovement, angular speed means something */
    bool m_hasAngularVelocity { false };
    /** WE restores these from the spawn values before the operators when a remapvalue writes them */
    bool m_resetSizeFromBase { true };
    bool m_resetAlphaFromBase { false };
    bool m_resetColorFromBase { false };
    bool m_tracksPreviousPosition { false };
};
}
