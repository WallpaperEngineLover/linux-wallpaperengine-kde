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
#include <glm/gtc/quaternion.hpp>
#include <nlohmann/json.hpp>

#include "AnimationGraphWriter.h"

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
#include "StyledJsonWriter.h"
#include "UcrtMath.h"
#include "WallpaperEngine/Data/Utils/Fnv1a.h"

namespace WallpaperEngine::Editor {
namespace {
    using glm::mat3;
    using glm::mat4;
    using glm::vec3;
    using glm::vec4;

    // an aiMatrix4x4 (row major, translation in the last column) as the compiler holds it: the same matrix in glm's
    // column major layout
    mat4 fromAssimp (const Assimp::FMatrix& m) {
	mat4 g (1.0f);

	for (int r = 0; r < 4; r++) {
	    for (int c = 0; c < 4; c++) {
		g[c][r] = m[static_cast<size_t> (r) * 4 + c];
	    }
	}

	return g;
    }

    // The iteration order of the compiler's std::unordered_map<std::string, ...> (MSVC's list based hash container,
    // FNV-1a, 8 buckets growing by 8 until 512, a new element in front of its bucket's elements or at the end of the
    // list for an empty bucket, a rehash moving every element in front of its new bucket's elements)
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
	// version 7 typed blocks (an OpenSpace model's mesh set choices per sample), written as they are
	std::vector<uint8_t> typedBlocks;
	uint32_t typedCount = 0;
    };

    // frames per track: `length + 1`, `length` for a looping clip (WE 2.9 clip flag 4)
    int sampleCount (const Clip& clip) { return (clip.flags & 0xC) != 0 ? clip.length : clip.length + 1; }

    // past the last sample a looping clip starts over, another one stays on its last
    int storedFrame (const Clip& clip, int frame) {
	const int count = sampleCount (clip);

	return frame < count ? frame : ((clip.flags & 4) != 0 ? 0 : count - 1);
    }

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
	// an OpenSpace billboard: each vertex's own place as exported (vertex format bit 0x2000000), and the box of its
	// bounding sphere that widens the mesh bounds
	std::vector<float> local;
	// the .osmodel's color0 packed r | g << 8 | b << 16 | a << 24 (empty: white when colours are written)
	std::vector<uint32_t> colors;
	std::optional<std::array<float, 6>> sphereBox;
	std::optional<std::array<uint32_t, 35>> board;
	bool axial = false;
    };

    // a colour as the compiler packs it: each channel (float) (c * 255.0) cut to a byte, red lowest
    uint32_t packedColor (const std::vector<float>& c) {
	const auto channel = [] (float value) {
	    return static_cast<uint32_t> (static_cast<uint8_t> (static_cast<int> (static_cast<float> (value * 255.0))));
	};

	return channel (c[0]) | channel (c[1]) << 8 | channel (c[2]) << 16 | channel (c[3]) << 24;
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

	const float angle = Ucrt::acosf (cosTheta);
	const float divisor = Ucrt::sinf (angle);
	const float toY = Ucrt::sinf (a * angle);
	const float toX = Ucrt::sinf ((1.0f - a) * angle);

	for (size_t k = 0; k < 4; k++) {
	    out[k] = (x[k] * toX + y[k] * toY) / divisor;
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

    // the compiler's quick 1 / sqrt: the bit trick and one Newton step
    float quickInverseRoot (float value) {
	const auto guess = std::bit_cast<float> (0x5F375A86u - (std::bit_cast<uint32_t> (value) >> 1));

	return (1.5f - ((value * 0.5f) * guess) * guess) * guess;
    }

    struct LoopFrame {
	std::array<float, 3> origin;
	Quat rotation;
	std::array<float, 3> scale;
    };

    // WE 2.9's loop closing of one bone's frames: the differences of origin and scale between the first frame and the
    // last, and the rotation taking the last onto the first, spread over the frames (0 at the first, all at the last);
    // the rotation's sign is the one whose half turn of the middle frame points the way of the frames' mean rotation
    void closeLoop (std::vector<LoopFrame>& frames) {
	if (frames.size () < 2) {
	    return;
	}

	const LoopFrame& first = frames.front ();
	const LoopFrame& last = frames.back ();
	std::array<float, 3> origin {}, scale {};

	for (size_t axis = 0; axis < 3; axis++) {
	    origin[axis] = first.origin[axis] - last.origin[axis];
	    scale[axis] = first.scale[axis] - last.scale[axis];
	}

	Quat correction = quatMultiply (first.rotation, quatConjugate (last.rotation));
	std::array<float, 9> sum {};

	for (const LoopFrame& frame : frames) {
	    const auto m = matrixOfQuat (frame.rotation);

	    for (size_t k = 0; k < 9; k++) {
		sum[k] += m[k];
	    }
	}

	const float r0 = quickInverseRoot ((sum[0] * sum[0] + sum[1] * sum[1]) + sum[2] * sum[2]);
	const float r1 = quickInverseRoot ((sum[3] * sum[3] + sum[4] * sum[4]) + sum[5] * sum[5]);
	const float r2 = quickInverseRoot ((sum[6] * sum[6] + sum[7] * sum[7]) + sum[8] * sum[8]);
	const Quat identity { 1.0f, 0.0f, 0.0f, 0.0f };
	const auto middle
	    = matrixOfQuat (quatMultiply (quatSlerp (identity, correction, 0.5f), frames[frames.size () / 2].rotation));
	const float column0 = (middle[0] * (sum[0] * r0) + middle[1] * (sum[1] * r0)) + middle[2] * (sum[2] * r0);
	const float column1 = (middle[3] * (sum[3] * r1) + middle[4] * (sum[4] * r1)) + middle[5] * (sum[5] * r1);
	const float column2 = (middle[6] * (sum[6] * r2) + middle[7] * (sum[7] * r2)) + middle[8] * (sum[8] * r2);

	if ((column1 + column0) + column2 < 0.0f) {
	    correction = quatConjugate (correction);
	}

	const auto steps = static_cast<float> (frames.size () - 1);

	for (size_t j = 0; j < frames.size (); j++) {
	    LoopFrame& frame = frames[j];
	    const float t = static_cast<float> (static_cast<int> (j)) / steps;

	    for (size_t axis = 0; axis < 3; axis++) {
		frame.origin[axis] = origin[axis] * t + frame.origin[axis];
	    }

	    frame.rotation = quatMultiply (quatSlerp (identity, correction, t), frame.rotation);

	    for (size_t axis = 0; axis < 3; axis++) {
		frame.scale[axis] = scale[axis] * t + frame.scale[axis];
	    }
	}
    }

    // a clip that closes its own loop (the json `matchloop`): the frames `start` to `end` of the source through a
    // quaternion and back to Euler angles, closed by closeLoop except for the clip's root motion bone
    void matchLoopFrames (Clip& clip, const Clip& source, int start, int end, int rootBone) {
	for (size_t bone = 0; bone < source.tracks.size (); bone++) {
	    std::vector<LoopFrame> frames;

	    for (int i = start; i <= end; i++) {
		const Frame& frame = source.tracks[bone][static_cast<size_t> (storedFrame (source, i))];

		frames.push_back ({ frame.origin, quatOfAngles (frame.angles), frame.scale });
	    }

	    if (static_cast<int> (bone) != rootBone) {
		closeLoop (frames);
	    }

	    std::vector<Frame> baked;

	    baked.reserve (frames.size ());
	    for (const LoopFrame& frame : frames) {
		baked.push_back ({ frame.origin, eulerOf (matrixOfQuat (frame.rotation)), frame.scale });
	    }

	    clip.tracks.push_back (std::move (baked));
	}
    }

    void matchLoop (Clip& clip, const Clip& source, int start, int end, int rootBone) {
	matchLoopFrames (clip, source, start, end, rootBone);

	clip.morph.assign (source.morph.size (), {});

	for (size_t mesh = 0; mesh < source.morph.size (); mesh++) {
	    for (const MorphTrack& track : source.morph[mesh]) {
		MorphTrack blended;
		const auto sampleAt = [&source, &track] (int frame) {
		    return track.samples[static_cast<size_t> (storedFrame (source, frame))];
		};
		const float difference = sampleAt (start) - sampleAt (end);

		blended.shape = track.shape;

		for (int i = start; i <= end; i++) {
		    float value = (static_cast<float> (i - start) / static_cast<float> (end - start)) * difference
			+ sampleAt (i);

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

	void text (const std::string& value) { putText (out, value); }
    };

    void addTypedBlock (Clip& clip, uint32_t type, const Writer& block) {
	Writer typed;

	typed.u32 (type);
	typed.u32 (1);
	typed.u32 (static_cast<uint32_t> (block.out.size ()));
	typed.out.insert (typed.out.end (), block.out.begin (), block.out.end ());
	clip.typedBlocks.insert (clip.typedBlocks.end (), typed.out.begin (), typed.out.end ());
	clip.typedCount++;
    }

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

		    if (!whole.colors.empty ()) {
			out.colors.push_back (whole.colors[v]);
		    }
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
		options.animationIds[name] = value.get<uint64_t> ();
	    } else if (value.is_number_float ()) {
		const double number = value.get<double> ();

		if (number >= 0.0 && number < 1.844674407370955e19 && std::fmod (number, 1.0) == 0.0) {
		    options.animationIds[name] = static_cast<uint64_t> (number);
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

    // a json number that is a whole number a T can hold, as the compiler's json reader takes it
    template <typename T> std::optional<T> wholeOf (const nlohmann::json& value) {
	constexpr T low = std::numeric_limits<T>::min ();
	constexpr T high = std::numeric_limits<T>::max ();
	const auto held = [] (auto number) {
	    return std::in_range<T> (number) ? std::optional<T> (static_cast<T> (number)) : std::nullopt;
	};

	if (value.is_number_unsigned ()) {
	    return held (value.get<uint64_t> ());
	}

	if (value.is_number_integer ()) {
	    return held (value.get<int64_t> ());
	}

	if (value.is_number_float ()) {
	    const auto number = value.get<double> ();

	    if (number >= static_cast<double> (low) && number <= static_cast<double> (high)
		&& std::trunc (number) == number) {
		return static_cast<T> (number);
	    }
	}

	return std::nullopt;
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

	    if (entry.contains ("type") && !entry["type"].is_null ()) {
		const auto type = wholeOf<uint32_t> (entry["type"]);

		if (!type.has_value ()) {
		    return;
		}

		event.type = *type;
	    }

	    event.name = entry["name"].get<std::string> ();

	    if (event.type > 1 || (event.type == 1 && event.name.empty ())) {
		return;
	    }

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

	clip.id = static_cast<uint64_t> (static_cast<int64_t> (field ("id")->get<double> ()));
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

	if (const nlohmann::json* flags = field ("motionflags");
	    flags != nullptr && wholeOf<int32_t> (*flags).has_value ()) {
	    clip.motionFlags = static_cast<uint32_t> (*wholeOf<int32_t> (*flags)) & 0x1F800u;
	}

	if (has ("frameoffset", &nlohmann::json::is_number)) {
	    clip.frameOffset = static_cast<uint32_t> (nonNegativeInt (*field ("frameoffset")));
	}

	return clip;
    }

    void readClips (const nlohmann::json& editor, SkeletalOptions& options) {
	forEachObject (editor, "clips", [&options] (const nlohmann::json& entry) {
	    const std::optional<int32_t> flags
		= entry.contains ("motionflags") ? wholeOf<int32_t> (entry["motionflags"]) : std::nullopt;

	    if (flags.has_value () && (static_cast<uint32_t> (*flags) & 0x14000u) != 0
		&& !options.unsupportedRootRotation.has_value ()) {
		const std::string* name = stringOf (entry, "name");

		options.unsupportedRootRotation = name != nullptr ? name->substr (0, 256) : "<unnamed>";
	    }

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

// resourcecompiler64 2.9.74 model encoder: a JSON true, anything else is off; an .osmodel never takes it
bool separatedTrsOf (const std::string& json) {
    const auto document = nlohmann::json::parse (json, nullptr, false);

    return document.is_object () && document.value ("separatedtrs", nlohmann::json ()).is_boolean ()
	&& document["separatedtrs"].get<bool> ();
}

SkeletalOptions skeletalOptionsFromJson (const std::string& json) {
    SkeletalOptions options;
    const auto document = nlohmann::json::parse (json, nullptr, false);

    options.vertexColors = document.is_object () && document.value ("vertexcolors", nlohmann::json ()).is_boolean ()
	&& document["vertexcolors"].get<bool> ();
    options.separatedTrs = separatedTrsOf (json);

    if (!document.is_object () || !document.contains ("editor") || !document["editor"].is_object ()) {
	return options;
    }

    const nlohmann::json& editor = document["editor"];

    readAnimationIds (editor, options);
    readAttachments (editor, options);
    readEvents (editor, options);
    readConstraints (editor, options);
    readAdditionalFiles (editor, options);
    readClips (editor, options);

    if (editor.contains ("animationstatemachines") || editor.contains ("blendanimationparameters")
	|| editor.contains ("blendanimations")) {
	options.animationGraph = editor.dump ();
    }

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
		out[static_cast<size_t> (c) * 4 + r] = m[c][r];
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
	const bool textured = !source.uv[0].empty ();

	for (size_t v = 0; v < source.positions.size (); v++) {
	    const vec4 p = PuppetMath::transform (
		matrix, vec4 (source.positions[v][0], source.positions[v][1], source.positions[v][2], 1.0f)
	    );

	    out.positions.insert (out.positions.end (), { p.x, p.y, p.z });

	    auto normal = turnVector (matrix, source.normals[v]);
	    // a mesh without texture coordinates has no tangents to turn: the compiler leaves its default direction
	    auto tangent = textured ? turnVector (matrix, source.tangents[v]) : source.tangents[v];
	    float side = 1.0f;

	    // the side the bitangent is on, once the node has turned (or mirrored) the three
	    if (textured) {
		const auto bitangent = turnVector (matrix, source.bitangents[v]);
		const float cross[3] = { normal[1] * tangent[2] - normal[2] * tangent[1],
					 normal[2] * tangent[0] - normal[0] * tangent[2],
					 normal[0] * tangent[1] - normal[1] * tangent[0] };

		side = (cross[0] * bitangent[0] + cross[1] * bitangent[1]) + cross[2] * bitangent[2] > 0.0f ? 1.0f
													    : -1.0f;
	    }

	    Parts::normalizeReciprocal (normal.data ());
	    Parts::normalizeReciprocal (tangent.data ());

	    // the directions of a normal and a tangent without a length
	    if (normal == std::array { 0.0f, 0.0f, 0.0f }) {
		normal = { 0.0f, 1.0f, 0.0f };
	    }

	    if (tangent == std::array { 0.0f, 0.0f, 0.0f }) {
		tangent = { 1.0f, 0.0f, 0.0f };
	    }

	    out.normals.insert (out.normals.end (), normal.begin (), normal.end ());
	    out.tangents.insert (out.tangents.end (), { tangent[0], tangent[1], tangent[2], side });

	    out.uv.push_back (source.uv[0].empty () ? 0.0f : source.uv[0][v][0]);
	    out.uv.push_back (source.uv[0].empty () ? 1.0f : 1.0f - source.uv[0][v][1]);
	}

	if (!source.colors.empty ()) {
	    for (const auto& rgba : source.colors.front ()) {
		out.colors.push_back (packVertexColor (rgba.data ()));
	    }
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
	    const auto& q = channel.rotations[i].value;
	    const auto raw = eulerOf (matrixOfQuat ({ q.w, q.x, q.y, q.z }));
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

    // the normal matrix of the OpenSpace bake (`sub_1400F5BB0`): the inverse of the node's 3x3 (`sub_1400FADD0`, its
    // own order of operations) transposed (`sub_1400F9F10`), column major
    std::array<float, 9> openSpaceNormalMatrix (const glm::mat4& world) {
	const float a[9] = { world[0][0], world[0][1], world[0][2], world[1][0], world[1][1],
			     world[1][2], world[2][0], world[2][1], world[2][2] };
	const float v2 = a[4], v3 = a[5];
	const float v4 = a[8] * v2 - a[7] * v3;
	const auto v5 = static_cast<float> (
	    1.0
	    / static_cast<double> ((v4 * a[0] - (a[8] * a[1] - a[7] * a[2]) * a[3]) + (a[1] * v3 - v2 * a[2]) * a[6])
	);
	const float inverse[9] = { v4 * v5,
				   -(a[8] * a[1] - a[7] * a[2]) * v5,
				   (a[5] * a[1] - a[4] * a[2]) * v5,
				   -(a[8] * a[3] - a[6] * a[5]) * v5,
				   (a[8] * a[0] - a[6] * a[2]) * v5,
				   -(a[5] * a[0] - a[3] * a[2]) * v5,
				   (a[7] * a[3] - a[6] * a[4]) * v5,
				   -(a[7] * a[0] - a[6] * a[1]) * v5,
				   (a[4] * a[0] - a[3] * a[1]) * v5 };

	return { inverse[0], inverse[3], inverse[6], inverse[1], inverse[4],
		 inverse[7], inverse[2], inverse[5], inverse[8] };
    }

    // a normal through it, normalised like the bake: (0, 1, 0) when it has no length
    glm::vec3 openSpaceNormal (const std::array<float, 9>& m, const std::array<float, 3>& n) {
	const float x = (n[1] * m[3] + n[0] * m[0]) + n[2] * m[6];
	const float y = (n[1] * m[4] + n[0] * m[1]) + n[2] * m[7];
	const float z = (n[1] * m[5] + n[0] * m[2]) + n[2] * m[8];
	const float square = (y * y + x * x) + z * z;

	if (square <= 1.1920929e-07f) {
	    return { 0.0f, 1.0f, 0.0f };
	}

	const auto scale = static_cast<float> (1.0 / static_cast<double> (std::sqrt (square)));

	return { scale * x, scale * y, scale * z };
    }

    // a node of an OpenSpace model on its way down the tree (`sub_1400F2E00`): translation, rotation (w x y z) and
    // scale composed apart, the way the compiler places the meshes
    struct OpenSpaceTrs {
	std::array<float, 3> t {};
	std::array<float, 4> q { 1.0f, 0.0f, 0.0f, 0.0f };
	std::array<float, 3> s { 1.0f, 1.0f, 1.0f };
    };

    // `sub_1400F9FC0`: the rotation as read, normalised
    std::array<float, 4> openSpaceQuat (float x, float y, float z, float w) {
	const float length = std::sqrt ((w * w + x * x) + (y * y + z * z));

	if (!(length > 0.0f)) {
	    return { 1.0f, 0.0f, 0.0f, 0.0f };
	}

	const float inverse = 1.0f / length;

	return { w * inverse, x * inverse, y * inverse, z * inverse };
    }

    OpenSpaceTrs openSpaceChild (const OpenSpaceTrs& parent, const OpenSpaceTrs& local) {
	const auto& p = parent.q;
	const float sx = local.t[0] * parent.s[0], sy = local.t[1] * parent.s[1], sz = local.t[2] * parent.s[2];
	const float cz = p[1] * sy - p[2] * sx;
	const float cy = p[3] * sx - p[1] * sz;
	const float cx = p[2] * sz - p[3] * sy;
	const float rz = p[0] * cz + (cy * p[1] - cx * p[2]);
	const float rx = p[0] * cx + (cz * p[2] - cy * p[3]);
	const float ry = p[0] * cy + (cx * p[3] - cz * p[1]);
	OpenSpaceTrs made;

	made.t = { ((rx + rx) + sx) + parent.t[0], ((ry + ry) + sy) + parent.t[1], ((rz + rz) + sz) + parent.t[2] };
	// `sub_1400D4880`: parent times child
	made.q = quatMultiply (p, local.q);
	made.s = { parent.s[0] * local.s[0], parent.s[1] * local.s[1], parent.s[2] * local.s[2] };

	return made;
    }

    // `sub_1400D45D0` of the rotation, the columns times the scale, the translation last
    glm::mat4 openSpaceWorld (const OpenSpaceTrs& node) {
	const auto turned = matrixOfQuat (node.q);
	glm::mat4 m (1.0f);

	for (int axis = 0; axis < 3; axis++) {
	    const size_t first = static_cast<size_t> (axis) * 3;

	    m[axis] = glm::vec4 (turned[first], turned[first + 1], turned[first + 2], 0.0f) * node.s[axis];
	}

	m[3] = glm::vec4 (node.t[0], node.t[1], node.t[2], 1.0f);

	return m;
    }

    // the tangents of resourcecompiler64 2.9 (`sub_1400CD120`, per face `sub_1400CB920`): per face the uv derivatives
    // (faces without area, a uv determinant within the epsilon or any infinite part add nothing) summed per vertex,
    // then made perpendicular to the normal (normalised again); the tangent from the bitangent when it has nothing
    // left, from an axis when neither has; w the side of the bitangent. `uv` as the file stores it
    std::vector<float> openSpaceTangents (
	const std::vector<float>& positions, const std::vector<float>& uv, const std::vector<float>& normals,
	const std::vector<uint32_t>& indices, size_t count
    ) {
	constexpr float Epsilon = 1.1920929e-07f;
	const auto finite = [] (float value) { return (std::bit_cast<uint32_t> (value) & 0x7F800000u) != 0x7F800000u; };
	std::vector<std::array<float, 3>> tangent (count, { 0.0f, 0.0f, 0.0f }),
	    bitangent (count, { 0.0f, 0.0f, 0.0f });

	for (size_t k = 0; k + 2 < indices.size (); k += 3) {
	    const size_t i0 = indices[k], i1 = indices[k + 1], i2 = indices[k + 2];

	    if (i0 >= count || i1 >= count || i2 >= count) {
		continue;
	    }

	    const float* p0 = &positions[i0 * 3];
	    const float* p1 = &positions[i1 * 3];
	    const float* p2 = &positions[i2 * 3];
	    const float e1x = p1[0] - p0[0], e1y = p1[1] - p0[1], e1z = p1[2] - p0[2];
	    const float e2x = p2[0] - p0[0], e2y = p2[1] - p0[1], e2z = p2[2] - p0[2];
	    const float c1 = e1y * e2z - e1z * e2y, c2 = e1z * e2x - e2z * e1x, c3 = e2y * e1x - e1y * e2x;

	    if (!((c1 * c1 + c2 * c2) + c3 * c3 > Epsilon)) {
		continue;
	    }

	    const float u0 = uv[i0 * 2], v0 = uv[i0 * 2 + 1];
	    const float u1 = uv[i1 * 2], v1 = uv[i1 * 2 + 1];
	    const float u2 = uv[i2 * 2], v2 = uv[i2 * 2 + 1];
	    const float dv1 = v0 - v1, du1 = u1 - u0, dv2 = v0 - v2, du2 = u2 - u0;
	    const float determinant = dv2 * du1 - dv1 * du2;

	    if (!finite (determinant) || !(std::fabs (determinant) > Epsilon)) {
		continue;
	    }

	    const auto r = static_cast<float> (1.0 / static_cast<double> (determinant));
	    const std::array<float, 3> t
		= { (e1x * dv2 - e2x * dv1) * r, (e1y * dv2 - e2y * dv1) * r, (e1z * dv2 - e2z * dv1) * r };
	    const std::array<float, 3> b
		= { (e2x * du1 - e1x * du2) * r, (e2y * du1 - e1y * du2) * r, (e2z * du1 - e1z * du2) * r };

	    if (!finite (t[0]) || !finite (t[1]) || !finite (t[2]) || !finite (b[0]) || !finite (b[1])
		|| !finite (b[2])) {
		continue;
	    }

	    for (const size_t corner : { i0, i1, i2 }) {
		for (int axis = 0; axis < 3; axis++) {
		    tangent[corner][axis] = t[axis] + tangent[corner][axis];
		    bitangent[corner][axis] = b[axis] + bitangent[corner][axis];
		}
	    }
	}

	std::vector<float> made;

	made.reserve (count * 4);

	for (size_t k = 0; k < count; k++) {
	    const float sx = normals[k * 3], sy = normals[k * 3 + 1], sz = normals[k * 3 + 2];
	    const float square = (sy * sy + sx * sx) + sz * sz;
	    float nx = 0.0f, ny = 1.0f, nz = 0.0f;

	    if (square > Epsilon) {
		const auto inverse = static_cast<float> (1.0 / static_cast<double> (std::sqrt (square)));

		nx = inverse * sx;
		ny = inverse * sy;
		nz = inverse * sz;
	    }

	    const auto& tv = tangent[k];
	    const auto& bv = bitangent[k];
	    const float td = (tv[1] * ny + nx * tv[0]) + tv[2] * nz;
	    float tx = tv[0] - td * nx, tz = tv[2] - td * nz, ty = tv[1] - td * ny;
	    const float bd = (bv[1] * ny + bv[0] * nx) + bv[2] * nz;
	    const float bx = bv[0] - bd * nx, bz = bv[2] - bd * nz, by = bv[1] - bd * ny;
	    const float bSquare = (by * by + bx * bx) + bz * bz;

	    if ((ty * ty + tx * tx) + tz * tz <= Epsilon && bSquare > Epsilon) {
		tx = bz * ny - by * nz;
		ty = bx * nz - bz * nx;
		tz = by * nx - bx * ny;
	    }

	    const float tSquare = (ty * ty + tx * tx) + tz * tz;
	    float ox = 0.0f, oy = 0.0f, oz = 0.0f;

	    if (tSquare > Epsilon) {
		const auto inverse = static_cast<float> (1.0 / static_cast<double> (std::sqrt (tSquare)));

		ox = tx * inverse;
		oy = ty * inverse;
		oz = tz * inverse;
	    } else {
		const float ux = std::fabs (nx) >= 0.89999998f ? 0.0f : 1.0f;
		const float uy = std::fabs (nx) >= 0.89999998f ? 1.0f : 0.0f;
		const float z = ux * ny - uy * nx;
		const float y = nx * 0.0f - ux * nz;
		const float x = uy * nz - ny * 0.0f;
		const auto inverse
		    = static_cast<float> (1.0 / static_cast<double> (std::sqrt ((y * y + x * x) + z * z)));

		ox = inverse * x;
		oy = inverse * y;
		oz = inverse * z;
	    }

	    float handed = 1.0f;

	    if (bSquare > Epsilon) {
		const auto inverse = static_cast<float> (1.0 / static_cast<double> (std::sqrt (bSquare)));
		const float side = ((nz * ox - nx * oz) * (inverse * by) + (ny * oz - nz * oy) * (inverse * bx))
		    + (nx * oy - ny * ox) * (inverse * bz);

		handed = side < 0.0f ? 1.0f : -1.0f;
	    }

	    made.insert (made.end (), { ox, oy, oz, handed });
	}

	return made;
    }

    // resourcecompiler64's OpenSpace rotation (`sub_1400F9FC0` normalise, `sub_1400D59D0` matrix, column major)
    std::array<float, 9> openSpaceMatrix (float x, float y, float z, float w) {
	return matrixOfQuat (openSpaceQuat (x, y, z, w));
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
	    if (options.unsupportedRootRotation.has_value ()) {
		throw std::runtime_error (
		    "animation clip '" + *options.unsupportedRootRotation + "' uses unsupported X/Z root rotation"
		);
	    }

	    collectNodes ();
	    collectMeshWorlds ();
	    markSkinnedBones ();
	    markAncestors ();
	    linkKeptBones ();
	    orderBones ();
	    placeBones ();
	    bindPose ();
	    buildMeshes ();
	    separatedBind = options.separatedTrs;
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

	// an animation's "rootMotion" {node, translation[3], rotation[3]} (resourcecompiler64 2.9.50 `sub_1400F7E10`):
	// translation x / y / z are flags 0x800 / 0x1000 / 0x2000, rotation 0x4000 / 0x8000 / 0x10000; X or Z rotation,
	// no axis at all or anything malformed refuses the model, null is no root motion
	void openSpaceRootMotion (const nlohmann::json& animation, Clip& clip) const {
	    const auto found = animation.find ("rootMotion");

	    if (found == animation.end () || found->is_null ()) {
		return;
	    }

	    const auto& motion = *found;
	    const auto bad = [] () { throw std::runtime_error ("the OpenSpace animation's rootMotion is malformed"); };

	    if (!motion.is_object () || !motion.contains ("node") || !motion["node"].is_number_unsigned ()) {
		bad ();
	    }

	    const uint64_t node = motion["node"].get<uint64_t> ();
	    const auto& translation = motion.value ("translation", nlohmann::json ());
	    const auto& rotation = motion.value ("rotation", nlohmann::json ());

	    if (node >= outBones.size () || !translation.is_array () || translation.size () != 3
		|| !rotation.is_array () || rotation.size () != 3) {
		bad ();
	    }

	    uint32_t flags = 0;

	    for (size_t axis = 0; axis < 3; axis++) {
		if (!translation[axis].is_boolean () || !rotation[axis].is_boolean ()) {
		    bad ();
		}
		flags |= translation[axis].get<bool> () ? 0x800u << axis : 0u;
		flags |= rotation[axis].get<bool> () ? 0x4000u << axis : 0u;
	    }

	    if ((flags & 0x14000) != 0) {
		throw std::runtime_error (
		    "OpenSpace animation '" + clip.name + "' uses unsupported X/Z root rotation."
		);
	    }

	    if (flags == 0) {
		bad ();
	    }

	    clip.flags |= flags;
	    clip.rootBone = static_cast<int32_t> (node);
	}

	// an animation's samples (resourcecompiler64 2.9.74 `sub_1400F7E10`): endpoint "wrap" (flag 4) and "hold" (flag
	// 8) store frameCount frames; a looping one without an endpoint those and the first again; "stored" and a one
	// that does not loop end on their last frame (frameCount - 1 written, at least 1, a single frame repeated).
	// Another endpoint refuses the model
	struct OpenSpaceSamples {
	    std::vector<size_t> order;
	    size_t length = 0;
	    uint32_t flags = 0;
	};

	static OpenSpaceSamples openSpaceSamples (const nlohmann::json& animation, size_t frames, bool loop) {
	    OpenSpaceSamples result;
	    const auto found = animation.find ("endpoint");
	    std::string endpoint;

	    if (found != animation.end () && !found->is_null ()) {
		if (!found->is_string ()) {
		    throw std::runtime_error ("the OpenSpace animation's endpoint is not a string");
		}

		endpoint = found->get<std::string> ();

		if (endpoint != "wrap" && endpoint != "hold" && endpoint != "stored") {
		    throw std::runtime_error ("unknown OpenSpace animation endpoint " + endpoint);
		}
	    }

	    for (size_t f = 0; f < frames; f++) {
		result.order.push_back (f);
	    }

	    if (endpoint == "wrap" || endpoint == "hold") {
		result.length = frames;
		result.flags = endpoint == "wrap" ? 4u : 8u;
		return result;
	    }

	    if (endpoint.empty () && loop) {
		result.length = frames;
		result.order.push_back (0);
		return result;
	    }

	    result.length = frames <= 1 ? frames : frames - 1;

	    if (frames == 1) {
		result.order.push_back (0);
	    }

	    return result;
	}

	// its `id`, else its place in the file it was made from, counted from 1; 0 or one an earlier clip has refuses
	// the model
	[[nodiscard]] uint64_t openSpaceClipId (const nlohmann::json& animation) const {
	    const auto own = wholeNumber (animation.value ("id", nlohmann::json ()));
	    const uint64_t id = own
		? *own
		: wholeNumber (animation.value ("sourceAnimationIndex", nlohmann::json ())).value_or (0) + 1;

	    if (id == 0 || std::ranges::find (clips, id, &Clip::id) != clips.end ()) {
		throw std::runtime_error ("an OpenSpace animation needs an id of its own above 0");
	    }

	    return id;
	}

	// WE 2.9 OpenSpace models (resourcecompiler64 `sub_1400F9A00`): the json fills what the FBX path builds from a
	// scene, nodes become the bones, every mesh is baked at its mesh set's node, then the same sections are written
	// plus the appearance groups, billboards, mesh set choices per sample and the bind matrices (MDLE0002)
	SkeletalModel compileOpenSpace (const nlohmann::json& model, const std::vector<uint8_t>& blob) {
	    const auto copyAt = [&blob] (void* into, size_t offset, size_t length) {
		if (offset > blob.size () || length > blob.size () - offset) { //-V658
		    throw std::runtime_error ("the OpenSpace model's buffer is too short for it");
		}

		std::memcpy (into, blob.data () + offset, length);
	    };
	    const auto floatsAt = [&copyAt] (size_t offset, size_t count) {
		std::vector<float> out (count, 0.0f);

		copyAt (out.data (), offset, count * 4);

		return out;
	    };
	    const auto viewOf = [] (const nlohmann::json& block) {
		return std::pair (block.value ("byteOffset", size_t { 0 }), block.value ("byteLength", size_t { 0 }));
	    };
	    const auto vec = [] (const nlohmann::json& value, size_t count, float fallback) {
		std::vector<float> out (count, fallback);

		for (size_t k = 0; k < count && value.is_array () && k < value.size (); k++) {
		    out[k] = value[k].get<float> ();
		}

		return out;
	    };

	    const nlohmann::json& nodes = model.at ("nodes");
	    const auto holds = [&blob] (const nlohmann::json& block, const char* count, size_t width) {
		if (block.value (count, uint64_t { 0 }) > blob.size () / width) {
		    throw std::runtime_error (std::string ("an OpenSpace ") + count + " is more than the buffer holds");
		}
	    };

	    // resourcecompiler64 2.9.74 `sub_1400F2E00`
	    if (!nodes.is_array () || nodes.empty () || nodes.size () > 128) {
		throw std::runtime_error ("an OpenSpace model needs 1 to 128 nodes");
	    }

	    for (const nlohmann::json& mesh : model.at ("meshes")) {
		holds (mesh.at ("vertexBuffer"), "vertexCount", 32);
		holds (mesh.at ("indexBuffer"), "indexCount", 2);
	    }

	    for (const nlohmann::json& animation : model.value ("animations", nlohmann::json::array ())) {
		holds (animation, "frameCount", nodes.size () * 40);

		// resourcecompiler64 2.9.74 `sub_1400F7E10`
		if (animation.value ("frameCount", uint64_t { 0 }) == 0
		    || !(numberField (animation, "framesPerSecond", 0.0f) > 0.0f)) {
		    throw std::runtime_error ("an OpenSpace animation needs frames and framesPerSecond above 0");
		}
	    }

	    std::vector<OpenSpaceTrs> placedNodes;

	    for (const nlohmann::json& node : nodes) {
		const auto t = vec (node.value ("translation", nlohmann::json ()), 3, 0.0f);
		const auto r = vec (node.value ("rotation", nlohmann::json ()), 4, 0.0f);

		// resourcecompiler64 2.9.74 `sub_1400F07B0`: four finite numbers whose square length is over float
		// epsilon
		if (node.contains ("rotation")) {
		    const auto& given = node["rotation"];
		    const bool numbers = given.is_array () && given.size () == 4
			&& std::ranges::all_of (given, [] (const nlohmann::json& v) { return v.is_number (); });
		    const float square = ((r[1] * r[1] + r[0] * r[0]) + r[2] * r[2]) + r[3] * r[3];

		    if (!numbers || !std::ranges::all_of (r, [] (float v) { return std::isfinite (v); })
			|| !(square > 1.1920929e-7f)) {
			throw std::runtime_error ("an OpenSpace node rotation is not a usable quaternion");
		    }
		}
		const auto sc = vec (node.value ("scale", nlohmann::json ()), 3, 1.0f);
		const auto m = openSpaceMatrix (r[0], r[1], r[2], node.contains ("rotation") ? r[3] : 1.0f);
		mat4 matrix (1.0f);

		// the original multiplies whole matrices: the zeros of the others decide the sign of a zero
		for (int column = 0; column < 3; column++) {
		    for (int row = 0; row < 3; row++) {
			float sum = t[row] * 0.0f;

			for (int k = 0; k < 3; k++) {
			    sum += m[column * 3 + k] * (k == row ? 1.0f : 0.0f);
			}

			matrix[column][row] = sum * sc[column];
		    }
		}

		matrix[3] = vec4 (t[0] + 0.0f, t[1] + 0.0f, t[2] + 0.0f, 1.0f);

		OpenSpaceTrs local;

		local.t = { t[0], t[1], t[2] };
		local.q = openSpaceQuat (r[0], r[1], r[2], node.contains ("rotation") ? r[3] : 1.0f);
		local.s = { sc[0], sc[1], sc[2] };

		const int above = node.value ("parent", -1);

		// the compiler takes only a node listed before this one
		if (above < -1 || above >= static_cast<int> (placedNodes.size ())) {
		    throw std::runtime_error ("an OpenSpace node has a parent that is not listed before it");
		}

		placedNodes.push_back (
		    above >= 0 ? openSpaceChild (placedNodes[static_cast<size_t> (above)], local) : local
		);

		OutBone bone;
		bone.name = node.value ("name", std::string ());
		bone.parent = above;
		bone.matrix = matrix;
		bone.skinned = false;
		outBones.push_back (bone);
	    }

	    composeBinds ();

	    bones.assign (outBones.size (), nullptr);
	    ikJoint.assign (outBones.size (), false);
	    for (const OutBone& bone : outBones) {
		layerBind.push_back (bone.matrix);
	    }

	    // the compiler bakes set by set, each listed mesh under the set's node (`sub_1400F74D0`): a mesh two sets
	    // list is baked twice, one no set lists not at all
	    const nlohmann::json& sets = model.value ("meshSets", nlohmann::json::array ());

	    const nlohmann::json& materialList = model.value ("materials", nlohmann::json::array ());
	    const nlohmann::json& meshList = model.at ("meshes");
	    std::vector<std::vector<std::vector<uint32_t>>> outputsOf (sets.size ());
	    std::vector<std::array<uint32_t, 35>> billboards;

	    for (size_t setIndex = 0; setIndex < sets.size (); setIndex++) {
		const nlohmann::json& set = sets[setIndex];
		const nlohmann::json& options = set.value ("meshes", nlohmann::json::array ()); //-V688
		const int node = set.value ("node", 0);

		if (node < 0 || static_cast<size_t> (node) >= outBones.size ()) {
		    throw std::runtime_error ("an OpenSpace mesh set names a node the model does not have");
		}

		outputsOf[setIndex].resize (options.size ());

		for (size_t option = 0; option < options.size (); option++) {
		    const nlohmann::json& mesh = meshList.at (options[option].get<size_t> ());

		    // the vertices are weighted to their node, a node without meshes is not skinned (bone flag 1)
		    outBones[static_cast<size_t> (node)].skinned = true;

		    const mat4 world = openSpaceWorld (placedNodes[static_cast<size_t> (node)]);
		    const auto normalMatrix = openSpaceNormalMatrix (world);
		    const nlohmann::json& vertexBuffer = mesh.at ("vertexBuffer");
		    const nlohmann::json& attributes = vertexBuffer.at ("attributes");
		    const size_t stride = vertexBuffer.value ("stride", size_t { 32 });
		    const size_t base = vertexBuffer.value ("byteOffset", size_t { 0 });
		    const auto attribute = [&] (const char* name, size_t v, size_t width) {
			const size_t at
			    = attributes.contains (name) ? numberField<size_t> (attributes[name], "byteOffset", 0) : 0;
			return floatsAt (base + v * stride + at, width);
		    };
		    const nlohmann::json& indexBuffer = mesh.at ("indexBuffer");
		    const bool wide = indexBuffer.value ("format", std::string ()) == "uint32";

		    // every colour is checked, used or not: not finite or outside 0..1 refuses the model
		    if (attributes.contains ("color0")) {
			result.hasVertexColors = true;

			for (size_t v = 0; v < vertexBuffer.value ("vertexCount", size_t { 0 }); v++) {
			    const auto colour = attribute ("color0", v, 4);

			    for (const float c : colour) {
				if (!std::isfinite (c) || c < 0.0f || c > 1.0f) {
				    throw std::runtime_error ("a vertex colour outside 0..1");
				}
			    }

			    result.hasVertexAlpha = result.hasVertexAlpha || colour[3] < 1.0f;
			}
		    }
		    const size_t indexBase = indexBuffer.value ("byteOffset", size_t { 0 });
		    const auto indexAt = [&] (size_t k) {
			uint32_t value = 0;

			copyAt (&value, indexBase + k * (wide ? 4 : 2), wide ? 4 : 2);

			return value;
		    };

		    for (const nlohmann::json& submesh : mesh.value ("submeshes", nlohmann::json::array ())) {
			// resourcecompiler64 2.9.74 mesh reader: a material of the list, whole triangles inside the
			// index buffer
			const auto whole = [&submesh] (const char* key) {
			    return submesh.contains (key) && submesh[key].is_number_unsigned ()
				&& submesh[key].get<uint64_t> () <= UINT32_MAX;
			};
			const uint64_t total = indexBuffer.value ("indexCount", uint64_t { 0 });

			if (!whole ("material") || submesh["material"].get<uint64_t> () >= materialList.size ()
			    || !whole ("firstIndex") || !whole ("indexCount")
			    || submesh["indexCount"].get<uint64_t> () == 0
			    || submesh["indexCount"].get<uint64_t> () % 3 != 0
			    || submesh["firstIndex"].get<uint64_t> () > total
			    || submesh["indexCount"].get<uint64_t> ()
				> total - submesh["firstIndex"].get<uint64_t> ()) {
			    throw std::runtime_error ("an OpenSpace submesh is malformed");
			}

			OutMesh out;
			// the tangents come from the texture coordinates as the file stores them (v down)
			std::vector<float> sourceUv;
			const size_t material = submesh.value ("material", size_t { 0 });
			const std::string texture = material < materialList.size ()
			    ? stringField (materialList[material], "albedoTexture", "texture_white.png")
			    : std::string ("texture_white.png");
			const bool billboard = submesh.contains ("billboard") && submesh["billboard"].is_object ();

			out.label = fileStem (texture) + (billboard ? "_billboard" : "");
			result.materials.push_back (out.label);
			result.textureOfMaterial.emplace (out.label, texture);

			if (material < materialList.size ()) {
			    const nlohmann::json& entry = materialList[material];
			    const auto feature = entry.find ("featureMaterial");

			    result.featureNameOf.emplace (
				out.label,
				feature != entry.end () && feature->is_string () ? feature->get<std::string> ()
										 : entry.value ("name", std::string ())
			    );
			}

			if (billboard) {
			    result.billboardMaterials.insert (out.label);
			}

			// only the vertices the submesh's triangles use, in the order they are first used
			const size_t first = submesh.value ("firstIndex", size_t { 0 });
			const size_t indices = submesh.value ("indexCount", size_t { 0 });
			std::vector<size_t> kept;
			std::map<uint32_t, uint32_t> renumbered;

			for (size_t k = 0; k < indices; k++) {
			    const uint32_t source = indexAt (first + k);
			    const auto [entry, added]
				= renumbered.emplace (source, static_cast<uint32_t> (kept.size ()));

			    if (added) {
				kept.push_back (source);
			    }

			    out.indices.push_back (entry->second);
			}

			const mat4 toLocal
			    = billboard ? PuppetMath::inverse (localToMesh (submesh["billboard"])) : mat4 (1.0f);

			for (const size_t v : kept) {
			    const auto p = attribute ("position", v, 3);
			    const auto n = attribute ("normal", v, 3);
			    const auto uv = attribute ("uv0", v, 2);
			    const vec4 moved = PuppetMath::transform (world, vec4 (p[0], p[1], p[2], 1.0f));
			    const vec3 turned = openSpaceNormal (normalMatrix, { n[0], n[1], n[2] });

			    out.positions.insert (out.positions.end (), { moved.x, moved.y, moved.z });

			    if (attributes.contains ("color0")) {
				out.colors.push_back (packedColor (attribute ("color0", v, 4)));
			    }

			    if (billboard) {
				const vec4 own = PuppetMath::transform (toLocal, vec4 (p[0], p[1], p[2], 1.0f));

				out.local.insert (out.local.end (), { own.x, own.y, own.z });
			    }
			    out.normals.insert (out.normals.end (), { turned.x, turned.y, turned.z });
			    out.uv.insert (out.uv.end (), { uv[0], 1.0f - uv[1] });
			    sourceUv.insert (sourceUv.end (), { uv[0], uv[1] });
			    out.boneIndices.insert (out.boneIndices.end (), { static_cast<uint32_t> (node), 0, 0, 0 });
			    out.boneWeights.insert (out.boneWeights.end (), { 1.0f, 0.0f, 0.0f, 0.0f });
			}

			out.tangents
			    = openSpaceTangents (out.positions, sourceUv, out.normals, out.indices, kept.size ());

			for (size_t v = 0; v < kept.size (); v++) {
			    Parts::normalizeReciprocal (out.normals.data () + v * 3);
			    Parts::normalizeReciprocal (out.tangents.data () + v * 4);
			}

			if (billboard) {
			    out.flags |= 0x10;
			    out.axial = submesh["billboard"].value ("alignmentMode", std::string ()) == "axial";

			    // a billboard's triangles turn the other way
			    for (size_t k = 0; k + 2 < out.indices.size (); k += 3) {
				std::swap (out.indices[k + 1], out.indices[k + 2]);
			    }

			    out.board
				= billboardRecord (submesh["billboard"], static_cast<uint32_t> (meshes.size ()), world);

			    const vec3 center (wordOf (out, 31), wordOf (out, 32), wordOf (out, 33));
			    const float reach = wordOf (out, 34);

			    out.sphereBox
				= std::array<float, 6> { center.x - reach, center.y - reach, center.z - reach,
							 center.x + reach, center.y + reach, center.z + reach };
			    billboards.push_back (*out.board);
			}

			outputsOf[setIndex][option].push_back (static_cast<uint32_t> (meshes.size ()));
			meshes.push_back (std::move (out));
		    }
		}
	    }

	    hiddenByDefault.assign (meshes.size (), false);

	    for (size_t setIndex = 0; setIndex < sets.size (); setIndex++) {
		// a set without a default choice is measured by its first mesh
		const size_t chosen = static_cast<size_t> (std::max (0, defaultChoiceOf (sets[setIndex])));

		for (size_t option = 0; option < outputsOf[setIndex].size (); option++) {
		    for (const uint32_t output : outputsOf[setIndex][option]) {
			hiddenByDefault[output] = option != chosen;
		    }
		}
	    }

	    separatedBind = true;
	    buildCapsules ();

	    // version 26 tail: flags 1 a clip changes the parents, 2 separated TRS, 4 billboards; the appearance groups
	    // follow
	    bool reparents = false;

	    for (const nlohmann::json& animation : model.value ("animations", nlohmann::json::array ())) {
		if (!animation.contains ("parentSelections")) {
		    continue;
		}

		const auto [parentAt, parentLength] = viewOf (animation["parentSelections"]);
		const size_t frames = animation.value ("frameCount", size_t { 0 });

		for (size_t f = 0; f < frames && !reparents; f++) {
		    for (size_t node = 0; node < outBones.size (); node++) {
			int16_t here = -1;

			copyAt (&here, parentAt + (f * outBones.size () + node) * 2, 2);
			reparents = reparents || here != outBones[node].parent;
		    }
		}
	    }

	    Writer tail;
	    // flag 2 is separated TRS, which every .osmodel the compiler accepts gets (2.9.74 `sub_1400F9A70`)
	    const uint32_t flags = (reparents ? 1u : 0u) | 2u | (billboards.empty () ? 0u : 4u);

	    tail.u32 (flags);
	    tail.u32 (static_cast<uint32_t> (sets.size ()));

	    for (size_t setIndex = 0; setIndex < sets.size (); setIndex++) {
		const nlohmann::json& set = sets[setIndex];
		const int choice = defaultChoiceOf (set);

		if (choice >= static_cast<int> (outputsOf[setIndex].size ())) {
		    throw std::runtime_error ("an OpenSpace mesh set's defaultChoice is not one of its meshes");
		}

		tail.u16 (static_cast<uint16_t> (choice));
		tail.u32 (static_cast<uint32_t> (outputsOf[setIndex].size ()));

		for (const auto& outputs : outputsOf[setIndex]) {
		    tail.u32 (static_cast<uint32_t> (outputs.size ()));

		    for (const uint32_t output : outputs) {
			tail.u32 (output);
		    }
		}
	    }

	    if (!billboards.empty ()) {
		tail.u32 (static_cast<uint32_t> (billboards.size ()));

		for (const auto& record : billboards) {
		    for (const uint32_t word : record) {
			tail.u32 (word);
		    }
		}
	    }

	    modelTail = std::move (tail.out);

	    for (const nlohmann::json& animation : model.value ("animations", nlohmann::json::array ())) {
		Clip clip;
		const size_t frames = animation.value ("frameCount", size_t { 0 });
		const bool loop = boolField (animation, "loop", true);
		const OpenSpaceSamples samples = openSpaceSamples (animation, frames, loop);
		const std::vector<size_t>& order = samples.order; //-V688

		clip.id = openSpaceClipId (animation);
		clip.name = animation.value ("name", std::string ());
		clip.mode = loop ? "loop" : "single";
		clip.fps = animation.value ("framesPerSecond", 30.0f);
		clip.length = static_cast<int> (samples.length);
		clip.flags = samples.flags;

		const auto bounds = animation.value ("bounds", nlohmann::json::object ());
		const auto low = vec (bounds.value ("min", nlohmann::json ()), 3, 0.0f);
		const auto high = vec (bounds.value ("max", nlohmann::json ()), 3, 0.0f);
		clip.bounds = { low[0], low[1], low[2], high[0], high[1], high[2] };
		openSpaceRootMotion (animation, clip);

		for (const nlohmann::json& event : listField (animation, "events")) {
		    if (hasString (event, "name") && hasNumber (event, "frame")) {
			clip.events.emplace_back (event["frame"].get<float> () / clip.fps, writeCompact (event));
		    }
		}

		const auto [trsAt, trsLength] = viewOf (animation.at ("nodeTransforms"));
		const size_t nodeCount = outBones.size ();
		clip.tracks.assign (nodeCount, {});

		for (size_t node = 0; node < nodeCount; node++) {
		    for (const size_t source : order) {
			const auto values = floatsAt (trsAt + (source * nodeCount + node) * 40, 10);
			Frame frame;

			frame.origin = { values[0], values[1], values[2] };
			frame.angles = eulerOf (openSpaceMatrix (values[3], values[4], values[5], values[6]));
			frame.scale = { values[7], values[8], values[9] };
			clip.tracks[node].push_back (frame);
		    }
		}

		// typed block 1: per mesh set its node's choice per sample (-1 none)
		if (!sets.empty () && animation.contains ("meshSelections")) {
		    const auto [selectionAt, selectionLength] = viewOf (animation["meshSelections"]);
		    Writer block;

		    block.u32 (static_cast<uint32_t> (sets.size ()));

		    for (size_t group = 0; group < sets.size (); group++) {
			const auto node = sets[group].value ("node", size_t { 0 });
			block.u32 (static_cast<uint32_t> (group));

			for (const size_t source : order) {
			    int16_t choice = -1;

			    copyAt (&choice, selectionAt + (source * nodeCount + node) * 2, 2);
			    block.u16 (static_cast<uint16_t> (choice));
			}
		    }

		    addTypedBlock (clip, 1, block);
		}

		// typed block 2 when a sample's parents are not the skeleton's: the distinct parent tables in order of
		// first use, which table each sample after the first takes (the first takes table 0), each table with
		// an order of its nodes that puts parents first
		if (animation.contains ("parentSelections")) {
		    const auto [parentAt, parentLength] = viewOf (animation["parentSelections"]);
		    std::vector<std::vector<int16_t>> tables;
		    std::vector<uint16_t> used;

		    for (const size_t source : order) {
			std::vector<int16_t> table (nodeCount, -1);

			for (size_t node = 0; node < nodeCount; node++) {
			    copyAt (&table[node], parentAt + (source * nodeCount + node) * 2, 2);

			    if (table[node] < -1 || table[node] >= static_cast<int> (nodeCount)) {
				throw std::runtime_error (
				    "an OpenSpace animation names a parent the model does not have"
				);
			    }
			}

			const auto found = std::ranges::find (tables, table);
			used.push_back (static_cast<uint16_t> (found - tables.begin ()));

			if (found == tables.end ()) {
			    tables.push_back (table);
			}
		    }

		    const bool own = std::ranges::any_of (tables, [&] (const std::vector<int16_t>& table) {
			for (size_t node = 0; node < nodeCount; node++) {
			    if (table[node] != outBones[node].parent) {
				return true;
			    }
			}

			return false;
		    });

		    if (own) {
			Writer block;
			block.u32 (static_cast<uint32_t> (tables.size ()));

			for (size_t f = 1; f < used.size (); f++) {
			    block.u16 (used[f]);
			}

			for (const auto& table : tables) {
			    for (const int16_t parent : table) {
				block.u16 (static_cast<uint16_t> (parent));
			    }

			    std::vector<bool> placed (nodeCount, false);
			    std::vector<uint16_t> behind;

			    while (behind.size () < nodeCount) {
				const size_t before = behind.size ();

				for (size_t node = 0; node < nodeCount; node++) {
				    const int16_t parent = table[node];

				    if (!placed[node] && (parent < 0 || placed[static_cast<size_t> (parent)])) {
					placed[node] = true;
					behind.push_back (static_cast<uint16_t> (node));
				    }
				}

				// no engine loads a table that does not put every node behind its parent
				if (behind.size () == before) {
				    throw std::runtime_error (
					"an OpenSpace animation hangs its nodes on each other in a circle"
				    );
				}
			    }

			    for (const uint16_t node : behind) {
				block.u16 (node);
			    }
			}

			addTypedBlock (clip, 2, block);
		    }
		}

		clips.push_back (std::move (clip));
	    }

	    for (size_t k = 0; k < outBones.size (); k++) {
		indexOf[outBones[k].name] = static_cast<int> (k);
	    }

	    buildAttachments ();
	    applyConstraints ();

	    Writer w;

	    writeMeshes (w);
	    writeSkeleton (w);
	    writeAttachments (w);
	    writeClips (w);

	    w.text ("MDLE0002");
	    const size_t next = w.out.size ();
	    w.u32 (0);
	    w.u32 (static_cast<uint32_t> (layerBind.size () * 64));

	    for (const mat4& matrix : layerBind) {
		writeMatrix (w, matrix);
	    }

	    w.u8 (0);
	    patchLength (w, next, static_cast<uint32_t> (w.out.size () - 1));
	    fillResult (std::move (w.out));

	    return std::move (result);
	}

	// -1 without one, which is anything but a whole number of 0 or more
	static int defaultChoiceOf (const nlohmann::json& set) {
	    const auto choice = wholeNumber (set.value ("defaultChoice", nlohmann::json ()));

	    return choice && std::in_range<int> (*choice) ? static_cast<int> (*choice) : -1;
	}

	static float wordOf (const OutMesh& mesh, size_t k) { return std::bit_cast<float> ((*mesh.board)[k]); }

	// written row by row with the place in the last column
	static mat4 localToMesh (const nlohmann::json& billboard) {
	    const nlohmann::json rows = billboard.value ("localToMesh", nlohmann::json::array ());
	    mat4 matrix (1.0f);

	    for (size_t row = 0; row < 4 && row < rows.size (); row++) {
		for (size_t column = 0; column < 4 && column < rows[row].size (); column++) {
		    matrix[static_cast<int> (column)][static_cast<int> (row)] = rows[row][column].get<float> ();
		}
	    }

	    return matrix;
	}

	// a billboard submesh's 35 word record (wallpaper64 reads +0 mesh, +12 axial, +24 the frame, +104 the up axis,
	// +120 the lighting factor, +136 the radius)
	static std::array<uint32_t, 35> billboardRecord (const nlohmann::json& b, uint32_t mesh, const mat4& world) {
	    std::array<uint32_t, 35> words {};
	    const auto put = [&words] (size_t at, float value) { std::memcpy (&words[at], &value, sizeof (value)); };
	    const auto pick = [&b] (const char* key, std::initializer_list<const char*> names) {
		const std::string value = b.value (key, std::string ());
		uint32_t index = 0;

		for (const char* name : names) {
		    if (value == name) {
			return index;
		    }

		    index++;
		}

		return 0u;
	    };

	    words[0] = mesh;
	    words[1] = b.value ("inheritScale", true) ? 1 : 0;
	    words[2] = pick ("mode", { "view_rotation", "raymap_camera_pos" });
	    words[3] = pick ("alignmentMode", { "free", "axial" });
	    words[4] = pick ("upSpace", { "camera", "world", "model" });
	    words[5] = pick ("sizeMode", { "world", "screen" });

	    const mat4 local = localToMesh (b);

	    for (int column = 0; column < 4; column++) {
		for (int row = 0; row < 4; row++) {
		    put (
			static_cast<size_t> (column) * 4 + row + 6,
			((world[0][row] * local[column][0] + world[1][row] * local[column][1])
			 + world[2][row] * local[column][2])
			    + world[3][row] * local[column][3]
		    );
		}
	    }

	    const nlohmann::json& offset = b.value ("rotationOffset", nlohmann::json::array ({ 0, 0, 0, 1 }));
	    const nlohmann::json& up = b.value ("upAxis", nlohmann::json::array ({ 0, 1, 0 }));
	    const nlohmann::json& bounds = b.value ("bounds", nlohmann::json::object ());
	    const nlohmann::json& center = bounds.value ("center", nlohmann::json::array ({ 0, 0, 0 }));

	    for (size_t k = 0; k < 4; k++) {
		put (22 + k, k < offset.size () ? offset[k].get<float> () : 0.0f);
	    }

	    const auto three = [] (const nlohmann::json& list) {
		vec3 out (0.0f);

		for (size_t k = 0; k < 3 && k < list.size (); k++) {
		    out[static_cast<int> (k)] = list[k].get<float> ();
		}

		return out;
	    };
	    const vec4 middle = PuppetMath::transform (world, vec4 (three (center), 1.0f));
	    vec3 axis = three (up);

	    if (words[4] == 2) {
		vec3 turned;

		for (int row = 0; row < 3; row++) {
		    turned[row] = (axis.y * world[1][row] + axis.x * world[0][row]) + axis.z * world[2][row];
		}

		axis = turned * (1.0f / std::sqrt ((turned.x * turned.x + turned.y * turned.y) + turned.z * turned.z));
	    }

	    for (int k = 0; k < 3; k++) {
		put (static_cast<size_t> (k) + 26, axis[k]);
		put (static_cast<size_t> (k) + 31, middle[k]);
	    }

	    const auto square = [&world] (int column) {
		const vec4& c = world[column];

		return (c.y * c.y + c.x * c.x) + c.z * c.z;
	    };

	    put (29, b.value ("screenSize", 0.0f));
	    put (30, b.value ("lightingNormalFactor", 0.0f));
	    put (34, bounds.value ("radius", 0.0f) * std::sqrt ((square (1) + square (0)) + square (2)));
	    return words;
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
	// model flag 2 (WE 2.9 separated TRS): every .osmodel, an FBX whose options ask for separatedtrs
	bool separatedBind = false;
	std::vector<OutMesh> meshes;
	std::map<std::string, size_t> morphMeshOf;
	std::map<std::string, std::map<std::string, size_t>> shapeOf;
	std::vector<Capsule> capsules;
	std::vector<bool> measured;
	std::vector<Clip> clips;
	uint64_t nextClipId = 1;
	std::vector<uint8_t> modelTail;
	std::vector<mat4> layerBind;
	// an OpenSpace mesh that its group's default choice hides (left out of the capsules)
	std::vector<bool> hiddenByDefault;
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
	    const auto nameless = records.find ("");

	    // the root has no parent, which reads like a parent without a name: the two would hang on each other. The
	    // original takes all the memory there is then
	    if (nameless != records.end () && nameless->second->ancestor && !scene.root->name.empty ()) {
		throw std::runtime_error ("a bone or a mesh of the model has no name");
	    }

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

	    if (!scene.root->name.empty () && root != records.end () && root->second->ancestor) {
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
		throw NoSkeleton ("the model has no skeleton");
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

	void composeBinds () {
	    bindGlobal.resize (outBones.size ());

	    for (size_t k = 0; k < outBones.size (); k++) {
		bindGlobal[k] = outBones[k].parent < 0
		    ? outBones[k].matrix
		    : PuppetMath::multiply (bindGlobal[static_cast<size_t> (outBones[k].parent)], outBones[k].matrix);
		inverseBind.push_back (PuppetMath::inverse (bindGlobal[k]));
	    }
	}

	void bindPose () {
	    composeBinds ();

	    for (size_t k = 0; k < outBones.size (); k++) {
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

	    if (!source.colors.empty ()) {
		result.hasVertexColors = true;
		result.hasVertexAlpha = result.hasVertexAlpha
		    || std::any_of (source.colors.front ().begin (), source.colors.front ().end (),
				    [] (const Assimp::Color& rgba) { return !(rgba[3] >= 1.0f); });
	    }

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
			// a bone whose vertices were all joined into earlier ones keeps their old numbers, the original
			// writes past its vertices then
			if (w.vertex >= count) {
			    continue;
			}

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
		// the compiler loses the colours of a mesh it splits, they come out white
		if (!options.fixBugs) {
		    for (OutMesh& piece : pieces) {
			piece.colors.clear ();
		    }
		}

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

	// resourcecompiler64 2.9.74 `sub_1400CBE50` with model flag 2: every local basis row normalised with the fast
	// inverse square root (one Newton step), its rotation by quat_cast, its scale the exact row lengths, then
	// composed apart (scale times the parent's, rotation after the parent's, position along the parent's rotation
	// of the parent-scaled translation) and turned back into rows scaled by the scale
	static mat4 composeSeparated (const glm::quat& turn, const vec3& scale, const vec3& position) {
	    const glm::mat3 rotation = glm::mat3_cast (turn);
	    mat4 result (1.0f);

	    for (int r = 0; r < 3; r++) {
		result[r] = vec4 (rotation[r] * scale[r], 0.0f);
	    }

	    result[3] = vec4 (position, 1.0f);
	    return result;
	}

	[[nodiscard]] std::vector<mat4> separatedBindPose () const {
	    std::vector<mat4> world (outBones.size (), mat4 (1.0f));
	    std::vector<glm::quat> turn (outBones.size ());
	    std::vector<vec3> stretch (outBones.size (), vec3 (1.0f));

	    for (size_t k = 0; k < outBones.size (); k++) {
		const mat4& local = outBones[k].matrix;
		glm::mat3 rows (1.0f);
		vec3 scale (1.0f);

		for (int r = 0; r < 3; r++) {
		    const vec4 row = local[r];
		    const float square = (row.w * row.w + row.z * row.z) + (row.y * row.y + row.x * row.x);

		    rows[r] = vec3 (row) * quickInverseRoot (square);
		    scale[r] = std::sqrt (square);
		}

		const glm::quat own = glm::quat_cast (rows);
		const vec3 move (local[3]);
		const int parent = outBones[k].parent;

		if (parent < 0 || static_cast<size_t> (parent) >= k) {
		    turn[k] = own;
		    stretch[k] = scale;
		    world[k] = composeSeparated (own, scale, move);
		    continue;
		}

		const vec3 reach = turn[parent] * (stretch[parent] * move);
		turn[k] = turn[parent] * own;
		stretch[k] = scale * stretch[parent];
		world[k] = composeSeparated (turn[k], stretch[k], vec3 (world[parent][3]) + reach);
	    }

	    return world;
	}

	void buildCapsules () {
	    // a separated TRS model (every .osmodel, an FBX with separatedtrs) measures them in its separated bind pose
	    const std::vector<mat4> capsuleBind = separatedBind ? separatedBindPose () : bindGlobal;
	    std::vector<mat4> capsuleInverse = inverseBind;

	    if (separatedBind) {
		for (size_t k = 0; k < capsuleBind.size () && k < capsuleInverse.size (); k++) {
		    capsuleInverse[k] = PuppetMath::inverse (capsuleBind[k]);
		}
	    }

	    std::vector<vec3> low (bones.size (), vec3 (FLOAT_MAX));
	    std::vector<vec3> high (bones.size (), vec3 (-FLOAT_MAX));

	    measured.assign (bones.size (), false);

	    for (size_t m = 0; m < meshes.size (); m++) {
		const OutMesh& mesh = meshes[m];

		if (m < hiddenByDefault.size () && hiddenByDefault[m]) {
		    continue;
		}

		for (size_t slot = 0; slot < mesh.boneWeights.size (); slot++) {
		    if (!(mesh.boneWeights[slot] > 0.5f)) {
			continue;
		    }

		    const size_t bone = mesh.boneIndices[slot];
		    const size_t vertex = slot / 4;
		    const auto [middle, half] = mesh.board.has_value ()
			? turningBox (mesh, vertex, capsuleInverse[bone])
			: std::pair (
			      vec3 (
				  PuppetMath::transform (
				      capsuleInverse[bone],
				      vec4 (
					  mesh.positions[vertex * 3], mesh.positions[vertex * 3 + 1],
					  mesh.positions[vertex * 3 + 2], 1.0f
				      )
				  )
			      ),
			      vec3 (0.0f)
			  );

		    low[bone] = glm::min (low[bone], middle - half);
		    high[bone] = glm::max (high[bone], middle + half);
		    measured[bone] = true;
		}
	    }

	    capsules.assign (bones.size (), {});

	    for (size_t k = 0; k < bones.size (); k++) {
		if (!measured[k]) {
		    continue;
		}

		const vec3 extent = high[k] - low[k];
		const vec3 center = low[k] + extent * 0.5f;
		const vec4 origin = PuppetMath::transform (
		    capsuleInverse[k], vec4 (capsuleBind[k][3][0], capsuleBind[k][3][1], capsuleBind[k][3][2], 1.0f)
		);

		capsules[k].half = extent * 0.5f;
		capsules[k].matrix = mat4 (1.0f);
		capsules[k].matrix[3] = vec4 (center - vec3 (origin), 1.0f);
	    }
	}

	[[nodiscard]] std::array<float, 6> boxOfFrames (const Clip& clip, int from, int to) const {
	    vec3 minimum (FLOAT_MAX), maximum (-FLOAT_MAX);

	    for (int f = from; f <= to; f++) {
		const std::vector<mat4> world = worldsAt (outBones, clip, storedFrame (clip, f));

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

	    if (!PuppetMath::fitsModelFile (std::fmax (animation.duration, 0.0), bones.size ())) {
		throw std::runtime_error ("an animation of the model is too long for a model file");
	    }

	    clip.length = static_cast<int> (std::fmax (animation.duration, 0.0));
	    clip.fps = animation.ticksPerSecond == 0.0 ? 30.0f : static_cast<float> (animation.ticksPerSecond);

	    // an animation of a single key has no length, but it keeps that pose
	    const int baked = std::max (clip.length, 1);

	    clip.tracks.assign (bones.size (), {});

	    for (const NodeAnimation& channel : animation.channels) {
		const auto found = indexOf.find (channel.node);

		if (found != indexOf.end ()) {
		    clip.tracks[static_cast<size_t> (found->second)] = bakeChannel (channel, baked);
		}
	    }

	    for (size_t k = 0; k < bones.size (); k++) {
		if (clip.tracks[k].empty ()) {
		    clip.tracks[k].assign (static_cast<size_t> (baked), restFrame (outBones[k].matrix));
		}
	    }

	    // WE 2.9: a looping clip (flag 4) keeps its `length` frames, others repeat the first one at the end
	    if (clip.mode == "loop" && clip.length > 0) {
		clip.flags |= 4;
	    } else if (clip.length > 0) {
		for (auto& frames : clip.tracks) {
		    frames.push_back (frames.front ());
		}
	    }

	    bakeMorphTracks (clip, animation);
	    clip.bounds = boxOfFrames (clip, 0, sampleCount (clip) - 1);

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
		    std::vector<float> samples = bakeShape (keys[shape], std::max (clip.length, 1));

		    samples.resize (static_cast<size_t> (sampleCount (clip)));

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

	    if (clips[chained].cut) {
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
		matchLoop (clip, source, static_cast<int> (start), static_cast<int> (end), clip.rootBone);
	    }

	    clip.bounds = clip.tracks.empty () ? boxOfFrames (source, static_cast<int> (start), static_cast<int> (end))
					       : boxOfFrames (clip, 0, static_cast<int> (end - start));

	    return clip;
	}

	void attachEvents () {
	    for (const EventSpec& event : options.events) {
		Clip* target = eventTarget (event);

		if (target == nullptr || !std::isfinite (target->fps) || !(target->fps > 0.0f)) {
		    continue;
		}

		nlohmann::json text = nlohmann::json::object ();

		text["name"] = event.name;
		text["frame"] = event.frame;

		if (event.type == 1) {
		    text["type"] = 1;
		}

		target->events.emplace_back (static_cast<float> (event.frame) / target->fps, text.dump ());
	    }
	}

	Clip* eventTarget (const EventSpec& event) {
	    const bool byId = event.hasClip && event.clip != 0;

	    for (Clip& clip : clips) {
		const bool found = byId ? clip.id == event.clip : clip.name == event.animation;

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

	    return writeCompact (value);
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

	    return writeCompact (value);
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

	    controllers.reserve (ikControllers.size ());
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
	    if (ikControllers.empty ()) {
		return;
	    }

	    const bool borrowed = clip.cut && clip.tracks.empty ();
	    const Clip& frames = borrowed ? clips[clip.source] : clip;
	    const int from = borrowed ? static_cast<int> (clip.start) : 0;
	    std::vector<std::vector<mat4>> worlds;

	    worlds.reserve (sampleCount (clip));
	    for (int f = 0; f < sampleCount (clip); f++) {
		worlds.push_back (
		    frames.tracks.empty () ? bindGlobal : worldsAt (outBones, frames, storedFrame (frames, from + f))
		);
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

	// a vertex in the bone's own frame, summed as the compiler does
	[[nodiscard]] vec3 inBone (size_t bone, const OutMesh& mesh, size_t vertex) const {
	    const vec4 point (
		mesh.positions[vertex * 3], mesh.positions[vertex * 3 + 1], mesh.positions[vertex * 3 + 2], 1.0f
	    );

	    return vec3 (PuppetMath::transform (inverseBind[bone], point));
	}

	static bool finite (const vec3& v) { return std::isfinite (v.x) && std::isfinite (v.y) && std::isfinite (v.z); }

	static float squaredLength (const vec3& v) { return (v.y * v.y + v.x * v.x) + v.z * v.z; }

	// WE 2.9's skin tip of each bone: the vertices weighted more than half to it, in its own frame, without
	// repeats; the mean of the farthest fifth of them (at least three) when that is not next to nothing beside the
	// farthest one, else zero
	[[nodiscard]] std::vector<std::array<float, 3>> skinTips () const {
	    std::vector<std::vector<vec3>> points (outBones.size ());

	    for (const OutMesh& mesh : meshes) {
		const size_t count = mesh.positions.size () / 3;

		if ((mesh.flags & 2) != 0 || count == 0 || mesh.positions.size () != count * 3
		    || mesh.boneIndices.size () != count * 4 || mesh.boneWeights.size () != count * 4) {
		    continue;
		}

		for (size_t v = 0; v < count; v++) {
		    if (!finite (vec3 (mesh.positions[v * 3], mesh.positions[v * 3 + 1], mesh.positions[v * 3 + 2]))) {
			continue;
		    }

		    for (size_t slot = 0; slot < 4; slot++) {
			const float weight = mesh.boneWeights[v * 4 + slot];
			const uint32_t bone = mesh.boneIndices[v * 4 + slot];

			if (!std::isfinite (weight) || !(weight > 0.5f) || bone >= outBones.size ()) {
			    continue;
			}

			const vec3 local = inBone (bone, mesh, v);

			if (finite (local) && std::isfinite (squaredLength (local))) {
			    points[bone].push_back (local);
			}
		    }
		}
	    }

	    std::vector<std::array<float, 3>> tips (outBones.size (), { 0.0f, 0.0f, 0.0f });

	    for (size_t bone = 0; bone < points.size (); bone++) {
		std::vector<vec3>& list = points[bone];

		if (list.empty ()) {
		    continue;
		}

		std::sort (list.begin (), list.end (), [] (const vec3& a, const vec3& b) {
		    return a.x != b.x ? a.x < b.x : (a.y != b.y ? a.y < b.y : a.z < b.z);
		});
		list.erase (std::unique (list.begin (), list.end ()), list.end ());
		std::stable_sort (list.begin (), list.end (), [] (const vec3& a, const vec3& b) {
		    return squaredLength (a) > squaredLength (b);
		});

		const size_t used = std::min (list.size (), std::max<size_t> (3, (list.size () + 4) / 5));
		vec3 sum (0.0f);

		for (size_t i = 0; i < used; i++) {
		    sum.x += list[i].x;
		    sum.y += list[i].y;
		    sum.z += list[i].z;
		}

		const auto divisor = static_cast<float> (used);
		const vec3 mean (sum.x / divisor, sum.y / divisor, sum.z / divisor);
		const float squared = squaredLength (mean);

		if (finite (mean) && std::isfinite (squared) && squared > squaredLength (list.front ()) * 0.000001f) {
		    tips[bone] = { mean.x, mean.y, mean.z };
		}
	    }

	    return tips;
	}

	// where a billboard's vertex can be, seen from the bone, as a middle and a half size: anywhere on a sphere
	// around the billboard's place, on a circle around its axis for an axial one
	static std::pair<vec3, vec3> turningBox (const OutMesh& mesh, size_t vertex, const mat4& toBone) {
	    const auto word = [&mesh] (size_t k) { return wordOf (mesh, k); };
	    const auto lengthOf = [] (float x, float y, float z) { return std::sqrt ((x * x + y * y) + z * z); };
	    const float x = lengthOf (word (6), word (7), word (8)) * mesh.local[vertex * 3];
	    const float y = lengthOf (word (10), word (11), word (12)) * mesh.local[vertex * 3 + 1];
	    const float z = lengthOf (word (14), word (15), word (16)) * mesh.local[vertex * 3 + 2];
	    vec3 place (word (18), word (19), word (20));
	    vec3 axis (0.0f);
	    float squared = y * y + x * x;

	    if (mesh.axial) {
		const float inverse = 1.0f / lengthOf (word (26), word (27), word (28));

		axis = vec3 (word (26) * inverse, word (27) * inverse, word (28) * inverse);
		place = vec3 (place.x + axis.x * y, place.y + axis.y * y, place.z + axis.z * y);
		squared = x * x;
	    }

	    const float reach = std::sqrt (squared + z * z);
	    vec3 half;

	    for (int k = 0; k < 3; k++) {
		const float a = toBone[0][k], b = toBone[1][k], c = toBone[2][k];
		const float along = (a * axis.x + axis.y * b) + axis.z * c;

		half[k] = std::sqrt (std::fmax (((b * b + a * a) + c * c) - along * along, 0.0f)) * reach;
	    }

	    return { vec3 (PuppetMath::transform (toBone, vec4 (place, 1.0f))), half };
	}

	// WE 2.9 measures a bone's box from the bone: the half size plus the middle's distance on every axis of its
	// capsule; zero for a bone no vertex belongs to
	[[nodiscard]] std::vector<float> boxReaches () const {
	    std::vector<float> reaches (outBones.size (), 0.0f);

	    for (size_t bone = 0; bone < outBones.size () && bone < capsules.size (); bone++) {
		if (measured[bone]) {
		    reaches[bone]
			= std::sqrt (squaredLength (glm::abs (vec3 (capsules[bone].matrix[3])) + capsules[bone].half));
		}
	    }

	    return reaches;
	}

	// the json `constraints`: the text of a bone's physics settings, then the defaults every bone
	// with settings gets, `tp` by WE 2.9's model rules (ModelBoneReach)
	void applyConstraints () {
	    for (const auto& [name, config] : options.constraints) {
		// a name two bones of an .osmodel have means the last one
		if (const auto bone = indexOf.find (name); bone != indexOf.end ()) {
		    outBones[static_cast<size_t> (bone->second)].constraints = config;
		}
	    }

	    const bool any = std::any_of (outBones.begin (), outBones.end (), [] (const OutBone& bone) {
		return !bone.constraints.empty ();
	    });
	    const std::vector<std::array<float, 3>> tips
		= any && skinning ? skinTips () : std::vector<std::array<float, 3>> {};
	    const std::vector<float> boxes = any ? boxReaches () : std::vector<float> {};

	    for (size_t k = 0; k < outBones.size (); k++) {
		if (outBones[k].constraints.empty ()) {
		    continue;
		}

		const ChildReach children = reachOfChildren (outBones, bindGlobal, inverseBind, k);
		const vec3 offset (outBones[k].matrix[3]);
		ModelBoneReach reach;

		if (!tips.empty ()) {
		    reach.skinTip = tips[k];
		}

		reach.children = children.children;
		reach.longest = children.longest;
		reach.childOffset = children.offset;
		reach.boxReach = boxes[k];
		reach.hasParent = outBones[k].parent >= 0;
		reach.parentOffset = std::sqrt ((offset.y * offset.y + offset.x * offset.x) + offset.z * offset.z);

		const std::string text = modelBoneConstraints (outBones[k].constraints, reach);

		if (!text.empty ()) {
		    outBones[k].constraints = ikSets.empty () ? withoutEditorKeys (text) : withIkLimits (k, text);
		}
	    }
	}

	void writeMeshes (Writer& w) const {
	    const uint32_t colorBit = options.vertexColors ? 0x8000000u : 0u;

	    w.text ("MDLV0026");
	    w.u32 ((skinning ? 0x180000fu : 0xfu) | colorBit);
	    w.u32 (1);
	    w.u32 (static_cast<uint32_t> (meshes.size ()));

	    for (const OutMesh& mesh : meshes) {
		const size_t count = mesh.positions.size () / 3;

		const bool local = !mesh.local.empty ();
		const bool wide = count > 65535;

		w.text (materialPath (mesh.label));
		w.u32 (mesh.flags | (wide ? 1u : 0u));
		writeBounds (w, mesh, count);
		w.u32 ((skinning ? 0x180000fu : 0xfu) | (local ? 0x2000000u : 0u) | colorBit);
		w.u32 (
		    static_cast<uint32_t> (
			count * ((skinning ? 80 : 48) + (local ? 12 : 0) + (options.vertexColors ? 4 : 0))
		    )
		);
		writeVertices (w, mesh, count);
		writeIndices (w, mesh, wide);

		for (int i = 0; i < 6; i++) {
		    w.u8 (0);
		}
	    }

	    // version 26: the model's flags, appearance groups and billboards
	    if (modelTail.empty ()) {
		w.u32 (options.separatedTrs ? 2u : 0u);
		w.u32 (0);
	    } else {
		w.out.insert (w.out.end (), modelTail.begin (), modelTail.end ());
	    }
	}

	static std::array<float, 6> boundsOf (const OutMesh& mesh, size_t count) {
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

	    if (mesh.sphereBox.has_value ()) {
		for (size_t axis = 0; axis < 3; axis++) {
		    lowest[axis] = std::min (lowest[axis], (*mesh.sphereBox)[axis]);
		    highest[axis] = std::max (highest[axis], (*mesh.sphereBox)[axis + 3]);
		}
	    }

	    return { lowest[0], lowest[1], lowest[2], highest[0], highest[1], highest[2] };
	}

	static void writeBounds (Writer& w, const OutMesh& mesh, size_t count) {
	    for (const float value : boundsOf (mesh, count)) {
		w.f32 (value);
	    }
	}

	void writeVertices (Writer& w, const OutMesh& mesh, size_t count) const {
	    for (size_t v = 0; v < count; v++) {
		for (size_t axis = 0; axis < 3; axis++) {
		    w.f32 (mesh.positions[v * 3 + axis]);
		}

		if (!mesh.local.empty ()) {
		    for (size_t axis = 0; axis < 3; axis++) {
			w.f32 (mesh.local[v * 3 + axis]);
		    }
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

		if (options.vertexColors) {
		    w.u32 (v < mesh.colors.size () ? mesh.colors[v] : 0xffffffffu);
		}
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

	// MDLA0007: the clips, then state machines, blend parameters and blend animations; a file without blend shapes
	// ends one byte early (the terminator of the next block is not written)
	void writeClips (Writer& w) const {
	    w.text ("MDLA0007");

	    const size_t next = w.out.size ();

	    w.u32 (0);
	    w.u32 (static_cast<uint32_t> (clips.size ()));

	    for (const Clip& clip : clips) {
		writeClip (w, clip);
	    }

	    std::vector<GraphClip> graphClips;

	    graphClips.reserve (clips.size ());
	    for (const Clip& clip : clips) {
		graphClips.push_back ({ clip.id, clip.fps, clip.length, clip.events });
	    }

	    const std::vector<uint8_t> graph = writeAnimationGraph (
		options.animationGraph, graphClips, layerBind.empty () ? NameStyle::Trimmed : NameStyle::AsWritten
	    );
	    w.out.insert (w.out.end (), graph.begin (), graph.end ());

	    // an OpenSpace model's bind matrices (MDLE) follow the clips right away
	    if (!layerBind.empty ()) {
		patchLength (w, next, static_cast<uint32_t> (w.out.size ()));
		return;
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
	    w.u32 (static_cast<uint32_t> (clip.id >> 32));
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
	    } else if ((clip.flags & 0x1F800) != 0) {
		w.u32 (static_cast<uint32_t> (clip.rootBone));
	    }

	    w.u32 (static_cast<uint32_t> (clip.events.size ()));

	    for (const auto& [time, text] : clip.events) {
		w.f32 (time);
		w.text (text);
	    }

	    w.u32 (clip.typedCount);
	    w.out.insert (w.out.end (), clip.typedBlocks.begin (), clip.typedBlocks.end ());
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

	    float lowest = std::numeric_limits<float>::max (), highest = std::numeric_limits<float>::lowest ();

	    for (const OutMesh& mesh : meshes) {
		const auto box = boundsOf (mesh, mesh.positions.size () / 3);

		lowest = std::min (lowest, box[1]);
		highest = std::max (highest, box[4]);
		result.height = highest - lowest;
		result.meshes.push_back (
		    { mesh.label, mesh.uv, mesh.positions, mesh.indices, mesh.boneIndices, mesh.boneWeights,
		      mesh.normals, mesh.tangents, mesh.shapes.size () }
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
	    const int to = borrowed ? static_cast<int> (clip.end) : sampleCount (clip) - 1;

	    for (int f = from; f <= to && !frames.tracks.empty (); f++) {
		std::vector<std::array<float, 16>> pose;

		for (const mat4& world : worldsAt (outBones, frames, storedFrame (frames, f))) {
		    pose.push_back (flat (world));
		}

		info.poses.push_back (std::move (pose));
	    }

	    return info;
	}
    };
}

namespace {
    // an OpenSpace model's `animationStateMachines` (camelCase, transitions inside their state, a state's automatic
    // successor) in the editor's form that writeAnimationGraph reads; the automatic successor becomes a transition
    // without target numbered from 1 in each machine
    nlohmann::json openSpaceMachines (const nlohmann::json& model) {
	nlohmann::json machines = nlohmann::json::array ();

	for (const nlohmann::json& machine : model.value ("animationStateMachines", nlohmann::json::array ())) {
	    nlohmann::json out = { { "id", machine.value ("id", nlohmann::json ()) },
				   { "name", machine.value ("name", std::string ()) },
				   { "defaulttarget", machine.value ("defaultTarget", nlohmann::json ()) },
				   { "targets", nlohmann::json::array () },
				   { "states", nlohmann::json::array () },
				   { "transitions", nlohmann::json::array () } };
	    uint64_t automatic = 1;

	    for (const nlohmann::json& target : machine.value ("targets", nlohmann::json::array ())) {
		out["targets"].push_back (
		    { { "id", target.value ("id", nlohmann::json ()) },
		      { "name", target.value ("name", std::string ()) },
		      { "entrystate", target.value ("entryState", nlohmann::json ()) } }
		);
	    }

	    for (const nlohmann::json& state : machine.value ("states", nlohmann::json::array ())) {
		nlohmann::json converted
		    = { { "id", state.value ("id", nlohmann::json ()) },
			{ "name", state.value ("name", std::string ()) },
			{ "source", state.value ("animation", nlohmann::json ()) },
			{ "playbackrate", state.value ("playbackRate", 1.0) },
			{ "minimumadditionalrepetitions", state.value ("minimumAdditionalRepetitions", 0) },
			{ "maximumadditionalrepetitions", state.value ("maximumAdditionalRepetitions", 0) },
			{ "flags", state.value ("flags", 0) },
			{ "entryevents", state.value ("entryevents", nlohmann::json::array ()) },
			{ "exitevents", state.value ("exitevents", nlohmann::json::array ()) } };

		out["states"].push_back (converted);

		for (const nlohmann::json& transition : state.value ("transitions", nlohmann::json::array ())) {
		    out["transitions"].push_back (
			{ { "id", transition.value ("id", nlohmann::json ()) },
			  { "sources", nlohmann::json::array ({ converted["id"] }) },
			  { "target", transition.value ("target", nlohmann::json ()) },
			  { "destination", transition.value ("destination", nlohmann::json ()) },
			  { "blendduration", transition.value ("blendDuration", 0.0) },
			  { "weight", transition.value ("weight", 1.0) },
			  { "flags", transition.value ("flags", 0) },
			  { "destinationoffset", transition.value ("destinationOffset", 0.0) },
			  { "exitoffset", transition.value ("exitOffset", 0.0) },
			  { "exitmarker", transition.value ("exitMarker", std::string ()) } }
		    );
		}

		if (state.contains ("automaticSuccessor") && !state["automaticSuccessor"].is_null ()) {
		    out["transitions"].push_back (
			{ { "id", automatic++ },
			  { "sources", nlohmann::json::array ({ converted["id"] }) },
			  { "target", nullptr },
			  { "destination", state["automaticSuccessor"] },
			  { "blendduration", state.value ("automaticBlendDuration", 0.0) },
			  { "weight", 1.0 },
			  { "flags", 0 } }
		    );
		}
	    }

	    machines.push_back (out);
	}

	return machines;
    }
}

SkeletalModel compileOpenSpaceModel (
    const std::string& json, const std::vector<uint8_t>& blob,
    const std::function<std::string (const std::string& material)>& materialPath, const std::string& optionsJson
) {
    static const Assimp::Scene empty;

    if (Data::Utils::nestsTooDeep (json)) {
	throw std::runtime_error ("the OpenSpace model nests too deep");
    }

    const nlohmann::json model = nlohmann::json::parse (json);
    SkeletalOptions options;

    // of the options' `editor` an .osmodel takes the attachments and the constraints, the rest is in its own file
    SkeletalOptions given = skeletalOptionsFromJson (optionsJson);

    options.vertexColors = given.vertexColors;
    options.attachments = std::move (given.attachments);
    options.constraints = std::move (given.constraints);

    if (model.contains ("animationStateMachines")) {
	options.animationGraph = nlohmann::json { { "animationstatemachines", openSpaceMachines (model) } }.dump ();
    }

    const bool skinning = !optionsJson.empty () && nlohmann::json::parse (optionsJson).value ("skinning", false);

    return SkeletalCompiler (empty, skinning, materialPath, options).compileOpenSpace (model, blob);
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
