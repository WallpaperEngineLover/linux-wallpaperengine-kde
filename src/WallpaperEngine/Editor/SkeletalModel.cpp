#include "SkeletalModel.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <glm/gtc/constants.hpp>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

#include "AssetJson.h"
#include "ByteOut.h"
#include "FileIo.h"
#include "IkSections.h"
#include "ModelParts.h"
#include "ObjectTemplates.h"
#include "PathSafety.h"
#include "PuppetCompiler.h"
#include "PuppetMath.h"
#include "SpacedFloats.h"
#include "UcrtMath.h"
#include "WallpaperEngine/Data/Utils/Fnv1a.h"

namespace WallpaperEngine::Editor {
namespace {
    using glm::mat4;
    using glm::vec3;
    using glm::vec4;

    // an aiMatrix4x4 (row major, translation in the last column) as the compiler holds it: the same matrix in glm's
    // column major layout
    mat4 fromAssimp (const Assimp::FMatrix& m) {
	mat4 g (1.0f);

	for (int r = 0; r < 4; r++) {
	    for (int c = 0; c < 4; c++) {
		g[c][r] = m[static_cast<size_t> (r * 4 + c)];
	    }
	}

	return g;
    }

    // The iteration order of the compiler's std::unordered_map<std::string, ...> (MSVC's list based hash container,
    // FNV-1a, 8 buckets growing by 8 until 512, a new element in front of its bucket's elements or at the end of the
    // list for an empty bucket, a rehash moving every element in front of its new bucket's elements)
    // / WE do it
    class MsvcOrder {
    public:
	MsvcOrder () {
	    nodes.push_back ({});
	    nodes[0].next = nodes[0].prev = 0;
	    buckets.assign (8, { 0, 0 });
	}

	void insert (const std::string& key) {
	    const uint64_t hash = hashOf (key);

	    if (findIn (key, hash) >= 0) {
		return;
	    }

	    int before = 0;

	    if (static_cast<float> (size + 1) / static_cast<float> (buckets.size ()) > 1.0f) {
		float wanted = std::ceil (static_cast<float> (size + 1) / 1.0f);
		size_t target = std::max<size_t> (8, static_cast<size_t> (wanted));
		size_t count = buckets.size ();

		if (count < target) {
		    if (count >= 512 || count * 8 < target) {
			count = target;
		    } else {
			count *= 8;
		    }
		}

		rehash (count);

		const Bucket& bucket = buckets[hash & mask ()];

		before = bucket.hi == 0 ? 0 : bucket.lo;
	    } else {
		const Bucket& bucket = buckets[hash & mask ()];

		before = bucket.hi == 0 ? 0 : bucket.lo;
	    }

	    Slot slot;
	    const int id = static_cast<int> (nodes.size ());

	    slot.key = key;
	    nodes.push_back (slot);

	    const int previous = nodes[static_cast<size_t> (before)].prev;

	    size++;
	    nodes[static_cast<size_t> (id)].next = before;
	    nodes[static_cast<size_t> (id)].prev = previous;
	    nodes[static_cast<size_t> (previous)].next = id;
	    nodes[static_cast<size_t> (before)].prev = id;

	    Bucket& bucket = buckets[hash & mask ()];

	    if (bucket.lo == 0) {
		bucket.lo = id;
		bucket.hi = id;
	    } else if (bucket.lo == before) {
		bucket.lo = id;
	    } else if (bucket.hi == previous) {
		bucket.hi = id;
	    }
	}

	void erase (const std::string& key) {
	    const uint64_t hash = hashOf (key);
	    const int id = findIn (key, hash);

	    if (id < 0) {
		return;
	    }

	    Bucket& bucket = buckets[hash & mask ()];
	    Slot& slot = nodes[static_cast<size_t> (id)];

	    if (bucket.hi == id) {
		if (bucket.lo == id) {
		    bucket.lo = 0;
		    bucket.hi = 0;
		} else {
		    bucket.hi = slot.prev;
		}
	    } else if (bucket.lo == id) {
		bucket.lo = slot.next;
	    }

	    size--;
	    nodes[static_cast<size_t> (slot.prev)].next = slot.next;
	    nodes[static_cast<size_t> (slot.next)].prev = slot.prev;
	    slot.alive = false;
	}

	[[nodiscard]] std::vector<std::string> order () const {
	    std::vector<std::string> out;

	    for (int id = nodes[0].next; id != 0; id = nodes[static_cast<size_t> (id)].next) {
		out.push_back (nodes[static_cast<size_t> (id)].key);
	    }

	    return out;
	}

    private:
	struct Slot {
	    std::string key;
	    int next = 0;
	    int prev = 0;
	    bool alive = true;
	};

	struct Bucket {
	    int lo = 0;
	    int hi = 0;
	};

	std::vector<Slot> nodes;
	std::vector<Bucket> buckets;
	size_t size = 0;

	[[nodiscard]] size_t mask () const { return buckets.size () - 1; }

	static uint64_t hashOf (const std::string& key) { return Data::Utils::fnv1a (key); }

	[[nodiscard]] int findIn (const std::string& key, uint64_t hash) const {
	    const Bucket& bucket = buckets[hash & mask ()];

	    if (bucket.hi == 0) {
		return -1;
	    }

	    int at = bucket.hi;

	    while (true) {
		if (nodes[static_cast<size_t> (at)].key == key) {
		    return at;
		}

		if (at == bucket.lo) {
		    return -1;
		}

		at = nodes[static_cast<size_t> (at)].prev;
	    }
	}

	void rehash (size_t wanted) {
	    size_t count = 1;

	    while (count < wanted) {
		count <<= 1;
	    }

	    buckets.assign (count, { 0, 0 });

	    int at = nodes[0].next;

	    while (at != 0) {
		const int following = nodes[static_cast<size_t> (at)].next;
		Bucket& bucket = buckets[hashOf (nodes[static_cast<size_t> (at)].key) & mask ()];

		if (bucket.lo == 0) {
		    bucket.lo = at;
		    bucket.hi = at;
		} else {
		    const int lo = bucket.lo;
		    const int previous = nodes[static_cast<size_t> (at)].prev;

		    nodes[static_cast<size_t> (previous)].next = following;
		    nodes[static_cast<size_t> (following)].prev = previous;

		    const int loPrevious = nodes[static_cast<size_t> (lo)].prev;

		    nodes[static_cast<size_t> (at)].next = lo;
		    nodes[static_cast<size_t> (loPrevious)].next = at;
		    nodes[static_cast<size_t> (lo)].prev = at;
		    nodes[static_cast<size_t> (at)].prev = loPrevious;
		    bucket.lo = at;
		}

		at = following;
	    }
	}
    };

    struct Record {
	std::string name;
	std::string parent;
	mat4 local { 1.0f };
	mat4 offset { 1.0f };
	// flag 192 of the compiler's record: a bone of the skeleton (a skinned bone, or a node that carries a mesh
	// without bones), flag 193: kept (a bone or the ancestor of one), flag 194: a bone some mesh's skin names (its
	// matrix comes from the cluster)
	bool skinned = false;
	bool ancestor = false;
	bool cluster = false;
	std::vector<unsigned> meshes;
	std::vector<Record*> children;
	int index = -1;
    };

    struct OutBone {
	std::string name;
	mat4 matrix { 1.0f };
	int parent = -1;
	bool skinned = false;
	Record* record = nullptr;
	std::string constraints;
    };

    struct Frame {
	std::array<float, 3> origin { 0, 0, 0 };
	std::array<float, 3> angles { 0, 0, 0 };
	std::array<float, 3> scale { 1, 1, 1 };
    };

    struct MorphTrack {
	unsigned shape = 0;
	std::vector<float> samples;
    };

    struct Clip {
	std::vector<std::vector<MorphTrack>> morph;
	uint64_t id = 0;
	std::string name;
	float fps = 30.0f;
	int length = 0;
	std::vector<std::vector<Frame>> tracks;
	std::array<float, 6> bounds { 0, 0, 0, 0, 0, 0 };
	std::string mode = "loop";
	uint32_t flags = 0;
	bool cut = false;
	uint16_t source = 0;
	uint32_t start = 0;
	uint32_t end = 0;
	uint32_t frameOffset = 0;
	int32_t rootBone = -1;
	std::vector<std::pair<float, std::string>> events;
    };

    // a blend shape target of an output mesh: for every vertex of the mesh the offset (and normal offset) of the
    // target, rotated by the mesh's node
    struct MorphShape {
	std::string name;
	std::vector<float> offsets;
	std::vector<float> normals;
    };

    struct OutMesh {
	std::string label;
	// 0x400: the mesh has blend shapes with normals
	uint32_t flags = 0;
	float morphScale = 1.0f;
	std::vector<MorphShape> shapes;
	std::vector<float> positions;
	std::vector<float> normals;
	std::vector<float> tangents;
	std::vector<float> uv;
	std::vector<uint32_t> indices;
	std::vector<uint32_t> boneIndices;
	std::vector<float> boneWeights;
    };

    // a key's quaternion as nine floats, then the transposition; the result is a
    // glm::mat3's memory
    std::array<float, 9> rotationOf (const Assimp::Quat& q) {
	const float x = q.x, y = q.y, z = q.z, w = q.w;
	const float v7 = w * z, v8 = w * y, v9 = w * x;
	const float v11 = x * y, v12 = y * z;
	std::array<float, 9> a {};

	a[0] = 1.0f - ((z * z + y * y) + (z * z + y * y));
	a[1] = (v11 - v7) + (v11 - v7);
	a[3] = (v7 + v11) + (v7 + v11);
	a[2] = (v8 + x * z) + (v8 + x * z);
	a[6] = (x * z - v8) + (x * z - v8);
	a[4] = 1.0f - ((x * x + z * z) + (x * x + z * z));
	a[8] = 1.0f - ((x * x + y * y) + (x * x + y * y));
	a[5] = (v12 - v9) + (v12 - v9);
	a[7] = (v9 + v12) + (v9 + v12);

	std::swap (a[1], a[3]);
	std::swap (a[2], a[6]);
	std::swap (a[5], a[7]);

	return a;
    }

    using PuppetMath::eulerOf;

    using Quat = std::array<float, 4>;

    // glm::quat (vec3 euler angles): the half angles' cosines and sines
    Quat quatOfAngles (const std::array<float, 3>& angles) {
	const float h0 = angles[0] * 0.5f, h1 = angles[1] * 0.5f, h2 = angles[2] * 0.5f;
	const float c0 = Ucrt::cosf (h0), s0 = Ucrt::sinf (h0);
	const float c1 = Ucrt::cosf (h1), s1 = Ucrt::sinf (h1);
	const float c2 = Ucrt::cosf (h2), s2 = Ucrt::sinf (h2);

	return { (s0 * s1) * s2 + (c0 * c1) * c2, (c1 * s0) * c2 - (c0 * s1) * s2, (c0 * s1) * c2 + (c1 * s0) * s2,
		 (c0 * c1) * s2 - (s0 * s1) * c2 };
    }

    Quat quatMultiply (const Quat& a, const Quat& b) {
	const float v3 = b[1], v5 = b[0], v6 = a[1], v7 = b[2], v8 = a[3], v9 = a[0], v10 = b[3], v11 = a[2];
	const float v12 = (v3 * a[0]) + (v6 * b[0]);

	Quat out;

	out[0] = ((v5 * v9 - v3 * v6) - v7 * v11) - v10 * v8;
	out[1] = (v12 + v10 * v11) - v8 * v7;
	out[3] = ((v10 * v9 + v8 * v5) + v7 * v6) - v11 * v3;
	out[2] = ((v7 * v9 + v11 * v5) + v8 * v3) - v10 * v6;

	return out;
    }

    Quat quatConjugate (const Quat& q) { return { q[0], -q[1], -q[2], -q[3] }; }

    Quat quatSlerp (const Quat& x, Quat y, float a) {
	float cosTheta = (x[0] * y[0] + x[1] * y[1]) + (x[2] * y[2] + x[3] * y[3]);

	if (cosTheta < 0.0f) {
	    y = { -y[0], -y[1], -y[2], -y[3] };
	    cosTheta = -cosTheta;
	}

	Quat out;

	if (cosTheta > 0.99999988f) {
	    for (size_t k = 0; k < 4; k++) {
		out[k] = x[k] * (1.0f - a) + y[k] * a;
	    }

	    return out;
	}

	const float angle = std::acos (cosTheta);
	const float divisor = std::sin (angle);

	for (size_t k = 0; k < 4; k++) {
	    out[k] = (x[k] * std::sin ((1.0f - a) * angle) + y[k] * std::sin (a * angle)) / divisor;
	}

	return out;
    }

    // the quaternion as a glm::mat3's memory (column major)
    std::array<float, 9> matrixOfQuat (const Quat& q) {
	const float v3 = q[3], v4 = q[1], v5 = q[2];
	const float v6 = v5 * v5, v7 = v5 * v3, v8 = v4 * v4, v9 = v4 * q[0], v10 = v4 * v5, v11 = v5 * q[0];
	const float v12 = v3 * v3, v13 = v4 * v3, v14 = v3 * q[0];
	std::array<float, 9> a {};

	a[0] = 1.0f - ((v12 + v6) + (v12 + v6));
	a[1] = (v14 + v10) + (v14 + v10);
	a[3] = (v10 - v14) + (v10 - v14);
	a[2] = (v13 - v11) + (v13 - v11);
	a[6] = (v11 + v13) + (v11 + v13);
	a[8] = 1.0f - ((v6 + v8) + (v6 + v8));
	a[4] = 1.0f - ((v12 + v8) + (v12 + v8));
	a[7] = (v7 - v9) + (v7 - v9);
	a[5] = (v9 + v7) + (v9 + v7);

	return a;
    }

    // a clip that closes its own loop (the json `matchloop`): the frames `start` to `end` of the source with the
    // difference between the first frame and the last spread over them: origin and scale linearly with the position in
    // the range. The compiler also works out a rotation correction (the first frame's rotation times the inverse of
    // the last one's, an average rotation of the range to pick its sign) but blends it in with the weight 0, so the
    // rotation of every frame is only sent through a quaternion and back to Euler angles. A bone that is the clip's
    // root motion bone keeps its origin and scale
    void matchLoopFrames (
	std::vector<std::vector<Frame>>& out, const std::vector<std::vector<Frame>>& source, int start, int end,
	int rootBone, bool closeRotation
    ) {
	const auto length = static_cast<float> (end - start);
	const Quat identity { 1.0f, 0.0f, 0.0f, 0.0f };

	for (size_t bone = 0; bone < source.size (); bone++) {
	    const std::vector<Frame>& track = source[bone];
	    std::array<float, 3> difference { 0, 0, 0 }, scaleDifference { 0, 0, 0 };
	    Quat correction = identity;

	    if (static_cast<int> (bone) != rootBone) {
		const Frame& first = track[static_cast<size_t> (start)];
		const Frame& last = track[static_cast<size_t> (end)];

		// the rotation that takes the last frame's onto the first one's
		correction = quatMultiply (quatOfAngles (first.angles), quatConjugate (quatOfAngles (last.angles)));

		for (size_t axis = 0; axis < 3; axis++) {
		    difference[axis] = first.origin[axis] - last.origin[axis];
		    scaleDifference[axis] = first.scale[axis] - last.scale[axis];
		}
	    }

	    std::vector<Frame> frames;

	    for (int i = start; i <= end; i++) {
		Frame frame = track[static_cast<size_t> (i)];
		const float t = static_cast<float> (i - start) / length;

		for (size_t axis = 0; axis < 3; axis++) {
		    frame.origin[axis] = difference[axis] * t + frame.origin[axis];
		    frame.scale[axis] = scaleDifference[axis] * t + frame.scale[axis];
		}

		frame.angles = eulerOf (matrixOfQuat (quatMultiply (
		    closeRotation ? quatSlerp (identity, correction, t) : identity, quatOfAngles (frame.angles)
		)));
		frames.push_back (frame);
	    }

	    out.push_back (std::move (frames));
	}
    }

    void matchLoop (Clip& clip, const Clip& source, int start, int end, int rootBone, bool closeRotation) {
	matchLoopFrames (clip.tracks, source.tracks, start, end, rootBone, closeRotation);

	clip.morph.assign (source.morph.size (), {});

	for (size_t mesh = 0; mesh < source.morph.size (); mesh++) {
	    for (const MorphTrack& track : source.morph[mesh]) {
		MorphTrack blended;
		const float difference
		    = track.samples[static_cast<size_t> (start)] - track.samples[static_cast<size_t> (end)];

		blended.shape = track.shape;

		for (int i = start; i <= end; i++) {
		    float value = (static_cast<float> (i - start) / static_cast<float> (end - start)) * difference
			+ track.samples[static_cast<size_t> (i)];

		    if (std::fmin (value, 1.0f) >= 0.0f) {
			if (value >= 1.0f) {
			    value = 1.0f;
			}
		    } else {
			value = 0.0f;
		    }

		    blended.samples.push_back (value);
		}

		clip.morph[mesh].push_back (std::move (blended));
	    }
	}
    }

    mat4 columnScaled (const mat4& m, const std::array<float, 3>& s) {
	mat4 out = m;

	out[0] = m[0] * s[0];
	out[1] = m[1] * s[1];
	out[2] = m[2] * s[2];

	return out;
    }

    class Writer {
    public:
	std::vector<uint8_t> out;

	void u8 (uint8_t value) { out.push_back (value); }

	void u16 (uint16_t value) { put16 (out, value); }

	void u32 (uint32_t value) { put32 (out, value); }

	void f32 (float value) { putFloat (out, value); }

	void text (const std::string& value) {
	    out.insert (out.end (), value.begin (), value.end ());
	    out.push_back (0);
	}
    };

    using FaceList = std::vector<std::array<uint32_t, 3>>;

    // the vertices some blend shape moves by more than 0.1 (squared 0.01); whether there are any
    std::vector<bool> movedVertices (const Assimp::Mesh& source, bool& any) {
	const size_t count = source.positions.size ();
	std::vector<bool> moved (count, false);

	any = false;

	for (const Assimp::AnimMesh& anim : source.animMeshes) {
	    for (size_t v = 0; v < anim.positions.size () && v < count; v++) {
		const float dy = anim.positions[v][1] - source.positions[v][1];
		const float dx = anim.positions[v][0] - source.positions[v][0];
		const float dz = anim.positions[v][2] - source.positions[v][2];

		if ((dy * dy + dx * dx) + dz * dz > 0.0099999998f) {
		    moved[v] = true;
		    any = true;
		}
	    }
	}

	return moved;
    }

    OutMesh
    pickFaces (const OutMesh& whole, const FaceList& faces, const std::vector<bool>& set, std::vector<int>& slotOf) {
	OutMesh out;

	out.label = whole.label;
	slotOf.assign (whole.positions.size () / 3, -1);

	for (const auto& face : faces) {
	    if (!(set[face[0]] && set[face[1]] && set[face[2]])) {
		continue;
	    }

	    for (const uint32_t v : face) {
		if (slotOf[v] < 0) {
		    slotOf[v] = static_cast<int> (out.positions.size () / 3);
		    out.positions.insert (
			out.positions.end (), whole.positions.begin () + v * 3, whole.positions.begin () + v * 3 + 3
		    );
		    out.normals.insert (
			out.normals.end (), whole.normals.begin () + v * 3, whole.normals.begin () + v * 3 + 3
		    );
		    out.tangents.insert (
			out.tangents.end (), whole.tangents.begin () + v * 4, whole.tangents.begin () + v * 4 + 4
		    );
		    out.uv.insert (out.uv.end (), whole.uv.begin () + v * 2, whole.uv.begin () + v * 2 + 2);
		    out.boneIndices.insert (
			out.boneIndices.end (), whole.boneIndices.begin () + v * 4,
			whole.boneIndices.begin () + v * 4 + 4
		    );
		    out.boneWeights.insert (
			out.boneWeights.end (), whole.boneWeights.begin () + v * 4,
			whole.boneWeights.begin () + v * 4 + 4
		    );
		}

		out.indices.push_back (static_cast<uint32_t> (slotOf[v]));
	    }
	}

	return out;
    }

    // The moved vertices A, the boundary B (vertices of faces that have some of A) and the rest C (those of faces with
    // none); A takes B, and when C has less than 100 vertices A takes every vertex. Returns whether it did; `rest` is C
    // without the vertices of faces that no face outside A touches.
    bool coverMovedVertices (
	const FaceList& faces, const std::vector<bool>& moved, std::vector<bool>& covered, std::vector<bool>& rest
    ) {
	const size_t count = moved.size ();
	std::vector<bool> boundary (count, false);
	size_t restCount = 0;

	rest.assign (count, false);

	for (const auto& face : faces) {
	    const int inside = int (moved[face[0]]) + int (moved[face[1]]) + int (moved[face[2]]);

	    if (inside == 3) {
		continue;
	    }

	    for (const uint32_t v : face) {
		if (inside > 0) {
		    boundary[v] = true;
		} else if (!rest[v]) {
		    rest[v] = true;
		    restCount++;
		}
	    }
	}

	covered.assign (count, false);

	for (size_t v = 0; v < count; v++) {
	    covered[v] = moved[v] || boundary[v];
	}

	if (restCount < 100) {
	    covered.assign (count, true);

	    return true;
	}

	// D: the vertices of faces that are not wholly covered; a face without any of them lets its vertices go from C
	std::vector<bool> outside (count, false);

	for (const auto& face : faces) {
	    if (!(covered[face[0]] && covered[face[1]] && covered[face[2]])) {
		for (const uint32_t v : face) {
		    outside[v] = true;
		}
	    }
	}

	for (const auto& face : faces) {
	    if (!outside[face[0]] && !outside[face[1]] && !outside[face[2]]) {
		for (const uint32_t v : face) {
		    rest[v] = false;
		}
	    }
	}

	return false;
    }

    // the offsets (and normal offsets) of every blend shape, rotated by the mesh's node; the largest offset
    float fillShapes (OutMesh& morph, const Assimp::Mesh& source, const mat4& matrix, const std::vector<int>& slotOf) {
	const size_t count = source.positions.size ();
	const size_t slots = morph.positions.size () / 3;
	// the node's 3 x 3 as glm's memory: a3[3 * column + row]
	float a3[9];

	for (int c = 0; c < 3; c++) {
	    for (int r = 0; r < 3; r++) {
		a3[3 * c + r] = matrix[c][r];
	    }
	}

	const auto turn = [&a3] (float x, float y, float z, float* out) {
	    out[0] = (y * a3[3] + x * a3[0]) + z * a3[6];
	    out[1] = (x * a3[1] + y * a3[4]) + z * a3[7];
	    out[2] = (x * a3[2] + y * a3[5]) + z * a3[8];
	};

	morph.flags = 0x400;
	float scale = 0.0f;

	for (const Assimp::AnimMesh& anim : source.animMeshes) {
	    MorphShape shape;

	    shape.name = anim.name;
	    shape.offsets.assign (slots * 3, 0.0f);
	    shape.normals.assign (slots * 3, 0.0f);

	    if (anim.normals.empty ()) {
		morph.flags &= ~0x400u;
	    }

	    for (size_t v = 0; v < anim.positions.size () && v < count; v++) {
		if (slotOf[v] < 0) {
		    continue;
		}

		const float dx = anim.positions[v][0] - source.positions[v][0];
		const float dy = anim.positions[v][1] - source.positions[v][1];
		const float dz = anim.positions[v][2] - source.positions[v][2];
		const float factor = (dy * dy + dx * dx) + dz * dz <= 0.0099999998f ? 0.0f : 1.0f;
		float rotated[3];

		turn (dx * factor, dy * factor, dz * factor, rotated);
		std::copy (rotated, rotated + 3, shape.offsets.begin () + slotOf[v] * 3);
		scale = std::fmax (
		    std::fmax (std::fmax (std::fabs (rotated[0]), std::fabs (rotated[1])), std::fabs (rotated[2])),
		    scale
		);

		if (!anim.normals.empty () && !source.normals.empty ()) {
		    const float nx = (anim.normals[v][0] - source.normals[v][0]) * factor;
		    const float ny = (anim.normals[v][1] - source.normals[v][1]) * factor;
		    const float nz = (anim.normals[v][2] - source.normals[v][2]) * factor;

		    turn (nx, ny, nz, rotated);
		    std::copy (rotated, rotated + 3, shape.normals.begin () + slotOf[v] * 3);
		}
	    }

	    morph.shapes.push_back (std::move (shape));
	}

	return scale;
    }

    // a mesh with blend shapes. The vertices a shape moves by more than 0.1 (squared
    // 0.01) are the moved set A; the vertices of faces that have some of A are the boundary B, those of faces with none
    // the rest C; A takes B, and when C has less than 100 vertices A takes every vertex. The faces with all three
    // vertices in A make the morph mesh (vertices in the order the faces first use them), and when A is not everything
    // the faces with all three in C (C without the vertices of faces that no face outside A touches) make a second,
    // plain mesh behind it
    std::vector<OutMesh> splitMorph (const Assimp::Mesh& source, const OutMesh& whole, const mat4& matrix) {
	FaceList faces;

	for (const auto& face : source.faces) {
	    if (face.size () == 3) {
		faces.push_back ({ face[0], face[1], face[2] });
	    }
	}

	bool any = false;
	const std::vector<bool> moved = movedVertices (source, any);

	if (!any) {
	    return { whole };
	}

	std::vector<bool> covered, rest;
	const bool everything = coverMovedVertices (faces, moved, covered, rest);
	std::vector<int> slotOf;
	OutMesh morph = pickFaces (whole, faces, covered, slotOf);

	morph.morphScale = fillShapes (morph, source, matrix, slotOf);

	std::vector<OutMesh> made;

	made.push_back (std::move (morph));

	if (!everything) {
	    std::vector<int> unused;
	    OutMesh plain = pickFaces (whole, faces, rest, unused);

	    if (!plain.indices.empty ()) {
		made.push_back (std::move (plain));
	    }
	}

	return made;
    }
}

namespace {
    // a json number as the int the compiler reads: the fraction is cut off, a number out of the int range becomes the
    // smallest int (the x86 conversion)
    int jsonInt (const nlohmann::json& value) {
	const double number = value.get<double> ();

	if (!(number > -2147483649.0 && number < 2147483648.0)) {
	    return std::numeric_limits<int>::min ();
	}

	return static_cast<int> (number);
    }

    // the same, a number below 1 is 0
    int nonNegativeInt (const nlohmann::json& value) { return std::max (jsonInt (value), 0); }
}

namespace {
    const nlohmann::json* arrayOf (const nlohmann::json& object, const char* key) {
	return object.contains (key) && object[key].is_array () ? &object[key] : nullptr;
    }

    const std::string* stringOf (const nlohmann::json& object, const char* key) {
	if (!object.contains (key) || !object[key].is_string ()) {
	    return nullptr;
	}

	return &object[key].get_ref<const std::string&> ();
    }

    template <typename Each> void forEachObject (const nlohmann::json& editor, const char* key, Each&& each) {
	const nlohmann::json* entries = arrayOf (editor, key);

	if (entries == nullptr) {
	    return;
	}

	for (const nlohmann::json& entry : *entries) {
	    if (entry.is_object ()) {
		each (entry);
	    }
	}
    }

    // clip ids by animation name: a whole number of 0 or more, an animation without one takes the next free id
    void readAnimationIds (const nlohmann::json& editor, SkeletalOptions& options) {
	if (!editor.contains ("animationmapping") || !editor["animationmapping"].is_object ()) {
	    return;
	}

	for (const auto& [name, value] : editor["animationmapping"].items ()) {
	    if (value.is_number_unsigned () || (value.is_number_integer () && value.get<int64_t> () >= 0)) {
		options.animationIds[name] = static_cast<uint32_t> (value.get<uint64_t> ());
	    } else if (value.is_number_float ()) {
		const double number = value.get<double> ();

		if (number >= 0.0 && number < 1.844674407370955e19 && std::fmod (number, 1.0) == 0.0) {
		    options.animationIds[name] = static_cast<uint32_t> (static_cast<uint64_t> (number));
		}
	    }
	}
    }

    void readAttachments (const nlohmann::json& editor, SkeletalOptions& options) {
	forEachObject (editor, "attachments", [&options] (const nlohmann::json& entry) {
	    const std::string* name = stringOf (entry, "name");
	    const std::string* bone = stringOf (entry, "bone");
	    const std::string* transform = stringOf (entry, "transform");

	    if (name != nullptr && bone != nullptr && transform != nullptr) {
		options.attachments.push_back ({ *name, *bone, *transform });
	    }
	});
    }

    void readEvents (const nlohmann::json& editor, SkeletalOptions& options) {
	forEachObject (editor, "events", [&options] (const nlohmann::json& entry) {
	    if (!hasString (entry, "name") || !entry.contains ("frame") || !entry["frame"].is_number ()) {
		return;
	    }

	    const bool clipNumber = hasNumber (entry, "clip");
	    const std::string* animation = stringOf (entry, "animation");

	    if (!clipNumber && animation == nullptr) {
		return;
	    }

	    EventSpec event;

	    event.name = entry["name"].get<std::string> ();
	    event.frame = jsonInt (entry["frame"]);
	    event.hasClip = clipNumber;
	    event.clip = clipNumber ? static_cast<uint64_t> (static_cast<int64_t> (entry["clip"].get<double> ())) : 0;
	    event.animation = animation != nullptr ? *animation : std::string ();
	    options.events.push_back (std::move (event));
	});
    }

    void readConstraints (const nlohmann::json& editor, SkeletalOptions& options) {
	forEachObject (editor, "constraints", [&options] (const nlohmann::json& entry) {
	    const std::string* bone = stringOf (entry, "bone");

	    if (bone != nullptr && entry.contains ("config") && entry["config"].is_object ()) {
		options.constraints.emplace_back (*bone, entry["config"].dump ());
	    }
	});
    }

    void readAdditionalFiles (const nlohmann::json& editor, SkeletalOptions& options) {
	const nlohmann::json* entries = arrayOf (editor, "additionalfiles");

	if (entries == nullptr) {
	    return;
	}

	for (const nlohmann::json& file : *entries) {
	    if (file.is_string ()) {
		options.additionalFiles.push_back (file.get<std::string> ());
	    }
	}
    }

    std::optional<CutClip> readCutClip (const nlohmann::json& entry) {
	const auto field = [&entry] (const char* key) -> const nlohmann::json* {
	    return entry.contains (key) ? &entry[key] : nullptr;
	};
	const auto has = [&field] (const char* key, bool (nlohmann::json::*type) () const) {
	    const nlohmann::json* value = field (key);

	    return value != nullptr && (value->*type) ();
	};

	if (!has ("id", &nlohmann::json::is_number) || !has ("name", &nlohmann::json::is_string)
	    || !has ("animation", &nlohmann::json::is_string) || !has ("start", &nlohmann::json::is_number)
	    || !has ("end", &nlohmann::json::is_number)) {
	    return std::nullopt;
	}

	CutClip clip;

	clip.id = static_cast<uint32_t> (static_cast<int64_t> (field ("id")->get<double> ()));
	clip.name = field ("name")->get<std::string> ();
	clip.animation = field ("animation")->get<std::string> ();
	clip.start = nonNegativeInt (*field ("start"));
	clip.end = nonNegativeInt (*field ("end"));

	if (has ("matchloop", &nlohmann::json::is_boolean)) {
	    clip.matchLoop = field ("matchloop")->get<bool> ();
	}

	if (has ("rootmotion", &nlohmann::json::is_string)) {
	    clip.rootMotion = field ("rootmotion")->get<std::string> ();
	}

	if (has ("motionflags", &nlohmann::json::is_number)) {
	    clip.motionFlags = static_cast<uint32_t> (jsonInt (*field ("motionflags"))) & 0x1F800u;
	}

	if (has ("frameoffset", &nlohmann::json::is_number)) {
	    clip.frameOffset = static_cast<uint32_t> (jsonInt (*field ("frameoffset")));
	}

	return clip;
    }

    void readClips (const nlohmann::json& editor, SkeletalOptions& options) {
	forEachObject (editor, "clips", [&options] (const nlohmann::json& entry) {
	    if (std::optional<CutClip> clip = readCutClip (entry)) {
		options.clips.push_back (std::move (*clip));
	    }
	});
    }

    void appendAnimations (SkeletalOptions& options, const std::string& fbx) {
	try {
	    Assimp::Scene extra = Assimp::importFbxScene (fbx);

	    Assimp::postProcess (extra);

	    for (Assimp::Animation& animation : extra.animations) {
		options.extraAnimations.push_back (std::move (animation));
	    }
	} catch (const std::exception&) { }
    }
}

SkeletalOptions skeletalOptionsFromJson (const std::string& json) {
    SkeletalOptions options;
    const auto document = nlohmann::json::parse (json, nullptr, false);

    if (!document.is_object () || !document.contains ("editor") || !document["editor"].is_object ()) {
	return options;
    }

    const nlohmann::json& editor = document["editor"];

    options.fixBugs = boolField (editor, "fixbugs", options.fixBugs);

    readAnimationIds (editor, options);
    readAttachments (editor, options);
    readEvents (editor, options);
    readConstraints (editor, options);
    readAdditionalFiles (editor, options);
    readClips (editor, options);

    return options;
}

void loadAdditionalAnimations (SkeletalOptions& options, const std::string& fbxPath) {
    namespace fs = std::filesystem;

    if (options.additionalFiles.empty ()) {
	return;
    }

    fs::path models = fs::path (fbxPath).parent_path ();

    while (!models.empty () && models.filename () != "models" && models.has_parent_path ()
	   && models.parent_path () != models) {
	models = models.parent_path ();
    }

    if (models.filename () != "models") {
	return;
    }

    for (const std::string& file : options.additionalFiles) {
	const fs::path path = models.parent_path () / file;
	std::error_code failure;

	if (!fs::is_regular_file (path, failure)) {
	    continue;
	}

	try {
	    appendAnimations (options, readText (path));
	} catch (const std::exception&) { }
    }
}

void loadAdditionalAnimations (
    SkeletalOptions& options, const std::function<std::optional<std::string> (const std::string& path)>& read
) {
    for (const std::string& file : options.additionalFiles) {
	if (const std::optional<std::string> text = read (file)) {
	    appendAnimations (options, *text);
	}
    }
}

namespace {
    using Assimp::Animation;
    using Assimp::Bone;
    using Assimp::Material;
    using Assimp::Mesh;
    using Assimp::MorphChannel;
    using Assimp::MorphKey;
    using Assimp::Node;
    using Assimp::NodeAnimation;
    using Assimp::Scene;
    using Assimp::Vec3;
    using Assimp::VectorKey;
    using Assimp::VertexWeight;

    constexpr float EPSILON = 1.1920929e-7f;
    constexpr float FLOAT_MAX = 3.4028235e38f;
    constexpr size_t MAX_BONES = 128;

    struct Capsule {
	vec3 half { 0.0f };
	mat4 matrix { 1.0f };
    };

    struct Attachment {
	uint16_t bone = 0;
	std::string name;
	std::array<float, 16> matrix {};
    };

    struct IkControllerOut {
	int bone = 0;
	int type = 0;
	vec3 origin { 0.0f };
	int anchor = -1;
	bool planted = false;
    };

    std::array<float, 16> flat (const mat4& m) {
	std::array<float, 16> out {};

	for (int c = 0; c < 4; c++) {
	    for (int r = 0; r < 4; r++) {
		out[static_cast<size_t> (c * 4 + r)] = m[c][r];
	    }
	}

	return out;
    }

    void writeMatrix (Writer& w, const mat4& m) {
	for (int c = 0; c < 4; c++) {
	    for (int r = 0; r < 4; r++) {
		w.f32 (m[c][r]);
	    }
	}
    }

    void patchLength (Writer& w, size_t at, uint32_t value) { std::memcpy (w.out.data () + at, &value, 4); }

    std::array<float, 3> turnVector (const mat4& matrix, const Vec3& n) {
	std::array<float, 3> r {};

	for (int row = 0; row < 3; row++) {
	    r[static_cast<size_t> (row)] = (matrix[0][row] * n[0] + matrix[1][row] * n[1]) + matrix[2][row] * n[2];
	}

	return r;
    }

    void fillVertices (OutMesh& out, const Mesh& source, const mat4& matrix) {
	for (size_t v = 0; v < source.positions.size (); v++) {
	    const vec4 p = PuppetMath::transform (
		matrix, vec4 (source.positions[v][0], source.positions[v][1], source.positions[v][2], 1.0f)
	    );

	    out.positions.insert (out.positions.end (), { p.x, p.y, p.z });

	    auto normal = turnVector (matrix, source.normals[v]);
	    // a mesh without texture coordinates has no tangents to turn: the compiler leaves its default direction
	    auto tangent = source.uv[0].empty () ? source.tangents[v] : turnVector (matrix, source.tangents[v]);

	    Parts::normalizeReciprocal (normal.data ());
	    Parts::normalizeReciprocal (tangent.data ());
	    out.normals.insert (out.normals.end (), normal.begin (), normal.end ());
	    out.tangents.insert (out.tangents.end (), { tangent[0], tangent[1], tangent[2], source.handedness[v] });

	    out.uv.push_back (source.uv[0].empty () ? 0.0f : source.uv[0][v][0]);
	    out.uv.push_back (source.uv[0].empty () ? 1.0f : 1.0f - source.uv[0][v][1]);
	}

	for (const auto& face : source.faces) {
	    out.indices.insert (out.indices.end (), face.begin (), face.end ());
	}
    }

    // every vertex with a weight sum other than one is scaled to one, one without weights follows its first bone
    void normaliseWeights (OutMesh& out, size_t count) {
	for (size_t v = 0; v < count; v++) {
	    float* weights = &out.boneWeights[v * 4];

	    if (weights[0] == 0.0f && weights[1] == 0.0f && weights[2] == 0.0f && weights[3] == 0.0f) {
		weights[0] = 1.0f;
		continue;
	    }

	    const float sum
		= ((std::fabs (weights[1]) + std::fabs (weights[0])) + std::fabs (weights[2])) + std::fabs (weights[3]);

	    if (sum > EPSILON && std::fabs (1.0f - sum) > EPSILON) {
		for (int i = 0; i < 4; i++) {
		    weights[i] = weights[i] / sum;
		}
	    }
	}
    }

    mat4 localAt (const Frame& frame) {
	mat4 translation (1.0f);

	translation[3] = vec4 (frame.origin[0], frame.origin[1], frame.origin[2], 1.0f);

	const mat4 rotation
	    = PuppetMath::eulerMatrix (vec3 (frame.angles[0], frame.angles[1], frame.angles[2]), vec3 (0.0f));

	return columnScaled (PuppetMath::multiply (translation, rotation), frame.scale);
    }

    std::vector<mat4> worldsAt (const std::vector<OutBone>& bones, const Clip& clip, int frame) {
	std::vector<mat4> world (bones.size ());

	for (size_t k = 0; k < bones.size (); k++) {
	    const mat4 local = localAt (clip.tracks[k][static_cast<size_t> (frame)]);

	    world[k] = bones[k].parent < 0 ? local
					   : PuppetMath::multiply (world[static_cast<size_t> (bones[k].parent)], local);
	}

	return world;
    }

    using AxisKeys = std::array<std::vector<PuppetMath::Key>, 3>;

    AxisKeys vectorKeys (const std::vector<VectorKey>& source) {
	AxisKeys keys;

	for (const VectorKey& key : source) {
	    for (size_t axis = 0; axis < 3; axis++) {
		PuppetMath::Key k;

		k.frame = static_cast<int> (key.time);
		k.value = key.value[axis];
		keys[axis].push_back (k);
	    }
	}

	return keys;
    }

    AxisKeys rotationKeys (const NodeAnimation& channel) {
	AxisKeys keys;
	std::array<float, 3> previous { 0, 0, 0 };

	for (size_t i = 0; i < channel.rotations.size (); i++) {
	    const auto raw = eulerOf (rotationOf (channel.rotations[i].value));
	    std::array<float, 3> adjusted = raw;

	    if (i > 0) {
		for (size_t axis = 0; axis < 3; axis++) {
		    const float difference = raw[axis] - previous[axis];

		    if (difference > glm::pi<float> ()) {
			adjusted[axis] = raw[axis] - glm::two_pi<float> ();
		    } else if (difference < -glm::pi<float> ()) {
			adjusted[axis] = raw[axis] + glm::two_pi<float> ();
		    }
		}
	    }

	    previous = adjusted;

	    for (size_t axis = 0; axis < 3; axis++) {
		PuppetMath::Key k;

		k.frame = static_cast<int> (channel.rotations[i].time);
		k.value = adjusted[axis];
		keys[axis].push_back (k);
	    }
	}

	return keys;
    }

    std::vector<Frame> bakeChannel (const NodeAnimation& channel, int length) {
	const AxisKeys position = vectorKeys (channel.positions);
	const AxisKeys scaling = vectorKeys (channel.scalings);
	const AxisKeys angles = rotationKeys (channel);
	std::array<std::vector<float>, 3> p, s, a;

	for (size_t axis = 0; axis < 3; axis++) {
	    p[axis] = PuppetMath::sample (position[axis], length);
	    s[axis] = PuppetMath::sample (scaling[axis], length);
	    a[axis] = PuppetMath::sample (angles[axis], length);
	}

	std::vector<Frame> frames;

	for (int f = 0; f < length; f++) {
	    Frame frame;
	    const auto i = static_cast<size_t> (f);

	    frame.origin = { p[0][i], p[1][i], p[2][i] };
	    frame.angles = { a[0][i], a[1][i], a[2][i] };
	    frame.scale = { s[0][i], s[1][i], s[2][i] };
	    frames.push_back (frame);
	}

	return frames;
    }

    Frame restFrame (const mat4& m) {
	Frame frame;

	frame.origin = { m[3][0], m[3][1], m[3][2] };
	frame.scale = { glm::length (vec3 (m[0])), glm::length (vec3 (m[1])), glm::length (vec3 (m[2])) };
	frame.angles = eulerOf (m);

	return frame;
    }

    std::vector<float> bakeShape (const std::vector<PuppetMath::Key>& keys, int length) {
	std::vector<float> samples (static_cast<size_t> (length) + 1, 0.0f);

	if (keys.empty ()) {
	    return samples;
	}

	const std::vector<float> baked = PuppetMath::sample (keys, length);

	for (size_t f = 0; f < static_cast<size_t> (length); f++) {
	    samples[f] = baked[f];
	}

	samples[static_cast<size_t> (length)] = samples.front ();

	return samples;
    }

    bool anyNonzero (const std::vector<float>& values) {
	return std::any_of (values.begin (), values.end (), [] (float value) { return std::fabs (value) >= EPSILON; });
    }

    std::array<float, 16> parseTransform (const std::string& text) { return spacedFloats<16> (text); }

    struct ChildReach {
	float longest = 0.0f;
	size_t children = 0;
	std::array<float, 3> offset { 0, 0, 0 };
    };

    ChildReach reachOfChildren (
	const std::vector<OutBone>& bones, const std::vector<mat4>& worlds, const std::vector<mat4>& toBone, size_t k
    ) {
	ChildReach reach;

	for (size_t child = 0; child < bones.size (); child++) {
	    if (child == k || bones[child].parent != static_cast<int> (k)) {
		continue;
	    }

	    reach.children++;

	    const float dx = worlds[child][3][0] - worlds[k][3][0];
	    const float dy = worlds[child][3][1] - worlds[k][3][1];
	    const float dz = worlds[child][3][2] - worlds[k][3][2];
	    const float distance = std::sqrt ((dy * dy + dx * dx) + dz * dz);

	    if (distance < reach.longest) {
		continue;
	    }

	    reach.longest = distance;

	    const vec4 local = PuppetMath::transform (toBone[k], vec4 (dx, dy, dz, 0.0f));

	    reach.offset = { local.x, local.y, local.z };
	}

	return reach;
    }

    // Turns an Assimp scene into the model the compiler writes: first the skeleton and the meshes, then the clips with
    // their cuts, events, attachments and constraints, last the file
    class SkeletalCompiler {
    public:
	SkeletalCompiler (
	    const Scene& scene, bool skinning, const std::function<std::string (const std::string&)>& materialPath,
	    const SkeletalOptions& options
	) : scene (scene), skinning (skinning), materialPath (materialPath), options (options) { }

	SkeletalModel compile () {
	    collectNodes ();
	    collectMeshWorlds ();
	    markSkinnedBones ();
	    markAncestors ();
	    linkKeptBones ();
	    orderBones ();
	    placeBones ();
	    bindPose ();
	    buildMeshes ();
	    buildCapsules ();
	    buildAnimationClips ();
	    buildCutClips ();
	    attachEvents ();
	    buildAttachments ();
	    buildIk ();
	    applyConstraints ();

	    Writer w;

	    writeMeshes (w);
	    writeSkeleton (w);
	    writeAttachments (w);
	    writeClips (w);
	    writeMorphs (w);
	    fillResult (std::move (w.out));

	    return std::move (result);
	}

    private:
	const Scene& scene;
	const bool skinning;
	const std::function<std::string (const std::string&)>& materialPath;
	const SkeletalOptions& options;

	std::map<std::string, std::unique_ptr<Record>> records;
	MsvcOrder order;
	std::map<unsigned, std::string> meshNode;
	std::map<unsigned, mat4> meshWorld;
	std::vector<Record*> bones;
	std::map<std::string, int> indexOf;
	std::vector<OutBone> outBones;
	std::vector<mat4> bindGlobal;
	std::vector<mat4> inverseBind;
	std::vector<OutMesh> meshes;
	std::map<std::string, size_t> morphMeshOf;
	std::map<std::string, std::map<std::string, size_t>> shapeOf;
	std::vector<Capsule> capsules;
	std::vector<Clip> clips;
	uint64_t nextClipId = 1;
	std::vector<Attachment> attachments;
	std::vector<Ik::Set> ikSets;
	std::vector<IkControllerOut> ikControllers;
	std::vector<bool> ikJoint;
	SkeletalModel result;

	void collectNodes () {
	    std::vector<const Node*> stack { scene.root.get () };

	    while (!stack.empty ()) {
		const Node* node = stack.back ();

		stack.pop_back ();

		for (const auto& child : node->children) {
		    stack.push_back (child.get ());
		}

		if (records.count (node->name)) {
		    continue;
		}

		records[node->name] = makeRecord (*node);
		order.insert (node->name);
	    }
	}

	std::unique_ptr<Record> makeRecord (const Node& node) {
	    auto record = std::make_unique<Record> ();

	    record->name = node.name;
	    record->parent = node.parent == nullptr || node.parent == &node ? std::string () : node.parent->name;
	    record->local = fromAssimp (node.transform);

	    for (const unsigned mesh : node.meshes) {
		if (scene.meshes[mesh].bones.empty ()) {
		    record->meshes.push_back (mesh);
		    meshNode[mesh] = node.name;
		    // a node that carries a mesh without bones is a bone of its own (the mesh follows it with the
		    // weight 1)
		    record->skinned = true;
		    record->ancestor = true;
		}
	    }

	    return record;
	}

	void collectMeshWorlds () {
	    const std::function<void (const Node&, const mat4&)> walk = [&] (const Node& node, const mat4& parent) {
		const mat4 world = PuppetMath::multiply (parent, fromAssimp (node.transform));

		for (const unsigned mesh : node.meshes) {
		    meshWorld[mesh] = world;
		}

		for (const auto& child : node.children) {
		    walk (*child, world);
		}
	    };

	    walk (*scene.root, mat4 (1.0f));
	}

	void markSkinnedBones () {
	    for (const Mesh& mesh : scene.meshes) {
		for (const Bone& bone : mesh.bones) {
		    const auto found = records.find (bone.name);

		    if (found == records.end ()) {
			continue;
		    }

		    found->second->skinned = true;
		    found->second->ancestor = true;
		    found->second->cluster = true;
		    found->second->offset = fromAssimp (bone.offset);
		}
	    }
	}

	void markAncestors () {
	    for (const auto& [name, record] : records) {
		if (!record->skinned) {
		    continue;
		}

		std::string at = record->parent;

		while (!at.empty ()) {
		    const auto found = records.find (at);

		    if (found == records.end ()) {
			break;
		    }

		    found->second->ancestor = true;
		    at = found->second->parent;
		}
	    }
	}

	// the kept records get their children in the compiler's hash order, the others leave that order
	void linkKeptBones () {
	    for (const std::string& name : order.order ()) {
		Record* record = records.at (name).get ();

		if (record->ancestor) {
		    const auto parent = records.find (record->parent);

		    if (parent != records.end ()) {
			parent->second->children.push_back (record);
		    }
		} else {
		    order.erase (name);
		}
	    }

	    const size_t kept = std::count_if (records.begin (), records.end (), [] (const auto& entry) {
		return entry.second->ancestor;
	    });

	    if (kept > MAX_BONES) {
		throw std::runtime_error ("the model has more than 128 bones");
	    }
	}

	void orderBones () {
	    const auto root = records.find (scene.root->name);

	    if (root != records.end () && root->second->ancestor) {
		std::deque<Record*> queue { root->second.get () };

		while (!queue.empty ()) {
		    Record* record = queue.front ();

		    queue.pop_front ();
		    record->index = static_cast<int> (bones.size ());
		    bones.push_back (record);

		    for (Record* child : record->children) {
			queue.push_back (child);
		    }
		}
	    }

	    if (bones.empty ()) {
		throw std::runtime_error ("the model has no skeleton");
	    }

	    for (Record* record : bones) {
		indexOf[record->name] = record->index;
	    }
	}

	[[nodiscard]] int parentIndexOf (size_t k) const {
	    for (size_t j = 0; j < bones.size (); j++) {
		if (bones[j]->name == bones[k]->parent && j != k) {
		    return static_cast<int> (j);
		}
	    }

	    return -1;
	}

	// the output bones: global bind matrices from the nodes' own transforms and the offset matrices of the skinned
	// bones give each bone's matrix relative to its parent
	void placeBones () {
	    std::vector<mat4> nodeGlobal (bones.size ());
	    std::vector<mat4> offsets (bones.size ());

	    for (size_t k = 0; k < bones.size (); k++) {
		offsets[k] = bones[k]->offset;
		nodeGlobal[k] = bones[k]->parent.empty ()
		    ? bones[k]->local
		    : PuppetMath::multiply (
			  nodeGlobal[static_cast<size_t> (indexOf[bones[k]->parent])], bones[k]->local
		      );
	    }

	    for (size_t k = 0; k < bones.size (); k++) {
		OutBone bone;
		Record* record = bones[k];

		bone.name = record->name;
		bone.skinned = record->skinned;
		bone.record = record;
		bone.matrix = record->local;
		bone.parent = parentIndexOf (k);

		// a bone that carries only a mesh keeps its node's matrix; the others follow their offset matrices
		if (bone.parent >= 0 && (!record->skinned || record->cluster)) {
		    const auto p = static_cast<size_t> (bone.parent);

		    if (bones[p]->skinned) {
			bone.matrix = PuppetMath::multiply (PuppetMath::inverse (offsets[p]), offsets[k]);
		    } else if (record->skinned) {
			bone.matrix = PuppetMath::multiply (PuppetMath::inverse (nodeGlobal[p]), offsets[k]);
		    }
		}

		outBones.push_back (bone);
	    }
	}

	void bindPose () {
	    bindGlobal.resize (bones.size ());

	    for (size_t k = 0; k < outBones.size (); k++) {
		bindGlobal[k] = outBones[k].parent < 0
		    ? outBones[k].matrix
		    : PuppetMath::multiply (bindGlobal[static_cast<size_t> (outBones[k].parent)], outBones[k].matrix);
		inverseBind.push_back (PuppetMath::inverse (bindGlobal[k]));

		if (!bones[k]->cluster) {
		    for (const unsigned mesh : bones[k]->meshes) {
			meshWorld[mesh] = bindGlobal[k];
		    }
		}
	    }
	}

	void buildMeshes () {
	    for (size_t m = 0; m < scene.meshes.size (); m++) {
		const Mesh& source = scene.meshes[m];
		const auto world = meshWorld.find (static_cast<unsigned> (m));
		const mat4 matrix = world == meshWorld.end () ? mat4 (1.0f) : world->second;
		OutMesh out = convertMesh (source, matrix);

		assignWeights (out, source, m);
		addPieces (source, std::move (out), matrix);
	    }
	}

	OutMesh convertMesh (const Mesh& source, const mat4& matrix) {
	    OutMesh out;
	    const Material& material
		= source.material < scene.materials.size () ? scene.materials[source.material] : Material {};

	    out.label = fileStem (!material.texture.empty () ? material.texture : material.name);

	    if (!material.texture.empty ()) {
		result.textureOfMaterial[out.label] = material.texture;
	    }

	    fillVertices (out, source, matrix);

	    return out;
	}

	[[nodiscard]] uint32_t boneIndexOf (const std::string& name) const {
	    const auto found = indexOf.find (name);

	    return found == indexOf.end () ? 0u : static_cast<uint32_t> (found->second);
	}

	// four bone slots a vertex: the weights of the mesh's bones in the order the bones list them, or the one bone
	// of a rigid mesh
	void assignWeights (OutMesh& out, const Mesh& source, size_t m) {
	    const size_t count = source.positions.size ();

	    out.boneIndices.assign (count * 4, 0);
	    out.boneWeights.assign (count * 4, 0.0f);

	    const auto rigid = meshNode.find (static_cast<unsigned> (m));

	    if (rigid != meshNode.end ()) {
		const uint32_t boneIndex = boneIndexOf (rigid->second);

		for (size_t v = 0; v < count; v++) {
		    out.boneIndices[v * 4] = boneIndex;
		    out.boneWeights[v * 4] = 1.0f;
		}
	    } else {
		for (const Bone& bone : source.bones) {
		    const uint32_t boneIndex = boneIndexOf (bone.name);

		    for (const VertexWeight& w : bone.weights) {
			for (size_t slot = 0; slot < 4; slot++) {
			    if (out.boneWeights[w.vertex * 4 + slot] == 0.0f) {
				out.boneWeights[w.vertex * 4 + slot] = w.weight;
				out.boneIndices[w.vertex * 4 + slot] = boneIndex;
				break;
			    }
			}
		    }
		}
	    }

	    normaliseWeights (out, count);
	}

	void addPieces (const Mesh& source, OutMesh&& out, const mat4& matrix) {
	    std::vector<OutMesh> pieces
		= source.animMeshes.empty () ? std::vector<OutMesh> {} : splitMorph (source, out, matrix);

	    if (pieces.empty ()) {
		pieces.push_back (std::move (out));
	    } else if (!pieces.front ().shapes.empty ()) {
		morphMeshOf[source.name] = meshes.size ();

		auto& byName = shapeOf[source.name];

		for (size_t k = 0; k < source.animMeshes.size (); k++) {
		    byName[source.animMeshes[k].name] = k;
		}
	    }

	    for (OutMesh& piece : pieces) {
		meshes.push_back (std::move (piece));
		result.materials.push_back (meshes.back ().label);
	    }
	}

	// --- the capsules: the box of the vertices a bone weighs above one half, in the bone's bind space

	void buildCapsules () {
	    std::vector<vec3> low (bones.size (), vec3 (FLOAT_MAX));
	    std::vector<vec3> high (bones.size (), vec3 (-FLOAT_MAX));

	    for (const OutMesh& mesh : meshes) {
		for (size_t slot = 0; slot < mesh.boneWeights.size (); slot++) {
		    if (!(mesh.boneWeights[slot] > 0.5f)) {
			continue;
		    }

		    const size_t bone = mesh.boneIndices[slot];
		    const size_t vertex = slot / 4;
		    const vec4 p = PuppetMath::transform (
			inverseBind[bone],
			vec4 (
			    mesh.positions[vertex * 3], mesh.positions[vertex * 3 + 1], mesh.positions[vertex * 3 + 2],
			    1.0f
			)
		    );

		    low[bone] = glm::min (low[bone], vec3 (p));
		    high[bone] = glm::max (high[bone], vec3 (p));
		}
	    }

	    capsules.assign (bones.size (), {});

	    for (size_t k = 0; k < bones.size (); k++) {
		if (!(high[k].x > low[k].x)) {
		    continue;
		}

		const vec3 extent = high[k] - low[k];
		const vec3 center = low[k] + extent * 0.5f;
		const vec4 origin = PuppetMath::transform (
		    inverseBind[k], vec4 (bindGlobal[k][3][0], bindGlobal[k][3][1], bindGlobal[k][3][2], 1.0f)
		);

		capsules[k].half = extent * 0.5f;
		capsules[k].matrix = mat4 (1.0f);
		capsules[k].matrix[3] = vec4 (center - vec3 (origin), 1.0f);
	    }
	}

	[[nodiscard]] std::array<float, 6> boxOfFrames (const Clip& clip, int from, int to) const {
	    vec3 minimum (FLOAT_MAX), maximum (-FLOAT_MAX);

	    for (int f = from; f <= to; f++) {
		const std::vector<mat4> world = worldsAt (outBones, clip, f);

		for (size_t k = 0; k < bones.size (); k++) {
		    const mat4 box = PuppetMath::multiply (world[k], capsules[k].matrix);

		    for (int corner = 0; corner < 8; corner++) {
			const vec3 sign (
			    (corner & 1) ? 1.0f : -1.0f, (corner & 2) ? 1.0f : -1.0f, (corner & 4) ? 1.0f : -1.0f
			);
			const vec4 moved = PuppetMath::transform (box, vec4 (capsules[k].half * sign, 1.0f));

			minimum = glm::min (minimum, vec3 (moved));
			maximum = glm::max (maximum, vec3 (moved));
		    }
		}
	    }

	    return { minimum.x, minimum.y, minimum.z, maximum.x, maximum.y, maximum.z };
	}

	void buildAnimationClips () {
	    std::vector<const Animation*> animations;

	    animations.reserve (scene.animations.size ());
	    for (const Animation& animation : scene.animations) {
		animations.push_back (&animation);
	    }

	    for (const Animation& animation : options.extraAnimations) {
		animations.push_back (&animation);
	    }

	    for (const Animation* animation : animations) {
		clips.push_back (bakeAnimation (*animation));
	    }
	}

	Clip bakeAnimation (const Animation& animation) {
	    Clip clip;
	    const auto mapped = options.animationIds.find (animation.name);

	    clip.id = mapped != options.animationIds.end () ? mapped->second : nextClipId++;
	    clip.name = animation.name;
	    clip.length = static_cast<int> (std::fmax (animation.duration, 0.0));
	    clip.fps = animation.ticksPerSecond == 0.0 ? 30.0f : static_cast<float> (animation.ticksPerSecond);

	    if (clip.length < 1) {
		throw std::runtime_error ("an animation of the model is shorter than one frame");
	    }

	    clip.tracks.assign (bones.size (), {});

	    for (const NodeAnimation& channel : animation.channels) {
		const auto found = indexOf.find (channel.node);

		if (found != indexOf.end ()) {
		    clip.tracks[static_cast<size_t> (found->second)] = bakeChannel (channel, clip.length);
		}
	    }

	    for (size_t k = 0; k < bones.size (); k++) {
		if (clip.tracks[k].empty ()) {
		    clip.tracks[k].assign (static_cast<size_t> (clip.length), restFrame (outBones[k].matrix));
		}
	    }

	    for (auto& frames : clip.tracks) {
		frames.push_back (frames.front ());
	    }

	    bakeMorphTracks (clip, animation);
	    clip.bounds = boxOfFrames (clip, 0, clip.length);

	    return clip;
	}

	// the weight tracks of the blend shapes: the keys of a channel (named after a scene mesh) go to the shapes of
	// that mesh's morph mesh, a shape with a sample that is not zero gets a track of `length` baked frames and a
	// copy of the first
	void bakeMorphTracks (Clip& clip, const Animation& animation) const {
	    clip.morph.assign (meshes.size (), {});

	    for (const MorphChannel& channel : animation.morphChannels) {
		const auto mesh = std::find_if (scene.meshes.begin (), scene.meshes.end (), [&channel] (const Mesh& m) {
		    return m.name == channel.name;
		});

		if (mesh == scene.meshes.end ()) {
		    continue;
		}

		// a mesh without a morph mesh (no vertex moved far enough) has no entry in the compiler's maps, and a
		// lookup that finds nothing gives 0: the weights of every shape go to the shape 0 of output mesh 0
		const auto morphMesh = morphMeshOf.find (channel.name);
		const size_t outputMesh = morphMesh == morphMeshOf.end () ? 0 : morphMesh->second;
		const auto keys = shapeKeys (channel, *mesh);

		for (size_t shape = 0; shape < keys.size (); shape++) {
		    std::vector<float> samples = bakeShape (keys[shape], clip.length);

		    if (anyNonzero (samples)) {
			clip.morph[outputMesh].push_back ({ static_cast<unsigned> (shape), std::move (samples) });
		    }
		}
	    }
	}

	[[nodiscard]] std::vector<std::vector<PuppetMath::Key>>
	shapeKeys (const MorphChannel& channel, const Mesh& mesh) const {
	    const auto shapes = shapeOf.find (channel.name);
	    std::vector<size_t> shapeOfValue;
	    std::vector<bool> shapeKnown;

	    for (const Assimp::AnimMesh& anim : mesh.animMeshes) {
		const auto found = shapes == shapeOf.end () ? std::map<std::string, size_t>::const_iterator {}
							    : shapes->second.find (anim.name);
		const bool known = shapes != shapeOf.end () && found != shapes->second.end ();

		shapeOfValue.push_back (known ? found->second : 0);
		shapeKnown.push_back (known);
	    }

	    std::vector<std::vector<PuppetMath::Key>> keys (mesh.animMeshes.size ());

	    for (const MorphKey& key : channel.keys) {
		for (size_t j = 0; j < key.values.size (); j++) {
		    if (key.values[j] >= shapeOfValue.size () || (options.fixBugs && !shapeKnown[key.values[j]])) {
			continue;
		    }

		    PuppetMath::Key k;

		    k.frame = static_cast<int> (key.time);
		    k.value = static_cast<float> (key.weights[j]);
		    keys[shapeOfValue[key.values[j]]].push_back (k);
		}
	    }

	    return keys;
	}

	void buildCutClips () {
	    const size_t animationClips = clips.size ();

	    for (const CutClip& cut : options.clips) {
		// the original looks among the animations only (a cut clip as a source gives garbage); fixed, a clip
		// cut earlier is cut again: its frames are frames of its own source
		const size_t searched = options.fixBugs ? clips.size () : animationClips;
		size_t chained = 0;

		while (chained < searched && clips[chained].name != cut.animation) {
		    chained++;
		}

		if (chained < searched) {
		    clips.push_back (cutClip (cut, chained));
		}
	    }
	}

	[[nodiscard]] Clip cutClip (const CutClip& cut, size_t chained) const {
	    size_t found = chained;
	    uint32_t shift = 0;

	    while (clips[found].cut) {
		shift += clips[found].start;
		found = clips[found].source;
	    }

	    const Clip& source = clips[found];
	    const auto length = static_cast<uint32_t> (source.length);
	    uint32_t from = cut.start < 0 ? 0u : static_cast<uint32_t> (cut.start);
	    uint32_t to = cut.end < 0 ? 0u : static_cast<uint32_t> (cut.end);

	    if (shift > 0) {
		// the numbers count from the first frame of the clip that was cut, not of the animation
		from = std::min (from + shift, static_cast<uint32_t> (clips[chained].end));
		to = std::min (to + shift, static_cast<uint32_t> (clips[chained].end));
	    }

	    const uint32_t start = std::min (from, length);
	    const uint32_t end = std::max (std::min (to, length), start);
	    Clip clip;

	    clip.id = cut.id;
	    clip.name = cut.name;
	    clip.mode.clear ();
	    clip.fps = source.fps;
	    clip.length = static_cast<int> (end - start);
	    clip.flags = 1;
	    clip.cut = true;
	    clip.source = static_cast<uint16_t> (found);
	    clip.start = start;
	    clip.end = end;

	    const auto bone = indexOf.find (cut.rootMotion);

	    if (bone != indexOf.end ()) {
		clip.rootBone = static_cast<int32_t> (bone->second);
		clip.flags |= cut.motionFlags;
	    }

	    if (end > start) {
		clip.frameOffset = cut.frameOffset % (end - start);
	    }

	    clip.morph.assign (meshes.size (), {});

	    if (cut.matchLoop && end > start) {
		clip.flags |= 0x400;
		matchLoop (
		    clip, source, static_cast<int> (start), static_cast<int> (end), clip.rootBone, options.fixBugs
		);
	    }

	    clip.bounds = boxOfFrames (source, static_cast<int> (start), static_cast<int> (end));

	    return clip;
	}

	void attachEvents () {
	    for (const EventSpec& event : options.events) {
		Clip* target = eventTarget (event);

		if (target == nullptr) {
		    continue;
		}

		nlohmann::json text = nlohmann::json::object ();

		text["name"] = event.name;
		text["frame"] = event.frame;
		target->events.emplace_back (
		    static_cast<float> (1.0 / static_cast<double> (target->fps)) * static_cast<float> (event.frame),
		    text.dump ()
		);
	    }
	}

	Clip* eventTarget (const EventSpec& event) {
	    const bool byId = event.hasClip && event.clip != 0;

	    for (Clip& clip : clips) {
		const bool found = byId
		    ? clip.id == event.clip
		    : (options.fixBugs ? clip.name == event.animation : clip.name != event.animation);

		if (found) {
		    return &clip;
		}
	    }

	    return nullptr;
	}

	void buildAttachments () {
	    for (const AttachmentSpec& spec : options.attachments) {
		const auto bone = indexOf.find (spec.bone);

		if (bone == indexOf.end ()) {
		    continue;
		}

		Attachment attachment;

		attachment.bone = static_cast<uint16_t> (bone->second);
		attachment.name = spec.name;
		attachment.matrix = parseTransform (spec.transform);
		attachments.push_back (std::move (attachment));
	    }
	}

	// IK on a 3D model, which the original leaves out (its Model Editor offers no IK presets): the puppet window's
	// chain builder over the bones' bind positions, its sets and controllers written into MDLS like a puppet's, and
	// per clip one track per controller (a target follows its bone through the animation unless `lweiktarget` is
	// "rest", a pole follows the parent of its chain's base)
	void buildIk () {
	    namespace Templates = WallpaperEngine::Editor::ObjectTemplates;

	    ikJoint.assign (outBones.size (), false);

	    if (!options.fixBugs || options.constraints.empty ()) {
		return;
	    }

	    nlohmann::json rigBones = nlohmann::json::array ();

	    for (size_t k = 0; k < outBones.size (); k++) {
		char origin[96];

		std::snprintf (
		    origin, sizeof (origin), "%.9g %.9g %.9g", bindGlobal[k][3][0], bindGlobal[k][3][1],
		    bindGlobal[k][3][2]
		);

		nlohmann::json bone
		    = { { "name", outBones[k].name }, { "parent", outBones[k].parent }, { "origin", origin } };

		for (const auto& [name, config] : options.constraints) {
		    if (name == outBones[k].name) {
			const nlohmann::json parsed = nlohmann::json::parse (config, nullptr, false);

			if (parsed.is_object ()) {
			    bone["constraints"] = parsed;
			}
		    }
		}

		rigBones.push_back (std::move (bone));
	    }

	    // a chain needs length between its joints (the solver divides by it): a bone whose chain has two joints on
	    // the same spot in the bind pose stays without IK
	    for (size_t k = 0; k < outBones.size (); k++) {
		nlohmann::json& bone = rigBones[k];

		if (!bone.contains ("constraints") || !boolField (bone["constraints"], "ik")) {
		    continue;
		}

		int levels = ObjectTemplates::ikDepth (bone["constraints"]);

		for (int at = static_cast<int> (k);
		     at >= 0 && outBones[static_cast<size_t> (at)].parent >= 0 && levels > 0;
		     at = outBones[static_cast<size_t> (at)].parent, levels--) {
		    const auto up = static_cast<size_t> (outBones[static_cast<size_t> (at)].parent);

		    if (glm::length (bindPosition (static_cast<size_t> (at)) - bindPosition (up)) < 1e-4f) {
			bone["constraints"]["ik"] = false;

			break;
		    }
		}
	    }

	    nlohmann::json rig = { { "bones", rigBones } };

	    Templates::addIkData (rig);

	    if (!rig.contains ("iksets")) {
		return;
	    }

	    ikSets = Ik::readSets (
		rig["iksets"],
		[] (const nlohmann::json& value, const char*) {
		    return value.is_number_integer () ? value.get<uint32_t> () : 0u;
		},
		[&rigBones] (uint32_t endBone) {
		    return stringField (rigBones[endBone].value ("constraints", nlohmann::json::object ()), "ikm")
			== "rope";
		}
	    );

	    for (const Ik::Set& set : ikSets) {
		for (const Ik::Subbase& sub : set.subbases) {
		    for (const Ik::Chain& chain : sub.chains) {
			for (const uint32_t joint : chain.joints) {
			    ikJoint[joint] = true;
			}
		    }
		}
	    }

	    for (const auto& entry : rig.value ("controllers", nlohmann::json::array ())) {
		IkControllerOut controller;
		const auto origin = spacedFloats<3> (entry.value ("origin", std::string ()));

		controller.bone = entry.value ("id", 0);
		controller.type = entry.value ("type", 0);
		controller.origin = { origin[0], origin[1], origin[2] };

		if (controller.type == 0) {
		    const nlohmann::json& constraints = rigBones[static_cast<size_t> (controller.bone)];

		    controller.planted = constraints.contains ("constraints")
			&& stringField (constraints["constraints"], "lweiktarget") == "rest";
		    controller.anchor = controller.bone;
		} else {
		    controller.anchor = poleAnchor (controller.bone);
		}

		ikControllers.push_back (controller);
	    }
	}

	// the editor's own `lweiktarget` stays out of a model without IK too
	[[nodiscard]] static std::string withoutEditorKeys (const std::string& text) {
	    nlohmann::json value = nlohmann::json::parse (text, nullptr, false);

	    if (!value.is_object () || !value.contains ("lweiktarget")) {
		return text;
	    }

	    value.erase ("lweiktarget");

	    return value.dump ();
	}

	// an `ikce` joint's limits as the puppet compiler stores them (ikrminl / ikrmaxl, turned by pi around the
	// direction the parent points at it, the side from the parent's z axis); the editor's own `lweiktarget` stays
	// out
	[[nodiscard]] std::string withIkLimits (size_t k, const std::string& text) const {
	    nlohmann::json value = nlohmann::json::parse (text, nullptr, false);

	    if (!value.is_object ()) {
		return text;
	    }

	    value.erase ("lweiktarget");

	    int child = -1;

	    for (size_t c = 0; c < outBones.size (); c++) {
		if (outBones[c].parent == static_cast<int> (k)) {
		    child = static_cast<int> (c);
		}
	    }

	    const int parent = outBones[k].parent;

	    if (boolField (value, "ikce") && parent >= 0 && child >= 0
		&& glm::length (bindPosition (k) - bindPosition (static_cast<size_t> (parent))) > 1e-6f) {
		const float low = numberField (value, "ikrmin", 0.0f);
		const float high = numberField (value, "ikrmax", 0.0f);
		const vec3 origin = bindPosition (k);
		const vec3 along = glm::normalize (origin - bindPosition (static_cast<size_t> (parent)));
		const vec3 z = vec3 (bindGlobal[static_cast<size_t> (parent)][2]);
		const float side
		    = glm::dot (glm::cross (z, along), bindPosition (static_cast<size_t> (child)) - origin);
		const auto [min, max] = Ik::ikceLimits (low, high, side);

		value["ikrminl"] = min;
		value["ikrmaxl"] = max;
	    }

	    return value.dump ();
	}

	[[nodiscard]] int poleAnchor (int endBone) const {
	    for (const Ik::Set& set : ikSets) {
		for (const Ik::Subbase& sub : set.subbases) {
		    for (const Ik::Chain& chain : sub.chains) {
			if (static_cast<int> (chain.endBone) == endBone) {
			    return outBones[sub.bone].parent;
			}
		    }
		}
	    }

	    return -1;
	}

	[[nodiscard]] vec3 bindPosition (size_t bone) const {
	    return { bindGlobal[bone][3][0], bindGlobal[bone][3][1], bindGlobal[bone][3][2] };
	}

	void writeIkControllers (Writer& w) const {
	    w.u16 (static_cast<uint16_t> (ikControllers.size ()));

	    for (const IkControllerOut& controller : ikControllers) {
		mat4 matrix (1.0f);

		matrix[3] = vec4 (controller.origin, 1.0f);
		w.u8 (0);
		w.u32 (static_cast<uint32_t> (controller.bone));
		w.u32 (static_cast<uint32_t> (controller.type));
		writeMatrix (w, matrix);
	    }
	}

	void writeIkSections (Writer& w) const {
	    std::vector<int> parents (outBones.size ());
	    std::vector<float> lengths (outBones.size (), 0.0f);
	    std::vector<Ik::Controller> controllers;

	    for (size_t k = 0; k < outBones.size (); k++) {
		parents[k] = outBones[k].parent;

		if (outBones[k].parent >= 0) {
		    lengths[k]
			= glm::length (bindPosition (k) - bindPosition (static_cast<size_t> (outBones[k].parent)));
		}
	    }

	    for (const IkControllerOut& controller : ikControllers) {
		controllers.push_back (
		    { static_cast<uint32_t> (controller.bone), static_cast<uint32_t> (controller.type) }
		);
	    }

	    Ik::writeSections (
		w.out, parents, lengths,
		[this] (size_t bone, size_t child) {
		    const vec3 delta = bindPosition (child) - bindPosition (bone);
		    const float distance = glm::length (delta);
		    // a child on top of its bone has no direction, the x axis keeps the solver's arcs finite
		    const vec3 direction = distance > 1e-6f ? delta / distance : vec3 (1.0f, 0.0f, 0.0f);

		    return std::array<float, 3> { direction.x, direction.y, direction.z };
		},
		ikSets, controllers
	    );
	}

	void writeIkTracks (Writer& w, const Clip& clip) const {
	    const bool borrowed = clip.cut && clip.tracks.empty ();
	    const Clip& frames = borrowed ? clips[clip.source] : clip;
	    const int from = borrowed ? static_cast<int> (clip.start) : 0;
	    const size_t available = frames.tracks.empty () ? 0 : frames.tracks.front ().size ();
	    std::vector<std::vector<mat4>> worlds;

	    for (int f = 0; f <= clip.length; f++) {
		const int at = std::min (from + f, static_cast<int> (available) - 1);

		worlds.push_back (at >= 0 ? worldsAt (outBones, frames, at) : bindGlobal);
	    }

	    for (const IkControllerOut& controller : ikControllers) {
		w.u32 (controller.planted ? 1u : 0u);
		w.u32 (static_cast<uint32_t> (worlds.size () * 36));

		for (const std::vector<mat4>& world : worlds) {
		    vec3 place = controller.origin;

		    if (!controller.planted && controller.anchor >= 0) {
			const auto anchor = static_cast<size_t> (controller.anchor);
			const mat4 moved
			    = PuppetMath::multiply (world[anchor], PuppetMath::inverse (bindGlobal[anchor]));

			place = vec3 (PuppetMath::transform (moved, vec4 (controller.origin, 1.0f)));
		    }

		    for (const float value : { place.x, place.y, place.z, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f }) {
			w.f32 (value);
		    }
		}
	    }
	}

	// the json `constraints`: the text of a bone's physics settings, then the defaults every bone
	// with settings gets, `tp` from the direction to its farthest child in the bone's own frame
	void applyConstraints () {
	    for (const auto& [name, config] : options.constraints) {
		for (OutBone& bone : outBones) {
		    if (bone.name == name) {
			bone.constraints = config;

			break;
		    }
		}
	    }

	    // the compiler's loop starts with whatever its stack held (the oracle under Wine 11 gave the indefinite
	    // NaN, which makes a `tp` of "-nan(ind)" for a bone whose `a` is not a text before any bone had one); zero
	    // keeps the direction of a bone without a text `a` at the default
	    std::array<float, 3> carry { 0.0f, 0.0f, 0.0f };

	    for (size_t k = 0; k < outBones.size (); k++) {
		if (outBones[k].constraints.empty ()) {
		    continue;
		}

		const ChildReach reach = reachOfChildren (outBones, bindGlobal, inverseBind, k);
		const std::string text = modelBoneConstraints (
		    outBones[k].constraints, reach.children > 0 ? &reach.offset : nullptr, reach.longest,
		    reach.children > 1, carry
		);

		if (!text.empty ()) {
		    outBones[k].constraints = ikSets.empty () ? withoutEditorKeys (text) : withIkLimits (k, text);
		}
	    }
	}

	void writeMeshes (Writer& w) const {
	    w.text ("MDLV0023");
	    w.u32 (skinning ? 0x180000fu : 0xfu);
	    w.u32 (1);
	    w.u32 (static_cast<uint32_t> (meshes.size ()));

	    for (const OutMesh& mesh : meshes) {
		const size_t count = mesh.positions.size () / 3;

		w.text (materialPath (mesh.label));
		w.u32 (mesh.flags);
		writeBounds (w, mesh, count);
		w.u32 (skinning ? 0x180000fu : 0xfu);
		w.u32 (static_cast<uint32_t> (count * (skinning ? 80 : 48)));
		writeVertices (w, mesh, count);
		writeIndices (w, mesh, count > 65535);

		for (int i = 0; i < 6; i++) {
		    w.u8 (0);
		}
	    }
	}

	static void writeBounds (Writer& w, const OutMesh& mesh, size_t count) {
	    float lowest[3] = { std::numeric_limits<float>::max (), std::numeric_limits<float>::max (),
				std::numeric_limits<float>::max () };
	    float highest[3] = { std::numeric_limits<float>::lowest (), std::numeric_limits<float>::lowest (),
				 std::numeric_limits<float>::lowest () };

	    for (size_t v = 0; v < count; v++) {
		for (size_t axis = 0; axis < 3; axis++) {
		    lowest[axis] = std::min (lowest[axis], mesh.positions[v * 3 + axis]);
		    highest[axis] = std::max (highest[axis], mesh.positions[v * 3 + axis]);
		}
	    }

	    for (const float value : { lowest[0], lowest[1], lowest[2], highest[0], highest[1], highest[2] }) {
		w.f32 (value);
	    }
	}

	void writeVertices (Writer& w, const OutMesh& mesh, size_t count) const {
	    for (size_t v = 0; v < count; v++) {
		for (size_t axis = 0; axis < 3; axis++) {
		    w.f32 (mesh.positions[v * 3 + axis]);
		}

		for (size_t axis = 0; axis < 3; axis++) {
		    w.f32 (mesh.normals[v * 3 + axis]);
		}

		for (size_t axis = 0; axis < 4; axis++) {
		    w.f32 (mesh.tangents[v * 4 + axis]);
		}

		if (skinning) {
		    for (size_t slot = 0; slot < 4; slot++) {
			w.u32 (mesh.boneIndices[v * 4 + slot]);
		    }

		    for (size_t slot = 0; slot < 4; slot++) {
			w.f32 (mesh.boneWeights[v * 4 + slot]);
		    }
		}

		w.f32 (mesh.uv[v * 2]);
		w.f32 (mesh.uv[v * 2 + 1]);
	    }
	}

	static void writeIndices (Writer& w, const OutMesh& mesh, bool wide) {
	    w.u32 (static_cast<uint32_t> (mesh.indices.size () * (wide ? 4 : 2)));

	    for (const uint32_t index : mesh.indices) {
		if (wide) {
		    w.u32 (index);
		} else {
		    w.u16 (static_cast<uint16_t> (index));
		}
	    }
	}

	void writeSkeleton (Writer& w) const {
	    w.text ("MDLS0004");

	    const size_t next = w.out.size ();

	    w.u32 (0);
	    w.u32 (static_cast<uint32_t> (outBones.size ()));

	    for (size_t k = 0; k < outBones.size (); k++) {
		const OutBone& bone = outBones[k];

		w.text (bone.name);
		w.u32 ((bone.skinned ? 1u : 0u) | (ikJoint[k] ? 2u : 0u));
		w.u32 (static_cast<uint32_t> (bone.parent));
		w.u32 (64);
		writeMatrix (w, bone.matrix);
		w.text (bone.constraints);
	    }

	    writeIkControllers (w);
	    w.u8 (0);
	    w.u32 (0);
	    writeIkSections (w);
	    w.u8 (1);

	    for (const Capsule& capsule : capsules) {
		for (int axis = 0; axis < 3; axis++) {
		    w.f32 (capsule.half[axis]);
		}

		writeMatrix (w, capsule.matrix);
	    }

	    w.u8 (0);
	    w.u8 (0);
	    patchLength (w, next, static_cast<uint32_t> (w.out.size ()));
	}

	void writeAttachments (Writer& w) const {
	    if (attachments.empty ()) {
		return;
	    }

	    w.text ("MDAT0001");

	    const size_t next = w.out.size ();

	    w.u32 (0);
	    w.u16 (static_cast<uint16_t> (attachments.size ()));

	    for (const Attachment& attachment : attachments) {
		w.u16 (attachment.bone);
		w.text (attachment.name);

		for (const float value : attachment.matrix) {
		    w.f32 (value);
		}
	    }

	    patchLength (w, next, static_cast<uint32_t> (w.out.size ()));
	}

	// MDLA0006: the clips; a file without blend shapes ends one byte early (the terminator of the next block is not
	// written)
	void writeClips (Writer& w) const {
	    w.text ("MDLA0006");

	    const size_t next = w.out.size ();

	    w.u32 (0);
	    w.u32 (static_cast<uint32_t> (clips.size ()));

	    for (const Clip& clip : clips) {
		writeClip (w, clip);
	    }

	    if (!hasMorphs ()) {
		w.u8 (0);
	    }

	    patchLength (w, next, static_cast<uint32_t> (hasMorphs () ? w.out.size () : w.out.size () - 1));
	}

	[[nodiscard]] bool hasMorphs () const {
	    return std::any_of (meshes.begin (), meshes.end (), [] (const OutMesh& m) { return !m.shapes.empty (); });
	}

	void writeClip (Writer& w, const Clip& clip) const {
	    w.u32 (static_cast<uint32_t> (clip.id));
	    w.u32 (0);
	    w.text (clip.name);
	    w.text (clip.mode);
	    w.f32 (clip.fps);
	    w.u32 (static_cast<uint32_t> (clip.length));
	    w.u32 (clip.flags);
	    w.u32 (static_cast<uint32_t> (clip.tracks.size ()));

	    for (const auto& frames : clip.tracks) {
		writeTrack (w, frames);
	    }

	    writeIkTracks (w, clip);
	    w.u32 (0);
	    w.u8 (0);
	    writeClipMorph (w, clip);

	    for (const float value : clip.bounds) {
		w.f32 (value);
	    }

	    w.u8 (0);

	    if (clip.cut) {
		w.u16 (clip.source);
		w.u32 (clip.start);
		w.u32 (clip.end);
		w.u32 (clip.frameOffset);
		w.u32 (static_cast<uint32_t> (clip.rootBone));
	    }

	    w.u32 (static_cast<uint32_t> (clip.events.size ()));

	    for (const auto& [time, text] : clip.events) {
		w.f32 (time);
		w.text (text);
	    }
	}

	static void writeTrack (Writer& w, const std::vector<Frame>& frames) {
	    w.u32 (0);
	    w.u32 (static_cast<uint32_t> (frames.size () * 36));

	    for (const Frame& frame : frames) {
		for (const float value : frame.origin) {
		    w.f32 (value);
		}

		for (const float value : frame.angles) {
		    w.f32 (value);
		}

		for (const float value : frame.scale) {
		    w.f32 (value);
		}
	    }
	}

	void writeClipMorph (Writer& w, const Clip& clip) const {
	    const bool hasMorph = std::any_of (clip.morph.begin (), clip.morph.end (), [] (const auto& tracks) {
		return !tracks.empty ();
	    });

	    w.u8 (hasMorph ? 1 : 0);

	    if (!hasMorph) {
		return;
	    }

	    for (size_t m = 0; m < meshes.size (); m++) {
		const auto& tracks = clip.morph[m];

		if (tracks.empty ()) {
		    w.u32 (0);
		    continue;
		}

		w.u32 (1);
		w.f32 (meshes[m].morphScale);
		w.u16 (static_cast<uint16_t> (tracks.size ()));

		for (const MorphTrack& track : tracks) {
		    w.u16 (static_cast<uint16_t> (track.shape));
		    w.u32 (static_cast<uint32_t> (track.samples.size () * 4));

		    for (const float value : track.samples) {
			w.f32 (value);
		    }
		}
	    }
	}

	// MDMP0001: per mesh the number of shapes, and for a mesh with some the scale, the slots and per shape its id,
	// name, the int16 offsets of every slot (offset / scale clamped to -1..1 times 32767) and, when the mesh flag
	// says so, the int16 normal offsets (over 3.465)
	void writeMorphs (Writer& w) const {
	    if (!hasMorphs ()) {
		return;
	    }

	    w.text ("MDMP0001");

	    const size_t next = w.out.size ();

	    w.u32 (0);

	    for (const OutMesh& mesh : meshes) {
		w.u16 (static_cast<uint16_t> (mesh.shapes.size ()));

		if (mesh.shapes.empty ()) {
		    continue;
		}

		w.f32 (mesh.morphScale);
		w.u32 (static_cast<uint32_t> (mesh.positions.size () / 3));

		for (const MorphShape& shape : mesh.shapes) {
		    w.u32 (0);
		    w.u32 (0);
		    w.text (shape.name);
		    packOffsets (w, shape.offsets, mesh.morphScale);

		    if (mesh.flags & 0x400u) {
			packOffsets (w, shape.normals, 3.465f);
		    }
		}
	    }

	    w.u8 (0);
	    patchLength (w, next, static_cast<uint32_t> (w.out.size () - 1));
	}

	static void packOffsets (Writer& w, const std::vector<float>& values, float divisor) {
	    w.u32 (static_cast<uint32_t> (values.size () * 2));

	    for (const float value : values) {
		float scaled = value / divisor;

		scaled = scaled < -1.0f ? -1.0f : (scaled > 1.0f ? 1.0f : scaled);
		w.u16 (static_cast<uint16_t> (static_cast<int16_t> (scaled * 32767.0f)));
	    }
	}

	void fillResult (std::vector<uint8_t>&& file) {
	    result.mdl = std::move (file);

	    for (const OutMesh& mesh : meshes) {
		result.meshes.push_back (
		    { mesh.label, mesh.uv, mesh.positions, mesh.indices, mesh.boneIndices, mesh.boneWeights }
		);
	    }

	    for (const OutBone& bone : outBones) {
		result.boneNames.push_back (bone.name);
		result.boneParents.push_back (bone.parent);
	    }

	    for (const mat4& world : bindGlobal) {
		result.bindPose.push_back (flat (world));
	    }

	    for (const Clip& clip : clips) {
		result.clips.push_back (clipInfo (clip));
	    }
	}

	[[nodiscard]] SkeletalModel::ClipInfo clipInfo (const Clip& clip) const {
	    SkeletalModel::ClipInfo info {
		static_cast<uint32_t> (clip.id), clip.name, clip.length, clip.cut, clip.fps, clip.events, {}
	    };
	    const bool borrowed = clip.cut && clip.tracks.empty ();
	    const Clip& frames = borrowed ? clips[clip.source] : clip;
	    const int from = borrowed ? static_cast<int> (clip.start) : 0;
	    const int to = borrowed ? static_cast<int> (clip.end) : clip.length;

	    for (int f = from;
		 f <= to && !frames.tracks.empty () && static_cast<size_t> (f) < frames.tracks.front ().size (); f++) {
		std::vector<std::array<float, 16>> pose;

		for (const mat4& world : worldsAt (outBones, frames, f)) {
		    pose.push_back (flat (world));
		}

		info.poses.push_back (std::move (pose));
	    }

	    return info;
	}
    };
}

SkeletalModel compileSkeletalScene (
    const Assimp::Scene& scene, bool skinning, const std::function<std::string (const std::string&)>& materialPath,
    const SkeletalOptions& options
) {
    return SkeletalCompiler (scene, skinning, materialPath, options).compile ();
}

SkeletalModel compileSkeletalFbx (
    const std::string& fbx, const std::string& sidecarJson, bool skinning,
    const std::function<std::string (const std::string&)>& materialPath,
    const std::function<std::optional<std::string> (const std::string&)>& read
) {
    SkeletalOptions options = sidecarJson.empty () ? SkeletalOptions {} : skeletalOptionsFromJson (sidecarJson);

    if (read) {
	loadAdditionalAnimations (options, read);
    }

    return compileSkeletalFbx (fbx, options, skinning, materialPath);
}

SkeletalModel compileSkeletalFbx (
    const std::string& fbx, const SkeletalOptions& options, bool skinning,
    const std::function<std::string (const std::string&)>& materialPath
) {
    Assimp::Scene scene = Assimp::importFbxScene (fbx);

    Assimp::postProcess (scene);

    return compileSkeletalScene (scene, skinning, materialPath, options);
}
}
