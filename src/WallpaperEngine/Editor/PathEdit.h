#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>

#include "WallpaperEngine/Data/Model/Path.h"

namespace WallpaperEngine::Editor::PathEdit {
enum class Part { Position, Incoming, Outgoing };

constexpr size_t MAXIMUM_POINTS = 1024;

// a new path: no points in a 2D scene (the first clicks set them), two points 2 units apart in a 3D one
nlohmann::json create (bool perspective);

Data::Model::PathData read (const nlohmann::json& path);

// a point on a segment of the curve, at t (0..1) of its Bezier; the index of the new point
std::optional<size_t> split (nlohmann::json& path, size_t segment, float t);

std::optional<size_t> extend (nlohmann::json& path, const glm::vec3& position, bool atStart);

// a path keeps two points
bool remove (nlohmann::json& path, size_t index);
bool reverse (nlohmann::json& path);
void toggleClosed (nlohmann::json& path);

// automatic -> mirror -> independent -> corner
bool cycleMode (nlohmann::json& path, size_t index);

bool resetHandles (nlohmann::json& path, size_t index, bool perspective);
bool move (nlohmann::json& path, size_t index, Part part, const glm::vec3& value);

struct Hit {
    size_t segment;
    float t;
    float distance;
};

std::optional<Hit> nearest (const Data::Model::PathData& resolved, const glm::vec3& point);
glm::vec3 pointOf (const Data::Model::PathData& resolved, size_t segment, float t);
size_t segmentsOf (const Data::Model::PathData& resolved);

// "Animate path following" / "Animate path deformation": a timeline that takes the progress along the path once
struct Travel {
    double seconds = 5.0;
    std::string mode = "mirror";
    bool reverse = false;
    bool ease = false;
};

// the frames one traversal takes, 0 for a time the original refuses
int framesOf (double seconds);
nlohmann::json travelAnimation (const Travel& travel);

// "Animate path": the points and handles without an animation or a user property run on one local timeline, led by the
// first of the positions. The name of that one, empty when there is none to take
std::string animate (nlohmann::json& path);

struct PathTrack {
    std::string key;
    nlohmann::json animation;
};

std::vector<PathTrack> animationOf (const nlohmann::json& path);
void setAnimation (nlohmann::json& path, const std::vector<PathTrack>& tracks);
bool removeAnimation (nlohmann::json& path);
// "Point 2 outgoing" for "point7outgoing", by the point's place in the list
std::string labelOf (const nlohmann::json& path, const std::string& key);

// the animations of an object that run on the clock of `key`'s get its settings and run on their own
void detachClocks (nlohmann::json& object, const std::string& key);
}
