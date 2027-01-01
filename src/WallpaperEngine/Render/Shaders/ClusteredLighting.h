#pragma once

#include <string>

namespace WallpaperEngine::Render::Shaders {
// WE 2.9's LightingV1 module for its own common_pbr_2.h: point and spot lights, then tubes, in one list read per light
// (the non HLSL form of its clustered loop, every light for every pixel), directional lights unrolled. WE's HLSL
// cluster path takes 256 lights; the arrays here are as long as the scene needs, in steps of 32
inline constexpr int kClusterLights = 256;
inline constexpr int kClusterLightStep = 32;
inline constexpr int kClusterProjections = 16;
// the arrays per kind of WE 2.8 and of the version 3 shaders
inline constexpr int kLightsPerKind = 15;
inline constexpr int kFeatureProjections = 18;

struct LightCounts {
    int points = 0;
    int spots = 0;
    int tubes = 0;
    int directionals = 0;
    int spotShadowCookies = 0;
    int spotShadows = 0;
    int spotCookies = 0;
    int directionalShadows = 0;
    int pointShadows = 0;

    // matrices and transforms the shadow and cookie lights share, three per shadowed directional light
    [[nodiscard]] int features () const {
	return spotShadowCookies + spotShadows + spotCookies + 3 * directionalShadows;
    }
};

struct ClusteredLightingCombos {
    /** length of the point / spot / tube arrays */
    int lights = kClusterLightStep;
    int directionals = 0;
    int directionalShadows = 0;
    // LIGHTS_SHADOW_MAPPING_QUALITY above 0: the shadow and cookie branches
    bool shadows = false;
    // PUPPET_VIRTUAL_DEPTH with shadows: puppets pass their own shadow position and receiver bias
    bool puppetDepth = false;
};

void declareUniformArray (std::string& out, const char* type, const char* name, int size);
[[nodiscard]] std::string clusteredLightingModule (const ClusteredLightingCombos& combos);
/** room for this many lights in steps of 32, at most 256 and what the fragment uniforms hold besides the rest */
[[nodiscard]] int clusterLightCapacity (int lights, int fragmentUniformComponents);
}
