R"(
float fogVisibility (float viewLength, float height) {
    float fogDistance = 0.0;
    float fogHeight = 0.0;
#if FOG_DIST
    fogDistance = clamp ((viewLength - g_FogDistanceParams.x) / g_FogDistanceParams.y, 0.0, 1.0);
    fogDistance = g_FogDistanceParams.z + g_FogDistanceParams.w * fogDistance * fogDistance;
#endif
#if FOG_HEIGHT
    fogHeight = clamp ((height - g_FogHeightParams.x) / g_FogHeightParams.y, 0.0, 1.0);
    fogHeight = g_FogHeightParams.z + g_FogHeightParams.w * fogHeight * fogHeight;
#endif
    float fogFactor = clamp (max (fogDistance, fogHeight), 0.0, 1.0);
    return 1.0 - fogFactor * fogFactor;
}
)"
