#pragma once

#include <array>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "PuppetMesh.h"
#include "TimelineEdit.h"

// What moves in a puppet besides its sway: blend shapes of a locked mesh, expressions that mix them, clips with keys
// for the joints and the expressions, and the poses that are saved to be keyed again
namespace WallpaperEngine::Editor::PuppetMotion {
struct Key {
    int frame = 0;
    double value = 0.0;
    // `back`, `front`, `step`, ... of a key with curves (TimelineEdit); null for one joined by straight lines
    nlohmann::json curve;

    bool operator== (const Key&) const = default;
};

using Track = std::vector<Key>;

double valueAt (const Track& track, double frame, double without);
double valueAt (const Track& track, double frame, double without, const TimelineEdit::Clock& clock);
void setKey (Track& track, int frame, double value);
// a new key like the original's: a curve with automatic handles, a step for the draw order. A track whose keys are all
// joined by straight lines goes on with them
void setKey (Track& track, int frame, double value, const TimelineEdit::Clock& clock, bool step = false);
nlohmann::json keysOf (const Track& track, double factor = 1.0);
Track trackOf (const nlohmann::json& keys, double factor = 1.0);
bool removeKey (Track& track, int frame);

struct Shape {
    struct Moved {
	std::array<float, 2> offset {};
	float alpha = 1.0f;

	bool operator== (const Moved&) const = default;
    };

    int id = 0;
    std::string name;
    bool scriptAccess = false;
    // by the id of the mesh's point
    std::map<int, Moved> points;
    // the joint the shape fades with, -1 for none
    int joint = -1;
    bool alongAxis = false;
    double fadeStart = 200.0;
    double fadeEnd = 150.0;

    bool operator== (const Shape&) const = default;
};

struct Expression {
    int id = 0;
    std::string name;
    int low = 0;
    int high = 1;
    // value -> shape id -> weight
    std::map<int, std::map<int, double>> cells;

    bool operator== (const Expression&) const = default;
};

enum Channel { MoveX, MoveY, Turn, ScaleX, ScaleY, Opacity, DrawOrder, CHANNELS };

// `Turn` in degrees, the rest as the file has them; a joint at rest has 0 0 0 1 1 1 0
using JointPose = std::array<double, CHANNELS>;

constexpr JointPose AT_REST { 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 0.0 };

struct Clip {
    // the scene's animation layers name a clip by it, 0 for a clip that gets one when it is written
    int id = 0;
    std::string name;
    std::string mode = "loop";
    double fps = 30.0;
    int length = 60;
    bool wrapLoop = true;
    double smoothing = 0.0;
    double stiffness = 1.0;
    std::map<int, std::array<Track, CHANNELS>> joints;
    std::map<int, Track> expressions;
    std::map<std::pair<int, int>, Track> rules;
    std::set<int> disabled;
    // what the original's file has besides (events, controllers, further components of the bones), bones by position
    nlohmann::json other = nlohmann::json::object ();

    [[nodiscard]] TimelineEdit::Clock clock () const;

    bool operator== (const Clip&) const = default;
};

// a clip that wraps has its first frame after the last one: the original drops the keys from `length` on
void dropKeysPastLoop (Clip& clip);

struct Pose {
    std::string name;
    std::map<int, JointPose> joints;
    // the IK controllers of a pose of the original's file as they are there ({id, type, transform}), bones by position
    nlohmann::json controllers = nlohmann::json::array ();

    bool operator== (const Pose&) const = default;
};

struct Motion {
    std::vector<Shape> shapes;
    std::vector<Expression> expressions;
    std::vector<Clip> clips;
    std::vector<Pose> poses;

    bool operator== (const Motion&) const = default;
};

nlohmann::json write (const Motion& motion);
Motion read (const nlohmann::json& node);

// Ids for the clips without one, which the scene's layers name them by from then on. `taken` are the clips the puppet
// had so far; 1 is left to the clip that is made for the sway, the channels or the appearances
void numberClips (Motion& motion, const std::vector<std::pair<int, std::string>>& taken);

// joints were removed: `place` has the new number of every old one, -1 for a removed one
void renumberJoints (Motion& motion, const std::vector<int>& place);
void keepPointsOf (Motion& motion, const PuppetMesh::Mesh& mesh);
void dropShapes (Motion& motion);
void removeShape (Motion& motion, size_t shape);
void removeExpression (Motion& motion, size_t expression);
int freeId (const std::vector<Shape>& shapes);
int freeId (const std::vector<Expression>& expressions);

JointPose poseAt (const Clip& clip, int joint, double frame);
void keyPose (Clip& clip, const Pose& pose, int frame);
Pose poseOf (const Clip& clip, double frame, size_t joints);

std::map<int, double> weightsAt (const Expression& expression, double value);
// 0 is always inside. In the plain range 0..1 the pose at 0 is the resting one: its cell goes away, and a range that
// grows out of it hands the weights of that cell to 1
void setRange (Expression& expression, int low, int high);
std::map<int, double> weightsAt (const Motion& motion, const Clip& clip, double frame);

std::vector<std::array<float, 2>>
shapedPoints (const PuppetMesh::Mesh& mesh, const std::vector<Shape>& shapes, const std::map<int, double>& weights);

struct Skeleton {
    std::vector<std::pair<float, float>> joints;
    std::vector<int> parents;
    // degrees
    std::vector<double> turns;
};

struct Skinned {
    std::vector<std::pair<float, float>> joints;
    std::vector<std::array<float, 2>> points;
};

using Influences = std::vector<std::vector<std::pair<size_t, float>>>;

// `samples` are `puppet.weights`, one for every point
Influences influencesOf (const nlohmann::json& samples);

Skinned posed (
    const Skeleton& skeleton, const Pose& pose, const std::vector<std::array<float, 2>>& points,
    const Influences& influences
);

// the shapes and expressions of the puppet and its clips after the ones the source has. Shapes are left out of a source
// without its own vertices
void addTo (nlohmann::json& source, const Motion& motion);
// the other way: what addTo wrote, or the original's editor, with bones by position
Motion from (const nlohmann::json& source);
}
