#include "WallpaperEngine/Render/Objects/CLight.h"
#include "WallpaperEngine/Render/Objects/CSound.h"
#include "WallpaperEngine/Render/Objects/CText.h"

#include "CScene.h"
#include "WallpaperEngine/Data/Parsers/MaterialParser.h"
#include "WallpaperEngine/Scripting/ScriptableObject.h"

#include "WallpaperEngine/Maths.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <ranges>
#include <regex>
#include <set>
#include <string_view>
#include <unordered_map>

extern float g_Time;
extern float g_TimeLast;
extern float g_RealTime;

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Data::Parsers;
using namespace WallpaperEngine::Render::Wallpapers;

int CScene::nextFreeLightSlot () const {
    int used = 0;

    for (const auto* object : this->m_objects | std::views::values) {
	if (object->is<Objects::CLight> ()) {
	    used |= 1 << object->as<Objects::CLight> ()->getSlot ();
	}
    }

    for (int slot = 0; slot < 4; slot++) {
	if ((used & (1 << slot)) == 0) {
	    return slot;
	}
    }

    return 0;
}

void CScene::updateLights () {
    // an empty slot is black with radius 1, WE parks it at (0, 100, 0)
    glm::vec4 colors[4];
    glm::vec3 positions[4];

    std::ranges::fill (colors, glm::vec4 (0.0f, 0.0f, 0.0f, 1.0f));
    std::ranges::fill (positions, glm::vec3 (0.0f, 100.0f, 0.0f));

    for (const auto* object : this->m_objects | std::views::values) {
	if (!object->is<Objects::CLight> ()) {
	    continue;
	}

	const auto* light = object->as<Objects::CLight> ();
	const auto& data = light->getLight ();

	if (data.type != LightType::Legacy) {
	    continue;
	}

	const auto override = this->getContext ().getApp ().getContext ().resolveObjectVisibility (data.id, data.name);
	const bool visible = override.has_value () ? override.value () : data.visible->value->getBool ();

	if (!visible || this->isHiddenByAncestor (*light)) {
	    continue;
	}

	const int slot = light->getSlot ();
	const float intensity = data.intensity->value->getFloat ();

	colors[slot]
	    = glm::vec4 (glm::vec3 (data.color->value->getVec3 ()) * intensity, data.radius->value->getFloat ());
	positions[slot] = data.origin->value->getVec3 ();
    }

    std::ranges::copy (colors, this->m_lightsColorRadius);

    // radiance is color / distance^2 in the shader, so the color is scaled by radius^2; the fourth light's
    // color rides in the .w of the other three
    for (int i = 0; i < 3; i++) {
	this->m_lightsColorPremultiplied[i] = glm::vec4 (glm::vec3 (colors[i]) * colors[i].w * colors[i].w, 0.0f);
	this->m_lightsColorPremultiplied[i].w = colors[3][i] * colors[3].w * colors[3].w;
    }

    std::ranges::copy (positions, this->m_lightsPosition);
}

std::vector<const Light*> CScene::sortedLightingV1Lights () const {
    // sub_140186990 orders the visible lights by type, then shadow/cookie flags (set ones first), then by their own
    // origin along the camera's forward axis
    const auto& camera = this->getCamera ();
    const glm::vec3 forward = camera.isOrthogonal ()
	? glm::vec3 (0.0f, 0.0f, -1.0f)
	: -glm::vec3 (camera.getView ()[0][2], camera.getView ()[1][2], camera.getView ()[2][2]);
    struct Entry {
	int type;
	int flags;
	float depth;
	const Light* light;
    };
    std::vector<Entry> entries;

    for (const auto* object : this->m_objects | std::views::values) {
	if (!object->is<Objects::CLight> ()) {
	    continue;
	}

	const auto& data = object->as<Objects::CLight> ()->getLight ();

	if (data.type == LightType::Legacy) {
	    continue;
	}

	const auto override = this->getContext ().getApp ().getContext ().resolveObjectVisibility (data.id, data.name);
	const bool visible = override.has_value () ? override.value () : data.visible->value->getBool ();

	if (!visible || this->isHiddenByAncestor (*object)) {
	    continue;
	}

	entries.push_back (
	    { static_cast<int> (data.type),
	      (data.castShadow->value->getBool () ? 1 : 0) | (data.useCookie->value->getBool () ? 2 : 0),
	      glm::dot (data.origin->value->getVec3 (), forward), &data }
	);
    }

    std::ranges::stable_sort (entries, [] (const Entry& a, const Entry& b) {
	if (a.type != b.type) {
	    return a.type < b.type;
	}
	if (a.flags != b.flags) {
	    return a.flags > b.flags;
	}
	return a.depth < b.depth;
    });

    std::vector<const Light*> lights;
    lights.reserve (entries.size ());

    for (const auto& entry : entries) {
	lights.push_back (entry.light);
    }

    return lights;
}

namespace {
// point light cube faces as assets/shaders/common_pbr_2.h picks them (CalculateProjectedCoordsPoint), the same
// matrices sub_140190C80 renders the six viewports with: +x, -x, +y, -y, +z, -z
glm::mat4 pointFaceView (const int face, const glm::vec3& o) {
    switch (face) {
	case 0:
	    return { { 0, 0, -1, 0 }, { 0, 1, 0, 0 }, { 1, 0, 0, 0 }, { -o.z, -o.y, o.x, 1 } };
	case 1:
	    return { { 0, 0, 1, 0 }, { 0, 1, 0, 0 }, { -1, 0, 0, 0 }, { o.z, -o.y, -o.x, 1 } };
	case 2:
	    return { { 1, 0, 0, 0 }, { 0, 0, -1, 0 }, { 0, 1, 0, 0 }, { -o.x, -o.z, o.y, 1 } };
	case 3:
	    return { { 1, 0, 0, 0 }, { 0, 0, 1, 0 }, { 0, -1, 0, 0 }, { -o.x, o.z, -o.y, 1 } };
	case 4:
	    return { { -1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, -1, 0 }, { o.x, -o.y, o.z, 1 } };
	default:
	    return { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { -o.x, -o.y, -o.z, 1 } };
    }
}

// WE's device projections have 1 at the near plane (sub_14009A360); Volumetrics::spotViewProjection keeps the usual
// 0 there, this turns one into the other (depth' = 1 - depth)
glm::mat4 reverseDepth (const glm::mat4& projection) {
    glm::mat4 reverse (1.0f);
    reverse[2][2] = -1.0f;
    reverse[3][2] = 1.0f;
    return reverse * projection;
}
}

void CScene::placePointLight (const LightInput& input, LightingSlots& slots, const LightingFrame& frame) {
    auto& lighting = this->m_lightingV1;
    const Light& light = input.light;
    const glm::vec3& color = input.color;
    const float radius = input.radius;
    const float exponent = input.exponent;
    const glm::vec3& origin = input.origin;
    const bool shadowed = input.shadowed;
    const bool orthographic = frame.orthographic;
    const int tile = frame.tile;

    if (slots.pointsLeft == 0) {
	return;
    }

    slots.pointsLeft--;

    if (const int slot = slots.pointSlot[shadowed ? 1 : 0]++; slot < lighting.points) {
	lighting.pointColor[slot] = glm::vec4 (color, radius);
	lighting.pointOrigin[slot] = glm::vec4 (origin, exponent);
    }

    if (!shadowed || slots.pointShadowsLeft == 0) {
	return;
    }

    // sub_14025D420: a fov a bit over 90 degrees per quality, aspect 1, near the light source size (1
    // in orthographic scenes), far the radius
    slots.pointShadowsLeft--;

    const int quality = this->m_shadowQuality;
    const float fov = quality <= 2 ? 94.0f : quality == 3 ? 92.0f : 91.2f;
    const float near = orthographic ? 1.0f : std::max (0.05f, light.lightSourceSize->value->getFloat ());
    const float far = std::max (radius, near + 0.01f);
    const glm::mat4 projection = ShadowMapping::perspective (fov * Maths::DEG_TO_RAD, 1.0f, near, far);
    ShadowMapping::Entry shadow { .point = true, .size = tile };

    lighting.pointShadowProjection[slots.pointShadow]
	= glm::vec4 (projection[2][2], projection[3][2], projection[2][3], projection[3][3]);
    shadow.transform = &lighting.pointShadowProjectionTransform[slots.pointShadow];
    slots.pointShadow++;

    for (int face = 0; face < 6; face++) {
	shadow.viewProjection[face] = projection * pointFaceView (face, origin);
    }

    this->m_volumeShadows[&light] = { .atlasTransform = shadow.transform,
				      .pointProjection = lighting.pointShadowProjection[slots.pointShadow - 1] };
    this->m_shadowEntries.push_back (shadow);
}

void CScene::placeSpotLight (const LightInput& input, LightingSlots& slots, const LightingFrame& frame) {
    auto& lighting = this->m_lightingV1;
    const Light& light = input.light;
    const glm::mat4& world = input.world;
    const glm::vec3& color = input.color;
    const float radius = input.radius;
    const float exponent = input.exponent;
    const glm::vec3& origin = input.origin;
    const bool shadowed = input.shadowed;
    const bool orthographic = frame.orthographic;
    const bool shadows = frame.shadows;
    const int tile = frame.tile;
    const int featureCapacity = frame.featureCapacity;

    if (slots.spotsLeft == 0) {
	return;
    }

    slots.spotsLeft--;

    const int type = (light.castShadow->value->getBool () ? 1 : 0) | (light.useCookie->value->getBool () ? 2 : 0);
    const int kind = type & (shadows ? 3 : 2);

    // cosines of the cone angles in the .w, the direction is the world matrix's x column as it is
    if (const int slot = slots.spotSlot[kind]++; slot < lighting.spots) {
	lighting.spotColor[slot] = glm::vec4 (color, radius);
	lighting.spotOrigin[slot]
	    = glm::vec4 (origin, std::cos (light.innerCone->value->getFloat () * Maths::DEG_TO_RAD));
	lighting.spotDirection[slot]
	    = glm::vec4 (glm::vec3 (world[0]), std::cos (light.outerCone->value->getFloat () * Maths::DEG_TO_RAD));
	lighting.spotExponent[slot] = glm::vec4 (exponent, 0.0f, 0.0f, 0.0f);
    }

    if ((!shadowed && !light.useCookie->value->getBool ()) || slots.featuresLeft == 0) {
	return;
    }

    slots.featuresLeft--;

    const int feature = slots.featureSlot[kind]++;

    if (feature >= featureCapacity) {
	return;
    }

    lighting.featureProjection[feature] = reverseDepth (Volumetrics::spotViewProjection (light, world, orthographic));

    if (shadowed) {
	ShadowMapping::Entry shadow { .size = tile, .transform = &lighting.featureProjectionTransform[feature] };
	shadow.viewProjection[0] = lighting.featureProjection[feature];
	this->m_volumeShadows[&light]
	    = { .matrix = lighting.featureProjection[feature], .atlasTransform = shadow.transform };
	this->m_shadowEntries.push_back (shadow);
    }
}

void CScene::placeTubeLight (const LightInput& input, LightingSlots& slots, const LightingFrame&) {
    auto& lighting = this->m_lightingV1;
    const Light& light = input.light;
    const glm::mat4& world = input.world;
    const glm::vec3& color = input.color;
    const float radius = input.radius;
    const float exponent = input.exponent;
    const glm::vec3& origin = input.origin;

    if (slots.tube < lighting.tubes) {
	lighting.tubeColor[slots.tube] = glm::vec4 (color, radius);
	lighting.tubeOriginA[slots.tube] = glm::vec4 (origin, exponent);
	lighting.tubeOriginB[slots.tube]
	    = glm::vec4 (glm::vec3 (world * glm::vec4 (light.controlPoint->value->getVec3 (), 1.0f)), 0.0f);
	slots.tube++;
    }
}

void CScene::placeDirectionalLight (const LightInput& input, LightingSlots& slots, const LightingFrame& frame) {
    auto& lighting = this->m_lightingV1;
    const Light& light = input.light;
    const glm::mat4& world = input.world;
    const glm::vec3& color = input.color;
    const bool shadowed = input.shadowed;
    const bool orthographic = frame.orthographic;
    const int tile = frame.tile;
    const glm::vec3& eye = frame.eye;
    const glm::vec3& forward = frame.forward;
    const int featureCapacity = frame.featureCapacity;

    if (slots.directionalsLeft == 0) {
	return;
    }

    slots.directionalsLeft--;

    if (const int slot = slots.directionalSlot[shadowed ? 1 : 0]++; slot < lighting.directionals) {
	lighting.directionalColor[slot] = glm::vec4 (color, 1.0f);
	lighting.directionalDirection[slot] = glm::vec4 (-glm::vec3 (world[0]), 0.0f);
    }

    if (!shadowed || slots.featuresLeft == 0) {
	return;
    }

    slots.featuresLeft--;

    // sub_14025D370 / sub_140190C80: each cascade is a square of its distance, centered half of it
    // ahead of the eye (forward along the light half counted, z 0 in 2D), snapped to texels on the
    // light's y/z; view down the light's x axis like a spot, ortho box (sub_14009A630) of +-distance/2
    // and depth +-range/2
    const float cascade0 = light.cascadeDistance[0]->value->getFloat ();
    const float cascade1 = light.cascadeDistance[1]->value->getFloat ();
    const float cascade2 = light.cascadeDistance[2]->value->getFloat ();
    const glm::vec2 ranges[3] = {
	{ cascade0, cascade1 * 4.0f },
	{ cascade1, cascade1 * 4.0f },
	{ cascade2, std::max (cascade2 * 1.5f, cascade1 * 4.0f) },
    };
    const glm::vec3 direction = glm::normalize (glm::vec3 (world[0]));
    const glm::vec3 y (world[1]);
    const glm::vec3 z (world[2]);
    const glm::vec3 rows[3] = { Volumetrics::approximateNormalize (z), Volumetrics::approximateNormalize (y),
				Volumetrics::approximateNormalize (-glm::vec3 (world[0])) };
    const glm::vec3 ahead = forward - direction * (glm::dot (forward, direction) * 0.5f);

    for (const glm::vec2& range : ranges) {
	const float half = range.x * 0.5f;
	glm::vec3 center = eye + ahead * half;

	if (orthographic) {
	    center.z = 0.0f;
	}

	const float texel = range.x / static_cast<float> (tile);
	const float alongZ = glm::dot (z, center);
	const float alongY = glm::dot (y, center);

	center -= y * std::fmod (alongY, texel);
	center -= z * std::fmod (alongZ, texel);

	glm::mat4 view (1.0f);

	for (int row = 0; row < 3; row++) {
	    for (int column = 0; column < 3; column++) {
		view[column][row] = rows[row][column];
	    }

	    view[3][row] = -glm::dot (rows[row], center);
	}

	glm::mat4 projection (1.0f);
	projection[0][0] = 1.0f / half;
	projection[1][1] = 1.0f / half;
	projection[2][2] = 1.0f / range.y;
	projection[3][2] = 0.5f;

	const int feature = slots.featureSlot[0]++;

	if (feature >= featureCapacity) {
	    continue;
	}

	lighting.featureProjection[feature] = projection * view;

	ShadowMapping::Entry shadow { .size = tile, .transform = &lighting.featureProjectionTransform[feature] };
	shadow.viewProjection[0] = lighting.featureProjection[feature];
	this->m_shadowEntries.push_back (shadow);
    }
}

void CScene::updateLightingV1 () {
    auto& lighting = this->m_lightingV1;
    const LightingV1 counts = lighting;

    lighting = LightingV1 {};
    lighting.points = counts.points;
    lighting.spots = counts.spots;
    lighting.tubes = counts.tubes;
    lighting.directionals = counts.directionals;
    lighting.spotCookies = counts.spotCookies;
    lighting.spotShadowCookies = counts.spotShadowCookies;
    lighting.spotShadows = counts.spotShadows;
    lighting.directionalShadows = counts.directionalShadows;
    lighting.pointShadows = counts.pointShadows;
    this->m_shadowEntries.clear ();
    this->m_volumeShadows.clear ();

    if (lighting.points + lighting.spots + lighting.tubes + lighting.directionals == 0) {
	return;
    }

    const auto& camera = this->getCamera ();
    const bool orthographic = camera.isOrthogonal ();
    const std::vector<const Light*> lights = this->sortedLightingV1Lights ();
    const bool shadows = this->m_shadowQuality > 0;
    const int tile = ShadowMapping::tileSize (this->m_shadowQuality);
    // renderer +104 (eye) and +352 (camera forward) as sub_14017FA70 leaves them
    const glm::vec3 eye = this->m_fog.eyeWorld;
    const glm::vec3 forward = orthographic
	? glm::vec3 (0.0f, 0.0f, -1.0f)
	: -glm::vec3 (camera.getView ()[0][2], camera.getView ()[1][2], camera.getView ()[2][2]);
    const int ssc = lighting.spotShadowCookies;
    const int sc = lighting.spotCookies;
    const int ss = lighting.spotShadows;

    // next slot per light class (sub_140190C80): shadowed points first, spots shadow+cookie / cookie / shadow / plain
    // by castshadow | usecookie << 1, shadowed directionals first; ShadowProjection follows the spot classes, cascades
    // after them, a directional light takes one feature for its three cascades
    LightingSlots slots {
	.pointsLeft = lighting.points,
	.pointSlot = { lighting.pointShadows, 0 },
	.pointShadowsLeft = lighting.pointShadows,
	.spotsLeft = lighting.spots,
	.spotSlot = { ssc + sc + ss, ssc + sc, ssc, 0 },
	.featureSlot = { ssc + sc + ss, ssc + sc, ssc, 0 },
	.featuresLeft = lighting.features (),
	.directionalsLeft = lighting.directionals,
	.directionalSlot = { lighting.directionalShadows, 0 },
    };
    const LightingFrame frame {
	.eye = eye,
	.forward = forward,
	.orthographic = orthographic,
	.shadows = shadows,
	.tile = tile,
	.featureCapacity = static_cast<int> (std::size (lighting.featureProjection)),
    };

    for (const Light* entry : lights) {
	const Light& light = *entry;
	const glm::mat4 world = this->objectWorldMatrix (light);
	const LightInput input {
	    .light = light,
	    .world = world,
	    .color = light.color->value->getVec3 () * light.intensity->value->getFloat (),
	    .radius = light.radius->value->getFloat (),
	    .exponent = light.exponent->value->getFloat (),
	    .origin = glm::vec3 (world[3]),
	    .shadowed = shadows && light.castShadow->value->getBool (),
	};

	switch (light.type) {
	    case LightType::Point:
		this->placePointLight (input, slots, frame);
		break;
	    case LightType::Spot:
		this->placeSpotLight (input, slots, frame);
		break;
	    case LightType::Tube:
		this->placeTubeLight (input, slots, frame);
		break;
	    case LightType::Directional:
		this->placeDirectionalLight (input, slots, frame);
		break;
	    default:
		break;
	}
    }
}
