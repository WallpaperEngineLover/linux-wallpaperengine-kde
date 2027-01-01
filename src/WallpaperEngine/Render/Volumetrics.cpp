#include "Volumetrics.h"
#include "WallpaperEngine/Maths.h"
#include "WallpaperEngine/Render/DrawStats.h"
#include "WallpaperEngine/Render/GlStateScope.h"

#include <bit>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <string>

#include <glm/gtc/matrix_transform.hpp>

#include "WallpaperEngine/Application/ApplicationContext.h"
#include "WallpaperEngine/Application/WallpaperApplication.h"
#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Data/Utils/FloatCompare.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/DepthRange.h"
#include "WallpaperEngine/Render/Helpers/ShaderCompile.h"
#include "WallpaperEngine/Render/RenderContext.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"

using namespace WallpaperEngine::Render;

namespace {
const char* kVolumeVertex = R"(
uniform mat4 u_ViewProjection;
uniform mat4 u_Volume;
uniform vec3 u_MeshScale;
layout (location = 0) in vec3 a_Position;
out vec4 v_ScreenPos;
out vec2 v_HashPos;

void main () {
    gl_Position = u_ViewProjection * u_Volume * vec4 (a_Position * u_MeshScale, 1.0);
#if FULLSCREEN
#if REVERSED
    gl_Position = vec4 (a_Position.xy, 1.0, 1.0);
#else
    gl_Position = vec4 (a_Position.xy, -1.0, 1.0);
#endif
#endif
    v_ScreenPos = gl_Position;
    v_HashPos = vec2 (gl_Position.x, -gl_Position.y);
}
)";

// the far side of the volume, as normalized depth (WE's reversed depth when REVERSED: the scene is drawn with a 0..1
// clip z)
const char* kBackFragment = R"(
in vec4 v_ScreenPos;
out vec4 fragColor;

void main () {
    fragColor = vec4 (v_ScreenPos.z / v_ScreenPos.w, 0.0, 0.0, 1.0);
}
)";

// assets/shaders/volumetricsfront.frag: from the near side of the volume to the far one (or the scene's depth in front
// of it), the light's falloff summed over a few samples. With SHADOW each sample is compared against the light's tile
// of _rt_shadowAtlas (g_Texture0), spots through the light's matrix scaled by 0.525 like the cookie, point lights
// through common_pbr_2.h's CalculateProjectedCoordsPoint (copied below)
const char* kFrontFragment = R"(
#extension GL_ARB_gpu_shader5 : enable
#define mul(x, y) ((y) * (x))
#define CAST2(x) vec2(x)
uniform sampler2D u_Back;
uniform sampler2D u_SceneDepth;
uniform mat4 u_InverseViewProjection;
uniform vec2 u_BufferSize;
uniform vec3 u_LightOrigin;
uniform float u_Radius;
uniform float u_Intensity;
uniform float u_Density;
uniform float u_Exponent;
uniform vec3 u_Color;
uniform vec3 u_SpotForward;
uniform float u_SpotInner;
uniform float u_SpotOuter;
uniform sampler2D u_Cookie;
uniform mat4 u_LightViewProjection;
uniform vec3 u_EyePosition;
uniform vec3 g_FogDistanceColor;
uniform vec4 g_FogDistanceParams;
uniform vec3 g_FogHeightColor;
uniform vec4 g_FogHeightParams;
uniform sampler2DShadow u_ShadowAtlas;
uniform bool u_ShadowValid;
uniform mat4 u_ShadowMatrix;
uniform vec4 u_ShadowTransform;
uniform vec4 u_PointProjection;
uniform vec2 u_PointScale;
in vec4 v_ScreenPos;
in vec2 v_HashPos;
out vec4 fragColor;

#if SHADOW && POINTLIGHT
vec4 CalculateProjectedCoordsPoint(vec3 worldPos, vec3 lightOrigin, vec4 projectionInfo, vec4 atlasTransform)
{
	vec3 lightDelta = worldPos - lightOrigin;
	vec3 lightDeltaAbs = abs(lightDelta);
	vec2 viewportScale = vec2(0.5, 0.3333);

#if SCATTERING
	vec2 viewportPointCompensation = u_PointScale * vec2(0.5, -0.5);
#elif LIGHTS_SHADOW_MAPPING_QUALITY == 2 || LIGHTS_SHADOW_MAPPING_QUALITY == 1
	vec2 viewportPointCompensation = vec2(0.47, -0.47);
#elif LIGHTS_SHADOW_MAPPING_QUALITY == 3
	vec2 viewportPointCompensation = vec2(0.48, -0.48);
#else
	vec2 viewportPointCompensation = vec2(0.49, -0.49);
#endif
)"
#include "WallpaperEngine/Render/Shaders/PointShadowProjection.inc"
			     R"(#endif

#ifndef GL_ARB_gpu_shader5
#define fma(a, b, c) ((a) * (b) + (c))
#endif

// the fma chain fxc and DXVK make of hash12 in WE's volumetricsfront.frag, the jitter depends on every bit of it
float hash12 (vec2 p) {
#ifdef GL_ARB_gpu_shader5
    precise float x = fract (p.x * 43758.5469);
    precise float y = fract (p.y * 43758.5469);
    precise float d = x * (y + 19.19);
    d = fma (y, x + 19.19, d);
    d = fma (x, x + 19.19, d);
    precise float a = d + x;
    precise float b = d + y;
    return fract (a * (b + a));
#else
    vec3 p3 = fract (vec3 (p.xyx) * 43758.5453);
    p3 += vec3 (dot (p3, p3.yzx + 19.19));
    return fract ((p3.x + p3.y) * p3.z);
#endif
}

)"
#include "WallpaperEngine/Render/Shaders/FogVisibility.inc"
			     R"(
void main () {
    vec3 screenDepth = v_ScreenPos.xyz / v_ScreenPos.w;
    vec2 screenUV = gl_FragCoord.xy / u_BufferSize;
#if REVERSED
    float backDepth = texture (u_SceneDepth, screenUV).r;
    float limitDepth = texture (u_Back, screenUV).r;

    if (screenDepth.z - backDepth < 0.0) {
	discard;
    }

    backDepth = max (backDepth, limitDepth);
#else
    float backDepth = texture (u_SceneDepth, screenUV).r * 2.0 - 1.0;
    float limitDepth = texture (u_Back, screenUV).r;

    if (backDepth - screenDepth.z < 0.0) {
	discard;
    }

    backDepth = min (backDepth, limitDepth);
#endif

    vec4 worldStart = u_InverseViewProjection * vec4 (screenDepth, 1.0);
    vec4 worldEnd = u_InverseViewProjection * vec4 (screenDepth.xy, backDepth, 1.0);
    worldStart.xyz /= worldStart.w;
    worldEnd.xyz /= worldEnd.w;

    // the march in the order of operations volumetricsfront.frag has after fxc and DXVK: the ray, a start moved by a
    // share of its 1/(N+1) step and fma (ray, 1/(N+1), position) per sample. Which taps of the shadow atlas land on
    // which side of a texel is down to the last bit of the positions, a plain position += ray / (N + 1) flips some
    const float sampleCount = float (SAMPLES);
    const float stepShare = 1.0 / (sampleCount + 1.0);
    vec3 ray = worldEnd.xyz - worldStart.xyz;
    float invRadius = 1.0 / u_Radius;
    float maxLightScale = ((invRadius * length (ray)) * u_Intensity) * u_Density;
    vec3 position = worldStart.xyz;

#if SHADOW
    // WE's screen UV runs top down, this buffer bottom up
#if FULLSCREEN
    // WE rasterizes this triangle top down, v_HashPos holds its vertex values at the pixels where ours has them
    // precise: otherwise the driver moves the fma into the vertex shader and interpolates its result, which has other
    // last bits than interpolating first (checked against a replay of live WE: a third of the rows differed)
#ifdef GL_ARB_gpu_shader5
    precise float jitterU = fma (v_HashPos.x, 0.5, 0.5);
    precise float jitterV = fma (v_HashPos.y, -0.5, 0.5);
    vec2 jitterUV = vec2 (jitterU, jitterV);
#else
    vec2 jitterUV = vec2 (fma (v_HashPos.x, 0.5, 0.5), fma (v_HashPos.y, -0.5, 0.5));
#endif
#else
    vec2 jitterUV = screenDepth.xy * 0.5 + 0.5;
#endif
    position = fma (ray * stepShare, vec3 (hash12 (jitterUV)), position);
#endif

#if COOKIE
    vec3 shadowFactor = vec3 (0.0);
#else
    float shadowFactor = 0.0;
#endif

    for (int s = 0; s < SAMPLES; ++s) {
	position = fma (ray, vec3 (stepShare), position);
	vec3 lightDelta = position - u_LightOrigin;
	float sampleValue = exp2 (log2 (clamp (fma (-length (lightDelta), invRadius, 1.0), 0.0, 1.0)) * u_Exponent);
#if SHADOW && POINTLIGHT
	float shadowValue = 1.0;

	if (u_ShadowValid) {
	    vec4 shadowCoords = CalculateProjectedCoordsPoint (position, u_LightOrigin, u_PointProjection, u_ShadowTransform);
	    shadowValue = texture (u_ShadowAtlas, shadowCoords.xyz);
	}
#elif SHADOW
	if (u_ShadowValid) {
	    vec4 shadowCoords = u_ShadowMatrix * vec4 (position, 1.0);
	    shadowCoords.xyz /= shadowCoords.w;
	    shadowCoords.xy = (shadowCoords.xy * vec2 (0.525, -0.525) + vec2 (0.5)) * u_ShadowTransform.zw + u_ShadowTransform.xy;
	    sampleValue *= texture (u_ShadowAtlas, shadowCoords.xyz);
	}
#endif
#if COOKIE
	// the cookie is projected through the light's own camera, a little bigger than its frustum
	vec4 uvs = u_LightViewProjection * vec4 (position, 1.0);
	uvs.xyz /= uvs.w;
	vec3 cookieColor = texture (u_Cookie, uvs.xy * vec2 (0.525, -0.525) + vec2 (0.5)).rgb;
#elif !POINTLIGHT
	sampleValue *= smoothstep (u_SpotOuter, u_SpotInner, dot (normalize (lightDelta), u_SpotForward));
#endif
#if FOG_DIST || FOG_HEIGHT
	sampleValue *= sampleValue * fogVisibility (length (u_EyePosition - position), position.y);
#endif
#if COOKIE
	shadowFactor = fma (vec3 (sampleValue), cookieColor, shadowFactor);
#elif SHADOW && POINTLIGHT
	shadowFactor = fma (shadowValue, sampleValue, shadowFactor);
#else
	shadowFactor += sampleValue;
#endif
    }

#if SCATTERING
    // WE 2.9 (common_volumetrics.h): the light saturates with the optical depth of the ray through the volume
    float opticalDistance = length (ray) * invRadius;
#if POINTLIGHT
    opticalDistance *= 0.5;
#endif
    float scattering = (1.0 - exp (-u_Density * opticalDistance)) * 0.25;
    fragColor = vec4 (scattering * u_Intensity * (shadowFactor / sampleCount) * u_Color, 1.0);
#else
#if POINTLIGHT
    const float averageShare = 0.5 / sampleCount;
#else
    const float averageShare = 1.0 / sampleCount;
#endif
    fragColor = vec4 (((maxLightScale * shadowFactor) * averageShare) * u_Color * 0.1, 1.0);
#endif
}
)";

// assets/shaders/blur_k3.frag
const char* kBlurFragment = R"(
uniform sampler2D g_Texture0;
uniform vec2 u_Direction;
in vec2 v_TexCoord;
out vec4 fragColor;

void main () {
    vec3 albedo = texture (g_Texture0, v_TexCoord + u_Direction).rgb * 0.25 + texture (g_Texture0, v_TexCoord).rgb * 0.5
	+ texture (g_Texture0, v_TexCoord - u_Direction).rgb * 0.25;
    fragColor = vec4 (albedo, 1.0);
}
)";

const char* kCompositeFragment = R"(
uniform sampler2D g_Texture0;
in vec2 v_TexCoord;
out vec4 fragColor;

void main () {
    fragColor = texture (g_Texture0, v_TexCoord);
}
)";

// WE 2.9: the eye depth of the scene's depth copy (common_depth.h LinearizeSceneDepth), shared by the combine and the
// depth aware blur
const char* kSceneEyeDepth = R"(
uniform sampler2D u_SceneDepth;
uniform mat4 u_InverseViewProjection;
uniform vec3 u_Eye;
uniform vec3 u_Forward;

float sceneEyeDepth (vec2 uv) {
#if REVERSED
    float depth = texture (u_SceneDepth, uv).r;
#else
    float depth = texture (u_SceneDepth, uv).r * 2.0 - 1.0;
#endif
    vec4 world = u_InverseViewProjection * vec4 (uv * 2.0 - 1.0, depth, 1.0);
    return dot (world.xyz / world.w - u_Eye, u_Forward);
}

// common_depth.h CalculateVolumetricsDepthWeight
float depthWeight (float targetDepth, float sampleDepth) {
    float threshold = max (abs (targetDepth) * 0.02, 0.01);
    float delta = abs (sampleDepth - targetDepth) / threshold;
    return 1.0 / (1.0 + delta * delta);
}
)";

// assets/shaders/volumetricscombine.frag (WE 2.9): the light becomes a color and an opacity blended over the scene,
// upscaled from the light buffer by the scene's depth with DEPTHAWARE (quality medium and up)
const char* kCombineFragment = R"(
uniform sampler2D g_Texture0;
uniform vec2 u_LowResolution;
in vec2 v_TexCoord;
out vec4 fragColor;

vec4 composeVolumetrics (vec3 color) {
    float energy = max (color.r, max (color.g, color.b));
    float opacity = 1.0 - exp (-energy);
    return vec4 (color / max (energy, 0.0001), opacity);
}

void main () {
#if DEPTHAWARE
    vec2 lowTexel = 1.0 / u_LowResolution;
    vec2 lowPosition = v_TexCoord * u_LowResolution - vec2 (0.5);
    vec2 lowBase = floor (lowPosition);
    vec2 lowFraction = fract (lowPosition);
    vec2 uv00 = clamp ((lowBase + vec2 (0.5, 0.5)) * lowTexel, lowTexel * 0.5, 1.0 - lowTexel * 0.5);
    vec2 uv10 = clamp ((lowBase + vec2 (1.5, 0.5)) * lowTexel, lowTexel * 0.5, 1.0 - lowTexel * 0.5);
    vec2 uv01 = clamp ((lowBase + vec2 (0.5, 1.5)) * lowTexel, lowTexel * 0.5, 1.0 - lowTexel * 0.5);
    vec2 uv11 = clamp ((lowBase + vec2 (1.5, 1.5)) * lowTexel, lowTexel * 0.5, 1.0 - lowTexel * 0.5);
    float targetDepth = sceneEyeDepth (v_TexCoord);
    vec4 weights = vec4 ((1.0 - lowFraction.x) * (1.0 - lowFraction.y), lowFraction.x * (1.0 - lowFraction.y),
	(1.0 - lowFraction.x) * lowFraction.y, lowFraction.x * lowFraction.y);
    weights *= vec4 (depthWeight (targetDepth, sceneEyeDepth (uv00)), depthWeight (targetDepth, sceneEyeDepth (uv10)),
	depthWeight (targetDepth, sceneEyeDepth (uv01)), depthWeight (targetDepth, sceneEyeDepth (uv11)));
    vec4 color = texture (g_Texture0, uv00) * weights.x + texture (g_Texture0, uv10) * weights.y
	+ texture (g_Texture0, uv01) * weights.z + texture (g_Texture0, uv11) * weights.w;
    color /= max (dot (weights, vec4 (1.0)), 0.00001);
#else
    vec4 color = texture (g_Texture0, v_TexCoord);
#endif
    fragColor = composeVolumetrics (color.rgb);
}
)";

// assets/shaders/blur_k3.frag with DEPTHAWARE (WE 2.9, quality ultra): a 3x3 tent weighted by the scene's depth
const char* kDepthAwareBlurFragment = R"(
uniform sampler2D g_Texture0;
uniform vec2 u_Texel;
in vec2 v_TexCoord;
out vec4 fragColor;

vec4 tap (vec2 uv, vec2 offset, float spatialWeight, float targetDepth) {
    vec2 sampleUv = clamp (uv + offset * u_Texel, u_Texel * 0.5, 1.0 - u_Texel * 0.5);
    float weight = spatialWeight * depthWeight (targetDepth, sceneEyeDepth (sampleUv));
    return vec4 (texture (g_Texture0, sampleUv).rgb * weight, weight);
}

void main () {
    vec2 uv = v_TexCoord;
    float targetDepth = sceneEyeDepth (uv);
    vec4 color = vec4 (texture (g_Texture0, uv).rgb * 4.0, 4.0);
    color += tap (uv, vec2 (-1.0, -1.0), 1.0, targetDepth);
    color += tap (uv, vec2 (0.0, -1.0), 2.0, targetDepth);
    color += tap (uv, vec2 (1.0, -1.0), 1.0, targetDepth);
    color += tap (uv, vec2 (-1.0, 0.0), 2.0, targetDepth);
    color += tap (uv, vec2 (1.0, 0.0), 2.0, targetDepth);
    color += tap (uv, vec2 (-1.0, 1.0), 1.0, targetDepth);
    color += tap (uv, vec2 (0.0, 1.0), 2.0, targetDepth);
    color += tap (uv, vec2 (1.0), 1.0, targetDepth);
    fragColor = vec4 (color.rgb / max (color.a, 0.00001), 1.0);
}
)";

// assets/shaders/volumetricsdirectional.frag (WE 2.9): from the near plane to the scene's depth, at most the light's
// distance, through the light's three shadow cascades (blended where one ends) with SHADOW
const char* kDirectionalFragment = R"(
uniform sampler2D u_SceneDepth;
uniform mat4 u_InverseViewProjection;
uniform vec3 u_Color;
uniform float u_Thickness;
uniform float u_Distance;
uniform bool u_ShadowValid;
uniform vec3 u_EyePosition;
uniform vec4 g_FogDistanceParams;
uniform vec4 g_FogHeightParams;
#if SHADOW
uniform sampler2DShadow u_ShadowAtlas;
uniform mat4 u_Cascade[3];
uniform vec4 u_CascadeTransform[3];
#endif
in vec2 v_TexCoord;
out vec4 fragColor;

float hash12 (vec2 p) {
    vec3 p3 = fract (vec3 (p.xyx) * 43758.5453);
    p3 += vec3 (dot (p3, p3.yzx + 19.19));
    return fract ((p3.x + p3.y) * p3.z);
}

)"
#include "WallpaperEngine/Render/Shaders/FogVisibility.inc"
				   R"(
#if SHADOW
// the cascades are built for reversed depth (REVERSEDEPTH on every pass)
vec4 cascadeCoords (vec3 worldPos, mat4 cascade) {
    vec4 proj = cascade * vec4 (worldPos, 1.0);
    proj.xyz /= proj.w;
    proj.w = step (1.0, dot (vec3 (1.0), vec3 (step (vec2 (0.99), abs (proj.xy)), step (proj.z, 0.01))));
    proj.xy = proj.xy * 0.5 + 0.5;
    proj.y = 1.0 - proj.y;
    return proj;
}

float sampleCascade (vec4 coords, vec4 atlasTransform) {
    return texture (u_ShadowAtlas, vec3 (coords.xy * atlasTransform.zw + atlasTransform.xy, coords.z));
}

float cascadeShadow (vec3 worldPos, int first) {
    vec4 projected = cascadeCoords (worldPos, u_Cascade[first]);
    float shadow = sampleCascade (projected, u_CascadeTransform[first]);
    float edge = max (abs (projected.x * 2.0 - 1.0), abs (projected.y * 2.0 - 1.0));

    if (edge > 0.8) {
	vec4 next = cascadeCoords (worldPos, u_Cascade[first + 1]);

	if (next.w < 0.5) {
	    shadow = mix (shadow, sampleCascade (next, u_CascadeTransform[first + 1]), smoothstep (0.8, 0.99, edge));
	}
    }

    return shadow;
}

float directionalShadow (vec3 worldPos) {
    if (cascadeCoords (worldPos, u_Cascade[0]).w < 0.5) {
	return cascadeShadow (worldPos, 0);
    }
    if (cascadeCoords (worldPos, u_Cascade[1]).w < 0.5) {
	return cascadeShadow (worldPos, 1);
    }

    vec4 last = cascadeCoords (worldPos, u_Cascade[2]);
    return last.w < 0.5 ? sampleCascade (last, u_CascadeTransform[2]) : 1.0;
}
#endif

void main () {
    vec2 ndc = v_TexCoord * 2.0 - 1.0;
#if REVERSED
    float nearDepth = 1.0;
    float backDepth = texture (u_SceneDepth, v_TexCoord).r;
#else
    float nearDepth = -1.0;
    float backDepth = texture (u_SceneDepth, v_TexCoord).r * 2.0 - 1.0;
#endif
    vec4 start4 = u_InverseViewProjection * vec4 (ndc, nearDepth, 1.0);
    vec4 end4 = u_InverseViewProjection * vec4 (ndc, backDepth, 1.0);
    vec3 worldStart = start4.xyz / start4.w;
    vec3 worldRay = end4.xyz / end4.w - worldStart;
    float worldRayLength = length (worldRay);
    float rayLength = min (worldRayLength, max (u_Distance, 0.0001));
    vec3 rayDirection = worldRay / max (worldRayLength, 0.0001);
    const float sampleCount = float (SAMPLES);
    vec3 worldStep = rayDirection * (rayLength / (sampleCount + 1.0));
    // WE's screen UV runs top down
    worldStart += worldStep * hash12 (vec2 (v_TexCoord.x, 1.0 - v_TexCoord.y));
    float lightFactor = 0.0;
    float unshadowedFactor = 0.0;

    for (int s = 0; s < SAMPLES; ++s) {
	worldStart += worldStep;
	float lightSample = 1.0;
#if SHADOW
	if (u_ShadowValid) {
	    lightSample = directionalShadow (worldStart);
	}
#endif
	float mediumVisibility = 1.0;
#if FOG_DIST || FOG_HEIGHT
	mediumVisibility = fogVisibility (length (u_EyePosition - worldStart), worldStart.y);
#endif
	lightFactor += lightSample * mediumVisibility;
	unshadowedFactor += mediumVisibility;
    }

    float shadowVisibility = pow (clamp (lightFactor / max (unshadowedFactor, 0.0001), 0.0, 1.0), 1.5);
    lightFactor = shadowVisibility * (unshadowedFactor / sampleCount);
    float scattering = (1.0 - exp (-u_Thickness * rayLength * 0.03)) * 0.25;
    fragColor = vec4 (scattering * lightFactor * u_Color, 1.0);
}
)";

std::string shaderHeader (const std::string& defines) {
    return std::string ("#version 330\n") + (DepthRange::supported () ? "#define REVERSED 1\n" : "") + defines;
}

GLuint compile (const std::string& defines, const char* vertex, const char* fragment) {
    const std::string header = shaderHeader (defines);
    const std::string vertexSource = header + vertex;
    const std::string fragmentSource = header + fragment;

    return Helpers::linkLogged (vertexSource.c_str (), fragmentSource.c_str (), "Volumetrics shader");
}

GLuint compileScreen (const std::string& defines, const std::string& fragment) {
    return Helpers::linkLogged (
	Helpers::kScreenVertex, (shaderHeader (defines) + fragment).c_str (), "Volumetrics shader"
    );
}

// +1 when the triangles wind counterclockwise seen from outside the (convex) mesh, -1 when clockwise
float outwardWinding (
    const std::vector<glm::vec3>& vertices, const std::vector<GLushort>& indices, const glm::vec3& inside
) {
    float sum = 0.0f;

    for (size_t i = 0; i + 2 < indices.size (); i += 3) {
	const glm::vec3& a = vertices[indices[i]];
	const glm::vec3 normal = glm::cross (vertices[indices[i + 1]] - a, vertices[indices[i + 2]] - a);
	sum += glm::dot (normal, a - inside) > 0.0f ? 1.0f : -1.0f;
    }

    return sum >= 0.0f ? 1.0f : -1.0f;
}

}

Volumetrics::Volumetrics (Wallpapers::CScene& scene) :
    m_scene (scene), m_quality (scene.getContext ().getApp ().getContext ().settings.general.volumetricsQuality) { }

Volumetrics::~Volumetrics () {
    this->release ();

    for (const GLuint program :
	 { this->m_backProgram, this->m_blurProgram, this->m_compositeProgram, this->m_combineProgram,
	   this->m_depthAwareBlurProgram, this->m_directionalPrograms[0], this->m_directionalPrograms[1] }) {
	if (program != GL_NONE) {
	    glDeleteProgram (program);
	}
    }

    for (const auto& kind : this->m_frontPrograms) {
	for (const auto& programs : kind) {
	    for (const GLuint program : programs.value_or (std::array<GLuint, 2> {})) {
		glDeleteProgram (program);
	    }
	}
    }

    destroyTarget (this->m_sceneDepth);

    for (auto* mesh : { &this->m_sphere, &this->m_cone, &this->m_box, &this->m_fullscreen }) {
	if (mesh->vao != GL_NONE) {
	    glDeleteBuffers (1, &mesh->vertices);
	    glDeleteBuffers (1, &mesh->indices);
	    glDeleteVertexArrays (1, &mesh->vao);
	}
    }
}

GLint Volumetrics::locate (GLuint program, const char* name) {
    const std::pair<GLuint, uintptr_t> key { program, reinterpret_cast<uintptr_t> (name) };
    const auto found = m_locations.find (key);

    if (found != m_locations.end ()) {
	return found->second;
    }

    return m_locations.emplace (key, glGetUniformLocation (program, name)).first->second;
}

void Volumetrics::upload (Mesh& mesh, const std::vector<glm::vec3>& vertices, const std::vector<GLushort>& indices) {
    glGenVertexArrays (1, &mesh.vao);
    glBindVertexArray (mesh.vao);
    glGenBuffers (1, &mesh.vertices);
    glBindBuffer (GL_ARRAY_BUFFER, mesh.vertices);
    glBufferData (
	GL_ARRAY_BUFFER, static_cast<GLsizeiptr> (vertices.size () * sizeof (glm::vec3)), vertices.data (),
	GL_STATIC_DRAW
    );
    glGenBuffers (1, &mesh.indices);
    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, mesh.indices);
    glBufferData (
	GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr> (indices.size () * sizeof (GLushort)), indices.data (),
	GL_STATIC_DRAW
    );
    mesh.indexCount = static_cast<GLsizei> (indices.size ());
    glEnableVertexAttribArray (0);
    glVertexAttribPointer (0, 3, GL_FLOAT, GL_FALSE, sizeof (glm::vec3), nullptr);
}

void Volumetrics::setup () {
    // the light's volume, a unit sphere: poles, then 23 rings of 25 vertices (seam doubled) every 7.5
    // degrees from the top, 24 slices
    std::vector<glm::vec3> vertices = { { 0.0f, 1.0f, 0.0f }, { 0.0f, -1.0f, 0.0f } };

    for (int ring = 1; ring < 24; ring++) {
	const float latitude = static_cast<float> (ring) * 0.1308997f;

	for (int slice = 0; slice <= 24; slice++) {
	    const float longitude = static_cast<float> (slice) * 0.2617994f;
	    vertices.emplace_back (
		std::cos (longitude) * std::sin (latitude), std::cos (latitude),
		std::sin (longitude) * std::sin (latitude)
	    );
	}
    }

    std::vector<GLushort> indices;

    for (int ring = 0; ring < 22; ring++) {
	for (int slice = 0; slice < 24; slice++) {
	    const auto a = static_cast<GLushort> (2 + 25 * ring + slice);
	    const auto c = static_cast<GLushort> (a + 25);
	    indices.insert (
		indices.end (),
		{ a, static_cast<GLushort> (a + 1), c, static_cast<GLushort> (a + 1), static_cast<GLushort> (c + 1), c }
	    );
	}
    }

    for (int slice = 0; slice < 24; slice++) {
	indices.insert (indices.end (), { 0, static_cast<GLushort> (3 + slice), static_cast<GLushort> (2 + slice) });
	indices.insert (
	    indices.end (), { 1, static_cast<GLushort> (552 + slice), static_cast<GLushort> (553 + slice) }
	);
    }

    WallpaperEngine::Render::Volumetrics::upload (this->m_sphere, vertices, indices);
    this->m_sphere.winding = outwardWinding (vertices, indices, glm::vec3 (0.0f));

    // spot lights without a cookie: a cylinder in the light's clip space (a cone in the world) with 32 sides, depth 0
    // at the near plane and 1 at the far one, the caps fanned out from (0.5, 0.5)
    vertices = { { 0.5f, 0.5f, 0.0f }, { 0.5f, 0.5f, 1.0f } };
    indices.clear ();

    for (int side = 0; side < 32; side++) {
	const float angle = static_cast<float> (side) * 0.03125f * glm::two_pi<float> ();
	const float next = angle + 0.19634955f;
	const auto base = static_cast<GLushort> (vertices.size () & 0xFFFF);

	vertices.emplace_back (std::sin (angle), -std::cos (angle), 1.0f);
	vertices.emplace_back (std::sin (next), -std::cos (next), 1.0f);
	vertices.emplace_back (std::sin (angle), -std::cos (angle), 0.0f);
	vertices.emplace_back (std::sin (next), -std::cos (next), 0.0f);
	indices.insert (
	    indices.end (),
	    { static_cast<GLushort> (base + 2), base, static_cast<GLushort> (base + 1),
	      static_cast<GLushort> (base + 2), static_cast<GLushort> (base + 1), static_cast<GLushort> (base + 3), 1,
	      static_cast<GLushort> (base + 1), base, 0, static_cast<GLushort> (base + 2),
	      static_cast<GLushort> (base + 3) }
	);
    }

    WallpaperEngine::Render::Volumetrics::upload (this->m_cone, vertices, indices);
    this->m_cone.winding = outwardWinding (vertices, indices, glm::vec3 (0.0f, 0.0f, 0.5f));
    // cookie spots: the whole frustum as a box in the light's clip space
    vertices = { { -1.0f, -1.0f, 1.0f }, { 1.0f, -1.0f, 1.0f }, { 1.0f, 1.0f, 1.0f }, { -1.0f, 1.0f, 1.0f },
		 { -1.0f, -1.0f, 0.0f }, { 1.0f, -1.0f, 0.0f }, { 1.0f, 1.0f, 0.0f }, { -1.0f, 1.0f, 0.0f } };
    indices = { 1, 0, 2, 2, 0, 3, 4, 5, 6, 4, 6, 7, 3, 0, 4, 3, 4, 7,
		1, 2, 5, 5, 2, 6, 2, 3, 6, 6, 3, 7, 0, 1, 5, 0, 5, 4 };
    WallpaperEngine::Render::Volumetrics::upload (this->m_box, vertices, indices);
    this->m_box.winding = outwardWinding (vertices, indices, glm::vec3 (0.0f, 0.0f, 0.5f));
    WallpaperEngine::Render::Volumetrics::upload (
	this->m_fullscreen, { { -1.0f, -1.0f, 0.0f }, { -1.0f, 3.0f, 0.0f }, { 3.0f, -1.0f, 0.0f } }, { 0, 1, 2 }
    );

    // WE 2.9's volumetricscombine composes instead of adding; older assets keep the plain addition
    try {
	const auto& assets = *this->m_scene.getScene ().project.assetLocator;

	this->m_composes
	    = assets.fragmentShader ("volumetricscombine").find ("ComposeVolumetrics") != std::string::npos;
    } catch (const std::exception&) {
	this->m_composes = false;
    }

    std::string fog = this->m_composes ? "#define SCATTERING 1\n" : "";

    if (this->m_scene.hasDistanceFog ()) {
	fog += "#define FOG_DIST 1\n";
    }
    if (this->m_scene.hasHeightFog ()) {
	fog += "#define FOG_HEIGHT 1\n";
    }

    this->m_fogDefines = fog;

    this->m_backProgram = compile ("", kVolumeVertex, kBackFragment);

    this->m_blurProgram = compileScreen ("", kBlurFragment);
    this->m_compositeProgram = compileScreen ("", kCompositeFragment);

    if (this->m_composes) {
	const std::string depthAware = this->m_quality >= 2 ? "#define DEPTHAWARE 1\n" : "";

	this->m_combineProgram = compileScreen (depthAware, std::string (kSceneEyeDepth) + kCombineFragment);

	if (this->m_quality >= 4) {
	    this->m_depthAwareBlurProgram = compileScreen ("", std::string (kSceneEyeDepth) + kDepthAwareBlurFragment);
	}
    }
}

void Volumetrics::allocate (const glm::ivec2 size) {
    this->release ();
    this->m_size = size;
    // the light buffer is 8 bit unless the scene renders in HDR (format 1 or 15); WE 2.9 always takes format 15
    const bool hdr = this->m_scene.isHDR () || this->m_composes;
    for (RenderTarget* target : { &this->m_light, &this->m_lightB }) {
	createTarget (
	    *target, size, hdr ? GL_RGBA16F : GL_RGBA8, hdr ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE, GL_RGBA, GL_LINEAR
	);
    }
    createTarget (this->m_back, size, GL_R32F, GL_FLOAT, GL_RED);
    // shared by the back pass and the light buffer
    glGenRenderbuffers (1, &this->m_backDepth);
    glBindRenderbuffer (GL_RENDERBUFFER, this->m_backDepth);
    glRenderbufferStorage (GL_RENDERBUFFER, GL_DEPTH_COMPONENT32F, size.x, size.y);
    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_back.framebuffer);
    glFramebufferRenderbuffer (GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, this->m_backDepth);
    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_light.framebuffer);
    glFramebufferRenderbuffer (GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, this->m_backDepth);
}

void Volumetrics::release () {
    if (this->m_light.texture == GL_NONE) {
	return;
    }

    destroyTarget (this->m_light);
    destroyTarget (this->m_lightB);
    destroyTarget (this->m_back);
    glDeleteRenderbuffers (1, &this->m_backDepth);
    this->m_backDepth = GL_NONE;
}

glm::vec3 Volumetrics::approximateNormalize (const glm::vec3& vector) {
    const float lengthSquared = glm::dot (vector, vector);
    const auto guess = std::bit_cast<float> (0x5F375A86u - (std::bit_cast<uint32_t> (lengthSquared) >> 1));
    const float inverse = (1.5f - lengthSquared * 0.5f * guess * guess) * guess;

    return vector * inverse;
}

glm::mat4
Volumetrics::spotViewProjection (const Data::Model::Light& light, const glm::mat4& world, const bool orthographic) {
    // the light looks down its x axis (view rows z, y, -x of the normalized world axes) through a
    // right handed PerspectiveFov of twice the outer cone, aspect 1, near 0.05 (1 in orthographic
    // scenes), far the radius. Depth runs 0..1 like Direct3D, the cone mesh is built in that space
    const glm::vec3 x = approximateNormalize (glm::vec3 (world[0]));
    const glm::vec3 y = approximateNormalize (glm::vec3 (world[1]));
    const glm::vec3 z = approximateNormalize (glm::vec3 (world[2]));
    const glm::vec3 origin (world[3]);
    glm::mat4 view (1.0f);

    for (int i = 0; i < 3; i++) {
	view[i][0] = z[i];
	view[i][1] = y[i];
	view[i][2] = -x[i];
    }

    view[3][0] = -glm::dot (z, origin);
    view[3][1] = -glm::dot (y, origin);
    view[3][2] = glm::dot (x, origin);

    return spotProjection (light, orthographic) * view;
}

glm::mat4 Volumetrics::spotProjection (const Data::Model::Light& light, const bool orthographic) {
    const float near = orthographic ? 1.0f : 0.05f;
    const float far = std::max (light.radius->value->getFloat (), near + 0.01f);
    const float height = 1.0f / std::tan (light.outerCone->value->getFloat () * Maths::DEG_TO_RAD);
    const float range = far / (near - far);
    glm::mat4 projection (0.0f);

    projection[0][0] = height;
    projection[1][1] = height;
    projection[2][2] = range;
    projection[2][3] = -1.0f;
    projection[3][2] = range * near;

    return projection;
}

void Volumetrics::copySceneDepth (const GLint framebuffer) {
    // nothing was drawn since the light before this one
    if (this->m_depthFrom == framebuffer) {
	return;
    }

    this->m_depthFrom = framebuffer;

    // _rt_volumetricsBack is a depth only target the size of the output, filled from the bound target's depth before
    // every light (render target vtable slot 8 -> CopyResource). A target of another size (a layer buffer) can't be
    // copied, the texture keeps what it had
    const auto fbo = this->m_scene.getFBO ();
    const glm::ivec2 size (fbo->getRealWidth (), fbo->getRealHeight ());

    if (size != this->m_sceneDepthSize) {
	destroyTarget (this->m_sceneDepth);
	this->m_sceneDepthSize = size;
	createTarget (this->m_sceneDepth, size, GL_DEPTH_COMPONENT32F, GL_FLOAT, GL_DEPTH_COMPONENT);
	glDrawBuffer (GL_NONE);
	glReadBuffer (GL_NONE);
	// passes leave their own depthwrite behind, and clears honor it
	glDepthMask (GL_TRUE);
	clearDepth (static_cast<GLfloat> (DepthRange::farDepth ()));
	DrawStats::bindFramebuffer (GL_FRAMEBUFFER, framebuffer);
    }

    if (this->m_scene.copyMultisampleDepth (static_cast<GLuint> (framebuffer), this->m_sceneDepth.framebuffer, size)) {
	return;
    }

    GLint type = GL_NONE;
    GLint renderbuffer = GL_NONE;
    glGetFramebufferAttachmentParameteriv (
	GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type
    );

    if (framebuffer == 0 || type != GL_RENDERBUFFER) {
	return;
    }

    glGetFramebufferAttachmentParameteriv (
	GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &renderbuffer
    );

    GLint previousRenderbuffer = 0;
    GLint width = 0;
    GLint height = 0;
    glGetIntegerv (GL_RENDERBUFFER_BINDING, &previousRenderbuffer);
    glBindRenderbuffer (GL_RENDERBUFFER, renderbuffer);
    glGetRenderbufferParameteriv (GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &width);
    glGetRenderbufferParameteriv (GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &height);
    glBindRenderbuffer (GL_RENDERBUFFER, previousRenderbuffer);

    if (glm::ivec2 (width, height) != size) {
	return;
    }

    DrawStats::bindFramebuffer (GL_READ_FRAMEBUFFER, framebuffer);
    DrawStats::bindFramebuffer (GL_DRAW_FRAMEBUFFER, this->m_sceneDepth.framebuffer);
    DrawStats::blit (0, 0, size.x, size.y, 0, 0, size.x, size.y, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, framebuffer);
}

Volumetrics::LightVolume Volumetrics::measureLightVolume (
    const Data::Model::Light& light, const glm::mat4& world, const bool spot, const bool cookie, const float radius,
    const glm::vec3& probe, const glm::vec3& eye, const glm::vec3& forward, const bool orthographic
) {
    glm::mat4 volume;
    bool inside;

    const glm::mat4 lightViewProjection = spot ? spotViewProjection (light, world, orthographic) : glm::mat4 (1.0f);

    if (cookie) {
	// the eye is inside the frustum's planes of the light's
	// +824 matrix, which has reversed depth (z' = w - z here). That gives 0 <= z <= 2w: the near plane counts, the
	// far one practically never does (2w lies past the camera's infinite distance once far > 2 near)
	volume = glm::inverse (lightViewProjection);

	const glm::vec4 clip = lightViewProjection * glm::vec4 (eye + forward * 0.1f, 1.0f);

	inside
	    = std::abs (clip.x) <= clip.w && std::abs (clip.y) <= clip.w && clip.z >= 0.0f && clip.z <= 2.0f * clip.w;
    } else if (spot) {
	// the cone is drawn from the light's clip space, whose inverse also gives the cone's radius at the far plane.
	// The eye is inside when it's in front of the light, no further than the radius and within the cone there
	volume = glm::inverse (lightViewProjection);

	const glm::vec3 direction = glm::normalize (glm::vec3 (world[0]));
	const float along = glm::dot (direction, probe);
	const float across = glm::length (probe - direction * along);
	const glm::vec4 center = volume * glm::vec4 (0.0f, 0.0f, 1.0f, 1.0f);
	const glm::vec4 edge = volume * glm::vec4 (0.0f, 1.0f, 1.0f, 1.0f);
	const float farRadius = glm::length (glm::vec3 (edge) / edge.w - glm::vec3 (center) / center.w);

	inside = along > 0.0f && radius >= along && along / radius * farRadius >= across;
    } else {
	volume = world * glm::scale (glm::mat4 (1.0f), glm::vec3 (radius));
	inside = radius * radius > glm::dot (probe, probe);
    }

    return { volume, lightViewProjection, inside };
}

void Volumetrics::drawBackSide (const LightDraw& draw, const bool nearIsFront) {
    const Mesh& mesh = draw.mesh;
    const glm::ivec2& size = draw.size;
    const glm::mat4& viewProjection = draw.viewProjection;
    const glm::mat4& volume = draw.geometry.volume;

    glBindVertexArray (mesh.vao);
    glViewport (0, 0, size.x, size.y);
    glEnable (GL_CULL_FACE);
    glFrontFace (GL_CCW);
    glCullFace (nearIsFront ? GL_FRONT : GL_BACK);
    glDisable (GL_BLEND);
    glEnable (GL_DEPTH_TEST);
    glDepthMask (GL_TRUE);
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_back.framebuffer);
    const auto far = static_cast<GLfloat> (DepthRange::farDepth ());
    clearColor ({ far, 0.0f, 0.0f, 0.0f });
    clearDepth (1.0f - far);
    glDepthFunc (DepthRange::depthFunc (GL_GREATER));
    DrawStats::useProgram (this->m_backProgram);
    glUniformMatrix4fv (this->locate (this->m_backProgram, "u_ViewProjection"), 1, GL_FALSE, &viewProjection[0][0]);
    glUniformMatrix4fv (this->locate (this->m_backProgram, "u_Volume"), 1, GL_FALSE, &volume[0][0]);
    glUniform3f (this->locate (this->m_backProgram, "u_MeshScale"), 1.0f, 1.0f, 1.0f);
    DrawStats::elements (GL_TRIANGLES, mesh.indexCount, GL_UNSIGNED_SHORT, nullptr);
}

void Volumetrics::startLightBuffer () {
    if (!this->m_pending) {
	clearColor ();
	this->m_pending = true;
    }
}

void Volumetrics::drawFrontSide (const LightDraw& draw, const bool nearIsFront) {
    const Mesh& mesh = draw.mesh;
    const glm::ivec2& size = draw.size;
    const glm::mat4& viewProjection = draw.viewProjection;
    const glm::mat4& volume = draw.geometry.volume;
    const glm::mat4& lightViewProjection = draw.geometry.lightViewProjection;
    const bool inside = draw.geometry.inside;
    const Data::Model::Light& light = draw.light;
    const glm::mat4& world = draw.world;
    const Shadow* shadow = draw.shadow;
    const glm::vec3& origin = draw.origin;
    const float radius = draw.radius;
    const bool spot = draw.spot;
    const bool cookie = draw.cookie;
    const bool shadowed = draw.shadowed;
    const auto& fog = this->m_scene.getFog ();

    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_light.framebuffer);
    this->startLightBuffer ();
    clearDepth (static_cast<GLfloat> (DepthRange::farDepth ()));

    glDepthFunc (DepthRange::depthFunc (GL_LESS));
    glCullFace (nearIsFront ? GL_BACK : GL_FRONT);
    glEnable (GL_BLEND);
    glBlendEquation (GL_FUNC_ADD);
    glBlendFunc (GL_ONE, GL_ONE);

    const GLuint program = this->frontProgram (cookie ? 2 : spot ? 1 : 0, shadowed, inside);
    // WE 2.9 scales it by volumetricsscattering
    const glm::vec3 color
	= light.color->value->getVec3 () * (this->m_composes ? light.volumetricsScattering->value->getFloat () : 1.0f);
    const glm::vec3 spotForward (world[0]);

    DrawStats::useProgram (program);
    glActiveTexture (GL_TEXTURE1);
    glBindTexture (GL_TEXTURE_2D, this->m_sceneDepth.texture);
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, this->m_back.texture);
    glUniform1i (this->locate (program, "u_Back"), 0);
    glUniform1i (this->locate (program, "u_SceneDepth"), 1);
    glUniformMatrix4fv (this->locate (program, "u_LightViewProjection"), 1, GL_FALSE, &lightViewProjection[0][0]);

    if (cookie) {
	// the light's own cookie texture (light +816)
	const auto texture = this->m_scene.cookieTexture (light.cookie);

	glActiveTexture (GL_TEXTURE2);
	glBindTexture (GL_TEXTURE_2D, texture->getTextureID (0));
	glActiveTexture (GL_TEXTURE0);
	glUniform1i (this->locate (program, "u_Cookie"), 2);
    }
    // g_RenderVar0 = the tile's atlas transform, g_RenderVar3 = the point projection, g_AltModelMatrix = the spot's
    // matrix, the atlas on g_Texture0 with WE's comparison sampler (CFBO::setupDepthOnly)
    const bool shadowValid = shadowed && shadow != nullptr && shadow->atlasTransform != nullptr;

    glUniform1i (this->locate (program, "u_ShadowValid"), shadowValid ? 1 : 0);
    // also when it is never read: a shadow sampler on the unit of a plain one makes the draw invalid
    glUniform1i (this->locate (program, "u_ShadowAtlas"), 3);

    if (shadowValid) {
	glActiveTexture (GL_TEXTURE3);
	glBindTexture (GL_TEXTURE_2D, this->m_scene.getShadowAtlas ()->getTextureID (0));
	glActiveTexture (GL_TEXTURE0);
	glUniformMatrix4fv (this->locate (program, "u_ShadowMatrix"), 1, GL_FALSE, &shadow->matrix[0][0]);
	glUniform4fv (this->locate (program, "u_ShadowTransform"), 1, &(*shadow->atlasTransform)[0]);
	glUniform4fv (this->locate (program, "u_PointProjection"), 1, &shadow->pointProjection[0]);
	glUniform2fv (this->locate (program, "u_PointScale"), 1, &shadow->pointScale[0]);
    }

    glUniformMatrix4fv (this->locate (program, "u_ViewProjection"), 1, GL_FALSE, &viewProjection[0][0]);
    glUniformMatrix4fv (this->locate (program, "u_Volume"), 1, GL_FALSE, &volume[0][0]);
    glUniformMatrix4fv (
	this->locate (program, "u_InverseViewProjection"), 1, GL_FALSE, &this->m_inverseViewProjection[0][0]
    );
    // volumetricsfront.vert pulls the cone's sides in a little, the sphere stays as it is
    glUniform3f (this->locate (program, "u_MeshScale"), spot ? 0.99f : 1.0f, spot ? 0.99f : 1.0f, 1.0f);
    glUniform2f (this->locate (program, "u_BufferSize"), static_cast<float> (size.x), static_cast<float> (size.y));
    glUniform3fv (this->locate (program, "u_LightOrigin"), 1, &origin[0]);
    // g_RenderVar1.x is 99% of the radius, the falloff ends just inside the mesh
    glUniform1f (this->locate (program, "u_Radius"), radius * 0.99f);
    glUniform1f (this->locate (program, "u_Intensity"), light.intensity->value->getFloat ());
    glUniform1f (this->locate (program, "u_Density"), light.density->value->getFloat ());
    glUniform1f (this->locate (program, "u_Exponent"), light.volumetricsExponent->value->getFloat ());
    glUniform3fv (this->locate (program, "u_Color"), 1, &color[0]);
    // g_RenderVar1.yz are the cosines of the cone angles, g_RenderVar3 the world matrix's x row as it is
    glUniform1f (
	this->locate (program, "u_SpotInner"), std::cos (light.innerCone->value->getFloat () * Maths::DEG_TO_RAD)
    );
    glUniform1f (
	this->locate (program, "u_SpotOuter"), std::cos (light.outerCone->value->getFloat () * Maths::DEG_TO_RAD)
    );
    glUniform3fv (this->locate (program, "u_SpotForward"), 1, &spotForward[0]);
    glUniform3fv (this->locate (program, "u_EyePosition"), 1, &fog.eyeWorld[0]);
    glUniform3fv (this->locate (program, "g_FogDistanceColor"), 1, &fog.distanceColor[0]);
    glUniform4fv (this->locate (program, "g_FogDistanceParams"), 1, &fog.distanceParams[0]);
    glUniform3fv (this->locate (program, "g_FogHeightColor"), 1, &fog.heightColor[0]);
    glUniform4fv (this->locate (program, "g_FogHeightParams"), 1, &fog.heightParamsWorld[0]);

    // from inside the volume a triangle covering the screen goes through volumetrics_fullscreen (WE's is (-1,1 / -1,-3
    // / 3,1) top down, this one is its mirror image)
    if (inside) {
	glDisable (GL_CULL_FACE);
	glBindVertexArray (this->m_fullscreen.vao);
	DrawStats::elements (GL_TRIANGLES, this->m_fullscreen.indexCount, GL_UNSIGNED_SHORT, nullptr);
    } else {
	DrawStats::elements (GL_TRIANGLES, mesh.indexCount, GL_UNSIGNED_SHORT, nullptr);
    }
}

void Volumetrics::renderLight (
    const Data::Model::Light& light, const glm::mat4& world, const glm::mat4& viewProjection, const Shadow* shadow
) {
    using Data::Model::LightType;

    const LightType type = light.type ();

    // WE sends every light through the same code, but only point and spot lights get a volume matrix. Tubes would draw
    // the cone through a matrix nothing sets, left out; WE 2.9 draws directional lights over the whole screen
    if (this->m_quality <= 0
	|| (type != LightType::Point && type != LightType::Spot && type != LightType::Directional)) {
	return;
    }

    const GlTargetScope target;

    if (this->m_sphere.vao == GL_NONE) {
	this->setup ();
    }

    if (type == LightType::Directional && !this->m_composes) {
	return;
    }

    const glm::ivec2 size = this->fitBuffers ();

    this->copySceneDepth (target.framebuffer ());
    this->setView (viewProjection);

    if (type == LightType::Directional) {
	this->renderDirectional (light, shadow);
	return;
    }

    const bool spot = type == LightType::Spot;
    const bool cookie = spot && light.useCookie->value->getBool ();
    const float radius = light.radius->value->getFloat ();
    const glm::vec3 origin (world[3]);
    const auto& fog = this->m_scene.getFog ();
    const auto& camera = this->m_scene.getCamera ();
    const glm::vec3 forward = camera.getForward ();
    const glm::vec3 probe = fog.eyeWorld + forward * 0.2f - origin;
    const bool shadowed = light.castShadow->value->getBool ()
	&& this->m_scene.getContext ().getApp ().getContext ().settings.general.shadowQuality > 0;
    const LightVolume geometry
	= measureLightVolume (light, world, spot, cookie, radius, probe, fog.eyeWorld, forward, camera.isOrthogonal ());

    const Mesh& mesh = cookie ? this->m_box : spot ? this->m_cone : this->m_sphere;
    // volumetrics_back and volumetrics_front cull (cullmode normal): the back pass only draws the far side of the
    // volume and the front pass only the near one, so where the scene's depth range clips the far side off the ray
    // runs to the far plane. The near side faces the viewer when the mesh's outward winding, flipped by a mirroring
    // transform, comes out clockwise on screen
    // (the depth remap of a reversed projection turns the determinant's sign, the screen's winding stays)
    const float depthSign = DepthRange::supported () ? -1.0f : 1.0f;
    const bool nearIsFront = depthSign * mesh.winding * glm::determinant (viewProjection * geometry.volume) < 0.0f;
    const LightDraw draw { light, world,  viewProjection, shadow, mesh,   geometry,
			   size,  origin, radius,         spot,   cookie, shadowed };

    this->drawBackSide (draw, nearIsFront);
    this->drawFrontSide (draw, nearIsFront);

    // passes only switch culling on and off, they expect the back faces to go
    glCullFace (GL_BACK);
    glFrontFace (GL_CCW);
    glDisable (GL_CULL_FACE);
    glDisable (GL_DEPTH_TEST);
    glDepthFunc (GL_LESS);
    glDisable (GL_BLEND);
}

// the light buffer has an eighth of the output resolution, a quarter from high quality up
glm::ivec2 Volumetrics::fitBuffers () {
    const glm::ivec2 size
	= glm::max (this->m_scene.getOutputResolution () / (this->m_quality >= 3 ? 4 : 8), glm::ivec2 (1));

    if (size != this->m_size) {
	this->allocate (size);
    }

    return size;
}

void Volumetrics::setView (const glm::mat4& viewProjection) {
    this->m_inverseViewProjection = glm::inverse (viewProjection);
    this->m_eye = this->m_scene.getFog ().eyeWorld;
    this->m_forward = this->m_scene.getCamera ().getForward ();
}

void Volumetrics::composite () {
    this->forgetDepth ();

    if (!this->m_pending) {
	return;
    }

    this->m_pending = false;

    const GlTargetScope target;

    glBindVertexArray (this->m_fullscreen.vao);
    glDisable (GL_DEPTH_TEST);
    glDisable (GL_CULL_FACE);
    glDisable (GL_BLEND);
    glActiveTexture (GL_TEXTURE0);

    // volumetrics_blur_h/_v below high quality, buffer A -> B -> A
    if (this->m_quality < 3) {
	glViewport (0, 0, this->m_size.x, this->m_size.y);
	DrawStats::useProgram (this->m_blurProgram);
	glUniform1i (this->locate (this->m_blurProgram, "g_Texture0"), 0);

	DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_lightB.framebuffer);
	glBindTexture (GL_TEXTURE_2D, this->m_light.texture);
	glUniform2f (
	    this->locate (this->m_blurProgram, "u_Direction"), 1.0f / static_cast<float> (this->m_size.x), 0.0f
	);
	DrawStats::arrays (GL_TRIANGLES, 0, 3);

	DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_light.framebuffer);
	glBindTexture (GL_TEXTURE_2D, this->m_lightB.texture);
	glUniform2f (
	    this->locate (this->m_blurProgram, "u_Direction"), 0.0f, 1.0f / static_cast<float> (this->m_size.y)
	);
	DrawStats::arrays (GL_TRIANGLES, 0, 3);
    }

    // WE 2.9 at ultra: one depth aware blur into buffer B, which the combine reads
    const RenderTarget* combined = &this->m_light;

    if (this->m_composes && this->m_quality >= 4) {
	glViewport (0, 0, this->m_size.x, this->m_size.y);
	DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_lightB.framebuffer);
	this->useSceneDepth (this->m_depthAwareBlurProgram);
	glUniform1i (this->locate (this->m_depthAwareBlurProgram, "g_Texture0"), 0);
	glUniform2f (
	    this->locate (this->m_depthAwareBlurProgram, "u_Texel"), 1.0f / static_cast<float> (this->m_size.x),
	    1.0f / static_cast<float> (this->m_size.y)
	);
	glBindTexture (GL_TEXTURE_2D, this->m_light.texture);
	DrawStats::arrays (GL_TRIANGLES, 0, 3);
	combined = &this->m_lightB;
    }

    target.restoreTarget ();
    glEnable (GL_BLEND);
    glBlendEquation (GL_FUNC_ADD);

    if (this->m_composes) {
	// volumetrics_combine is translucent
	glBlendFuncSeparate (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
	this->useSceneDepth (this->m_combineProgram);
	glUniform1i (this->locate (this->m_combineProgram, "g_Texture0"), 0);
	glUniform2f (
	    this->locate (this->m_combineProgram, "u_LowResolution"), static_cast<float> (this->m_size.x),
	    static_cast<float> (this->m_size.y)
	);
    } else {
	glBlendFuncSeparate (GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
	DrawStats::useProgram (this->m_compositeProgram);
	glUniform1i (this->locate (this->m_compositeProgram, "g_Texture0"), 0);
    }

    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, combined->texture);
    DrawStats::arrays (GL_TRIANGLES, 0, 3);

    glDisable (GL_BLEND);
}

void Volumetrics::useSceneDepth (const GLuint program) {
    DrawStats::useProgram (program);
    glActiveTexture (GL_TEXTURE1);
    glBindTexture (GL_TEXTURE_2D, this->m_sceneDepth.texture);
    glActiveTexture (GL_TEXTURE0);
    glUniform1i (this->locate (program, "u_SceneDepth"), 1);
    glUniformMatrix4fv (
	this->locate (program, "u_InverseViewProjection"), 1, GL_FALSE, &this->m_inverseViewProjection[0][0]
    );
    glUniform3fv (this->locate (program, "u_Eye"), 1, &this->m_eye[0]);
    glUniform3fv (this->locate (program, "u_Forward"), 1, &this->m_forward[0]);
}

GLuint Volumetrics::frontProgram (const int kind, const bool shadowed, const bool inside) {
    auto& programs = this->m_frontPrograms[kind][shadowed ? 1 : 0];

    if (!programs.has_value ()) {
	// sample counts per quality, lights casting shadows take more and jitter the start (volumetricsfront.frag);
	// cookie lights take the shadowed counts too, but don't jitter. WE 2.9 takes 48 at ultra
	const int plain[] = { 2, 3, 5, 8 };
	const int more[] = { 12, 24, 32, this->m_composes ? 48 : 64 };
	const int quality = std::clamp (this->m_quality, 1, 4);
	std::string defines = this->m_fogDefines + "#define SAMPLES "
	    + std::to_string ((shadowed || kind == 2 ? more : plain)[quality - 1]) + "\n";

	// LIGHTS_SHADOW_MAPPING_QUALITY only goes to point lights (renderer +428), the other shaders don't read it
	if (shadowed) {
	    defines += "#define SHADOW 1\n#define LIGHTS_SHADOW_MAPPING_QUALITY "
		+ std::to_string (this->m_scene.getContext ().getApp ().getContext ().settings.general.shadowQuality)
		+ "\n";
	}
	if (kind == 2) {
	    defines += "#define COOKIE 1\n";
	}
	if (kind == 0) {
	    defines += "#define POINTLIGHT 1\n";
	}

	programs = { compile (defines, kVolumeVertex, kFrontFragment),
		     compile (defines + "#define FULLSCREEN 1\n", kVolumeVertex, kFrontFragment) };
    }

    return (*programs)[inside ? 1 : 0];
}

GLuint Volumetrics::directionalProgram (const bool shadowed) {
    GLuint& program = this->m_directionalPrograms[shadowed ? 1 : 0];

    if (program == GL_NONE) {
	// volumetricsdirectional.frag sample counts per quality
	constexpr int plain[] = { 2, 2, 3, 4 };
	constexpr int shadow[] = { 12, 24, 32, 48 };
	const int quality = std::clamp (this->m_quality, 1, 4);

	program = compileScreen (
	    this->m_fogDefines + (shadowed ? "#define SHADOW 1\n" : "") + "#define SAMPLES "
		+ std::to_string ((shadowed ? shadow : plain)[quality - 1]) + "\n",
	    kDirectionalFragment
	);
    }

    return program;
}

void Volumetrics::renderDirectional (const Data::Model::Light& light, const Shadow* shadow) {
    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_light.framebuffer);
    glViewport (0, 0, this->m_size.x, this->m_size.y);

    this->startLightBuffer ();

    glDisable (GL_DEPTH_TEST);
    glDisable (GL_CULL_FACE);
    glEnable (GL_BLEND);
    glBlendEquation (GL_FUNC_ADD);
    glBlendFunc (GL_ONE, GL_ONE);

    // SHADOW when the light casts one and has its cascades (lightconfig's directionalshadow, shadows on)
    const bool shadowed = shadow != nullptr && shadow->cascades != nullptr;
    const GLuint program = this->directionalProgram (shadowed);
    // color * intensity * volumetricsscattering, density as the thickness
    const glm::vec3 color = light.color->value->getVec3 () * light.intensity->value->getFloat ()
	* light.volumetricsScattering->value->getFloat ();

    const auto& fog = this->m_scene.getFog ();

    this->useSceneDepth (program);
    glUniform3fv (this->locate (program, "u_Color"), 1, &color[0]);
    glUniform1f (this->locate (program, "u_Thickness"), light.density->value->getFloat ());
    glUniform1f (this->locate (program, "u_Distance"), light.distance->value->getFloat ());
    glUniform1i (this->locate (program, "u_ShadowValid"), shadowed ? 1 : 0);
    glUniform3fv (this->locate (program, "u_EyePosition"), 1, &fog.eyeWorld[0]);
    glUniform4fv (this->locate (program, "g_FogDistanceParams"), 1, &fog.distanceParams[0]);
    glUniform4fv (this->locate (program, "g_FogHeightParams"), 1, &fog.heightParamsWorld[0]);

    if (shadowed) {
	glActiveTexture (GL_TEXTURE3);
	glBindTexture (GL_TEXTURE_2D, this->m_scene.getShadowAtlas ()->getTextureID (0));
	glActiveTexture (GL_TEXTURE0);
	glUniform1i (this->locate (program, "u_ShadowAtlas"), 3);
	glUniformMatrix4fv (this->locate (program, "u_Cascade"), 3, GL_FALSE, &shadow->cascades[0][0][0]);
	glUniform4fv (this->locate (program, "u_CascadeTransform"), 3, &shadow->cascadeTransforms[0][0]);
    }

    glBindVertexArray (this->m_fullscreen.vao);
    DrawStats::arrays (GL_TRIANGLES, 0, 3);

    glDisable (GL_BLEND);
}
