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

extern double g_Time;
extern double g_TimeLast;
extern double g_RealTime;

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

	if (data.type () != LightType::Legacy) {
	    continue;
	}

	if (!this->isShown (*light)) {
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
    // WE orders the visible lights by type, then shadow/cookie flags (set ones first), then by their own
    // origin along the camera's forward axis
    const auto& camera = this->getCamera ();
    const glm::vec3 forward = camera.getForward ();
    struct Entry {
	int type;
	int flags;
	float depth;
	const Light* light;
    };
    std::vector<Entry> entries;
    const auto add = [&entries, &forward] (const Light& data, const bool shown) {
	if (!shown || data.type () == LightType::Legacy) {
	    return;
	}

	entries.push_back (
	    { static_cast<int> (data.type ()),
	      (data.castShadow->value->getBool () ? 1 : 0) | (data.useCookie->value->getBool () ? 2 : 0),
	      glm::dot (data.origin->value->getVec3 (), forward), &data }
	);
    };

    // the passes of a scene that is still loading are built before its lights
    if (this->m_loading) {
	const auto& overrides = this->getScene ().project.overrides;

	for (const auto& object : this->getScene ().objects) {
	    if (object->is<Light> ()) {
		const auto& data = *object->as<Light> ();
		const bool visible = data.visible->value->getBool ();

		add (data, overrides.objectVisibility (data.id, data.name).value_or (visible));
	    }
	}
    } else {
	for (const auto* object : this->m_objects | std::views::values) {
	    if (object->is<Objects::CLight> ()) {
		const auto& data = object->as<Objects::CLight> ()->getLight ();

		add (data, this->isShown (*object));
	    }
	}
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
// matrices WE renders the six viewports with: +x, -x, +y, -y, +z, -z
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

// WE's device projections have 1 at the near plane; Volumetrics::spotViewProjection keeps the usual
// 0 there, this turns one into the other (depth' = 1 - depth)
glm::mat4 reverseDepth (const glm::mat4& projection) {
    glm::mat4 reverse (1.0f);
    reverse[2][2] = -1.0f;
    reverse[3][2] = 1.0f;
    return reverse * projection;
}
}

// a fov a bit over 90 degrees per quality, aspect 1, near the light source size (1 in orthographic scenes), far the
// radius
glm::mat4 CScene::pointShadowProjection (const Light& light, const float radius, const bool orthographic) const {
    const int quality = this->m_shadowQuality;
    const float fov = quality <= 2 ? 94.0f : quality == 3 ? 92.0f : 91.2f;
    const float near = orthographic ? 1.0f : std::max (0.05f, light.lightSourceSize->value->getFloat ());
    const float far = std::max (radius, near + 0.01f);
    glm::mat4 projection = ShadowMapping::perspective (fov * Maths::DEG_TO_RAD, 1.0f, near, far);

    // WE 2.9 with PCSS narrows the faces' scale so the filter's search radius stays inside each face of the tile
    if (const float penumbra = this->pcssPenumbra (light); penumbra > 0.0f) {
	const float maxRadius = quality == 3 ? 12.0f : 24.0f;
	const int tile = ShadowMapping::tileSize (quality);
	const auto narrowed = [penumbra, maxRadius] (const float face, const float scale) {
	    const float margin = std::min ((face - 2.0f) * 0.25f, penumbra * maxRadius);

	    return std::min (1.0f - (margin + 1.0f) * 2.0f / face, scale);
	};

	projection[0][0] = narrowed (static_cast<float> (tile / 2), projection[0][0]);
	projection[1][1] = narrowed (static_cast<float> (tile / 3), projection[1][1]);
    }

    return projection;
}

// the light's penumbra * 0.7, halved for point lights; 0 without PCSS
float CScene::pcssPenumbra (const Light& light) const {
    if (!this->m_pcss) {
	return 0.0f;
    }

    return light.penumbra->value->getFloat () * 0.7f * (light.type () == LightType::Point ? 0.5f : 1.0f);
}

void CScene::placePointLight (const LightInput& input, LightingSlots& slots, const LightingFrame& frame) {
    auto& lighting = this->m_lightingV1;
    const Light& light = input.light;
    const glm::vec3& color = input.color;
    const float radius = input.radius;
    const float exponent = input.exponent;
    const glm::vec3& origin = input.origin;
    const bool shadowed = input.shadowed && slots.pointShadowsLeft > 0;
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

    if (!shadowed) {
	return;
    }

    slots.pointShadowsLeft--;

    const int index = slots.pointShadow++;

    this->addPointShadow (
	light, this->pointShadowProjection (light, radius, orthographic), origin, tile,
	lighting.pointShadowProjection[index], lighting.pointShadowProjectionTransform[index]
    );
}

void CScene::addPointShadow (
    const Light& light, const glm::mat4& projection, const glm::vec3& origin, int tile, glm::vec4& pointProjection,
    glm::vec4& transform
) {
    ShadowMapping::Entry shadow { .point = true, .size = tile, .transform = &transform };

    pointProjection = glm::vec4 (projection[2][2], projection[3][2], projection[2][3], projection[3][3]);

    for (int face = 0; face < 6; face++) {
	shadow.viewProjection[face] = projection * pointFaceView (face, origin);
    }

    this->m_volumeShadows[&light] = { .atlasTransform = &transform,
				      .pointProjection = pointProjection,
				      .pointScale = { projection[0][0], projection[1][1] } };
    this->m_shadowEntries.push_back (shadow);
}

void CScene::addSpotShadow (const Light& light, const glm::mat4& projection, const int tile, glm::vec4& transform) {
    ShadowMapping::Entry shadow { .size = tile, .transform = &transform };

    shadow.viewProjection[0] = projection;
    this->m_volumeShadows[&light] = { .matrix = projection, .atlasTransform = &transform };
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
    const bool orthographic = frame.orthographic;
    const int tile = frame.tile;
    const int featureCapacity = frame.featureCapacity;

    if (slots.spotsLeft == 0) {
	return;
    }

    slots.spotsLeft--;

    // a shadowed spot past the scene's shadow budget is drawn without its shadow, one past the cookies' without that
    const bool wantsCookie = light.useCookie->value->getBool ();
    const bool shadowed = input.shadowed && slots.spotShadowsLeft[wantsCookie ? 1 : 0] > 0;
    const bool cookie = wantsCookie && (shadowed || slots.spotCookiesLeft > 0);
    const int kind = (shadowed ? 1 : 0) | (cookie ? 2 : 0);

    if (shadowed) {
	slots.spotShadowsLeft[cookie ? 1 : 0]--;
    } else if (cookie) {
	slots.spotCookiesLeft--;
    }

    // cosines of the cone angles in the .w, the direction is the world matrix's x column as it is. WE 2.9's cookie
    // spots have no cone, smoothstep edges below -1 keep them whole
    if (const int slot = slots.spotSlot[kind]++; slot < lighting.spots) {
	const bool whole = lighting.clustered && wantsCookie;

	lighting.spotColor[slot] = glm::vec4 (color, radius);
	lighting.spotOrigin[slot]
	    = glm::vec4 (origin, whole ? -2.0f : std::cos (light.innerCone->value->getFloat () * Maths::DEG_TO_RAD));
	lighting.spotDirection[slot] = glm::vec4 (
	    glm::vec3 (world[0]), whole ? -3.0f : std::cos (light.outerCone->value->getFloat () * Maths::DEG_TO_RAD)
	);
	lighting.spotExponent[slot] = glm::vec4 (exponent, 0.0f, 0.0f, 0.0f);
    }

    if ((!shadowed && !cookie) || slots.featuresLeft == 0) {
	return;
    }

    slots.featuresLeft--;

    const int feature = slots.featureSlot[kind]++;

    if (feature >= featureCapacity) {
	return;
    }

    lighting.featureProjection[feature] = reverseDepth (Volumetrics::spotViewProjection (light, world, orthographic));

    if (shadowed) {
	this->addSpotShadow (
	    light, lighting.featureProjection[feature], tile, lighting.featureProjectionTransform[feature]
	);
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
    const bool shadowed = input.shadowed && slots.directionalSlot[1] < slots.directionalEnd[1];
    const bool orthographic = frame.orthographic;
    const int tile = frame.tile;
    const glm::vec3& eye = frame.eye;
    const glm::vec3& forward = frame.forward;
    const int featureCapacity = frame.featureCapacity;
    const int pool = shadowed ? 1 : 0;

    if (slots.directionalSlot[pool] >= slots.directionalEnd[pool]) {
	return;
    }

    const int slot = slots.directionalSlot[pool]++;

    lighting.directionalColor[slot] = glm::vec4 (color, 1.0f);
    lighting.directionalDirection[slot] = glm::vec4 (-glm::vec3 (world[0]), 0.0f);

    if (!shadowed || slots.featuresLeft == 0) {
	return;
    }

    slots.featuresLeft--;

    // each cascade is a square of its distance, centered half of it
    // ahead of the eye (forward along the light half counted, z 0 in 2D), snapped to texels on the
    // light's y/z; view down the light's x axis like a spot, ortho box of +-distance/2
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
    const int firstCascade = slots.featureSlot[0];

    // WE 2.9's directional volume reads the light's own cascades
    if (firstCascade + 2 < featureCapacity) {
	this->m_volumeShadows[&light] = { .cascades = &lighting.featureProjection[firstCascade],
					  .cascadeTransforms = &lighting.featureProjectionTransform[firstCascade] };
    }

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
	// WE 2.9's PCSS: penumbra, and the cascade's depth range per unit of its size
	lighting.featureShadowParams[feature] = glm::vec4 (this->pcssPenumbra (light), range.y / range.x, 0.0f, 0.0f);

	ShadowMapping::Entry shadow { .size = tile, .transform = &lighting.featureProjectionTransform[feature] };
	shadow.viewProjection[0] = lighting.featureProjection[feature];
	this->m_shadowEntries.push_back (shadow);
    }
}

void CScene::touchLighting () {
    static uint64_t last = 0;

    this->m_lightingSerial = ++last;
}

void CScene::updateLightingV1 () {
    this->forgetLightCookie ();

    const std::vector<const Light*> lights = this->sortedLightingV1Lights ();

    if (lights.empty () && !this->m_lightsPacked) {
	return;
    }

    this->m_lightsPacked = !lights.empty ();
    this->touchLighting ();

    auto& lighting = this->m_lightingV1;
    const LightLayout layout = lighting;

    lighting = LightingV1 {};
    static_cast<LightLayout&> (lighting) = layout;
    this->m_shadowEntries.clear ();
    this->m_volumeShadows.clear ();

    const auto& camera = this->getCamera ();
    const bool orthographic = camera.isOrthogonal ();
    const bool shadows = this->m_shadowQuality > 0;
    const int tile = ShadowMapping::tileSize (this->m_shadowQuality);
    // renderer +104 (eye) and +352 (camera forward) as WE leaves them
    const glm::vec3 eye = this->m_fog.eyeWorld;
    const glm::vec3 forward = camera.getForward ();
    const int ssc = lighting.spotShadowCookies;
    const int sc = lighting.spotCookies;
    const int ss = lighting.spotShadows;
    const int shadowedDirectionals = std::min (lighting.directionalShadows, lighting.directionals);

    // next slot per light class: shadowed points first, spots shadow+cookie / cookie / shadow / plain
    // by castshadow | usecookie << 1, shadowed directionals first; ShadowProjection follows the spot classes, cascades
    // after them, a directional light takes one feature for its three cascades
    LightingSlots slots {
	.pointsLeft = lighting.points,
	.pointSlot = { lighting.pointShadows, 0 },
	.pointShadowsLeft = lighting.pointShadows,
	.spotsLeft = lighting.spots,
	.spotShadowsLeft = { lighting.spotShadows, lighting.spotShadowCookies },
	.spotCookiesLeft = lighting.spotCookies,
	.spotSlot = { ssc + sc + ss, ssc + sc, ssc, 0 },
	.featureSlot = { ssc + sc + ss, ssc + sc, ssc, 0 },
	.featuresLeft = lighting.features (),
	.directionalSlot = { shadowedDirectionals, 0 },
	.directionalEnd = { lighting.directionals, shadowedDirectionals },
    };
    const LightingFrame frame {
	.eye = eye,
	.forward = forward,
	.orthographic = orthographic,
	.shadows = shadows,
	.tile = tile,
	.featureCapacity = Shaders::kFeatureProjections,
    };

    // common_pbr_legacy.h (genericimage3, generic3): WE 2.9 lights them from the same list, every visible light without
    // shadows or cookies; below SHADERVERSION 70 they read it through the arrays per kind below
    if (lighting.clustered) {
	this->updateClusteredLighting (lights, frame);
    }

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

	switch (light.type ()) {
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

    // a free slot is black, but smoothstep of two equal edges is undefined
    for (int slot = slots.spotSlot[0]; lighting.clustered && slot < lighting.spots; slot++) {
	lighting.spotOrigin[slot].w = -2.0f;
	lighting.spotDirection[slot].w = -3.0f;
    }

    // WE points the free directional ones up, a zero direction turns the version 3 shaders black
    for (const int pool : { 0, 1 }) {
	for (int slot = slots.directionalSlot[pool]; slot < slots.directionalEnd[pool]; slot++) {
	    lighting.directionalDirection[slot] = glm::vec4 (0.0f, 1.0f, 0.0f, 0.0f);
	}
    }
}

// WE 2.9 packs the visible point and spot lights in light order, then the tubes. Three of them cast a shadow (the
// first ones that want one), a spot with a shadow or a cookie takes one of 16 projections. Spots carry their cone as
// smoothstep (0, 1, cos * w + extra.x), points and cookie spots have none; extra.y holds 4 for a projected spot, 2 for
// its cookie, 1 for a shadow, extra.z the projection. A point shadow keeps its face scale in direction.xy
void CScene::updateClusteredLighting (const std::vector<const Light*>& lights, const LightingFrame& frame) {
    auto& lighting = this->m_lightingV1;
    int shadowsLeft = frame.shadows ? 3 : 0;
    int projection = 0;
    int count = 0;

    const auto pack = [&] (const Light& light, const glm::mat4& world) {
	const float radius = light.radius->value->getFloat ();

	lighting.clusterOrigin[count] = glm::vec4 (glm::vec3 (world[3]), radius);
	lighting.clusterColor[count] = glm::vec4 (
	    light.color->value->getVec3 () * light.intensity->value->getFloat (), light.exponent->value->getFloat ()
	);
	lighting.clusterExtra[count] = glm::vec4 (1.0f, 0.0f, 0.0f, 0.0f);
	return radius;
    };

    for (const Light* entry : lights) {
	const Light& light = *entry;

	if (light.type () != LightType::Point && light.type () != LightType::Spot) {
	    continue;
	}
	if (count >= lighting.clusterCapacity) {
	    break;
	}

	const glm::mat4 world = this->objectWorldMatrix (light);
	const float radius = pack (light, world);
	const bool spot = light.type () == LightType::Spot;
	const bool wantsShadow = light.castShadow->value->getBool () && shadowsLeft > 0;
	const bool cookie = spot && light.useCookie->value->getBool ();
	const bool projected = (wantsShadow || cookie) && projection < Shaders::kClusterProjections;
	auto& direction = lighting.clusterDirection[count];
	auto& extra = lighting.clusterExtra[count];
	int flags = spot && projected ? 4 | (cookie ? 2 : 0) : 0;

	if (spot) {
	    const float outerAngle = light.outerCone->value->getFloat () * Maths::DEG_TO_RAD;

	    direction = glm::vec4 (glm::vec3 (world[0]), 0.0f);
	    extra.w
		= std::clamp (1.0f / std::tan (outerAngle) / std::sqrt (3.0f), 0.0f, 1.0f) * this->pcssPenumbra (light);

	    if (!(cookie && projected)) {
		const float outer = std::cos (outerAngle);
		const float inner = std::cos (light.innerCone->value->getFloat () * Maths::DEG_TO_RAD);
		const float scale = 1.0f / std::max (inner - outer, 0.001f);

		direction.w = scale;
		extra.x = -outer * scale;
	    }
	} else {
	    extra.w = this->pcssPenumbra (light);
	}

	if (projected) {
	    const int index = projection++;

	    extra.z = static_cast<float> (index);

	    if (spot) {
		lighting.clusterProjection[index]
		    = reverseDepth (Volumetrics::spotViewProjection (light, world, frame.orthographic));
	    }

	    if (wantsShadow) {
		shadowsLeft--;
		flags |= 1;

		if (spot) {
		    const glm::mat4 info = reverseDepth (Volumetrics::spotProjection (light, frame.orthographic));

		    lighting.clusterPointProjection[index] = glm::vec4 (info[2][2], info[3][2], info[2][3], info[3][3]);
		    this->addSpotShadow (
			light, lighting.clusterProjection[index], frame.tile, lighting.clusterProjectionTransform[index]
		    );
		} else {
		    const glm::mat4 faces = this->pointShadowProjection (light, radius, frame.orthographic);

		    direction.x = faces[0][0];
		    direction.y = faces[1][1];
		    this->addPointShadow (
			light, faces, glm::vec3 (world[3]), frame.tile, lighting.clusterPointProjection[index],
			lighting.clusterProjectionTransform[index]
		    );
		}
	    }
	}

	extra.y = static_cast<float> (flags);
	count++;
    }

    const int pointsAndSpots = count;

    for (const Light* entry : lights) {
	const Light& light = *entry;

	if (light.type () != LightType::Tube) {
	    continue;
	}
	if (count >= lighting.clusterCapacity) {
	    break;
	}

	const glm::mat4 world = this->objectWorldMatrix (light);

	pack (light, world);
	lighting.clusterDirection[count]
	    = glm::vec4 (glm::vec3 (world * glm::vec4 (light.controlPoint->value->getVec3 (), 1.0f)), 0.0f);
	count++;
    }

    lighting.clusterCounts
	= glm::vec4 (static_cast<float> (pointsAndSpots), static_cast<float> (count - pointsAndSpots), 0.0f, 0.0f);
}
