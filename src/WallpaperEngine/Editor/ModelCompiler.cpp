#include "ModelCompiler.h"

#include "ByteOut.h"
#include "PathSafety.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <glm/gtc/constants.hpp>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace WallpaperEngine::Editor {
namespace {
    struct Corner {
	int position = -1;
	int texture = -1;
	int normal = -1;
	// the second texture coordinate set (an FBX with two UV layers, written as the fourth number of a corner), only
	// the importer's join looks at it
	int texture2 = -1;
	// the file's tangent and bitangent of the corner (`vtan` / `vbit` lines, an FBX with tangent layers; fifth and
	// sixth number of a corner)
	int tangent = -1;
	int bitangent = -1;

	bool operator< (const Corner& other) const {
	    return std::tie (position, texture, normal, texture2, tangent, bitangent) < std::tie (
		       other.position, other.texture, other.normal, other.texture2, other.tangent, other.bitangent
		   );
	}
    };

    int resolve (long index, size_t count) {
	if (index > 0) {
	    return static_cast<int> (index - 1);
	}

	if (index < 0) {
	    return static_cast<int> (static_cast<long> (count) + index);
	}

	return -1;
    }

    Corner corner (
	const std::string& token, size_t positions, size_t textures, size_t normals, size_t textures2, size_t tangents
    ) {
	Corner out;
	std::string parts[6];
	size_t part = 0;

	for (const char c : token) {
	    if (c == '/') {
		if (++part > 5) {
		    break;
		}
	    } else {
		parts[part] += c;
	    }
	}

	out.position = parts[0].empty () ? -1 : resolve (std::stol (parts[0]), positions);
	out.texture = parts[1].empty () ? -1 : resolve (std::stol (parts[1]), textures);
	out.normal = parts[2].empty () ? -1 : resolve (std::stol (parts[2]), normals);
	out.texture2 = parts[3].empty () ? -1 : resolve (std::stol (parts[3]), textures2);
	out.tangent = parts[4].empty () ? -1 : resolve (std::stol (parts[4]), tangents);
	out.bitangent = parts[5].empty () ? -1 : resolve (std::stol (parts[5]), tangents);

	if (out.position < 0 || static_cast<size_t> (out.position) >= positions
	    || (out.texture >= static_cast<int> (textures)) || (out.normal >= static_cast<int> (normals))
	    || (out.texture2 >= static_cast<int> (textures2)) || out.tangent >= static_cast<int> (tangents)
	    || out.bitangent >= static_cast<int> (tangents)) {
	    throw std::runtime_error ("a face names a vertex the file does not have");
	}

	return out;
    }

    void normalize3 (float* v) {
	const float length = std::sqrt (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

	if (length > 1e-12f) {
	    v[0] /= length;
	    v[1] /= length;
	    v[2] /= length;
	}
    }

    void parseMaterials (const std::string& text, std::map<std::string, ObjMaterial>& out) {
	std::istringstream lines (text);
	std::string line;
	ObjMaterial* current = nullptr;

	while (std::getline (lines, line)) {
	    std::istringstream words (line);
	    std::string key;

	    words >> key;

	    if (key == "newmtl") {
		std::string name;

		std::getline (words >> std::ws, name);

		while (!name.empty () && (name.back () == '\r' || name.back () == ' ')) {
		    name.pop_back ();
		}

		current = &out[name];
	    } else if (current != nullptr && key == "Kd") {
		words >> current->diffuse[0] >> current->diffuse[1] >> current->diffuse[2];
	    } else if (current != nullptr && key == "map_Kd") {
		std::string rest;
		std::string last;
		std::string line;

		std::getline (words >> std::ws, line);

		while (!line.empty () && (line.back () == '\r' || line.back () == ' ')) {
		    line.pop_back ();
		}

		// without options the rest of the line is the file (a name may have spaces); options such as -s come
		// before it: the last word is the file then
		if (!line.empty () && line[0] != '-') {
		    current->texture = line;
		} else {
		    std::istringstream rewords (line);

		    while (rewords >> rest) {
			last = rest;
		    }

		    current->texture = last;
		}
	    }
	}
    }

    // the compiler multiplies by the reciprocal length (one ulp from a division now and then)
    void normalize3r (float* v) {
	const float length = std::sqrt (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

	if (length > 1e-12f) {
	    const float inverse = 1.0f / length;

	    v[0] *= inverse;
	    v[1] *= inverse;
	    v[2] *= inverse;
	}
    }

    // MSVC's std::sort (_Sort_unchecked: introsort with a median of three or a ninther, a three way partition and an
    // insertion sort for 32 elements or fewer), because Assimp's SpatialSort sorts positions with it and equal
    // distances come out in the order it leaves them in, which decides in what order the tangents of the corners at one
    // place are summed
    template <class T, class Less>
    void msvcInsertionSort (std::vector<T>& v, ptrdiff_t first, ptrdiff_t last, const Less& less) {
	for (ptrdiff_t next = first + 1; next < last; next++) {
	    T value = v[static_cast<size_t> (next)];
	    ptrdiff_t mid = next;

	    if (less (value, v[static_cast<size_t> (first)])) {
		for (ptrdiff_t i = next; i > first; i--) {
		    v[static_cast<size_t> (i)] = v[static_cast<size_t> (i - 1)];
		}

		v[static_cast<size_t> (first)] = value;
		continue;
	    }

	    for (ptrdiff_t prev = mid; less (value, v[static_cast<size_t> (--prev)]);) {
		v[static_cast<size_t> (mid)] = v[static_cast<size_t> (prev)];
		mid = prev;
	    }

	    v[static_cast<size_t> (mid)] = value;
	}
    }

    template <class T, class Less>
    void msvcMedian3 (std::vector<T>& v, ptrdiff_t first, ptrdiff_t mid, ptrdiff_t last, const Less& less) {
	if (less (v[static_cast<size_t> (mid)], v[static_cast<size_t> (first)])) {
	    std::swap (v[static_cast<size_t> (mid)], v[static_cast<size_t> (first)]);
	}

	if (less (v[static_cast<size_t> (last)], v[static_cast<size_t> (mid)])) {
	    std::swap (v[static_cast<size_t> (last)], v[static_cast<size_t> (mid)]);

	    if (less (v[static_cast<size_t> (mid)], v[static_cast<size_t> (first)])) {
		std::swap (v[static_cast<size_t> (mid)], v[static_cast<size_t> (first)]);
	    }
	}
    }

    template <class T, class Less>
    void msvcGuessMedian (std::vector<T>& v, ptrdiff_t first, ptrdiff_t last, const Less& less) {
	const ptrdiff_t count = last - first;
	const ptrdiff_t mid = first + (count >> 1);

	// _Guess_median_unchecked counts up to the last element, not past it
	if (count - 1 > 40) {
	    const ptrdiff_t step = count >> 3;
	    const ptrdiff_t twoStep = step << 1;

	    msvcMedian3 (v, first, first + step, first + twoStep, less);
	    msvcMedian3 (v, mid - step, mid, mid + step, less);
	    msvcMedian3 (v, last - 1 - twoStep, last - 1 - step, last - 1, less);
	    msvcMedian3 (v, first + step, mid, last - 1 - step, less);
	} else {
	    msvcMedian3 (v, first, mid, last - 1, less);
	}
    }

    struct MsvcPivotRun {
	ptrdiff_t first = 0;
	ptrdiff_t second = 0;
    };

    template <class T, class Less>
    MsvcPivotRun msvcPartition (std::vector<T>& v, ptrdiff_t first, ptrdiff_t last, const Less& less) {
	const auto at = [&v] (ptrdiff_t i) -> T& { return v[static_cast<size_t> (i)]; };

	ptrdiff_t pfirst = first + ((last - first) >> 1);
	ptrdiff_t plast = pfirst + 1;

	while (first < pfirst && !less (at (pfirst - 1), at (pfirst)) && !less (at (pfirst), at (pfirst - 1))) {
	    --pfirst;
	}

	while (plast < last && !less (at (plast), at (pfirst)) && !less (at (pfirst), at (plast))) {
	    ++plast;
	}

	ptrdiff_t gfirst = plast;
	ptrdiff_t glast = pfirst;

	for (;;) {
	    for (; gfirst < last; ++gfirst) {
		if (less (at (pfirst), at (gfirst))) {
		    continue;
		}

		if (less (at (gfirst), at (pfirst))) {
		    break;
		}

		if (plast != gfirst) {
		    std::swap (at (plast), at (gfirst));
		}

		++plast;
	    }

	    for (; first < glast; --glast) {
		if (less (at (glast - 1), at (pfirst))) {
		    continue;
		}

		if (less (at (pfirst), at (glast - 1))) {
		    break;
		}

		if (--pfirst != glast - 1) {
		    std::swap (at (pfirst), at (glast - 1));
		}
	    }

	    if (glast == first && gfirst == last) {
		return { pfirst, plast };
	    }

	    if (glast == first) {
		if (plast != gfirst) {
		    std::swap (at (pfirst), at (plast));
		}

		++plast;
		std::swap (at (pfirst), at (gfirst));
		++pfirst;
		++gfirst;
	    } else if (gfirst == last) {
		if (--glast != --pfirst) {
		    std::swap (at (glast), at (pfirst));
		}

		std::swap (at (pfirst), at (--plast));
	    } else {
		std::swap (at (gfirst), at (glast - 1));
		++gfirst;
		--glast;
	    }
	}
    }

    template <class T, class Less>
    void msvcSortRange (std::vector<T>& v, ptrdiff_t first, ptrdiff_t last, ptrdiff_t ideal, const Less& less) {
	for (;;) {
	    if (last - first <= 32) {
		msvcInsertionSort (v, first, last, less);

		return;
	    }

	    if (ideal <= 0) {
		std::make_heap (v.begin () + first, v.begin () + last, less);
		std::sort_heap (v.begin () + first, v.begin () + last, less);

		return;
	    }

	    msvcGuessMedian (v, first, last, less);

	    const MsvcPivotRun run = msvcPartition (v, first, last, less);

	    ideal = (ideal >> 1) + (ideal >> 2);

	    if (run.first - first < last - run.second) {
		msvcSortRange (v, first, run.first, ideal, less);
		first = run.second;
	    } else {
		msvcSortRange (v, run.second, last, ideal, less);
		last = run.first;
	    }
	}
    }

    template <class T, class Less> void msvcStdSort (std::vector<T>& v, const Less& less) {
	msvcSortRange (v, 0, static_cast<ptrdiff_t> (v.size ()), static_cast<ptrdiff_t> (v.size ()), less);
    }

    float dotOf (const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

    bool isSpecial (const std::array<float, 3>& v) {
	return !std::isfinite (v[0]) || !std::isfinite (v[1]) || !std::isfinite (v[2]);
    }

    void normalizeSafely (std::array<float, 3>& v) {
	const float length = std::sqrt (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

	if (length > 0.0f) {
	    const float inverse = 1.0f / length;

	    v = { v[0] * inverse, v[1] * inverse, v[2] * inverse };
	}
    }

    void cornerTangents (
	const ObjMesh& mesh, const std::vector<bool>& textured, std::vector<std::array<float, 3>>& tangents,
	std::vector<std::array<float, 3>>& bitangents
    ) {
	const auto at = [&mesh] (size_t vertex) { return &mesh.vertices[vertex * 12]; };

	for (size_t t = 0; t + 2 < mesh.indices.size (); t += 3) {
	    const uint32_t p0 = mesh.indices[t], p1 = mesh.indices[t + 1], p2 = mesh.indices[t + 2];

	    if (!textured[p0] || !textured[p1] || !textured[p2]) {
		continue;
	    }

	    const float* a = at (p0);
	    const float* b = at (p1);
	    const float* c = at (p2);
	    const float v[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
	    const float w[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
	    // the tangents come from the texture coordinates as the file has them: the compiler flips v after the
	    // importer made them (a v of 2.19e-8 is not the 1 the flipped one rounds to, and the tangent of a real
	    // model shows it)
	    float sx = b[10] - a[10], sy = mesh.rawV[p1] - mesh.rawV[p0];
	    float tx = c[10] - a[10], ty = mesh.rawV[p2] - mesh.rawV[p0];
	    const float correction = (tx * sy - ty * sx) < 0.0f ? -1.0f : 1.0f;

	    if (sx * ty == sy * tx) {
		sx = 0.0f;
		sy = 1.0f;
		tx = 1.0f;
		ty = 0.0f;
	    }

	    float tangent[3];
	    float bitangent[3];

	    for (size_t axis = 0; axis < 3; axis++) {
		tangent[axis] = (w[axis] * sy - v[axis] * ty) * correction;
		bitangent[axis] = (-w[axis] * sx + v[axis] * tx) * correction;
	    }

	    for (const uint32_t p : { p0, p1, p2 }) {
		const float* normal = at (p) + 3;
		const float tn = dotOf (tangent, normal);
		std::array<float, 3> local
		    = { tangent[0] - normal[0] * tn, tangent[1] - normal[1] * tn, tangent[2] - normal[2] * tn };

		const float bn = dotOf (bitangent, normal);
		const float bt = dotOf (bitangent, local.data ());
		std::array<float, 3> localBi
		    = { bitangent[0] - normal[0] * bn - local[0] * bt, bitangent[1] - normal[1] * bn - local[1] * bt,
			bitangent[2] - normal[2] * bn - local[2] * bt };

		normalizeSafely (local);
		normalizeSafely (localBi);

		const bool badTangent = isSpecial (local);
		const bool badBitangent = isSpecial (localBi);

		if (badTangent != badBitangent) {
		    if (badTangent) {
			local = { normal[1] * localBi[2] - normal[2] * localBi[1],
				  normal[2] * localBi[0] - normal[0] * localBi[2],
				  normal[0] * localBi[1] - normal[1] * localBi[0] };
			normalizeSafely (local);
		    } else {
			localBi = { local[1] * normal[2] - local[2] * normal[1],
				    local[2] * normal[0] - local[0] * normal[2],
				    local[0] * normal[1] - local[1] * normal[0] };
			normalizeSafely (localBi);
		    }
		}

		// the handedness is the one the flipped v has
		localBi = { -localBi[0], -localBi[1], -localBi[2] };

		tangents[p] = local;
		bitangents[p] = localBi;
	    }
	}
    }

    // Assimp 5.3.0 CalcTangentsProcess (resourcecompiler64 runs it with aiProcess_CalcTangentSpace on the verbose mesh,
    // a vertex for every corner): a tangent and bitangent for each corner of a face from the face's positions and
    // texture coordinates, projected into the plane of the corner's normal, then every corner is joined with the ones
    // at the same place (within 1e-4 of the mesh's diagonal) whose normal is the same (dot above 0.9999) and whose
    // tangent and bitangent lie within 45 degrees, and the sums are normalised. Vertices without texture coordinates
    // are left out
    void assimpTangents (
	const ObjMesh& mesh, const std::vector<bool>& textured, std::vector<std::array<float, 3>>& tangents,
	std::vector<std::array<float, 3>>& bitangents
    ) {
	const size_t count = mesh.vertices.size () / 12;
	const auto at = [&mesh] (size_t vertex) { return &mesh.vertices[vertex * 12]; };
	std::vector<bool> done (count, false);

	cornerTangents (mesh, textured, tangents, bitangents);

	float low[3] = { 1e30f, 1e30f, 1e30f };
	float high[3] = { -1e30f, -1e30f, -1e30f };
	float centroid[3] = { 0.0f, 0.0f, 0.0f };
	const float scale = 1.0f / static_cast<float> (count);

	for (size_t v = 0; v < count; v++) {
	    for (size_t axis = 0; axis < 3; axis++) {
		low[axis] = std::min (low[axis], at (v)[axis]);
		high[axis] = std::max (high[axis], at (v)[axis]);
		centroid[axis] += scale * at (v)[axis];
	    }
	}

	const float epsilon = std::sqrt (
				  (high[0] - low[0]) * (high[0] - low[0]) + (high[1] - low[1]) * (high[1] - low[1])
				  + (high[2] - low[2]) * (high[2] - low[2])
			      )
	    * 1e-4f;
	float plane[3] = { 0.8523f, 0.34321f, 0.5736f };
	const float planeLength = std::sqrt (plane[0] * plane[0] + plane[1] * plane[1] + plane[2] * plane[2]);

	for (float& value : plane) {
	    value = value / planeLength;
	}

	struct Entry {
	    float distance;
	    uint32_t index;
	};
	std::vector<Entry> sorted (count);

	for (size_t v = 0; v < count; v++) {
	    const float from[3] = { at (v)[0] - centroid[0], at (v)[1] - centroid[1], at (v)[2] - centroid[2] };

	    sorted[v] = { dotOf (from, plane), static_cast<uint32_t> (v) };
	}

	msvcStdSort (sorted, [] (const Entry& a, const Entry& b) { return a.distance < b.distance; });

	const float limit = std::cos (45.0f * 3.14159265358979323846f / 180.0f);
	const float angleEpsilon = 0.9999f;
	std::vector<uint32_t> found;
	std::vector<uint32_t> close;

	for (size_t a = 0; a < count; a++) {
	    if (done[a] || !textured[a]) {
		continue;
	    }

	    const float* origin = at (a);
	    const float from[3] = { origin[0] - centroid[0], origin[1] - centroid[1], origin[2] - centroid[2] };
	    const float distance = dotOf (from, plane);
	    const float minDistance = distance - epsilon;
	    const float maxDistance = distance + epsilon;

	    found.clear ();

	    const auto first
		= std::lower_bound (sorted.begin (), sorted.end (), minDistance, [] (const Entry& entry, float value) {
		      return entry.distance < value;
		  });

	    for (auto it = first; it != sorted.end () && it->distance < maxDistance; ++it) {
		const float* place = at (it->index);
		const float d[3] = { place[0] - origin[0], place[1] - origin[1], place[2] - origin[2] };

		if (dotOf (d, d) < epsilon * epsilon) {
		    found.push_back (it->index);
		}
	    }

	    close.assign (1, static_cast<uint32_t> (a));

	    // the position finder returns the vertex itself too, which has not been marked done yet: it counts twice
	    for (const uint32_t other : found) {
		if (done[other]) {
		    continue;
		}

		if (dotOf (at (other) + 3, origin + 3) < angleEpsilon) {
		    continue;
		}

		if (dotOf (tangents[other].data (), tangents[a].data ()) < limit
		    || dotOf (bitangents[other].data (), bitangents[a].data ()) < limit) {
		    continue;
		}

		close.push_back (other);
		done[other] = true;
	    }

	    std::array<float, 3> smoothTangent = { 0, 0, 0 };
	    std::array<float, 3> smoothBitangent = { 0, 0, 0 };

	    for (const uint32_t index : close) {
		for (size_t axis = 0; axis < 3; axis++) {
		    smoothTangent[axis] += tangents[index][axis];
		    smoothBitangent[axis] += bitangents[index][axis];
		}
	    }

	    normalize3r (smoothTangent.data ());
	    normalize3r (smoothBitangent.data ());

	    for (const uint32_t index : close) {
		tangents[index] = smoothTangent;
		bitangents[index] = smoothBitangent;
	    }
	}
    }

    class TipsifyWalk {
    public:
	static constexpr unsigned DEPTH = 12;

	TipsifyWalk (const std::vector<uint32_t>& indices, size_t vertexCount) :
	    m_indices (indices), m_vertexCount (vertexCount), m_live (vertexCount + 1, 0),
	    m_offset (vertexCount + 2, 0), m_stamps (vertexCount, 0), m_emitted (indices.size () / 3, false) {
	    buildAdjacency ();

	    m_original.assign (m_live.begin (), m_live.begin () + static_cast<std::ptrdiff_t> (vertexCount));

	    unsigned maxRef = 0;

	    for (size_t v = 0; v < vertexCount; v++) {
		maxRef = std::max (maxRef, m_live[v]);
	    }

	    m_candidates.resize (static_cast<size_t> (maxRef) * 3);
	}

	std::vector<uint32_t> run () {
	    int current = 0;

	    m_output.reserve (m_indices.size ());

	    while (current >= 0) {
		const size_t candidateCount = emitAround (current);

		m_live[static_cast<size_t> (current)] = 0;
		current = bestCandidate (candidateCount);

		if (current == -1) {
		    current = fromDeadEnds ();
		}

		if (current == -1) {
		    current = fromCursor ();
		}
	    }

	    return std::move (m_output);
	}

    private:
	const std::vector<uint32_t>& m_indices;
	size_t m_vertexCount;
	std::vector<unsigned> m_live;
	std::vector<unsigned> m_offset;
	std::vector<unsigned> m_adjacency;
	std::vector<unsigned> m_original;
	std::vector<unsigned> m_stamps;
	std::vector<unsigned> m_candidates;
	std::vector<unsigned> m_deadEnd;
	std::vector<uint32_t> m_output;
	std::vector<bool> m_emitted;
	int m_cursor = 1;
	unsigned m_stampCount = DEPTH + 1;

	void buildAdjacency () {
	    for (const uint32_t index : m_indices) {
		m_live[index]++;
	    }

	    unsigned sum = 0;

	    for (size_t v = 0; v < m_vertexCount + 1; v++) {
		m_offset[v] = sum;
		sum += m_live[v];
	    }

	    m_offset[m_vertexCount + 1] = sum;
	    m_adjacency.resize (sum);

	    std::vector<unsigned> fill (m_offset.begin (), m_offset.end ());

	    for (size_t f = 0; f < m_indices.size () / 3; f++) {
		for (size_t k = 0; k < 3; k++) {
		    m_adjacency[fill[m_indices[f * 3 + k]]++] = static_cast<unsigned> (f);
		}
	    }
	}

	size_t emitAround (int current) {
	    const unsigned count = m_original[static_cast<size_t> (current)];
	    const unsigned* list = &m_adjacency[m_offset[static_cast<size_t> (current)]];
	    size_t candidateCount = 0;

	    for (unsigned t = 0; t < count; t++) {
		const unsigned face = list[t];

		if (m_emitted[face]) {
		    continue;
		}

		for (size_t k = 0; k < 3; k++) {
		    const unsigned vertex = m_indices[static_cast<size_t> (face) * 3 + k];

		    if (current != static_cast<int> (vertex)) {
			m_deadEnd.push_back (vertex);
			m_candidates[candidateCount++] = vertex;
			m_live[vertex]--;
		    }

		    m_output.push_back (vertex);

		    if (m_stampCount - m_stamps[vertex] > DEPTH) {
			m_stamps[vertex] = m_stampCount++;
		    }
		}

		m_emitted[face] = true;
	    }

	    return candidateCount;
	}

	[[nodiscard]] int bestCandidate (size_t candidateCount) const {
	    int best = -1;
	    int bestPriority = -1;

	    for (size_t c = 0; c < candidateCount; c++) {
		const unsigned vertex = m_candidates[c];

		if (m_live[vertex] == 0) {
		    continue;
		}

		int priority = 0;
		const unsigned age = m_stampCount - m_stamps[vertex];

		if (age + 2 * m_live[vertex] <= DEPTH) {
		    priority = static_cast<int> (age);
		}

		if (priority > bestPriority) {
		    bestPriority = priority;
		    best = static_cast<int> (vertex);
		}
	    }

	    return best;
	}

	int fromDeadEnds () {
	    while (!m_deadEnd.empty ()) {
		const unsigned cached = m_deadEnd.back ();

		m_deadEnd.pop_back ();

		if (m_live[cached] > 0) {
		    return static_cast<int> (cached);
		}
	    }

	    return -1;
	}

	int fromCursor () {
	    while (m_cursor < static_cast<int> (m_vertexCount)) {
		++m_cursor;

		if (m_live[static_cast<size_t> (m_cursor)] > 0) {
		    return m_cursor;
		}
	    }

	    return -1;
	}
    };

    // Assimp 5.3.0 ImproveCacheLocalityProcess (aiProcess_ImproveCacheLocality, a 12 entry cache, no logger so no ACMR
    // early out): the faces are written out again in the order the Tipsify walk visits them, a face keeping its own
    // corner order; the vertices stay where they are
    void improveCacheLocality (std::vector<uint32_t>& indices, size_t vertexCount) {
	const size_t faces = indices.size () / 3;

	if (faces == 0 || vertexCount <= TipsifyWalk::DEPTH) {
	    return;
	}

	TipsifyWalk walk (indices, vertexCount);
	auto output = walk.run ();

	if (output.size () == indices.size ()) {
	    indices = std::move (output);
	}
    }

    // Assimp 5.3.0 JoinVerticesProcess: a vertex is the same as an earlier one at exactly the same position (the hash
    // looks at the position only) when the squared distance of its normal, tangent, bitangent and texture coordinates
    // is at most 1e-10
    std::vector<uint32_t> joinIdenticalVertices (ObjMesh& mesh, const std::vector<std::array<float, 3>>& bitangents) {
	const size_t count = mesh.vertices.size () / 12;
	constexpr float squareEpsilon = 1e-5f * 1e-5f;
	std::map<std::array<uint32_t, 3>, std::vector<uint32_t>> buckets;
	std::vector<uint32_t> remap (count);
	std::vector<float> merged;
	std::vector<std::array<float, 3>> keptBitangents;
	std::vector<float> keptRaw;
	std::vector<float> keptUv2;
	const auto square = [] (const float* a, const float* b, size_t size) {
	    float sum = 0.0f;

	    for (size_t i = 0; i < size; i++) {
		sum += (a[i] - b[i]) * (a[i] - b[i]);
	    }

	    return sum;
	};

	for (size_t v = 0; v < count; v++) {
	    const float* vertex = &mesh.vertices[v * 12];
	    std::array<uint32_t, 3> key {};

	    for (size_t axis = 0; axis < 3; axis++) {
		// -0 and 0 hash alike
		const float value = vertex[axis] == 0.0f ? 0.0f : vertex[axis];

		std::memcpy (&key[axis], &value, sizeof (float));
	    }

	    auto& bucket = buckets[key];
	    bool joined = false;

	    for (const uint32_t other : bucket) {
		const float* kept = &merged[static_cast<size_t> (other) * 12];

		if (square (vertex + 3, kept + 3, 3) > squareEpsilon || square (vertex + 6, kept + 6, 3) > squareEpsilon
		    || square (bitangents[v].data (), keptBitangents[other].data (), 3) > squareEpsilon) {
		    continue;
		}

		const float uv[2] = { vertex[10], mesh.rawV[v] };
		const float keptUv[2] = { kept[10], keptRaw[other] };

		if (square (uv, keptUv, 2) > squareEpsilon
		    || square (&mesh.uv2[v * 2], &keptUv2[static_cast<size_t> (other) * 2], 2) > squareEpsilon) {
		    continue;
		}

		remap[v] = other;
		joined = true;
		break;
	    }

	    if (joined) {
		continue;
	    }

	    remap[v] = static_cast<uint32_t> (merged.size () / 12);
	    bucket.push_back (remap[v]);
	    merged.insert (merged.end (), vertex, vertex + 12);
	    keptBitangents.push_back (bitangents[v]);
	    keptRaw.push_back (mesh.rawV[v]);
	    keptUv2.push_back (mesh.uv2[v * 2]);
	    keptUv2.push_back (mesh.uv2[v * 2 + 1]);
	}

	for (uint32_t& index : mesh.indices) {
	    index = remap[index];
	}

	mesh.vertices = std::move (merged);
	mesh.rawV = std::move (keptRaw);
	mesh.uv2 = std::move (keptUv2);

	return remap;
    }

    // Assimp 5.3.0 TriangulateProcess for one face (corner vertex ids in `ids`, positions in the mesh): a triangle
    // stays, a quad is fanned from its concave corner, a larger polygon is ear clipped on the plane of its Newell
    // normal. NGONEncoder: a triangle whose first index is the one the last face started with is rotated so it does not
    // read as part of it, which changes the corner order of the output
    struct NgonEncoder {
	uint32_t last = 0xFFFFFFFFu;

	void triangle (std::array<uint32_t, 3>& t) {
	    if (t[0] == last) {
		std::swap (t[0], t[2]);
		std::swap (t[1], t[2]);
	    }

	    last = t[0];
	}
    };

    double area2D (const float* a, const float* b, const float* c) {
	return 0.5
	    * (a[0] * (static_cast<double> (c[1]) - b[1]) + b[0] * (static_cast<double> (a[1]) - c[1])
	       + c[0] * (static_cast<double> (b[1]) - a[1]));
    }

    int onLeftSide (const float* p0, const float* p1, const float* p2) {
	const double area = area2D (p0, p2, p1);

	if (std::abs (area) < 1e-6) {
	    return 0;
	}

	return area > 0 ? 1 : -1;
    }

    bool inTriangle (const float* p0, const float* p1, const float* p2, const float* point) {
	return onLeftSide (p0, p1, point) >= 0 && onLeftSide (p1, p2, point) >= 0 && onLeftSide (p2, p0, point) >= 0;
    }

    using TriangleList = std::vector<std::array<uint32_t, 3>>;

    // a quad is fanned from its concave corner (the first one whose angles at the diagonal add up to more than pi)
    TriangleList
    triangulateQuad (const std::vector<uint32_t>& ids, const std::vector<float>& vertices, NgonEncoder& encoder) {
	const auto position = [&vertices] (uint32_t id) { return &vertices[static_cast<size_t> (id) * 12]; };
	size_t start = 0;

	for (size_t i = 0; i < 4; i++) {
	    const float* origin = position (ids[i]);
	    float left[3];
	    float diag[3];
	    float right[3];

	    for (size_t axis = 0; axis < 3; axis++) {
		left[axis] = position (ids[(i + 3) % 4])[axis] - origin[axis];
		diag[axis] = position (ids[(i + 2) % 4])[axis] - origin[axis];
		right[axis] = position (ids[(i + 1) % 4])[axis] - origin[axis];
	    }

	    normalize3r (left);
	    normalize3r (diag);
	    normalize3r (right);

	    const float angle = std::acos (left[0] * diag[0] + left[1] * diag[1] + left[2] * diag[2])
		+ std::acos (right[0] * diag[0] + right[1] * diag[1] + right[2] * diag[2]);

	    if (angle > glm::pi<float> ()) {
		start = i;
		break;
	    }
	}

	std::array<uint32_t, 3> first = { ids[start], ids[(start + 1) % 4], ids[(start + 2) % 4] };
	std::array<uint32_t, 3> second = { ids[start], ids[(start + 2) % 4], ids[(start + 3) % 4] };

	if (first[0] == encoder.last) {
	    std::swap (first[0], first[2]);
	    std::swap (first[1], first[2]);
	    std::swap (second[1], second[2]);
	    std::swap (second[0], second[2]);
	}

	encoder.last = first[0];

	return { first, second };
    }

    std::array<unsigned, 2> newellAxes (const std::vector<std::array<float, 3>>& points, int max) {
	float sumXY = 0.0f;
	float sumYZ = 0.0f;
	float sumZX = 0.0f;

	for (int i = 0; i < max; i++) {
	    sumXY += points[static_cast<size_t> (i) + 1][0]
		* (points[static_cast<size_t> (i) + 2][1] - points[static_cast<size_t> (i)][1]);
	    sumYZ += points[static_cast<size_t> (i) + 1][1]
		* (points[static_cast<size_t> (i) + 2][2] - points[static_cast<size_t> (i)][2]);
	    sumZX += points[static_cast<size_t> (i) + 1][2]
		* (points[static_cast<size_t> (i) + 2][0] - points[static_cast<size_t> (i)][0]);
	}

	const float n[3] = { sumYZ, sumZX, sumXY };
	const float ax = std::abs (n[0]);
	const float ay = std::abs (n[1]);
	const float az = std::abs (n[2]);
	unsigned ac = 0;
	unsigned bc = 1;
	float inverse = n[2];

	if (ax > ay) {
	    if (ax > az) {
		ac = 1;
		bc = 2;
		inverse = n[0];
	    }
	} else if (ay > az) {
	    ac = 2;
	    bc = 0;
	    inverse = n[1];
	}

	if (inverse < 0.0f) {
	    std::swap (ac, bc);
	}

	return { ac, bc };
    }

    bool isEar (const std::vector<std::array<float, 2>>& flat, const float* p0, const float* p1, const float* p2) {
	if (onLeftSide (p0, p2, p1) == 1) { //-V764
	    return false;
	}

	float left[2] = { p0[0] - p1[0], p0[1] - p1[1] };
	float right[2] = { p2[0] - p1[0], p2[1] - p1[1] };
	const float leftLength = std::sqrt (left[0] * left[0] + left[1] * left[1]);
	const float rightLength = std::sqrt (right[0] * right[0] + right[1] * right[1]);

	left[0] = left[0] * (1.0f / leftLength);
	left[1] = left[1] * (1.0f / leftLength);
	right[0] = right[0] * (1.0f / rightLength);
	right[1] = right[1] * (1.0f / rightLength);

	const float mul = left[0] * right[0] + left[1] * right[1];

	if (std::abs (mul - 1.0f) < 1e-6f || std::abs (mul + 1.0f) < 1e-6f) {
	    return false;
	}

	for (const auto& point : flat) {
	    const float* other = point.data ();
	    const auto same = [other] (const float* q) { return other[0] == q[0] && other[1] == q[1]; };

	    if (!same (p1) && !same (p2) && !same (p0) && inTriangle (p0, p1, p2, other)) {
		return false;
	    }
	}

	return true;
    }

    TriangleList clipEars (const std::vector<std::array<float, 2>>& flat) {
	const int max = static_cast<int> (flat.size ());
	std::vector<char> done (flat.size (), 0);
	TriangleList local;
	int num = max;
	int ear = 0;
	int prev = num - 1;
	int next = 0;

	while (num > 3) {
	    int numFound = 0;

	    for (ear = next;; prev = ear, ear = next) {
		for (next = ear + 1; done[static_cast<size_t> (next >= max ? next = 0 : next)]; ++next) { }

		if (next < ear && ++numFound == 2) {
		    break;
		}

		if (isEar (
			flat, flat[static_cast<size_t> (prev)].data (), flat[static_cast<size_t> (ear)].data (),
			flat[static_cast<size_t> (next)].data ()
		    )) {
		    break;
		}
	    }

	    if (numFound == 2) {
		num = 0;
		break;
	    }

	    local.push_back (
		{ static_cast<uint32_t> (prev), static_cast<uint32_t> (ear), static_cast<uint32_t> (next) }
	    );
	    done[static_cast<size_t> (ear)] = 1;
	    --num;
	}

	if (num > 0) {
	    int tmp = 0;
	    std::array<uint32_t, 3> last {};

	    for (; done[static_cast<size_t> (tmp)]; ++tmp) { }

	    last[0] = static_cast<uint32_t> (tmp);

	    for (++tmp; done[static_cast<size_t> (tmp)]; ++tmp) { }

	    last[1] = static_cast<uint32_t> (tmp);

	    for (++tmp; done[static_cast<size_t> (tmp)]; ++tmp) { }

	    last[2] = static_cast<uint32_t> (tmp);
	    local.push_back (last);
	}

	return local;
    }

    TriangleList
    triangulateFace (const std::vector<uint32_t>& ids, const std::vector<float>& vertices, NgonEncoder& encoder) {
	if (ids.size () == 3) {
	    std::array<uint32_t, 3> t = { ids[0], ids[1], ids[2] };

	    encoder.triangle (t);

	    return { t };
	}

	if (ids.size () == 4) {
	    return triangulateQuad (ids, vertices, encoder);
	}

	const auto position = [&vertices] (uint32_t id) { return &vertices[static_cast<size_t> (id) * 12]; };
	const int max = static_cast<int> (ids.size ());
	std::vector<std::array<float, 3>> points (ids.size () + 2);

	for (int i = 0; i < max; i++) {
	    const float* p = position (ids[static_cast<size_t> (i)]);

	    points[static_cast<size_t> (i)] = { p[0], p[1], p[2] };
	}

	points[static_cast<size_t> (max)] = points[0];
	points[static_cast<size_t> (max) + 1] = points[1];

	const auto [ac, bc] = newellAxes (points, max);
	std::vector<std::array<float, 2>> flat (ids.size ());

	for (int i = 0; i < max; i++) {
	    flat[static_cast<size_t> (i)]
		= { position (ids[static_cast<size_t> (i)])[ac], position (ids[static_cast<size_t> (i)])[bc] };
	}

	TriangleList out;

	for (auto t : clipEars (flat)) {
	    t = { ids[t[0]], ids[t[1]], ids[t[2]] };
	    encoder.triangle (t);
	    out.push_back (t);
	}

	return out;
    }

    // the normals of the vertices that have none (Assimp's GenSmoothNormals on the triangulated mesh): the face normals
    // weighted by the angle each triangle has at the corner, summed by the place of the vertex
    void smoothNormalsOf (ObjMesh& mesh, const std::vector<bool>& flat) {
	const size_t count = mesh.vertices.size () / 12;
	// by where the vertex is (not by its index: an exporter writes every face's corners of its own, the smoothing
	// still joins them)
	std::map<std::array<float, 3>, std::array<float, 3>> summed;

	for (size_t t = 0; t + 2 < mesh.indices.size (); t += 3) {
	    const uint32_t corners[3] = { mesh.indices[t], mesh.indices[t + 1], mesh.indices[t + 2] };
	    const float* pa = &mesh.vertices[corners[0] * 12];
	    const float* pb = &mesh.vertices[corners[1] * 12];
	    const float* pc = &mesh.vertices[corners[2] * 12];
	    const float e1[3] = { pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2] };
	    const float e2[3] = { pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2] };
	    float face[3]
		= { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };

	    normalize3r (face);

	    for (size_t corner = 0; corner < 3; corner++) {
		const float* from = &mesh.vertices[corners[corner] * 12];
		const float* left = &mesh.vertices[corners[(corner + 1) % 3] * 12];
		const float* right = &mesh.vertices[corners[(corner + 2) % 3] * 12];
		float a[3] = { left[0] - from[0], left[1] - from[1], left[2] - from[2] };
		float b[3] = { right[0] - from[0], right[1] - from[1], right[2] - from[2] };

		normalize3r (a);
		normalize3r (b);

		const float angle = std::acos (std::clamp (a[0] * b[0] + a[1] * b[1] + a[2] * b[2], -1.0f, 1.0f));
		const float* place = &mesh.vertices[corners[corner] * 12];
		auto& sum = summed[{ place[0], place[1], place[2] }];

		for (size_t axis = 0; axis < 3; axis++) {
		    sum[axis] += face[axis] * angle;
		}
	    }
	}

	for (size_t v = 0; v < count; v++) {
	    float* vertex = &mesh.vertices[v * 12];

	    if (flat[v]) {
		const auto& sum = summed[{ vertex[0], vertex[1], vertex[2] }];

		vertex[3] = sum[0];
		vertex[4] = sum[1];
		vertex[5] = sum[2];
		// a summed normal is divided, one from the file multiplied by the reciprocal below (the real compiler's
		// rounding)
		normalize3 (vertex + 3);
	    }
	}
    }

    void finishMesh (
	ObjMesh& mesh, const std::vector<bool>& flat, const std::vector<bool>& textured,
	std::vector<uint32_t>* remapOut, std::vector<std::array<float, 3>>* bitangentsOut, bool normalizeOutput = true
    ) {
	const size_t count = mesh.vertices.size () / 12;

	smoothNormalsOf (mesh, flat);

	std::vector<std::array<float, 3>> tangents (count, { 0, 0, 0 });
	std::vector<std::array<float, 3>> bitangents (count, { 0, 0, 0 });

	if (mesh.givenTangents.size () == count && mesh.givenBitangents.size () == count) {
	    tangents = mesh.givenTangents;
	    bitangents = mesh.givenBitangents;

	    // the handedness is the one the flipped v has, as for the calculated ones
	    for (auto& bitangent : bitangents) {
		bitangent = { -bitangent[0], -bitangent[1], -bitangent[2] };
	    }
	} else {
	    assimpTangents (mesh, textured, tangents, bitangents);
	}

	for (size_t v = 0; v < count; v++) {
	    float* vertex = &mesh.vertices[v * 12];
	    float handedness = 1.0f;

	    if (!textured[v]) {
		tangents[v] = { 1.0f, 0.0f, 0.0f };
	    } else if (tangents[v][0] == 0.0f && tangents[v][1] == 0.0f && tangents[v][2] == 0.0f) {
		tangents[v] = { 1.0f, 0.0f, 0.0f };
		handedness = -1.0f;
	    } else {
		const float cross[3] = { vertex[4] * tangents[v][2] - vertex[5] * tangents[v][1],
					 vertex[5] * tangents[v][0] - vertex[3] * tangents[v][2],
					 vertex[3] * tangents[v][1] - vertex[4] * tangents[v][0] };

		if (!(cross[0] * bitangents[v][0] + cross[1] * bitangents[v][1] + cross[2] * bitangents[v][2] > 0.0f)) {
		    handedness = -1.0f;
		}
	    }

	    if (normalizeOutput) {
		normalize3r (vertex + 3);
		// the model writer normalises the tangent again (Assimp's is one unit long to a rounding), the same way
		// as the normal
		normalize3r (tangents[v].data ());
	    }

	    vertex[6] = tangents[v][0];
	    vertex[7] = tangents[v][1];
	    vertex[8] = tangents[v][2];
	    vertex[9] = handedness;
	}

	std::vector<uint32_t> remap = joinIdenticalVertices (mesh, bitangents);

	if (remapOut != nullptr) {
	    *remapOut = remap;
	}

	if (bitangentsOut != nullptr) {
	    bitangentsOut->assign (mesh.vertices.size () / 12, { 0.0f, 0.0f, 0.0f });
	    std::vector<bool> seen (bitangentsOut->size (), false);

	    for (size_t v = 0; v < remap.size (); v++) {
		if (!seen[remap[v]]) {
		    seen[remap[v]] = true;
		    (*bitangentsOut)[remap[v]] = bitangents[v];
		}
	    }
	}

	if (!mesh.polygons) {
	    improveCacheLocality (mesh.indices, mesh.vertices.size () / 12);
	}
    }

    // what resourcecompiler64 -mdl does after reading the faces (see ObjMode::Compiler)
    // the corners of the box of all vertices
    struct Box {
	float low[3] = { 1e30f, 1e30f, 1e30f };
	float high[3] = { -1e30f, -1e30f, -1e30f };
    };

    Box boxOf (const ObjModel& model) {
	Box box;

	for (const ObjMesh& mesh : model.meshes) {
	    for (size_t v = 0; v < mesh.vertices.size (); v += 12) {
		for (size_t axis = 0; axis < 3; axis++) {
		    box.low[axis] = std::min (box.low[axis], mesh.vertices[v + axis]);
		    box.high[axis] = std::max (box.high[axis], mesh.vertices[v + axis]);
		}
	    }
	}

	return box;
    }

    void finishAsCompiler (
	ObjModel& model, const std::map<std::string, std::vector<bool>>& hasNormal,
	const std::map<std::string, std::vector<bool>>& hasTexture
    ) {
	const Box box = boxOf (model);

	model.bounds = { box.low[0], box.low[1], box.low[2], box.high[0], box.high[1], box.high[2] };

	for (ObjMesh& mesh : model.meshes) {
	    const std::string& key = mesh.group.empty () ? mesh.material : mesh.group;

	    finishMesh (mesh, hasNormal.at (key), hasTexture.at (key), nullptr, nullptr);
	}
    }
}

std::vector<std::string> objMaterialLibraries (const std::string& obj) {
    std::vector<std::string> names;
    std::istringstream lines (obj);
    std::string line;

    while (std::getline (lines, line)) {
	std::istringstream words (line);
	std::string key;

	words >> key;

	if (key == "mtllib") {
	    std::string name;

	    std::getline (words >> std::ws, name);

	    while (!name.empty () && (name.back () == '\r' || name.back () == ' ')) {
		name.pop_back ();
	    }

	    if (!name.empty ()) {
		names.push_back (name);
	    }
	}
    }

    return names;
}

namespace {
    void trimLineEnd (std::string& text) {
	while (!text.empty () && (text.back () == '\r' || text.back () == ' ')) {
	    text.pop_back ();
	}
    }

    void accumulateFaces (
	const ObjMesh& mesh, const std::vector<bool>& flat, std::vector<float>& accumulated,
	std::vector<float>& tangents
    ) {
	for (size_t t = 0; t + 2 < mesh.indices.size (); t += 3) {
	    const uint32_t a = mesh.indices[t];
	    const uint32_t b = mesh.indices[t + 1];
	    const uint32_t c = mesh.indices[t + 2];
	    const float* pa = &mesh.vertices[a * 12];
	    const float* pb = &mesh.vertices[b * 12];
	    const float* pc = &mesh.vertices[c * 12];
	    const float e1[3] = { pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2] };
	    const float e2[3] = { pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2] };
	    float face[3]
		= { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
	    const float du1 = pb[10] - pa[10];
	    const float dv1 = pb[11] - pa[11];
	    const float du2 = pc[10] - pa[10];
	    const float dv2 = pc[11] - pa[11];
	    const float det = du1 * dv2 - du2 * dv1;

	    for (const uint32_t vertex : { a, b, c }) {
		if (vertex < flat.size () && flat[vertex]) {
		    for (int axis = 0; axis < 3; axis++) {
			accumulated[vertex * 3 + static_cast<size_t> (axis)] += face[axis];
		    }
		}

		if (std::abs (det) > 1e-12f) {
		    for (int axis = 0; axis < 3; axis++) {
			tangents[vertex * 3 + static_cast<size_t> (axis)] += (e1[axis] * dv2 - e2[axis] * dv1) / det;
		    }
		}
	    }
	}
    }

    void writeVertexFrames (
	ObjMesh& mesh, const std::vector<bool>& flat, const std::vector<float>& accumulated,
	const std::vector<float>& tangents
    ) {
	for (size_t v = 0; v < mesh.vertices.size () / 12; v++) {
	    float* vertex = &mesh.vertices[v * 12];

	    if (v < flat.size () && flat[v]) {
		vertex[3] = accumulated[v * 3];
		vertex[4] = accumulated[v * 3 + 1];
		vertex[5] = accumulated[v * 3 + 2];
	    }

	    normalize3 (vertex + 3);

	    float tangent[3] = { tangents[v * 3], tangents[v * 3 + 1], tangents[v * 3 + 2] };
	    const float along = tangent[0] * vertex[3] + tangent[1] * vertex[4] + tangent[2] * vertex[5];

	    for (int axis = 0; axis < 3; axis++) {
		tangent[axis] -= vertex[3 + axis] * along;
	    }

	    if (tangent[0] * tangent[0] + tangent[1] * tangent[1] + tangent[2] * tangent[2] < 1e-12f) {
		tangent[0] = vertex[4];
		tangent[1] = -vertex[3];
		tangent[2] = 0.0f;

		if (tangent[0] * tangent[0] + tangent[1] * tangent[1] < 1e-12f) {
		    tangent[0] = 1.0f;
		    tangent[1] = 0.0f;
		}
	    }

	    normalize3 (tangent);
	    vertex[6] = tangent[0];
	    vertex[7] = tangent[1];
	    vertex[8] = tangent[2];
	    vertex[9] = -1.0f;
	}
    }

    // one unit: centred on its bounding box, the largest side 1
    void fitToUnit (ObjModel& model, const std::map<std::string, std::vector<bool>>& hasNormal) {
	const Box box = boxOf (model);
	const float size
	    = std::max ({ box.high[0] - box.low[0], box.high[1] - box.low[1], box.high[2] - box.low[2], 1e-12f });

	model.originalSize = size;

	for (ObjMesh& mesh : model.meshes) {
	    const auto given = hasNormal.find (mesh.material);
	    const std::vector<bool> none;
	    const auto& flat = given != hasNormal.end () ? given->second : none;
	    std::vector<float> accumulated (mesh.vertices.size () / 12 * 3, 0.0f);
	    std::vector<float> tangents (mesh.vertices.size () / 12 * 3, 0.0f);

	    for (size_t v = 0; v < mesh.vertices.size (); v += 12) {
		for (int axis = 0; axis < 3; axis++) {
		    mesh.vertices[v + static_cast<size_t> (axis)]
			= (mesh.vertices[v + static_cast<size_t> (axis)] - (box.low[axis] + box.high[axis]) / 2.0f)
			/ size;
		}
	    }

	    accumulateFaces (mesh, flat, accumulated, tangents);
	    writeVertexFrames (mesh, flat, accumulated, tangents);
	}
    }

    class ObjParser {
    public:
	explicit ObjParser (ObjMode mode) : mode (mode) { }

	ObjModel parse (const std::string& obj, const std::string& mtl) {
	    std::istringstream lines (obj);
	    std::string line;

	    parseMaterials (mtl, model.materials);

	    while (std::getline (lines, line)) {
		readLine (line);
	    }

	    if (model.meshes.empty ()) {
		throw std::runtime_error ("the file has no triangles");
	    }

	    if (mode == ObjMode::Compiler) {
		if (!groupOrder.empty ()) {
		    orderMeshesByGroup ();
		}

		finishAsCompiler (model, hasNormal, hasTexture);
	    } else {
		fitToUnit (model, hasNormal);
	    }

	    return std::move (model);
	}

    private:
	ObjMode mode;
	std::vector<std::array<float, 3>> positions;
	std::vector<std::array<float, 2>> textures;
	std::vector<std::array<float, 2>> textures2;
	std::vector<std::array<float, 3>> normals;
	std::vector<std::array<float, 3>> tangentList;
	std::vector<std::array<float, 3>> bitangentList;
	ObjModel model;
	std::map<std::string, size_t> meshOf;
	std::map<std::string, std::map<Corner, uint32_t>> made;
	std::map<std::string, NgonEncoder> encoders;
	std::map<std::string, std::vector<bool>> hasNormal;
	std::map<std::string, std::vector<bool>> hasTexture;
	std::string material;
	// `lwegroup <material id> <vertex format>` (written by fbxToObj before a usemtl): the compiler's scene pass
	// (PreTransformVertices) makes a mesh for every material and vertex format, materials in the order the file
	// first uses them and formats ascending, and the compiler then joins the meshes of one label and format (the
	// first one's place stays)
	std::string groupTag;
	std::map<std::string, size_t> groupOrder;
	std::vector<std::pair<size_t, uint64_t>> meshOrder;
	std::pair<size_t, uint64_t> currentGroup { 0, 0 };

	void readLine (const std::string& line) {
	    std::istringstream words (line);
	    std::string key;

	    words >> key;

	    if (key == "v") {
		readValues<3> (words, positions);
	    } else if (key == "vt") {
		readValues<2> (words, textures);
	    } else if (key == "vt2") {
		readValues<2> (words, textures2);
	    } else if (key == "vn") {
		readValues<3> (words, normals);
	    } else if (key == "vtan") {
		readValues<3> (words, tangentList);
	    } else if (key == "vbit") {
		readValues<3> (words, bitangentList);
	    } else if (key == "lwegroup") {
		readGroup (words);
	    } else if (key == "usemtl") {
		readMaterial (words);
	    } else if (key == "f") {
		readFace (words);
	    }
	}

	template <size_t N>
	static void readValues (std::istringstream& words, std::vector<std::array<float, N>>& list) {
	    std::array<float, N> value {};

	    for (float& number : value) {
		words >> number;
	    }

	    list.push_back (value);
	}

	void readGroup (std::istringstream& words) {
	    std::string id;

	    std::getline (words >> std::ws, id);

	    const auto split = id.find_last_of (' ');
	    const uint64_t format = std::stoull (id.substr (split + 1));

	    id.resize (split);
	    groupOrder.emplace (id, groupOrder.size ());
	    groupTag = std::to_string (format);
	    currentGroup = { groupOrder[id], format };
	}

	void readMaterial (std::istringstream& words) {
	    std::getline (words >> std::ws, material);
	    trimLineEnd (material);

	    if (mode != ObjMode::Compiler) {
		return;
	    }

	    const auto known = model.materials.find (material);

	    if (known != model.materials.end () && !known->second.texture.empty ()) {
		const std::string stem = fileStem (known->second.texture);

		model.textureOfMaterial[stem] = known->second.texture;
		material = stem;
	    } else if (!material.empty ()) {
		// the compiler names a material without a picture by its name's stem too: "Material.001" is "Material"
		material = fileStem (material);
	    }
	}

	void readFace (std::istringstream& words) {
	    std::vector<Corner> face;
	    std::string token;

	    while (words >> token) {
		face.push_back (corner (
		    token, positions.size (), textures.size (), normals.size (), textures2.size (), tangentList.size ()
		));
	    }

	    if (face.size () < 3) {
		return;
	    }

	    const std::string groupKey = groupTag.empty () ? material : material + "\x02" + groupTag;

	    if (!meshOf.count (groupKey)) {
		meshOf[groupKey] = model.meshes.size ();
		model.meshes.push_back ({ material, {}, {} });

		if (!groupTag.empty ()) {
		    model.meshes.back ().group = groupKey;
		}

		meshOrder.push_back (currentGroup);
	    }

	    ObjMesh& mesh = model.meshes[meshOf[groupKey]];
	    std::vector<uint32_t> ids;

	    ids.reserve (face.size ());
	    for (const Corner& c : face) {
		ids.push_back (cornerVertex (mesh, groupKey, c));
	    }

	    addTriangles (mesh, groupKey, ids);
	}

	// the vertex of a corner; the compiler's mode makes a vertex of every corner (the triangulation only writes new
	// faces over them, a quad's two triangles share two vertices) and merges the identical ones at the end
	uint32_t cornerVertex (ObjMesh& mesh, const std::string& groupKey, const Corner& c) {
	    auto& dedupe = made[groupKey];
	    const auto found = dedupe.find (c);

	    if (mode != ObjMode::Compiler && found != dedupe.end ()) {
		return found->second;
	    }

	    const auto id = static_cast<uint32_t> (mesh.vertices.size () / 12);
	    float vertex[12] = { 0 };

	    std::copy (
		positions[static_cast<size_t> (c.position)].begin (),
		positions[static_cast<size_t> (c.position)].end (), vertex
	    );

	    if (c.normal >= 0) {
		std::copy (
		    normals[static_cast<size_t> (c.normal)].begin (), normals[static_cast<size_t> (c.normal)].end (),
		    vertex + 3
		);
	    }

	    vertex[10] = c.texture >= 0 ? textures[static_cast<size_t> (c.texture)][0] : 0.0f;
	    vertex[11] = c.texture >= 0 ? 1.0f - textures[static_cast<size_t> (c.texture)][1]
					: (mode == ObjMode::Compiler ? 1.0f : 0.0f);

	    if (c.tangent >= 0 && c.bitangent >= 0) {
		mesh.givenTangents.push_back (tangentList[static_cast<size_t> (c.tangent)]);
		mesh.givenBitangents.push_back (bitangentList[static_cast<size_t> (c.bitangent)]);
	    }

	    hasTexture[groupKey].push_back (c.texture >= 0);
	    mesh.rawV.push_back (c.texture >= 0 ? textures[static_cast<size_t> (c.texture)][1] : 0.0f);
	    mesh.uv2.push_back (c.texture2 >= 0 ? textures2[static_cast<size_t> (c.texture2)][0] : 0.0f);
	    mesh.uv2.push_back (c.texture2 >= 0 ? textures2[static_cast<size_t> (c.texture2)][1] : 0.0f);
	    mesh.vertices.insert (mesh.vertices.end (), vertex, vertex + 12);
	    hasNormal[groupKey].push_back (c.normal < 0);
	    dedupe[c] = id;

	    return id;
	}

	// the compiler's mode triangulates the face the way its encoder does, the library mode fans it
	void addTriangles (ObjMesh& mesh, const std::string& groupKey, const std::vector<uint32_t>& ids) {
	    if (mode == ObjMode::Compiler) {
		if (ids.size () > 3) {
		    mesh.polygons = true;
		}

		for (const auto& triangle : triangulateFace (ids, mesh.vertices, encoders[groupKey])) {
		    mesh.indices.insert (mesh.indices.end (), triangle.begin (), triangle.end ());
		}

		return;
	    }

	    for (size_t i = 1; i + 1 < ids.size (); i++) {
		mesh.indices.insert (mesh.indices.end (), { ids[0], ids[i], ids[i + 1] });
	    }
	}

	void orderMeshesByGroup () {
	    std::vector<size_t> sorted (model.meshes.size ());

	    for (size_t i = 0; i < sorted.size (); i++) {
		sorted[i] = i;
	    }

	    std::stable_sort (sorted.begin (), sorted.end (), [this] (size_t a, size_t b) {
		return meshOrder[a] < meshOrder[b];
	    });

	    std::vector<ObjMesh> ordered;

	    ordered.reserve (sorted.size ());
	    for (const size_t i : sorted) {
		ordered.push_back (std::move (model.meshes[i]));
	    }

	    model.meshes = std::move (ordered);
	}
    };
}

ObjModel parseObj (const std::string& obj, const std::string& mtl, ObjMode mode) {
    return ObjParser (mode).parse (obj, mtl);
}

namespace {
    // 32 bit indices for a mesh of more than 65535 vertices, else 16 bit
    void appendIndices (std::vector<uint8_t>& out, const std::vector<uint32_t>& indices, const bool wide) {
	for (const uint32_t index : indices) {
	    if (wide) {
		put32 (out, index);
	    } else {
		put16 (out, static_cast<uint16_t> (index));
	    }
	}
    }
}

namespace {
    // the file head every static model has (magic, the 0xf and 1 words, the mesh count), the meshes through
    // `writeMesh (out, mesh, wide)` and the closing zero
    template <typename WriteMesh>
    std::vector<uint8_t> compileStaticMeshes (const ObjModel& model, const char* magic, WriteMesh&& writeMesh) {
	if (model.meshes.empty ()) {
	    throw std::runtime_error ("the model has no meshes");
	}

	std::vector<uint8_t> out;

	putText (out, magic);
	put32 (out, 0xf);
	put32 (out, 1);
	put32 (out, static_cast<uint32_t> (model.meshes.size ()));

	for (const ObjMesh& mesh : model.meshes) {
	    writeMesh (out, mesh, mesh.vertices.size () / 12 > 65535);
	}

	out.push_back (0);

	return out;
    }
}

std::vector<uint8_t>
compileStaticModel (const ObjModel& model, const std::function<std::string (const std::string&)>& materialPath) {
    return compileStaticMeshes (
	model, "MDLV0014", [&materialPath] (std::vector<uint8_t>& out, const ObjMesh& mesh, bool wide) {
	    putText (out, materialPath (mesh.material));
	    put32 (out, wide ? 1u : 0u);
	    put32 (out, static_cast<uint32_t> (mesh.vertices.size () * sizeof (float)));

	    for (const float value : mesh.vertices) {
		putFloat (out, value);
	    }

	    put32 (out, static_cast<uint32_t> (mesh.indices.size () * (wide ? 4 : 2)));

	    appendIndices (out, mesh.indices, wide);
	}
    );
}

std::vector<uint8_t>
compileStaticModel23 (const ObjModel& model, const std::function<std::string (const std::string&)>& materialPath) {
    return compileStaticMeshes (
	model, "MDLV0023", [&materialPath] (std::vector<uint8_t>& out, const ObjMesh& mesh, bool wide) {
	    // the original writes no negative zero (not one value in 44 meshes of its own files has one)
	    const auto putCoordinate = [&out] (const float value) { putFloat (out, value == 0.0f ? 0.0f : value); };

	    putText (out, materialPath (mesh.material));
	    put32 (out, 0);

	    // the box of the mesh's own vertices (a real model with several materials shows it; the cube cases of the
	    // old tests had a box that every material spanned)
	    float low[3] = { std::numeric_limits<float>::max (), std::numeric_limits<float>::max (),
			     std::numeric_limits<float>::max () };
	    float high[3] = { std::numeric_limits<float>::lowest (), std::numeric_limits<float>::lowest (),
			      std::numeric_limits<float>::lowest () };

	    for (size_t v = 0; v + 11 < mesh.vertices.size (); v += 12) {
		for (size_t axis = 0; axis < 3; axis++) {
		    low[axis] = std::min (low[axis], mesh.vertices[v + axis]);
		    high[axis] = std::max (high[axis], mesh.vertices[v + axis]);
		}
	    }

	    for (const float value : { low[0], low[1], low[2], high[0], high[1], high[2] }) {
		putCoordinate (value);
	    }

	    put32 (out, 0xf);
	    put32 (out, static_cast<uint32_t> (mesh.vertices.size () * sizeof (float)));

	    for (const float value : mesh.vertices) {
		putCoordinate (value);
	    }

	    put32 (out, static_cast<uint32_t> (mesh.indices.size () * (wide ? 4 : 2)));

	    appendIndices (out, mesh.indices, wide);

	    out.insert (out.end (), 6, 0);
	}
    );
}

namespace Parts {
    std::vector<std::array<uint32_t, 3>>
    triangulate (const std::vector<uint32_t>& ids, const std::vector<float>& vertices, uint32_t& last) {
	NgonEncoder encoder;

	encoder.last = last;

	auto out = triangulateFace (ids, vertices, encoder);

	last = encoder.last;

	return out;
    }

    void finish (
	ObjMesh& mesh, const std::vector<bool>& flat, const std::vector<bool>& textured, std::vector<uint32_t>* remap,
	std::vector<std::array<float, 3>>* bitangents, bool normalizeOutput
    ) {
	finishMesh (mesh, flat, textured, remap, bitangents, normalizeOutput);
    }

    void normalizeReciprocal (float* v) { normalize3r (v); }
}
}
