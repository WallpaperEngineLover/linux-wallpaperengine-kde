#pragma once

#include "PropertyAnimation.h"
#include <map>
#include <memory>

#include <glm/glm.hpp>
#include <utility>

#include "Object.h"
#include "ObjectIds.h"
#include "Types.h"
#include "WallpaperEngine/Data/Utils/TypeCaster.h"

namespace WallpaperEngine::Data::Model {
using namespace WallpaperEngine::Data::Utils;

struct WallpaperData {
    std::string filename;
    Project& project;
};

class Wallpaper : public TypeCaster, public WallpaperData {
public:
    explicit Wallpaper (WallpaperData data) noexcept : TypeCaster (), WallpaperData (std::move (data)) { };
    ~Wallpaper () override = default;
};

class Video final : public Wallpaper {
public:
    explicit Video (WallpaperData data) noexcept : Wallpaper (std::move (data)) { }

    ~Video () override = default;
};

class StillImage final : public Wallpaper {
public:
    explicit StillImage (WallpaperData data) noexcept : Wallpaper (std::move (data)) { }

    ~StillImage () override = default;
};

class Web final : public Wallpaper {
public:
    explicit Web (WallpaperData data) noexcept : Wallpaper (std::move (data)) { }

    ~Web () override = default;
};

struct CameraPathKey {
    float time;
    glm::vec3 eye;
    glm::vec3 center;
    glm::vec3 up;
    float zoom;
};

struct CameraPath {
    std::vector<CameraPathKey> keys;
    float duration;
};

struct SceneData {
    struct {
	UserSettingUniquePtr ambient;
	UserSettingUniquePtr skylight;
	UserSettingUniquePtr clear;
    } colors;
    struct {
	UserSettingUniquePtr distanceEnabled;
	UserSettingUniquePtr distanceColor;
	UserSettingUniquePtr distanceStart;
	UserSettingUniquePtr distanceEnd;
	UserSettingUniquePtr distanceStartDensity;
	UserSettingUniquePtr distanceEndDensity;
	UserSettingUniquePtr heightEnabled;
	UserSettingUniquePtr heightColor;
	UserSettingUniquePtr heightStart;
	UserSettingUniquePtr heightEnd;
	UserSettingUniquePtr heightStartDensity;
	UserSettingUniquePtr heightEndDensity;
    } fog;
    /**
     * "lightconfig": how many LightingV1 lights of each kind lit materials take (scene constructor WE packs
     * them into the renderer's +4636 bitfield, 4 bits per light type, 2 per shadow/cookie count)
     */
    struct {
	int point = 0;
	int spot = 0;
	int tube = 0;
	int directional = 0;
	int spotCookie = 0;
	int spotShadow = 0;
	int spotShadowCookie = 0;
	int directionalShadow = 0;
	int pointShadow = 0;
    } lightConfig;
    struct Camera {
	UserSettingUniquePtr fade;
	bool preview;

	struct {
	    UserSettingUniquePtr enabled;
	    UserSettingUniquePtr strength;
	    UserSettingUniquePtr threshold;
	    /** "hdr": HDR rendering and bloom, only with WE's ultra post processing */
	    UserSettingUniquePtr hdr;
	    UserSettingUniquePtr hdrStrength;
	    UserSettingUniquePtr hdrThreshold;
	    UserSettingUniquePtr hdrFeather;
	    UserSettingUniquePtr hdrScatter;
	    UserSettingUniquePtr hdrIterations;
	    UserSettingUniquePtr tint;
	} bloom;
	struct {
	    UserSettingUniquePtr enabled;
	    UserSettingUniquePtr amount;
	    UserSettingUniquePtr delay;
	    UserSettingUniquePtr mouseInfluence;
	} parallax;

	struct {
	    UserSettingUniquePtr enabled;
	    UserSettingUniquePtr amplitude;
	    UserSettingUniquePtr roughness;
	    UserSettingUniquePtr speed;
	} shake;

	struct {
	    glm::vec3 center;
	    glm::vec3 eye;
	    glm::vec3 up;
	} configuration;

	std::vector<CameraPath> paths;

	struct {
	    int width;
	    int height;
	    bool isAuto;
	    bool isPerspective;
	    UserSettingUniquePtr nearz;
	    UserSettingUniquePtr farz;
	    UserSettingUniquePtr fov;
	    UserSettingUniquePtr perspectiveOverrideFov;
	    /** 2D scenes: magnification around the scene center, times the active camera object's zoom */
	    UserSettingUniquePtr zoom;
	} projection;
    } camera;
    /** 3D scenes: particles, text, lights and blended images draw after the rest, back to front */
    UserSettingUniquePtr transparentSorting;
    /** objects draw by their "sortorder" instead of scene.json order, only without transparentSorting (
     * flags & 0x3000 == 0x2000) */
    UserSettingUniquePtr customSortOrder;
    bool spriteSheetRefreshSync;
    /** Puppet rope gravity and wind (2.8.42 scene +996..+1024, flag 0x10000 of +224) */
    struct {
	UserSettingUniquePtr gravityDirection;
	UserSettingUniquePtr gravityStrength;
	UserSettingUniquePtr windEnabled;
	UserSettingUniquePtr windDirection;
	UserSettingUniquePtr windStrength;
    } physics;
    /** Which of WE's own user properties scripts get with the project's */
    struct EngineProperties {
	/** "volume": an object has a "sound" and no "model" */
	bool volume;
	/** "alignment*": "orthogonalprojection" is an object, a 2D scene */
	bool alignment;
	/** "cameraparallax": true with a non-zero "cameraparallaxmouseinfluence", user bindings don't count */
	bool cameraParallax;
    } engineProperties;

    ObjectList objects;
    /** the ids taken while loading, script made layers continue from here */
    ObjectIds ids;
    /** WE 2.9 "globalanimations": shared timelines (options only) that property animations link to by id */
    std::map<int, std::shared_ptr<const PropertyAnimation>> globalAnimations;
};

class Scene final : public Wallpaper, public SceneData {
public:
    explicit Scene (WallpaperData data, SceneData sceneData) noexcept :
	Wallpaper (std::move (data)), SceneData (std::move (sceneData)) { }

    ~Scene () override = default;
};
}
