#pragma once

#include <cstdint>
#include <vector>

#include <glm/vec3.hpp>

#include "WallpaperEngine/Data/Model/Path.h"

namespace WallpaperEngine::Render {
/**
 * A path object's curve as WE 2.9 samples it: automatic handles per point, every segment
 * a cubic Bezier cut down until it is flat enough, each sample with its unit tangent and the length up to it
 */
class PathCurve {
public:
    struct Sample {
	glm::vec3 position;
	glm::vec3 tangent;
	float length;
    };

    explicit PathCurve (Data::Model::PathData data, int quality = 1);

    /** position and unit tangent at a fraction of the length; a closed path wraps, an open one clamps */
    bool evaluate (float progress, glm::vec3& position, glm::vec3& tangent) const;
    [[nodiscard]] const std::vector<Sample>& getSamples () const { return this->m_samples; }
    [[nodiscard]] const Data::Model::PathData& getData () const { return this->m_data; }
    /** one number per curve made, a copy keeps it */
    [[nodiscard]] uint64_t serial () const { return this->m_serial; }

    static void resolveHandles (Data::Model::PathData& data);

private:
    static uint64_t nextSerial ();
    void append (const glm::vec3& position, const glm::vec3& tangent);
    void subdivide (
	const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d, int depth,
	float distanceTolerance, float tangentTolerance
    );

    Data::Model::PathData m_data;
    std::vector<Sample> m_samples;
    uint64_t m_serial = nextSerial ();
};
}
