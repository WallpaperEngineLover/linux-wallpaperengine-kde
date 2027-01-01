#include "ClusteredLighting.h"

#include <algorithm>

namespace WallpaperEngine::Render::Shaders {
namespace {
    const char* kPuppetBias
	= R"(vec3 ApplyPuppetShadowReceiverBias(vec3 shadowWorldPos, vec3 worldToLightDirection, float shadowReceiverBias)
{
	return shadowWorldPos + worldToLightDirection * shadowReceiverBias;
}

)";

    const char* kShadowDerivatives = R"(	vec3 shadowWorldPosDx = CAST3(0.0);
	vec3 shadowWorldPosDy = CAST3(0.0);
#if SHADOW_PCSS_ACTIVE
	shadowWorldPosDx = ddx(shadowWorldPos);
	shadowWorldPosDy = ddy(shadowWorldPos);
#endif
)";

    const char* kLoopStart = R"({
	shadowNoisePosition = gl_FragCoord.xy;
	uint pointSpotCount = uint(g_LCluster_Counts.x);
	uint tubeCount = uint(g_LCluster_Counts.y);
	HINT_LOOP
	for (uint pointSpotIndex = 0u; pointSpotIndex < pointSpotCount; ++pointSpotIndex)
	{
		uint lightIndex = pointSpotIndex;
		vec4 lightOrigin = g_LCluster_Origin[lightIndex];
		vec4 lightColor = g_LCluster_Color[lightIndex];
		vec4 lightDirection = g_LCluster_Direction[lightIndex];
		vec4 lightExtra = g_LCluster_Extra[lightIndex];

		vec3 lightDelta = lightOrigin.xyz - worldPos;
#if SHADOW_PCSS_ACTIVE
		float distanceSquared = dot(lightDelta, lightDelta);

		// Keep normalization finite when the light is at the receiver position.
		float inverseLightDistance = rsqrt(max(distanceSquared, 1.0e-20));
		float lightDistance = distanceSquared * inverseLightDistance;
		vec3 normalizedLightDelta = lightDelta * inverseLightDistance;
		float dNL = GetShadowLightNormalFactor(normal, normalizedLightDelta);
		if (dNL <= 0.0)
			continue;

		float spotCookie = -dot(normalizedLightDelta, lightDirection.xyz);
#else
		float spotCookie = -dot(normalize(lightDelta), lightDirection.xyz);
#endif
		spotCookie = smoothstep(0.0, 1.0, spotCookie * lightDirection.w + lightExtra.x);
#if SHADOW_PCSS_ACTIVE
		if (spotCookie <= 0.0)
			continue;

#endif
		vec3 clusterColor = lightColor.rgb * spotCookie;
		float shadowFactor = 1.0;

		uint lightFlags = uint(lightExtra.y);
)";

    const char* kProjectedSpot = R"(		{
			uint projectionIndex = uint(lightExtra.z);
			if ((lightFlags & 4u) != 0u)
			{
				vec3 projectedCoords = CalculateProjectedCoords(worldPos, g_LCluster_Projection[projectionIndex]);
)";

    const char* kCookie = R"(				if ((lightFlags & 2u) != 0u)
				{
					vec2 cookieInside = step(abs(projectedCoords.xy - CAST2(0.5)), CAST2(0.5));
					clusterColor *= texSample2DLod(g_TextureLightCookie, projectedCoords.xy, 0.0).rgb * (cookieInside.x * cookieInside.y);
				}
)";

    const char* kSpotShadow = R"(				if ((lightFlags & 1u) != 0u)
				{
#if SHADOW_PCSS_ACTIVE
					projectedCoordsDx = CalculateProjectedCoords(worldPos + shadowWorldPosDx, g_LCluster_Projection[projectionIndex]) - projectedCoords;
					projectedCoordsDy = CalculateProjectedCoords(worldPos + shadowWorldPosDy, g_LCluster_Projection[projectionIndex]) - projectedCoords;
#endif
					shadowFactor = PerformShadowMapping(projectedCoords, g_LCluster_ProjectionTransform[projectionIndex], g_LCluster_PointProjection[projectionIndex], lightExtra.w, shadowNoisePosition, projectedCoordsDx, projectedCoordsDy);
				}
)";

    const char* kPuppetSpotShadow = R"(				if ((lightFlags & 1u) != 0u)
				{
					vec3 shadowReceiverWorldPos = ApplyPuppetShadowReceiverBias(shadowWorldPos, normalize(lightOrigin.xyz - shadowWorldPos), shadowReceiverBias);
					vec3 shadowProjectedCoords = CalculateProjectedCoords(shadowReceiverWorldPos, g_LCluster_Projection[projectionIndex]);
#if SHADOW_PCSS_ACTIVE
					projectedCoordsDx = CalculateProjectedCoords(shadowReceiverWorldPos + shadowWorldPosDx, g_LCluster_Projection[projectionIndex]) - shadowProjectedCoords;
					projectedCoordsDy = CalculateProjectedCoords(shadowReceiverWorldPos + shadowWorldPosDy, g_LCluster_Projection[projectionIndex]) - shadowProjectedCoords;
#endif
					shadowFactor = PerformShadowMapping(shadowProjectedCoords, g_LCluster_ProjectionTransform[projectionIndex], g_LCluster_PointProjection[projectionIndex], lightExtra.w, shadowNoisePosition, projectedCoordsDx, projectedCoordsDy);
				}
)";

    const char* kPointShadow = R"(			else
			{
				vec4 projectedCoords = CalculateProjectedCoordsPoint(shadowWorldPos, lightOrigin.xyz, lightDirection.xy, g_LCluster_PointProjection[projectionIndex], g_LCluster_ProjectionTransform[projectionIndex]);
				vec3 projectedCoordsDx = CAST3(0.0);
				vec3 projectedCoordsDy = CAST3(0.0);
#if SHADOW_PCSS_ACTIVE
				vec4 projectedCoordsOffsetX = CalculateProjectedCoordsPoint(shadowWorldPos + shadowWorldPosDx, lightOrigin.xyz, lightDirection.xy, g_LCluster_PointProjection[projectionIndex], g_LCluster_ProjectionTransform[projectionIndex]);
				vec4 projectedCoordsOffsetY = CalculateProjectedCoordsPoint(shadowWorldPos + shadowWorldPosDy, lightOrigin.xyz, lightDirection.xy, g_LCluster_PointProjection[projectionIndex], g_LCluster_ProjectionTransform[projectionIndex]);
				projectedCoordsDx = projectedCoordsOffsetX.xyz - projectedCoords.xyz;
				projectedCoordsDy = projectedCoordsOffsetY.xyz - projectedCoords.xyz;
#endif
				shadowFactor = PerformPointShadowMapping(projectedCoords, g_LCluster_ProjectionTransform[projectionIndex], g_LCluster_PointProjection[projectionIndex], lightExtra.w, shadowNoisePosition, projectedCoordsDx, projectedCoordsDy);
			}
)";

    const char* kPuppetPointShadow = R"(			else
			{
				vec3 shadowReceiverWorldPos = ApplyPuppetShadowReceiverBias(shadowWorldPos, normalize(lightOrigin.xyz - shadowWorldPos), shadowReceiverBias);
				vec4 projectedCoords = CalculateProjectedCoordsPoint(shadowReceiverWorldPos, lightOrigin.xyz, lightDirection.xy, g_LCluster_PointProjection[projectionIndex], g_LCluster_ProjectionTransform[projectionIndex]);
				vec3 projectedCoordsDx = CAST3(0.0);
				vec3 projectedCoordsDy = CAST3(0.0);
#if SHADOW_PCSS_ACTIVE
				vec4 projectedCoordsOffsetX = CalculateProjectedCoordsPoint(shadowReceiverWorldPos + shadowWorldPosDx, lightOrigin.xyz, lightDirection.xy, g_LCluster_PointProjection[projectionIndex], g_LCluster_ProjectionTransform[projectionIndex]);
				vec4 projectedCoordsOffsetY = CalculateProjectedCoordsPoint(shadowReceiverWorldPos + shadowWorldPosDy, lightOrigin.xyz, lightDirection.xy, g_LCluster_PointProjection[projectionIndex], g_LCluster_ProjectionTransform[projectionIndex]);
				projectedCoordsDx = projectedCoordsOffsetX.xyz - projectedCoords.xyz;
				projectedCoordsDy = projectedCoordsOffsetY.xyz - projectedCoords.xyz;
#endif
				shadowFactor = PerformPointShadowMapping(projectedCoords, g_LCluster_ProjectionTransform[projectionIndex], g_LCluster_PointProjection[projectionIndex], lightExtra.w, shadowNoisePosition, projectedCoordsDx, projectedCoordsDy);
			}
)";

    const char* kLoopEnd = R"(		}

#if SHADOW_PCSS_ACTIVE
		light += ComputePBRLightShadow(normal, normalizedLightDelta, viewVector, color, clusterColor, lightOrigin.w, lightColor.w, specularTint, ambient, roughness, metallic, shadowFactor, lightDistance, dNL);
#else
		light += ComputePBRLightShadow(normal, lightDelta, viewVector, color, clusterColor, lightOrigin.w, lightColor.w, specularTint, ambient, roughness, metallic, shadowFactor);
#endif
	}

	HINT_LOOP
	for (uint tubeIndex = 0u; tubeIndex < tubeCount; ++tubeIndex)
	{
		uint lightIndex = pointSpotCount + tubeIndex;
		vec4 lightOrigin = g_LCluster_Origin[lightIndex];
		vec4 lightColor = g_LCluster_Color[lightIndex];
		vec4 lightDirection = g_LCluster_Direction[lightIndex];

		vec3 lightDelta = PointSegmentDelta(worldPos, lightOrigin.xyz, lightDirection.xyz);
		light += ComputePBRLightShadow(normal, lightDelta, viewVector, color, lightColor.rgb, lightOrigin.w, lightColor.w, specularTint, ambient, roughness, metallic, 1.0);
	}
}
)";

    const char* kDirectionalShadowStart = R"(u;
#if SHADOW_PCSS_ACTIVE
	float dNL = GetShadowLightNormalFactor(normal, g_LDirectional_Direction[i].xyz);
	if (dNL > 0.0)
#endif
	{
)";

    const char* kDirectionalShadow
	= R"(		vec4 projectedCoords1 = CalculateProjectedCoordsCascades(shadowWorldPos, g_LFeature_ShadowProjection[p1]);
		vec4 projectedCoords2 = CalculateProjectedCoordsCascades(shadowWorldPos, g_LFeature_ShadowProjection[p2]);
		vec4 projectedCoords3 = CalculateProjectedCoordsCascades(shadowWorldPos, g_LFeature_ShadowProjection[p3]);
		projectedCoords1.xyz = mix(projectedCoords1.xyz, projectedCoords2.xyz, projectedCoords1.w);
		projectedCoords1.xyz = mix(projectedCoords1.xyz, projectedCoords3.xyz, projectedCoords2.w);
		vec3 projectedCoordsDx = CAST3(0.0);
		vec3 projectedCoordsDy = CAST3(0.0);

		// Match the coordinate selection: cascade 3 wins when cascade 2 is outside.
		uint projectionIndex;
		if (projectedCoords2.w >= 0.5)
		{
			projectionIndex = p3;
		}
		else if (projectedCoords1.w >= 0.5)
		{
			projectionIndex = p2;
		}
		else
		{
			projectionIndex = p1;
		}

#if SHADOW_PCSS_ACTIVE
		projectedCoordsDx = CalculateDirectionalShadowProjectedDelta(shadowWorldPosDx, g_LFeature_ShadowProjection[projectionIndex]);
		projectedCoordsDy = CalculateDirectionalShadowProjectedDelta(shadowWorldPosDy, g_LFeature_ShadowProjection[projectionIndex]);
#endif
		vec4 uvTransforms = g_LFeature_ShadowProjectionTransform[projectionIndex];
		vec4 shadowParams = g_LFeature_ShadowParams[projectionIndex];
		float shadowFactor = max(projectedCoords3.w, PerformDirectionalShadowMapping(projectedCoords1.xyz, uvTransforms, shadowParams, shadowNoisePosition, projectedCoordsDx, projectedCoordsDy));
		shadowFactor = mix(shadowFactor, 1.0, projectedCoords2.w * CalculateLastShadowCascadeFade(projectedCoords3.xy));
#if SHADOW_PCSS_ACTIVE
		light += ComputePBRLightShadowInfinite(normal, g_LDirectional_Direction[i].xyz, viewVector, color, g_LDirectional_Color[i].rgb, specularTint, ambient, roughness, metallic, shadowFactor, dNL);
#else
		light += ComputePBRLightShadowInfinite(normal, g_LDirectional_Direction[i].xyz, viewVector, color, g_LDirectional_Color[i].rgb, specularTint, ambient, roughness, metallic, shadowFactor);
#endif
	}
}
)";

    std::string unsignedConstant (const int value) { return std::to_string (value) + "u"; }

    void declareUniforms (std::string& out, const ClusteredLightingCombos& combos) {
	declareUniformArray (out, "vec4", "g_LCluster_Origin", combos.lights);
	declareUniformArray (out, "vec4", "g_LCluster_Color", combos.lights);
	declareUniformArray (out, "vec4", "g_LCluster_Direction", combos.lights);
	declareUniformArray (out, "vec4", "g_LCluster_Extra", combos.lights);
	declareUniformArray (out, "mat4", "g_LCluster_Projection", kClusterProjections);

	if (combos.shadows) {
	    declareUniformArray (out, "vec4", "g_LCluster_ProjectionTransform", kClusterProjections);
	    declareUniformArray (out, "vec4", "g_LCluster_PointProjection", kClusterProjections);
	}

	out += "uniform vec4 g_LCluster_Counts;\n";

	if (combos.directionals > 0) {
	    declareUniformArray (out, "vec4", "g_LDirectional_Color", combos.directionals);
	    declareUniformArray (out, "vec4", "g_LDirectional_Direction", combos.directionals);
	}

	if (combos.directionalShadows > 0) {
	    declareUniformArray (out, "mat4", "g_LFeature_ShadowProjection", 3 * combos.directionalShadows);
	    declareUniformArray (out, "vec4", "g_LFeature_ShadowProjectionTransform", 3 * combos.directionalShadows);
	    declareUniformArray (out, "vec4", "g_LFeature_ShadowParams", 3 * combos.directionalShadows);
	}
    }
}

void declareUniformArray (std::string& out, const char* type, const char* name, const int size) {
    out += std::string ("uniform ") + type + " " + name + "[" + std::to_string (size) + "];\n";
}

int clusterLightCapacity (const int lights, const int fragmentUniformComponents) {
    // four vec4 per light, 512 vec4 left for the material's own uniforms and the rest of the lighting
    constexpr int reserved = 512;
    const int room = std::max (kClusterLightStep, (fragmentUniformComponents / 4 - reserved) / 4);
    const int wanted = (std::max (lights, 1) + kClusterLightStep - 1) / kClusterLightStep * kClusterLightStep;

    return std::min ({ wanted, kClusterLights, room / kClusterLightStep * kClusterLightStep });
}

std::string clusteredLightingModule (const ClusteredLightingCombos& combos) {
    const bool puppet = combos.shadows && combos.puppetDepth;
    std::string out;

    declareUniforms (out, combos);

    if (puppet) {
	out += kPuppetBias;
	out += "vec3 PerformLighting_V1(vec3 worldPos, vec3 inputShadowWorldPos, float shadowReceiverBias, ";
    } else {
	out += "vec3 PerformLighting_V1(vec3 worldPos, ";
    }

    out += "vec3 color, vec3 normal, vec3 viewVector, vec3 specularTint, vec3 ambient, float roughness, float "
	   "metallic)\n{\n";
    out += puppet ? "\tvec3 shadowWorldPos = inputShadowWorldPos;\n" : "\tvec3 shadowWorldPos = worldPos;\n";
    out += "\tvec3 light = CAST3(0.0);\n\tvec2 shadowNoisePosition = CAST2(0.0);\n";

    if (combos.shadows) {
	out += kShadowDerivatives;
    }

    out += kLoopStart;

    if (combos.shadows) {
	out += "\t\tif ((lightFlags & 3u) != 0u)\n";
	out += kProjectedSpot;
	out += "\t\t\t\tvec3 projectedCoordsDx = CAST3(0.0);\n\t\t\t\tvec3 projectedCoordsDy = CAST3(0.0);\n";
	out += kCookie;
	out += puppet ? kPuppetSpotShadow : kSpotShadow;
	out += "\t\t\t}\n";
	out += puppet ? kPuppetPointShadow : kPointShadow;
    } else {
	out += "\t\tif ((lightFlags & 2u) != 0u)\n";
	out += kProjectedSpot;
	out += kCookie;
	out += "\t\t\t}\n";
    }

    out += kLoopEnd;

    if (puppet && combos.directionalShadows > 0) {
	out += "\tvec3 unbiasedShadowWorldPos = shadowWorldPos;\n";
    }

    int directional = 0;

    for (; directional < combos.directionalShadows; directional++) {
	out += "{\n\tconst uint i = " + std::to_string (directional) + kDirectionalShadowStart;

	if (puppet) {
	    out += "\t\tshadowWorldPos = ApplyPuppetShadowReceiverBias(unbiasedShadowWorldPos, "
		   "g_LDirectional_Direction[i].xyz, shadowReceiverBias);\n";
	}

	out += "\t\tconst uint p1 = " + unsignedConstant (3 * directional) + ";\n";
	out += "\t\tconst uint p2 = " + unsignedConstant (3 * directional + 1) + ";\n";
	out += "\t\tconst uint p3 = " + unsignedConstant (3 * directional + 2) + ";\n";
	out += kDirectionalShadow;
    }

    for (; directional < combos.directionals; directional++) {
	out += "{\n\tconst uint i = " + unsignedConstant (directional)
	    + ";\n\tlight += ComputePBRLightShadowInfinite(normal, g_LDirectional_Direction[i].xyz, viewVector, color, "
	      "g_LDirectional_Color[i].rgb, specularTint, ambient, roughness, metallic, 1.0);\n}\n";
    }

    out += "\treturn light;\n}\n";
    return out;
}
}
