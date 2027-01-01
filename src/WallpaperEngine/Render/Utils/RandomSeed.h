#pragma once

#include <cstdint>
#include <cstdlib>
#include <random>

namespace WallpaperEngine::Render::Utils {
/** What a scene's random draws start from: WE seeds its generator with the clock, so every start plays another order.
 *  Renders at a fixed timestep have to come out the same every time and take the number given for them */
inline uint32_t randomSeed (const uint32_t repeatable) {
    static const bool fixedTimestep = std::getenv ("LWE_FIXED_TIMESTEP") != nullptr;

    return fixedTimestep ? repeatable : std::random_device {}();
}
}
