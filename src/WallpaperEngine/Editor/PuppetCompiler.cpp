#include "PuppetCompiler.h"

#include "AssetJson.h"
#include "AutoMesh.h"
#include "AutoWeights.h"
#include "ByteOut.h"
#include "IkSections.h"
#include "MaskCoverage.h"
#include "NearestSample.h"
#include "ObjectTemplates.h"
#include "PuppetMath.h"
#include "SpacedFloats.h"
#include "UcrtMath.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <charconv>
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
	// where the reference pose puts the bone (its origin without one): the IK lengths and directions are measured
	// there
	std::optional<Vec3> posedPlace;
	// 3x3 rotation, column vector convention (v' = R v)
	std::array<std::array<float, 3>, 3> rotation {};
    };

    struct Controller {
	uint32_t bone = 0;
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
	const float cz = std::cos (angles.z), sz = std::sin (angles.z);
	const float cy = std::cos (angles.y), sy = std::sin (angles.y);
	const float cx = std::cos (angles.x), sx = std::sin (angles.x);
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
	    const float i1 = 1.0f / length (e1);
	    const float i2 = 1.0f / length (e2);
	    const Vec3 u = scale (e1, i1);
	    const Vec3 v = scale (e2, i2);
	    const Vec3 cross = { v.z * u.y - v.y * u.z, v.x * u.z - v.z * u.x, v.y * u.x - v.x * u.y };
	    const float inverse = 1.0f / length (cross);
	    const Vec3 n = scale (cross, inverse);

	    for (const size_t k : { a, b, c }) {
		normals[k].x += n.x;
		normals[k].y += n.y;
		normals[k].z += n.z;
	    }
	}

	// normalised once for the tangents' orthogonalisation; the stored normals are normalised once more (which
	// matters in the last bit)
	for (auto& n : normals) {
	    n = scale (n, 1.0f / length (n));
	}

	const std::vector<Vec3> unitNormals = normals;

	std::vector<Vec3> tangent (count), bitangent (count);

	for (size_t t = 0; t + 2 < indices.size (); t += 3) {
	    const size_t a = indices[t], b = indices[t + 1], c = indices[t + 2];
	    const Vec3 e1 = sub (vertices[b].position, vertices[a].position);
	    const Vec3 e2 = sub (vertices[c].position, vertices[a].position);
	    const float v15 = vertices[a].tangentV - vertices[c].tangentV;
	    const float v17 = vertices[a].tangentV - vertices[b].tangentV;
	    const float v16 = vertices[b].u - vertices[a].u;
	    const float v18 = vertices[c].u - vertices[a].u;
	    const float r = 1.0f / (v15 * v16 - v17 * v18);
	    const Vec3 tan
		= { (v15 * e1.x - v17 * e2.x) * r, (v15 * e1.y - v17 * e2.y) * r, (v15 * e1.z - v17 * e2.z) * r };
	    const Vec3 bit
		= { (v16 * e2.x - v18 * e1.x) * r, (v16 * e2.y - v18 * e1.y) * r, (v16 * e2.z - v18 * e1.z) * r };

	    for (const size_t k : { a, b, c }) {
		tangent[k].x += tan.x;
		tangent[k].y += tan.y;
		tangent[k].z += tan.z;
		bitangent[k].x += bit.x;
		bitangent[k].y += bit.y;
		bitangent[k].z += bit.z;
	    }
	}

	for (auto* list : { &tangent, &bitangent }) {
	    for (auto& v : *list) {
		v = scale (v, 1.0f / length (v));
	    }
	}

	tangents.assign (count, {});

	for (size_t k = 0; k < count; k++) {
	    const Vec3& n = unitNormals[k];

	    for (auto* list : { &tangent, &bitangent }) {
		Vec3& v = (*list)[k];
		const float d = (n.y * v.y + v.x * n.x) + n.z * v.z;

		v = { v.x - n.x * d, v.y - n.y * d, v.z - n.z * d };
		v = scale (v, 1.0f / length (v));
		v = scale (v, 1.0f / length (v));
	    }

	    const Vec3& t = tangent[k];
	    const Vec3& b = bitangent[k];
	    const float handed
		= ((n.z * t.x - t.z * n.x) * b.y + (t.z * n.y - t.y * n.z) * b.x) + (t.y * n.x - n.y * t.x) * b.z;

	    tangents[k] = { t.x, t.y, t.z, handed >= 0.0f ? 1.0f : -1.0f };
	}

	for (auto& n : normals) {
	    n = scale (n, 1.0f / length (n));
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

	    if (entry.contains ("blendrules") && entry["blendrules"].is_array ()) {
		bone.blendRules = readBlendRules (entry["blendrules"]);
	    }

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
	    if (bone.parent >= static_cast<int> (bones.size ())) {
		refuse ("bone '" + bone.name + "' has a parent that does not exist");
	    }
	}

	return bones;
    }

    uint32_t boneIndex (const json& value, size_t count, const char* what) {
	if (!value.is_number_integer () || value.get<int64_t> () < 0
	    || value.get<int64_t> () >= static_cast<int64_t> (count)) {
	    refuse (std::string (what) + " names a bone that does not exist");
	}

	return value.get<uint32_t> ();
    }

    // controllers and iksets name bones by their position in the list, like the compiler does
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

	    controller.bone = boneIndex (entry["id"], boneCount, "a controller");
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

    float handle (const json& key, const char* side, const char* axis) {
	const auto found = key.find (side);

	if (found == key.end () || !found->is_object () || !found->value ("enabled", false)) {
	    return 0.0f;
	}

	return found->value (axis, 0.0f);
    }

    std::vector<Key> readKeys (const json& list) {
	std::vector<Key> keys;

	for (const auto& entry : list) {
	    checkKeys (entry, { "frame", "value", "back", "front", "step" }, "a keyframe");

	    Key key;

	    key.frame = entry.value ("frame", 0);
	    key.value = entry.value ("value", 0.0f);
	    key.step = entry.value ("step", false);
	    key.backX = handle (entry, "back", "x");
	    key.backY = handle (entry, "back", "y");
	    key.frontX = handle (entry, "front", "x");
	    key.frontY = handle (entry, "front", "y");
	    keys.push_back (key);
	}

	std::stable_sort (keys.begin (), keys.end (), [] (const Key& a, const Key& b) { return a.frame < b.frame; });

	return keys;
    }

    // the value between two keys: a cubic Bezier through their handles, its x solved against the frame by the
    // compiler's bisection: the step starts at 0.999 and halves, the loop ends within 0.01 of the
    // frame, so the curve is only reproduced to about 1e-3, as in the original
    float between (const Key& a, const Key& b, int frame) {
	const float half = static_cast<float> (b.frame - a.frame) * 0.5f;
	const float p1 = half * a.frontX + static_cast<float> (a.frame);
	const float p2 = half * b.backX + static_cast<float> (b.frame);
	const auto target = static_cast<float> (frame);
	auto t = static_cast<float> ((frame - a.frame) / (b.frame - a.frame));
	float step = 0.99900001f;

	for (int i = 0; i < 1000; i++) {
	    const float u = 1.0f - t;
	    const float x = (p1 * (((u * 3.0f) * u) * t) + ((u * u) * u) * static_cast<float> (a.frame))
		+ (((u * 3.0f) * t) * t) * p2 + ((t * t) * t) * static_cast<float> (b.frame);

	    if (std::fabs (x - target) < 0.01f) {
		break;
	    }

	    step *= 0.5f;
	    t = x <= target ? t + step : t - step;
	}

	t = std::max (std::min (t, 1.0f), 0.0f);

	const float u = 1.0f - t;
	const float y1 = a.value + a.frontY;
	const float y2 = b.value + b.backY;

	return (y1 * (((u * 3.0f) * u) * t) + ((u * u) * u) * a.value) + y2 * (((u * 3.0f) * t) * t)
	    + ((t * t) * t) * b.value;
    }

    // `length + 1` samples of one channel component. A looping clip gets a closing key one frame after the last sample
    // with the first key's value (its incoming handle is the first key's outgoing one, mirrored), keys past it are
    // dropped, and sample 0 is the value of the last sample (transform channels only)
    std::vector<float> bake (std::vector<Key> keys, int length, bool loop, bool copyFirst = true) {
	std::vector<float> out (static_cast<size_t> (length) + 1, 0.0f);

	if (keys.empty ()) {
	    return out;
	}

	if (loop) {
	    const int closing = length + 1;

	    while (!keys.empty () && keys.back ().frame > closing) {
		keys.pop_back ();
	    }

	    if (keys.empty ()) {
		return out;
	    }

	    const Key first = keys.front ();

	    if (keys.size () < 2 || keys.back ().frame != closing) {
		Key key;

		key.frame = closing;
		key.frontX = 0.0f;
		keys.push_back (key);
	    }

	    keys.back ().value = first.value;
	    keys.back ().backX = -first.frontX;
	    keys.back ().backY = -first.frontY;
	}

	for (int frame = 0; frame <= length; frame++) {
	    float value = keys.front ().value;

	    if (frame > keys.front ().frame) {
		value = keys.back ().value;

		if (frame < keys.back ().frame) {
		    for (size_t i = 1; i < keys.size (); i++) {
			if (keys[i - 1].frame <= frame && frame < keys[i].frame) {
			    value = keys[i - 1].frame == frame || keys[i].step ? keys[i - 1].value
									       : between (keys[i - 1], keys[i], frame);
			    break;
			}
		    }
		}
	    }

	    out[frame] = value;
	}

	if (loop && copyFirst) {
	    out[0] = out[length];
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

    // The trailing JSON of a bone with `constraints`: the user's keys (not preset, presetresponsiveness and layout)
    // next to A float as the shortest decimal that reads back as that float, kept as a double so the JSON dump prints
    // it the same way (the compiler writes its float limits like that, 2.9415927)
    json floatNumber (float value) {
	char text[32];
	const auto end = std::to_chars (text, text + sizeof (text), value).ptr;

	return json (std::strtod (std::string (text, end).c_str (), nullptr));
    }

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

	const float low = numberField (given, "ikrminl", numberField (given, "ikrmin", 0.0f));
	const float high = numberField (given, "ikrmaxl", numberField (given, "ikrmax", 0.0f));

	const Bone& parent = bones[bone.parent];
	const glm::mat4 parentWorld = worldOf (parent);
	const float dx = bone.origin.x - parent.origin.x, dy = bone.origin.y - parent.origin.y,
		    dz = bone.origin.z - parent.origin.z;
	const float inverse = 1.0f / std::sqrt ((dx * dx + dy * dy) + dz * dz);
	const float nx = dx * inverse, ny = dy * inverse, nz = dz * inverse;
	const float zx = parentWorld[2][0] + 0.0f, zy = parentWorld[2][1] + 0.0f, zz = parentWorld[2][2] + 0.0f;
	const Vec3& tip = bones[child].origin;
	const float side
	    = (((zz * nx - zx * nz) * (tip.y - bone.origin.y) + (zy * nz - zz * ny) * (tip.x - bone.origin.x))
	       + (zx * ny - zy * nx) * (tip.z - bone.origin.z));
	const auto [min, max] = Ik::ikceLimits (low, high, side);

	result["ikrminl"] = floatNumber (min);
	result["ikrmaxl"] = floatNumber (max);
    }

    std::vector<glm::mat4> skinWorldsOf (const std::vector<Bone>& bones, bool posed = false);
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

    // the defaults a bone always gets (a, lamax, lamin, rax, ray, raz, s as null, tm 10.0, tp). `tp` is where the
    // bone's tail is: the direction to its farthest child in the bone's own frame (+x for none or several), turned
    // by the rotation that takes the x axis onto the bone's `a` axis and as long as `s` (else the distance to the
    // farthest child, else 100). A bone without a string `a` reuses the unscaled direction the bone before it ended
    // with (`carry`, state of the compiler's loop over the bones: this is what made the old rule fit only chains
    // whose axes are the default). A user `tp` is ignored and so is a `tm` that is not a positive number
    // the keys the compiler reads are there as null, and the limit angles the editor writes as the z component of the
    // three axes the bone may turn about move into the slots of the enabled axes
    void nullKeysAndLimits (json& result) {
	for (const char* key : { "a", "lamax", "lamin", "rax", "ray", "raz", "s" }) {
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
		result["lamin"] = ObjectTemplates::vector3 (x ? low : 0.0f, y ? low : 0.0f, z ? low : 0.0f);
		result["lamax"] = ObjectTemplates::vector3 (x ? high : 0.0f, y ? high : 0.0f, z ? high : 0.0f);
	    }
	}
    }

    void toleranceOf (json& result) {
	result["tm"] = numberField<double> (result, "tm", 10.0);

	if (static_cast<float> (result["tm"].get<double> ()) <= 0.0f) {
	    result["tm"] = 10.0;
	}
    }

    // the direction of the bone's tail in its own frame, times the scale (`s`, else the longest child distance, else
    // 100)
    std::string
    tailPoint (const json& given, const Vec3* childOffset, float longest, bool several, std::array<float, 3>& carry) {
	auto scale = numberField<float> (given, "s", 0.0f);
	std::array<float, 3> axis = carry;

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

	axis = { again1 * axis[0], again1 * axis[1], again1 * axis[2] };

	std::array<float, 3> direction = { 1.0f, 0.0f, 0.0f };

	if (!several && childOffset != nullptr && longest != 0.0f) {
	    const float norm = std::sqrt (
		(childOffset->y * childOffset->y + childOffset->x * childOffset->x) + childOffset->z * childOffset->z
	    );
	    const auto inverse = static_cast<float> (1.0 / norm);

	    direction = { childOffset->x * inverse, childOffset->y * inverse, childOffset->z * inverse };
	}

	if (scale == 0.0f) {
	    scale = longest;
	}

	if (scale <= 0.0f) {
	    scale = 100.0f;
	}

	const auto turn = rotationFromX (axis);

	carry = {
	    ((turn[0][0] * direction[0] + turn[1][0] * direction[1]) + turn[2][0] * direction[2]) + 0.0f,
	    ((turn[0][1] * direction[0] + turn[1][1] * direction[1]) + turn[2][1] * direction[2]) + 0.0f,
	    ((turn[0][2] * direction[0] + turn[1][2] * direction[1]) + turn[2][2] * direction[2]) + 0.0f,
	};

	// the Windows runtime writes a NaN as nan, -nan or -nan(ind) (the indefinite one an invalid operation makes)
	const auto fixed = [] (float value) {
	    if (std::isnan (value)) {
		const auto bits = std::bit_cast<uint32_t> (value);

		return std::string (bits == 0xFFC00000u ? "-nan(ind)" : ((bits >> 31) != 0 ? "-nan" : "nan"));
	    }

	    char text[200];

	    std::snprintf (text, sizeof (text), "%.5f", static_cast<double> (value));

	    return std::string (text);
	};

	return fixed (carry[0] * scale) + " " + fixed (carry[1] * scale) + " " + fixed (carry[2] * scale);
    }

    // the rest of the compiler's per bone constraint text: the nulls for
    // the keys it reads, the limit angles moved into the enabled axes, `tm`, `beforeTail` (what only puppets do) and
    // `tp`
    std::string physicsTail (
	json result, const json& given, const Vec3* childOffset, float longest, bool several,
	std::array<float, 3>& carry, const std::function<void (json&)>& beforeTail
    ) {
	nullKeysAndLimits (result);
	toleranceOf (result);

	if (beforeTail) {
	    beforeTail (result);
	}

	result["tp"] = tailPoint (given, childOffset, longest, several, carry);

	return result.dump ();
    }

    std::string physicsOf (
	const std::vector<Bone>& bones, size_t index, const Vec3* childOffset, float longest, bool several,
	std::array<float, 3>& carry
    ) {
	json result = json::object ();

	const json& given = *bones[index].constraints;
	const bool ikse = boolField (given, "ikse");
	const bool rope = !ikse && hasString (given, "ikm") && given["ikm"].get<std::string> () == "rope";

	// ikm is never kept, ikfe only for a rope bone (parser at WE line 4347)
	for (const auto& [key, value] : given.items ()) {
	    if (key != "preset" && key != "presetresponsiveness" && key != "layout" && key != "tp" && key != "ikm"
		&& (key != "ikfe" || rope)) {
		result[key] = value;
	    }
	}

	return physicsTail (std::move (result), given, childOffset, longest, several, carry, [&] (json& value) {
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

	for (const Controller& controller : rig.controllers) {
	    controllers.push_back ({ controller.bone, controller.type });
	}

	const auto place = [&bones] (size_t i) { return bones[i].posedPlace.value_or (bones[i].origin); };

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
    std::vector<std::vector<Vec3>> carriedVertices (const std::vector<Vertex>& vertices, const size_t boneCount) {
	std::vector<std::vector<Vec3>> carried (boneCount);

	for (const Vertex& vertex : vertices) {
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

	const glm::mat4 toBone = glm::inverse (worldOf (bone));

	for (const Vec3& p : carried) {
	    const glm::vec4 local = toBone * glm::vec4 (p.x, p.y, p.z, 1.0f);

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
	const float angle = std::atan2 (turned.direction.y, turned.direction.x);
	const glm::mat4 matrix = glm::rotate (glm::mat4 (1.0f), angle, glm::vec3 (0.0f, 0.0f, 1.0f))
	    * glm::translate (glm::mat4 (1.0f), centre);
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
    std::vector<Capsule> fitCapsules (const std::vector<Vertex>& vertices, const std::vector<Bone>& bones) {
	const auto carried = carriedVertices (vertices, bones.size ());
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
	std::array<float, 3> carry = { 0.0f, 0.0f, 0.0f };
	const std::vector<glm::mat4> worlds = skinWorldsOf (bones);

	for (size_t i = 0; i < bones.size (); i++) {
	    const Bone& bone = bones[i];
	    const Bone* parent = bone.parent >= 0 ? &bones[bone.parent] : nullptr;

	    putText (out, bone.name);
	    // bit 0: some vertex has a weight on this bone, bit 1: the bone is a joint of an ik chain
	    put<uint32_t> (out, (skinned[i] ? 1u : 0u) | (joint[i] ? 2u : 0u));
	    put<int32_t> (out, bone.parent);
	    put<uint32_t> (out, 64);

	    // local = inverse (parent world) * world, written row by row for row vectors (glm keeps columns); in the
	    // reference pose the bone's pose matrix follows it
	    glm::mat4 local = parent != nullptr ? glm::inverse (worldOf (*parent)) * worldOf (bone) : worldOf (bone);

	    if (bone.pose) {
		local = multiplyMatrices (local, *bone.pose);
	    }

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
		    out,
		    physicsOf (
			bones, i, children.size () == 1 ? &offset : nullptr, longest, children.size () > 1, carry
		    )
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

    struct Rest {
	Vec3 origin;
	Vec3 angles;
    };

    // a bone's rest pose in its parent's space as the MDLA tracks hold it: the bone matrix's translation and the Euler
    // angles minus the parent's (component by component, as the compiler does)
    Rest restOf (const std::vector<Bone>& bones, size_t index) {
	const Bone& bone = bones[index];
	const Bone* parent = bone.parent >= 0 ? &bones[bone.parent] : nullptr;
	const glm::mat4 local = parent != nullptr ? glm::inverse (worldOf (*parent)) * worldOf (bone) : worldOf (bone);

	Vec3 angles = parent != nullptr ? Vec3 { bone.angles.x - parent->angles.x, bone.angles.y - parent->angles.y,
						 bone.angles.z - parent->angles.z }
					: bone.angles;

	// the compiler gets the angles back from the matrix, a zero y comes out as minus zero
	if (angles.y == 0.0f) {
	    angles.y = -0.0f;
	}

	return { { local[3][0], local[3][1], local[3][2] }, angles };
    }

    struct Clip {
	int id = 0;
	std::string name;
	std::string mode;
	float fps = 30.0f;
	int length = 1;
	bool loop = false;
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
    };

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

    void readBoneTrack (const json& track, Clip& clip, const std::map<int, uint32_t>& positionOfId) {
	checkKeys (
	    track, { "id", "origin", "angles", "scale", "alpha", "priorityoffset", "enabled" }, "an animation's bone"
	);

	const auto found = positionOfId.find (track.value ("id", 0));

	if (found == positionOfId.end ()) {
	    refuse ("an animation names a bone id that does not exist");
	}

	const size_t bone = found->second;
	const char* names[3] = { "origin", "angles", "scale" };

	clip.animated[bone] = true;
	clip.disabled[bone] = !track.value ("enabled", true);

	if (track.contains ("alpha")) {
	    clip.alpha[bone] = readKeys (track["alpha"]);
	}

	if (track.contains ("priorityoffset")) {
	    clip.offset[bone] = readKeys (track["priorityoffset"]);
	}

	for (int channel = 0; channel < 3; channel++) {
	    readComponents (track, names[channel], clip.channels[bone][channel]);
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

	    const int64_t id = numberField<int64_t> (track, "id", 0);
	    const double type = track["type"].get<double> ();

	    for (size_t k = 0; k < rig.controllers.size (); k++) {
		if (static_cast<int64_t> (rig.controllers[k].bone) != id
		    || static_cast<double> (rig.controllers[k].type) != type) {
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

	    const int64_t id = numberField<int64_t> (track, "id", 0);
	    const int64_t target = numberField<int64_t> (track, "target", 0);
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

		out.keys = track.contains ("animation") && track["animation"].is_array ()
		    ? readKeys (track["animation"])
		    : std::vector<Key> {};

		break;
	    }
	}
    }

    void readClipEvents (const json& entry, Clip& clip) {
	for (const auto& event : entry.value ("events", json::array ())) {
	    if (!event.is_object () || !event.contains ("frame")) {
		refuse ("an event needs a frame");
	    }

	    clip.events.emplace_back (event["frame"].get<float> () * (1.0f / clip.fps), event.dump ());
	}
    }

    Clip readClip (
	const json& entry, const std::vector<Bone>& bones, const std::map<int, uint32_t>& positionOfId,
	const Channels& channels, const Rig& rig, const std::vector<RuleRecord>& records
    ) {
	checkKeys (
	    entry,
	    { "id", "name", "mode", "wraploop", "fps", "length", "bones", "smoothing", "stiffness", "events",
	      "texturechannels", "controllers", "blendrules" },
	    "an animation"
	);

	Clip clip;

	clip.id = entry.value ("id", 0);
	clip.name = entry.value ("name", std::string ());
	clip.mode = entry.value ("mode", std::string ());
	clip.fps = entry.value ("fps", 30.0f);
	clip.length = entry.value ("length", 1);
	clip.loop = clip.mode == "loop" && entry.value ("wraploop", false);
	clip.channels.resize (bones.size ());
	clip.animated.assign (bones.size (), false);
	clip.disabled.assign (bones.size (), false);
	clip.alpha.resize (bones.size ());
	clip.offset.resize (bones.size ());

	if (clip.fps <= 0.0f || clip.length < 1) {
	    refuse ("an animation needs fps above 0 and a length of at least 1 frame");
	}

	if (entry.value ("smoothing", 0.0) != 0.0 || entry.value ("stiffness", 1.0) != 1.0) {
	    refuse ("smoothing and stiffness are not supported yet");
	}

	for (const auto& track : member (entry, "bones")) {
	    readBoneTrack (track, clip, positionOfId);
	}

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

    std::vector<Clip> readClips (
	const json& list, const std::vector<Bone>& bones, const std::map<int, uint32_t>& positionOfId,
	const Channels& channels, const Rig& rig
    ) {
	if (!list.is_array ()) {
	    refuse ("animations has to be a list");
	}

	const std::vector<RuleRecord> records = blendRecords (bones);
	std::vector<Clip> clips;

	for (const auto& entry : list) {
	    clips.push_back (readClip (entry, bones, positionOfId, channels, rig, records));
	}

	return clips;
    }

    // a bone with a reference pose: a clip that leaves it out holds it at local * pose, one that animates it adds the
    // pose's translation and angles to the components it has no keys for
    void
    writePosedBoneTrack (std::vector<uint8_t>& out, const std::vector<Bone>& bones, size_t bone, const Clip& clip) {
	// the compiler's own local matrix (its inverse of the parent's world times the bone's), read back for the base
	const int parent = bones[bone].parent;
	const glm::mat4 local = parent >= 0
	    ? multiplyMatrices (compilerInverse (worldOf (bones[static_cast<size_t> (parent)])), worldOf (bones[bone]))
	    : worldOf (bones[bone]);
	const std::array<float, 3> localAngles = PuppetMath::eulerOf (local);
	const glm::mat4& pose = *bones[bone].pose;
	const glm::mat4 posedLocal = multiplyMatrices (localOf (bones, bone), pose);
	const std::array<float, 3> posedAngles = PuppetMath::eulerOf (posedLocal);
	const std::array<float, 3> poseAngles = PuppetMath::eulerOf (pose);
	const float base[2][3]
	    = { { local[3].x, local[3].y, local[3].z }, { localAngles[0], localAngles[1], localAngles[2] } };
	const float shift[2][3]
	    = { { pose[3].x, pose[3].y, pose[3].z }, { poseAngles[0], poseAngles[1], poseAngles[2] } };
	const float held[2][3] = { { posedLocal[3].x, posedLocal[3].y, posedLocal[3].z },
				   { posedAngles[0], posedAngles[1], posedAngles[2] } };
	std::vector<float> samples[3][3];
	bool keyed[3] = { false, false, false };

	for (int channel = 0; channel < 3; channel++) {
	    for (int component = 0; component < 3; component++) {
		const auto& keys = clip.channels[bone][channel][component];

		if (!keys.empty ()) {
		    samples[channel][component] = bake (keys, clip.length, clip.loop);
		    keyed[channel] = true;
		}
	    }
	}

	// in a channel with keys the compiler gives a component without any the default's x for c0 and c1 and its z for
	// c2 (the compiler hands c1 the first component too); a channel without keys takes the default as it is
	const auto fallback
	    = [&keyed] (int channel, int component) { return keyed[channel] && component == 1 ? 0 : component; };

	put<uint32_t> (out, clip.disabled[bone] ? 1 : 0);
	put<uint32_t> (out, static_cast<uint32_t> ((clip.length + 1) * 36));

	for (int frame = 0; frame <= clip.length; frame++) {
	    for (int channel = 0; channel < 3; channel++) {
		for (int component = 0; component < 3; component++) {
		    const auto& values = samples[channel][component];
		    float value = 1.0f;

		    if (!clip.animated[bone]) {
			value = channel == 2 ? 1.0f : held[channel][component];
		    } else if (channel == 2) {
			value = values.empty () ? 1.0f : values[frame];
		    } else {
			value = base[channel][component]
			    + (values.empty () ? shift[channel][fallback (channel, component)] : values[frame]);
		    }

		    put<float> (out, value);
		}
	    }
	}
    }

    void writeBoneTracks (std::vector<uint8_t>& out, const std::vector<Bone>& bones, const Clip& clip) {
	for (size_t bone = 0; bone < bones.size (); bone++) {
	    if (bones[bone].pose) {
		writePosedBoneTrack (out, bones, bone, clip);
		continue;
	    }

	    const Rest rest = restOf (bones, bone);
	    const float base[3][3] = { { rest.origin.x, rest.origin.y, rest.origin.z },
				       { rest.angles.x, rest.angles.y, rest.angles.z },
				       { 0.0f, 0.0f, 0.0f } };
	    std::vector<float> samples[3][3];
	    bool channelKeyed[3] = { false, false, false };

	    for (int channel = 0; channel < 3; channel++) {
		for (int component = 0; component < 3; component++) {
		    const auto& keys = clip.channels[bone][channel][component];

		    if (!keys.empty ()) {
			samples[channel][component] = bake (keys, clip.length, clip.loop);
			channelKeyed[channel] = true;
		    }
		}
	    }

	    put<uint32_t> (out, clip.disabled[bone] ? 1 : 0);
	    put<uint32_t> (out, static_cast<uint32_t> ((clip.length + 1) * 36));

	    for (int frame = 0; frame <= clip.length; frame++) {
		for (int channel = 0; channel < 3; channel++) {
		    for (int component = 0; component < 3; component++) {
			const auto& values = samples[channel][component];
			float value = channel == 2 ? 1.0f : base[channel][component];

			if (!values.empty ()) {
			    value = channel == 2 ? values[frame] : base[channel][component] + values[frame];
			} else if (channelKeyed[channel] && channel != 2) {
			    // a channel with keys adds 0 for its other components (which turns a minus zero into a
			    // zero)
			    value = base[channel][component] + 0.0f;
			}

			put<float> (out, value);
		    }
		}
	    }
	}
    }

    // alpha and priority offset tracks: a bone without keys takes its parent's samples, a root the default (1
    // for alpha, 0)
    void writeInheritedTracks (
	std::vector<uint8_t>& out, const std::vector<Bone>& bones, const Clip& clip,
	const std::vector<std::vector<Key>>& keys, float fallback
    ) {
	std::vector<std::vector<float>> samples (bones.size ());
	std::vector<bool> done (bones.size (), false);
	bool any = false;

	for (const auto& list : keys) {
	    any = any || !list.empty ();
	}

	if (!any) {
	    out.push_back (0);
	    return;
	}

	const std::function<const std::vector<float>&(size_t)> resolve
	    = [&] (size_t bone) -> const std::vector<float>& {
	    if (!done[bone]) {
		done[bone] = true;

		if (!keys[bone].empty ()) {
		    samples[bone] = bake (keys[bone], clip.length, clip.loop, false);
		} else if (bones[bone].parent >= 0) {
		    samples[bone] = resolve (static_cast<size_t> (bones[bone].parent));
		} else {
		    samples[bone].assign (static_cast<size_t> (clip.length) + 1, fallback);
		}
	    }

	    return samples[bone];
	};

	out.push_back (1);

	for (size_t bone = 0; bone < bones.size (); bone++) {
	    const auto& values = resolve (bone);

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
			samples[channel][component] = bake (track.keys[channel][component], clip.length, clip.loop);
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
	    put<uint32_t> (out, static_cast<uint32_t> ((clip.length + 1) * 36));

	    for (int frame = 0; frame <= clip.length; frame++) {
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

    // MDLA0006: clips of baked per frame tracks (origin, angles, scale per bone and frame, `length + 1` frames); a
    // keyed component adds to the rest value for origin and angles and stands for the scale
    void writeAnimations (
	std::vector<uint8_t>& out, const std::vector<Bone>& bones, const Rig& rig, const std::vector<Clip>& clips,
	bool sectionFollows, size_t channelCount = 0
    ) {
	putText (out, "MDLA0006");

	const size_t nextAt = out.size ();

	put<uint32_t> (out, 0);
	put<uint32_t> (out, static_cast<uint32_t> (clips.size ()));

	for (const auto& clip : clips) {
	    put<uint32_t> (out, static_cast<uint32_t> (clip.id));
	    put<uint32_t> (out, 0);
	    putText (out, clip.name);
	    putText (out, clip.mode);
	    put<float> (out, clip.fps);
	    put<uint32_t> (out, static_cast<uint32_t> (clip.length));
	    put<uint32_t> (out, 0);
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

	    writeInheritedTracks (out, bones, clip, clip.alpha, 1.0f);

	    out.push_back (0);

	    for (int i = 0; i < 24; i++) {
		out.push_back (0);
	    }

	    writeInheritedTracks (out, bones, clip, clip.offset, 0.0f);

	    put<uint32_t> (out, static_cast<uint32_t> (clip.events.size ()));

	    for (const auto& [time, text] : clip.events) {
		put<float> (out, time);
		putText (out, text);
	    }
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
    };

    // Blend shapes: only those with `scriptaccess` are written (the compiler also takes shapes an expression uses,
    // which is not supported). A vertex of a shape needs `id`, `offset` and `alpha`
    std::vector<Shape> readShapes (const json& list, const std::map<int, uint16_t>& slot) {
	if (!list.is_array ()) {
	    refuse ("blendshapes has to be a list");
	}

	std::vector<Shape> shapes;

	for (const auto& entry : list) {
	    checkKeys (entry, { "id", "name", "scriptaccess", "vertices", "settings", "alpha" }, "a blend shape");

	    if (!entry.value ("scriptaccess", false)) {
		continue;
	    }

	    Shape shape;

	    shape.id = entry.value ("id", 0ull);
	    shape.name = entry.value ("name", std::string ());

	    for (const auto& vertex : entry.value ("vertices", json::array ())) {
		checkKeys (vertex, { "id", "offset", "alpha" }, "a blend shape vertex");

		if (!vertex.contains ("id") || !vertex.contains ("offset") || !vertex.contains ("alpha")) {
		    refuse ("a blend shape vertex needs id, offset and alpha");
		}

		const auto found = slot.find (vertex["id"].get<int> ());

		if (found == slot.end ()) {
		    refuse ("a blend shape names a vertex id that does not exist");
		}

		const Vec3 offset = vec3 (vertex, "offset");

		if (length (offset) > 0.001f) {
		    shape.vertices.emplace_back (found->second, offset, vertex["alpha"].get<float> ());
		}
	    }

	    if (!shape.vertices.empty ()) {
		shapes.push_back (std::move (shape));
	    }
	}

	return shapes;
    }

    // MDMP0001: u16 shapes, f32 scale (the longest offset), u32 slots, per shape u64 id, name, the int16 offsets of
    // every slot (offset / scale * 32767, zero for other shapes' slots) and the uint16 alphas (alpha * 32767, 32767
    // elsewhere)
    void writeMorphs (
	std::vector<uint8_t>& out, const std::vector<Shape>& shapes, const std::vector<uint32_t>& morphSlot,
	size_t slots, bool sectionFollows
    ) {
	putText (out, "MDMP0001");

	const size_t nextAt = out.size ();

	put<uint32_t> (out, 0);
	put<uint16_t> (out, static_cast<uint16_t> (shapes.size ()));

	float scale = 0.0f;

	for (const auto& shape : shapes) {
	    for (const auto& vertex : shape.vertices) {
		scale = std::max (scale, length (std::get<1> (vertex)));
	    }
	}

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
	for (const auto& sample : samples) {
	    if (std::fabs (sample[0] - x) < 0.001f && std::fabs (sample[1] - y) < 0.001f) {
		return topScale * sample[2];
	    }
	}

	return std::nullopt;
    }

    float blendedDepth (const std::vector<DepthSample>& samples, const float x, const float y) {
	float distance[3] = { 3.4e38f, 3.4e38f, 3.4e38f };
	const DepthSample* slot[3] = { nullptr, nullptr, nullptr };

	for (const auto& sample : samples) {
	    const float d2 = (sample[0] - x) * (sample[0] - x) + (sample[1] - y) * (sample[1] - y);

	    for (int j = 0; j < 3; j++) {
		if (distance[j] > d2) {
		    distance[j] = d2;
		    slot[j] = &sample;
		    break;
		}
	    }
	}

	float lengths[3] = { 0, 0, 0 };
	float total = 0.0f;

	for (int j = 0; j < 3; j++) {
	    if (slot[j] != nullptr && (*slot[j])[2] >= 0.0f) {
		lengths[j]
		    = std::sqrt (((*slot[j])[0] - x) * ((*slot[j])[0] - x) + ((*slot[j])[1] - y) * ((*slot[j])[1] - y));
		total += lengths[j];
	    }
	}

	float z = 0.0f;

	if (total > 0.0f) {
	    for (int j = 0; j < 3; j++) {
		if (slot[j] != nullptr && (*slot[j])[2] >= 0.0f) {
		    z += lengths[j] / total * (*slot[j])[2];
		}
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

    // `weights` samples {indices, localpos, weights}: every vertex takes the nearest sample's bone ids (mapped to bone
    // positions) and weights as they are
    bool applyWeights (
	const json& puppet, std::vector<Vertex>& vertices, const std::map<int, uint32_t>& positionOfId,
	std::vector<bool>& skinned
    ) {
	if (!puppet.contains ("weights") || !puppet["weights"].is_array ()) {
	    return false;
	}

	struct Sample {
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

	    samples.push_back (sample);
	}

	if (samples.empty ()) {
	    return false;
	}

	std::vector<std::array<float, 3>> positions;

	positions.reserve (samples.size ());
	for (const Sample& sample : samples) {
	    positions.push_back (sample.position);
	}

	const NearestSample nearestSample (positions);

	for (auto& vertex : vertices) {
	    const size_t best = nearestSample.nearest (vertex.position.x, vertex.position.y, vertex.position.z);

	    vertex.indices = samples[best].indices;
	    vertex.weights = samples[best].weights;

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
	if (!source.is_object () || source.value ("version", std::string ()) != "PUED0002") {
	    refuse ("the source has to be a PUED0002 file");
	}

	// `editor` (picture size, reference size) is what the editor adds for itself
	checkKeys (
	    source,
	    { "version", "puppet", "skinning", "animations", "materialbasedirectory", "materialdirectory", "editor",
	      "texturechannels" },
	    "the source"
	);

	const auto puppetFound = source.find ("puppet");

	if (puppetFound == source.end () || !puppetFound->is_object ()) {
	    refuse ("the source has no puppet");
	}

	const json& puppet = *puppetFound;

	automatic = !puppet.contains ("vertices") && !puppet.contains ("faces");

	if (!automatic && (!puppet.contains ("vertices") || !puppet.contains ("faces"))) {
	    refuse ("give vertices and faces, or neither for an automatic mesh");
	}

	checkKeys (
	    puppet,
	    { "texture",     "material",           "bones",          "vertices",      "faces",         "facepriorities",
	      "blendshapes", "controllers",        "iksets",         "subdivision",   "padding",       "holes",
	      "extrusion",   "extrusionsmoothing", "extrusionscale", "depth",         "weights",       "contours",
	      "expressions", "clippingmasks",      "referencepose",  "vertexislands", "vertexuniqueid" },
	    "the puppet"
	);

	// the editor writes these with nothing in them for a puppet without clipping masks or expressions; anything
	// they hold is not understood yet
	for (const char* name : { "contours", "expressions" }) {
	    if (puppet.contains (name) && !puppet[name].is_null ()
		&& !(puppet[name].is_array () && puppet[name].empty ())) {
		refuse (std::string ("'") + name + "' with content in the puppet is not supported yet");
	    }
	}

	if (puppet.contains ("vertexislands") && puppet["vertexislands"].is_array ()) {
	    for (const auto& island : puppet["vertexislands"]) {
		if (!island.is_object ()) {
		    refuse ("a vertex island is an object");
		}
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
    // is not in the file. Returns whether an entry named a bone (an unknown id leaves the file as it was)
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
		    found = true;
		}
	    }
	}

	return found;
    }

    glm::mat4 localOf (const std::vector<Bone>& bones, size_t index) {
	const int parent = bones[index].parent;

	return parent >= 0 ? glm::inverse (worldOf (bones[static_cast<size_t> (parent)])) * worldOf (bones[index])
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

    // the automatic mesh: the vertices are the triangles' corners in first seen order, position (x - w / 2, y - h / 2)
    // and uv (x / w, 1 - y / h) in the compiler's flipped plane (checked bit for bit against the real compiler)
    void addAutomaticVertices (const json& puppet, const PuppetPicture* picture, MeshBuild& build) {
	if (picture == nullptr || picture->alpha == nullptr || picture->width <= 0 || picture->height <= 0) {
	    refuse ("an automatic mesh needs the picture");
	}

	AutoMeshOptions options;

	options.subdivision = puppet.value ("subdivision", 0);
	options.padding = puppet.value ("padding", 0);
	options.holes = boolField (puppet, "holes", true);

	const auto triangles = autoMeshTriangles (picture->alpha, picture->width, picture->height, options);
	std::map<std::pair<float, float>, uint16_t> seen;
	const auto w = static_cast<float> (picture->width), h = static_cast<float> (picture->height);

	for (const auto& triangle : triangles) {
	    json face = json::array ();

	    for (int corner = 0; corner < 3; corner++) {
		const std::pair<float, float> key { triangle[corner * 2], triangle[corner * 2 + 1] };
		auto found = seen.find (key);

		if (found == seen.end ()) {
		    if (build.vertices.size () >= 65535) {
			refuse ("a mesh needs between 1 and 65535 vertices");
		    }

		    Vertex vertex;

		    vertex.position = { key.first - w / 2.0f, key.second - h / 2.0f, 0.0f };
		    vertex.base = { key.first, key.second, 0.0f };
		    vertex.u = key.first / w;
		    vertex.v = 1.0f - key.second / h;
		    vertex.tangentV = vertex.v;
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
	    refuse ("the picture has no pixel with an alpha above 8");
	}
    }

    // a skinned vertex goes through each bone it has weight on: the inverse of the
    // bone's world matrix, the inverse times the world again without its translation, the world matrix, weighted
    // and added; not the identity in float, a bone turned about more than z shows it in the last bits of the
    // position (the tangents see the original one)
    struct SkinRest {
	glm::mat4 inverse;
	glm::mat4 rest;
    };

    std::vector<SkinRest> skinRestsOf (const std::vector<glm::mat4>& skinWorlds) {
	std::vector<SkinRest> rests;

	rests.reserve (skinWorlds.size ());

	for (const glm::mat4& world : skinWorlds) {
	    SkinRest bone { compilerInverse (world), {} };

	    bone.rest = multiplyMatrices (bone.inverse, world);
	    bone.rest[3] = glm::vec4 (0.0f, 0.0f, 0.0f, 1.0f);
	    rests.push_back (bone);
	}

	return rests;
    }

    void writeSkinnedPosition (
	Vertex& vertex, const std::vector<SkinRest>& skinRests, const std::vector<glm::mat4>& posedWorlds
    ) {
	Vec3 sum { 0.0f, 0.0f, 0.0f };
	float total = 0.0f;

	for (int k = 0; k < 4; k++) {
	    if (vertex.weights[k] > 0.0f) {
		total = total + vertex.weights[k];
	    }
	}

	for (int k = 0; k < 4; k++) {
	    if (!(vertex.weights[k] > 0.0f)) {
		continue;
	    }

	    const SkinRest& bone = skinRests[vertex.indices[k]];
	    glm::vec4 point = transformPoint (
		bone.inverse, glm::vec4 (vertex.position.x, vertex.position.y, vertex.position.z, 1.0f)
	    );

	    point = transformPoint (bone.rest, glm::vec4 (point.x, point.y, point.z, 1.0f));
	    point = transformPoint (posedWorlds[vertex.indices[k]], glm::vec4 (point.x, point.y, point.z, 1.0f));
	    // weights that do not add up to 1 (the editor writes five decimals) count as their share of the sum:
	    // written positions then stay exact (checked against the real compiler)
	    sum = { sum.x + point.x * (vertex.weights[k] / total), sum.y + point.y * (vertex.weights[k] / total),
		    sum.z + point.z * (vertex.weights[k] / total) };
	}

	if (total > 0.00000011920929f) {
	    vertex.written = sum;
	}
    }

    void addPuppetVertices (
	const json& puppet, bool skinning, const std::vector<glm::mat4>& skinWorlds,
	const std::vector<glm::mat4>& posedWorlds, MeshBuild& build
    ) {
	const std::vector<SkinRest> skinRests = skinning ? skinRestsOf (skinWorlds) : std::vector<SkinRest> {};

	for (const auto& entry : puppet["vertices"]) {
	    checkKeys (entry, { "id", "position", "offset", "uvs", "indices", "weights", "vertexisland" }, "a vertex");

	    Vertex vertex;
	    const Vec3 position = vec3 (entry, "position");
	    const Vec3 offset = vec3 (entry, "offset");
	    const auto uv = numbers (entry.value ("uvs", json ("0 0")), 2, "uvs");

	    vertex.base = position;
	    vertex.island = hasInteger (entry, "vertexisland") ? entry["vertexisland"].get<uint64_t> () : 0;
	    vertex.position = { position.x + offset.x, position.y + offset.y, position.z + offset.z };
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

	    if (skinning) {
		writeSkinnedPosition (vertex, skinRests, posedWorlds);
	    }

	    build.slot[entry.value ("id", static_cast<int> (build.vertices.size ()))] //-V1029
		= static_cast<uint16_t> (build.vertices.size ());
	    build.vertices.push_back (vertex);
	}
    }

    void readFaces (
	const json& faceList, const json& priorityList, const std::map<int, uint16_t>& slot,
	std::vector<std::array<uint16_t, 3>>& faces, std::vector<int>& priorities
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

		if (position < 0 || static_cast<size_t> (position) >= slot.size ()) {
		    refuse ("a face uses a vertex that does not exist");
		}

		face[k] = static_cast<uint16_t> (position);
	    }

	    faces.push_back (face);
	    priorities.push_back (f < priorityList.size () ? priorityList[f].get<int> () : 0);
	}

	if (faces.empty ()) {
	    refuse ("a mesh needs at least one face");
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

    // The bone each face leans on, like the compiler's part splitter: the bone with
    // the most weight over its three vertices (the lower bone on a tie), raised to the first bone whose joint (the
    // bone's `origin` as written, in the plane of the vertices) lies in a triangle of the face's connected piece when
    // there is one. Faces are ordered by that bone, priority, then depth (sum of z), each stable; each run of one bone
    // becomes a mesh record
    void leaningBones (
	const std::vector<std::array<uint16_t, 3>>& faces, const std::vector<Vertex>& vertices,
	const std::vector<Bone>& bones, std::vector<float>& depth, std::vector<size_t>& leaning
    ) {
	const std::vector<int> piece = meshPieces (faces, vertices.size ());
	std::vector<int> jointPiece (bones.size (), -1);

	for (size_t bone = 0; bone < bones.size (); bone++) {
	    for (const auto& face : faces) {
		if (pointInTriangle (
			bones[bone].origin, vertices[face[0]].position, vertices[face[1]].position,
			vertices[face[2]].position
		    )) {
		    jointPiece[bone] = piece[face[0]];

		    break;
		}
	    }
	}

	for (const auto& face : faces) {
	    depth.push_back (
		(vertices[face[0]].position.z + vertices[face[1]].position.z) + vertices[face[2]].position.z
	    );

	    std::vector<float> total (bones.size (), 0.0f);

	    for (const uint16_t corner : face) {
		for (int k = 0; k < 4; k++) {
		    total[vertices[corner].indices[k]] += vertices[corner].weights[k];
		}
	    }

	    size_t lean = static_cast<size_t> (std::max_element (total.begin (), total.end ()) - total.begin ());

	    for (size_t bone = 0; bone < bones.size (); bone++) {
		if (jointPiece[bone] == piece[face[0]]) {
		    lean = std::max (lean, bone);

		    break;
		}
	    }

	    leaning.push_back (lean);
	}
    }

    void orderFaces (
	const std::vector<std::array<uint16_t, 3>>& faces, const std::vector<float>& depth,
	const std::vector<int>& priorities, const std::vector<size_t>& leaning, const std::vector<bool>& skinned,
	size_t boneCount, bool automatic, bool bare, std::vector<uint16_t>& indices, std::vector<FaceRange>& ranges
    ) {
	std::vector<size_t> order (faces.size ());

	std::iota (order.begin (), order.end (), 0);
	if (!bare) {
	    std::stable_sort (order.begin (), order.end (), [&depth] (size_t a, size_t b) {
		return depth[a] < depth[b];
	    });
	    std::stable_sort (order.begin (), order.end (), [&priorities] (size_t a, size_t b) {
		return priorities[a] < priorities[b];
	    });
	    std::stable_sort (order.begin (), order.end (), [&leaning] (size_t a, size_t b) {
		return leaning[a] < leaning[b];
	    });
	}

	for (const size_t f : order) {
	    if (ranges.empty () || ranges.back ().bone != leaning[f]) {
		ranges.push_back (
		    { static_cast<uint32_t> (leaning[f]), priorities[f], static_cast<uint32_t> (indices.size ()), 0 }
		);
	    }

	    ranges.back ().count += 3;
	    indices.insert (indices.end (), faces[f].begin (), faces[f].end ());
	}

	// an automatic mesh gives every weighted bone a range, also one no face leans on (count 0)
	if (automatic && !bare) {
	    std::vector<FaceRange> complete;
	    uint32_t first = 0;

	    for (size_t bone = 0; bone < boneCount; bone++) {
		const auto found = std::find_if (ranges.begin (), ranges.end (), [bone] (const FaceRange& range) {
		    return range.bone == bone;
		});

		if (found != ranges.end ()) {
		    complete.push_back (*found);
		    first = found->first + found->count;
		} else if (skinned[bone]) {
		    complete.push_back ({ static_cast<uint32_t> (bone), 0, first, 0 });
		}
	    }

	    ranges = complete;
	}
    }

    void writeVertexBuffer (
	std::vector<uint8_t>& out, const std::vector<Vertex>& vertices, const std::vector<Vec3>& normals,
	const std::vector<std::array<float, 4>>& tangents, const std::vector<uint32_t>& morphSlot, bool morph,
	bool weighted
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

	    put<float> (out, v.u);
	    put<float> (out, v.v);
	}
    }

    // version 21 and later: the first block holds the positions without their offsets when any vertex has an offset,
    // then the ranges and no clipping records
    void writeFaceSections (
	std::vector<uint8_t>& out, const std::vector<Vertex>& vertices, const std::vector<FaceRange>& ranges,
	bool offsetUsed, bool bare
    ) {
	if (offsetUsed) {
	    out.push_back (1);
	    put<uint32_t> (out, 1);
	    put<uint32_t> (out, static_cast<uint32_t> (vertices.size () * 12));

	    for (const auto& vertex : vertices) {
		put<float> (out, vertex.base.x);
		put<float> (out, vertex.base.y);
		put<float> (out, vertex.base.z);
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
    struct LockedMesh {
	std::vector<Vec3> positions;
	std::vector<std::array<float, 2>> uvs;
	std::vector<std::array<uint32_t, 4>> bones;
	std::vector<std::array<float, 4>> weights;
	std::vector<uint16_t> indices;
	std::vector<int> boneIds;
    };

    std::vector<uint8_t> compileMesh (
	const json& written, const PuppetPicture* picture, LockedMesh* locked, const PuppetMasks* masks = nullptr
    );
}

std::vector<uint8_t> compilePuppet (const json& written, const PuppetPicture* picture, const PuppetMasks* masks) {
    return compileMesh (written, picture, nullptr, masks);
}

namespace {
    // the editor writes keys it has nothing for as null (blendshapes, controllers, expressions, a bone's parent ...):
    // the same as not written
    json withoutNullKeys (const json& written) {
	json source = written;

	if (source.is_object () && source.contains ("puppet") && source["puppet"].is_object ()) {
	    auto& puppet = source["puppet"];

	    for (const char* name : { "blendshapes", "controllers", "iksets", "facepriorities", "depth", "weights",
				      "vertices", "faces" }) {
		if (puppet.contains (name) && puppet[name].is_null ()) {
		    puppet.erase (name);
		}
	    }
	}

	return source;
    }

    // the morph slot of every vertex a blend shape touches, handed out in the order the shapes name them; nextSlot ends
    // one past the last one given
    std::vector<uint32_t> morphSlotsOf (const std::vector<Shape>& shapes, size_t vertexCount, uint32_t& nextSlot) {
	std::vector<uint32_t> morphSlot (vertexCount, 0);

	for (const auto& shape : shapes) {
	    for (const auto& vertex : shape.vertices) {
		if (morphSlot[std::get<0> (vertex)] == 0) {
		    morphSlot[std::get<0> (vertex)] = nextSlot++;
		}
	    }
	}

	return morphSlot;
    }

    void keepLockedMesh (
	LockedMesh& locked, const std::vector<Vertex>& vertices, const std::vector<uint16_t>& indices,
	const std::vector<Bone>& bones
    ) {
	for (const auto& vertex : vertices) {
	    locked.positions.push_back (vertex.position);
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
    uint32_t meshFlagsOf (const std::vector<Clip>& clips) {
	uint32_t meshFlags = 0;

	for (const auto& clip : clips) {
	    for (const auto& keys : clip.alpha) {
		meshFlags |= keys.empty () ? 0u : 4u;
	    }

	    for (const auto& keys : clip.offset) {
		meshFlags |= keys.empty () ? 0u : 8u;
	    }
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

    bool triangleHitsMask (
	const MaskPicture& picture, const MaskCoverage& coverage, const std::vector<Vertex>& vertices,
	const std::vector<uint16_t>& indices, uint32_t at
    ) {
	int low[2] = { std::numeric_limits<int>::max (), std::numeric_limits<int>::max () };
	int last[2] = { 0, 0 };

	for (int corner = 0; corner < 3; corner++) {
	    const Vertex& vertex = vertices[indices[at + corner]];
	    const int point[2] = { static_cast<int> (vertex.u * static_cast<float> (picture.width)),
				   static_cast<int> (vertex.v * static_cast<float> (picture.height)) };

	    for (int axis = 0; axis < 2; axis++) {
		low[axis] = std::min (low[axis], point[axis]);
		last[axis] = point[axis];
	    }
	}

	return coverage.anySet (low[0], last[0] + 1, low[1], last[1] + 1);
    }

    std::vector<uint32_t> markedParts (
	const MaskPicture* picture, std::map<const MaskPicture*, MaskCoverage>& coverages,
	const std::vector<Vertex>& vertices, const std::vector<uint16_t>& indices, const std::vector<FaceRange>& ranges
    ) {
	std::vector<uint32_t> marked;

	if (picture == nullptr || picture->width <= 0 || picture->height <= 0) {
	    return marked;
	}

	const auto known = coverages.try_emplace (picture, *picture).first;

	for (size_t part = 0; part < ranges.size (); part++) {
	    bool hit = false;

	    for (uint32_t at = ranges[part].first; at < ranges[part].first + ranges[part].count && !hit; at += 3) {
		hit = triangleHitsMask (*picture, known->second, vertices, indices, at);
	    }

	    if (hit) {
		marked.push_back (static_cast<uint32_t> (part));
	    }
	}

	return marked;
    }

    std::vector<uint32_t> splitByIsland (
	uint64_t islandId, const std::vector<Vertex>& vertices, std::vector<uint16_t>& indices,
	std::vector<FaceRange>& ranges, std::vector<uint32_t>& marked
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

		for (auto& entry : marked) {
		    if (entry > part) {
			entry++;
		    }
		}

		part++;
	    }

	    clipped.push_back (static_cast<uint32_t> (part));
	}

	return clipped;
    }

    // Clipping masks like the real compiler's puppet parser: per vertex island that names a mask, the parts of the mesh
    // are tested against the mask picture (a part is "marked" when the UV box of one of its triangles holds a pixel
    // with a red value above 5: the box runs from the smallest corner to the LAST vertex of the triangle on each axis,
    // pixel = floor (uv * size), no flip), every part is split into the triangles none of whose vertices is in the
    // island (kept first) and the others, the part holding the island's triangles goes to the record's targets and the
    // marked parts to its sources
    std::vector<ClipRecord> clippingRecords (
	const json& puppet, const std::vector<Vertex>& vertices, std::vector<uint16_t>& indices,
	std::vector<FaceRange>& ranges, const PuppetMasks* masks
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

	    std::vector<uint32_t> marked = markedParts (picture, coverages, vertices, indices, ranges);

	    if (marked.empty ()) {
		continue;
	    }

	    std::vector<uint32_t> clipped = splitByIsland (islandId, vertices, indices, ranges, marked);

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
	uint32_t meshFlags, bool morph, bool weighted, size_t vertexCount
    ) {
	putText (out, "MDLV0023");
	put<uint32_t> (out, skinning ? 0x1800009u : 9u);
	put<uint32_t> (out, 1);
	put<uint32_t> (out, channelMesh ? 2 : 1);
	putText (out, materialPathOf (source, puppet));
	put<uint32_t> (out, meshFlags | (morph ? 0x1000u : 0u));

	for (int k = 0; k < 6; k++) {
	    put<float> (out, 0.0f);
	}

	put<uint32_t> (out, (weighted ? 0x180000fu : 0xfu) - (morph ? 1u : 0u) + (morph ? 0x10000u : 0u));
	put<uint32_t> (out, static_cast<uint32_t> (vertexCount * ((weighted ? 80 : 48) + (morph ? 4 : 0))));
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

    std::vector<uint8_t>
    compileMesh (const json& written, const PuppetPicture* picture, LockedMesh* locked, const PuppetMasks* masks) {
	const json source = withoutNullKeys (written);

	bool automatic = false;
	const json& puppet = checkedPuppet (source, automatic);
	const bool skinning = source.value ("skinning", false);

	std::vector<Bone> bones = readBones (member (puppet, "bones"));
	Rig rig = readRig (puppet, bones);
	MeshBuild build;

	build.skinned.assign (bones.size (), false);
	build.bare = automatic;

	for (size_t i = 0; i < bones.size (); i++) {
	    build.positionOfId[bones[i].hasId ? bones[i].id : 0] = static_cast<uint32_t> (i);
	}

	const bool posed = applyReferencePose (puppet, bones);
	const std::vector<glm::mat4> skinWorlds = skinWorldsOf (bones);
	const std::vector<glm::mat4> posedWorlds = posed ? skinWorldsOf (bones, true) : skinWorlds;

	// a reference pose moves each target controller as far as it moves the controller's bone (poles stay)
	if (posed) {
	    const std::vector<glm::mat4> placed = placedWorldsOf (bones);

	    for (size_t i = 0; i < bones.size (); i++) {
		bones[i].posedPlace = Vec3 { placed[i][3].x, placed[i][3].y, placed[i][3].z };
	    }

	    for (Controller& controller : rig.controllers) {
		if (controller.type == 0 && controller.bone < bones.size ()) {
		    const Vec3 at = *bones[controller.bone].posedPlace;
		    const glm::vec4& bind = skinWorlds[controller.bone][3];

		    controller.rest = { controller.origin.x + (at.x - bind.x), controller.origin.y + (at.y - bind.y),
					controller.origin.z + (at.z - bind.z) };
		}
	    }
	}

	// the original positions go next to the posed ones in the aux block that vertex offsets use
	build.offsetUsed = posed;

	if (automatic) {
	    addAutomaticVertices (puppet, picture, build);
	    applyExtrusion (puppet, build.vertices);
	    build.bare = !applyWeights (puppet, build.vertices, build.positionOfId, build.skinned);
	} else {
	    addPuppetVertices (puppet, skinning, skinWorlds, posedWorlds, build);
	}

	const bool bare = build.bare;
	const std::vector<Vertex>& vertices = build.vertices;

	if (vertices.empty () || vertices.size () > 65535) {
	    refuse ("a mesh needs between 1 and 65535 vertices");
	}

	const auto shapes
	    = puppet.contains ("blendshapes") ? readShapes (puppet["blendshapes"], build.slot) : std::vector<Shape> {};
	uint32_t nextSlot = 1;
	const std::vector<uint32_t> morphSlot = morphSlotsOf (shapes, vertices.size (), nextSlot);

	const json& faceList = automatic ? build.automaticFaces : puppet["faces"];
	const json& priorityList = member (puppet, "facepriorities");
	std::vector<std::array<uint16_t, 3>> faces;
	std::vector<int> priorities;

	readFaces (faceList, priorityList, build.slot, faces, priorities);

	std::vector<float> depth;
	std::vector<size_t> leaning;

	leaningBones (faces, vertices, bones, depth, leaning);

	std::vector<uint16_t> indices;
	std::vector<FaceRange> ranges;

	orderFaces (faces, depth, priorities, leaning, build.skinned, bones.size (), automatic, bare, indices, ranges);

	// clipping masks reorder the faces of the parts they cut, so the locked copy is taken before
	if (locked != nullptr) {
	    keepLockedMesh (*locked, vertices, indices, bones);
	}

	const auto clipRecords
	    = bare ? std::vector<ClipRecord> {} : clippingRecords (puppet, vertices, indices, ranges, masks);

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

	const auto clips = source.contains ("animations")
	    ? readClips (source["animations"], bones, build.positionOfId, channels, rig)
	    : std::vector<Clip> {};
	std::vector<uint8_t> out;

	const bool morph = !shapes.empty ();

	// a bare automatic mesh has no weights even in a skinned puppet
	const bool weighted = skinning && !bare;

	writeMeshHeader (
	    out, source, puppet, skinning, channelMesh, meshFlagsOf (clips), morph, weighted, vertices.size ()
	);

	writeVertexBuffer (out, vertices, normals, tangents, morphSlot, morph, weighted);

	put<uint32_t> (out, static_cast<uint32_t> (indices.size () * 2));

	for (const uint16_t index : indices) {
	    put<uint16_t> (out, index);
	}

	writeFaceSections (out, vertices, ranges, build.offsetUsed, bare);
	writeClipRecords (out, clipRecords);

	if (channelMesh && picture != nullptr) {
	    writeChannelMeshOf (out, source, channels, skinning, *picture);
	}

	writeBones (
	    out, bones, build.skinned, rig, !clips.empty () || !shapes.empty () || posed, bare,
	    bare ? std::vector<Capsule> {} : fitCapsules (vertices, bones)
	);

	if (!clips.empty ()) {
	    writeAnimations (out, bones, rig, clips, !shapes.empty () || posed, channelMesh ? channels.count () : 0);
	}

	if (!shapes.empty ()) {
	    writeMorphs (out, shapes, morphSlot, nextSlot - 1, posed);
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
    };

    WeightProblem weightProblem (const json& source, const PuppetPicture& picture) {
	if (picture.alpha == nullptr || picture.width <= 0 || picture.height <= 0) {
	    throw std::runtime_error ("the automatic weights need the picture");
	}

	const json& puppet = source.contains ("puppet") && source["puppet"].is_object () ? source["puppet"] : source;

	if (!puppet.contains ("bones") || !puppet["bones"].is_array () || puppet["bones"].empty ()) {
	    throw std::runtime_error ("the automatic weights need bones");
	}

	AutoMeshOptions options;

	options.subdivision = puppet.value ("subdivision", 0);
	options.padding = puppet.value ("padding", 0);
	options.holes = boolField (puppet, "holes", true);

	const auto triangles = autoMeshTriangles (picture.alpha, picture.width, picture.height, options);
	const auto w = static_cast<float> (picture.width), h = static_cast<float> (picture.height);
	std::map<std::pair<float, float>, uint32_t> seen;
	WeightProblem problem;

	for (const auto& triangle : triangles) {
	    std::array<uint32_t, 3> face {};

	    for (int corner = 0; corner < 3; corner++) {
		const std::pair<float, float> key { triangle[corner * 2], triangle[corner * 2 + 1] };
		auto found = seen.find (key);

		if (found == seen.end ()) {
		    found = seen.emplace (key, static_cast<uint32_t> (problem.points.size ())).first;
		    problem.points.push_back ({ key.first - w / 2.0f, key.second - h / 2.0f });
		}

		face[corner] = found->second;
	    }

	    problem.faces.push_back (face);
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
	char text[64];

	for (size_t v = 0; v < problem.points.size (); v++) {
	    std::string indices, values;

	    for (int k = 0; k < 4; k++) {
		indices += (k ? " " : "") + std::to_string (problem.ids[static_cast<size_t> (weights[v].bones[k])]);
		std::snprintf (
		    text, sizeof (text), "%s%.5f", k ? " " : "", static_cast<double> (weights[v].weights[k])
		);
		values += text;
	    }

	    samples.push_back (
		{ { "indices", indices },
		  { "localpos", ObjectTemplates::vector3 (problem.points[v][0], problem.points[v][1], 0.0f) },
		  { "weights", values } }
	    );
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

    return weightSamples (problem, automaticWeights (problem.points, problem.faces, problem.bones));
}

json smoothPuppetWeights (const json& source, const PuppetPicture& picture) {
    const WeightProblem problem = weightProblem (source, picture);

    return weightSamples (
	problem, smoothWeights (problem.points, problem.faces, problem.bones, currentWeights (source, problem))
    );
}

json normalizePuppetWeights (const json& source, const PuppetPicture& picture) {
    const WeightProblem problem = weightProblem (source, picture);

    return weightSamples (problem, normalizedWeights (currentWeights (source, problem)));
}

PuppetWeightEditor::PuppetWeightEditor (const json& source, const PuppetPicture& picture) {
    const WeightProblem problem = weightProblem (source, picture);

    m_points = problem.points;
    m_faces = problem.faces;
    m_bones = problem.bones;
    m_ids = problem.ids;

    try {
	m_weights = currentWeights (source, problem);
    } catch (const std::runtime_error&) {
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

void PuppetWeightEditor::reset () { m_weights = automaticWeights (m_points, m_faces, m_bones); }

void PuppetWeightEditor::smoothAll () { m_weights = smoothWeights (m_points, m_faces, m_bones, m_weights); }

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

    return weightSamples (problem, m_weights);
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

json unlockedPuppetSource (json source) {
    if (source.contains ("puppet") && source["puppet"].is_object ()) {
	for (const char* name : { "vertices", "faces", "blendshapes", "expressions", "vertexislands" }) {
	    source["puppet"].erase (name);
	}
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
    char text[96];

    for (size_t v = 0; v < mesh.positions.size (); v++) {
	const size_t piece = root (v);

	if (island.find (piece) == island.end ()) {
	    const int id = 9 + static_cast<int> (island.size ());

	    island[piece] = id;
	    islands.push_back ({ { "clippingmaskid", 0 }, { "id", id }, { "name", "" } });
	}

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

    std::vector<float> sample (const std::vector<Key>& keys, int length) { return bake (keys, length, false); }
}

std::string modelBoneConstraints (
    const std::string& config, const std::array<float, 3>* childOffset, float longest, bool several,
    std::array<float, 3>& carry
) {
    const json given = json::parse (config, nullptr, false);

    if (!given.is_object ()) {
	return "";
    }

    const Vec3 offset
	= childOffset != nullptr ? Vec3 { (*childOffset)[0], (*childOffset)[1], (*childOffset)[2] } : Vec3 {};

    return physicsTail (given, given, childOffset != nullptr ? &offset : nullptr, longest, several, carry, {});
}
}
