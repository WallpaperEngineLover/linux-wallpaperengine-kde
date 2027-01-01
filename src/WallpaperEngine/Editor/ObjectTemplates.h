#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// Fresh objects with the keys the 2.8.42 editor gives each kind (the smallest object of each kind among the library's
// version 5 scenes); ids come from `SceneDocument::addObject`
namespace WallpaperEngine::Editor::ObjectTemplates {
// WE 2.9's way: the sign, inf / nan, or six fixed decimals without trailing zeros and point, "-0" as "0"
std::string compactNumber (float value);
std::string compactVector2 (float x, float y);
std::string compactVector3 (float x, float y, float z);
std::string vector2 (float x, float y);
std::string vector3 (float x, float y, float z);

nlohmann::json solidLayer (
    const std::string& name, float width, float height, float x, float y,
    const std::string& color = "1.00000 1.00000 1.00000"
);

nlohmann::json
compositionLayer (const std::string& kind, const std::string& name, float width, float height, float x, float y);

nlohmann::json transformLayer (const std::string& name, float x, float y);

// where WE puts something new into a 3D scene: the view's meeting point with the ground, 10 units away at most
std::array<float, 3> placeInView (const std::array<float, 3>& eye, const std::array<float, 3>& centre);
// "Auto scale" of a model import: a model over 0.9 or under 0.2 of `target` high is brought to that share of it
float autoScale (float height, float target);
// the scale of a layer in a 3D scene, 3 units high at most
std::string autoScaleVector (float height);

nlohmann::json
light (const std::string& type, float x, float y, float z, int sceneWidth = 1920, bool perspective = false);

nlohmann::json
sound (const std::string& name, const std::vector<std::string>& files, const std::string& playbackMode = "loop");

nlohmann::json text (const std::string& text, float x, float y);

nlohmann::json particleSystem (const std::string& name, float x, float y);

// A PUED0003 source for a picture of the given height: a base and a tip bone at the bottom of the picture (the mesh
// is the automatic one, centred, y up), skin weights that grow from the base to the tip along the picture's height
// and, with `swayRadians` above zero, a looping 4 second clip that turns the tip bone to both sides ("sway":
// plants, hair, banners)
nlohmann::json swayPuppet (int height, int subdivision, double swayRadians);
// one entry of a puppet's or model's "animationlayers" with the original's defaults, playing clip `animation`
nlohmann::json animationLayer (int id, int64_t animation, const std::string& name);

nlohmann::json key (int frame, double value);
// A puppet source with a chain of bones through `joints` (the joint positions in the picture's frame, x right, y up
// from the middle of the picture, root first), `subdivision` as in the automatic mesh, and, when `swayRadians` is
// above 0, a looping "Sway" clip that turns every bone but the root, each `delayFrames` later than the one before
// it (a wave along the chain). No weights: `automaticPuppetWeights` makes them from the skeleton and the picture
nlohmann::json
chainPuppet (const std::vector<std::pair<float, float>>& joints, int subdivision, double swayRadians, int delayFrames);

nlohmann::json skeletonPuppet (
    const std::vector<std::pair<float, float>>& joints, const std::vector<int>& parents, int subdivision,
    double swayRadians, int delayFrames, const std::vector<nlohmann::json>& constraints = {},
    const std::vector<nlohmann::json>& blendRules = {}, const std::vector<std::string>& names = {},
    const std::vector<std::array<double, 3>>& anglesDegrees = {}
);

// The `blendrules` of a bone as the constraints window's Blend Rules tab saves them (Match bone transforms with
// another bone dynamically during animation): a rule per target bone, `{amin: 0, amax: 5, target: "<bone id>"}` and
// the `mode` the droplist set ("transform" = origin and angles, "origin") once it was touched. `targets` are bone
// positions of the skeleton (a bone's id is its position); null for none
nlohmann::json blendRulesOf (const std::vector<std::pair<int, std::string>>& targets);

// The `constraints` of a bone for one of the editor's physics presets (bouncyrotation, bouncyposition,
// gravityrotation, gravityposition, dragrotation, dragposition; the preset table of the original's bone constraints
// window) and a responsiveness of 0 to 100: spring or rigid simulation keys of the preset, and the spring / rigid
// time `rf` (a rotation preset) or `tf` (a position preset) as the window sets it, 50 - 45 * responsiveness / 100
// rounded. Nothing (null) for "none" or a name that is not a preset
nlohmann::json physicsConstraints (const std::string& preset, int responsiveness);
nlohmann::json physicsDefaults (int responsiveness);
// the window's text for an angle in degrees: a direction ("cos -sin 0": gravity direction, tip forward angle) and a
// rotation limit ("0 0 radians"), numbers as JavaScript writes them (90 degrees is "6.123233995736766e-17 -1 0")
std::string directionText (double degrees);
std::string limitText (double degrees);

// the joints an IK end bone's constraints reach up: their `ikd`, at least 1, else 2
int ikDepth (const nlohmann::json& constraints);

// The light `object` as another kind (lpoint, lspot, ltube or ldirectional): its own settings stay (colour,
// intensity, radius, falloff, shadow, ...), the keys only the old kind has go (cones, tube end, cascades, projected
// texture, volumetrics a kind cannot cast) and the new kind's come with the values `light` gives them. Throws for a
// kind that does not exist or a tube light in a 2D scene
nlohmann::json
changeLightType (const nlohmann::json& object, const std::string& type, int sceneWidth, bool perspective);

// Fills `iksets` and `controllers` of a puppet object from the IK settings of its bones' `constraints`, the way the
// original's editor does when it saves: every bone with `ik` ends a chain of `ikd`
// parents (the preset ik2limbs has 2, ikrope4 4); the marked bones of a tree become one set, cut into subbases and
// chains at the branches; a chain of three or more joints whose end bone asks for the orientation controller
// (`ikg`) gets a pole controller, every end bone a target controller. Checked against the real editor's saves (tbr,
// Windows VM, five cases: arm, no pole, rope, two arms under one parent, an `ikce` bone beside an arm: tests
// "IkRealEditor"); an `ikce` limit outside every chain keeps its flag. Bone origins are taken as world positions
// (the angles of these puppets are zero). Existing `iksets` and `controllers` are replaced, none are written when
// no bone has `ik`
void addIkData (nlohmann::json& puppet);

}
