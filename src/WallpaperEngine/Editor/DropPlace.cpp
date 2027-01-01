#include "DropPlace.h"

#include <cmath>
#include <cstring>

#include <glm/geometric.hpp>

#include "WallpaperEngine/Render/Objects/CMesh.h"
#include "WallpaperEngine/Render/Objects/PuppetMeshFile.h"

namespace WallpaperEngine::Editor {
namespace {
    constexpr double REACH = 50.0;
    constexpr double FLAT = 1e-7;
    constexpr uint32_t WIDE_INDICES = 1;
}

std::vector<glm::vec3> modelCorners (const std::vector<char>& mdl) {
    std::vector<glm::vec3> corners;

    try {
	const auto file = Render::Objects::readMdlvMeshes (mdl);

	for (size_t i = 0; i < file.meshes.size (); i++) {
	    const auto& mesh = file.meshes[i];
	    const size_t stride = Render::Objects::CMesh::vertexStride (mesh.format);
	    const size_t width = (mesh.flags & WIDE_INDICES) != 0 ? 4 : 2;

	    if (stride < sizeof (glm::vec3) || (!file.shown.empty () && !file.shown[i])) {
		continue;
	    }

	    const size_t vertices = mesh.vertices.second / stride;

	    for (size_t face = 0; face + 3 <= mesh.indices.second / width; face += 3) {
		glm::vec3 found[3];
		bool whole = true;

		for (size_t corner = 0; corner < 3; corner++) {
		    uint32_t index = 0;

		    std::memcpy (&index, mdl.data () + mesh.indices.first + (face + corner) * width, width);
		    whole = whole && index < vertices;

		    if (whole) {
			std::memcpy (
			    &found[corner], mdl.data () + mesh.vertices.first + index * stride, sizeof (glm::vec3)
			);
		    }
		}

		if (whole) {
		    corners.insert (corners.end (), std::begin (found), std::end (found));
		}
	    }
	}
    } catch (const std::exception&) {
	return {};
    }

    return corners;
}

glm::dvec3 dropPlace (const glm::dvec3& eye, const glm::dvec3& direction, const std::vector<glm::dvec3>& corners) {
    const glm::dvec3 along = glm::normalize (direction);
    double nearest = REACH;

    for (size_t i = 0; i + 2 < corners.size (); i += 3) {
	const glm::dvec3 first = corners[i + 1] - corners[i];
	const glm::dvec3 second = corners[i + 2] - corners[i];
	const glm::dvec3 across = glm::cross (along, second);
	const double size = glm::dot (across, first);

	if (std::abs (size) < FLAT) {
	    continue;
	}

	const glm::dvec3 from = eye - corners[i];
	const double u = glm::dot (from, across) / size;
	const glm::dvec3 side = glm::cross (from, first);
	const double v = glm::dot (along, side) / size;
	const double distance = glm::dot (second, side) / size;

	if (u >= 0.0 && v >= 0.0 && u + v <= 1.0 && distance > FLAT) {
	    nearest = std::min (nearest, distance);
	}
    }

    return eye + along * nearest;
}
}
