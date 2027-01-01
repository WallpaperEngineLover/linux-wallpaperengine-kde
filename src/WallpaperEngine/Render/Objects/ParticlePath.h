#pragma once

#include <optional>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include "WallpaperEngine/Render/PathCurve.h"

namespace WallpaperEngine::Render::Objects::ParticlePath {
struct Frame {
    const PathCurve* curve = nullptr;
    glm::mat4 toParticles { 1.0f };
    float length = 0.0f;
    bool closed = false;
    /** the curve's samples in particle space, made by the first nearest () */
    mutable std::vector<glm::vec3> points;
};

struct Sample {
    glm::vec3 position;
    glm::vec3 tangent;
    /** the path's own tangent turned into particle space, not normalized */
    glm::vec3 turnedTangent;
};

/** the frame of a curve placed by toParticles, nothing when its length or the matrix is unusable */
std::optional<Frame> frameOf (const PathCurve& curve, const glm::mat4& toParticles);
/** WE's particle path sampler: the progress is clamped to 0..1 on closed paths too */
std::optional<Sample> sample (const Frame& frame, float progress);
std::optional<float> nearest (const Frame& frame, const glm::vec3& position, float from, float to);
}
