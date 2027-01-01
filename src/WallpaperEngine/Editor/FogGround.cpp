#include "FogGround.h"
#include "FogSurface.h"
#include "GroundMesh.h"

#include <array>
#include <charconv>
#include <cmath>
#include <numbers>
#include <ranges>

namespace WallpaperEngine::Editor::FogGround {
namespace {
    void dropUnused (FogSurface::Surface& surface) {
	std::vector<int> places (surface.points.size (), -1);
	std::vector<FogSurface::Point> points;

	for (int& corner : surface.corners) {
	    int& place = places[static_cast<size_t> (corner)];

	    if (place < 0) {
		place = static_cast<int> (points.size ());
		points.push_back (surface.points[static_cast<size_t> (corner)]);
	    }
	    corner = place;
	}

	surface.points = std::move (points);
    }
}

Mesh mesh (const TextureImage& depth, int width, int height, double fieldOfView) {
    if (width <= 0 || height <= 0 || fieldOfView <= 0.0 || fieldOfView >= 180.0) {
	return {};
    }

    GroundMesh::Mesh sheet;

    if (!GroundMesh::fromDepth (depth, 1, FogSurface::MostFaces, GroundMesh::Kind::Sheet, sheet)) {
	return {};
    }

    const double halfAngle = fieldOfView * (std::numbers::pi / 180.0) * 0.5;
    const FogSurface::Lens lens { static_cast<double> (width), static_cast<double> (height),
				  height * 0.5 / std::tan (halfAngle) };
    FogSurface::Surface surface;

    for (const auto& [x, y, z] : sheet.samples) {
	surface.points.push_back ({ static_cast<double> (x), static_cast<double> (y), static_cast<double> (z) });
    }

    for (const auto& face : sheet.triangles) {
	surface.corners.insert (surface.corners.end (), face.begin (), face.end ());
    }

    std::vector<bool> touches;

    surface = FogSurface::groundOf (surface, lens, touches);

    if (surface.corners.empty ()) {
	return {};
    }

    FogSurface::weld (surface, lens.aspect ());
    FogSurface::bridge (surface, lens.aspect ());
    FogSurface::tidy (surface, touches, lens);
    FogSurface::remesh (surface, lens);
    dropUnused (surface);

    Mesh made;

    made.edgeDistances = FogSurface::endDistances (surface, lens);

    for (const FogSurface::Point& point : surface.points) {
	made.samples.push_back ({ point.x, point.y, point.z });
    }

    for (size_t face = 0; face * 3 < surface.corners.size (); face++) {
	const auto corner = surface.corners.begin () + static_cast<ptrdiff_t> (face * 3);

	made.triangles.push_back (
	    { static_cast<uint16_t> (corner[0]), static_cast<uint16_t> (corner[1]), static_cast<uint16_t> (corner[2]) }
	);

	if (FogSurface::isSliver (surface, static_cast<int> (face * 3), lens.aspect ())) {
	    made.sliverFaces.push_back (static_cast<uint16_t> (face));
	}
    }

    return made;
}

std::string asScript (const Mesh& mesh) {
    std::string text;
    const auto append = [&text] (const char* name, const auto& numbers) {
	text += "const " + std::string (name) + " = [";

	for (const auto number : numbers) {
	    std::array<char, 32> part {};
	    const auto written = std::to_chars (part.data (), part.data () + part.size (), number);

	    text.append (text.back () == '[' ? "" : ",").append (part.data (), written.ptr);
	}

	text += "];\n";
    };

    append ("samples", mesh.samples | std::views::join);
    append ("triangles", mesh.triangles | std::views::join);
    append ("sliverFaces", mesh.sliverFaces);
    append ("edgeDistances", mesh.edgeDistances);

    return text;
}
}
