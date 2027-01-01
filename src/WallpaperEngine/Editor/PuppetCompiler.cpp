#include "PuppetCompiler.h"

#include "AssetJson.h"
#include "AutoMesh.h"
#include "AutoWeights.h"
#include "ByteOut.h"
#include "IkSections.h"
#include "MaskCoverage.h"
#include "NearestSample.h"
#include "ObjectTemplates.h"
#include "PuppetAppearances.h"
#include "PuppetMath.h"
#include "PuppetSplice.h"
#include "SpacedFloats.h"
#include "StyledJsonWriter.h"
#include "UcrtMath.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <glm/gtc/constants.hpp>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace WallpaperEngine::Editor {
using nlohmann::json;

namespace {
    struct Vec3 {
	float x = 0, y = 0, z = 0;
    };

    struct BlendRule {
	int target = 0;
	uint32_t flags = 0;
	float start = 0;
	float range = 0;
    };

    struct Bone {
	std::string name;
	Vec3 origin;
	Vec3 angles;
	int parent = -1;
	bool hasId = false;
	int id = 0;
	int priority = 0;
	int priorityOffset = 0;
	std::optional<json> constraints;
	std::vector<BlendRule> blendRules;
	// the matrix of the reference pose (`puppet.referencepose`) in glm's layout: the file's rows are its columns
	std::optional<glm::mat4> pose;
	// its opacity there, for the clips that have no opacity keys of the bone
	float poseAlpha = 1.0f;
	// where the reference pose puts the bone (its origin without one): the IK lengths and directions are measured
	// there
	std::optional<Vec3> posedPlace;
	// 3x3 rotation, column vector convention (v' = R v)
	std::array<std::array<float, 3>, 3> rotation {};
    };

    struct Controller {
	uint32_t bone = 0;
	int64_t boneId = 0;
	uint32_t type = 0;
	Vec3 origin;
	Vec3 angles;
	// where its matrix puts it: `origin`, for a target moved with its bone by the reference pose
	Vec3 rest;
    };

    struct Rig {
	std::vector<Controller> controllers;
	std::vector<Ik::Set> sets;
    };

    struct Vertex {
	Vec3 position;
	Vec3 base;
	// the position a skinned hand made vertex is written with (the round trip through its bones), the rest of the
	// compiler sees `position`
	std::optional<Vec3> written;
	float u = 0, v = 0;
	// the v the tangents see: minus the flipped v of a hand made mesh (the compiler flips it on reading and back on
	// writing)
	float tangentV = 0;
	std::array<uint32_t, 4> indices {};
	std::array<float, 4> weights {};
	uint64_t island = 0;
	std::array<bool, 4> named { true, true, true, true };
	PuppetAppearances::Owner owner;
	// a drawing with its own mesh is moved onto the reference one, this is where the source has it
	std::optional<Vec3> unmoved;
    };

    [[noreturn]] void refuse (const std::string& what) { throw std::runtime_error ("puppet compiler: " + what); }

    std::vector<float> numbers (const json& value, size_t count, const char* what) {
	std::vector<float> out;

	if (value.is_string ()) {
	    std::istringstream in (value.get<std::string> ());
	    float number;

	    while (in >> number) {
		out.push_back (number);
	    }
	} else if (value.is_array ()) {
	    for (const auto& element : value) {
		out.push_back (element.get<float> ());
	    }
	} else if (value.is_number ()) {
	    out.push_back (value.get<float> ());
	}

	if (out.size () != count) {
	    refuse (std::string (what) + " needs " + std::to_string (count) + " numbers");
	}

	return out;
    }

    Vec3 vec3 (const json& object, const char* key, Vec3 fallback = {}) {
	const auto found = object.find (key);

	if (found == object.end ()) {
	    return fallback;
	}

	const auto n = numbers (*found, 3, key);

	return { n[0], n[1], n[2] };
    }

    template <typename T> void put (std::vector<uint8_t>& out, T value) {
	uint8_t bytes[sizeof (T)];

	std::memcpy (bytes, &value, sizeof (T));
	out.insert (out.end (), bytes, bytes + sizeof (T));
    }

    std::array<std::array<float, 3>, 3> rotationOf (const Vec3& angles) {
	// the closed form of WE (rows for row vectors), kept here as the column vector rotation
	const float cz = Ucrt::cosf (angles.z), sz = Ucrt::sinf (angles.z);
	const float cy = Ucrt::cosf (angles.y), sy = Ucrt::sinf (angles.y);
	const float cx = Ucrt::cosf (angles.x), sx = Ucrt::sinf (angles.x);
	const float rows[3][3] = { { cy * cz, cy * sz, -sy },
				   { ((sy * cz) * sx) - (cx * sz), ((sy * sz) * sx) + (cx * cz), sx * cy },
				   { ((cx * cz) * sy) + (sx * sz), ((cx * sz) * sy) - (sx * cz), cx * cy } };
	std::array<std::array<float, 3>, 3> out {};

	for (int r = 0; r < 3; r++) {
	    for (int c = 0; c < 3; c++) {
		out[r][c] = rows[c][r] + 0.0f;
	    }
	}

	return out;
    }

    float length (const Vec3& v) { return std::sqrt ((v.y * v.y + v.x * v.x) + v.z * v.z); }

    Vec3 sub (const Vec3& a, const Vec3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }

    Vec3 scale (const Vec3& a, float f) { return { a.x * f, a.y * f, a.z * f }; }

    // the face normals and the tangents (accumulated from the uv
    // derivatives, orthogonalised, handedness in w); the order of the float operations follows the original compiler
    void normalsAndTangents (
	const std::vector<Vertex>& vertices, const std::vector<uint16_t>& indices, std::vector<Vec3>& normals,
	std::vector<std::array<float, 4>>& tangents
    ) {
	const size_t count = vertices.size ();

	normals.assign (count, {});

	for (size_t t = 0; t + 2 < indices.size (); t += 3) {
	    const size_t a = indices[t], b = indices[t + 1], c = indices[t + 2];
	    const Vec3 e1 = sub (vertices[b].position, vertices[a].position);
	    const Vec3 e2 = sub (vertices[c].position, vertices[a].position);
	    const auto empty = [] (const Vec3& of) { return !((of.y * of.y + of.x * of.x) + of.z * of.z > 0.0f); };

	    if (empty (e1) || empty (e2)) {
		continue;
	    }

	    const float i1 = 1.0f / length (e1);
	    const float i2 = 1.0f / length (e2);
	    const Vec3 u = scale (e1, i1);
	    const Vec3 v = scale (e2, i2);
	    const Vec3 cross = { v.z * u.y - v.y * u.z, v.x * u.z - v.z * u.x, v.y * u.x - v.x * u.y };

	    if (empty (cross)) {
		continue;
	    }

	    const float inverse = 1.0f / length (cross);
	    const Vec3 n = scale (cross, inverse);

	    for (const size_t k : { a, b, c }) {
		normals[k].x += n.x;
		normals[k].y += n.y;
		normals[k].z += n.z;
	    }
	}

	// the tangents see the normals normalised once, the written ones are normalised twice (which matters in the
	// last bit)
	std::vector<Vec3> once;

	for (int pass = 0; pass < 2; pass++) {
	    for (auto& n : normals) {
		const float square = (n.y * n.y + n.x * n.x) + n.z * n.z;

		n = square <= 0.0f ? Vec3 { 0.0f, 0.0f, 1.0f } : scale (n, 1.0f / std::sqrt (square));
	    }

	    if (pass == 0) {
		once = normals;
	    }
	}

	// WE 2.9: per face the uv derivatives (faces without area, a uv determinant within the epsilon or any infinite
	// part add nothing), summed per vertex unnormalised
	const float epsilon = std::numeric_limits<float>::epsilon ();
	const auto finite = [] (float value) { return (std::bit_cast<uint32_t> (value) & 0x7F800000u) != 0x7F800000u; };
	std::vector<Vec3> tangent (count), bitangent (count);

	for (size_t t = 0; t + 2 < indices.size (); t += 3) {
	    const size_t a = indices[t], b = indices[t + 1], c = indices[t + 2];
	    const Vec3 e1 = sub (vertices[b].position, vertices[a].position);
	    const Vec3 e2 = sub (vertices[c].position, vertices[a].position);
	    const float cx = e1.y * e2.z - e1.z * e2.y;
	    const float cy = e1.z * e2.x - e2.z * e1.x;
	    const float cz = e2.y * e1.x - e1.y * e2.x;

	    if (!((cx * cx + cy * cy) + cz * cz > epsilon)) {
		continue;
	    }

	    // the uv array these see holds the v as read, before the flip the written uvs get
	    const float dv1 = vertices[b].tangentV - vertices[a].tangentV;
	    const float du1 = vertices[b].u - vertices[a].u;
	    const float dv2 = vertices[c].tangentV - vertices[a].tangentV;
	    const float du2 = vertices[c].u - vertices[a].u;
	    const float determinant = dv2 * du1 - dv1 * du2;

	    if (!finite (determinant) || !(std::fabs (determinant) > epsilon)) {
		continue;
	    }

	    const float r = 1.0f / determinant;
	    const Vec3 tan
		= { (e1.x * dv2 - e2.x * dv1) * r, (e1.y * dv2 - e2.y * dv1) * r, (e1.z * dv2 - e2.z * dv1) * r };
	    const Vec3 bit
		= { (e2.x * du1 - e1.x * du2) * r, (e2.y * du1 - e1.y * du2) * r, (e2.z * du1 - e1.z * du2) * r };

	    if (!finite (tan.x) || !finite (tan.y) || !finite (tan.z) || !finite (bit.x) || !finite (bit.y)
		|| !finite (bit.z)) {
		continue;
	    }

	    for (const size_t k : { a, b, c }) {
		tangent[k] = { tan.x + tangent[k].x, tan.y + tangent[k].y, tan.z + tangent[k].z };
		bitangent[k] = { bit.x + bitangent[k].x, bit.y + bitangent[k].y, bit.z + bitangent[k].z };
	    }
	}

	// per vertex: both made perpendicular to the normal (normalised once more), the tangent from the bitangent when
	// it has nothing left, from an axis when neither has; the handedness from the bitangent
	tangents.assign (count, {});

	for (size_t k = 0; k < count; k++) {
	    const Vec3& stored = once[k];
	    const float square = (stored.y * stored.y + stored.x * stored.x) + stored.z * stored.z;
	    Vec3 n { 0.0f, 1.0f, 0.0f };

	    if (square > epsilon) {
		const float inverse = 1.0f / std::sqrt (square);

		n = { inverse * stored.x, inverse * stored.y, inverse * stored.z };
	    }

	    const Vec3& tv = tangent[k];
	    const Vec3& bv = bitangent[k];
	    const float td = (tv.y * n.y + n.x * tv.x) + tv.z * n.z;
	    Vec3 t { tv.x - td * n.x, tv.y - td * n.y, tv.z - td * n.z };
	    const float bd = (bv.y * n.y + bv.x * n.x) + bv.z * n.z;
	    const Vec3 b { bv.x - bd * n.x, bv.y - bd * n.y, bv.z - bd * n.z };
	    const float bSquare = (b.y * b.y + b.x * b.x) + b.z * b.z;

	    if ((t.y * t.y + t.x * t.x) + t.z * t.z <= epsilon && bSquare > epsilon) {
		t = { b.z * n.y - b.y * n.z, b.x * n.z - b.z * n.x, b.y * n.x - b.x * n.y };
	    }

	    const float tSquare = (t.y * t.y + t.x * t.x) + t.z * t.z;

	    if (tSquare > epsilon) {
		const float inverse = 1.0f / std::sqrt (tSquare);

		t = { t.x * inverse, t.y * inverse, t.z * inverse };
	    } else {
		const float ux = std::fabs (n.x) >= 0.89999998f ? 0.0f : 1.0f;
		const float uy = std::fabs (n.x) >= 0.89999998f ? 1.0f : 0.0f;
		const float z = ux * n.y - uy * n.x;
		const float y = n.x * 0.0f - ux * n.z;
		const float x = uy * n.z - n.y * 0.0f;
		const float inverse = 1.0f / std::sqrt ((y * y + x * x) + z * z);

		t = { inverse * x, inverse * y, inverse * z };
	    }

	    float handed = 1.0f;

	    if (bSquare > epsilon) {
		const float inverse = 1.0f / std::sqrt (bSquare);
		const float side
		    = ((n.z * t.x - n.x * t.z) * (inverse * b.y) + (n.y * t.z - n.z * t.y) * (inverse * b.x))
		    + (n.x * t.y - n.y * t.x) * (inverse * b.z);

		handed = side < 0.0f ? 1.0f : -1.0f;
	    }

	    // written normalised once more, like the normals
	    t = scale (t, 1.0f / length (t));
	    tangents[k] = { t.x, t.y, t.z, handed };
	}
    }

    void checkKeys (const json& object, std::initializer_list<const char*> allowed, const char* where) {
	for (const auto& [key, value] : object.items ()) {
	    if (std::find_if (allowed.begin (), allowed.end (), [&key] (const char* name) { return key == name; })
		== allowed.end ()) {
		refuse (std::string ("'") + key + "' in " + where + " is not supported yet");
	    }
	}
    }

    // the compiler's reading of a bone's blendrules: an object needs a string `target` (read
    // like atoi, a bone id), `mode` "origin" or "axis" (axis takes numeric amin / amax and a true chainalignaxis), a
    // string element is a target alone
    std::vector<BlendRule> readBlendRules (const json& list) {
	std::vector<BlendRule> rules;

	const auto target
	    = [] (const std::string& text) { return static_cast<int> (std::strtol (text.c_str (), nullptr, 10)); };

	for (const auto& element : list) {
	    BlendRule rule;

	    if (element.is_object ()) {
		const auto targetFound = element.find ("target");

		if (targetFound == element.end () || !targetFound->is_string ()) {
		    continue;
		}

		rule.target = target (targetFound->get<std::string> ());

		const auto modeFound = element.find ("mode");

		if (modeFound != element.end () && modeFound->is_string ()) {
		    const std::string mode = modeFound->get<std::string> ();

		    if (mode == "origin") {
			rule.flags |= 1;
		    } else if (mode == "axis") {
			rule.flags |= 2;

			const auto amin = element.find ("amin");
			const auto amax = element.find ("amax");
			const auto chain = element.find ("chainalignaxis");

			if (amin != element.end () && amin->is_number ()) {
			    rule.start = amin->get<float> ();
			}

			if (amax != element.end () && amax->is_number ()) {
			    rule.range = amax->get<float> () - rule.start;
			}

			if (chain != element.end () && chain->is_boolean () && chain->get<bool> ()) {
			    rule.flags |= 0x10000;
			}
		    }
		}
	    } else if (element.is_string ()) {
		rule.target = target (element.get<std::string> ());
	    } else {
		continue;
	    }

	    rules.push_back (rule);
	}

	return rules;
    }

    const json& member (const json& object, const char* key) {
	static const json none = json::array ();
	const auto found = object.find (key);

	return found == object.end () ? none : *found;
    }

    std::vector<Bone> readBones (const json& list) {
	if (!list.is_array () || list.empty ()) {
	    refuse ("a puppet needs at least one bone");
	}

	std::vector<Bone> bones;

	for (const auto& entry : list) {
	    checkKeys (
		entry,
		{ "name", "origin", "angles", "parent", "id", "priority", "priorityoffset", "constraints",
		  "blendrules" },
		"a bone"
	    );

	    Bone bone;

	    bone.name = entry.value ("name", std::string ());
	    bone.origin = vec3 (entry, "origin");
	    bone.angles = vec3 (entry, "angles");
	    bone.parent = intField (entry, "parent", -1);
	    bone.priority = entry.value ("priority", 0);
	    bone.priorityOffset = entry.value ("priorityoffset", 0);

	    if (entry.contains ("constraints")) {
		if (!entry["constraints"].is_object ()) {
		    refuse ("constraints has to be an object");
		}

		bone.constraints = entry["constraints"];
	    }

	    bone.blendRules = readBlendRules (listField (entry, "blendrules"));

	    if (entry.contains ("id")) {
		bone.hasId = true;
		bone.id = entry["id"].get<int> ();
	    }

	    bone.rotation = rotationOf (bone.angles);
	    bones.push_back (bone);
	}

	// `parent` is a position in the list whatever the ids say (the compiler keeps the bones in order and never maps
	// it)
	for (const auto& bone : bones) {
	    if (bone.parent < -1 || bone.parent >= static_cast<int> (bones.size ())) {
		refuse ("bone '" + bone.name + "' has a parent that does not exist");
	    }
	}

	return bones;
    }

    // a PUED0002 source has its physics in the units from before WE 2.9. An MDLV0026 file is taken as it is, so they
    // get the conversion WE does on loading older files (PuppetBonePhysics::convertFromBefore29)
    void convertPhysicsFromBefore29 (json& constraints) {
	const auto on = [&constraints] (const char* key) {
	    const auto found = constraints.find (key);
	    return found != constraints.end () && found->is_boolean () && found->get<bool> ();
	};
	const auto scale = [&constraints] (const char* key, double factor) {
	    if (const auto found = constraints.find (key); found != constraints.end () && found->is_number ()) {
		*found = found->get<double> () * factor;
	    }
	};

	if (!on ("r") || (!on ("re") && !on ("se"))) {
	    return;
	}

	const auto found = constraints.find ("ri");
	const double inertia
	    = 1.0 - (found != constraints.end () && found->is_number () ? found->get<double> () : 0.0) / 100.0;

	if (on ("re")) {
	    if (on ("ge")) {
		if (!on ("t")) {
		    scale ("m", inertia * 6.0);
		}

		scale ("rf", 2.0 / 3.0);
	    }

	    constraints["ri"] = 100.0 - inertia * 50.0;
	} else {
	    constraints["ri"] = 100.0 - inertia * 70.0;
	    scale ("rs", 0.75);
	}
    }

    uint32_t boneIndex (const json& value, size_t count, const char* what) {
	if (!value.is_number_integer () || value.get<int64_t> () < 0
	    || value.get<int64_t> () >= static_cast<int64_t> (count)) {
	    refuse (std::string (what) + " names a bone that does not exist");
	}

	return value.get<uint32_t> ();
    }

    // controllers name bones by id, iksets by the position in the list
    Rig readRig (const json& puppet, const std::vector<Bone>& bones) {
	const size_t boneCount = bones.size ();
	Rig rig;

	for (const auto& entry : puppet.value ("controllers", json::array ())) {
	    if (!entry.is_object () || !entry.contains ("id") || !entry.contains ("type") || !entry.contains ("origin")
		|| !entry.contains ("angles")) {
		refuse ("a controller needs id, type, origin and angles");
	    }

	    checkKeys (entry, { "id", "name", "type", "origin", "angles" }, "a controller");

	    Controller controller;

	    controller.boneId = numberField<int64_t> (entry, "id", 0);

	    const auto bone = std::ranges::find_if (bones, [&controller] (const Bone& one) {
		return (one.hasId ? static_cast<int64_t> (one.id) : 0) == controller.boneId;
	    });

	    if (bone == bones.end ()) {
		refuse ("a controller names a bone that does not exist");
	    }

	    controller.bone = static_cast<uint32_t> (bone - bones.begin ());
	    controller.type = entry["type"].get<uint32_t> ();
	    controller.origin = vec3 (entry, "origin");
	    controller.angles = vec3 (entry, "angles");
	    controller.rest = controller.origin;
	    rig.controllers.push_back (controller);
	}

	rig.sets = Ik::readSets (
	    puppet.value ("iksets", json::array ()),
	    [boneCount] (const json& value, const char* what) { return boneIndex (value, boneCount, what); },
	    [&bones] (uint32_t endBone) {
		const auto& constraints = bones[endBone].constraints;

		return constraints && stringField (*constraints, "ikm") == "rope";
	    },
	    checkKeys
	);

	return rig;
    }

    using Key = PuppetMath::Key;

    // WE 2.9: a handle counts unless it says "enabled": false
    bool handleEnabled (const json& key, const char* side) {
	const auto found = key.find (side);

	if (found == key.end () || !found->is_object ()) {
	    return false;
	}

	const auto enabled = found->find ("enabled");

	return enabled == found->end () || !enabled->is_boolean () || enabled->get<bool> ();
    }

    float handle (const json& key, const char* side, const char* axis) {
	if (!handleEnabled (key, side)) {
	    return 0.0f;
	}

	const auto& found = key[side];
	const auto value = found.find (axis);

	return value != found.end () && value->is_number () ? value->get<float> () : 0.0f;
    }

    // keys with a number frame and value, from frame 0 on and each later than the one before it (the others are
    // dropped)
    std::vector<Key> readKeys (const json& list) {
	std::vector<Key> keys;

	for (const auto& entry : list) {
	    checkKeys (entry, { "frame", "value", "back", "front", "step", "lockangle", "locklength" }, "a keyframe");

	    if (!entry.contains ("frame") || !entry["frame"].is_number () || !entry.contains ("value")
		|| !entry["value"].is_number ()) {
		continue;
	    }

	    Key key;

	    key.frame = entry["frame"].get<int> ();

	    if (key.frame <= (keys.empty () ? -1 : keys.back ().frame)) {
		continue;
	    }

	    key.value = entry["value"].get<float> ();
	    key.step = entry.contains ("step") && entry["step"].is_boolean () && entry["step"].get<bool> ();
	    key.backEnabled = handleEnabled (entry, "back");
	    key.frontEnabled = handleEnabled (entry, "front");
	    key.backX = handle (entry, "back", "x");
	    key.backY = handle (entry, "back", "y");
	    key.frontX = handle (entry, "front", "x");
	    key.frontY = handle (entry, "front", "y");
	    keys.push_back (key);
	}

	return keys;
    }

    // WE 2.9's value between two keys: a straight line when the handles are zero or lie on it, else the cubic Bezier
    // through them, its x solved for the frame by Newton steps kept inside a bisection bracket (24 steps at most,
    // within 0.01 of a frame)
    float between (const Key& a, const Key& b, int frame) {
	const float epsilon = std::numeric_limits<float>::epsilon ();
	const float inverse = 1.0f / static_cast<float> (b.frame - a.frame);
	const float delta = b.value - a.value;
	const float x1 = a.frontX * 0.5f;
	const float x2 = b.backX * 0.5f + 1.0f;
	const float y1 = a.value + a.frontY;
	const float y2 = b.value + b.backY;
	const float x = static_cast<float> (frame - a.frame) * inverse;

	if ((a.frontX == 0.0f && a.frontY == 0.0f && b.backX == 0.0f && b.backY == 0.0f)
	    || (y1 == x1 * delta + a.value && y2 == x2 * delta + a.value)) {
	    return x * delta + a.value;
	}

	const float tolerance = std::max (inverse * 0.0099999998f, epsilon);
	float low = 0.0f;
	float high = 1.0f;
	float t = x;

	for (int step = 0; step < 24; step++) {
	    const float u = 1.0f - t;
	    const float u3 = u * 3.0f;
	    const float b1 = u3 * u;
	    const float f = (((((u * u) * u) * 0.0f) + ((b1 * t) * x1)) + (((u3 * t) * t) * x2)) + ((t * t) * t) - x;

	    if (tolerance >= std::fabs (f)) {
		break;
	    }

	    if (f >= 0.0f) {
		high = t;
	    } else {
		low = t;
	    }

	    float next = (high + low) * 0.5f;
	    const float slope
		= ((((u * 6.0f) * t) * (x2 - x1)) + ((x1 - 0.0f) * b1)) + (((t * 3.0f) * t) * (1.0f - x2));

	    if (std::fabs (slope) > epsilon) {
		const float newton = t - f / slope;

		if (newton > low && high > newton) {
		    next = newton;
		}
	    }

	    if (next == t) {
		break;
	    }

	    t = next;
	}

	const float u = 1.0f - t;

	return (((((u * 3.0f) * u) * t) * y1 + ((u * u) * u) * a.value) + (((u * 3.0f) * t) * t) * y2)
	    + ((t * t) * t) * b.value;
    }

    // a clip's `smoothing` / `stiffness`: a spring over the samples of a transform channel, nothing at smoothing 0
    struct Spring {
	float fps = 30.0f;
	float smoothing = 0.0f;
	float stiffness = 1.0f;
    };

    void smoothSamples (std::vector<float>& samples, const Spring& spring) {
	if (samples.empty ()) {
	    return;
	}

	const float step = 1.0f / spring.fps;
	float current = samples.front ();
	float previous = current;

	for (float& sample : samples) {
	    const float coasting = current * 1.9f - previous * 0.89999998f;

	    previous = current;
	    current = ((((sample - current) * step) * step) * spring.stiffness + coasting - sample) * spring.smoothing
		+ sample;
	    sample = current;
	}
    }

    // the samples of one channel component: `length + 1`, or `length` for a looping clip (mode loop with wraploop).
    // A looping clip with two keys or more ends in a closing key at the sample count with the first key's value and
    // step (incoming handle the first key's outgoing one mirrored when that is enabled), keys past it are dropped,
    // and sample 0 is the last sample's value (transform channels only)
    std::vector<float>
    bake (std::vector<Key> keys, int length, bool loop, bool copyFirst = true, const Spring& spring = {}) {
	const int count = loop ? length : length + 1;
	std::vector<float> out (static_cast<size_t> (std::max (count, 0)), 0.0f);

	if (keys.empty () || out.empty ()) {
	    return out;
	}

	if (loop && keys.size () > 1) {
	    while (keys.size () > 1 && keys.back ().frame > count) {
		keys.pop_back ();
	    }

	    if (keys.size () > 1) {
		const Key first = keys.front ();

		if (keys.back ().frame != count) {
		    Key closing;

		    closing.frame = count;
		    closing.backX = closing.backY = closing.frontX = closing.frontY = 0.0f;
		    closing.backEnabled = closing.frontEnabled = false;
		    keys.push_back (closing);
		}

		Key& last = keys.back ();

		if (first.frontEnabled) {
		    last.backEnabled = true;
		    last.backX = -first.frontX;
		    last.backY = -first.frontY;
		} else {
		    last.backEnabled = false;
		}

		last.step = first.step;
		last.value = first.value;
	    }
	}

	size_t next = 0;

	for (int frame = 0; frame < count; frame++) {
	    if (keys.size () == 1) {
		out[frame] = keys.front ().value;
		continue;
	    }

	    while (next < keys.size () && keys[next].frame <= frame) {
		next++;
	    }

	    if (next == 0) {
		out[frame] = keys.front ().value;
	    } else if (next == keys.size ()) {
		out[frame] = keys.back ().value;
	    } else {
		const Key& a = keys[next - 1];
		const Key& b = keys[next];

		out[frame] = a.frame == frame || b.step ? a.value : between (a, b, frame);
	    }
	}

	// transform channels: sample 0 of a looping clip is the last of a smoothed copy, then all are smoothed
	if (copyFirst) {
	    if (loop) {
		std::vector<float> copy = out;

		smoothSamples (copy, spring);
		out[0] = copy.back ();
	    }

	    smoothSamples (out, spring);
	}

	return out;
    }

    // matrix times vector, the four column terms added in pairs
    glm::vec4 transformPoint (const glm::mat4& m, const glm::vec4& v) {
	return (m[0] * v.x + m[1] * v.y) + (m[2] * v.z + m[3] * v.w);
    }

    // matrix times matrix, every column summed from the left
    glm::mat4 multiplyMatrices (const glm::mat4& a, const glm::mat4& b) {
	glm::mat4 out;

	for (int c = 0; c < 4; c++) {
	    const glm::vec4 v = b[c];

	    out[c] = ((a[0] * v.x + a[1] * v.y) + a[2] * v.z) + a[3] * v.w;
	}

	return out;
    }

    // the compiler's 4 x 4 inverse (cofactors, the operations in this order; glm's column major element
    // order)
    glm::mat4 compilerInverse (const glm::mat4& matrix) {
	const float* a2 = &matrix[0][0];
	const float v2 = a2[10], v3 = a2[5], v4 = a2[6], v5 = a2[4], v6 = a2[7], v7 = a2[15], v8 = a2[11], v9 = a2[14],
		    v10 = a2[13], v11 = a2[9];
	const float v43 = (v2 * v7) - (v9 * v8);
	const float v29 = (v7 * v4) - (v9 * v6);
	const float v30 = (v8 * v4) - (v2 * v6);
	const float v31 = (v7 * v11) - (v8 * v10);
	const float v32 = (v7 * v3) - (v6 * v10);
	const float v33 = (v8 * v3) - (v6 * v11);
	const float v42 = (v9 * v11) - (v2 * v10);
	const float v35 = (v9 * v3) - (v4 * v10);
	const float v12 = a2[8];
	const float v36 = (a2[10] * v3) - (v4 * v11);
	const float v13 = a2[12];
	const float v14 = (v7 * v12) - (v8 * v13);
	const float v37 = (v7 * v5) - (v6 * v13);
	const float v38 = (v8 * v5) - (v6 * v12);
	const float v15 = a2[10];
	const float v44 = (v9 * v12) - (v15 * v13);
	const float v34 = (v9 * v5) - (v4 * v13);
	const float v16 = (v10 * v12) - (v11 * v13);
	const float v41 = (v15 * v5) - (v4 * v12);
	const float v17 = a2[3];
	const float v40 = (v11 * v5) - (v3 * v12);
	const float v18 = a2[1];
	const float v39 = (v10 * v5) - (v3 * v13);
	const float v19 = a2[2];
	const float v20 = ((v3 * v43) - (v4 * v31)) + (v6 * v42);
	const float v21 = (v5 * v31) - (v3 * v14);
	const float v22 = (v5 * v43) - (v4 * v14);
	const float v23 = a2[0];
	const float v24 = v21 + (v6 * v16);
	const float v25 = (((a2[4] * v42) - (v3 * v44)) + (a2[6] * v16)) * -1.0f;
	const float v26 = (v22 + (v6 * v44)) * -1.0f;
	const float v27 = 1.0f / (((v25 * v17) + (v24 * v19)) + ((v26 * v18) + (v20 * a2[0])));
	float r[16];

	r[0] = v27 * v20;
	r[1] = v27 * ((((v18 * v43) - (v19 * v31)) + (v17 * v42)) * -1.0f);
	r[2] = v27 * (((v18 * v29) - (v19 * v32)) + (v17 * v35));
	r[3] = v27 * ((((v18 * v30) - (v19 * v33)) + (v17 * v36)) * -1.0f);
	r[4] = v27 * v26;
	r[5] = v27 * (((v23 * v43) - (v19 * v14)) + (v17 * v44));
	r[6] = v27 * ((((v23 * v29) - (v19 * v37)) + (v17 * v34)) * -1.0f);
	r[7] = v27 * (((v23 * v30) - (v19 * v38)) + (v17 * v41));
	r[8] = v27 * v24;
	r[9] = v27 * ((((v23 * v31) - (v18 * v14)) + (v17 * v16)) * -1.0f);
	r[10] = v27 * (((v23 * v32) - (v18 * v37)) + (v17 * v39));
	r[11] = v27 * ((((v23 * v33) - (v18 * v38)) + (v40 * v17)) * -1.0f);
	r[12] = v27 * v25;
	r[13] = v27 * (((v23 * v42) - (v18 * v44)) + (v19 * v16));
	r[14] = v27 * ((((v23 * v35) - (v18 * v34)) + (v19 * v39)) * -1.0f);
	r[15] = v27 * (((v23 * v36) - (v18 * v41)) + (v40 * v19));

	glm::mat4 out;

	std::memcpy (&out[0][0], r, sizeof (r));

	return out;
    }

    glm::mat4 worldOf (const Bone& bone) {
	glm::mat4 world (1.0f);

	for (int r = 0; r < 3; r++) {
	    for (int c = 0; c < 3; c++) {
		world[c][r] = bone.rotation[r][c];
	    }
	}

	world[3] = glm::vec4 (bone.origin.x, bone.origin.y, bone.origin.z, 1.0f);

	return world;
    }

    std::vector<glm::mat4> skinWorldsOf (const std::vector<Bone>& bones, bool posed = false);

    // a bone with `ikce` true and a child gets ikrminl / ikrmaxl, the limits turned around the direction
    // the parent points at it: `ikrmin` / `ikrmax` are replaced by an explicit ikrminl / ikrmaxl when those are
    // numbers, 0 when none is (a string is no number); with the child on the positive side of the parent's z axis they
    // become pi - max and pi - min, else min - pi and max - pi. The compiler stops on such a bone without a parent, so
    // this refuses it.
    void addIkceLimits (json& result, const json& given, const std::vector<Bone>& bones, size_t index) {
	const auto flag = given.find ("ikce");

	if (flag == given.end () || !flag->is_boolean () || !flag->get<bool> ()) {
	    return;
	}

	const Bone& bone = bones[index];

	if (bone.parent < 0) {
	    refuse ("a root bone cannot have ikce");
	}

	int child = -1;

	for (size_t k = 0; k < bones.size (); k++) {
	    if (bones[k].parent == static_cast<int> (index)) {
		child = static_cast<int> (k);
	    }
	}

	if (child < 0) {
	    return;
	}

	// a bone with physics has none
	const bool simulated = (boolField (given, "r") || boolField (given, "t"))
	    && (boolField (given, "re") || boolField (given, "se"));
	const auto limit = [&] (const char* own, const char* plain) {
	    return simulated ? 0.0f : numberField (given, own, numberField (given, plain, 0.0f));
	};
	const float low = limit ("ikrminl", "ikrmin");
	const float high = limit ("ikrmaxl", "ikrmax");

	const std::vector<glm::mat4> worlds = skinWorldsOf (bones, true);
	const glm::mat4& above = worlds[static_cast<size_t> (bone.parent)];
	const glm::vec4& at = worlds[index][3];
	const glm::vec4& tip = worlds[static_cast<size_t> (child)][3];
	const float dx = at.x - above[3].x, dy = at.y - above[3].y, dz = at.z - above[3].z;
	const float inverse = 1.0f / std::sqrt ((dx * dx + dy * dy) + dz * dz);
	const float nx = dx * inverse, ny = dy * inverse, nz = dz * inverse;
	const float zx = above[2].x + 0.0f, zy = above[2].y + 0.0f, zz = above[2].z + 0.0f;
	const float side
	    = (((zz * nx - zx * nz) * (tip.y - at.y) + (zy * nz - zz * ny) * (tip.x - at.x))
	       + (zx * ny - zy * nx) * (tip.z - at.z));
	const auto [min, max] = Ik::ikceLimits (low, high, side);

	result["ikrminl"] = min;
	result["ikrmaxl"] = max;
    }

    std::vector<glm::mat4> placedWorldsOf (const std::vector<Bone>& bones);
    glm::mat4 localOf (const std::vector<Bone>& bones, size_t index);

    std::array<float, 3> wordsOf (const std::string& text) { return spacedFloats<3> (text); }

    float thirdWord (const std::string& text) { return wordsOf (text)[2]; }

    // glm::rotation ((1, 0, 0), to) as the compiler builds it turned into a matrix, the columns of a column major 3x3
    std::array<std::array<float, 3>, 3> rotationFromX (const std::array<float, 3>& to) {
	float w, x, y, z;
	const float cosine = (1.0f * to[0] + 0.0f * to[1]) + 0.0f * to[2];

	// the compiler's compares are "not above": a NaN takes the first two ways and comes out as a NaN rotation
	if (!(cosine >= 0.99999988f)) {
	    if (!(cosine < -0.99999988f)) {
		const float root = std::sqrt ((cosine + 1.0f) + (cosine + 1.0f));
		const auto scale = static_cast<float> (1.0 / root);

		w = root * 0.5f;
		x = (to[2] * 0.0f - 0.0f * to[1]) * scale;
		y = (0.0f * to[0] - to[2] * 1.0f) * scale;
		z = (to[1] * 1.0f - 0.0f * to[0]) * scale;
	    } else {
		// turned all the way round: the axis is y, the angle is half a turn (cos of the float pi / 2, not zero)
		w = std::cos (1.57079637f);
		x = 0.0f;
		y = 1.0f;
		z = 0.0f;
	    }
	} else {
	    w = 1.0f;
	    x = y = z = 0.0f;
	}

	const float zz = z * z, yz = y * z, xz = x * z, xx = x * x, xy = x * y;
	const float yy = y * y, xw = x * w, zw = z * w, yw = y * w;

	return { {
	    { 1.0f - ((zz + yy) + (zz + yy)), (zw + xy) + (zw + xy), (xz - yw) + (xz - yw) },
	    { (xy - zw) + (xy - zw), 1.0f - ((zz + xx) + (zz + xx)), (xw + yz) + (xw + yz) },
	    { (yw + xz) + (yw + xz), (yz - xw) + (yz - xw), 1.0f - ((yy + xx) + (yy + xx)) },
	} };
    }

    std::string compilerNumber (float value) { return ObjectTemplates::compactNumber (value); }

    std::string compilerVector (float x, float y, float z) {
	return compilerNumber (x) + " " + compilerNumber (y) + " " + compilerNumber (z);
    }

    // the keys the compiler reads are there as null, and the limit angles the editor writes as the z component of the
    // three axes the bone may turn about move into the slots of the enabled axes
    void nullKeysAndLimits (json& result, bool tipGiven) {
	for (const char* key : { "a", "lamax", "lamin", "rax", "ray", "raz", "s" }) {
	    // with a usable `tipposition` the compiler never reads `a` and `s`
	    if (tipGiven && (std::string_view (key) == "a" || std::string_view (key) == "s")) {
		continue;
	    }

	    if (!result.contains (key)) {
		result[key] = nullptr;
	    }
	}

	if (result["lamin"].is_string () && result["lamax"].is_string () && result["rax"].is_boolean ()
	    && result["ray"].is_boolean () && result["raz"].is_boolean ()) {
	    const float low = thirdWord (result["lamin"].get<std::string> ());
	    const float high = thirdWord (result["lamax"].get<std::string> ());

	    if (low != 0.0f && high != 0.0f) {
		const bool x = result["rax"].get<bool> (), y = result["ray"].get<bool> (),
			   z = result["raz"].get<bool> ();
		result["lamin"] = compilerVector (x ? low : 0.0f, y ? low : 0.0f, z ? low : 0.0f);
		result["lamax"] = compilerVector (x ? high : 0.0f, y ? high : 0.0f, z ? high : 0.0f);
	    }
	}
    }

    void toleranceOf (json& result, const json& given) {
	const float tolerance = numberField (given, "tm", 10.0f);

	result["tm"] = tolerance <= 0.0f ? 10.0f : tolerance;
    }

    // the constraint's axis `a`, normalised twice as the compiler does; none or a zero one is the x axis
    std::array<float, 3> constraintAxis (const json& given) {
	std::array<float, 3> axis = { 0.0f, 0.0f, 0.0f };

	if (hasString (given, "a")) {
	    axis = wordsOf (given["a"].get<std::string> ());
	}

	const float squared = (axis[1] * axis[1] + axis[0] * axis[0]) + axis[2] * axis[2];

	if (squared == 0.0f) {
	    axis[0] = 1.0f;
	} else {
	    const auto inverse = static_cast<float> (1.0 / std::sqrt (squared));

	    axis = { axis[0] * inverse, axis[1] * inverse, axis[2] * inverse };
	}

	const float again = std::sqrt ((axis[1] * axis[1] + axis[0] * axis[0]) + axis[2] * axis[2]);
	const auto again1 = static_cast<float> (1.0 / again);

	return { again1 * axis[0], again1 * axis[1], again1 * axis[2] };
    }

    std::array<float, 3> unitOf (float x, float y, float z) {
	const float norm = std::sqrt ((y * y + x * x) + z * z);
	const auto inverse = static_cast<float> (1.0 / norm);

	return { x * inverse, y * inverse, z * inverse };
    }

    // the direction turned from the x axis onto the constraint's axis, times the scale
    std::string turnedTail (const json& given, const std::array<float, 3>& direction, float scale) {
	const auto turn = rotationFromX (constraintAxis (given));

	const std::array<float, 3> tail = {
	    ((turn[0][0] * direction[0] + turn[1][0] * direction[1]) + turn[2][0] * direction[2]) + 0.0f,
	    ((turn[0][1] * direction[0] + turn[1][1] * direction[1]) + turn[2][1] * direction[2]) + 0.0f,
	    ((turn[0][2] * direction[0] + turn[1][2] * direction[1]) + turn[2][2] * direction[2]) + 0.0f,
	};

	return compilerVector (tail[0] * scale, tail[1] * scale, tail[2] * scale);
    }

    // the direction of the bone's tail in its own frame, times the scale (`s`, else the longest child distance, else
    // 100)
    std::string tailPoint (const json& given, const Vec3* childOffset, float longest, bool several) {
	auto scale = numberField<float> (given, "s", 0.0f);
	std::array<float, 3> direction = { 1.0f, 0.0f, 0.0f };

	if (!several && childOffset != nullptr && longest != 0.0f) {
	    direction = unitOf (childOffset->x, childOffset->y, childOffset->z);
	}

	if (scale == 0.0f) {
	    scale = longest;
	}

	if (scale <= 0.0f) {
	    scale = 100.0f;
	}

	return turnedTail (given, direction, scale);
    }

    // WE 2.9's tail of a model bone: the skin's tip when it has a length (its direction, and its length without a
    // positive `s`); else the farthest child's direction (x for none or several) and distance, a bone without
    // children falling back to its box, then to its offset from the parent; 1 when all of these are zero
    std::string modelTailPoint (const json& given, const ModelBoneReach& reach) {
	auto scale = numberField<float> (given, "s", 0.0f);
	const auto& tip = reach.skinTip;
	const float tipSquared = (tip[1] * tip[1] + tip[0] * tip[0]) + tip[2] * tip[2];

	if (std::isfinite (tip[0]) && std::isfinite (tip[1]) && std::isfinite (tip[2]) && std::isfinite (tipSquared)
	    && tipSquared > 0.0f) {
	    const float length = std::sqrt (tipSquared);

	    if (scale <= 0.0f) {
		scale = length;
	    }

	    return turnedTail (given, { tip[0] / length, tip[1] / length, tip[2] / length }, scale);
	}

	if (scale == 0.0f) {
	    scale = reach.longest;
	}

	if (!(scale > 0.0f) && reach.children == 0) {
	    scale = reach.boxReach;

	    if (!(scale > 0.0f) && reach.hasParent) {
		scale = reach.parentOffset;
	    }
	}

	if (!(scale > 0.0f)) {
	    scale = 1.0f;
	}

	std::array<float, 3> direction = { 1.0f, 0.0f, 0.0f };

	if (reach.longest != 0.0f && reach.children == 1) {
	    direction = unitOf (reach.childOffset[0], reach.childOffset[1], reach.childOffset[2]);
	}

	return turnedTail (given, direction, scale);
    }

    // WE 2.9's `tipposition` ("x y z", three words): the tail as given when all three are finite and not all zero
    std::optional<std::array<float, 3>> tipPosition (const json& given) {
	if (!hasString (given, "tipposition")) {
	    return std::nullopt;
	}

	const std::string text = given["tipposition"].get<std::string> ();
	std::array<float, 3> tip {};
	const char* at = text.c_str ();

	for (size_t k = 0; k < 3; k++) {
	    if (*at == '\0') {
		return std::nullopt;
	    }

	    tip[k] = static_cast<float> (std::strtod (at, nullptr));

	    if (k == 2) {
		break;
	    }

	    while (*at != '\0' && *at != ' ') {
		at++;
	    }

	    if (*at == '\0') {
		return std::nullopt;
	    }

	    while (*at == ' ') {
		at++;
	    }
	}

	const float square = (tip[0] * tip[0] + tip[1] * tip[1]) + tip[2] * tip[2];

	if (!std::isfinite (tip[0]) || !std::isfinite (tip[1]) || !std::isfinite (tip[2]) || !std::isfinite (square)
	    || !(square > 0.0f)) {
	    return std::nullopt;
	}

	return tip;
    }

    // the rest of the compiler's per bone constraint text: the nulls for the keys it reads, the limit angles moved into
    // the enabled axes, `tm`, `beforeTail` (what only puppets do) and `tp`
    // the defaults a bone always gets (a, lamax, lamin, rax, ray, raz, s as null, tm 10.0, tp). `tp` is where the
    // bone's tail is: the direction to its farthest child in the bone's own frame (+x for none or several), turned
    // by the rotation that takes the x axis onto the bone's `a` axis and as long as `s` (else the distance to the
    // farthest child, else 100); a bone without a string `a` turns by nothing (2.8.42 reused the direction the bone
    // before it ended with). A user `tp` is ignored and so is a `tm` that is not a positive number
    std::string physicsTail (
	json result, const json& given, const std::function<std::string ()>& tail,
	const std::function<void (json&)>& beforeTail
    ) {
	const auto tip = tipPosition (given);

	result.erase ("tipposition");
	nullKeysAndLimits (result, tip.has_value ());
	toleranceOf (result, given);

	if (beforeTail) {
	    beforeTail (result);
	}

	result["tp"] = tip.has_value () ? compilerVector ((*tip)[0], (*tip)[1], (*tip)[2]) : tail ();

	return writeCompact (result);
    }

    std::string
    physicsOf (const std::vector<Bone>& bones, size_t index, const Vec3* childOffset, float longest, bool several) {
	json result = json::object ();
	const json& own = *bones[index].constraints;
	// what the compiler works with it reads back from a text of 8 digits
	const json given = json::parse (writeCompact (own));
	const bool ikse = boolField (given, "ikse");
	const bool rope = !ikse && stringField (given, "ikm") == "rope";

	// the user's keys without the editor's own (preset, presetresponsiveness, layout); ikm is never kept, ikfe only
	// for a rope bone
	for (const auto& [key, value] : own.items ()) {
	    if (key != "preset" && key != "presetresponsiveness" && key != "layout" && key != "tp" && key != "ikm"
		&& (key != "ikfe" || rope)) {
		result[key] = value;
	    }
	}

	const auto tail = [&] { return tailPoint (given, childOffset, longest, several); };

	return physicsTail (std::move (result), given, tail, [&] (json& value) {
	    addIkceLimits (value, given, bones, index);
	});
    }

    // a rule aims at the first bone with that id (a bone without `id` has 0), a rule without such a bone is dropped;
    // every kept rule gets the next number of the whole puppet
    struct RuleRecord {
	uint32_t bone, number, target;
	BlendRule rule;
    };

    std::vector<RuleRecord> blendRecords (const std::vector<Bone>& bones) {
	std::vector<RuleRecord> records;

	for (size_t i = 0; i < bones.size (); i++) {
	    for (const BlendRule& rule : bones[i].blendRules) {
		for (size_t k = 0; k < bones.size (); k++) {
		    if ((bones[k].hasId ? bones[k].id : 0) == rule.target) {
			records.push_back (
			    { static_cast<uint32_t> (i), static_cast<uint32_t> (records.size ()),
			      static_cast<uint32_t> (k), rule }
			);
			break;
		    }
		}
	    }
	}

	return records;
    }

    void writeBlendRules (std::vector<uint8_t>& out, const std::vector<Bone>& bones) {
	const std::vector<RuleRecord> records = blendRecords (bones);

	put<uint32_t> (out, static_cast<uint32_t> (records.size ()));

	for (const RuleRecord& record : records) {
	    put<uint32_t> (out, record.bone);
	    put<uint32_t> (out, record.number);
	    put<uint32_t> (out, record.target);
	    put<uint32_t> (out, record.rule.flags);

	    if ((record.rule.flags & 2) != 0) {
		put<float> (out, record.rule.start);
		put<float> (out, record.rule.range);
	    }
	}
    }

    void writeIkSections (std::vector<uint8_t>& out, const std::vector<Bone>& bones, const Rig& rig) {
	std::vector<int> parents (bones.size ());
	std::vector<float> lengths (bones.size (), 0.0f);
	std::vector<Ik::Controller> controllers;

	// a bone's length is that of its local translation times its reference pose (a root's local is its world); the
	// directions to the children are taken between the posed places
	for (size_t i = 0; i < bones.size (); i++) {
	    glm::mat4 local = localOf (bones, i);

	    if (bones[i].pose) {
		local = multiplyMatrices (local, *bones[i].pose);
	    }

	    parents[i] = bones[i].parent;
	    lengths[i] = length ({ local[3].x, local[3].y, local[3].z });
	}

	controllers.reserve (rig.controllers.size ());
	for (const Controller& controller : rig.controllers) {
	    controllers.push_back ({ controller.bone, controller.type });
	}

	const std::vector<glm::mat4> placed = placedWorldsOf (bones);
	const auto place = [&placed] (size_t i) { return Vec3 { placed[i][3].x, placed[i][3].y, placed[i][3].z }; };

	Ik::writeSections (
	    out, parents, lengths,
	    [&place] (size_t bone, size_t child) {
		const Vec3 delta = sub (place (child), place (bone));
		const float inverse = 1.0f / length (delta);

		return std::array<float, 3> { delta.x * inverse, delta.y * inverse, delta.z * inverse };
	    },
	    rig.sets, controllers
	);
    }

    struct IntPoint {
	int x = 0, y = 0;
    };

    // cv::convexHull (int points, not clockwise, points returned): Sklansky's scan of the points sorted by x then y
    int sklansky (const std::vector<const IntPoint*>& array, int start, int end, int* stack, int nsign, int sign2) {
	const int incr = end > start ? 1 : -1;
	int pprev = start, pcur = pprev + incr, pnext = pcur + incr;
	int stackSize = 3;

	if (start == end || (array[start]->x == array[end]->x && array[start]->y == array[end]->y)) {
	    stack[0] = start;
	    return 1;
	}

	stack[0] = pprev;
	stack[1] = pcur;
	stack[2] = pnext;
	end += incr;

	const auto sign = [] (int64_t value) { return (value > 0) - (value < 0); };

	while (pnext != end) {
	    const int cury = array[pcur]->y;
	    const int nexty = array[pnext]->y;
	    const int by = nexty - cury;

	    if (sign (by) != nsign) {
		const int ax = array[pcur]->x - array[pprev]->x;
		const int bx = array[pnext]->x - array[pcur]->x;
		const int ay = cury - array[pprev]->y;
		const int64_t convexity = static_cast<int64_t> (ay) * bx - static_cast<int64_t> (ax) * by;

		if (sign (convexity) == sign2 && (ax != 0 || ay != 0)) {
		    pprev = pcur;
		    pcur = pnext;
		    pnext += incr;
		    stack[stackSize] = pnext;
		    stackSize++;
		} else if (pprev == start) {
		    pcur = pnext;
		    stack[1] = pcur;
		    pnext += incr;
		    stack[2] = pnext;
		} else {
		    stack[stackSize - 2] = pnext;
		    pcur = pprev;
		    pprev = stack[stackSize - 4];
		    stackSize--;
		}
	    } else {
		pnext += incr;
		stack[stackSize - 1] = pnext;
	    }
	}

	return --stackSize;
    }

    std::vector<const IntPoint*> sortedPointers (const std::vector<IntPoint>& points, int& minyIndex, int& maxyIndex) {
	const int total = static_cast<int> (points.size ());
	std::vector<const IntPoint*> pointer (total);

	minyIndex = 0;
	maxyIndex = 0;

	for (int i = 0; i < total; i++) {
	    pointer[i] = &points[i];
	}

	std::sort (pointer.begin (), pointer.end (), [] (const IntPoint* p1, const IntPoint* p2) {
	    if (p1->x != p2->x) {
		return p1->x < p2->x;
	    }

	    if (p1->y != p2->y) {
		return p1->y < p2->y;
	    }

	    return p1 < p2;
	});

	for (int i = 1; i < total; i++) {
	    const int y = pointer[i]->y;

	    if (pointer[minyIndex]->y > y) {
		minyIndex = i;
	    }

	    if (pointer[maxyIndex]->y < y) {
		maxyIndex = i;
	    }
	}

	return pointer;
    }

    int gatherHull (
	const std::vector<const IntPoint*>& pointer, const IntPoint* data0, int* stack, int* hullbuf, int minyIndex,
	int maxyIndex
    ) {
	const int total = static_cast<int> (pointer.size ());
	int nout = 0;

	int* tlStack = stack;
	int tlCount = sklansky (pointer, 0, maxyIndex, tlStack, -1, 1);
	int* trStack = stack + tlCount;
	int trCount = sklansky (pointer, total - 1, maxyIndex, trStack, -1, -1);

	std::swap (tlStack, trStack);
	std::swap (tlCount, trCount);

	for (int i = 0; i < tlCount - 1; i++) {
	    hullbuf[nout++] = static_cast<int> (pointer[tlStack[i]] - data0);
	}

	for (int i = trCount - 1; i > 0; i--) {
	    hullbuf[nout++] = static_cast<int> (pointer[trStack[i]] - data0);
	}

	const int stopIndex = trCount > 2 ? trStack[1] : tlCount > 2 ? tlStack[tlCount - 2] : -1;
	int* blStack = stack;
	int blCount = sklansky (pointer, 0, minyIndex, blStack, 1, -1);
	int* brStack = stack + blCount;
	int brCount = sklansky (pointer, total - 1, minyIndex, brStack, 1, 1);

	if (stopIndex >= 0) {
	    const int checkIndex = blCount > 2 ? blStack[1] : blCount + brCount > 2 ? brStack[2 - blCount] : -1;

	    if (checkIndex == stopIndex
		|| (checkIndex >= 0 && pointer[checkIndex]->x == pointer[stopIndex]->x
		    && pointer[checkIndex]->y == pointer[stopIndex]->y)) {
		blCount = std::min (blCount, 2);
		brCount = std::min (brCount, 2);
	    }
	}

	for (int i = 0; i < blCount - 1; i++) {
	    hullbuf[nout++] = static_cast<int> (pointer[blStack[i]] - data0);
	}

	for (int i = brCount - 1; i > 0; i--) {
	    hullbuf[nout++] = static_cast<int> (pointer[brStack[i]] - data0);
	}

	return nout;
    }

    struct HullExtremes {
	int minIdx = 0;
	int maxIdx = 0;
	int lt = 0;
    };

    HullExtremes hullExtremes (const int* hullbuf, int nout) {
	HullExtremes found;

	for (int i = 1; i < nout; i++) {
	    const int idx = hullbuf[i];

	    found.lt += hullbuf[i - 1] < idx;

	    if (found.lt > 1 && found.lt <= i - 2) {
		break;
	    }

	    if (idx < hullbuf[found.minIdx]) {
		found.minIdx = i;
	    }

	    if (idx > hullbuf[found.maxIdx]) {
		found.maxIdx = i;
	    }
	}

	return found;
    }

    void rotateRingToStart (int* hullbuf, int* stack, int nout, int start, bool ascending) {
	int j = start;
	int i;

	for (i = 0; i < nout; i++) {
	    const int currIdx = stack[i] = hullbuf[j];
	    const int nextJ = j + 1 < nout ? j + 1 : 0;
	    const int nextIdx = hullbuf[nextJ];

	    if (i < nout - 1 && (ascending != (currIdx < nextIdx))) {
		break;
	    }

	    j = nextJ;
	}

	if (i == nout) {
	    std::memcpy (hullbuf, stack, nout * sizeof (hullbuf[0]));
	}
    }

    void shiftHullOrder (int* hullbuf, int* stack, int nout) {
	if (nout < 3) {
	    return;
	}

	const HullExtremes extremes = hullExtremes (hullbuf, nout);
	const int mmdist = std::abs (extremes.maxIdx - extremes.minIdx);

	if ((mmdist == 1 || mmdist == nout - 1) && (extremes.lt <= 1 || extremes.lt >= nout - 2)) {
	    const bool ascending = (extremes.maxIdx + 1) % nout == extremes.minIdx;
	    const int start = ascending ? extremes.minIdx : extremes.maxIdx;

	    if (start > 0) {
		rotateRingToStart (hullbuf, stack, nout, start, ascending);
	    }
	}
    }

    std::vector<IntPoint> convexHull (const std::vector<IntPoint>& points) {
	const int total = static_cast<int> (points.size ());

	if (total == 0) {
	    return {};
	}

	int minyIndex = 0, maxyIndex = 0;
	const std::vector<const IntPoint*> pointer = sortedPointers (points, minyIndex, maxyIndex);
	std::vector<int> stackBuffer (total + 2), hullBuffer (total);
	const IntPoint* data0 = points.data ();
	int nout = 0;

	if (pointer[0]->x == pointer[total - 1]->x && pointer[0]->y == pointer[total - 1]->y) {
	    hullBuffer[nout++] = 0;
	} else {
	    nout = gatherHull (pointer, data0, stackBuffer.data (), hullBuffer.data (), minyIndex, maxyIndex);

	    shiftHullOrder (hullBuffer.data (), stackBuffer.data (), nout);
	}

	std::vector<IntPoint> hull;

	hull.reserve (nout);
	for (int i = 0; i < nout; i++) {
	    hull.push_back (data0[hullBuffer[i]]);
	}

	return hull;
    }

    using Capsule = std::array<float, 19>;

    Capsule defaultCapsule () { return { 0.5f, 0.5f, 0.5f, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0.5f, 0.5f, 0.5f, 1 }; }

    // the vertices each bone carries: the ones with a weight above 0.3 on it plus the ones it weighs most
    // (a vertex on no written face is left out)
    std::vector<std::vector<Vec3>> carriedVertices (
	const std::vector<Vertex>& vertices, const std::vector<uint16_t>& faceVertices, const size_t boneCount
    ) {
	std::vector<std::vector<Vec3>> carried (boneCount);
	std::vector<bool> used (vertices.size (), false);

	for (const uint16_t vertex : faceVertices) {
	    if (vertex < used.size ()) {
		used[vertex] = true;
	    }
	}

	for (size_t v = 0; v < vertices.size (); v++) {
	    if (!used[v]) {
		continue;
	    }

	    const Vertex& vertex = vertices[v];
	    int best = -1;
	    float bestWeight = 0.0f;

	    for (int k = 0; k < 4; k++) {
		if (vertex.weights[k] > bestWeight) {
		    best = static_cast<int> (vertex.indices[k]);
		    bestWeight = vertex.weights[k];
		}

		if (vertex.weights[k] > 0.30000001f) {
		    carried[vertex.indices[k]].push_back (vertex.position);
		}
	    }

	    if (best >= 0) {
		carried[best].push_back (vertex.position);
	    }
	}

	return carried;
    }

    // the convex hull of what a bone carries, taken into the bone's space and cut to integer x / y; nothing for a bone
    // with 3 points or fewer or a degenerate hull
    std::optional<std::vector<Vec3>> boneHull (const std::vector<Vec3>& carried, const Bone& bone) {
	if (carried.size () <= 3) {
	    return std::nullopt;
	}

	std::vector<IntPoint> points;

	const glm::mat4 toBone = compilerInverse (worldOf (bone));

	for (const Vec3& p : carried) {
	    const glm::vec4 local = transformPoint (toBone, glm::vec4 (p.x, p.y, p.z, 1.0f));

	    points.push_back ({ static_cast<int> (local.x), static_cast<int> (local.y) });
	}

	const std::vector<IntPoint> hullInts = convexHull (points);

	if (hullInts.size () < 3) {
	    return std::nullopt;
	}

	std::vector<Vec3> hull;

	hull.reserve (hullInts.size ());
	for (const IntPoint& p : hullInts) {
	    hull.push_back ({ static_cast<float> (p.x), static_cast<float> (p.y), 0.0f });
	}

	return hull;
    }

    struct Box {
	Vec3 low, high;
	float score;
    };

    // the hull's box with its x axis turned onto `direction`, scored by half its squared diagonal
    Box measureBox (const std::vector<Vec3>& hull, Vec3 direction) {
	Box box { { 3.4028235e38f, 3.4028235e38f, 3.4028235e38f }, { -3.4028235e38f, -3.4028235e38f, 0.0f }, 0.0f };
	const float negativeY = -direction.y;

	for (const Vec3& p : hull) {
	    const float x = (p.y * direction.y + p.x * direction.x) + p.z * direction.z;
	    const float y = (p.y * direction.x + p.x * negativeY) + p.z * 0.0f;

	    box.low = { std::fmin (x, box.low.x), std::fmin (y, box.low.y), std::fmin (p.z, box.low.z) };
	    box.high = { std::fmax (x, box.high.x), std::fmax (y, box.high.y), std::fmax (p.z, box.high.z) };
	}

	const float squared = ((box.high.y - box.low.y) * (box.high.y - box.low.y)
			       + (box.high.x - box.low.x) * (box.high.x - box.low.x))
	    + (box.high.z - box.low.z) * (box.high.z - box.low.z);
	const float length = std::sqrt (squared);

	box.score = (length * length) * 0.5f;

	return box;
    }

    struct TurnedBox {
	Box box;
	Vec3 direction;
    };

    // the hull edge that turns the box to the smallest score, the unrotated box is the start: nothing when no edge
    // beats it
    std::optional<TurnedBox> smallestTurnedBox (const std::vector<Vec3>& hull) {
	float bestScore = measureBox (hull, { 1.0f, 0.0f, 0.0f }).score;
	std::optional<TurnedBox> chosen;

	for (size_t i = 0; i < hull.size (); i++) {
	    const Vec3& a = hull[i];
	    const Vec3& b = hull[(i + 1) % hull.size ()];
	    const Vec3 edge { b.x - a.x, b.y - a.y, b.z - a.z };
	    const float squared = (edge.x * edge.x + edge.y * edge.y) + edge.z * edge.z;

	    if (squared > 1.1754944e-38f) {
		const float inverse = 1.0f / std::sqrt (squared);
		const Vec3 direction { edge.x * inverse, edge.y * inverse, edge.z * inverse };
		const Box box = measureBox (hull, direction);

		if (bestScore > box.score) {
		    bestScore = box.score;
		    chosen = TurnedBox { box, direction };
		}
	    }
	}

	return chosen;
    }

    Capsule capsuleOf (const TurnedBox& turned) {
	const Box& chosen = turned.box;
	const Vec3 size { chosen.high.x - chosen.low.x, chosen.high.y - chosen.low.y, chosen.high.z - chosen.low.z };
	const float depth = size.x > size.y ? size.y : size.x;
	const glm::vec3 centre (chosen.low.x + size.x * 0.5f, chosen.low.y + size.y * 0.5f, chosen.low.z + 0.0f);
	const float angle = Ucrt::atan2f (turned.direction.y, turned.direction.x);
	const float cosine = Ucrt::cosf (angle);
	const float sine = Ucrt::sinf (angle);
	glm::mat4 turn (1.0f);

	turn[0] = { cosine, sine, 0.0f, 0.0f };
	turn[1] = { -sine, cosine, 0.0f, 0.0f };
	// as glm::rotate does it, not always 1
	turn[2].z = cosine + (1.0f - cosine);

	const glm::mat4 matrix = turn * glm::translate (glm::mat4 (1.0f), centre);
	Capsule capsule = defaultCapsule ();

	capsule[0] = size.x * 0.5f;
	capsule[1] = size.y * 0.5f;
	capsule[2] = depth * 0.5f;

	for (int c = 0; c < 4; c++) {
	    for (int r = 0; r < 4; r++) {
		capsule[3 + c * 4 + r] = matrix[c][r];
	    }
	}

	return capsule;
    }

    // what the real compiler fits to the vertices a bone carries (taken into the bone's space): the vertices with a
    // weight above 0.3 on it plus the vertices it weighs most, as integer x / y points, their convex hull, then the
    // rotation of the hull that gives the smallest half squared diagonal of the bounding box (the unrotated box is the
    // start: when no hull edge beats it the 0.5 box stays)
    std::vector<Capsule> fitCapsules (
	const std::vector<Vertex>& vertices, const std::vector<uint16_t>& faceVertices, const std::vector<Bone>& bones
    ) {
	const auto carried = carriedVertices (vertices, faceVertices, bones.size ());
	std::vector<Capsule> capsules (bones.size (), defaultCapsule ());

	for (size_t bone = 0; bone < bones.size (); bone++) {
	    const auto hull = boneHull (carried[bone], bones[bone]);

	    if (!hull.has_value ()) {
		continue;
	    }

	    if (const auto turned = smallestTurnedBox (*hull); turned.has_value ()) {
		capsules[bone] = capsuleOf (*turned);
	    }
	}

	return capsules;
    }

    std::vector<bool> ikJoints (const std::vector<Bone>& bones, const Rig& rig) {
	std::vector<bool> joint (bones.size ());

	for (const auto& set : rig.sets) {
	    for (const auto& sub : set.subbases) {
		for (const auto& chain : sub.chains) {
		    for (const uint32_t index : chain.joints) {
			joint[index] = true;
		    }
		}
	    }
	}

	return joint;
    }

    struct BoneOrder {
	std::vector<size_t> hit;
	std::vector<int> draw;
    };

    BoneOrder boneOrder (const std::vector<Bone>& bones) {
	std::vector<size_t> order (bones.size ());

	std::iota (order.begin (), order.end (), 0);
	std::stable_sort (order.begin (), order.end (), [&bones] (size_t a, size_t b) {
	    return bones[a].priority < bones[b].priority;
	});

	std::vector<int> draw (bones.size ());

	for (size_t rank = 0; rank < order.size (); rank++) {
	    int offset = 0;

	    for (int at = static_cast<int> (order[rank]), hops = 0; at >= 0 && hops < 1000;
		 at = bones[at].parent, hops++) {
		offset += bones[at].priorityOffset;
	    }

	    draw[order[rank]] = static_cast<int> (rank) * 100 + offset;
	}

	return { std::move (order), std::move (draw) };
    }

    void writeBoneRecords (
	std::vector<uint8_t>& out, const std::vector<Bone>& bones, const std::vector<bool>& skinned,
	const std::vector<bool>& joint
    ) {
	const std::vector<glm::mat4> worlds = skinWorldsOf (bones);

	for (size_t i = 0; i < bones.size (); i++) {
	    const Bone& bone = bones[i];

	    putText (out, bone.name);
	    // bit 0: some vertex has a weight on this bone, bit 1: the bone is a joint of an ik chain
	    put<uint32_t> (out, (skinned[i] ? 1u : 0u) | (joint[i] ? 2u : 0u));
	    put<int32_t> (out, bone.parent);
	    put<uint32_t> (out, 64);

	    // local = inverse (parent world) * world, written row by row for row vectors (glm keeps columns); the
	    // bone's matrix in the reference pose follows it, that of a bone at rest too (a minus zero can become a
	    // zero)
	    const glm::mat4 local = multiplyMatrices (localOf (bones, i), bone.pose.value_or (glm::mat4 (1.0f)));

	    for (int r = 0; r < 4; r++) {
		for (int c = 0; c < 4; c++) {
		    put<float> (out, local[r][c]);
		}
	    }

	    if (bone.constraints) {
		std::vector<size_t> children;

		for (size_t k = 0; k < bones.size (); k++) {
		    if (bones[k].parent == static_cast<int> (i)) {
			children.push_back (k);
		    }
		}

		// the farthest child (the last of equals) gives the direction, in the frame of this bone through the
		// compiler's own world matrices and inverse
		float longest = 0.0f;
		Vec3 offset;
		const glm::mat4 toBone = compilerInverse (worlds[i]);

		for (const size_t child : children) {
		    const float dx = worlds[child][3][0] - worlds[i][3][0];
		    const float dy = worlds[child][3][1] - worlds[i][3][1];
		    const float dz = worlds[child][3][2] - worlds[i][3][2];
		    const float distance = std::sqrt ((dy * dy + dx * dx) + dz * dz);

		    if (distance < longest) {
			continue;
		    }

		    longest = distance;

		    const glm::vec4 local = transformPoint (toBone, glm::vec4 (dx, dy, dz, 0.0f));

		    offset = { local.x, local.y, local.z };
		}

		putText (
		    out, physicsOf (bones, i, children.size () == 1 ? &offset : nullptr, longest, children.size () > 1)
		);
	    } else {
		out.push_back (0);
	    }
	}
    }

    // the compiler's closed form Euler matrix (z, y, x) of a controller, rows for row vectors, then the translation
    // row; the matrix goes through a product with the translation, which turns a minus zero into zero
    glm::mat4 controllerMatrix (const Controller& controller) {
	glm::mat4 matrix = PuppetMath::eulerMatrix (
	    { controller.angles.x, controller.angles.y, controller.angles.z },
	    { controller.rest.x, controller.rest.y, controller.rest.z }
	);

	for (int column = 0; column < 4; column++) {
	    matrix[column] += 0.0f;
	}

	return matrix;
    }

    void writeControllers (std::vector<uint8_t>& out, const Rig& rig) {
	put<uint16_t> (out, static_cast<uint16_t> (rig.controllers.size ()));

	for (const auto& controller : rig.controllers) {
	    out.push_back (0);
	    put<uint32_t> (out, controller.bone);
	    put<uint32_t> (out, controller.type);

	    const glm::mat4 matrix = controllerMatrix (controller);

	    for (int i = 0; i < 16; i++) {
		put<float> (out, glm::value_ptr (matrix)[i]);
	    }
	}
    }

    void writeCapsuleSections (
	std::vector<uint8_t>& out, const std::vector<Bone>& bones, const std::vector<Capsule>& capsules,
	const BoneOrder& order, bool automatic
    ) {
	if (automatic) {
	    out.push_back (0);
	    out.push_back (0);
	    out.push_back (0);
	} else {
	    out.push_back (1);

	    for (size_t i = 0; i < bones.size (); i++) {
		for (const float value : capsules[i]) {
		    put<float> (out, value);
		}
	    }

	    out.push_back (1);

	    for (const size_t bone : order.hit) {
		put<uint32_t> (out, static_cast<uint32_t> (bone));
	    }

	    out.push_back (1);

	    for (const int value : order.draw) {
		put<int32_t> (out, value);
	    }
	}
    }

    void writeBones (
	std::vector<uint8_t>& out, const std::vector<Bone>& bones, const std::vector<bool>& skinned, const Rig& rig,
	bool sectionFollows, bool automatic, const std::vector<Capsule>& capsules
    ) {
	const std::vector<bool> joint = ikJoints (bones, rig);
	const BoneOrder order = boneOrder (bones);

	putText (out, "MDLS0004");

	const size_t nextAt = out.size ();

	put<uint32_t> (out, 0);
	put<uint32_t> (out, static_cast<uint32_t> (bones.size ()));

	writeBoneRecords (out, bones, skinned, joint);
	writeControllers (out, rig);

	out.push_back (0);
	writeBlendRules (out, bones);
	writeIkSections (out, bones, rig);

	writeCapsuleSections (out, bones, capsules, order, automatic);

	if (!sectionFollows) {
	    out.push_back (0);
	}

	const auto next = static_cast<uint32_t> (sectionFollows ? out.size () : out.size () - 1);

	std::memcpy (out.data () + nextAt, &next, sizeof (next));
    }

    struct Clip {
	int id = 0;
	std::string name;
	std::string mode;
	float fps = 30.0f;
	int length = 1;
	bool loop = false;
	float smoothing = 0.0f;
	float stiffness = 1.0f;
	std::vector<std::array<std::array<std::vector<Key>, 3>, 3>> channels;
	std::vector<bool> animated;
	std::vector<bool> disabled;
	std::vector<std::vector<Key>> alpha;
	std::vector<std::vector<Key>> offset;
	std::vector<std::pair<float, std::string>> events;
	std::map<size_t, std::vector<Key>> channelKeys;
	// per controller and per blend rule record: what the animation's own `controllers` and `blendrules` lists key
	struct ControllerTrack {
	    bool listed = false;
	    bool disabled = false;
	    std::array<std::array<std::vector<Key>, 3>, 2> keys;
	};
	struct RuleTrack {
	    bool disabled = false;
	    std::vector<Key> keys;
	};
	std::vector<ControllerTrack> controllers;
	std::vector<RuleTrack> rules;
	std::vector<PuppetAppearances::Selection> selections;
	// blend shape (its place among the written ones) -> its weight per sample
	std::map<uint16_t, std::vector<float>> morphs;
	float morphScale = 1.0f;
    };

    // samples per track: `length + 1`, `length` for a looping clip (WE 2.9 clip flag 4)
    int sampleCount (const Clip& clip) { return clip.loop ? clip.length : clip.length + 1; }

    std::vector<float> bakeChannel (const std::vector<Key>& keys, const Clip& clip) {
	return bake (keys, clip.length, clip.loop, true, { clip.fps, clip.smoothing, clip.stiffness });
    }

    // `texturechannels` of the source: a material for the channel mesh and channels `{id, elements}`; the channel's
    // counter is its place in the list of the channels that have a numeric id above 0 and a list of elements
    struct ChannelElement {
	bool flipped = false;
	float posX0 = 0, posY0 = 0, posX1 = 0, posY1 = 0;
	float uvX0 = 0, uvY0 = 0, uvX1 = 0, uvY1 = 0;
    };

    struct Channels {
	std::string material;
	std::map<int, size_t> counterOfId;
	std::vector<std::vector<ChannelElement>> elements;

	[[nodiscard]] size_t count () const { return elements.size (); }
    };

    // the c0, c1 and c2 keys of an entry's object `name`; components it leaves out keep what `out` has
    void readComponents (const json& entry, const char* name, std::array<std::vector<Key>, 3>& out) {
	const auto found = entry.find (name);

	if (found == entry.end () || !found->is_object ()) {
	    return;
	}

	checkKeys (*found, { "c0", "c1", "c2" }, name);

	const char* components[3] = { "c0", "c1", "c2" };

	for (int component = 0; component < 3; component++) {
	    if (const auto key = found->find (components[component]); key != found->end ()) {
		out[static_cast<size_t> (component)] = readKeys (*key);
	    }
	}
    }

    // a bone moves with the first track that has its id, one that names no bone is left out
    void readBoneTracks (const json& list, const std::vector<Bone>& bones, Clip& clip) {
	for (const auto& track : list) {
	    checkKeys (
		track, { "id", "origin", "angles", "scale", "alpha", "priorityoffset", "enabled" },
		"an animation's bone"
	    );
	}

	const char* names[3] = { "origin", "angles", "scale" };

	for (size_t bone = 0; bone < bones.size (); bone++) {
	    const int id = bones[bone].hasId ? bones[bone].id : 0;
	    const auto track = std::ranges::find_if (list, [id] (const json& one) {
		return numberField<int64_t> (one, "id", 0) == id;
	    });

	    if (track == list.end ()) {
		continue;
	    }

	    clip.animated[bone] = true;
	    clip.disabled[bone] = !boolField (*track, "enabled", true);

	    if (track->contains ("alpha")) {
		clip.alpha[bone] = readKeys ((*track)["alpha"]);
	    }

	    if (track->contains ("priorityoffset")) {
		clip.offset[bone] = readKeys ((*track)["priorityoffset"]);
	    }

	    for (int channel = 0; channel < 3; channel++) {
		readComponents (*track, names[channel], clip.channels[bone][channel]);
	    }
	}
    }

    // an animation's `controllers`: {id, type, origin, angles, enabled}, the keys of the first controller of the puppet
    // with that id and type (an entry naming none is left out); the track adds them to the controller's own origin and
    // angles text
    void readControllerTracks (const json& entry, const Rig& rig, Clip& clip) {
	clip.controllers.assign (rig.controllers.size (), {});

	for (const auto& track : entry.value ("controllers", json::array ())) {
	    checkKeys (track, { "id", "type", "origin", "angles", "enabled" }, "an animation's controller");

	    if (!hasNumber (track, "id") || !hasNumber (track, "type")) {
		continue;
	    }

	    const auto id = numberField<int64_t> (track, "id", 0);
	    const double type = track["type"].get<double> ();

	    for (size_t k = 0; k < rig.controllers.size (); k++) {
		if (rig.controllers[k].boneId != id || static_cast<double> (rig.controllers[k].type) != type) {
		    continue;
		}

		Clip::ControllerTrack& out = clip.controllers[k];
		out.listed = true;
		out.disabled = !boolField (track, "enabled", true);
		readComponents (track, "origin", out.keys[0]);
		readComponents (track, "angles", out.keys[1]);

		break;
	    }
	}
    }

    // an animation's `blendrules`: {id, target, animation} keys the weight of the rule from the bone with that id to
    // the target (the last bones with those ids, the first such rule); a rule of a bone whose target controller is off
    // in this clip, or of a bone that is off, is off too
    void readRuleTracks (
	const json& entry, const std::vector<Bone>& bones, const Rig& rig, const std::vector<RuleRecord>& records,
	Clip& clip
    ) {
	clip.rules.assign (records.size (), {});

	for (const auto& track : entry.value ("blendrules", json::array ())) {
	    if (!hasNumber (track, "id") || !hasNumber (track, "target")) {
		continue;
	    }

	    const auto id = numberField<int64_t> (track, "id", 0);
	    const auto target = numberField<int64_t> (track, "target", 0);
	    int64_t bone = -1, aimed = -1;

	    for (size_t k = 0; k < bones.size (); k++) {
		const int64_t boneId = bones[k].hasId ? bones[k].id : 0;

		bone = boneId == id ? static_cast<int64_t> (k) : bone;
		aimed = boneId == target ? static_cast<int64_t> (k) : aimed;
	    }

	    if (bone < 0 || aimed < 0) {
		continue;
	    }

	    for (const RuleRecord& record : records) {
		if (record.bone != bone || record.target != aimed) {
		    continue;
		}

		Clip::RuleTrack& out = clip.rules[record.number];
		bool targeted = false;

		for (size_t k = 0; k < rig.controllers.size (); k++) {
		    if (rig.controllers[k].bone == bone && rig.controllers[k].type == 0) {
			targeted = true;
			out.disabled = out.disabled || clip.controllers[k].disabled;
		    }
		}

		if (!targeted) {
		    out.disabled = clip.disabled[static_cast<size_t> (bone)];
		}

		out.keys = readKeys (listField (track, "animation"));

		break;
	    }
	}
    }

    // the events with a name and a frame, by their time
    void readClipEvents (const json& entry, Clip& clip) {
	for (const auto& event : listField (entry, "events")) {
	    if (hasString (event, "name") && hasNumber (event, "frame")) {
		clip.events.emplace_back (event["frame"].get<float> () * (1.0f / clip.fps), writeCompact (event));
	    }
	}

	std::ranges::stable_sort (clip.events, {}, &std::pair<float, std::string>::first);
    }

    Clip readClip (
	const json& entry, const std::vector<Bone>& bones, const Channels& channels, const Rig& rig,
	const std::vector<RuleRecord>& records
    ) {
	checkKeys (
	    entry,
	    { "id", "name", "mode", "wraploop", "fps", "length", "bones", "smoothing", "stiffness", "events",
	      "texturechannels", "controllers", "blendrules", "appearanceselections", "expressionchannels" },
	    "an animation"
	);

	Clip clip;

	clip.id = entry.value ("id", 0);
	clip.name = entry.value ("name", std::string ());
	clip.mode = entry.value ("mode", std::string ());
	clip.fps = entry.value ("fps", 30.0f);
	clip.length = entry.value ("length", 1);
	clip.loop = clip.mode == "loop" && boolField (entry, "wraploop");
	clip.channels.resize (bones.size ());
	clip.animated.assign (bones.size (), false);
	clip.disabled.assign (bones.size (), false);
	clip.alpha.resize (bones.size ());
	clip.offset.resize (bones.size ());

	if (clip.fps <= 0.0f || clip.length < 1) {
	    refuse ("an animation needs fps above 0 and a length of at least 1 frame");
	}

	if (!PuppetMath::fitsModelFile (clip.length, bones.size ())) {
	    refuse ("an animation is too long for a model file");
	}

	clip.smoothing
	    = entry.contains ("smoothing") && entry["smoothing"].is_number () ? entry["smoothing"].get<float> () : 0.0f;
	clip.stiffness
	    = entry.contains ("stiffness") && entry["stiffness"].is_number () ? entry["stiffness"].get<float> () : 1.0f;

	readBoneTracks (listField (entry, "bones"), bones, clip);

	// `texturechannels: [{id, animation: [keys]}]`: the keys of the channel with that id (an id that names no
	// channel is left out, like the compiler does)
	for (const auto& track : entry.value ("texturechannels", json::array ())) {
	    if (!hasInteger (track, "id")) {
		continue;
	    }

	    const auto counter = channels.counterOfId.find (track["id"].get<int> ());

	    if (counter != channels.counterOfId.end () && track.contains ("animation")
		&& track["animation"].is_array ()) {
		clip.channelKeys[counter->second] = readKeys (track["animation"]);
	    }
	}

	readControllerTracks (entry, rig, clip);
	readRuleTracks (entry, bones, rig, records, clip);
	readClipEvents (entry, clip);

	return clip;
    }

    std::vector<Clip>
    readClips (const json& list, const std::vector<Bone>& bones, const Channels& channels, const Rig& rig) {
	if (!list.is_array ()) {
	    refuse ("animations has to be a list");
	}

	const std::vector<RuleRecord> records = blendRecords (bones);
	std::vector<Clip> clips;

	for (const auto& entry : list) {
	    clips.push_back (readClip (entry, bones, channels, rig, records));
	}

	return clips;
    }

    using TrackSamples = std::array<std::array<std::vector<float>, 3>, 3>;

    // the head of a bone's track, and the values of the channels that have keys
    TrackSamples beginBoneTrack (std::vector<uint8_t>& out, const Clip& clip, size_t bone) {
	TrackSamples samples;

	for (int channel = 0; channel < 3; channel++) {
	    for (int component = 0; component < 3; component++) {
		const auto& keys = clip.channels[bone][channel][component];

		if (!keys.empty ()) {
		    samples[channel][component] = bakeChannel (keys, clip);
		}
	    }
	}

	put<uint32_t> (out, clip.disabled[bone] ? 1 : 0);
	put<uint32_t> (out, static_cast<uint32_t> (sampleCount (clip) * 36));

	return samples;
    }

    // a clip that leaves a bone out holds it at local * pose, one that animates it adds the pose's translation and
    // angles to the components it has no keys for. A bone at rest has a pose too, one that moves nothing
    void writeBoneTrack (std::vector<uint8_t>& out, const std::vector<Bone>& bones, size_t bone, const Clip& clip) {
	const glm::mat4 local = localOf (bones, bone);
	const std::array<float, 3> localAngles = PuppetMath::eulerOf (local);
	const glm::mat4 pose = bones[bone].pose.value_or (glm::mat4 (1.0f));
	const glm::mat4 posedLocal = multiplyMatrices (local, pose);
	const std::array<float, 3> posedAngles = PuppetMath::eulerOf (posedLocal);
	const std::array<float, 3> poseAngles = PuppetMath::eulerOf (pose);
	const float base[2][3]
	    = { { local[3].x, local[3].y, local[3].z }, { localAngles[0], localAngles[1], localAngles[2] } };
	const float shift[2][3]
	    = { { pose[3].x, pose[3].y, pose[3].z }, { poseAngles[0], poseAngles[1], poseAngles[2] } };
	const float held[2][3] = { { posedLocal[3].x, posedLocal[3].y, posedLocal[3].z },
				   { posedAngles[0], posedAngles[1], posedAngles[2] } };
	const auto samples = beginBoneTrack (out, clip, bone);

	for (int frame = 0; frame < sampleCount (clip); frame++) {
	    for (int channel = 0; channel < 3; channel++) {
		for (int component = 0; component < 3; component++) {
		    const auto& values = samples[channel][component];
		    float value = 1.0f;

		    if (channel == 2) {
			value = values.empty () ? 1.0f : values[frame];
		    } else if (!clip.animated[bone]) {
			value = held[channel][component];
		    } else {
			value
			    = base[channel][component] + (values.empty () ? shift[channel][component] : values[frame]);
		    }

		    put<float> (out, value);
		}
	    }
	}
    }

    void writeBoneTracks (std::vector<uint8_t>& out, const std::vector<Bone>& bones, const Clip& clip) {
	for (size_t bone = 0; bone < bones.size (); bone++) {
	    writeBoneTrack (out, bones, bone, clip);
	}
    }

    // the opacity (or depth offset) of every bone in a clip, times (plus) the one of its parent. Opacities from 0.99 on
    // count as 1 and offsets below 1 as 0; nothing when no bone has any left, the file goes without the tracks then
    std::vector<std::vector<float>> inheritedSamples (const std::vector<Bone>& bones, const Clip& clip, bool opacity) {
	const auto& keys = opacity ? clip.alpha : clip.offset;
	std::vector<std::vector<float>> samples (bones.size ());
	bool any = false;

	for (size_t bone = 0; bone < bones.size (); bone++) {
	    if (keys[bone].empty ()) {
		samples[bone].assign (static_cast<size_t> (sampleCount (clip)), opacity ? bones[bone].poseAlpha : 0.0f);
	    } else {
		samples[bone] = bake (keys[bone], clip.length, clip.loop, false);
	    }

	    for (float& value : samples[bone]) {
		if (opacity) {
		    value = std::clamp (value, 0.0f, 1.0f);
		    value = value >= 0.99f ? 1.0f : value;
		    any = any || value < 1.0f;
		} else {
		    value = std::abs (value) < 1.0f ? 0.0f : value;
		    any = any || value != 0.0f;
		}
	    }
	}

	if (!any) {
	    return {};
	}

	for (size_t bone = 0; bone < bones.size (); bone++) {
	    if (bones[bone].parent < 0) {
		continue;
	    }

	    const auto& above = samples[static_cast<size_t> (bones[bone].parent)];

	    for (size_t i = 0; i < samples[bone].size (); i++) {
		samples[bone][i] = opacity ? above[i] * samples[bone][i] : above[i] + samples[bone][i];
	    }
	}

	return samples;
    }

    // once a clip fades a bone, the others have opacity tracks as well
    bool anyFades (const std::vector<Bone>& bones, const std::vector<Clip>& clips) {
	return std::ranges::any_of (clips, [&bones] (const Clip& clip) {
	    return !inheritedSamples (bones, clip, true).empty ();
	});
    }

    void writeInheritedTracks (
	std::vector<uint8_t>& out, const std::vector<Bone>& bones, const Clip& clip, bool opacity, bool always
    ) {
	auto samples = inheritedSamples (bones, clip, opacity);

	if (samples.empty () && always) {
	    samples.assign (bones.size (), std::vector (static_cast<size_t> (sampleCount (clip)), 1.0f));
	}

	out.push_back (samples.empty () ? 0 : 1);

	for (const auto& values : samples) {
	    put<uint32_t> (out, 0);
	    put<uint32_t> (out, static_cast<uint32_t> (values.size () * 4));

	    for (const float value : values) {
		put<float> (out, value);
	    }
	}
    }

    // one track per controller after the bone tracks (the engine reads as many as MDLS has controllers): a controller
    // the animation lists gets its origin and angles text plus the keys, the others stay where their matrix puts them
    // (the angles read back from that matrix); the scale is 1
    void writeControllerTracks (std::vector<uint8_t>& out, const Rig& rig, const Clip& clip) {
	for (size_t k = 0; k < rig.controllers.size (); k++) {
	    const Controller& controller = rig.controllers[k];
	    const Clip::ControllerTrack& track = clip.controllers[k];
	    const bool listed = track.listed;
	    std::array<std::array<std::vector<float>, 3>, 2> samples;

	    if (listed) {
		for (size_t channel = 0; channel < 2; channel++) {
		    for (size_t component = 0; component < 3; component++) {
			samples[channel][component] = bakeChannel (track.keys[channel][component], clip);
		    }
		}
	    }

	    const float base[2][3] = {
		{ controller.origin.x, controller.origin.y, controller.origin.z },
		{ controller.angles.x, controller.angles.y, controller.angles.z },
	    };
	    const std::array<float, 3> angles = PuppetMath::eulerOf (controllerMatrix (controller));
	    const float rest[2][3] = {
		{ controller.rest.x, controller.rest.y, controller.rest.z },
		{ angles[0], angles[1], angles[2] },
	    };

	    put<uint32_t> (out, listed && track.disabled ? 1 : 0);
	    put<uint32_t> (out, static_cast<uint32_t> (sampleCount (clip) * 36));

	    for (int frame = 0; frame < sampleCount (clip); frame++) {
		for (size_t channel = 0; channel < 2; channel++) {
		    for (size_t component = 0; component < 3; component++) {
			put<float> (
			    out,
			    listed ? base[channel][component] + samples[channel][component][frame]
				   : rest[channel][component]
			);
		    }
		}

		for (int axis = 0; axis < 3; axis++) {
		    put<float> (out, 1.0f);
		}
	    }
	}
    }

    // one weight track per blend rule record: the animation's keys, zero without any
    void writeRuleTracks (std::vector<uint8_t>& out, const Clip& clip) {
	for (const Clip::RuleTrack& track : clip.rules) {
	    const std::vector<float> samples = bake (track.keys, clip.length, clip.loop, false);

	    put<uint32_t> (out, track.disabled ? 1 : 0);
	    put<uint32_t> (out, static_cast<uint32_t> (samples.size () * 4));

	    for (const float value : samples) {
		put<float> (out, value);
	    }
	}
    }

    // version 7: a clip's typed blocks, here only type 3, the drawing each appearance group shows per sample
    void writeSelections (std::vector<uint8_t>& out, const std::vector<PuppetAppearances::Selection>& selections) {
	put<uint32_t> (out, selections.empty () ? 0u : 1u);

	if (selections.empty ()) {
	    return;
	}

	size_t bytes = sizeof (uint32_t);

	for (const auto& selection : selections) {
	    bytes += sizeof (uint32_t) + selection.options.size () * sizeof (uint16_t);
	}

	put<uint32_t> (out, 3);
	put<uint32_t> (out, 1);
	put<uint32_t> (out, static_cast<uint32_t> (bytes));
	put<uint32_t> (out, static_cast<uint32_t> (selections.size ()));

	for (const auto& selection : selections) {
	    put<uint32_t> (out, selection.group);

	    for (const uint16_t option : selection.options) {
		put<uint16_t> (out, option);
	    }
	}
    }

    // a flag byte, then for every mesh its blend shape tracks
    void writeMorphTracks (std::vector<uint8_t>& out, const Clip& clip, bool channelMesh) {
	out.push_back (clip.morphs.empty () ? 0 : 1);

	if (clip.morphs.empty ()) {
	    return;
	}

	put<uint32_t> (out, 1);
	put<float> (out, clip.morphScale);
	put<uint16_t> (out, static_cast<uint16_t> (clip.morphs.size ()));

	for (const auto& [shape, samples] : clip.morphs) {
	    put<uint16_t> (out, shape);
	    put<uint32_t> (out, static_cast<uint32_t> (samples.size () * 4));

	    for (const float value : samples) {
		put<float> (out, value);
	    }
	}

	if (channelMesh) {
	    put<uint32_t> (out, 0);
	}
    }

    // MDLA0007: clips of baked per frame tracks (origin, angles, scale per bone and frame, `sampleCount` frames); a
    // keyed component adds to the rest value for origin and angles and stands for the scale
    void writeAnimations (
	std::vector<uint8_t>& out, const std::vector<Bone>& bones, const Rig& rig, const std::vector<Clip>& clips,
	bool sectionFollows, size_t channelCount = 0
    ) {
	putText (out, "MDLA0007");

	const size_t nextAt = out.size ();

	put<uint32_t> (out, 0);
	put<uint32_t> (out, static_cast<uint32_t> (clips.size ()));

	const bool fades = anyFades (bones, clips);

	for (const auto& clip : clips) {
	    put<uint32_t> (out, static_cast<uint32_t> (clip.id));
	    put<uint32_t> (out, 0);
	    putText (out, clip.name);
	    putText (out, clip.mode);
	    put<float> (out, clip.fps);
	    put<uint32_t> (out, static_cast<uint32_t> (clip.length));
	    // 4: a looping clip, `length` samples instead of `length + 1`
	    put<uint32_t> (out, clip.loop ? 4u : 0u);
	    put<uint32_t> (out, static_cast<uint32_t> (bones.size ()));

	    writeBoneTracks (out, bones, clip);
	    writeControllerTracks (out, rig, clip);
	    writeRuleTracks (out, clip);

	    put<uint32_t> (out, static_cast<uint32_t> (channelCount));

	    for (size_t channel = 0; channel < channelCount; channel++) {
		const auto keys = clip.channelKeys.find (channel);
		const std::vector<float> samples = bake (
		    keys != clip.channelKeys.end () ? keys->second : std::vector<Key> {}, clip.length, clip.loop, false
		);

		put<uint32_t> (out, 0);
		put<uint32_t> (out, static_cast<uint32_t> (samples.size () * 4));

		for (const float value : samples) {
		    put<float> (out, value);
		}
	    }

	    writeInheritedTracks (out, bones, clip, true, fades);

	    writeMorphTracks (out, clip, channelCount > 0);

	    for (int i = 0; i < 24; i++) {
		out.push_back (0);
	    }

	    writeInheritedTracks (out, bones, clip, false, false);

	    put<uint32_t> (out, static_cast<uint32_t> (clip.events.size ()));

	    for (const auto& [time, text] : clip.events) {
		put<float> (out, time);
		putText (out, text);
	    }

	    writeSelections (out, clip.selections);
	}

	// version 7: state machines, blend parameters and blend animations, none here
	for (int list = 0; list < 3; list++) {
	    put<uint32_t> (out, 0);
	}

	if (!sectionFollows) {
	    out.push_back (0);
	}

	const auto next = static_cast<uint32_t> (sectionFollows ? out.size () : out.size () - 1);

	std::memcpy (out.data () + nextAt, &next, sizeof (next));
    }

    // MDLE0002, the last section of a puppet with a reference pose: the bind pose, the local matrix of every bone
    // without its pose (what the engine reads as `layerImageBindLocal`)
    void writeBindPose (std::vector<uint8_t>& out, const std::vector<Bone>& bones) {
	putText (out, "MDLE0002");

	const size_t nextAt = out.size ();

	put<uint32_t> (out, 0);
	put<uint32_t> (out, static_cast<uint32_t> (bones.size () * 64));

	for (size_t i = 0; i < bones.size (); i++) {
	    const glm::mat4 local = localOf (bones, i);

	    for (int r = 0; r < 4; r++) {
		for (int c = 0; c < 4; c++) {
		    put<float> (out, local[r][c]);
		}
	    }
	}

	out.push_back (0);

	const auto next = static_cast<uint32_t> (out.size () - 1);

	std::memcpy (out.data () + nextAt, &next, sizeof (next));
    }

    struct Shape {
	uint64_t id = 0;
	std::string name;
	std::vector<std::tuple<size_t, Vec3, float>> vertices;
	// `settings`: the shape fades with the distance to a bone (1) or to its axis (2)
	uint32_t bone = 0;
	uint32_t mode = 0;
	float start = -1.0f;
	float end = 0.0f;
    };

    // the longest offset, at least 1: what the written offsets are divided by
    float morphScaleOf (const std::vector<Shape>& shapes) {
	float scale = 1.0f;

	for (const auto& shape : shapes) {
	    for (const auto& vertex : shape.vertices) {
		scale = std::max (scale, length (std::get<1> (vertex)));
	    }
	}

	return scale;
    }

    // `expressions`: which shapes a value of the expression shows. The compiler only looks at x
    struct Expression {
	uint64_t id = 0;
	std::map<std::pair<int, int>, std::map<uint64_t, float>> cells;
    };

    std::vector<Expression> readExpressions (const json& list) {
	std::vector<Expression> expressions;

	if (!list.is_array ()) {
	    return expressions;
	}

	for (const auto& entry : list) {
	    if (!entry.is_object () || !hasInteger (entry, "id") || !member (entry, "blendshapematrix").is_array ()) {
		continue;
	    }

	    Expression expression;

	    expression.id = entry["id"].get<uint64_t> ();

	    for (const auto& cell : member (entry, "blendshapematrix")) {
		const std::pair place { numberField<int16_t> (cell, "x", 0), numberField<int16_t> (cell, "y", 0) };
		const json& shown = member (cell, "blendshapes");

		if (!shown.is_object ()) {
		    continue;
		}

		for (const auto& [shape, weight] : shown.items ()) {
		    if (weight.is_number () && weight.get<float> () > 0.001f) {
			expression.cells[place][std::strtoull (shape.c_str (), nullptr, 10)]
			    = std::min (weight.get<float> (), 1.0f);
		    }
		}
	    }

	    if (!expression.cells.empty ()) {
		expressions.push_back (std::move (expression));
	    }
	}

	return expressions;
    }

    bool usedBy (const std::vector<Expression>& expressions, uint64_t shape) {
	return std::ranges::any_of (expressions, [shape] (const Expression& expression) {
	    return std::ranges::any_of (expression.cells, [shape] (const auto& cell) {
		return cell.second.contains (shape);
	    });
	});
    }

    // how much a sample shows the column `x`: one between two columns shows both
    float columnWeight (float value, int x) {
	const float part = std::fmod (value, 1.0f);

	if (x == static_cast<int> (std::floor (value))) {
	    return 1.0f - part;
	}

	return x == static_cast<int> (std::ceil (value)) ? part : 0.0f;
    }

    void bakeExpression (const Expression& expression, const json& keys, const std::vector<Shape>& shapes, Clip& clip) {
	const std::vector<float> values
	    = bake (keys.is_array () ? readKeys (keys) : std::vector<Key> {}, clip.length, clip.loop, false);

	for (const auto& [place, shown] : expression.cells) {
	    for (const auto& [id, weight] : shown) {
		const auto found = std::ranges::find (shapes, id, &Shape::id);

		if (found == shapes.end ()) {
		    continue;
		}

		auto& samples = clip.morphs[static_cast<uint16_t> (found - shapes.begin ())];
		const bool first = samples.empty ();

		samples.resize (values.size ());

		for (size_t i = 0; i < values.size (); i++) {
		    const float shows = columnWeight (values[i], place.first) * weight;

		    samples[i] = first ? shows : std::max (samples[i], shows);
		}
	    }
	}
    }

    // `expressionchannels` of an animation: the value of each expression over time, written as weights of its shapes
    void bakeExpressions (
	const json& channels, const std::vector<Expression>& expressions, const std::vector<Shape>& shapes, Clip& clip
    ) {
	if (!channels.is_array ()) {
	    return;
	}

	for (const auto& channel : channels) {
	    const auto expression = std::ranges::find_if (expressions, [&channel] (const Expression& one) {
		return hasInteger (channel, "id") && one.id == channel["id"].get<uint64_t> ();
	    });

	    if (expression != expressions.end ()) {
		bakeExpression (*expression, member (channel, "animation"), shapes, clip);
	    }
	}

	clip.morphScale = morphScaleOf (shapes);
	std::erase_if (clip.morphs, [] (const auto& track) {
	    return std::ranges::none_of (track.second, [] (float value) { return value > 0.001f; });
	});
    }

    void readShapeSettings (const json& settings, const std::vector<Bone>& bones, Shape& shape) {
	if (!settings.is_object () || !member (settings, "modifierbone").is_string ()) {
	    return;
	}

	const int64_t id = std::strtoll (settings["modifierbone"].get<std::string> ().c_str (), nullptr, 10);

	for (size_t k = 0; k < bones.size (); k++) {
	    if (bones[k].hasId && bones[k].id == id) {
		shape.bone = static_cast<uint32_t> (k);
		shape.mode = member (settings, "modifiermode") == "axis" ? 2 : 1;
	    }
	}

	if (shape.mode != 0) {
	    shape.start = numberField<float> (settings, "modifierstartdistance", shape.start);
	    shape.end = numberField<float> (settings, "modifierenddistance", shape.end);
	}
    }

    // what a blend shape does to one vertex; an entry without `id`, `offset` or `alpha` counts for nothing
    std::optional<std::tuple<size_t, Vec3, float>>
    readShapeVertex (const json& vertex, const std::map<int, uint16_t>& slot) {
	checkKeys (vertex, { "id", "offset", "alpha" }, "a blend shape vertex");

	if (!hasInteger (vertex, "id") || !hasString (vertex, "offset") || !hasNumber (vertex, "alpha")) {
	    return std::nullopt;
	}

	const auto found = slot.find (vertex["id"].get<int> ());

	if (found == slot.end ()) {
	    refuse ("a blend shape names a vertex id that does not exist");
	}

	return std::tuple { size_t { found->second }, vec3 (vertex, "offset"), vertex["alpha"].get<float> () };
    }

    // Blend shapes: the ones with `scriptaccess` or used by an expression say which vertices move, every shape that
    // has one of those is written with what it does to them
    std::vector<Shape> readShapes (
	const json& list, const std::map<int, uint16_t>& slot, const std::vector<Expression>& expressions,
	const std::vector<Bone>& bones
    ) {
	if (!list.is_array ()) {
	    refuse ("blendshapes has to be a list");
	}

	std::vector<Shape> shapes;
	std::set<size_t> moved;

	for (const auto& entry : list) {
	    checkKeys (entry, { "id", "name", "scriptaccess", "vertices", "settings", "alpha" }, "a blend shape");

	    Shape shape;

	    shape.id = entry.value ("id", 0ull);
	    shape.name = entry.value ("name", std::string ());
	    readShapeSettings (member (entry, "settings"), bones, shape);

	    for (const auto& vertex : entry.value ("vertices", json::array ())) {
		if (const auto read = readShapeVertex (vertex, slot)) {
		    shape.vertices.push_back (*read);
		}
	    }

	    const bool used = boolField (entry, "scriptaccess") || usedBy (expressions, shape.id);

	    for (const auto& [vertex, offset, alpha] : shape.vertices) {
		if (used && (length (offset) > 0.001f || alpha < 0.99f)) {
		    moved.insert (vertex);
		}
	    }

	    shapes.push_back (std::move (shape));
	}

	for (Shape& shape : shapes) {
	    std::erase_if (shape.vertices, [&moved] (const auto& vertex) {
		return !moved.contains (std::get<0> (vertex));
	    });
	}

	std::erase_if (shapes, [] (const Shape& shape) { return shape.vertices.empty (); });

	return shapes;
    }

    bool fadesWithBones (const std::vector<Shape>& shapes) {
	return std::ranges::any_of (shapes, [] (const Shape& shape) { return shape.mode != 0; });
    }

    // MDMP0001: u16 shapes, f32 scale (the longest offset), u32 slots, per shape u64 id, name, the int16 offsets of
    // every slot (offset / scale * 32767, zero for other shapes' slots) and the uint16 alphas (alpha * 32767, 32767
    // elsewhere)
    void writeMorphs (
	std::vector<uint8_t>& out, const std::vector<Shape>& shapes, const std::vector<uint32_t>& morphSlot,
	size_t slots, bool channelMesh, bool sectionFollows
    ) {
	putText (out, "MDMP0001");

	const size_t nextAt = out.size ();

	put<uint32_t> (out, 0);
	put<uint16_t> (out, static_cast<uint16_t> (shapes.size ()));

	const bool faded = fadesWithBones (shapes);
	const float scale = morphScaleOf (shapes);

	put<float> (out, scale);
	put<uint32_t> (out, static_cast<uint32_t> (slots));

	for (const auto& shape : shapes) {
	    std::vector<Vec3> offsets (slots);
	    std::vector<uint16_t> alphas (slots, 32767);

	    for (const auto& [vertex, offset, alpha] : shape.vertices) {
		offsets[morphSlot[vertex] - 1] = offset;
		alphas[morphSlot[vertex] - 1] = static_cast<uint16_t> (alpha * 32767.0f);
	    }

	    put<uint64_t> (out, shape.id);
	    putText (out, shape.name);
	    put<uint32_t> (out, static_cast<uint32_t> (slots * 6));

	    for (const auto& offset : offsets) {
		put<int16_t> (out, static_cast<int16_t> (offset.x / scale * 32767.0f));
		put<int16_t> (out, static_cast<int16_t> (offset.y / scale * 32767.0f));
		put<int16_t> (out, static_cast<int16_t> (offset.z / scale * 32767.0f));
	    }

	    put<uint32_t> (out, static_cast<uint32_t> (slots * 2));

	    for (const uint16_t alpha : alphas) {
		put<uint16_t> (out, alpha);
	    }

	    if (faded) {
		put<uint32_t> (out, shape.bone);
		put<uint32_t> (out, shape.mode);
		put<float> (out, shape.start);
		put<float> (out, shape.end);
	    }
	}

	// the channel mesh has a list of its own
	if (channelMesh) {
	    put<uint16_t> (out, 0);
	}

	if (!sectionFollows) {
	    out.push_back (0);
	}

	const auto next = static_cast<uint32_t> (sectionFollows ? out.size () : out.size () - 1);

	std::memcpy (out.data () + nextAt, &next, sizeof (next));
    }
}

namespace {
    std::array<float, 3> spaced (const json& value) {
	std::array<float, 3> out { 0, 0, 0 };

	if (!value.is_string ()) {
	    return out;
	}

	const std::string text = value.get<std::string> ();
	const char* at = text.c_str ();

	for (int k = 0; k < 3 && *at != 0; k++) {
	    char* end = nullptr;

	    out[k] = std::strtof (at, &end);
	    at = end;

	    while (*at == ' ') {
		at++;
	    }
	}

	return out;
    }

    using DepthSample = std::array<float, 3>;

    bool extrusionOn (const json& puppet) { return boolField (puppet, "extrusion"); }

    float numberOrDefault (const json& data, const char* key, const float fallback) {
	return data.contains (key) && data[key].is_number () ? data[key].get<float> () : fallback;
    }

    std::vector<DepthSample> depthSamples (const json& depth, const float depthScale) {
	std::vector<DepthSample> samples;

	if (!depth.contains ("values") || !depth["values"].is_array ()) {
	    return samples;
	}

	for (const auto& entry : depth["values"]) {
	    if (entry.is_string ()) {
		const auto parsed = spaced (entry);

		samples.push_back ({ parsed[0], parsed[1], parsed[2] / depthScale });
	    }
	}

	return samples;
    }

    std::optional<float>
    exactDepth (const std::vector<DepthSample>& samples, const float x, const float y, const float topScale) {
	// WE 2.9: a sample exactly at the vertex first, then the first within 0.001
	for (const auto& sample : samples) {
	    if (sample[0] == x && sample[1] == y) {
		return topScale * sample[2];
	    }
	}

	for (const auto& sample : samples) {
	    if (std::fabs (sample[0] - x) < 0.001f && std::fabs (sample[1] - y) < 0.001f) {
		return topScale * sample[2];
	    }
	}

	return std::nullopt;
    }

    // the three nearest samples (WE 2.9 keeps them sorted, a later sample at the same distance stays behind), each with
    // a depth of 0 or more weighted by its distance over their summed distance
    float blendedDepth (const std::vector<DepthSample>& samples, const float x, const float y) {
	float distance[3] = { std::numeric_limits<float>::max (), std::numeric_limits<float>::max (),
			      std::numeric_limits<float>::max () };
	const DepthSample* slot[3] = { nullptr, nullptr, nullptr };

	for (const auto& sample : samples) {
	    const float d2 = (sample[0] - x) * (sample[0] - x) + (sample[1] - y) * (sample[1] - y);
	    int at = 0;

	    while (at < 3 && !(distance[at] > d2)) {
		at++;
	    }

	    if (at == 3) {
		continue;
	    }

	    for (int j = 2; j > at; j--) {
		distance[j] = distance[j - 1];
		slot[j] = slot[j - 1];
	    }

	    distance[at] = d2;
	    slot[at] = &sample;
	}

	float lengths[3] = { 0, 0, 0 };
	float total = 0.0f;

	for (int j = 0; j < 3; j++) {
	    if (slot[j] != nullptr && (*slot[j])[2] >= 0.0f) {
		lengths[j]
		    = std::sqrt (((*slot[j])[0] - x) * ((*slot[j])[0] - x) + ((*slot[j])[1] - y) * ((*slot[j])[1] - y));
		total = j == 2 ? lengths[j] + total : total + lengths[j];
	    }
	}

	float z = 0.0f;

	for (int j = 0; j < 3; j++) {
	    if (slot[j] != nullptr && (*slot[j])[2] >= 0.0f) {
		z = lengths[j] / total * (*slot[j])[2] + z;
	    }
	}

	return z;
    }

    // `extrusion` with `depth.values` ("x y depth" in the mesh's centred space): the vertex depth of the real compiler
    // an exact sample, else the three nearest by its slot rule weighted by distance
    void applyExtrusion (const json& puppet, std::vector<Vertex>& vertices) {
	if (!extrusionOn (puppet)) {
	    return;
	}

	const auto depthFound = puppet.find ("depth");

	if (depthFound == puppet.end () || !depthFound->is_object () || depthFound->empty ()) {
	    return;
	}

	const json& depth = *depthFound;
	const float topScale = numberOrDefault (puppet, "extrusionscale", 0.0f);
	const float depthScale = numberOrDefault (depth, "extrusionscale", 1.0f);
	const auto samples = depthSamples (depth, depthScale);

	for (auto& vertex : vertices) {
	    const float x = vertex.position.x, y = vertex.position.y;
	    const auto exact = exactDepth (samples, x, y, topScale);

	    vertex.position.z = vertex.base.z = exact ? *exact : blendedDepth (samples, x, y);
	}
    }

    float triangleDistance (const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c);

    // which drawing of a mesh group a weight sample was painted on: what it names, else that of the nearest face
    PuppetAppearances::Owner sampleOwner (
	const json& entry, const std::array<float, 3>& position, const PuppetAppearances::Groups& groups,
	const std::vector<Vertex>& vertices, const json& faces
    ) {
	const auto idIn = [&entry] (const char* key) {
	    return hasInteger (entry, key) ? entry[key].get<uint64_t> () : uint64_t { 0 };
	};

	for (size_t place = 0; place < groups.list.size (); place++) {
	    const auto& group = groups.list[place];

	    for (size_t option = 0; group.mesh && group.id == idIn ("group") && option < group.options.size ();
		 option++) {
		if (group.options[option].id == idIn ("appearance")) {
		    return { static_cast<int> (place), static_cast<int> (option) };
		}
	    }
	}

	PuppetAppearances::Owner owner;

	if (!groups.hasMeshGroup ()) {
	    return owner;
	}

	const Vec3 point { position[0], position[1], 0.0f };
	float nearest = std::numeric_limits<float>::max ();

	for (const auto& face : faces) {
	    std::array<Vec3, 3> corners;

	    for (size_t corner = 0; corner < 3; corner++) {
		const Vertex& vertex = vertices[face[corner].get<size_t> ()];

		corners[corner] = vertex.unmoved.value_or (vertex.position);
	    }

	    if (const float away = triangleDistance (point, corners[0], corners[1], corners[2]); nearest > away) {
		nearest = away;
		owner = vertices[face[0].get<size_t> ()].owner;

		if (away == 0.0f) {
		    break;
		}
	    }
	}

	return owner.option < 0 ? PuppetAppearances::Owner {} : owner;
    }

    // `weights` samples {indices, localpos, weights}: every vertex takes the nearest sample's bone ids (mapped to bone
    // positions) and weights as they are
    bool applyWeights (
	const json& puppet, std::vector<Vertex>& vertices, const std::map<int, uint32_t>& positionOfId,
	std::vector<bool>& skinned, const PuppetAppearances::Groups& groups, const json& faces
    ) {
	if (!puppet.contains ("weights") || !puppet["weights"].is_array ()) {
	    return false;
	}

	struct Sample {
	    PuppetAppearances::Owner owner;
	    std::array<float, 3> position;
	    std::array<uint32_t, 4> indices;
	    std::array<float, 4> weights;
	};

	std::vector<Sample> samples;

	for (const auto& entry : puppet["weights"]) {
	    if (!entry.is_object () || !entry.contains ("indices") || !entry.contains ("localpos")
		|| !entry.contains ("weights") || !entry["indices"].is_string () || !entry["localpos"].is_string ()
		|| !entry["weights"].is_string ()) {
		continue;
	    }

	    Sample sample {};
	    const auto ids = numbers (entry["indices"], 4, "indices");
	    const auto weights = numbers (entry["weights"], 4, "weights");

	    sample.position = spaced (entry["localpos"]);

	    for (int k = 0; k < 4; k++) {
		const auto found = positionOfId.find (static_cast<int> (ids[k]));

		sample.indices[k] = found == positionOfId.end () ? 0 : found->second;
		sample.weights[k] = weights[k];
	    }

	    sample.owner = sampleOwner (entry, sample.position, groups, vertices, faces);
	    samples.push_back (sample);
	}

	if (samples.empty ()) {
	    return false;
	}

	// a drawing with its own mesh takes its own samples only
	struct Pool {
	    std::vector<std::array<float, 3>> positions;
	    std::vector<size_t> samples;
	    std::optional<NearestSample> nearest;
	};

	std::map<std::pair<int, int>, Pool> pools;
	const auto poolOf = [] (const PuppetAppearances::Owner& owner) {
	    return owner.option < 0 ? std::pair { -1, -1 } : std::pair { owner.group, owner.option };
	};

	for (size_t i = 0; i < samples.size (); i++) {
	    Pool& pool = pools[poolOf (samples[i].owner)];

	    pool.positions.push_back (samples[i].position);
	    pool.samples.push_back (i);
	}

	for (auto& [owner, pool] : pools) {
	    pool.nearest.emplace (pool.positions);
	}

	for (auto& vertex : vertices) {
	    const auto pool = pools.find (poolOf (vertex.owner));

	    if (pool == pools.end ()) {
		continue;
	    }

	    const Vec3 at = vertex.unmoved.value_or (vertex.position);
	    const Sample& best = samples[pool->second.samples[pool->second.nearest->nearest (at.x, at.y, at.z)]];

	    vertex.indices = best.indices;
	    vertex.weights = best.weights;

	    for (int k = 0; k < 4; k++) {
		if (vertex.weights[k] > 0.0f) {
		    skinned[vertex.indices[k]] = true;
		}
	    }
	}

	return true;
    }

    struct MeshBuild {
	std::vector<Vertex> vertices;
	std::map<int, uint16_t> slot;
	std::map<int, uint32_t> positionOfId;
	std::vector<bool> skinned;
	bool offsetUsed = false;
	// an automatic mesh without weight samples has its own, shorter file (no weights, no face ranges, no capsules)
	bool bare = false;
	json automaticFaces = json::array ();
    };

    struct FaceRange {
	uint32_t bone;
	int32_t priority;
	uint32_t first;
	uint32_t count;
    };

    const json& checkedPuppet (const json& source, bool& automatic) {
	const std::string version = source.is_object () ? source.value ("version", std::string ()) : std::string ();

	if (version != "PUED0003" && version != "PUED0002") {
	    refuse ("the source has to be a PUED0003 file");
	}

	// `editor` (picture size, reference size) is what the editor adds for itself
	checkKeys (
	    source,
	    { "version", "puppet", "skinning", "animations", "materialbasedirectory", "materialdirectory", "editor",
	      "texturechannels", "poses" },
	    "the source"
	);

	const auto puppetFound = source.find ("puppet");

	if (puppetFound == source.end () || !puppetFound->is_object ()) {
	    refuse ("the source has no puppet");
	}

	const json& puppet = *puppetFound;

	// like WE: missing or empty vertices or faces make the mesh automatic, whatever the other list holds
	automatic = listField (puppet, "vertices").empty () || listField (puppet, "faces").empty ();

	checkKeys (
	    puppet,
	    { "texture",
	      "material",
	      "bones",
	      "vertices",
	      "faces",
	      "facepriorities",
	      "blendshapes",
	      "controllers",
	      "iksets",
	      "subdivision",
	      "padding",
	      "holes",
	      "extrusion",
	      "extrusionsmoothing",
	      "extrusionscale",
	      "depth",
	      "weights",
	      "contours",
	      "expressions",
	      "clippingmasks",
	      "referencepose",
	      "vertexislands",
	      "vertexuniqueid",
	      "incompletevertices",
	      "incompletefaces",
	      "spliceedges",
	      "duplicatedvertices",
	      "virtualshadowgeometry",
	      "appearancegroups",
	      "weightislandhints" },
	    "the puppet"
	);

	if (const json& contours = member (puppet, "contours"); !contours.empty ()) {
	    refuse ("'contours' with content in the puppet is not supported yet");
	}

	for (const auto& island : listField (puppet, "vertexislands")) {
	    if (!island.is_object ()) {
		refuse ("a vertex island is an object");
	    }
	}

	if (automatic && (puppet.contains ("blendshapes") || puppet.contains ("facepriorities"))) {
	    refuse ("an automatic mesh has no blend shapes and no face priorities");
	}

	// a puppet the editor locked keeps the settings of its generated mesh next to the vertices; the compiler only
	// reads them for an automatic mesh (checked against the real compiler: locked.json compiles to the same file as
	// the generated one's mesh, and `extrusion` with `depth` on explicit vertices changes nothing, 2026-11-27)

	return puppet;
    }

    // `puppet.referencepose`: {id, alpha, transform} per bone that is not at rest, `transform` the 16 numbers of the
    // matrix as the file stores it (row by row for row vectors). The bone's matrix in the file becomes its local one
    // times the pose, the vertices follow the posed bones, and the file keeps the bind pose in an MDLE section. `alpha`
    // only gets there through the clips. Returns whether an entry named a bone (an unknown id leaves the file as it
    // was)
    bool applyReferencePose (const json& puppet, std::vector<Bone>& bones) {
	if (!puppet.contains ("referencepose") || !puppet["referencepose"].is_array ()
	    || puppet["referencepose"].empty ()) {
	    return false;
	}

	bool found = false;

	for (const auto& entry : puppet["referencepose"]) {
	    if (!hasInteger (entry, "id") || !hasString (entry, "transform")) {
		refuse ("a referencepose entry needs an id and a transform");
	    }

	    std::istringstream numbers (entry["transform"].get<std::string> ());
	    glm::mat4 pose (1.0f);

	    for (int r = 0; r < 4; r++) {
		for (int c = 0; c < 4; c++) {
		    numbers >> pose[r][c];
		}
	    }

	    for (auto& bone : bones) {
		if ((bone.hasId ? bone.id : 0) == entry["id"].get<int> ()) {
		    bone.pose = pose;
		    bone.poseAlpha = hasNumber (entry, "alpha") ? entry["alpha"].get<float> () : 1.0f;
		    found = true;
		}
	    }
	}

	return found;
    }

    glm::mat4 localOf (const std::vector<Bone>& bones, size_t index) {
	const int parent = bones[index].parent;

	return parent >= 0
	    ? multiplyMatrices (compilerInverse (worldOf (bones[static_cast<size_t> (parent)])), worldOf (bones[index]))
	    : worldOf (bones[index]);
    }

    std::vector<glm::mat4> skinWorldsOf (const std::vector<Bone>& bones, bool posed) {
	std::vector<glm::mat4> skinWorlds (bones.size (), glm::mat4 (1.0f));

	for (size_t i = 0; i < bones.size (); i++) {
	    const int parent = bones[i].parent;
	    glm::mat4 local = localOf (bones, i);

	    if (posed && bones[i].pose) {
		local = multiplyMatrices (local, *bones[i].pose);
	    }

	    skinWorlds[i] = parent >= 0 && static_cast<size_t> (parent) < i
		? multiplyMatrices (skinWorlds[static_cast<size_t> (parent)], local)
		: local;
	}

	return skinWorlds;
    }

    // the posed worlds as the compiler builds them for the IK lengths and the controllers: (parent's * local) * pose,
    // the pose multiplied last (the skinning's worlds take local * pose first, which rounds differently)
    std::vector<glm::mat4> placedWorldsOf (const std::vector<Bone>& bones) {
	std::vector<glm::mat4> worlds (bones.size (), glm::mat4 (1.0f));

	for (size_t i = 0; i < bones.size (); i++) {
	    const int parent = bones[i].parent;
	    const glm::mat4 local = localOf (bones, i);
	    glm::mat4 world = parent >= 0 && static_cast<size_t> (parent) < i
		? multiplyMatrices (worlds[static_cast<size_t> (parent)], local)
		: local;

	    if (bones[i].pose) {
		world = multiplyMatrices (world, *bones[i].pose);
	    }

	    worlds[i] = world;
	}

	return worlds;
    }

    // where the picture's bottom left corner lies from the puppet's middle: `editor.textureorigin` keeps the geometry
    // in place when the sheet grew
    std::array<float, 2> sheetMiddle (const json& source, const PuppetPicture& picture) {
	std::array<float, 2> middle { static_cast<float> (picture.width) * 0.5f,
				      static_cast<float> (picture.height) * 0.5f };
	const json& editor = member (source, "editor");

	if (source["puppet"].contains ("appearancegroups") && hasString (editor, "textureorigin")) {
	    std::istringstream in (editor["textureorigin"].get<std::string> ());
	    float x = 0.0f, y = 0.0f;

	    if (in >> x >> y && std::isfinite (x) && std::isfinite (y)) {
		middle = { -x, static_cast<float> (picture.height) - y };
	    }
	}

	return middle;
    }

    void moveToReference (Vertex& vertex, const PuppetAppearances::Groups& groups) {
	if (groups.hasMeshGroup ()) {
	    const auto [x, y] = groups.moveOf (vertex.owner);

	    vertex.position.x += x;
	    vertex.position.y += y;
	    vertex.unmoved = Vec3 { vertex.position.x - x, vertex.position.y - y, vertex.position.z };
	}
    }

    AutoMeshOptions meshOptionsOf (const json& puppet) {
	AutoMeshOptions options;

	options.subdivision = puppet.value ("subdivision", 0);
	options.padding = puppet.value ("padding", 0);
	options.holes = boolField (puppet, "holes", true);

	return options;
    }

    // the automatic mesh: the vertices are the triangles' corners in first seen order, position (x - w / 2, y - h / 2)
    // and uv (x / w, 1 - y / h) in the compiler's flipped plane (checked bit for bit against the real compiler)
    void addAutomaticVertices (
	const json& source, const PuppetPicture* picture, const PuppetAppearances::Groups& groups,
	const PuppetAppearances::Sheet& sheet, MeshBuild& build
    ) {
	const json& puppet = source["puppet"];

	if (picture == nullptr || picture->alpha == nullptr || picture->width <= 0 || picture->height <= 0) {
	    refuse ("an automatic mesh needs the picture");
	}

	const auto triangles = PuppetAppearances::automaticMesh (*picture, meshOptionsOf (puppet), groups, sheet);
	const auto [middleX, middleY] = sheetMiddle (source, *picture);
	std::map<std::tuple<float, float, int, int>, uint16_t> seen;
	const auto w = static_cast<float> (picture->width), h = static_cast<float> (picture->height);

	for (const auto& [points, owner] : triangles) {
	    json face = json::array ();

	    for (int corner = 0; corner < 3; corner++) {
		const float x = points[corner * 2], y = points[corner * 2 + 1];
		const std::tuple key { x, y, owner.group, owner.option };
		auto found = seen.find (key);

		if (found == seen.end ()) {
		    if (build.vertices.size () >= 65535) {
			refuse ("a mesh needs between 1 and 65535 vertices");
		    }

		    Vertex vertex;

		    vertex.position = { x - middleX, y - middleY, 0.0f };
		    vertex.base = { x, y, 0.0f };
		    vertex.u = x / w;
		    vertex.v = 1.0f - y / h;
		    vertex.tangentV = vertex.v;
		    vertex.owner = owner;
		    moveToReference (vertex, groups);
		    found = seen.emplace (key, static_cast<uint16_t> (build.vertices.size ())).first;
		    build.slot[static_cast<int> (build.vertices.size ())] //-V1029
			= static_cast<uint16_t> (build.vertices.size ());
		    build.vertices.push_back (vertex);
		}

		face.push_back (found->second);
	    }

	    build.automaticFaces.push_back (face);
	}

	if (build.automaticFaces.empty ()) {
	    refuse ("the picture has no pixel with an alpha of 8 or more");
	}
    }

    // per bone what WE 2.9 skins a hand made vertex with: the inverse of the bind world, the turn of (that inverse
    // times the posed world) without its move, the bind world and the move from the bind origin to the posed one
    struct SkinRest {
	glm::mat4 inverse;
	glm::mat4 turn;
	glm::mat4 bind;
	glm::mat4 move;
    };

    std::vector<SkinRest> skinRestsOf (const std::vector<glm::mat4>& skinWorlds, const std::vector<glm::mat4>& posed) {
	std::vector<SkinRest> rests;

	for (size_t i = 0; i < skinWorlds.size (); i++) {
	    SkinRest bone { compilerInverse (skinWorlds[i]), {}, skinWorlds[i], glm::mat4 (1.0f) };

	    bone.turn = multiplyMatrices (bone.inverse, posed[i]);
	    bone.turn[3] = glm::vec4 (0.0f, 0.0f, 0.0f, 1.0f);
	    bone.move[3] = glm::vec4 (
		posed[i][3][0] - skinWorlds[i][3][0], posed[i][3][1] - skinWorlds[i][3][1],
		posed[i][3][2] - skinWorlds[i][3][2], 1.0f
	    );
	    rests.push_back (bone);
	}

	return rests;
    }

    struct PoseWeights {
	std::array<uint32_t, 4> indices {};
	std::array<float, 4> weights {};
    };

    // the weights a vertex is posed with (the written ones stay): only the bones of its piece's set, made to add up
    // to 1 ((w1 + w0) + w2 + w3; nothing when that is within the epsilon); a corner left without weight takes the
    // first corner of its face that has some, face after face until a pass changes nothing; one still without takes
    // its piece's bone when that piece went to its nearest bone, else its own weights again
    std::vector<PoseWeights> poseWeights (
	const std::vector<Vertex>& vertices, const std::vector<std::array<uint16_t, 3>>& faces,
	const std::vector<int>& piece, const std::vector<int>& pieceBone,
	const std::vector<std::set<uint32_t>>& pieceSets, const std::vector<bool>& nearestOwned
    ) {
	const float epsilon = std::numeric_limits<float>::epsilon ();
	std::vector<PoseWeights> pose (vertices.size ());
	const auto sumOf = [] (const std::array<float, 4>& w) { return ((w[1] + w[0]) + w[2]) + w[3]; };

	for (size_t v = 0; v < vertices.size (); v++) {
	    auto& [indices, weights] = pose[v];
	    const auto& set = pieceSets[static_cast<size_t> (piece[v])];

	    indices = vertices[v].indices;
	    weights = vertices[v].weights;

	    for (size_t k = 0; k < 4; k++) {
		if (!set.contains (indices[k])) {
		    weights[k] = 0.0f;
		}
	    }

	    if (const float sum = sumOf (weights); sum != 1.0f) {
		for (float& weight : weights) {
		    weight = sum <= epsilon ? 0.0f : weight / sum;
		}
	    }
	}

	for (bool changed = true; changed;) {
	    changed = false;

	    for (const auto& face : faces) {
		int from = -1;
		std::array<uint16_t, 3> empty {};
		size_t count = 0;

		for (const uint16_t corner : face) {
		    if (sumOf (pose[corner].weights) > epsilon) {
			if (from < 0) {
			    from = corner;
			}
		    } else {
			empty[count++] = corner;
		    }
		}

		if (from >= 0 && count > 0) {
		    changed = true;

		    for (size_t k = 0; k < count; k++) {
			pose[empty[k]] = pose[static_cast<size_t> (from)];
		    }
		}
	    }
	}

	for (size_t v = 0; v < vertices.size (); v++) {
	    if (sumOf (pose[v].weights) > epsilon) {
		continue;
	    }

	    const auto p = static_cast<size_t> (piece[v]);

	    if (nearestOwned[p] && pieceBone[p] != -1) {
		const auto bone = static_cast<uint32_t> (pieceBone[p]);

		pose[v] = { { bone, bone, bone, bone }, { 1.0f, 0.0f, 0.0f, 0.0f } };
	    } else {
		pose[v].weights = vertices[v].weights;
	    }
	}

	return pose;
    }

    // a skinned vertex goes through each bone it has weight on: the inverse of the
    // bone's world matrix, the inverse times the world again without its translation, the world matrix, weighted
    // and added; not the identity in float, a bone turned about more than z shows it in the last bits of the
    // position (the tangents see the original one)
    // the written position is the weighted sum of what each bone makes of the vertex
    void writeSkinnedPosition (Vertex& vertex, const std::vector<SkinRest>& skinRests, const PoseWeights& pose) {
	const auto& weights = pose.weights;
	Vec3 total { 0.0f, 0.0f, 0.0f };
	float used = 0.0f;

	for (int k = 0; k < 4; k++) {
	    if (!(weights[k] > 0.0f)) {
		continue;
	    }

	    const SkinRest& bone = skinRests[pose.indices[k]];
	    glm::vec4 point = transformPoint (
		bone.inverse, glm::vec4 (vertex.position.x, vertex.position.y, vertex.position.z, 1.0f)
	    );

	    point = transformPoint (bone.turn, glm::vec4 (point.x, point.y, point.z, 0.0f));
	    point = transformPoint (bone.bind, glm::vec4 (point.x, point.y, point.z, 1.0f));
	    point = transformPoint (bone.move, glm::vec4 (point.x, point.y, point.z, 1.0f));
	    total = { point.x * weights[k] + total.x, point.y * weights[k] + total.y, weights[k] * point.z + total.z };
	    used = used + weights[k];
	}

	if (used > std::numeric_limits<float>::epsilon ()) {
	    vertex.written = total;
	}
    }

    void addPuppetVertices (const json& puppet, const PuppetAppearances::Groups& groups, MeshBuild& build) {
	for (const auto& entry : puppet["vertices"]) {
	    checkKeys (
		entry,
		{ "id", "position", "offset", "uvs", "indices", "weights", "vertexisland", "adjacentvertexids",
		  "duplicatedvertices" },
		"a vertex"
	    );

	    Vertex vertex;
	    const Vec3 position = vec3 (entry, "position");
	    const Vec3 offset = vec3 (entry, "offset");
	    const auto uv = numbers (entry.value ("uvs", json ("0 0")), 2, "uvs");

	    vertex.island = hasInteger (entry, "vertexisland") ? entry["vertexisland"].get<uint64_t> () : 0;
	    vertex.position = { position.x + offset.x, position.y + offset.y, position.z + offset.z };

	    if (const auto owner = groups.owners.find (vertex.island); owner != groups.owners.end ()) {
		vertex.owner = owner->second;
	    }

	    moveToReference (vertex, groups);

	    const auto [x, y] = groups.moveOf (vertex.owner);

	    // taken from the moved vertex, not always the number in the file
	    vertex.base = { (vertex.position.x - offset.x) - x, (vertex.position.y - offset.y) - y,
			    vertex.position.z - offset.z };

	    build.offsetUsed = build.offsetUsed || offset.x != 0.0f || offset.y != 0.0f || offset.z != 0.0f;
	    vertex.u = uv[0];
	    const float flipped = 1.0f - uv[1];

	    vertex.v = 1.0f - flipped;
	    vertex.tangentV = -flipped;

	    if (!entry.contains ("indices") || !entry.contains ("weights")) {
		refuse ("every vertex needs indices and weights");
	    }

	    const auto ids = numbers (entry["indices"], 4, "indices");
	    const auto weights = numbers (entry["weights"], 4, "weights");

	    for (int k = 0; k < 4; k++) {
		const auto found = build.positionOfId.find (static_cast<int> (ids[k]));

		vertex.indices[k] = found == build.positionOfId.end () ? 0 : found->second;
		vertex.named[k] = found != build.positionOfId.end ();
		vertex.weights[k] = weights[k];

		if (weights[k] > 0.0f) {
		    build.skinned[vertex.indices[k]] = true;
		}
	    }

	    build.slot[entry.value ("id", static_cast<int> (build.vertices.size ()))] //-V1029
		= static_cast<uint16_t> (build.vertices.size ());
	    build.vertices.push_back (vertex);
	}
    }

    void readFaces (
	const json& faceList, const json& priorityList, size_t vertexCount, std::vector<std::array<uint16_t, 3>>& faces,
	std::vector<int>& priorities
    ) {
	for (size_t f = 0; f < faceList.size (); f++) {
	    if (!faceList[f].is_array () || faceList[f].size () != 3) {
		refuse ("a face has three vertex ids");
	    }

	    std::array<uint16_t, 3> face {};

	    for (int k = 0; k < 3; k++) {
		// a face names vertices by their position in the list (the editor's locked meshes number the ids from 1
		// and the faces from 0; shuffled ids give the same file from the real compiler)
		const int position = faceList[f][k].get<int> ();

		if (position < 0 || static_cast<size_t> (position) >= vertexCount) {
		    refuse ("a face uses a vertex that does not exist");
		}

		face[k] = static_cast<uint16_t> (position);
	    }

	    faces.push_back (face);
	    priorities.push_back (f < priorityList.size () ? priorityList[f].get<int> () : 0);
	}
    }

    std::vector<int> meshPieces (const std::vector<std::array<uint16_t, 3>>& faces, size_t vertexCount) {
	std::vector<std::vector<size_t>> neighbours (vertexCount);

	for (const auto& face : faces) {
	    for (int k = 0; k < 3; k++) {
		neighbours[face[k]].push_back (face[(k + 1) % 3]);
		neighbours[face[(k + 1) % 3]].push_back (face[k]);
	    }
	}

	std::vector<int> piece (vertexCount, -1);
	int next = 0;

	for (size_t start = 0; start < vertexCount; start++) {
	    if (piece[start] >= 0) {
		continue;
	    }

	    std::vector<size_t> open { start };

	    piece[start] = next;

	    while (!open.empty ()) {
		const size_t at = open.back ();

		open.pop_back ();

		for (const size_t other : neighbours[at]) {
		    if (piece[other] < 0) {
			piece[other] = next;
			open.push_back (other);
		    }
		}
	    }

	    next++;
	}

	return piece;
    }

    // the compiler's point in triangle test (xy plane, float arithmetic as it writes it: a corner of
    // the triangle that is its first vertex can fall outside, which is why a joint exactly on such a vertex does not
    // count)
    bool pointInTriangle (const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
	const float v7 = ((p.y - c.y) * (a.x - c.x)) - ((a.y - c.y) * (p.x - c.x));
	const float v8 = ((b.x - a.x) * (p.y - a.y)) - ((b.y - a.y) * (p.x - a.x));

	if (!((v7 < 0.0f) == (v8 < 0.0f) || v7 == 0.0f || v8 == 0.0f)) {
	    return false;
	}

	const float v9 = ((p.y - b.y) * (c.x - b.x)) - ((c.y - b.y) * (p.x - b.x));

	return v9 == 0.0f || (v9 < 0.0f) == ((v8 + v7) <= 0.0f);
    }

    // squared distance from p to the segment a b in the picture plane; a segment shorter than the epsilon is the point
    // a
    float segmentDistance (const Vec3& p, const Vec3& a, const Vec3& b) {
	const float dx = b.x - a.x;
	const float dy = b.y - a.y;
	const float px = p.x - a.x;
	const float py = p.y - a.y;
	const float length = dx * dx + dy * dy;

	if (length <= std::numeric_limits<float>::epsilon ()) {
	    return px * px + py * py;
	}

	const float t = (px * dx + py * dy) / length;
	const float along = t >= 1.0f ? 1.0f : (t >= 0.0f ? t : 0.0f);
	const float x = p.x - (a.x + dx * along);
	const float y = p.y - (a.y + dy * along);

	return x * x + y * y;
    }

    // 0 inside the triangle (picture plane), else the squared distance to its nearest edge
    float triangleDistance (const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
	if (pointInTriangle (p, a, b, c)) {
	    return 0.0f;
	}

	return std::min ({ segmentDistance (p, b, c), segmentDistance (p, c, a), segmentDistance (p, a, b) });
    }

    struct IslandVotes {
	int top = 0;
	int count = 0;
	float weight = 0.0f;
    };

    // The bone each connected piece of the mesh belongs to (-1 none), WE 2.9's weight islands. Every bone picks a
    // piece: its `weightislandhints` entry (the piece of the face nearest to the hinted point), else among the pieces
    // its joint lies in, else among the pieces it weighs the one nearest its joint, each tie going to the piece the
    // bone weighs most. A piece then goes to the best of the bones that picked it whose parent did not pick it too, and
    // a piece no bone picked to the bone whose joint is nearest
    std::vector<int> pieceBones (
	const std::vector<std::array<uint16_t, 3>>& faces, const std::vector<Vertex>& vertices,
	const std::vector<Bone>& bones, const std::vector<int>& piece, size_t pieceCount, const std::vector<int>& hint,
	const std::vector<bool>& alternative, std::vector<std::set<uint32_t>>& sets, std::vector<bool>& nearestOwned
    ) {
	const size_t boneCount = bones.size ();
	const float epsilon = std::numeric_limits<float>::epsilon ();
	std::vector<int> owner (pieceCount, -1);

	sets.assign (pieceCount, {});
	nearestOwned.assign (pieceCount, false);

	if (pieceCount == 0 || boneCount == 0) {
	    return owner;
	}

	std::vector<uint32_t> pieceSize (pieceCount, 0);
	std::vector<std::vector<IslandVotes>> votes (boneCount, std::vector<IslandVotes> (pieceCount));

	for (size_t i = 0; i < vertices.size (); i++) {
	    const auto p = static_cast<size_t> (piece[i]);

	    if (p >= pieceCount || alternative[p]) {
		continue;
	    }

	    pieceSize[p]++;

	    std::array<uint32_t, 4> named {};
	    std::array<float, 4> summed {};
	    int found = 0;

	    for (int k = 0; k < 4; k++) {
		const float weight = vertices[i].weights[k];
		const uint32_t bone = vertices[i].indices[k];

		if (!(weight > 0.0f) || bone >= boneCount) {
		    continue;
		}

		int at = 0;

		while (at < found && named[at] != bone) {
		    at++;
		}

		if (at == found) {
		    named[found] = bone;
		    summed[found++] = weight;
		} else {
		    summed[at] = weight + summed[at];
		}
	    }

	    float top = 0.0f;

	    for (int k = 0; k < found; k++) {
		top = std::max (top, summed[k]);
	    }

	    for (int k = 0; k < found; k++) {
		IslandVotes& vote = votes[named[k]][p];

		vote.count++;
		vote.weight = summed[k] + vote.weight;

		if (summed[k] == top) {
		    vote.top++;
		}
	    }
	}

	std::vector<std::vector<float>> distance (
	    boneCount, std::vector<float> (pieceCount, std::numeric_limits<float>::max ())
	);
	std::vector<std::set<int>> touching (boneCount);

	for (size_t bone = 0; bone < boneCount; bone++) {
	    for (const auto& face : faces) {
		const int p = piece[face[0]];
		const float d = triangleDistance (
		    bones[bone].origin, vertices[face[0]].position, vertices[face[1]].position,
		    vertices[face[2]].position
		);

		distance[bone][p] = std::min (distance[bone][p], d);

		if (d <= epsilon && !alternative[p]) {
		    touching[bone].insert (p);
		}
	    }
	}

	// a piece the bone weighs more for its size: share of top votes, of weight, of votes, then the lower piece
	const auto weighsMore = [&] (size_t bone, int candidate, int current) {
	    const auto& a = votes[bone][candidate];
	    const auto& b = votes[bone][current];
	    const auto sizeA = static_cast<float> (std::max<uint32_t> (pieceSize[candidate], 1));
	    const auto sizeB = static_cast<float> (std::max<uint32_t> (pieceSize[current], 1));

	    for (const auto& [x, y] :
		 { std::pair { static_cast<float> (a.top) / sizeA, static_cast<float> (b.top) / sizeB },
		   std::pair { a.weight / sizeA, b.weight / sizeB },
		   std::pair { static_cast<float> (a.count) / sizeA, static_cast<float> (b.count) / sizeB } }) {
		if (x != y) {
		    return x > y;
		}
	    }

	    return candidate < current;
	};

	// a bone that weighs the piece more than another: top votes, weight, votes, then the lower bone
	const auto ownsMore = [&] (int piece, int bone, int current) {
	    const auto& a = votes[bone][piece];
	    const auto& b = votes[current][piece];

	    if (a.top != b.top) {
		return a.top > b.top;
	    }

	    if (a.weight != b.weight) {
		return a.weight > b.weight;
	    }

	    if (a.count != b.count) {
		return a.count > b.count;
	    }

	    return bone < current;
	};

	std::vector<int> picked (boneCount, -1);

	for (size_t bone = 0; bone < boneCount; bone++) {
	    int p = bone < hint.size () ? hint[bone] : -1;

	    if (p < 0 || static_cast<size_t> (p) >= pieceCount || alternative[p]) {
		p = -1;

		if (!touching[bone].empty ()) {
		    for (const int q : touching[bone]) {
			if (p == -1 || weighsMore (bone, q, p)) {
			    p = q;
			}
		    }
		} else {
		    for (int q = 0; q < static_cast<int> (pieceCount); q++) {
			if (!(epsilon < votes[bone][q].weight)) {
			    continue;
			}

			if (p == -1) {
			    p = q;
			} else if (distance[bone][q] != distance[bone][p]) {
			    if (distance[bone][p] > distance[bone][q]) {
				p = q;
			    }
			} else if (weighsMore (bone, q, p)) {
			    p = q;
			}
		    }
		}
	    }

	    picked[bone] = p;
	}

	for (int p = 0; p < static_cast<int> (pieceCount); p++) {
	    for (size_t bone = 0; bone < boneCount; bone++) {
		if (picked[bone] != p) {
		    continue;
		}

		const int parent = bones[bone].parent;

		if (parent >= 0 && static_cast<size_t> (parent) < boneCount && picked[parent] == p) {
		    continue;
		}

		if (owner[p] == -1 || ownsMore (p, static_cast<int> (bone), owner[p])) {
		    owner[p] = static_cast<int> (bone);
		}
	    }
	}

	for (int p = 0; p < static_cast<int> (pieceCount); p++) {
	    if (owner[p] != -1) {
		continue;
	    }

	    float nearest = std::numeric_limits<float>::max ();

	    for (size_t bone = 0; bone < boneCount; bone++) {
		const float d = distance[bone][p];

		if (nearest > d
		    || (d == nearest && (owner[p] == -1 || ownsMore (p, static_cast<int> (bone), owner[p])))) {
		    owner[p] = static_cast<int> (bone);
		    nearest = d;
		}
	    }

	    nearestOwned[static_cast<size_t> (p)] = owner[p] != -1;
	}

	// a piece moves with its bone and the bones below that one that picked it as well
	for (int p = 0; p < static_cast<int> (pieceCount); p++) {
	    if (owner[p] == -1) {
		continue;
	    }

	    sets[p].insert (static_cast<uint32_t> (owner[p]));

	    for (size_t bone = 0; bone < boneCount; bone++) {
		int at = static_cast<int> (bone);

		for (size_t hops = 0; at >= 0 && at != owner[p] && picked[at] == p; hops++) {
		    if (hops == boneCount) {
			refuse ("the parents of the bones form a loop");
		    }

		    at = bones[at].parent;
		}

		if (at == owner[p] && picked[bone] == p) {
		    sets[p].insert (static_cast<uint32_t> (bone));
		}
	    }
	}

	return owner;
    }

    // `weightislandhints`: a bone (by id) and a point; the piece of the first face nearest to the point
    std::vector<int> islandHints (
	const json& puppet, const std::map<int, uint32_t>& positionOfId,
	const std::vector<std::array<uint16_t, 3>>& faces, const std::vector<Vertex>& vertices,
	const std::vector<int>& piece, size_t boneCount
    ) {
	std::vector<int> hint (boneCount, -1);

	if (!puppet.contains ("weightislandhints") || !puppet["weightislandhints"].is_array ()) {
	    return hint;
	}

	for (const auto& entry : puppet["weightislandhints"]) {
	    if (!entry.is_object () || !entry.contains ("boneid") || !entry["boneid"].is_number_integer ()
		|| !entry.contains ("position") || !entry["position"].is_string ()) {
		continue;
	    }

	    const auto bone = positionOfId.find (entry["boneid"].get<int> ());

	    if (bone == positionOfId.end () || bone->second >= boneCount) {
		continue;
	    }

	    const std::vector<float> at = numbers (entry["position"], 2, "a weight island hint");
	    const Vec3 point { !at.empty () ? at[0] : 0.0f, at.size () > 1 ? at[1] : 0.0f, 0.0f };
	    float nearest = std::numeric_limits<float>::max ();
	    int found = -1;

	    for (const auto& face : faces) {
		const float d = triangleDistance (
		    point, vertices[face[0]].position, vertices[face[1]].position, vertices[face[2]].position
		);

		if (nearest > d) {
		    found = piece[face[0]];

		    if (d <= std::numeric_limits<float>::epsilon ()) {
			break;
		    }

		    nearest = d;
		}
	    }

	    hint[bone->second] = found;
	}

	return hint;
    }

    // The bone each face leans on (WE 2.9): the most weight summed over its corners, the lower bone on a tie, raised
    // to the bone of the face's piece (pieceBones) when that one is higher
    std::vector<size_t> leaningBones (
	const std::vector<std::array<uint16_t, 3>>& faces, const std::vector<Vertex>& vertices, size_t boneCount,
	const std::vector<int>& piece, const std::vector<int>& pieceBone
    ) {
	std::vector<size_t> leaning;
	std::vector<float> total (boneCount, 0.0f);

	for (const auto& face : faces) {
	    std::fill (total.begin (), total.end (), 0.0f);

	    for (const uint16_t corner : face) {
		for (int k = 0; k < 4; k++) {
		    if (vertices[corner].indices[k] < boneCount) {
			total[vertices[corner].indices[k]] += vertices[corner].weights[k];
		    }
		}
	    }

	    size_t lean = 0;
	    float most = 0.0f;

	    for (size_t bone = 0; bone < boneCount; bone++) {
		if (total[bone] > most) {
		    most = total[bone];
		    lean = bone;
		}
	    }

	    const int raised = pieceBone[piece[face[0]]];

	    if (raised != -1 && lean < static_cast<size_t> (raised)) {
		lean = static_cast<size_t> (raised);
	    }

	    leaning.push_back (lean);
	}

	return leaning;
    }

    // WE 2.9's mesh records: the faces of each bone (in the order of the bones' draw keys; by depth, the sum of z,
    // when any vertex lies off the picture plane by more than 0.01), then with face priorities every face keyed by its
    // bone's draw key plus its priority and stably sorted by that key, a record per run of one bone and key; without
    // (an automatic mesh) a record per bone, also for a bone no face leans on
    void orderFaces (
	const std::vector<std::array<uint16_t, 3>>& faces, const std::vector<Vertex>& vertices,
	const std::vector<int>& priorities, const std::vector<size_t>& leaning, const std::vector<int>& boneKey,
	bool keyed, std::vector<uint16_t>& indices, std::vector<FaceRange>& ranges
    ) {
	const size_t boneCount = boneKey.size ();
	std::vector<std::vector<size_t>> ofBone (boneCount);

	for (size_t f = 0; f < faces.size (); f++) {
	    ofBone[leaning[f]].push_back (f);
	}

	const bool deep = std::any_of (vertices.begin (), vertices.end (), [] (const Vertex& vertex) {
	    return std::fabs (vertex.position.z) > 0.01f;
	});

	if (deep) {
	    for (auto& list : ofBone) {
		std::stable_sort (list.begin (), list.end (), [&] (size_t a, size_t b) {
		    const auto depth = [&] (size_t f) {
			return (vertices[faces[f][0]].position.z + vertices[faces[f][1]].position.z)
			    + vertices[faces[f][2]].position.z;
		    };

		    return depth (a) < depth (b);
		});
	    }
	}

	std::vector<size_t> bones (boneCount);

	std::iota (bones.begin (), bones.end (), 0);
	std::stable_sort (bones.begin (), bones.end (), [&boneKey] (size_t a, size_t b) {
	    return boneKey[a] < boneKey[b];
	});

	if (!keyed) {
	    for (const size_t bone : bones) {
		ranges.push_back (
		    { static_cast<uint32_t> (bone), 0, static_cast<uint32_t> (indices.size ()),
		      static_cast<uint32_t> (ofBone[bone].size () * 3) }
		);

		for (const size_t f : ofBone[bone]) {
		    indices.insert (indices.end (), faces[f].begin (), faces[f].end ());
		}
	    }

	    return;
	}

	std::vector<std::pair<size_t, int>> order;

	for (const size_t bone : bones) {
	    for (const size_t f : ofBone[bone]) {
		order.emplace_back (f, boneKey[bone] + priorities[f]);
	    }
	}

	std::stable_sort (order.begin (), order.end (), [] (const auto& a, const auto& b) {
	    return a.second < b.second;
	});

	for (const auto& [f, key] : order) {
	    if (ranges.empty () || ranges.back ().bone != leaning[f]
		|| ranges.back ().priority != key - boneKey[leaning[f]]) {
		ranges.push_back (
		    { static_cast<uint32_t> (leaning[f]), key - boneKey[leaning[f]],
		      static_cast<uint32_t> (indices.size ()), 0 }
		);
	    }

	    ranges.back ().count += 3;
	    indices.insert (indices.end (), faces[f].begin (), faces[f].end ());
	}
    }

    void writeVertexBuffer (
	std::vector<uint8_t>& out, const std::vector<Vertex>& vertices, const std::vector<Vec3>& normals,
	const std::vector<std::array<float, 4>>& tangents, const std::vector<uint32_t>& morphSlot, bool morph,
	bool weighted, const std::vector<std::array<float, 2>>& shadow
    ) {
	for (size_t i = 0; i < vertices.size (); i++) {
	    const Vertex& v = vertices[i];

	    const Vec3 at = v.written.value_or (v.position);

	    for (const float value : { at.x, at.y, at.z }) {
		put<float> (out, value);
	    }

	    if (morph) {
		put<float> (out, static_cast<float> (morphSlot[i]));
	    }

	    for (const float value : { normals[i].x, normals[i].y, normals[i].z }) {
		put<float> (out, value);
	    }

	    for (const float value : tangents[i]) {
		put<float> (out, value);
	    }

	    if (weighted) {
		for (const uint32_t value : v.indices) {
		    put<uint32_t> (out, value);
		}

		for (const float value : v.weights) {
		    put<float> (out, value);
		}
	    }

	    if (!shadow.empty ()) {
		put<float> (out, shadow[i][0]);
		put<float> (out, shadow[i][1]);
	    }

	    put<float> (out, v.u);
	    put<float> (out, v.v);
	}
    }

    // version 21 and later: the first block holds the positions without their offsets when any vertex has an offset,
    // then the ranges and no clipping records
    void writeFaceSections (
	std::vector<uint8_t>& out, const std::vector<Vertex>& vertices, const std::vector<FaceRange>& ranges,
	bool offsetUsed, bool bare, bool automatic
    ) {
	if (offsetUsed) {
	    out.push_back (1);
	    put<uint32_t> (out, 1);
	    put<uint32_t> (out, static_cast<uint32_t> (vertices.size () * 12));

	    for (const auto& vertex : vertices) {
		const Vec3 at = automatic ? vertex.unmoved.value_or (vertex.position) : vertex.base;

		put<float> (out, at.x);
		put<float> (out, at.y);
		put<float> (out, at.z);
	    }
	} else {
	    out.push_back (0);
	}

	if (bare) {
	    out.push_back (0);
	} else {
	    out.push_back (1);
	    put<uint32_t> (out, static_cast<uint32_t> (ranges.size () * 16));

	    for (const auto& range : ranges) {
		put<uint32_t> (out, range.bone);
		put<int32_t> (out, range.priority);
		put<uint32_t> (out, range.first);
		put<uint32_t> (out, range.count);
	    }
	}
    }
}

namespace {
    // WE 2.9's virtual shadow geometry: every vertex gets the bone of its face range and a height the shadow pass
    // lifts it by, a vertex the faces of two ranges (bone and priority) share is split into one copy per range
    struct ShadowParts {
	std::vector<std::pair<uint32_t, int32_t>> ofIndex;
	std::map<std::pair<uint32_t, int32_t>, std::vector<std::array<uint16_t, 3>>> faces;
    };

    // the range of every index; nothing when the ranges leave a face out or cut one
    std::optional<ShadowParts>
    shadowPartsOf (const std::vector<uint16_t>& indices, const std::vector<FaceRange>& ranges, size_t vertexCount) {
	if (indices.empty () || indices.size () % 3 != 0 || ranges.empty ()) {
	    return std::nullopt;
	}

	ShadowParts parts;
	std::vector<bool> covered (indices.size (), false);

	parts.ofIndex.resize (indices.size ());

	for (const auto& range : ranges) {
	    if (range.first > indices.size () || range.count > indices.size () - range.first) {
		return std::nullopt;
	    }

	    for (uint32_t k = range.first; k < range.first + range.count; k++) {
		parts.ofIndex[k] = { range.bone, range.priority };
		covered[k] = true;
	    }
	}

	for (size_t k = 0; k < indices.size (); k += 3) {
	    for (size_t c = 0; c < 3; c++) {
		if (!covered[k + c] || indices[k + c] >= vertexCount || parts.ofIndex[k + c] != parts.ofIndex[k]) {
		    return std::nullopt;
		}
	    }

	    parts.faces[parts.ofIndex[k]].push_back ({ indices[k], indices[k + 1], indices[k + 2] });
	}

	return parts;
    }

    float partBase (const std::pair<uint32_t, int32_t>& part) {
	return static_cast<float> (static_cast<int> (part.first + 1)) * 0.000099999997f
	    + static_cast<float> (part.second) / 100.0f;
    }

    std::array<float, 2> xyOf (const Vertex& vertex) {
	const Vec3 at = vertex.written.value_or (vertex.position);

	return { at.x, at.y };
    }

    // a copy of a vertex for each further range that uses it (appended in the order the indices first need them);
    // `origin` is the source vertex of each vertex, the result the shadow data with the part's base as height
    std::vector<std::array<float, 2>> splitShadowParts (
	std::vector<Vertex>& vertices, std::vector<uint16_t>& indices, const ShadowParts& parts,
	std::vector<size_t>& origin
    ) {
	const size_t count = vertices.size ();
	std::vector<std::array<float, 2>> data (count, { 0.0f, 0.0f });
	std::vector<bool> used (count, false);
	std::map<std::tuple<uint32_t, uint32_t, int32_t>, uint16_t> made;

	origin.resize (count);
	std::iota (origin.begin (), origin.end (), 0);

	for (size_t k = 0; k < indices.size (); k++) {
	    const uint16_t vertex = indices[k];
	    const auto& part = parts.ofIndex[k];
	    const auto key = std::make_tuple (static_cast<uint32_t> (vertex), part.first, part.second);
	    auto found = made.find (key);

	    if (found == made.end ()) {
		uint16_t target = vertex;

		if (used[vertex]) {
		    if (vertices.size () >= 65535) {
			refuse ("the virtual shadow geometry needs more than 65535 vertices");
		    }

		    target = static_cast<uint16_t> (vertices.size ());
		    vertices.push_back (vertices[vertex]);
		    origin.push_back (origin[vertex]);
		    data.emplace_back ();
		}

		used[vertex] = true;
		data[target] = { static_cast<float> (static_cast<int> (part.first)), partBase (part) };
		found = made.emplace (key, target).first;
	    }

	    indices[k] = found->second;
	}

	return data;
    }

    void nearerOnSegment (
	const std::array<float, 2>& p, const std::array<float, 2>& a, const std::array<float, 2>& b, float ha, float hb,
	float& best, float& height
    ) {
	const float dx = b[0] - a[0];
	const float dy = b[1] - a[1];
	const float length = dx * dx + dy * dy;
	float t = 0.0f;

	if (length > std::numeric_limits<float>::epsilon ()) {
	    const float along = ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / length;

	    t = along >= 1.0f ? 1.0f : (along < 0.0f ? 0.0f : along);
	}

	const float x = p[0] - (a[0] + dx * t);
	const float y = p[1] - (a[1] + dy * t);
	const float distance = x * x + y * y;

	if (best > distance) {
	    best = distance;
	    height = (1.0f - t) * ha + t * hb;
	}
    }

    using PartHeights = std::map<std::pair<uint32_t, int32_t>, std::map<uint32_t, float>>;

    // a vertex sees the faces of its own drawing, of the reference drawing of every other appearance group and those
    // that belong to none
    bool shownTogether (
	const PuppetAppearances::Groups& groups, const PuppetAppearances::Owner& face,
	const PuppetAppearances::Owner& vertex
    ) {
	if (face.option < 0) {
	    return true;
	}

	return face.option
	    == (face.group == vertex.group
		    ? vertex.option
		    : static_cast<int> (groups.list[static_cast<size_t> (face.group)].reference));
    }

    // the height of the bone's surface at the vertex: the nearest of its faces (inside: interpolated, else the nearest
    // edge point), the mean of equally near ones; nothing when the bone has no faces
    std::optional<float> heightOnBone (
	const ShadowParts& parts, const PartHeights& heights, const std::vector<Vertex>& vertices,
	const std::vector<float>& base, uint32_t bone, const Vertex& vertex, const PuppetAppearances::Groups& groups
    ) {
	const std::array<float, 2> p = xyOf (vertex);
	float best = std::numeric_limits<float>::max ();
	float sum = 0.0f;
	int count = 0;

	for (const auto& [part, faces] : parts.faces) {
	    if (part.first != bone) {
		continue;
	    }

	    const float fallback = partBase (part);
	    const auto known = heights.find (part);
	    const auto heightOf = [&] (uint16_t vertex) {
		if (known != heights.end ()) {
		    const auto found = known->second.find (vertex);

		    if (found != known->second.end ()) {
			return found->second + base[bone];
		    }
		}

		return fallback + base[bone];
	    };

	    for (const auto& face : faces) {
		if (!shownTogether (groups, vertices[face[0]].owner, vertex.owner)) {
		    continue;
		}

		const auto a = xyOf (vertices[face[0]]);
		const auto b = xyOf (vertices[face[1]]);
		const auto c = xyOf (vertices[face[2]]);
		const float ha = heightOf (face[0]);
		const float hb = heightOf (face[1]);
		const float hc = heightOf (face[2]);
		const float e1x = b[0] - a[0];
		const float e2x = c[0] - a[0];
		const float e2y = c[1] - a[1];
		const float e1y = b[1] - a[1];
		const float det = e1x * e2y - e2x * e1y;
		float distance = 0.0f;
		float height = 0.0f;
		bool inside = false;

		if (std::fabs (det) > std::numeric_limits<float>::epsilon ()) {
		    const float py = p[1] - a[1];
		    const float px = p[0] - a[0];
		    const float u = (e2y * px - e2x * py) / det;
		    const float v = (e1x * py - e1y * px) / det;
		    const float w = (1.0f - u) - v;

		    if (w >= 0.0f && u >= 0.0f && v >= 0.0f) {
			inside = true;
			height = (w * ha + u * hb) + v * hc;
		    }
		}

		if (!inside) {
		    distance = std::numeric_limits<float>::max ();
		    height = ha;
		    nearerOnSegment (p, a, b, ha, hb, distance, height);
		    nearerOnSegment (p, b, c, hb, hc, distance, height);
		    nearerOnSegment (p, c, a, hc, ha, distance, height);
		}

		if (distance < best) {
		    best = distance;
		    sum = height;
		    count = 1;
		} else if (distance == best) {
		    sum += height;
		    count++;
		}
	    }
	}

	if (count == 0) {
	    return std::nullopt;
	}

	return sum / static_cast<float> (count);
    }

    // the min heap of the compiler's path search: (distance, vertex), sifted like MSVC's push_heap / pop_heap with
    // greater<> on the distance
    struct PathHeap {
	std::vector<std::pair<float, uint32_t>> items;

	void siftUp (ptrdiff_t hole, const std::pair<float, uint32_t> value) {
	    while (hole > 0) {
		const ptrdiff_t parent = (hole - 1) >> 1;

		if (items[parent].first <= value.first) {
		    break;
		}

		items[hole] = items[parent];
		hole = parent;
	    }

	    items[hole] = value;
	}

	void push (float distance, uint32_t vertex) {
	    items.emplace_back (distance, vertex);

	    siftUp (static_cast<ptrdiff_t> (items.size ()) - 1, items.back ());
	}

	std::pair<float, uint32_t> pop () {
	    const auto top = items.front ();

	    if (items.size () >= 2) {
		const auto value = items.back ();
		const auto bottom = static_cast<ptrdiff_t> (items.size ()) - 1;
		const ptrdiff_t max = (bottom - 1) >> 1;
		ptrdiff_t hole = 0;
		ptrdiff_t child = 0;

		while (child < max) {
		    child = 2 * child + 1;

		    if (items[child + 1].first <= items[child].first) {
			child++;
		    }

		    items[hole] = items[child];
		    hole = child;
		}

		if (child == max && (bottom & 1) == 0) {
		    items[hole] = items[bottom - 1];
		    hole = bottom - 1;
		}

		siftUp (hole, value);
	    }

	    items.pop_back ();

	    return top;
	}
    };

    // the heights: parts in (bone, priority) order, each connected piece of a part walked from its seeds (vertices
    // whose source vertex already has a height from an earlier part, else the corners of the faces nearest the bone's
    // joint, placed on the nearest ancestor's surface) along its edges; height = seed + sign * path length / the
    // texture's shorter side, the sign negative when the part lies under its parent. A root part without seeds is
    // flat at its base
    void shadowHeights (
	const std::vector<Vertex>& vertices, const ShadowParts& parts, const std::vector<Bone>& bones,
	const std::vector<int>& boneKey, const std::vector<size_t>& origin, float size,
	const PuppetAppearances::Groups& groups, std::vector<std::array<float, 2>>& data
    ) {
	const size_t boneCount = bones.size ();
	std::vector<float> base (boneCount, 0.0f);

	for (size_t i = 0; i < boneCount; i++) {
	    const int parent = bones[i].parent;

	    if (parent < 0) {
		base[i] = static_cast<float> (boneKey[i]) / 100.0f;
	    } else if (static_cast<size_t> (parent) < i) {
		base[i] = (boneKey[i] >= boneKey[parent] ? 1.0f : -1.0f) + base[parent];
	    } else {
		return;
	    }
	}

	const std::vector<glm::mat4> worlds = skinWorldsOf (bones, true);
	const float scale = 1.0f / std::fmax (std::numeric_limits<float>::epsilon (), size);
	PartHeights heights;
	std::map<size_t, float> bySource;

	std::map<std::pair<uint32_t, int32_t>, std::map<uint32_t, std::set<uint32_t>>> edges;

	for (const auto& [part, faces] : parts.faces) {
	    auto& links = edges[part];

	    for (const auto& face : faces) {
		for (size_t c = 0; c < 3; c++) {
		    const uint32_t from = face[c];
		    const uint32_t to = face[(c + 1) % 3];

		    links[from].insert (to);
		    links[to].insert (from);
		}
	    }
	}

	for (const auto& [part, links] : edges) {
	    const uint32_t bone = part.first;
	    const float flat = partBase (part);
	    const int parent = bone < boneCount ? bones[bone].parent : -1;
	    const float sign = parent == -1 || base[parent] <= flat + base[bone] ? 1.0f : -1.0f;
	    std::set<uint32_t> left;

	    for (const auto& entry : links) {
		left.insert (entry.first);
	    }

	    while (!left.empty ()) {
		std::vector<uint32_t> piece { *left.begin () };
		std::set<uint32_t> inPiece;

		left.erase (left.begin ());

		for (size_t i = 0; i < piece.size (); i++) {
		    inPiece.insert (piece[i]);

		    for (const uint32_t next : links.at (piece[i])) {
			if (left.erase (next) != 0) {
			    piece.push_back (next);
			}
		    }
		}

		std::map<uint32_t, float> seeds;

		for (const uint32_t vertex : piece) {
		    const auto found = bySource.find (origin[vertex]);

		    if (found != bySource.end ()) {
			seeds[vertex] = found->second - base[bone];
		    }
		}

		if (seeds.empty () && parent != -1) {
		    const std::array<float, 2> joint { worlds[bone][3][0], worlds[bone][3][1] };
		    const Vec3 at { joint[0], joint[1], 0.0f };
		    float nearest = std::numeric_limits<float>::max ();
		    std::set<uint32_t> corners;

		    for (const auto& face : parts.faces.at (part)) {
			if (inPiece.count (face[0]) == 0) {
			    continue;
			}

			const auto cornerAt = [&] (uint16_t vertex) {
			    const auto xy = xyOf (vertices[vertex]);

			    return Vec3 { xy[0], xy[1], 0.0f };
			};
			const float distance
			    = triangleDistance (at, cornerAt (face[0]), cornerAt (face[1]), cornerAt (face[2]));

			if (nearest > distance) {
			    nearest = distance;
			    corners.clear ();
			}

			if (distance == nearest) {
			    corners.insert (face.begin (), face.end ());
			}
		    }

		    for (const uint32_t vertex : corners) {
			for (int above = parent; above != -1; above = bones[above].parent) {
			    const auto height = heightOnBone (
				parts, heights, vertices, base, static_cast<uint32_t> (above), vertices[vertex], groups
			    );

			    if (height) {
				seeds[vertex] = *height - base[bone];
				break;
			    }
			}
		    }
		}

		auto& partHeights = heights[part];
		const auto store = [&] (uint32_t vertex, float height) {
		    data[vertex][1] = height;
		    partHeights[vertex] = height;
		    bySource.emplace (origin[vertex], height + base[bone]);
		};

		if (seeds.empty ()) {
		    for (const uint32_t vertex : piece) {
			store (vertex, flat);
		    }

		    continue;
		}

		std::map<uint32_t, float> distance;
		std::map<uint32_t, float> from;
		PathHeap heap;

		for (const uint32_t vertex : piece) {
		    distance[vertex] = std::numeric_limits<float>::max ();

		    const auto seed = seeds.find (vertex);

		    if (seed != seeds.end ()) {
			distance[vertex] = 0.0f;
			from[vertex] = seed->second;
			heap.push (0.0f, vertex);
		    }
		}

		while (!heap.items.empty ()) {
		    const auto [reached, vertex] = heap.pop ();

		    if (reached != distance[vertex]) {
			continue;
		    }

		    const auto here = xyOf (vertices[vertex]);

		    for (const uint32_t next : links.at (vertex)) {
			const auto there = xyOf (vertices[next]);
			const float dy = there[1] - here[1];
			const float dx = there[0] - here[0];
			const float step
			    = std::fmax (std::sqrt (dy * dy + dx * dx), std::numeric_limits<float>::epsilon ());
			const float total = reached + step;

			if (distance[next] > total) {
			    distance[next] = total;
			    from[next] = from[vertex];
			    heap.push (total, next);
			}
		    }
		}

		for (const uint32_t vertex : piece) {
		    store (vertex, (sign * distance[vertex]) * scale + from[vertex]);
		}
	    }
	}
    }
}

namespace {
    struct LockedMesh {
	std::vector<Vec3> positions;
	std::vector<std::array<float, 2>> uvs;
	std::vector<std::array<uint32_t, 4>> bones;
	std::vector<std::array<float, 4>> weights;
	std::vector<uint16_t> indices;
	std::vector<int> boneIds;
	std::vector<PuppetAppearances::Owner> owners;
    };

    std::vector<uint8_t> compileMesh (
	const json& written, const PuppetPicture* picture, LockedMesh* locked, const PuppetMasks* masks = nullptr
    );
}

std::vector<uint8_t> compilePuppet (const json& written, const PuppetPicture* picture, const PuppetMasks* masks) {
    return compileMesh (written, picture, nullptr, masks);
}

namespace {
    // the compiler makes no difference between 5 and 5.0, only the constraints and the events go into the model as they
    // are written
    void wholeFloatsToIntegers (json& value) {
	if (value.is_structured ()) {
	    for (const auto& [key, entry] : value.items ()) {
		if (key != "constraints" && key != "events") {
		    wholeFloatsToIntegers (entry);
		}
	    }

	    return;
	}

	if (!value.is_number_float ()) {
	    return;
	}

	const double number = value.get<double> ();

	if (number != std::trunc (number) || std::abs (number) >= 9223372036854775808.0
	    || (number == 0.0 && std::signbit (number))) {
	    return;
	}

	if (number < 0.0) {
	    value = static_cast<int64_t> (number);
	} else {
	    value = static_cast<uint64_t> (number);
	}
    }

    // the editor writes keys it has nothing for as null (poses, animations, texturechannels, blendshapes,
    // controllers, expressions ...): the same as not written
    json withoutNullKeys (const json& written) {
	json source = written;

	wholeFloatsToIntegers (source);

	const auto dropNulls = [] (json& object) {
	    for (auto it = object.begin (); it != object.end ();) {
		it = it->is_null () ? object.erase (it) : std::next (it);
	    }
	};

	if (source.is_object ()) {
	    dropNulls (source);

	    if (source.contains ("puppet") && source["puppet"].is_object ()) {
		dropNulls (source["puppet"]);
	    }
	}

	return source;
    }

    // the morph slot of every vertex a blend shape touches, handed out in vertex order (WE 2.9); nextSlot ends one past
    // the last one given
    std::vector<uint32_t> morphSlotsOf (const std::vector<Shape>& shapes, size_t vertexCount, uint32_t& nextSlot) {
	std::vector<uint32_t> morphSlot (vertexCount, 0);

	for (const auto& shape : shapes) {
	    for (const auto& vertex : shape.vertices) {
		morphSlot[std::get<0> (vertex)] = 1;
	    }
	}

	for (uint32_t& slot : morphSlot) {
	    if (slot != 0) {
		slot = nextSlot++;
	    }
	}

	return morphSlot;
    }

    void copyShapesToSplits (std::vector<Shape>& shapes, const std::vector<size_t>& origin) {
	for (auto& shape : shapes) {
	    const size_t count = shape.vertices.size ();

	    for (size_t copy = 0; copy < origin.size (); copy++) {
		if (origin[copy] == copy) {
		    continue;
		}

		for (size_t k = 0; k < count; k++) {
		    if (std::get<0> (shape.vertices[k]) == origin[copy]) {
			shape.vertices.emplace_back (
			    copy, std::get<1> (shape.vertices[k]), std::get<2> (shape.vertices[k])
			);
		    }
		}
	    }
	}
    }

    void keepLockedMesh (
	LockedMesh& locked, const std::vector<Vertex>& vertices, const std::vector<uint16_t>& indices,
	const std::vector<Bone>& bones
    ) {
	for (const auto& vertex : vertices) {
	    locked.positions.push_back (vertex.unmoved.value_or (vertex.position));
	    locked.owners.push_back (vertex.owner);
	    locked.uvs.push_back ({ vertex.u, vertex.v });
	    locked.bones.push_back (vertex.indices);
	    locked.weights.push_back (vertex.weights);
	}

	locked.indices = indices;

	for (const auto& bone : bones) {
	    locked.boneIds.push_back (bone.hasId ? bone.id : 0);
	}
    }

    // the compiler's tangents see the v coordinate before the 1 is added (-y / h), which shows in the last bit when the
    // picture's height is not a power of two
    void tangentsOfAutomaticMesh (
	const std::vector<Vertex>& vertices, const std::vector<uint16_t>& indices, int pictureHeight,
	std::vector<Vec3>& normals, std::vector<std::array<float, 4>>& tangents
    ) {
	std::vector<Vertex> forTangents = vertices;

	for (auto& vertex : forTangents) {
	    vertex.tangentV = -vertex.base.y / static_cast<float> (pictureHeight);
	}

	normalsAndTangents (forTangents, indices, normals, tangents);
    }

    // the material path: `materialbasedirectory` + name when that is given (taken as written), else materials/models/ +
    // `materialdirectory` + name; the compiler appends ".json" unless the name ends with it (the editor writes
    // "materials/<name>.json")
    std::string materialPathOf (const json& source, const json& puppet) {
	std::string materialName = puppet.value ("material", std::string ());

	if (materialName.size () < 5 || !materialName.ends_with (".json")) {
	    materialName += ".json";
	}

	return source.contains ("materialbasedirectory")
	    ? source["materialbasedirectory"].get<std::string> () + materialName
	    : "materials/models/" + source.value ("materialdirectory", std::string ()) + materialName;
    }

    // mesh flags: 4 when a clip has bone alpha tracks, 8 for draw order (priority offset) tracks
    uint32_t meshFlagsOf (const std::vector<Bone>& bones, const std::vector<Clip>& clips) {
	uint32_t meshFlags = anyFades (bones, clips) ? 4u : 0u;

	for (const auto& clip : clips) {
	    meshFlags |= inheritedSamples (bones, clip, false).empty () ? 0u : 8u;
	}

	return meshFlags;
    }

    struct ClipRecord {
	uint64_t id = 0;
	std::string texture;
	uint32_t flags = 0;
	std::vector<uint32_t> targets;
	std::vector<uint32_t> sources;
    };

    struct ClipMask {
	std::string texture;
	bool invert = false;
	bool hide = false;
    };

    std::map<uint64_t, ClipMask> readClipMasks (const json& puppet) {
	std::map<uint64_t, ClipMask> byId;

	for (const auto& entry : puppet["clippingmasks"]) {
	    if (!hasInteger (entry, "id") || entry["id"].get<uint64_t> () == 0 || !hasString (entry, "texture")) {
		continue;
	    }

	    ClipMask mask;

	    mask.texture = entry["texture"].get<std::string> ();
	    mask.invert = boolField (entry, "invert");
	    mask.hide = boolField (entry, "hidemaskgeometry");
	    byId[entry["id"].get<uint64_t> ()] = mask;
	}

	return byId;
    }

    struct AppearanceShifts {
	const PuppetAppearances::Groups& groups;
	float width = 1.0f;
	float height = 1.0f;

	[[nodiscard]] std::vector<std::array<float, 2>> of (const PuppetAppearances::Owner& owner) const {
	    if (owner.group < 0 || owner.option >= 0) {
		return { { 0.0f, 0.0f } };
	    }

	    std::vector<std::array<float, 2>> shifts;

	    for (const auto& option : groups.list[static_cast<size_t> (owner.group)].options) {
		shifts.push_back ({ option.x / width, option.y / height });
	    }

	    return shifts;
	}
    };

    bool triangleHitsMask (
	const MaskPicture& picture, const MaskCoverage& coverage, const std::vector<Vertex>& vertices,
	const std::vector<uint16_t>& indices, uint32_t at, const std::array<float, 2>& shift
    ) {
	// WE 2.9: the pixel box from the smallest to the largest corner on each axis, inside the picture
	int low[2] = { std::numeric_limits<int>::max (), std::numeric_limits<int>::max () };
	int high[2] = { std::numeric_limits<int>::min (), std::numeric_limits<int>::min () };

	for (int corner = 0; corner < 3; corner++) {
	    const Vertex& vertex = vertices[indices[at + corner]];
	    const int point[2] = { static_cast<int> ((vertex.u + shift[0]) * static_cast<float> (picture.width)),
				   static_cast<int> ((vertex.v + shift[1]) * static_cast<float> (picture.height)) };

	    for (int axis = 0; axis < 2; axis++) {
		low[axis] = std::min (low[axis], point[axis]);
		high[axis] = std::max (high[axis], point[axis]);
	    }
	}

	return coverage.anySet (low[0], high[0] + 1, low[1], high[1] + 1);
    }

    std::vector<uint32_t> markedParts (
	const MaskPicture* picture, std::map<const MaskPicture*, MaskCoverage>& coverages,
	const std::vector<Vertex>& vertices, const std::vector<uint16_t>& indices, const std::vector<FaceRange>& ranges,
	const AppearanceShifts& shifts
    ) {
	std::vector<uint32_t> marked;

	if (picture == nullptr || picture->width <= 0 || picture->height <= 0) {
	    return marked;
	}

	const auto known = coverages.try_emplace (picture, *picture).first;

	for (size_t part = 0; part < ranges.size (); part++) {
	    bool hit = false;

	    for (uint32_t at = ranges[part].first; at < ranges[part].first + ranges[part].count && !hit; at += 3) {
		hit = std::ranges::any_of (shifts.of (vertices[indices[at]].owner), [&] (const auto& shift) {
		    return triangleHitsMask (*picture, known->second, vertices, indices, at, shift);
		});
	    }

	    if (hit) {
		marked.push_back (static_cast<uint32_t> (part));
	    }
	}

	return marked;
    }

    // a part split at `part`: later parts move up one; a list that held the split part holds both halves when `both`
    void renumberParts (std::vector<uint32_t>& list, uint32_t part, bool both) {
	for (size_t i = 0; i < list.size (); i++) {
	    if (list[i] > part) {
		list[i]++;
	    } else if (list[i] == part && both) {
		list.insert (list.begin () + static_cast<std::ptrdiff_t> (i) + 1, part + 1);
		i++;
	    }
	}
    }

    std::vector<uint32_t> splitByIsland (
	uint64_t islandId, const std::vector<Vertex>& vertices, std::vector<uint16_t>& indices,
	std::vector<FaceRange>& ranges, std::vector<uint32_t>& marked, std::vector<ClipRecord>& records
    ) {
	std::vector<uint32_t> clipped;

	for (size_t part = 0; part < ranges.size (); part++) {
	    std::vector<uint16_t> outside;
	    std::vector<uint16_t> touching;

	    for (uint32_t at = ranges[part].first; at < ranges[part].first + ranges[part].count; at += 3) {
		const bool touches = vertices[indices[at]].island == islandId
		    || vertices[indices[at + 1]].island == islandId || vertices[indices[at + 2]].island == islandId;

		for (int corner = 0; corner < 3; corner++) {
		    (touches ? touching : outside).push_back (indices[at + corner]);
		}
	    }

	    if (touching.empty ()) {
		continue;
	    }

	    std::copy (outside.begin (), outside.end (), indices.begin () + ranges[part].first);
	    std::copy (touching.begin (), touching.end (), indices.begin () + ranges[part].first + outside.size ());

	    if (!outside.empty ()) {
		FaceRange next = ranges[part];

		next.first += static_cast<uint32_t> (outside.size ());
		next.count = static_cast<uint32_t> (touching.size ());
		ranges[part].count = static_cast<uint32_t> (outside.size ());
		ranges.insert (ranges.begin () + static_cast<std::ptrdiff_t> (part) + 1, next);

		const auto at = static_cast<uint32_t> (part);

		renumberParts (marked, at, false);
		renumberParts (clipped, at, true);

		for (ClipRecord& earlier : records) {
		    renumberParts (earlier.sources, at, true);
		    renumberParts (earlier.targets, at, true);
		}

		part++;
	    }

	    clipped.push_back (static_cast<uint32_t> (part));
	}

	return clipped;
    }

    // Clipping masks like the real compiler's puppet parser: per vertex island that names a mask, the parts of the mesh
    // are tested against the mask picture (a part is "marked" when the UV box of one of its triangles holds a pixel
    // with a red value above 5: the box runs from the smallest to the largest corner of the triangle on each axis,
    // pixel = floor (uv * size), no flip), every part is split into the triangles none of whose vertices is in the
    // island (kept first) and the others, the part holding the island's triangles goes to the record's targets and the
    // marked parts to its sources
    std::vector<ClipRecord> clippingRecords (
	const json& puppet, const std::vector<Vertex>& vertices, std::vector<uint16_t>& indices,
	std::vector<FaceRange>& ranges, const PuppetMasks* masks, const AppearanceShifts& shifts
    ) {
	std::vector<ClipRecord> records;

	if (!puppet.contains ("clippingmasks") || !puppet["clippingmasks"].is_array ()
	    || !puppet.contains ("vertexislands") || !puppet["vertexislands"].is_array ()) {
	    return records;
	}

	const std::map<uint64_t, ClipMask> byId = readClipMasks (puppet);
	std::map<const MaskPicture*, MaskCoverage> coverages;

	for (const auto& island : puppet["vertexislands"]) {
	    if (!hasInteger (island, "id") || !island.contains ("clippingmaskid")
		|| !island["clippingmaskid"].is_number_integer ()) {
		continue;
	    }

	    const uint64_t islandId = island["id"].get<uint64_t> ();
	    const uint64_t maskId = island["clippingmaskid"].get<uint64_t> ();
	    const auto mask = byId.find (maskId);

	    if (islandId == 0 || maskId == 0 || mask == byId.end ()) {
		continue;
	    }

	    const MaskPicture* picture = nullptr;

	    if (masks != nullptr) {
		if (const auto found = masks->find (mask->second.texture); found != masks->end ()) {
		    picture = &found->second;
		}
	    }

	    std::vector<uint32_t> marked = markedParts (picture, coverages, vertices, indices, ranges, shifts);

	    if (marked.empty ()) {
		continue;
	    }

	    std::vector<uint32_t> clipped = splitByIsland (islandId, vertices, indices, ranges, marked, records);

	    if (clipped.empty ()) {
		continue;
	    }

	    ClipRecord record;
	    const std::string blend = stringField (island, "clippingmaskblendmode");

	    record.id = maskId;
	    record.texture = mask->second.texture;
	    record.flags = (Data::Utils::lowerCase (blend) == "additive" ? 1u : 0u) | (mask->second.invert ? 0xAu : 0u)
		| (mask->second.hide ? 4u : 0u);
	    record.targets = std::move (clipped);
	    record.sources = std::move (marked);
	    records.push_back (std::move (record));
	}

	return records;
    }

    void writeClipRecords (std::vector<uint8_t>& out, const std::vector<ClipRecord>& records) {
	put<uint32_t> (out, static_cast<uint32_t> (records.size ()));

	for (const auto& record : records) {
	    put<uint64_t> (out, record.id);
	    putText (out, record.texture);
	    put<uint32_t> (out, record.flags);

	    for (const auto* list : { &record.targets, &record.sources }) {
		put<uint32_t> (out, static_cast<uint32_t> (list->size ()));

		for (const uint32_t part : *list) {
		    put<uint32_t> (out, part);
		}
	    }
	}
    }

    Channels readChannels (const json& source) {
	Channels channels;

	if (!source.contains ("texturechannels") || !source["texturechannels"].is_object ()) {
	    return channels;
	}

	const json& node = source["texturechannels"];

	channels.material = stringField (node, "material");

	for (const auto& channel : node.value ("channels", json::array ())) {
	    if (!hasInteger (channel, "id") || channel["id"].get<int> () == 0 || !channel.contains ("elements")
		|| !channel["elements"].is_array ()) {
		continue;
	    }

	    std::vector<ChannelElement> elements;

	    for (const auto& element : channel["elements"]) {
		ChannelElement quad;

		quad.flipped = boolField (element, "flipped");
		quad.posX0 = numberOrDefault (element, "posx0", 0.0f);
		quad.posY0 = numberOrDefault (element, "posy0", 0.0f);
		quad.posX1 = numberOrDefault (element, "posx1", 0.0f);
		quad.posY1 = numberOrDefault (element, "posy1", 0.0f);
		quad.uvX0 = numberOrDefault (element, "uvx0", 0.0f);
		quad.uvY0 = numberOrDefault (element, "uvy0", 0.0f);
		quad.uvX1 = numberOrDefault (element, "uvx1", 0.0f);
		quad.uvY1 = numberOrDefault (element, "uvy1", 0.0f);
		elements.push_back (quad);
	    }

	    channels.counterOfId[channel["id"].get<int> ()] = channels.elements.size ();
	    channels.elements.push_back (std::move (elements));
	}

	return channels;
    }

    // the mesh the compiler appends for texture channels: per element four vertices
    // (x, y, 0) with, after the blend index when the puppet is skinned (format bit 0x800000, the channel's counter in
    // the first slot), four floats (u, 1 - v, x / width, 1 - y / height) of the corners (u0, v0) (u1, v0) (u1, v1)
    // (u0, v1), transposed for a flipped element, and the triangles (0 1 2) (0 2 3); mesh flag 2 and the number of
    // groups of four channels after it
    void writeChannelMesh (
	std::vector<uint8_t>& out, const Channels& channels, const std::string& materialPath, bool skinned, int width,
	int height
    ) {
	putText (out, materialPath);
	put<uint32_t> (out, 2);
	put<uint32_t> (out, static_cast<uint32_t> ((channels.count () + 3) / 4));

	for (int k = 0; k < 6; k++) {
	    put<float> (out, 0.0f);
	}

	put<uint32_t> (out, skinned ? 0x800021u : 0x21u);

	std::vector<uint8_t> vertices;
	std::vector<uint16_t> indices;
	uint32_t quad = 0;

	for (size_t channel = 0; channel < channels.count (); channel++) {
	    if (quad + channels.elements[channel].size () > 65536 / 4) {
		refuse ("the texture channels have too many elements");
	    }

	    for (const auto& element : channels.elements[channel]) {
		const float x0 = element.posX0;
		const float y0 = element.posY0;
		const float x1 = element.posX1;
		const float y1 = element.posY1;
		const float cornersX[4] = { x0, x1, x1, x0 };
		const float cornersY[4] = { y0, y0, y1, y1 };
		const float uvX[4] = { element.uvX0, element.flipped ? element.uvX0 : element.uvX1, element.uvX1,
				       element.flipped ? element.uvX1 : element.uvX0 };
		const float uvY[4] = { element.uvY0, element.flipped ? element.uvY1 : element.uvY0, element.uvY1,
				       element.flipped ? element.uvY0 : element.uvY1 };

		for (int corner = 0; corner < 4; corner++) {
		    put<float> (vertices, cornersX[corner]);
		    put<float> (vertices, cornersY[corner]);
		    put<float> (vertices, 0.0f);

		    if (skinned) {
			put<uint32_t> (vertices, static_cast<uint32_t> (channel));
			put<uint32_t> (vertices, 0);
			put<uint32_t> (vertices, 0);
			put<uint32_t> (vertices, 0);
		    }

		    put<float> (vertices, uvX[corner]);
		    put<float> (vertices, 1.0f - uvY[corner]);
		    put<float> (vertices, cornersX[corner] / static_cast<float> (width));
		    put<float> (vertices, 1.0f - cornersY[corner] / static_cast<float> (height));
		}

		for (const uint32_t index : { 0u, 1u, 2u, 0u, 2u, 3u }) {
		    indices.push_back (static_cast<uint16_t> (quad * 4 + index));
		}

		quad++;
	    }
	}

	put<uint32_t> (out, static_cast<uint32_t> (vertices.size ()));
	out.insert (out.end (), vertices.begin (), vertices.end ());
	put<uint32_t> (out, static_cast<uint32_t> (indices.size () * 2));

	for (const uint16_t index : indices) {
	    put<uint16_t> (out, index);
	}

	out.push_back (0);
	out.push_back (0);
	put<uint32_t> (out, 0);
    }

    // the start of the file: the format, the material and the vertex layout (with blend shapes the position becomes a
    // vec4 whose w is the vertex's morph slot, format bit 0x10000 for 0x1)
    void writeMeshHeader (
	std::vector<uint8_t>& out, const json& source, const json& puppet, bool skinning, bool channelMesh,
	uint32_t meshFlags, bool morph, bool weighted, bool shadow, size_t vertexCount
    ) {
	putText (out, "MDLV0026");
	put<uint32_t> (out, skinning ? 0x1800009u : 9u);
	put<uint32_t> (out, 1);
	put<uint32_t> (out, channelMesh ? 2 : 1);
	putText (out, materialPathOf (source, puppet));
	put<uint32_t> (out, meshFlags | (morph ? 0x1000u : 0u));

	for (int k = 0; k < 6; k++) {
	    put<float> (out, 0.0f);
	}

	put<uint32_t> (
	    out,
	    ((weighted ? 0x180000fu : 0xfu) - (morph ? 1u : 0u) + (morph ? 0x10000u : 0u)) | (shadow ? 0x4000000u : 0u)
	);
	put<uint32_t> (
	    out, static_cast<uint32_t> (vertexCount * ((weighted ? 80 : 48) + (morph ? 4 : 0) + (shadow ? 8 : 0)))
	);
    }

    void writeChannelMeshOf (
	std::vector<uint8_t>& out, const json& source, const Channels& channels, bool skinning,
	const PuppetPicture& picture
    ) {
	std::string channelMaterial = channels.material;

	if (channelMaterial.size () < 5 || !channelMaterial.ends_with (".json")) {
	    channelMaterial += ".json";
	}

	writeChannelMesh (
	    out, channels,
	    (source.contains ("materialbasedirectory")
		 ? source["materialbasedirectory"].get<std::string> ()
		 : "materials/models/" + source.value ("materialdirectory", std::string ()))
		+ channelMaterial,
	    skinning, picture.width, picture.height
	);
    }

    // faces whose vertices are all in a source-only island are not drawn, the compiler refuses one that is so in part
    void dropSourceFaces (
	const PuppetAppearances::Groups& groups, const std::vector<Vertex>& vertices, json& faces, json& priorities
    ) {
	if (groups.sourceOnly.empty ()) {
	    return;
	}

	json kept = json::array ();
	json keptPriorities = json::array ();

	for (size_t f = 0; f < faces.size (); f++) {
	    size_t inside = 0;

	    for (const auto& corner : faces[f]) {
		const size_t at = corner.is_number_unsigned () ? corner.get<size_t> () : vertices.size ();

		inside += at < vertices.size () && groups.sourceOnly.contains (vertices[at].island) ? 1 : 0;
	    }

	    if (inside == 3) {
		continue;
	    }

	    if (inside != 0) {
		refuse ("Puppet appearance source geometry shares a face with retained geometry.");
	    }

	    kept.push_back (faces[f]);
	    keptPriorities.push_back (f < priorities.size () ? priorities[f] : json (0));
	}

	faces = std::move (kept);
	priorities = std::move (keptPriorities);
    }

    void checkAppearanceFaces (
	const PuppetAppearances::Groups& groups, const std::vector<Vertex>& vertices,
	const std::vector<std::array<uint16_t, 3>>& faces
    ) {
	std::set<uint64_t> islands;

	for (const Vertex& vertex : vertices) {
	    islands.insert (vertex.island);
	}

	for (const auto& [island, owner] : groups.owners) {
	    if (!islands.contains (island)) {
		refuse ("A puppet appearance references missing shared geometry.");
	    }
	}

	for (const uint64_t island : groups.sourceOnly) {
	    if (!islands.contains (island)) {
		refuse ("A puppet appearance references missing source-only geometry.");
	    }
	}

	for (const auto& face : faces) {
	    if (vertices[face[1]].owner != vertices[face[0]].owner
		|| vertices[face[2]].owner != vertices[face[0]].owner) {
		refuse ("A puppet appearance group shares a face with another part.");
	    }
	}
    }

    // the pieces of the drawings with a mesh of their own that are not the reference: no bone picks them
    std::vector<bool> alternativePieces (
	const PuppetAppearances::Groups& groups, const std::vector<Vertex>& vertices, const std::vector<int>& piece,
	size_t pieceCount
    ) {
	std::vector<bool> alternative (pieceCount, false);

	for (size_t v = 0; v < vertices.size (); v++) {
	    const auto& owner = vertices[v].owner;

	    if (owner.option >= 0 && owner.option != groups.list[static_cast<size_t> (owner.group)].reference) {
		alternative[static_cast<size_t> (piece[v])] = true;
	    }
	}

	return alternative;
    }

    // every drawing of a mesh group hangs on the bone the reference's pieces do, and a vertex nothing weighs goes to
    // the bone of its piece
    void followReference (
	const PuppetAppearances::Groups& groups, std::vector<Vertex>& vertices, const std::vector<int>& piece,
	std::vector<int>& pieceBone, std::vector<std::set<uint32_t>>& pieceSets, std::vector<bool>& skinned
    ) {
	for (size_t place = 0; place < groups.list.size (); place++) {
	    const auto& group = groups.list[place];

	    if (!group.mesh) {
		continue;
	    }

	    const PuppetAppearances::Owner reference { static_cast<int> (place), group.reference };
	    std::optional<int> bone;
	    std::set<uint32_t> set;

	    for (size_t v = 0; v < vertices.size (); v++) {
		if (vertices[v].owner == reference) {
		    const int own = pieceBone[static_cast<size_t> (piece[v])];

		    if (bone && (*bone != own || set != pieceSets[static_cast<size_t> (piece[v])])) {
			refuse (
			    "The reference shapes of mesh appearance part '" + group.name
			    + "' use different reference-pose placements. Use separate parts."
			);
		    }

		    bone = own;
		    set = pieceSets[static_cast<size_t> (piece[v])];
		}
	    }

	    if (!bone) {
		refuse ("A mesh appearance part has no reference geometry.");
	    }

	    for (size_t v = 0; v < vertices.size (); v++) {
		if (vertices[v].owner.group == static_cast<int> (place)) {
		    pieceBone[static_cast<size_t> (piece[v])] = *bone;
		    pieceSets[static_cast<size_t> (piece[v])] = set;
		}
	    }
	}

	for (size_t v = 0; v < vertices.size (); v++) {
	    auto& weights = vertices[v].weights;

	    if (((weights[1] + weights[0]) + weights[2]) + weights[3] <= std::numeric_limits<float>::epsilon ()) {
		vertices[v].indices[0]
		    = static_cast<uint32_t> (std::max (0, pieceBone[static_cast<size_t> (piece[v])]));
		weights[0] = 1.0f;
		skinned[vertices[v].indices[0]] = true;
	    }
	}
    }

    void splitByOwner (
	const std::vector<Vertex>& vertices, const std::vector<uint16_t>& indices, std::vector<FaceRange>& ranges
    ) {
	if (std::ranges::all_of (vertices, [] (const Vertex& vertex) { return vertex.owner.group < 0; })) {
	    return;
	}

	if (ranges.empty ()) {
	    ranges.push_back ({ 0, 0, 0, static_cast<uint32_t> (indices.size ()) });
	}

	std::vector<FaceRange> split;

	for (const FaceRange& range : ranges) {
	    FaceRange run { range.bone, range.priority, range.first, 0 };

	    for (uint32_t at = range.first; at < range.first + range.count; at += 3) {
		if (run.count > 0 && vertices[indices[at]].owner != vertices[indices[run.first]].owner) {
		    split.push_back (run);
		    run = { range.bone, range.priority, at, 0 };
		}

		run.count += 3;
	    }

	    if (run.count > 0) {
		split.push_back (run);
	    }
	}

	ranges = std::move (split);
    }

    // a uv group's mesh once per drawing: the reference uses the vertices as they are, every other drawing gets copies
    // with its place on the picture at the end of the buffer, and each part one range per drawing
    void copyForDrawings (
	const AppearanceShifts& shifts, std::vector<Vertex>& vertices, std::vector<Vec3>& normals,
	std::vector<std::array<float, 4>>& tangents, std::vector<uint32_t>& morphSlot,
	std::vector<std::array<float, 2>>& shadow, std::vector<uint16_t>& indices, std::vector<FaceRange>& ranges,
	std::vector<ClipRecord>& records, std::vector<uint32_t>& owners, std::vector<uint32_t>& copied
    ) {
	const auto& groups = shifts.groups.list;
	const size_t count = vertices.size ();
	std::vector<std::vector<std::map<uint32_t, uint32_t>>> copies (groups.size ());

	for (size_t place = 0; place < groups.size (); place++) {
	    const auto& group = groups[place];

	    copies[place].resize (group.options.size ());

	    if (group.mesh) {
		continue;
	    }

	    for (size_t option = 0; option < group.options.size (); option++) {
		if (option == group.reference) {
		    continue;
		}

		for (size_t v = 0; v < count; v++) {
		    if (vertices[v].owner.group != static_cast<int> (place)) {
			continue;
		    }

		    Vertex copy = vertices[v];
		    const float flipped = 1.0f - copy.v;

		    copy.u = group.options[option].x / shifts.width + copy.u;
		    copy.v = 1.0f - (flipped - group.options[option].y / shifts.height);
		    copies[place][option][static_cast<uint32_t> (v)] = static_cast<uint32_t> (vertices.size ());
		    copied.push_back (static_cast<uint32_t> (v));
		    vertices.push_back (copy);
		    normals.push_back (Vec3 { normals[v] });
		    tangents.push_back (std::array<float, 4> { tangents[v] });

		    if (!morphSlot.empty ()) {
			morphSlot.push_back (uint32_t { morphSlot[v] });
		    }

		    if (!shadow.empty ()) {
			shadow.push_back (std::array<float, 2> { shadow[v] });
		    }
		}
	    }
	}

	if (vertices.size () > 65535) {
	    refuse ("Puppet appearances exceed the supported vertex count.");
	}

	std::vector<uint16_t> newIndices;
	std::vector<FaceRange> newRanges;
	std::vector<std::vector<uint32_t>> becomes (ranges.size ());
	std::vector<std::set<size_t>> drawn (groups.size ());

	for (size_t part = 0; part < ranges.size (); part++) {
	    const FaceRange& range = ranges[part];
	    const PuppetAppearances::Owner owner
		= range.count > 0 ? vertices[indices[range.first]].owner : PuppetAppearances::Owner {};
	    const bool shared = owner.group >= 0 && !groups[static_cast<size_t> (owner.group)].mesh;
	    const size_t times = shared ? groups[static_cast<size_t> (owner.group)].options.size () : 1;

	    for (size_t time = 0; time < times; time++) {
		const size_t option = shared ? time : static_cast<size_t> (std::max (0, owner.option));

		becomes[part].push_back (static_cast<uint32_t> (newRanges.size ()));
		newRanges.push_back (
		    { range.bone, range.priority, static_cast<uint32_t> (newIndices.size ()), range.count }
		);
		owners.push_back (
		    owner.group < 0 ? 0xFFFFFFFFu
				    : static_cast<uint32_t> (owner.group) << 16 | static_cast<uint32_t> (option)
		);

		if (owner.group >= 0) {
		    drawn[static_cast<size_t> (owner.group)].insert (option);
		}

		for (uint32_t at = range.first; at < range.first + range.count; at++) {
		    const uint16_t index = indices[at];
		    const bool moved = shared && option != groups[static_cast<size_t> (owner.group)].reference;

		    newIndices.push_back (
			moved ? static_cast<uint16_t> (copies[static_cast<size_t> (owner.group)][option].at (index))
			      : index
		    );
		}
	    }
	}

	for (size_t place = 0; place < groups.size (); place++) {
	    if (drawn[place].size () != groups[place].options.size ()) {
		refuse ("A puppet appearance has no geometry.");
	    }
	}

	for (ClipRecord& record : records) {
	    for (auto* list : { &record.targets, &record.sources }) {
		std::vector<uint32_t> parts;

		for (const uint32_t part : *list) {
		    parts.insert (parts.end (), becomes[part].begin (), becomes[part].end ());
		}

		*list = std::move (parts);
	    }
	}

	indices = std::move (newIndices);
	ranges = std::move (newRanges);
    }

    // version 26, after the meshes: the model's flags (8 with a puppet's appearances) and a model's mesh groups, none
    // here; then the groups with their drawings, what each part belongs to and which vertex each copy was made from
    void writeModelTail (
	std::vector<uint8_t>& out, bool appearances, const AppearanceShifts& shifts,
	const std::vector<uint32_t>& owners, const std::vector<uint32_t>& copied
    ) {
	put<uint32_t> (out, appearances ? 8u : 0u);
	put<uint32_t> (out, 0);

	if (!appearances) {
	    return;
	}

	put<uint32_t> (out, static_cast<uint32_t> (shifts.groups.list.size ()));

	for (const auto& group : shifts.groups.list) {
	    put<uint64_t> (out, group.id);
	    putText (out, group.name);
	    put<uint32_t> (out, group.mesh ? 1u : 0u);
	    put<uint16_t> (out, group.choice);
	    put<uint16_t> (out, group.reference);
	    put<uint32_t> (out, static_cast<uint32_t> (group.options.size ()));

	    for (const auto& option : group.options) {
		put<uint64_t> (out, option.id);
		putText (out, option.name);

		for (const float value : { option.x / shifts.width, option.y / shifts.height, 1.0f, 1.0f, 0.0f }) {
		    put<float> (out, value);
		}
	    }
	}

	for (const auto* list : { &owners, &copied }) {
	    put<uint32_t> (out, static_cast<uint32_t> (list->size ()));

	    for (const uint32_t value : *list) {
		put<uint32_t> (out, value);
	    }
	}
    }

    std::vector<uint8_t>
    compileMesh (const json& written, const PuppetPicture* picture, LockedMesh* locked, const PuppetMasks* masks) {
	json source = withoutNullKeys (written);
	std::vector<size_t> cutFrom;

	if (source.contains ("puppet")) {
	    source["puppet"] = PuppetSplice::opened (std::move (source["puppet"]), &cutFrom);
	}

	bool automatic = false;
	const json& puppet = checkedPuppet (source, automatic);
	const bool skinning = source.value ("skinning", false);

	std::vector<Bone> bones = readBones (member (puppet, "bones"));

	if (source.value ("version", std::string ()) == "PUED0002") {
	    for (auto& bone : bones) {
		if (bone.constraints.has_value ()) {
		    convertPhysicsFromBefore29 (*bone.constraints);
		}
	    }
	}

	Rig rig = readRig (puppet, bones);
	MeshBuild build;

	build.skinned.assign (bones.size (), false);
	build.bare = automatic;

	for (size_t i = 0; i < bones.size (); i++) {
	    build.positionOfId[bones[i].hasId ? bones[i].id : 0] = static_cast<uint32_t> (i);
	}

	const bool posed = applyReferencePose (puppet, bones);
	const std::vector<glm::mat4> skinWorlds = skinWorldsOf (bones);
	const std::vector<glm::mat4> posedWorlds = posed ? placedWorldsOf (bones) : skinWorlds;
	const json groupList = puppet.value ("appearancegroups", json ());
	const bool appearances = groupList.is_array ();
	const PuppetAppearances::Sheet sheet
	    = appearances && picture != nullptr ? PuppetAppearances::shapesOf (*picture) : PuppetAppearances::Sheet {};
	const PuppetAppearances::Groups groups = PuppetAppearances::read (groupList, sheet);

	// a reference pose moves each target controller as far as it moves the controller's bone, along the
	// controller's own axes (poles stay)
	if (posed) {
	    const std::vector<glm::mat4> placed = placedWorldsOf (bones);

	    for (size_t i = 0; i < bones.size (); i++) {
		bones[i].posedPlace = Vec3 { placed[i][3].x, placed[i][3].y, placed[i][3].z };
	    }

	    for (Controller& controller : rig.controllers) {
		if (controller.type == 0 && controller.bone < bones.size ()) {
		    const Vec3 at = *bones[controller.bone].posedPlace;
		    const glm::vec4& bind = skinWorlds[controller.bone][3];

		    const glm::mat4 own = controllerMatrix (controller);
		    const glm::vec4 rest
			= ((own[0] * (at.x - bind.x) + own[1] * (at.y - bind.y)) + own[2] * (at.z - bind.z)) + own[3];

		    controller.rest = { rest.x, rest.y, rest.z };
		}
	    }
	}

	// the original positions go next to the posed ones in the aux block that vertex offsets use
	build.offsetUsed = posed || groups.hasMeshGroup ();

	if (automatic) {
	    addAutomaticVertices (source, picture, groups, sheet, build);
	    applyExtrusion (puppet, build.vertices);
	    build.bare = !applyWeights (
			     puppet, build.vertices, build.positionOfId, build.skinned, groups, build.automaticFaces
			 )
		&& (!groups.hasMeshGroup () || bones.empty ());
	} else {
	    addPuppetVertices (puppet, groups, build);
	}

	const bool bare = build.bare;
	const std::vector<Vertex>& vertices = build.vertices;

	if (vertices.empty () || vertices.size () > 65535) {
	    refuse ("a mesh needs between 1 and 65535 vertices");
	}

	const std::vector<Expression> expressions = readExpressions (member (puppet, "expressions"));
	auto shapes = puppet.contains ("blendshapes")
	    ? readShapes (puppet["blendshapes"], build.slot, expressions, bones)
	    : std::vector<Shape> {};

	json faceList = automatic ? build.automaticFaces : puppet["faces"];
	json priorityList = member (puppet, "facepriorities");
	std::vector<std::array<uint16_t, 3>> faces;
	std::vector<int> priorities;

	if (!automatic && !groups.list.empty ()) {
	    dropSourceFaces (groups, vertices, faceList, priorityList);
	}

	readFaces (faceList, priorityList, vertices.size (), faces, priorities);

	if (!automatic && !groups.list.empty ()) {
	    checkAppearanceFaces (groups, vertices, faces);
	}

	if (automatic) {
	    cutFrom.clear ();
	}

	const size_t wholeCount = vertices.size () - cutFrom.size ();
	const auto uncut = [&cutFrom, wholeCount] (uint16_t vertex) {
	    return vertex >= wholeCount && vertex - wholeCount < cutFrom.size ()
		? static_cast<uint16_t> (cutFrom[vertex - wholeCount])
		: vertex;
	};
	std::vector<uint16_t> indices;
	std::vector<FaceRange> ranges;
	std::vector<int> piece;
	std::vector<int> pieceBone;
	std::vector<std::set<uint32_t>> pieceSets;
	std::vector<bool> nearestOwned;

	if (bare) {
	    for (const auto& face : faces) {
		indices.insert (indices.end (), face.begin (), face.end ());
	    }
	} else {
	    // the compiler cuts the splice edges open last: the pieces and what their bones weigh are those of the
	    // whole mesh, a copy stays in the piece of the vertex it was cut from
	    std::vector<std::array<uint16_t, 3>> whole = faces;

	    for (auto& face : whole) {
		for (uint16_t& corner : face) {
		    corner = uncut (corner);
		}
	    }

	    const std::vector<Vertex> uncutVertices { vertices.begin (),
						      vertices.end () - static_cast<std::ptrdiff_t> (cutFrom.size ()) };
	    piece = meshPieces (whole, uncutVertices.size ());
	    const auto pieceCount = static_cast<size_t> (*std::max_element (piece.begin (), piece.end ()) + 1);
	    const std::vector<int> hint
		= islandHints (puppet, build.positionOfId, whole, uncutVertices, piece, bones.size ());
	    pieceBone = pieceBones (
		whole, uncutVertices, bones, piece, pieceCount, hint,
		alternativePieces (groups, uncutVertices, piece, pieceCount), pieceSets, nearestOwned
	    );

	    for (const size_t from : cutFrom) {
		piece.push_back (piece[from]);
	    }

	    if (groups.hasMeshGroup ()) {
		followReference (groups, build.vertices, piece, pieceBone, pieceSets, build.skinned);
	    }

	    const std::vector<size_t> leaning = leaningBones (faces, vertices, bones.size (), piece, pieceBone);

	    orderFaces (faces, vertices, priorities, leaning, boneOrder (bones).draw, !automatic, indices, ranges);
	}

	if (!bare || bones.empty ()) {
	    splitByOwner (vertices, indices, ranges);
	}

	// clipping masks reorder the faces of the parts they cut, so the locked copy is taken before
	if (locked != nullptr) {
	    keepLockedMesh (*locked, vertices, indices, bones);
	}

	const AppearanceShifts shifts { groups, static_cast<float> (std::max (1, sheet.width)),
					static_cast<float> (std::max (1, sheet.height)) };
	auto clipRecords
	    = bare ? std::vector<ClipRecord> {} : clippingRecords (puppet, vertices, indices, ranges, masks, shifts);

	// the capsules are fitted to the mesh before anything is cut or split
	std::vector<uint16_t> wholeIndices = indices;

	for (uint16_t& index : wholeIndices) {
	    index = uncut (index);
	}

	const auto poseVertices = [&] {
	    if (bare) {
		return;
	    }

	    // a corner without weight borrows from its face, in the order the faces are written
	    std::vector<std::array<uint16_t, 3>> written;

	    for (size_t i = 0; i + 2 < indices.size (); i += 3) {
		written.push_back ({ indices[i], indices[i + 1], indices[i + 2] });
	    }

	    const std::vector<SkinRest> skinRests = skinRestsOf (skinWorlds, posedWorlds);
	    const auto pose = poseWeights (vertices, written, piece, pieceBone, pieceSets, nearestOwned);

	    for (size_t v = 0; v < build.vertices.size (); v++) {
		if (pieceBone[static_cast<size_t> (piece[v])] != -1) {
		    writeSkinnedPosition (build.vertices[v], skinRests, pose[v]);
		}
	    }
	};
	bool split = false;
	std::vector<std::array<float, 2>> shadow;

	if (!bare && puppet.value ("virtualshadowgeometry", false)) {
	    if (picture == nullptr || picture->width <= 0 || picture->height <= 0) {
		refuse ("virtual shadow geometry needs the picture's size");
	    }

	    if (const auto parts = shadowPartsOf (indices, ranges, vertices.size ())) {
		std::vector<size_t> origin;

		shadow = splitShadowParts (build.vertices, indices, *parts, origin);

		for (size_t v = piece.size (); v < vertices.size (); v++) {
		    piece.push_back (piece[origin[v]]);
		}

		poseVertices ();
		split = true;
		shadowHeights (
		    vertices, *shadowPartsOf (indices, ranges, vertices.size ()), bones, boneOrder (bones).draw, origin,
		    static_cast<float> (std::min (picture->width, picture->height)), groups, shadow
		);
		copyShapesToSplits (shapes, origin);
	    }
	}

	if (!split) {
	    poseVertices ();
	}

	uint32_t nextSlot = 1;
	std::vector<uint32_t> morphSlot = morphSlotsOf (shapes, vertices.size (), nextSlot);

	std::vector<Vec3> normals;
	std::vector<std::array<float, 4>> tangents;

	if (automatic && picture != nullptr) {
	    tangentsOfAutomaticMesh (vertices, indices, picture->height, normals, tangents);
	} else {
	    normalsAndTangents (build.vertices, indices, normals, tangents);
	}

	const Channels channels = readChannels (source);
	const bool channelMesh = !channels.material.empty () && channels.count () > 0;

	if (channelMesh && (picture == nullptr || picture->width <= 0 || picture->height <= 0)) {
	    refuse ("texture channels need the picture's size");
	}

	auto clips = source.contains ("animations") ? readClips (source["animations"], bones, channels, rig)
						    : std::vector<Clip> {};

	for (size_t i = 0; i < clips.size (); i++) {
	    clips[i].selections = PuppetAppearances::readSelections (
		member (source["animations"][i], "appearanceselections"), groups,
		static_cast<uint32_t> (sampleCount (clips[i]))
	    );
	    bakeExpressions (member (source["animations"][i], "expressionchannels"), expressions, shapes, clips[i]);
	}

	std::vector<uint32_t> owners;
	std::vector<uint32_t> copied;

	if (!groups.list.empty ()) {
	    std::vector<uint32_t> slots = morphSlot;

	    copyForDrawings (
		shifts, build.vertices, normals, tangents, slots, shadow, indices, ranges, clipRecords, owners, copied
	    );
	    morphSlot = std::move (slots);
	}

	std::vector<uint8_t> out;

	const bool morph = !shapes.empty ();

	// a bare automatic mesh has no weights even in a skinned puppet
	const bool weighted = skinning && !bare;

	writeMeshHeader (
	    out, source, puppet, skinning, channelMesh,
	    meshFlagsOf (bones, clips) | (fadesWithBones (shapes) ? 0x2000u : 0u), morph, weighted, !shadow.empty (),
	    vertices.size ()
	);

	writeVertexBuffer (out, vertices, normals, tangents, morphSlot, morph, weighted, shadow);

	put<uint32_t> (out, static_cast<uint32_t> (indices.size () * 2));

	for (const uint16_t index : indices) {
	    put<uint16_t> (out, index);
	}

	writeFaceSections (out, vertices, ranges, build.offsetUsed, bare && ranges.empty (), automatic);
	writeClipRecords (out, clipRecords);

	if (channelMesh && picture != nullptr) {
	    writeChannelMeshOf (out, source, channels, skinning, *picture);
	}

	writeModelTail (out, appearances, shifts, owners, copied);

	std::vector<Vertex> fitted { vertices.begin (), vertices.begin () + static_cast<std::ptrdiff_t> (wholeCount) };

	// the capsules of an automatic mesh are those of the flat one, the depth comes after them
	for (Vertex& vertex : fitted) {
	    vertex.position.z = automatic ? 0.0f : vertex.position.z;
	}

	writeBones (
	    out, bones, build.skinned, rig, !clips.empty () || !shapes.empty () || posed, bare,
	    bare ? std::vector<Capsule> {} : fitCapsules (fitted, wholeIndices, bones)
	);

	if (!clips.empty ()) {
	    writeAnimations (out, bones, rig, clips, !shapes.empty () || posed, channelMesh ? channels.count () : 0);
	}

	if (!shapes.empty ()) {
	    writeMorphs (out, shapes, morphSlot, nextSlot - 1, channelMesh, posed);
	}

	if (posed) {
	    writeBindPose (out, bones);
	}

	return out;
    }
}

namespace {
    struct WeightProblem {
	std::vector<std::array<float, 2>> points;
	std::vector<std::array<uint32_t, 3>> faces;
	std::vector<AutoWeightBone> bones;
	std::vector<int> ids;
	// the points where the weights are measured: a drawing with its own mesh lies on the reference then
	std::vector<std::array<float, 2>> measured;
	std::vector<std::array<uint64_t, 2>> drawings;
    };

    std::array<uint64_t, 2> drawingOf (const PuppetAppearances::Groups& groups, const PuppetAppearances::Owner& owner) {
	if (owner.option < 0) {
	    return { 0, 0 };
	}

	const auto& group = groups.list[static_cast<size_t> (owner.group)];

	return { group.id, group.options[static_cast<size_t> (owner.option)].id };
    }

    void automaticPoints (
	const json& puppet, const PuppetPicture& picture, const PuppetAppearances::Groups& groups,
	const PuppetAppearances::Sheet& sheet, WeightProblem& problem
    ) {
	const auto triangles = PuppetAppearances::automaticMesh (picture, meshOptionsOf (puppet), groups, sheet);
	const auto w = static_cast<float> (picture.width), h = static_cast<float> (picture.height);
	std::map<std::tuple<float, float, int, int>, uint32_t> seen;

	for (const auto& [triangle, owner] : triangles) {
	    std::array<uint32_t, 3> face {};

	    for (int corner = 0; corner < 3; corner++) {
		const float x = triangle[corner * 2], y = triangle[corner * 2 + 1];
		const std::tuple key { x, y, owner.group, owner.option };
		auto found = seen.find (key);

		if (found == seen.end ()) {
		    const auto [moveX, moveY] = groups.moveOf (owner);

		    found = seen.emplace (key, static_cast<uint32_t> (problem.points.size ())).first;
		    problem.points.push_back ({ x - w / 2.0f, y - h / 2.0f });
		    problem.measured.push_back ({ x - w / 2.0f + moveX, y - h / 2.0f + moveY });
		    problem.drawings.push_back (drawingOf (groups, owner));
		}

		face[corner] = found->second;
	    }

	    problem.faces.push_back (face);
	}
    }

    void lockedPoints (const json& puppet, const PuppetAppearances::Groups& groups, WeightProblem& problem) {
	for (const auto& vertex : puppet["vertices"]) {
	    const Vec3 at = vec3 (vertex, "position");
	    const auto found = groups.owners.find (numberField<uint64_t> (vertex, "vertexisland", 0));
	    const PuppetAppearances::Owner owner
		= found != groups.owners.end () ? found->second : PuppetAppearances::Owner {};
	    const auto [moveX, moveY] = groups.moveOf (owner);

	    problem.points.push_back ({ at.x, at.y });
	    problem.measured.push_back ({ at.x + moveX, at.y + moveY });
	    problem.drawings.push_back (drawingOf (groups, owner));
	}

	for (const auto& face : member (puppet, "faces")) {
	    const auto& corners = problem.faces.emplace_back (face.get<std::array<uint32_t, 3>> ());

	    if (std::ranges::any_of (corners, [&] (uint32_t corner) { return corner >= problem.points.size (); })) {
		refuse ("a face uses a vertex that does not exist");
	    }
	}
    }

    WeightProblem weightProblem (const json& source, const PuppetPicture& picture) {
	if (picture.alpha == nullptr || picture.width <= 0 || picture.height <= 0) {
	    throw std::runtime_error ("the automatic weights need the picture");
	}

	const json& puppet = source.contains ("puppet") && source["puppet"].is_object () ? source["puppet"] : source;

	if (!puppet.contains ("bones") || !puppet["bones"].is_array () || puppet["bones"].empty ()) {
	    throw std::runtime_error ("the automatic weights need bones");
	}

	const json groupList = puppet.value ("appearancegroups", json ());
	const PuppetAppearances::Sheet sheet
	    = groupList.is_array () ? PuppetAppearances::shapesOf (picture) : PuppetAppearances::Sheet {};
	const PuppetAppearances::Groups groups = PuppetAppearances::read (groupList, sheet);
	WeightProblem problem;

	if (!listField (puppet, "vertices").empty () && !listField (puppet, "faces").empty ()) {
	    lockedPoints (puppet, groups, problem);
	} else {
	    automaticPoints (puppet, picture, groups, sheet, problem);
	}

	int position = 0;

	for (const auto& bone : puppet["bones"]) {
	    AutoWeightBone joint;
	    std::istringstream origin (bone.value ("origin", std::string ("0 0 0")));

	    origin >> joint.x >> joint.y;
	    joint.parent = intField (bone, "parent", -1);
	    problem.ids.push_back (intField (bone, "id", position));
	    problem.bones.push_back (joint);
	    position++;
	}

	return problem;
    }

    json weightSamples (const WeightProblem& problem, const std::vector<AutoWeight>& weights) {
	json samples = json::array ();

	// written like the editor writes them: six decimals at most, trailing zeros dropped
	for (size_t v = 0; v < problem.points.size (); v++) {
	    std::string indices, values;

	    for (int k = 0; k < 4; k++) {
		indices += (k ? " " : "") + std::to_string (problem.ids[static_cast<size_t> (weights[v].bones[k])]);
		values += (k ? " " : "") + compilerNumber (weights[v].weights[k]);
	    }

	    samples.push_back (
		{ { "indices", indices },
		  { "localpos", compilerVector (problem.points[v][0], problem.points[v][1], 0.0f) },
		  { "weights", values } }
	    );

	    if (problem.drawings[v][1] != 0) {
		samples.back ()["group"] = problem.drawings[v][0];
		samples.back ()["appearance"] = problem.drawings[v][1];
	    }
	}

	return samples;
    }

    std::vector<AutoWeight> currentWeights (const json& source, const WeightProblem& problem) {
	const json& puppet = source.contains ("puppet") && source["puppet"].is_object () ? source["puppet"] : source;

	if (!puppet.contains ("weights") || !puppet["weights"].is_array ()
	    || puppet["weights"].size () != problem.points.size ()) {
	    throw std::runtime_error ("the source's weights do not match the mesh of its picture");
	}

	std::vector<AutoWeight> weights;

	for (const auto& sample : puppet["weights"]) {
	    std::istringstream indices (sample.value ("indices", std::string ()));
	    std::istringstream values (sample.value ("weights", std::string ()));
	    AutoWeight weight;

	    for (int k = 0; k < 4; k++) {
		int id = 0;

		indices >> id;
		values >> weight.weights[k];

		const auto found = std::find (problem.ids.begin (), problem.ids.end (), id);

		weight.bones[k] = found == problem.ids.end () ? 0 : static_cast<int> (found - problem.ids.begin ());
	    }

	    weights.push_back (weight);
	}

	return weights;
    }
}

json automaticPuppetWeights (const json& source, const PuppetPicture& picture) {
    const WeightProblem problem = weightProblem (source, picture);

    return weightSamples (problem, automaticWeights (problem.measured, problem.faces, problem.bones));
}

json automaticPuppetWeights (
    const json& source, const PuppetPicture& picture, const std::vector<AutoWeightHint>& hints,
    const std::vector<AutoWeightJoint>& joints, const std::vector<AutoWeightCarry>& carried
) {
    const WeightProblem problem = weightProblem (source, picture);

    return weightSamples (
	problem, automaticWeights (problem.measured, problem.faces, problem.bones, hints, joints, carried)
    );
}

json automaticWeightCase (const json& source, const PuppetPicture& picture) {
    const WeightProblem problem = weightProblem (source, picture);
    const auto weights = automaticWeights (problem.measured, problem.faces, problem.bones);
    json made = { { "points", json::array () },
		  { "faces", json::array () },
		  { "bones", json::array () },
		  { "weights", json::array () } };

    for (const auto& p : problem.measured) {
	made["points"].push_back ({ p[0], p[1] });
    }

    for (const auto& f : problem.faces) {
	made["faces"].push_back ({ f[0], f[1], f[2] });
    }

    for (const auto& b : problem.bones) {
	made["bones"].push_back ({ b.x, b.y, b.parent });
    }

    for (const auto& w : weights) {
	made["weights"].push_back (
	    { w.bones[0], w.bones[1], w.bones[2], w.bones[3], w.weights[0], w.weights[1], w.weights[2], w.weights[3] }
	);
    }

    return made;
}

json smoothPuppetWeights (const json& source, const PuppetPicture& picture) {
    const WeightProblem problem = weightProblem (source, picture);

    return weightSamples (
	problem, smoothWeights (problem.measured, problem.faces, problem.bones, currentWeights (source, problem))
    );
}

json normalizePuppetWeights (const json& source, const PuppetPicture& picture) {
    const WeightProblem problem = weightProblem (source, picture);

    return weightSamples (problem, normalizedWeights (currentWeights (source, problem)));
}

PuppetGeometry puppetGeometry (const json& source, const PuppetPicture& picture) {
    WeightProblem problem = weightProblem (source, picture);

    return { std::move (problem.points), std::move (problem.faces) };
}

PuppetWeightEditor::PuppetWeightEditor (const json& source, const PuppetPicture& picture) {
    const WeightProblem problem = weightProblem (source, picture);

    m_points = problem.points;
    m_faces = problem.faces;
    m_bones = problem.bones;
    m_ids = problem.ids;
    m_measured = problem.measured;
    m_drawings = problem.drawings;

    try {
	m_weights = currentWeights (source, problem);
    } catch (const std::exception&) {
	reset ();
    }
}

float PuppetWeightEditor::weightOf (size_t vertex, size_t bone) const {
    float total = 0.0f;

    for (int k = 0; k < 4; k++) {
	if (static_cast<size_t> (m_weights[vertex].bones[k]) == bone) {
	    total += m_weights[vertex].weights[k];
	}
    }

    return total;
}

void PuppetWeightEditor::reset () { m_weights = automaticWeights (m_measured, m_faces, m_bones); }

void PuppetWeightEditor::smoothAll () { m_weights = smoothWeights (m_measured, m_faces, m_bones, m_weights); }

void PuppetWeightEditor::dab (Brush kind, int bone, const WeightBrush& brush) {
    if (kind == Brush::Smooth) {
	paintSmoothDab (m_weights, m_points, brush);
    } else if (bone >= 0 && static_cast<size_t> (bone) < m_bones.size ()) {
	(kind == Brush::Add ? paintAddDab : paintSubtractDab) (m_weights, m_points, bone, brush);
    }
}

json PuppetWeightEditor::samples () const {
    WeightProblem problem;

    problem.points = m_points;
    problem.faces = m_faces;
    problem.bones = m_bones;
    problem.ids = m_ids;
    problem.measured = m_measured;
    problem.drawings = m_drawings;

    return weightSamples (problem, m_weights);
}

json constraintsFromBefore29 (json constraints) {
    convertPhysicsFromBefore29 (constraints);

    return constraints;
}

size_t vertexIslandCount (const json& locked) {
    if (!locked.contains ("puppet") || !locked["puppet"].is_object () || !locked["puppet"].contains ("vertexislands")
	|| !locked["puppet"]["vertexislands"].is_array ()) {
	return 0;
    }

    return locked["puppet"]["vertexislands"].size ();
}

json clippingMaskedSource (
    json locked, const std::vector<ClippingMaskSpec>& masks, const std::vector<IslandClipping>& islands
) {
    if (vertexIslandCount (locked) == 0) {
	return locked;
    }

    auto& puppet = locked["puppet"];
    json list = json::array ();

    for (size_t k = 0; k < masks.size (); k++) {
	list.push_back (
	    { { "id", static_cast<int> (k) + 1 },
	      { "texture", masks[k].texture },
	      { "invert", masks[k].invert },
	      { "hidemaskgeometry", masks[k].hideGeometry } }
	);
    }

    puppet["clippingmasks"] = list;

    for (size_t i = 0; i < puppet["vertexislands"].size (); i++) {
	auto& island = puppet["vertexislands"][i];
	const IslandClipping assigned = i < islands.size () ? islands[i] : IslandClipping {};

	if (assigned.mask >= 0 && static_cast<size_t> (assigned.mask) < masks.size ()) {
	    island["clippingmaskid"] = assigned.mask + 1;
	    island["clippingmaskblendmode"] = assigned.additive ? "additive" : "normal";
	} else {
	    island.erase ("clippingmaskid");
	    island.erase ("clippingmaskblendmode");
	}
    }

    return locked;
}

namespace {
    // what each vertex island of a locked mesh is to the appearance groups; none of them are known without a mesh
    void assignIslands (
	json& puppet, const std::vector<PuppetAppearances::Owner>& owners, const std::vector<int>& islandOfVertex
    ) {
	if (!puppet.contains ("appearancegroups") || !puppet["appearancegroups"].is_array ()) {
	    return;
	}

	json& groups = puppet["appearancegroups"];

	for (json& group : groups) {
	    group["vertexislands"] = json::array ();
	    group["sourceislands"] = json::array ();

	    for (json& appearance : group["appearances"]) {
		appearance["vertexislands"] = json::array ();
	    }
	}

	std::set<int> assigned;

	for (size_t v = 0; v < owners.size (); v++) {
	    const PuppetAppearances::Owner& owner = owners[v];

	    if (owner.group < 0 || !assigned.insert (islandOfVertex[v]).second) {
		continue;
	    }

	    json& group = groups[static_cast<size_t> (owner.group)];
	    json& holder = owner.option < 0 ? group : group["appearances"][static_cast<size_t> (owner.option)];

	    holder["vertexislands"].push_back (islandOfVertex[v]);
	}
    }
}

json unlockedPuppetSource (json source) {
    if (source.contains ("puppet") && source["puppet"].is_object ()) {
	for (const char* name : { "vertices", "faces", "blendshapes", "expressions", "vertexislands" }) {
	    source["puppet"].erase (name);
	}

	assignIslands (source["puppet"], {}, {});
    }

    return source;
}

json lockedPuppetSource (const json& source, const PuppetPicture& picture) {
    LockedMesh mesh;

    compileMesh (source, &picture, &mesh);

    std::vector<size_t> group (mesh.positions.size ());

    for (size_t i = 0; i < group.size (); i++) {
	group[i] = i;
    }

    auto root = [&group] (size_t x) {
	while (group[x] != x) {
	    group[x] = group[group[x]];
	    x = group[x];
	}

	return x;
    };

    json faces = json::array ();

    for (size_t i = 0; i + 2 < mesh.indices.size (); i += 3) {
	faces.push_back ({ mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2] });
	group[root (mesh.indices[i])] = root (mesh.indices[i + 1]);
	group[root (mesh.indices[i + 1])] = root (mesh.indices[i + 2]);
    }

    std::map<size_t, int> island;
    json islands = json::array ();
    json vertices = json::array ();
    std::vector<int> islandOfVertex;
    char text[96];

    for (size_t v = 0; v < mesh.positions.size (); v++) {
	const size_t piece = root (v);

	if (island.find (piece) == island.end ()) {
	    const int id = 9 + static_cast<int> (island.size ());

	    island[piece] = id;
	    islands.push_back ({ { "clippingmaskid", 0 }, { "id", id }, { "name", "" } });
	}

	islandOfVertex.push_back (island[piece]);

	std::string indices, weights;

	for (int k = 0; k < 4; k++) {
	    indices += (k ? " " : "") + std::to_string (mesh.boneIds[mesh.bones[v][k]]);
	    std::snprintf (text, sizeof (text), "%s%.5f", k ? " " : "", static_cast<double> (mesh.weights[v][k]));
	    weights += text;
	}

	json vertex = { { "id", static_cast<int> (v) + 1 },
			{ "indices", indices },
			{ "offset", "0.00000 0.00000 0.00000" },
			{ "vertexisland", island[piece] },
			{ "weights", weights } };

	vertex["position"] = ObjectTemplates::vector3 (mesh.positions[v].x, mesh.positions[v].y, mesh.positions[v].z);
	vertex["uvs"] = ObjectTemplates::vector2 (mesh.uvs[v][0], mesh.uvs[v][1]);
	vertices.push_back (vertex);
    }

    json locked = source;
    auto& puppet = locked["puppet"];

    puppet["vertices"] = vertices;
    puppet["faces"] = faces;
    puppet["vertexislands"] = islands;
    puppet["vertexuniqueid"] = static_cast<int> (vertices.size ());
    assignIslands (puppet, mesh.owners, islandOfVertex);

    for (const char* name : { "blendshapes", "clippingmasks", "controllers", "expressions" }) {
	puppet[name] = nullptr;
    }

    return locked;
}

namespace PuppetMath {
    glm::mat4 multiply (const glm::mat4& a, const glm::mat4& b) { return multiplyMatrices (a, b); }

    glm::mat4 inverse (const glm::mat4& matrix) { return compilerInverse (matrix); }

    glm::vec4 transform (const glm::mat4& m, const glm::vec4& v) { return transformPoint (m, v); }

    std::array<float, 3> eulerOf (const std::array<float, 9>& m) {
	const auto at = [&m] (int column, int row) { return m[static_cast<size_t> (column) * 3 + row]; };
	const float t1 = Ucrt::atan2f (at (0, 1), at (0, 0));
	const float c2 = std::sqrt (at (1, 2) * at (1, 2) + at (2, 2) * at (2, 2));
	const float t2 = Ucrt::atan2f (-at (0, 2), c2);
	const float s1 = Ucrt::sinf (t1);
	const float c1 = Ucrt::cosf (t1);
	const float t3 = Ucrt::atan2f (s1 * at (2, 0) - c1 * at (2, 1), c1 * at (1, 1) - s1 * at (1, 0));

	return { t3, t2, t1 };
    }

    glm::mat4 eulerMatrix (const glm::vec3& angles, const glm::vec3& origin) {
	const float cz = Ucrt::cosf (angles.z), sz = Ucrt::sinf (angles.z);
	const float cy = Ucrt::cosf (angles.y), sy = Ucrt::sinf (angles.y);
	const float cx = Ucrt::cosf (angles.x), sx = Ucrt::sinf (angles.x);
	const float matrix[16] = { cy * cz,
				   cy * sz,
				   -sy,
				   0,
				   ((sy * cz) * sx) - (cx * sz),
				   ((sy * sz) * sx) + (cx * cz),
				   sx * cy,
				   0,
				   ((cx * cz) * sy) + (sx * sz),
				   ((cx * sz) * sy) - (sx * cz),
				   cx * cy,
				   0,
				   origin.x,
				   origin.y,
				   origin.z,
				   1 };

	return glm::make_mat4 (matrix);
    }

    std::vector<float> sample (const std::vector<Key>& keys, int length) { return bake (keys, length, false, false); }
}

std::string modelBoneConstraints (const std::string& config, const ModelBoneReach& reach) {
    const json own = json::parse (config, nullptr, false);

    if (!own.is_object ()) {
	return "";
    }

    const json given = json::parse (writeCompact (own));

    return physicsTail (own, given, [&] { return modelTailPoint (given, reach); }, {});
}
}
