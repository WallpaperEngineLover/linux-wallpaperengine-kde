#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "DynamicValue.h"
#include "Effect.h"
#include "Material.h"
#include "Model.h"
#include "Path.h"
#include "PropertyAnimation.h"
#include "Types.h"
#include "UserSetting.h"
#include "WallpaperEngine/Data/Utils/TypeCaster.h"
#include <memory>

namespace WallpaperEngine::Data::Model {
using namespace WallpaperEngine::Data::Utils;

/** A 2.7+ particle dependency record: the object a component of the given type reads */
struct ObjectComponentDependency {
    int id;
    std::string type;
    int index;
    /** emitterimage: its red channel scales the layer's alpha before pixels are picked */
    std::string mask;
};

struct ObjectData {
    int id = 0;
    std::string name;
    std::vector<int> dependencies;
    std::vector<ObjectComponentDependency> componentDependencies;
    mutable std::optional<int> parent;
    mutable std::optional<std::string> attachment;
    // scene.json "sortorder", lower draws first; the array position otherwise
    std::optional<int> sortOrder;
    /** object +292, 0 unless set */
    UserSettingUniquePtr sortOrderValue;
    UserSettingUniquePtr origin;
    UserSettingUniquePtr groupScale;
    UserSettingUniquePtr groupAngles;
    UserSettingUniquePtr visible;
    UserSettingUniquePtr groupParallaxDepth;
    UserSettingUniquePtr solid;
    UserSettingUniquePtr disablePropagation;
    // perspective camera in 2D scenes (perspectiveoverridefov), only the object's own flag counts
    UserSettingUniquePtr perspective;
    /** Drawn into the planar reflection (_rt_Reflection), only a JSON false turns it off */
    bool reflected = true;
    /** WE 2.9: the path object this one follows instead of its parent, where along it and whether it turns with it */
    std::optional<int> pathSource;
    /** flag 0x10000: only then the path (pathsource, else a path parent) moves the object */
    UserSettingUniquePtr pathFollow;
    UserSettingUniquePtr pathProgress;
    UserSettingUniquePtr pathAlign;
    mutable std::shared_ptr<const PathData> path;
    std::vector<PathValue> pathValues;
    /** "pathquality": 0 low, 1 normal, 2 high, how finely the curve is cut into samples */
    UserSettingUniquePtr pathQuality;
};

class Object : public TypeCaster, public ObjectData {
public:
    explicit Object (ObjectData data) noexcept : TypeCaster (), ObjectData (std::move (data)) { };
    ~Object () override = default;

    /** The JSON the object was created from without its "id" (object +432 in WE), thisScene.getInitialLayerConfig */
    std::string initialConfig;
};

struct ImageEffectPassOverride {
    int id {};
    ComboMap combos;
    ShaderConstantMap constants;
    TextureMap textures;
    TextureMap usertextures;
    std::optional<std::string> shaderOverride;
};

struct ImageEffect {
    int id;
    std::string name;
    UserSettingUniquePtr visible;
    ComboMap combos;
    std::vector<ImageEffectPassOverrideUniquePtr> passOverrides;
    EffectUniquePtr effect;
};

struct ImageAnimationLayer {
    int id = 0;
    /** Editor label only, the clip is picked by "animation" (the clip id in the puppet .mdl) */
    std::string name;
    UserSettingUniquePtr rate;
    UserSettingUniquePtr visible;
    UserSettingUniquePtr blend;
    UserSettingUniquePtr animation;
    /** adds its difference from the rest pose instead of blending towards the clip's pose */
    bool additive = false;
    /** fade the weight in from the start / out towards the end over blendTime seconds */
    bool blendIn = false;
    bool blendOut = false;
    float blendTime = 0.5f;
    /** insert after the last non-additive layer instead of at the end */
    bool autosort = false;
    std::optional<int64_t> index = std::nullopt;
    /** WE 2.9: a layer plays exactly one of animation, blendanimation (a 1D / 2D blend of the model) and statemachine
     */
    bool hasAnimation = false;
    std::optional<uint64_t> blendAnimation = std::nullopt;
    std::optional<uint64_t> stateMachine = std::nullopt;
    /** the machine's target to start in by id, the machine's default target without one */
    std::optional<uint64_t> target = std::nullopt;
    /** "target" or "parameters" hold something WE refuses the layer for */
    bool malformed = false;
    std::vector<std::pair<uint64_t, float>> parameters = {};
};

enum ImageAlignment {
    ImageAlignment_Center = 0,
    ImageAlignment_Top = 1,
    ImageAlignment_Bottom = 2,
    ImageAlignment_Left = 4,
    ImageAlignment_Right = 8,
};

/** Only read by scripts (property table) */
struct RenderableSettings {
    UserSettingUniquePtr ledSource;
    UserSettingUniquePtr noInterpolation;
    UserSettingUniquePtr clampUVs;
    UserSettingUniquePtr clampU;
    UserSettingUniquePtr clampV;
    UserSettingUniquePtr castShadow;
};

struct PathDeformData {
    UserSettingUniquePtr enabled;
    std::optional<int> source;
    /** images: 0 fitted along the path, 1 to the progress, 2 the whole path revealed by the progress; texts: 3 glyph by
     * glyph, 4 word by word */
    UserSettingUniquePtr mode;
    /** 1 faces the camera */
    UserSettingUniquePtr orientation;
    UserSettingUniquePtr progress;
    UserSettingUniquePtr alignStart;
    UserSettingUniquePtr alignEnd;
    UserSettingUniquePtr width;
    UserSettingUniquePtr length;
    UserSettingUniquePtr feather;
    UserSettingUniquePtr align;
};

struct ImageData {
    UserSettingUniquePtr scale;
    UserSettingUniquePtr angles;
    UserSettingUniquePtr alpha;
    UserSettingUniquePtr color;
    uint32_t alignment = 0;
    /** the alignment name, scripts may change it (ILayer.alignment, 2.8.42) */
    UserSettingUniquePtr alignmentName;
    /** In pixels */
    glm::vec2 size;
    UserSettingUniquePtr parallaxDepth;
    UserSettingUniquePtr colorBlendMode;
    UserSettingUniquePtr brightness;
    bool clampUVs = false;
    UserSettingUniquePtr copyBackground;
    RenderableSettings renderable;
    /** WE 2.9: how far a puppet's bones stand out of the layer for its shadows, times the smaller model side */
    UserSettingUniquePtr puppetShadowDepth;
    ModelUniquePtr model;
    std::vector<ImageEffectUniquePtr> effects;
    std::vector<ImageAnimationLayerUniquePtr> animationLayers;
    // "shape": "quad": no image, only its last effect drawn onto the scene on a square of the scene height (2.8.42
    // shape class)
    bool shape = false;
    PathDeformData pathDeform;
};

class Image : public Object, public ImageData {
public:
    explicit Image (ObjectData data, ImageData imageData) noexcept :
	Object (std::move (data)), ImageData (std::move (imageData)) { };
    ~Image () override = default;
};

enum SoundPlaybackMode { PlaybackMode_Single = 0, PlaybackMode_Loop = 1, PlaybackMode_Random = 2 };

struct SoundData {
    SoundPlaybackMode playbackmode;
    std::vector<std::string> sounds;
    UserSettingUniquePtr volume;
    UserSettingUniquePtr startsilent;
    UserSettingUniquePtr mintime;
    UserSettingUniquePtr maxtime;
    /** AL_ROLLOFF_FACTOR / AL_REFERENCE_DISTANCE of spatialized sounds */
    UserSettingUniquePtr attenuation;
    UserSettingUniquePtr mindistance;
    UserSettingUniquePtr spatialization;
    UserSettingUniquePtr muteineditor;
};

class Sound : public Object, public SoundData {
public:
    explicit Sound (ObjectData data, SoundData soundData) noexcept :
	Object (std::move (data)), SoundData (std::move (soundData)) { };
    ~Sound () override = default;
};

struct ParticleControlPoint {
    int id;
    /**
     * 1 follows the cursor, 2 offset is in world space, 4 follows the parent system's control point parentControlPoint,
     * 8 (with 4) copies that control point as it is instead of moving it into this system's space
     */
    uint32_t flags;
    glm::vec3 offset;
    bool lockToPointer;
    int parentControlPoint;
};

struct ParticleEmitter {
    int id {};
    std::string name;
    /** null when not set, the defaults depend on the scene being 2D or 3D */
    std::optional<glm::vec3> directions;
    glm::vec3 distanceMin {};
    std::optional<glm::vec3> distanceMax;
    glm::vec3 origin {};
    glm::vec3 sign {};
    uint32_t instantaneous {};
    float speedMin {};
    float speedMax {};
    float rate {};
    int controlPoint {};
    uint32_t flags {};
    float cone {};
    float delay {};
    float duration {};
    glm::vec2 audioProcessingBounds {};
    float audioProcessingExponent {};
    int audioProcessingFrequencyStart {};
    int audioProcessingFrequencyEnd {};
    int audioProcessingMode {};
    float minPeriodicDelay {};
    float maxPeriodicDelay {};
    float minPeriodicDuration {};
    float maxPeriodicDuration {};
    int maxToEmitPerPeriod {};
    /** layerimage: random offset added to the pixel's position with flags 0x80000, null when not set (2D and 3D
     *  defaults differ) */
    std::optional<glm::vec3> offsetMin;
    std::optional<glm::vec3> offsetMax;
    /** WE 2.9 layerpath: the stretch of the path particles start on (0..1) */
    float pathStart = 0.0f;
    float pathEnd = 1.0f;
    /** random placement: random ^ exponent, sequential placement: steps over sequencecount spots */
    float pathExponent = 1.0f;
    float sequenceCount = 32.0f;
    bool sequential = false;
    /** limitbehavior "mirror": the sequence walks back and forth instead of starting over */
    bool sequenceMirror = false;
    /** start velocity in the path's frame: x along the tangent, y to its side, z out of the path's plane */
    glm::vec3 pathDirection { 1.0f, 0.0f, 0.0f };
};

class ParticleInitializerBase : public TypeCaster {
public:
    ~ParticleInitializerBase () override = default;
    /** "disabledinstanceoverrides" as the particle flags that switch the same override off for the whole system */
    uint32_t overrideFlags = 0;
};

class ColorRandomInitializer : public ParticleInitializerBase {
public:
    ColorRandomInitializer (UserSettingUniquePtr min, UserSettingUniquePtr max, UserSettingUniquePtr exponent) :
	min (std::move (min)), max (std::move (max)), exponent (std::move (exponent)) { }
    UserSettingUniquePtr min;
    UserSettingUniquePtr max;
    UserSettingUniquePtr exponent;
};

class SizeRandomInitializer : public ParticleInitializerBase {
public:
    SizeRandomInitializer (UserSettingUniquePtr min, UserSettingUniquePtr max, UserSettingUniquePtr exponent) :
	min (std::move (min)), max (std::move (max)), exponent (std::move (exponent)) { }
    UserSettingUniquePtr min;
    UserSettingUniquePtr max;
    UserSettingUniquePtr exponent;
};

class AlphaRandomInitializer : public ParticleInitializerBase {
public:
    AlphaRandomInitializer (UserSettingUniquePtr min, UserSettingUniquePtr max, UserSettingUniquePtr exponent) :
	min (std::move (min)), max (std::move (max)), exponent (std::move (exponent)) { }
    UserSettingUniquePtr min;
    UserSettingUniquePtr max;
    /** min + random ^ exponent * (max - min) */
    UserSettingUniquePtr exponent;
};

class LifetimeRandomInitializer : public ParticleInitializerBase {
public:
    LifetimeRandomInitializer (UserSettingUniquePtr min, UserSettingUniquePtr max, UserSettingUniquePtr exponent) :
	min (std::move (min)), max (std::move (max)), exponent (std::move (exponent)) { }
    UserSettingUniquePtr min;
    UserSettingUniquePtr max;
    UserSettingUniquePtr exponent;
};

class VelocityRandomInitializer : public ParticleInitializerBase {
public:
    VelocityRandomInitializer (UserSettingUniquePtr min, UserSettingUniquePtr max, UserSettingUniquePtr exponent) :
	min (std::move (min)), max (std::move (max)), exponent (std::move (exponent)) { }
    /** null when not set, the default depends on the scene being 2D or 3D */
    UserSettingUniquePtr min;
    UserSettingUniquePtr max;
    UserSettingUniquePtr exponent;
};

class RotationRandomInitializer : public ParticleInitializerBase {
public:
    RotationRandomInitializer (UserSettingUniquePtr min, UserSettingUniquePtr max, UserSettingUniquePtr exponent) :
	min (std::move (min)), max (std::move (max)), exponent (std::move (exponent)) { }
    UserSettingUniquePtr min;
    UserSettingUniquePtr max;
    UserSettingUniquePtr exponent;
};

class AngularVelocityRandomInitializer : public ParticleInitializerBase {
public:
    AngularVelocityRandomInitializer (
	UserSettingUniquePtr min, UserSettingUniquePtr max, UserSettingUniquePtr exponent
    ) : min (std::move (min)), max (std::move (max)), exponent (std::move (exponent)) { }
    UserSettingUniquePtr min;
    UserSettingUniquePtr max;
    UserSettingUniquePtr exponent;
};

class TurbulentVelocityRandomInitializer : public ParticleInitializerBase {
public:
    TurbulentVelocityRandomInitializer (
	UserSettingUniquePtr speedMin, UserSettingUniquePtr speedMax, UserSettingUniquePtr scale,
	UserSettingUniquePtr offset, UserSettingUniquePtr forward, UserSettingUniquePtr timeScale,
	UserSettingUniquePtr phaseMin, UserSettingUniquePtr phaseMax, UserSettingUniquePtr right,
	UserSettingUniquePtr audioProcessingMode, UserSettingUniquePtr audioProcessingBounds,
	UserSettingUniquePtr audioProcessingExponent, UserSettingUniquePtr audioProcessingFrequencyStart,
	UserSettingUniquePtr audioProcessingFrequencyEnd
    ) :
	speedMin (std::move (speedMin)), speedMax (std::move (speedMax)), scale (std::move (scale)),
	offset (std::move (offset)), forward (std::move (forward)), timeScale (std::move (timeScale)),
	phaseMin (std::move (phaseMin)), phaseMax (std::move (phaseMax)), right (std::move (right)),
	audioProcessingMode (std::move (audioProcessingMode)),
	audioProcessingBounds (std::move (audioProcessingBounds)),
	audioProcessingExponent (std::move (audioProcessingExponent)),
	audioProcessingFrequencyStart (std::move (audioProcessingFrequencyStart)),
	audioProcessingFrequencyEnd (std::move (audioProcessingFrequencyEnd)) { }
    UserSettingUniquePtr speedMin;
    UserSettingUniquePtr speedMax;
    UserSettingUniquePtr scale;
    UserSettingUniquePtr offset;
    UserSettingUniquePtr forward;
    UserSettingUniquePtr timeScale;
    UserSettingUniquePtr phaseMin;
    UserSettingUniquePtr phaseMax;
    UserSettingUniquePtr right;
    UserSettingUniquePtr audioProcessingMode;
    UserSettingUniquePtr audioProcessingBounds;
    UserSettingUniquePtr audioProcessingExponent;
    UserSettingUniquePtr audioProcessingFrequencyStart;
    UserSettingUniquePtr audioProcessingFrequencyEnd;
};

class MapSequenceAroundControlPointInitializer : public ParticleInitializerBase {
public:
    MapSequenceAroundControlPointInitializer (
	float count, glm::vec2 bounds, bool mirror, int controlPoint, glm::vec3 speedMin, glm::vec3 speedMax,
	glm::vec3 axis, uint32_t flags
    ) :
	count (count), bounds (bounds), mirror (mirror), controlPoint (controlPoint), speedMin (speedMin),
	speedMax (speedMax), axis (axis), flags (flags) { }
    float count;
    glm::vec2 bounds;
    bool mirror;
    int controlPoint;
    /** x along the circle, y outwards, z along the axis */
    glm::vec3 speedMin;
    glm::vec3 speedMax;
    glm::vec3 axis;
    /** 1: the count override scales count, 2: every new emitter period starts the sequence over */
    uint32_t flags;
};

/** What inheritvaluefromevent/inheritinitialvaluefromevent take from the event's particle (WE's order) */
enum class ParticleEventInput {
    SetColor,
    MultiplyColor,
    SetOpacity,
    MultiplyOpacity,
    SetColorOpacity,
    MultiplyColorOpacity,
    SetVelocity,
    AddVelocity,
    SetSize,
    MultiplySize,
    SetRotation,
    AddRotation,
    SetAngularVelocity,
    AddAngularVelocity,
};

class InheritInitialValueFromEventInitializer : public ParticleInitializerBase {
public:
    explicit InheritInitialValueFromEventInitializer (ParticleEventInput input) : input (input) { }
    ParticleEventInput input;
};

class InheritControlPointVelocityInitializer : public ParticleInitializerBase {
public:
    InheritControlPointVelocityInitializer (int controlPoint, UserSettingUniquePtr min, UserSettingUniquePtr max) :
	controlPoint (controlPoint), min (std::move (min)), max (std::move (max)) { }
    int controlPoint;
    UserSettingUniquePtr min;
    UserSettingUniquePtr max;
};

class HsvColorRandomInitializer : public ParticleInitializerBase {
public:
    HsvColorRandomInitializer (
	UserSettingUniquePtr hueMin, UserSettingUniquePtr hueMax, int hueSteps, UserSettingUniquePtr saturationMin,
	UserSettingUniquePtr saturationMax, UserSettingUniquePtr valueMin, UserSettingUniquePtr valueMax
    ) :
	hueMin (std::move (hueMin)), hueMax (std::move (hueMax)), hueSteps (hueSteps),
	saturationMin (std::move (saturationMin)), saturationMax (std::move (saturationMax)),
	valueMin (std::move (valueMin)), valueMax (std::move (valueMax)) { }
    UserSettingUniquePtr hueMin;
    UserSettingUniquePtr hueMax;
    int hueSteps;
    UserSettingUniquePtr saturationMin;
    UserSettingUniquePtr saturationMax;
    UserSettingUniquePtr valueMin;
    UserSettingUniquePtr valueMax;
};

class ColorListInitializer : public ParticleInitializerBase {
public:
    ColorListInitializer (
	std::vector<glm::vec3> colors, UserSettingUniquePtr hueNoise, UserSettingUniquePtr saturationNoise,
	UserSettingUniquePtr valueNoise
    ) :
	colors (std::move (colors)), hueNoise (std::move (hueNoise)), saturationNoise (std::move (saturationNoise)),
	valueNoise (std::move (valueNoise)) { }
    /** RGB as written in the file, entries that don't parse as three numbers are left out like WE does */
    std::vector<glm::vec3> colors;
    UserSettingUniquePtr hueNoise;
    UserSettingUniquePtr saturationNoise;
    UserSettingUniquePtr valueNoise;
};

/** Settings whose default depends on the scene: null means the key wasn't in the file */
class PositionOffsetRandomInitializer : public ParticleInitializerBase {
public:
    PositionOffsetRandomInitializer (
	UserSettingUniquePtr directions, UserSettingUniquePtr sign, UserSettingUniquePtr scale,
	UserSettingUniquePtr distance, UserSettingUniquePtr timeScale, int octaves
    ) :
	directions (std::move (directions)), sign (std::move (sign)), scale (std::move (scale)),
	distance (std::move (distance)), timeScale (std::move (timeScale)), octaves (octaves) { }
    UserSettingUniquePtr directions;
    UserSettingUniquePtr sign;
    UserSettingUniquePtr scale;
    UserSettingUniquePtr distance;
    UserSettingUniquePtr timeScale;
    int octaves;
};

class MapSequenceBetweenControlPointsInitializer : public ParticleInitializerBase {
public:
    MapSequenceBetweenControlPointsInitializer (
	float count, glm::vec2 bounds, bool mirror, int controlPointStart, int controlPointEnd, uint32_t flags,
	UserSettingUniquePtr arcAmount, UserSettingUniquePtr arcDirection, UserSettingUniquePtr sizeReductionAmount
    ) :
	count (count), bounds (bounds), mirror (mirror), controlPointStart (controlPointStart),
	controlPointEnd (controlPointEnd), flags (flags), arcAmount (std::move (arcAmount)),
	arcDirection (std::move (arcDirection)), sizeReductionAmount (std::move (sizeReductionAmount)) { }
    float count;
    glm::vec2 bounds;
    bool mirror;
    int controlPointStart;
    int controlPointEnd;
    /**
     * 1 shrink the offset from the line, 2 slow down, 4 shrink, 8 arc, 0x10 count follows instanceoverride count,
     * 0x20 starts over with every new emitter period
     */
    uint32_t flags;
    UserSettingUniquePtr arcAmount;
    UserSettingUniquePtr arcDirection;
    UserSettingUniquePtr sizeReductionAmount;
};

enum class ParticleRemapValue {
    LifetimeFraction,
    MaxLifetime,
    Size,
    Opacity,
    Speed,
    Rotation,
    AngularSpeed,
    DistanceToControlPoint,
    DistanceToCamera,
    PositionBetweenTwoControlPoints,
    Runtime,
    TimeOfDay,
    ParticleSystemTime,
    LayerTime,
    Color,
    Position,
    Velocity,
    ControlPoint,
    DeltaToControlPoint,
    DirectionToControlPoint,
    LayerOrigin,
    Unknown,
};

enum class ParticleRemapOperation { Remap, Multiply, Add, Subtract, Unknown };

enum class ParticleRemapComponent { All, X, Y, Z, Sum, Average, Max, Min, Unknown };

enum class ParticleRemapTransform { Linear, Sine, Square, Saw, Triangle, SimplexNoise, FbmNoise, Unknown };

struct ParticleRemap {
    ParticleRemapOperation operation;
    ParticleRemapValue input;
    ParticleRemapValue output;
    ParticleRemapComponent inputComponent;
    ParticleRemapComponent outputComponent;
    ParticleRemapTransform transform;
    /** 1 clamp the input to 0..1, 2 clamp the output to 0..1 */
    uint32_t flags;
    glm::vec3 inputRangeMin;
    glm::vec3 inputRangeMax;
    glm::vec3 outputRangeMin;
    glm::vec3 outputRangeMax;
    int inputControlPoint0;
    int inputControlPoint1;
    int outputControlPoint0;
    int outputControlPoint1;
    float transformInputScale;
    int transformOctaves;
};

class RemapInitialValueInitializer : public ParticleInitializerBase {
public:
    explicit RemapInitialValueInitializer (ParticleRemap remap) : remap (remap) { }
    ParticleRemap remap;
};

using ParticleInitializerUniquePtr = std::unique_ptr<ParticleInitializerBase>;

class ParticleOperatorBase : public TypeCaster {
public:
    ~ParticleOperatorBase () override = default;
    uint32_t overrideFlags = 0;
};

class MovementOperator : public ParticleOperatorBase {
public:
    MovementOperator (
	UserSettingUniquePtr drag, UserSettingUniquePtr gravity, uint32_t flags, UserSettingUniquePtr gravitySpeedLimit
    ) :
	drag (std::move (drag)), gravity (std::move (gravity)), flags (flags),
	gravitySpeedLimit (std::move (gravitySpeedLimit)) { }
    UserSettingUniquePtr drag;
    UserSettingUniquePtr gravity;
    /** bit 0: gravity is turned by the system's frame (local systems only), bit 1: resting particles get no gravity */
    uint32_t flags;
    /** WE 2.9: gravity stops adding once the speed along it reaches this, 0 = no limit */
    UserSettingUniquePtr gravitySpeedLimit;
};

class MovementPathOperator : public ParticleOperatorBase {
public:
    MovementPathOperator (
	UserSettingUniquePtr drag, UserSettingUniquePtr gravity, uint32_t flags, float start, float end, float speedMin,
	float speedMax, float laps, int travelMode, int mode, int endBehavior
    ) :
	drag (std::move (drag)), gravity (std::move (gravity)), flags (flags), start (start), end (end),
	speedMin (speedMin), speedMax (speedMax), laps (laps), travelMode (travelMode), mode (mode),
	endBehavior (endBehavior) { }
    UserSettingUniquePtr drag;
    UserSettingUniquePtr gravity;
    uint32_t flags;
    /** 0..1, a start past the end runs the path backwards */
    float start;
    float end;
    float speedMin;
    float speedMax;
    /** travelmode 2: how many times the stretch is covered in a particle's life (closed paths, loop, ping-pong) */
    float laps;
    /** 0 = speed in units per second, 1 = percent of the path per second, 2 = over the particle's lifetime */
    int travelMode;
    /** 0 = particles sit on the path, 1 = the path's motion is added to their own (an offset from the path) */
    int mode;
    /** 0 = default (loop on closed paths, else stop), 1 stop, 2 loop, 3 ping-pong, 4 die, 5 leave the path */
    int endBehavior;
};

class ForcePathOperator : public ParticleOperatorBase {
public:
    ForcePathOperator (
	UserSettingUniquePtr strength, UserSettingUniquePtr attraction, float damping, float radius, float start,
	float end
    ) :
	strength (std::move (strength)), attraction (std::move (attraction)), damping (damping), radius (radius),
	start (start), end (end) { }
    UserSettingUniquePtr strength;
    UserSettingUniquePtr attraction;
    float damping;
    /** 0 = everywhere, else the force fades out to this distance from the path */
    float radius;
    float start;
    float end;
};

struct ParticleBlendWindow {
    float inStart;
    float inEnd;
    float outStart;
    float outEnd;
};

class AngularMovementOperator : public ParticleOperatorBase {
public:
    AngularMovementOperator (UserSettingUniquePtr drag, UserSettingUniquePtr force, ParticleBlendWindow blend) :
	drag (std::move (drag)), force (std::move (force)), blend (blend) { }
    UserSettingUniquePtr drag;
    UserSettingUniquePtr force;
    ParticleBlendWindow blend;
};

class AlphaFadeOperator : public ParticleOperatorBase {
public:
    AlphaFadeOperator (UserSettingUniquePtr fadeInTime, UserSettingUniquePtr fadeOutTime) :
	fadeInTime (std::move (fadeInTime)), fadeOutTime (std::move (fadeOutTime)) { }
    UserSettingUniquePtr fadeInTime;
    UserSettingUniquePtr fadeOutTime;
};

class SizeChangeOperator : public ParticleOperatorBase {
public:
    SizeChangeOperator (
	UserSettingUniquePtr startTime, UserSettingUniquePtr endTime, UserSettingUniquePtr startValue,
	UserSettingUniquePtr endValue
    ) :
	startTime (std::move (startTime)), endTime (std::move (endTime)), startValue (std::move (startValue)),
	endValue (std::move (endValue)) { }
    UserSettingUniquePtr startTime;
    UserSettingUniquePtr endTime;
    UserSettingUniquePtr startValue;
    UserSettingUniquePtr endValue;
};

class AlphaChangeOperator : public ParticleOperatorBase {
public:
    AlphaChangeOperator (
	UserSettingUniquePtr startTime, UserSettingUniquePtr endTime, UserSettingUniquePtr startValue,
	UserSettingUniquePtr endValue
    ) :
	startTime (std::move (startTime)), endTime (std::move (endTime)), startValue (std::move (startValue)),
	endValue (std::move (endValue)) { }
    UserSettingUniquePtr startTime;
    UserSettingUniquePtr endTime;
    UserSettingUniquePtr startValue;
    UserSettingUniquePtr endValue;
};

class ColorChangeOperator : public ParticleOperatorBase {
public:
    ColorChangeOperator (
	UserSettingUniquePtr startTime, UserSettingUniquePtr endTime, UserSettingUniquePtr startValue,
	UserSettingUniquePtr endValue
    ) :
	startTime (std::move (startTime)), endTime (std::move (endTime)), startValue (std::move (startValue)),
	endValue (std::move (endValue)) { }
    UserSettingUniquePtr startTime;
    UserSettingUniquePtr endTime;
    UserSettingUniquePtr startValue;
    UserSettingUniquePtr endValue;
};

class TurbulenceOperator : public ParticleOperatorBase {
public:
    TurbulenceOperator (
	UserSettingUniquePtr scale, UserSettingUniquePtr speedMin, UserSettingUniquePtr speedMax,
	UserSettingUniquePtr timeScale, UserSettingUniquePtr mask, UserSettingUniquePtr phaseMin,
	UserSettingUniquePtr phaseMax, UserSettingUniquePtr audioProcessingMode,
	UserSettingUniquePtr audioProcessingBounds, UserSettingUniquePtr audioProcessingExponent,
	UserSettingUniquePtr audioProcessingFrequencyStart, UserSettingUniquePtr audioProcessingFrequencyEnd,
	ParticleBlendWindow blend
    ) :
	scale (std::move (scale)), speedMin (std::move (speedMin)), speedMax (std::move (speedMax)),
	timeScale (std::move (timeScale)), mask (std::move (mask)), phaseMin (std::move (phaseMin)),
	phaseMax (std::move (phaseMax)), audioProcessingMode (std::move (audioProcessingMode)),
	audioProcessingBounds (std::move (audioProcessingBounds)),
	audioProcessingExponent (std::move (audioProcessingExponent)),
	audioProcessingFrequencyStart (std::move (audioProcessingFrequencyStart)),
	audioProcessingFrequencyEnd (std::move (audioProcessingFrequencyEnd)), blend (blend) { }
    UserSettingUniquePtr scale;
    UserSettingUniquePtr speedMin;
    UserSettingUniquePtr speedMax;
    UserSettingUniquePtr timeScale;
    UserSettingUniquePtr mask;
    UserSettingUniquePtr phaseMin;
    UserSettingUniquePtr phaseMax;
    UserSettingUniquePtr audioProcessingMode;
    UserSettingUniquePtr audioProcessingBounds;
    UserSettingUniquePtr audioProcessingExponent;
    UserSettingUniquePtr audioProcessingFrequencyStart;
    UserSettingUniquePtr audioProcessingFrequencyEnd;
    ParticleBlendWindow blend;
};

class VortexOperator : public ParticleOperatorBase {
public:
    VortexOperator (
	bool v2, int controlPoint, int flags, UserSettingUniquePtr axis, UserSettingUniquePtr offset,
	UserSettingUniquePtr distanceInner, UserSettingUniquePtr distanceOuter, UserSettingUniquePtr speedInner,
	UserSettingUniquePtr speedOuter, UserSettingUniquePtr centerForce, UserSettingUniquePtr ringRadius,
	UserSettingUniquePtr ringWidth, UserSettingUniquePtr ringPullDistance, UserSettingUniquePtr ringPullForce,
	UserSettingUniquePtr audioProcessingMode, UserSettingUniquePtr audioProcessingBounds,
	UserSettingUniquePtr audioProcessingExponent, UserSettingUniquePtr audioProcessingFrequencyStart,
	UserSettingUniquePtr audioProcessingFrequencyEnd, ParticleBlendWindow blend
    ) :
	v2 (v2), controlPoint (controlPoint), flags (flags), axis (std::move (axis)), offset (std::move (offset)),
	distanceInner (std::move (distanceInner)), distanceOuter (std::move (distanceOuter)),
	speedInner (std::move (speedInner)), speedOuter (std::move (speedOuter)), centerForce (std::move (centerForce)),
	ringRadius (std::move (ringRadius)), ringWidth (std::move (ringWidth)),
	ringPullDistance (std::move (ringPullDistance)), ringPullForce (std::move (ringPullForce)),
	audioProcessingMode (std::move (audioProcessingMode)),
	audioProcessingBounds (std::move (audioProcessingBounds)),
	audioProcessingExponent (std::move (audioProcessingExponent)),
	audioProcessingFrequencyStart (std::move (audioProcessingFrequencyStart)),
	audioProcessingFrequencyEnd (std::move (audioProcessingFrequencyEnd)), blend (blend) { }
    bool v2;
    int controlPoint;
    int flags; // 1 = infinite axis, 2 = centerforce (v2), 4 = ring shape (v2)
    /** Settings with 2D/3D defaults are null when the file leaves them out */
    UserSettingUniquePtr axis;
    UserSettingUniquePtr offset;
    UserSettingUniquePtr distanceInner;
    UserSettingUniquePtr distanceOuter;
    UserSettingUniquePtr speedInner;
    UserSettingUniquePtr speedOuter;
    UserSettingUniquePtr centerForce;
    UserSettingUniquePtr ringRadius;
    UserSettingUniquePtr ringWidth;
    UserSettingUniquePtr ringPullDistance;
    UserSettingUniquePtr ringPullForce;
    UserSettingUniquePtr audioProcessingMode;
    UserSettingUniquePtr audioProcessingBounds;
    UserSettingUniquePtr audioProcessingExponent;
    UserSettingUniquePtr audioProcessingFrequencyStart;
    UserSettingUniquePtr audioProcessingFrequencyEnd;
    ParticleBlendWindow blend;
};

class InheritValueFromEventOperator : public ParticleOperatorBase {
public:
    InheritValueFromEventOperator (ParticleEventInput input, glm::vec4 blend) : input (input), blend (blend) { }
    ParticleEventInput input;
    glm::vec4 blend;
};

class ControlPointAttractOperator : public ParticleOperatorBase {
public:
    ControlPointAttractOperator (
	int controlPoint, int flags, UserSettingUniquePtr scale, UserSettingUniquePtr threshold,
	UserSettingUniquePtr deleteThreshold, UserSettingUniquePtr maxDownwardSpeed, UserSettingUniquePtr lift,
	ParticleBlendWindow blend
    ) :
	controlPoint (controlPoint), flags (flags), scale (std::move (scale)), threshold (std::move (threshold)),
	deleteThreshold (std::move (deleteThreshold)), maxDownwardSpeed (std::move (maxDownwardSpeed)),
	lift (std::move (lift)), blend (blend) { }
    int controlPoint;
    /**
     * 1 = particles passing within deletethreshold of the point die, 2 = never pull further than the point,
     * 4 (WE 2.9) = pull towards the ray through the cursor instead of the control point
     */
    int flags;
    /** null when the file leaves them out, the defaults depend on the scene being 2D or 3D */
    UserSettingUniquePtr scale;
    UserSettingUniquePtr threshold;
    UserSettingUniquePtr deleteThreshold;
    /** flag 4 only: particles falling faster than this are left alone (0 = no limit), lift pushes up */
    UserSettingUniquePtr maxDownwardSpeed;
    UserSettingUniquePtr lift;
    ParticleBlendWindow blend;
};

class OscillateAlphaOperator : public ParticleOperatorBase {
public:
    OscillateAlphaOperator (
	UserSettingUniquePtr frequencyMin, UserSettingUniquePtr frequencyMax, UserSettingUniquePtr scaleMin,
	UserSettingUniquePtr scaleMax, UserSettingUniquePtr phaseMin, UserSettingUniquePtr phaseMax,
	ParticleBlendWindow blend
    ) :
	frequencyMin (std::move (frequencyMin)), frequencyMax (std::move (frequencyMax)),
	scaleMin (std::move (scaleMin)), scaleMax (std::move (scaleMax)), phaseMin (std::move (phaseMin)),
	phaseMax (std::move (phaseMax)), blend (blend) { }
    UserSettingUniquePtr frequencyMin;
    UserSettingUniquePtr frequencyMax;
    UserSettingUniquePtr scaleMin;
    UserSettingUniquePtr scaleMax;
    UserSettingUniquePtr phaseMin;
    UserSettingUniquePtr phaseMax;
    ParticleBlendWindow blend;
};

class OscillateSizeOperator : public ParticleOperatorBase {
public:
    OscillateSizeOperator (
	UserSettingUniquePtr frequencyMin, UserSettingUniquePtr frequencyMax, UserSettingUniquePtr scaleMin,
	UserSettingUniquePtr scaleMax, UserSettingUniquePtr phaseMin, UserSettingUniquePtr phaseMax,
	ParticleBlendWindow blend
    ) :
	frequencyMin (std::move (frequencyMin)), frequencyMax (std::move (frequencyMax)),
	scaleMin (std::move (scaleMin)), scaleMax (std::move (scaleMax)), phaseMin (std::move (phaseMin)),
	phaseMax (std::move (phaseMax)), blend (blend) { }
    UserSettingUniquePtr frequencyMin;
    UserSettingUniquePtr frequencyMax;
    UserSettingUniquePtr scaleMin;
    UserSettingUniquePtr scaleMax;
    UserSettingUniquePtr phaseMin;
    UserSettingUniquePtr phaseMax;
    ParticleBlendWindow blend;
};

class OscillatePositionOperator : public ParticleOperatorBase {
public:
    OscillatePositionOperator (
	UserSettingUniquePtr frequencyMin, UserSettingUniquePtr frequencyMax, UserSettingUniquePtr scaleMin,
	UserSettingUniquePtr scaleMax, UserSettingUniquePtr phaseMin, UserSettingUniquePtr phaseMax,
	UserSettingUniquePtr mask, ParticleBlendWindow blend, bool onlyWhenMoving
    ) :
	frequencyMin (std::move (frequencyMin)), frequencyMax (std::move (frequencyMax)),
	scaleMin (std::move (scaleMin)), scaleMax (std::move (scaleMax)), phaseMin (std::move (phaseMin)),
	phaseMax (std::move (phaseMax)), mask (std::move (mask)), blend (blend), onlyWhenMoving (onlyWhenMoving) { }
    UserSettingUniquePtr frequencyMin;
    UserSettingUniquePtr frequencyMax;
    UserSettingUniquePtr scaleMin;
    /** null when not set, the default depends on the scene being 2D or 3D */
    UserSettingUniquePtr scaleMax;
    UserSettingUniquePtr phaseMin;
    UserSettingUniquePtr phaseMax;
    UserSettingUniquePtr mask;
    ParticleBlendWindow blend;
    bool onlyWhenMoving;
};

class CapVelocityOperator : public ParticleOperatorBase {
public:
    CapVelocityOperator (UserSettingUniquePtr maxSpeed, ParticleBlendWindow blend) :
	maxSpeed (std::move (maxSpeed)), blend (blend) { }
    UserSettingUniquePtr maxSpeed;
    ParticleBlendWindow blend;
};

class BoidsOperator : public ParticleOperatorBase {
public:
    BoidsOperator (
	UserSettingUniquePtr separationThreshold, UserSettingUniquePtr neighborThreshold, UserSettingUniquePtr maxSpeed,
	UserSettingUniquePtr separationFactor, UserSettingUniquePtr alignmentFactor,
	UserSettingUniquePtr cohesionFactor, uint32_t flags
    ) :
	separationThreshold (std::move (separationThreshold)), neighborThreshold (std::move (neighborThreshold)),
	maxSpeed (std::move (maxSpeed)), separationFactor (std::move (separationFactor)),
	alignmentFactor (std::move (alignmentFactor)), cohesionFactor (std::move (cohesionFactor)), flags (flags) { }
    UserSettingUniquePtr separationThreshold;
    UserSettingUniquePtr neighborThreshold;
    UserSettingUniquePtr maxSpeed;
    UserSettingUniquePtr separationFactor;
    UserSettingUniquePtr alignmentFactor;
    UserSettingUniquePtr cohesionFactor;
    uint32_t flags;
};

class RemapValueOperator : public ParticleOperatorBase {
public:
    RemapValueOperator (ParticleRemap remap, ParticleBlendWindow blend) : remap (remap), blend (blend) { }
    ParticleRemap remap;
    ParticleBlendWindow blend;
};

class MaintainDistanceToControlPointOperator : public ParticleOperatorBase {
public:
    MaintainDistanceToControlPointOperator (
	int controlPoint, UserSettingUniquePtr distance, UserSettingUniquePtr variableStrength,
	ParticleBlendWindow blend
    ) :
	controlPoint (controlPoint), distance (std::move (distance)), variableStrength (std::move (variableStrength)),
	blend (blend) { }
    int controlPoint;
    UserSettingUniquePtr distance;
    UserSettingUniquePtr variableStrength;
    ParticleBlendWindow blend;
};

class MaintainDistanceBetweenControlPointsOperator : public ParticleOperatorBase {
public:
    MaintainDistanceBetweenControlPointsOperator (
	int controlPointStart, int controlPointEnd, ParticleBlendWindow blend
    ) : controlPointStart (controlPointStart), controlPointEnd (controlPointEnd), blend (blend) { }
    int controlPointStart;
    int controlPointEnd;
    ParticleBlendWindow blend;
};

class ReduceMovementNearControlPointOperator : public ParticleOperatorBase {
public:
    ReduceMovementNearControlPointOperator (
	int controlPoint, UserSettingUniquePtr distanceInner, UserSettingUniquePtr distanceOuter,
	UserSettingUniquePtr reductionInner, UserSettingUniquePtr reductionOuter, ParticleBlendWindow blend
    ) :
	controlPoint (controlPoint), distanceInner (std::move (distanceInner)),
	distanceOuter (std::move (distanceOuter)), reductionInner (std::move (reductionInner)),
	reductionOuter (std::move (reductionOuter)), blend (blend) { }
    int controlPoint;
    UserSettingUniquePtr distanceInner;
    UserSettingUniquePtr distanceOuter;
    UserSettingUniquePtr reductionInner;
    UserSettingUniquePtr reductionOuter;
    ParticleBlendWindow blend;
};

enum class ParticleCollisionShape { Plane, Sphere, Box, Bounds, Quad, Model, StaticModel };

enum class ParticleCollisionBehavior { Bounce, Slide, Stop, Delete };

class CollisionOperator : public ParticleOperatorBase {
public:
    CollisionOperator (
	ParticleCollisionShape shape, ParticleCollisionBehavior behavior, UserSettingUniquePtr bounceFactor,
	uint32_t flags, int controlPoint, UserSettingUniquePtr plane, UserSettingUniquePtr distance,
	UserSettingUniquePtr origin, UserSettingUniquePtr radius, UserSettingUniquePtr forward,
	UserSettingUniquePtr size
    ) :
	shape (shape), behavior (behavior), bounceFactor (std::move (bounceFactor)), flags (flags),
	controlPoint (controlPoint), plane (std::move (plane)), distance (std::move (distance)),
	origin (std::move (origin)), radius (std::move (radius)), forward (std::move (forward)),
	size (std::move (size)) { }
    ParticleCollisionShape shape;
    ParticleCollisionBehavior behavior;
    UserSettingUniquePtr bounceFactor;
    /** 1 the shape moves with the control point, 2 colliding particles stop spinning */
    uint32_t flags;
    int controlPoint;
    UserSettingUniquePtr plane;
    UserSettingUniquePtr distance;
    UserSettingUniquePtr origin;
    UserSettingUniquePtr radius;
    UserSettingUniquePtr forward;
    UserSettingUniquePtr size;
    /** collisionmodelstatic (WE 2.9): every particle is tested once in this many seconds ("collisionprecision" medium
     *  0.1, coarse 0.5), 0 = every frame */
    float precision = 0.0f;
};

using ParticleOperatorUniquePtr = std::unique_ptr<ParticleOperatorBase>;

struct ParticleRenderer {
    std::string name;
    float length = 0.0f;
    float maxLength = 0.0f;
    float minLength = 0.0f;
    float subdivision = 0.0f;
    float segments = 0.0f;
    float uvScale = 0.0f;
    bool uvScrolling = false;
    /** rope only, ignored with uvScrolling (2.9) */
    bool uvSmoothing = false;
    bool fadeAlpha = false;
    bool fadeSize = false;
    /** "orientation": screen 0, upright 1, fixed 2 */
    int orientation = 0;
    /** "axis" normalized, (0, 1, 0) when zero (+12) */
    glm::vec3 axis = { 0.0f, 1.0f, 0.0f };
    /** normalize (axis x normalize (y x axis)) (+36), the fixed orientation's up */
    glm::vec3 axisUp = { 0.0f, 0.0f, -1.0f };
    /** "flags" bit 0: up from the camera (screen), world y (upright) or the raw axes (fixed) instead of the system's
     *  own frame */
    bool orientationFlag = false;
};

enum class ParticleChildType {
    /** Always running, placed relative to the parent system */
    Static,
    /** Spawned on a particle's birth and moved along with it until it dies */
    EventFollow,
    /** Spawned where a particle is born */
    EventSpawn,
    /** Spawned where a particle dies */
    EventDeath,
};

struct ParticleChild {
    ParticleChildType type;
    std::string name;
    int maxCount;
    float probability;
    /** Bit 0: the parent's particles drive the child's control points, from controlPointStartIndex up */
    uint32_t flags;
    int controlPointStartIndex;
    glm::mat4 transform;
    ParticleUniquePtr particle;
};

struct ParticleInstanceOverride {
    UserSettingUniquePtr enabled;
    UserSettingUniquePtr alpha;
    UserSettingUniquePtr size;
    UserSettingUniquePtr lifetime;
    UserSettingUniquePtr rate;
    UserSettingUniquePtr speed;
    UserSettingUniquePtr count;
    /** Scales the spawn color, only read in HDR scene rendering */
    UserSettingUniquePtr brightness;
    UserSettingUniquePtr color;
    UserSettingUniquePtr colorn;
    /** colorn (or the legacy color) was given, WE keeps -1 in it otherwise */
    bool hasColor = false;
    std::array<UserSettingUniquePtr, 8> controlPoints;
    std::array<UserSettingUniquePtr, 8> controlPointAngles;
};

inline std::vector<std::pair<std::string, DynamicValue*>>
instanceOverrideProperties (const ParticleInstanceOverride& values) {
    std::vector<std::pair<std::string, DynamicValue*>> properties;
    const auto add = [&properties] (const std::string& name, const UserSettingUniquePtr& setting) {
	if (setting != nullptr) {
	    properties.emplace_back ("instanceoverride." + name, setting->value.get ());
	}
    };

    add ("alpha", values.alpha);
    add ("size", values.size);
    add ("lifetime", values.lifetime);
    add ("rate", values.rate);
    add ("speed", values.speed);
    add ("count", values.count);
    add ("brightness", values.brightness);
    add ("colorn", values.colorn);

    for (size_t i = 0; i < values.controlPoints.size (); i++) {
	add ("controlpoint" + std::to_string (i), values.controlPoints[i]);
	add ("controlpointangle" + std::to_string (i), values.controlPointAngles[i]);
    }

    return properties;
}

struct ParticleData {
    UserSettingUniquePtr scale;
    UserSettingUniquePtr angles;

    UserSettingUniquePtr parallaxDepth;

    std::string particleFile;

    std::string animationMode;
    float sequenceMultiplier = 1.0f;
    uint32_t maxCount = 0;
    float startTime = 0.0f;
    uint32_t flags = 0;

    ModelUniquePtr material;

    std::vector<ParticleEmitter> emitters;
    std::vector<ParticleInitializerUniquePtr> initializers;
    std::vector<ParticleOperatorUniquePtr> operators;
    std::vector<ParticleRenderer> renderers;
    std::vector<ParticleControlPoint> controlPoints;
    std::vector<ParticleChild> children;
    // control point slots a remapvalue/remapinitialvalue writes (output "controlpoint"), WE flags those 0x10000 and
    // stops moving them itself
    uint8_t remapOutputControlPoints = 0;
    // the color the file's color initializer (or colorchange) centers on, instanceoverride colors compare against it
    glm::vec3 colorReference = glm::vec3 (1.0f);
    bool hasColor = false;
    /** The override color multiplies the spawn color: no color initializer or a scene older than version 5 */
    bool overrideColorTints = true;

    ParticleInstanceOverride instanceOverride = {};
};

class Particle : public Object, public ParticleData {
public:
    explicit Particle (ObjectData data, ParticleData particleData) noexcept :
	Object (std::move (data)), ParticleData (std::move (particleData)) { };
    ~Particle () override = default;
};

struct TextData {
    UserSettingUniquePtr text;
    std::string font;
    UserSettingUniquePtr pointSize;
    glm::vec2 size;
    UserSettingUniquePtr scale;
    /** Text color as linear-space RGB */
    UserSettingUniquePtr color;
    UserSettingUniquePtr alpha;
    UserSettingUniquePtr parallaxDepth;
    UserSettingUniquePtr horizontalAlign;
    UserSettingUniquePtr verticalAlign;
    UserSettingUniquePtr anchor;
    /** Image blend mode, the text is composited through effectpassthrough with BLENDMODE (31 is additive) */
    UserSettingUniquePtr colorBlendMode;
    UserSettingUniquePtr padding;
    /** Added to every glyph's advance (x) and to the line pitch (y), raster pixels */
    UserSettingUniquePtr spacing;
    std::vector<ImageEffectUniquePtr> effects;
    /** Wrap lines wider than maxWidth (layout pixels, before the object's scale) */
    UserSettingUniquePtr limitWidth;
    UserSettingUniquePtr maxWidth;
    UserSettingUniquePtr limitRows;
    UserSettingUniquePtr maxRows;
    UserSettingUniquePtr limitUseEllipsis;
    UserSettingUniquePtr blockAlign;
    UserSettingUniquePtr opaqueBackground;
    UserSettingUniquePtr backgroundColor;
    UserSettingUniquePtr backgroundBrightness;
    UserSettingUniquePtr brightness;
    /** Glyphs as multi-channel signed distance fields, forced on by any of the outline/blur/drop shadow effects */
    UserSettingUniquePtr msdf;
    UserSettingUniquePtr outline;
    UserSettingUniquePtr outlineThickness;
    UserSettingUniquePtr outlineColor;
    UserSettingUniquePtr blur;
    UserSettingUniquePtr blurSize;
    UserSettingUniquePtr dropShadow;
    UserSettingUniquePtr dropShadowSize;
    UserSettingUniquePtr dropShadowOpacity;
    UserSettingUniquePtr dropShadowOffset;
    UserSettingUniquePtr dropShadowColor;
    /** "enabled" draws with the depth tested font materials in 3D scenes, any other value is "disabled" */
    UserSettingUniquePtr depthTest;
    UserSettingUniquePtr copyBackground;
    RenderableSettings renderable;
    PathDeformData pathDeform;
};

class Text : public Object, public TextData {
public:
    explicit Text (ObjectData data, TextData textData) noexcept :
	Object (std::move (data)), TextData (std::move (textData)) { };
    ~Text () override = default;
};
// "point" is the legacy light for genericimage2's four fixed slots, the "l" prefixed ones are LightingV1
enum class LightType { Legacy, Point, Spot, Tube, Directional };

inline LightType lightTypeOf (std::string_view name) {
    return name == "lpoint"      ? LightType::Point
	: name == "lspot"        ? LightType::Spot
	: name == "ltube"        ? LightType::Tube
	: name == "ldirectional" ? LightType::Directional
				 : LightType::Legacy;
}

struct LightData {
    UserSettingUniquePtr typeName;
    UserSettingUniquePtr color;
    UserSettingUniquePtr intensity;
    UserSettingUniquePtr radius;
    UserSettingUniquePtr castVolumetrics;
    UserSettingUniquePtr castShadow;
    UserSettingUniquePtr density;
    UserSettingUniquePtr volumetricsExponent;
    /** Spot lights: half angles of the cone in degrees, full brightness inside the inner one */
    UserSettingUniquePtr innerCone;
    UserSettingUniquePtr outerCone;
    UserSettingUniquePtr exponent;
    UserSettingUniquePtr controlPoint;
    /** Spot lights projecting a texture ("cookie", WE falls back to cookie/flashlight1) */
    UserSettingUniquePtr useCookie;
    std::string cookie;
    /** Directional light shadow cascades: how far each one reaches (light +768/+772/+776) */
    UserSettingUniquePtr cascadeDistance[3];
    /** Point light shadows: the near plane of the cube faces is at least this (light +780) */
    UserSettingUniquePtr lightSourceSize;
    /** WE 2.9: how soft the shadow edge gets with PCSS on (scaled by 0.7, halved for point lights) */
    UserSettingUniquePtr penumbra;
    UserSettingUniquePtr volumetricsScattering;
    UserSettingUniquePtr distance;

    /** scripts change it while the scene runs (live WE 2.9.74) */
    [[nodiscard]] LightType type () const { return lightTypeOf (typeName->value->getString ()); }
};

class Light : public Object, public LightData {
public:
    explicit Light (ObjectData data, LightData lightData) noexcept :
	Object (std::move (data)), LightData (std::move (lightData)) { };
    ~Light () override = default;
};
struct CameraTimelineEvent {
    /** seconds into the entry */
    float time = 0.0f;
    std::string payload;
};

struct CameraTimeline {
    std::string name;
    /** the entry's "id", what a cameraEvent names as pathid */
    std::string id;
    bool visible = true;
    float fps = 30.0f;
    /** Whole frames */
    float length = 0.0f;
    PropertyAnimation::Mode mode = PropertyAnimation::Mode::Single;
    bool startPaused = false;
    std::array<std::vector<AnimationKeyframe>, 3> center;
    std::array<std::vector<AnimationKeyframe>, 3> eye;
    std::array<std::vector<AnimationKeyframe>, 3> up;
    std::vector<AnimationKeyframe> zoom;
    std::vector<AnimationKeyframe> fov;
    /** WE 2.9: the clock runs at rate times the frame time, or follows the time of day over the whole entry */
    float rate = 1.0f;
    bool timeOfDay = false;
    std::vector<CameraTimelineEvent> events;
    /** "scope": "global": the entry plays its tracks on this global animation's clock, with its options */
    std::optional<int> globalAnimation;
};

/** A "camera" object, the last visible one drives the scene's view (fov only in 3D scenes) */
struct SceneCameraData {
    UserSettingUniquePtr fov;
    UserSettingUniquePtr zoom;
    std::vector<CameraTimeline> timelines;
    DynamicValueUniquePtr queueMode;
    /** WE 2.9: played entries come again, else each plays once and the sequence finishes */
    UserSettingUniquePtr repeatSequence;
    UserSettingUniquePtr disableAfterCompletion;
    UserSettingUniquePtr backgroundPlay;
};

class SceneCamera : public Object, public SceneCameraData {
public:
    explicit SceneCamera (ObjectData data, SceneCameraData cameraData) noexcept :
	Object (std::move (data)), SceneCameraData (std::move (cameraData)) { };
    ~SceneCamera () override = default;
};
/** WE 2.9 sprite layer ("sprite": a material, drawn as a quad facing the camera, faded by an occlusion query), the
 *  sprite object's property table with its constructor's defaults */
struct SpriteData {
    std::string material;
    UserSettingUniquePtr color;
    UserSettingUniquePtr alpha;
    /** only in HDR scenes */
    UserSettingUniquePtr brightness;
    UserSettingUniquePtr size;
    UserSettingUniquePtr pivot;
    /** 0 faces the camera, 1 turns around "axis", 2 faces along "axis" */
    UserSettingUniquePtr orientation;
    UserSettingUniquePtr axis;
    /** in-plane roll in degrees, not for orientation 1 */
    UserSettingUniquePtr rotation;
    /** "axis" in world space, else in the object's */
    UserSettingUniquePtr worldSpace;
    /** placed relative to the camera's eye, its occlusion test is on the far plane */
    UserSettingUniquePtr cameraRelative;
    UserSettingUniquePtr orientTowardsScreenCenter;
    UserSettingUniquePtr occlusion;
    UserSettingUniquePtr occlusionTestScale;
};

struct MeshData {
    std::string model;
    /** "model" given as a number: a script's IModelData token (thisScene.createModelData) */
    std::optional<int> modelData;
    /** "skin": which of a mesh's material names to use, clamped to the last one */
    uint32_t skin = 0;
    /** played on the model's skeleton like a puppet's */
    std::vector<ImageAnimationLayerUniquePtr> animationLayers;
    /** model property table: object flag 0x800, which the model constructor sets */
    UserSettingUniquePtr castShadow;
    /** model +784, 1 from the constructor: clips with root motion move the object */
    UserSettingUniquePtr rootMotion;
    std::optional<SpriteData> sprite;
};

class Mesh : public Object, public MeshData {
public:
    explicit Mesh (ObjectData data, MeshData meshData) noexcept :
	Object (std::move (data)), MeshData (std::move (meshData)) { };
    ~Mesh () override = default;
};
}
