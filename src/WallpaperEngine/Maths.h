#pragma once

#include <glm/vec3.hpp>
#include <optional>
#include <random>

namespace WallpaperEngine::Maths {
// the single precision constants WE multiplies angles with
inline constexpr float DEG_TO_RAD = 0.017453292f;
inline constexpr float RAD_TO_DEG = 57.29578f;
float randomFloat (std::mt19937& rng, float min, float max);
float lerp (float t, float a, float b);
float fadeValue (float life, float startTime, float endTime, float startValue, float endValue);
/** wallpaper64.exe's HSV conversions, all channels 0..1 */
glm::vec3 hsvToRgb (const glm::vec3& hsv);
glm::vec3 rgbToHsv (const glm::vec3& rgb);
/** how far along direction a ray meets a box around 0 (WE 2.9: the far side from within, nothing behind the origin) */
std::optional<float> rayHitsBox (const glm::vec3& origin, const glm::vec3& direction, const glm::vec3& halfExtents);
}