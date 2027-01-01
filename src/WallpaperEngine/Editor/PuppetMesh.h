#pragma once

#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "PuppetAppearances.h"

namespace WallpaperEngine::Editor {
struct PuppetPicture;
}

// The mesh of a puppet whose geometry is locked, edited by hand ("Edit Topology" of the original). Faces are polygons:
// what is removed inside the mesh leaves one bigger face, the compiler gets triangles
namespace WallpaperEngine::Editor::PuppetMesh {
using Edge = std::pair<uint32_t, uint32_t>;
using Face = std::vector<uint32_t>;

struct Mesh {
    // in the mesh's frame: the middle of the picture is 0 0, y upwards
    std::vector<std::array<float, 2>> points;
    // what blend shapes name the points by, from 1
    std::vector<int> ids;
    std::vector<Face> faces;

    bool operator== (const Mesh&) const = default;
    [[nodiscard]] bool empty () const { return faces.empty (); }
};

Mesh lock (const nlohmann::json& source, const PuppetPicture& picture);

nlohmann::json write (const Mesh& mesh);
Mesh read (const nlohmann::json& node);

// every edge once, the smaller end first
std::vector<Edge> edges (const Mesh& mesh);
std::set<uint32_t> borderPoints (const Mesh& mesh);

void removePoints (Mesh& mesh, const std::set<uint32_t>& points);
// the two faces of an edge become one, the face of an edge at the border goes away
void removeEdges (Mesh& mesh, const std::vector<Edge>& removed);
void removeFaces (Mesh& mesh, const std::set<size_t>& faces);
// "Remove inner" and "Reduce vertices" work on the pieces the selected points belong to, on all without a selection
void removeInnerPoints (Mesh& mesh, const std::set<uint32_t>& selected);
void reducePoints (Mesh& mesh, const std::set<uint32_t>& selected);
void openEdges (Mesh& mesh, const std::vector<Edge>& opened);
// false for a face with less than three points, one that crosses itself or an edge that has two faces already
bool addFace (Mesh& mesh, Face face);
uint32_t addPoint (Mesh& mesh, std::array<float, 2> at);

std::vector<std::array<uint32_t, 3>> triangles (const Mesh& mesh);
std::pair<std::vector<int>, int> pieces (const Mesh& mesh);

// the source with this mesh: its vertices, faces and vertex islands, the islands of its appearance groups and the
// weights (`weights` of the source when they belong to these points, else the automatic ones)
nlohmann::json applied (nlohmann::json source, const Mesh& mesh, const PuppetPicture& picture);

// a group's key for the pieces chosen by hand, named by the ids of their points so that they survive an edit of the
// mesh
constexpr const char* PICKED = "picked";
void pickIslands (nlohmann::json& group, const std::set<int>& shared, const std::set<int>& source, const Mesh& mesh);

nlohmann::json withIslands (nlohmann::json groups, const Mesh& mesh, const PuppetAppearances::Sheet& sheet);

// why the locked mesh cannot carry the drawings of the parts, empty when it can: a part needs an island under its
// reference, a "mesh" part islands of its own under every drawing
std::string islandProblem (const nlohmann::json& groups, const Mesh& mesh, const PuppetAppearances::Sheet& sheet);

// for every point the nearest of the old ones: what was painted there stays on an edited mesh
std::vector<size_t>
nearestPoints (const std::vector<std::array<float, 2>>& old, const std::vector<std::array<float, 2>>& points);

struct Coverage {
    bool unsafe = false;
    bool overflow = false;
    bool unverified = false;
};

Coverage coverageOf (const nlohmann::json& group, const Mesh& mesh, const PuppetAppearances::Sheet& sheet, int padding);

// the island ids `applied` gives the pieces start here
constexpr int FIRST_ISLAND = 9;
}
