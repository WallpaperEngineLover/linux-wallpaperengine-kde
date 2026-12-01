#include "AutoWeights.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace WallpaperEngine::Editor {
namespace {
    constexpr double TAU = 6.2831855;

    struct Vec {
	double x = 0, y = 0;
    };

    Vec operator- (Vec a, Vec b) { return { a.x - b.x, a.y - b.y }; }

    double length (Vec a) { return std::sqrt (a.x * a.x + a.y * a.y); }

    double dot (Vec a, Vec b) { return a.x * b.x + a.y * b.y; }

    struct Mesh {
	std::vector<Vec> points;
	std::vector<std::array<uint32_t, 3>> triangles;
	std::vector<std::vector<int>> neighbours;
	std::vector<std::vector<std::pair<double, double>>> wedges;

	Mesh (const std::vector<std::array<float, 2>>& source, const std::vector<std::array<uint32_t, 3>>& faces) :
	    triangles (faces) {
	    for (const auto& p : source) {
		points.push_back ({ p[0], p[1] });
	    }

	    neighbours.resize (points.size ());
	    wedges.resize (points.size ());

	    auto link = [this] (uint32_t from, uint32_t to) {
		auto& list = neighbours[from];

		if (std::find (list.begin (), list.end (), static_cast<int> (to)) == list.end ()) {
		    list.push_back (static_cast<int> (to));
		}
	    };

	    for (const auto& t : triangles) {
		for (int c = 0; c < 3; c++) {
		    link (t[c], t[(c + 1) % 3]);
		    link (t[c], t[(c + 2) % 3]);
		}
	    }

	    for (const auto& t : triangles) {
		for (int c = 0; c < 3; c++) {
		    const auto a = points[t[c]];
		    const auto b = points[t[(c + 1) % 3]];
		    const auto d = points[t[(c + 2) % 3]];
		    const double first = std::atan2 (b.y - a.y, b.x - a.x);
		    double second = std::atan2 (d.y - a.y, d.x - a.x);

		    if (first > second) {
			second += TAU;
		    }

		    wedges[t[c]].emplace_back (first, second);
		}
	    }
	}

	// a straight walk from a vertex in a direction: the direction has to point into the mesh at every vertex on the
	// way (sub_140322B80), and ends when the segment `seg` of the bone lies behind the vertex reached
	[[nodiscard]] bool visible (Vec dir, Vec seg, int start, Vec bone) const {
	    int current = start;

	    while (true) {
		const double angle = std::atan2 (dir.y, dir.x);
		const auto& list = wedges[current];

		if (list.empty ()) {
		    return false;
		}

		bool inside = false;

		for (const auto& w : list) {
		    if ((w.first <= angle && angle <= w.second)
			|| (w.first <= angle + TAU && angle + TAU <= w.second)) {
			inside = true;
		    }
		}

		if (!inside) {
		    return false;
		}

		int best = -1;
		double bestCosine = 0.1;

		for (const int n : neighbours[current]) {
		    const Vec e = points[n] - points[current];
		    const double l = length (e);
		    const double cosine = (e.x / l) * dir.x + (e.y / l) * dir.y;

		    if (cosine > bestCosine) {
			bestCosine = cosine;
			best = n;
		    }
		}

		// the original tests the neighbour's index against 0.1 as a float, so vertex 0 counts as none as well
		if (best <= 0) {
		    return false;
		}

		if (seg.x == 0 && seg.y == 0) {
		    return true;
		}

		const Vec off = points[best] - bone;
		const double t = dot (seg, off);
		const Vec perp = { off.x - seg.x * t, off.y - seg.y * t };
		const double l = length (perp);

		if ((-perp.x / l) * dir.x + (-perp.y / l) * dir.y <= 0) {
		    return true;
		}

		current = best;
	    }
	}
    };

    // sub_14031F2C0: the three edge functions have the same sign (zero counts as positive), in single precision
    bool insideTriangle (Vec point, Vec a, Vec b, Vec c) {
	const auto px = static_cast<float> (point.x);
	const auto py = static_cast<float> (point.y);
	const auto ax = static_cast<float> (a.x);
	const auto ay = static_cast<float> (a.y);
	const auto bx = static_cast<float> (b.x);
	const auto by = static_cast<float> (b.y);
	const auto cx = static_cast<float> (c.x);
	const auto cy = static_cast<float> (c.y);
	const float d1 = (bx - ax) * (py - ay) - (by - ay) * (px - ax);
	const float d2 = (cx - bx) * (py - by) - (cy - by) * (px - bx);
	const float d3 = (ax - cx) * (py - cy) - (ay - cy) * (px - cx);

	return (d1 >= 0) == (d2 >= 0) && (d2 >= 0) == (d3 >= 0);
    }

    // the blend step: every vertex adds the weights of the neighbours within 5 % of the bounding box diagonal (falling
    // off with the distance, only for bones whose joint is in sight of the vertex), keeps the four heaviest bones and
    // is normalised; the editor's "Smooth all Weights" is this step on the weights as they are (checked twice in a row
    // against the editor)
    double blendRadius (const Mesh& mesh) {
	double minX = 3.4028235e38, minY = 3.4028235e38, maxX = -3.4028235e38, maxY = -3.4028235e38;

	for (const auto& p : mesh.points) {
	    minX = std::min (minX, p.x);
	    minY = std::min (minY, p.y);
	    maxX = std::max (maxX, p.x);
	    maxY = std::max (maxY, p.y);
	}

	return std::sqrt ((maxY - minY) * (maxY - minY) + (maxX - minX) * (maxX - minX)) * 0.050000001;
    }

    using WeightMix = std::vector<std::pair<int, double>>;

    void addToMix (WeightMix& mix, const int bone, const double weight) {
	for (auto& entry : mix) {
	    if (entry.first == bone) {
		entry.second += weight;
		return;
	    }
	}

	mix.emplace_back (bone, weight);
    }

    WeightMix mixAround (
	const Mesh& mesh, const std::vector<Vec>& joint, const std::vector<AutoWeight>& start, const double radius,
	const size_t v
    ) {
	WeightMix mix;

	for (int k = 0; k < 4; k++) {
	    if (start[v].weights[k] != 0) {
		mix.emplace_back (start[v].bones[k], start[v].weights[k]);
	    }
	}

	for (const int n : mesh.neighbours[v]) {
	    const double d = length (mesh.points[n] - mesh.points[v]);

	    if (d > radius) {
		continue;
	    }

	    for (int k = 0; k < 4; k++) {
		if (start[n].weights[k] == 0) {
		    continue;
		}

		const int b = start[n].bones[k];
		const Vec toJoint = joint[b] - mesh.points[v];
		const double l = length (toJoint);

		if (mesh.visible ({ toJoint.x / l, toJoint.y / l }, { 0, 0 }, static_cast<int> (v), joint[b])) {
		    addToMix (mix, b, (1.0 - d / radius) * start[n].weights[k]);
		}
	    }
	}

	return mix;
    }

    AutoWeight heaviestFour (const WeightMix& mix) {
	// a map keyed by the weight keeps the four heaviest, equal weights keep the last bone
	std::map<double, int> byWeight;

	for (const auto& entry : mix) {
	    byWeight[entry.second] = entry.first;
	}

	while (byWeight.size () > 4) {
	    byWeight.erase (byWeight.begin ());
	}

	AutoWeight weight;
	int slot = 0;
	float sum = 0;

	for (auto it = byWeight.rbegin (); it != byWeight.rend (); ++it, ++slot) {
	    weight.bones[slot] = it->second;
	    weight.weights[slot] = static_cast<float> (it->first);
	    sum += static_cast<float> (it->first);
	}

	if (sum > 0) {
	    for (auto& w : weight.weights) {
		w /= sum;
	    }
	}

	return weight;
    }

    void copyNearestWeights (const Mesh& mesh, std::vector<AutoWeight>& result, const size_t v) {
	double bestDistance = 3.4028235e38;
	long source = -1;

	for (size_t u = 0; u < result.size (); u++) {
	    if (result[u].weights[0] > 0) {
		const Vec d = mesh.points[u] - mesh.points[v];
		const double squared = d.x * d.x + d.y * d.y;

		if (bestDistance > squared) {
		    bestDistance = squared;
		    source = static_cast<long> (u);
		}
	    }
	}

	if (source >= 0) {
	    result[v] = result[source];
	} else {
	    result[v] = AutoWeight ();
	    result[v].weights[0] = 1.0f;
	}
    }

    std::vector<AutoWeight>
    blend (const Mesh& mesh, const std::vector<Vec>& joint, const std::vector<AutoWeight>& start) {
	const size_t vertexCount = mesh.points.size ();
	const double radius = blendRadius (mesh);
	std::vector<AutoWeight> result = start;

	for (size_t v = 0; v < vertexCount; v++) {
	    result[v] = heaviestFour (mixAround (mesh, joint, start, radius, v));
	}

	for (size_t v = 0; v < vertexCount; v++) {
	    float sum = 0;

	    for (const float w : result[v].weights) {
		sum += w;
	    }

	    if (!(sum > 0)) {
		copyNearestWeights (mesh, result, v);
	    }
	}

	return result;
    }
}

namespace {
    // the seeding of the automatic weights: which bone a vertex follows, found in three steps (along the bone segments,
    // at the bones without a segment, then spread over the neighbours)
    class Seeding {
    public:
	Seeding (
	    const std::vector<std::array<float, 2>>& points, const std::vector<std::array<uint32_t, 3>>& triangles,
	    const std::vector<AutoWeightBone>& bones
	) :
	    m_mesh (points, triangles), m_triangles (triangles), m_bones (bones),
	    m_boneCount (static_cast<int> (bones.size ())), m_vertexCount (points.size ()), m_children (bones.size ()),
	    m_group (points.size ()), m_bone (points.size (), 0), m_weighted (points.size (), 0),
	    m_nearest (points.size (), 0.0), m_seeds (bones.size (), 0) {
	    for (int b = 0; b < m_boneCount; b++) {
		m_joint.push_back ({ bones[b].x, bones[b].y });

		if (bones[b].parent >= 0 && bones[b].parent < m_boneCount) {
		    m_children[bones[b].parent].push_back (b);
		}
	    }

	    findPieces ();
	}

	std::vector<AutoWeight> run () {
	    seedAlongSegments ();
	    seedLooseJoints ();

	    for (const Checks checks : { Checks { true, true }, Checks { false, true }, Checks { false, false } }) {
		spread (checks);
	    }

	    std::vector<AutoWeight> start (m_vertexCount);

	    for (size_t v = 0; v < m_vertexCount; v++) {
		start[v].bones[0] = m_bone[v];
		start[v].weights[0] = m_weighted[v] ? 1.0f : 0.0f;
	    }

	    return blend (m_mesh, m_joint, start);
	}

    private:
	// the weight spreads to the nearest weighted neighbour, one round at a time over a snapshot; when a round
	// changes nothing the checks are dropped one at a time: first that the vertex lies behind the joint along the
	// parent segment, then that the joint is in sight (the joint still has to be in the vertex's piece of the mesh)
	struct Checks {
	    bool parentSegment;
	    bool sight;
	};

	size_t root (size_t x) {
	    while (m_group[x] != x) {
		m_group[x] = m_group[m_group[x]];
		x = m_group[x];
	    }

	    return x;
	}

	void findPieces () {
	    for (size_t i = 0; i < m_vertexCount; i++) {
		m_group[i] = i;
	    }

	    for (const auto& t : m_triangles) {
		for (int c = 0; c < 3; c++) {
		    m_group[root (t[c])] = root (t[(c + 1) % 3]);
		}
	    }

	    for (int b = 0; b < m_boneCount; b++) {
		for (const auto& t : m_triangles) {
		    if (jointInTriangle (b, t)) {
			m_jointsOfGroup[root (t[0])].insert (b);
		    }
		}
	    }
	}

	[[nodiscard]] bool jointInTriangle (int bone, const std::array<uint32_t, 3>& t) const {
	    return insideTriangle (m_joint[bone], m_mesh.points[t[0]], m_mesh.points[t[1]], m_mesh.points[t[2]]);
	}

	bool reaches (size_t vertex, int bone) {
	    const auto found = m_jointsOfGroup.find (root (vertex));

	    return found != m_jointsOfGroup.end () && found->second.count (bone) > 0;
	}

	void seedAlongSegments () {
	    for (size_t v = 0; v < m_vertexCount; v++) {
		for (int b = 0; b < m_boneCount; b++) {
		    for (const int child : m_children[b]) {
			const Vec delta = m_joint[child] - m_joint[b];
			const double len = length (delta);
			const Vec unit = { delta.x / len, delta.y / len };
			const Vec d = m_mesh.points[v] - m_joint[b];
			const double t = dot (unit, d);

			if (t < 0 || t > len) {
			    continue;
			}

			const Vec perp = { d.x - unit.x * t, d.y - unit.y * t };
			const double distance = length (perp);

			if (!((m_nearest[v] == 0 || distance <= m_nearest[v]) && distance < len * 0.35)) {
			    continue;
			}

			const Vec toSegment = { -perp.x / distance, -perp.y / distance };

			if (m_mesh.visible (toSegment, unit, static_cast<int> (v), m_joint[b]) && reaches (v, b)
			    && reaches (v, child)) {
			    m_nearest[v] = distance;
			    m_bone[v] = b;
			    m_weighted[v] = 1;
			    m_seeds[b]++;
			    break;
			}
		    }
		}
	    }
	}

	// bones without a child or without seeds: the triangle that holds the joint, and the vertices around it
	void seedLooseJoints () {
	    for (int b = 0; b < m_boneCount; b++) {
		if (!m_children[b].empty () && m_seeds[b] > 0) {
		    continue;
		}

		for (const auto& t : m_triangles) {
		    if (jointInTriangle (b, t)) {
			for (int c = 0; c < 3; c++) {
			    m_bone[t[c]] = b;
			    m_weighted[t[c]] = 1;
			}
		    }
		}

		if (m_bones[b].parent < 0 || m_bones[b].parent >= m_boneCount) {
		    continue;
		}

		const Vec parentJoint = m_joint[m_bones[b].parent];
		const double len = length (m_joint[b] - parentJoint);
		const Vec unit = { (m_joint[b].x - parentJoint.x) / len, (m_joint[b].y - parentJoint.y) / len };

		for (size_t v = 0; v < m_vertexCount; v++) {
		    const Vec toJoint = m_joint[b] - m_mesh.points[v];
		    const double d = length (toJoint);

		    if (d <= len * 0.333 && len <= dot (unit, m_mesh.points[v] - parentJoint)
			&& m_mesh.visible ({ toJoint.x / d, toJoint.y / d }, { 0, 0 }, static_cast<int> (v), m_joint[b])
			&& reaches (v, b)) {
			m_bone[v] = b;
			m_weighted[v] = 1;
		    }
		}
	    }
	}

	bool mayTake (size_t v, int candidate, const Checks& checks) {
	    const int parent = m_bones[candidate].parent;

	    if (checks.parentSegment && parent >= 0 && parent < m_boneCount) {
		const Vec delta = m_joint[candidate] - m_joint[parent];
		const double len = length (delta);
		const Vec unit = { delta.x / len, delta.y / len };

		if (len > dot (unit, m_mesh.points[v] - m_joint[parent])) {
		    return false;
		}
	    }

	    const Vec toJoint = m_joint[candidate] - m_mesh.points[v];
	    const double d = length (toJoint);

	    if (checks.sight
		&& !m_mesh.visible (
		    { toJoint.x / d, toJoint.y / d }, { 0, 0 }, static_cast<int> (v), m_joint[candidate]
		)) {
		return false;
	    }

	    return reaches (v, candidate);
	}

	void spread (const Checks& checks) {
	    while (true) {
		const auto weightedBefore = m_weighted;
		const auto boneBefore = m_bone;
		int changed = 0;

		for (size_t v = 0; v < m_vertexCount; v++) {
		    if (m_weighted[v]) {
			continue;
		    }

		    double bestDistance = -1;
		    int bestBone = -1;

		    for (const int n : m_mesh.neighbours[v]) {
			if (!weightedBefore[n]) {
			    continue;
			}

			const int candidate = boneBefore[n];

			if (!mayTake (v, candidate, checks)) {
			    continue;
			}

			const double between = length (m_mesh.points[v] - m_mesh.points[n]);

			if (bestDistance < 0 || bestDistance > between) {
			    bestDistance = between;
			    bestBone = candidate;
			}
		    }

		    if (bestBone >= 0) {
			m_bone[v] = bestBone;
			m_weighted[v] = 1;
			changed++;
		    }
		}

		if (changed == 0) {
		    break;
		}
	    }
	}

	Mesh m_mesh;
	const std::vector<std::array<uint32_t, 3>>& m_triangles;
	const std::vector<AutoWeightBone>& m_bones;
	int m_boneCount;
	size_t m_vertexCount;
	std::vector<Vec> m_joint;
	std::vector<std::vector<int>> m_children;
	std::vector<size_t> m_group;
	std::map<size_t, std::set<int>> m_jointsOfGroup;
	std::vector<int> m_bone;
	std::vector<char> m_weighted;
	std::vector<double> m_nearest;
	std::vector<int> m_seeds;
    };
}

std::vector<AutoWeight> automaticWeights (
    const std::vector<std::array<float, 2>>& points, const std::vector<std::array<uint32_t, 3>>& triangles,
    const std::vector<AutoWeightBone>& bones
) {
    return Seeding (points, triangles, bones).run ();
}

std::vector<AutoWeight> smoothWeights (
    const std::vector<std::array<float, 2>>& points, const std::vector<std::array<uint32_t, 3>>& triangles,
    const std::vector<AutoWeightBone>& bones, const std::vector<AutoWeight>& current
) {
    const Mesh mesh (points, triangles);
    std::vector<Vec> joint;

    joint.reserve (bones.size ());
    for (const auto& bone : bones) {
	joint.push_back ({ bone.x, bone.y });
    }

    return blend (mesh, joint, current);
}

std::vector<AutoWeight> normalizedWeights (const std::vector<AutoWeight>& current) {
    auto result = current;

    for (auto& vertex : result) {
	const float sum = ((vertex.weights[1] + vertex.weights[0]) + vertex.weights[2]) + vertex.weights[3];

	if (sum > 0) {
	    for (auto& w : vertex.weights) {
		w /= sum;
	    }
	} else {
	    vertex.weights = { 1.0f, 0.0f, 0.0f, 0.0f };
	}
    }

    return result;
}

void setVertexWeight (AutoWeight& vertex, int bone, float target, float strength, bool normalise) {
    int slot = -1;

    for (int k = 0; k < 4; k++) {
	if (vertex.bones[k] == bone) {
	    slot = k;
	    break;
	}
    }

    if (slot < 0) {
	float lightest = std::numeric_limits<float>::max ();

	for (int k = 0; k < 4; k++) {
	    if (vertex.weights[k] == 0.0f) {
		slot = k;
		break;
	    }

	    if (lightest > vertex.weights[k]) {
		lightest = vertex.weights[k];
		slot = k;
	    }
	}

	if (slot < 0) {
	    return;
	}

	vertex.weights[slot] = 0.0f;
    }

    vertex.bones[slot] = bone;

    float& own = vertex.weights[slot];

    if (target >= 0.0f) {
	own = (target - own) * strength + own;
    } else {
	own = own - ((-target - own) * strength);

	if (own <= 0.0f) {
	    own = 0.0f;
	}
    }

    if (!normalise) {
	return;
    }

    const float rest = 1.0f - own;

    if (rest <= 3.5264831e-38f) {
	for (int k = 0; k < 4; k++) {
	    if (k != slot) {
		vertex.weights[k] = 0.0f;
	    }
	}

	return;
    }

    const float factor
	= (((vertex.weights[2] + (vertex.weights[1] + vertex.weights[0])) + vertex.weights[3]) - own) / rest;

    if (factor > 0.0f) {
	for (int k = 0; k < 4; k++) {
	    if (k != slot) {
		vertex.weights[k] = vertex.weights[k] / factor;
	    }
	}
    }
}

namespace {
    template <typename Apply>
    void forEachInRange (
	std::vector<AutoWeight>& weights, const std::vector<std::array<float, 2>>& positions, const WeightBrush& brush,
	Apply apply
    ) {
	const float soft = (1.0f - brush.hardness) * (brush.size * 0.5f);
	const float outer = brush.size * 0.5f + soft;

	for (size_t v = 0; v < weights.size () && v < positions.size (); v++) {
	    const float dx = (positions[v][0] - brush.x) * brush.scaleX;
	    const float dy = (positions[v][1] - brush.y) * brush.scaleY;
	    const float squared = dy * dy + dx * dx;

	    if (squared > outer * outer) {
		continue;
	    }

	    const float distance = std::sqrt (squared);
	    const float t = std::min (
		1.0f, std::max (0.0f, (brush.size * 0.5f - (distance - soft)) / ((distance + soft) - (distance - soft)))
	    );

	    apply (weights[v], (3.0f - (t + t)) * (t * t) * brush.opacity);
	}
    }
}

void paintSubtractDab (
    std::vector<AutoWeight>& weights, const std::vector<std::array<float, 2>>& positions, int bone,
    const WeightBrush& brush
) {
    forEachInRange (weights, positions, brush, [bone, &brush] (AutoWeight& vertex, float strength) {
	bool other = false;

	for (int k = 0; k < 4; k++) {
	    other = other || (vertex.bones[k] != bone && vertex.weights[k] > 0.0f);
	}

	if (other) {
	    setVertexWeight (vertex, bone, -brush.amount, strength);
	}
    });
}

void paintAddDab (
    std::vector<AutoWeight>& weights, const std::vector<std::array<float, 2>>& positions, int bone,
    const WeightBrush& brush
) {
    forEachInRange (weights, positions, brush, [bone, &brush] (AutoWeight& vertex, float strength) {
	setVertexWeight (vertex, bone, brush.amount, strength);
    });
}

namespace {
    std::set<int> heaviestBonesInArea (
	const std::vector<AutoWeight>& weights, const std::vector<size_t>& area, const std::vector<float>& strength
    ) {
	std::map<int, float> sums;

	for (size_t a = 0; a < area.size (); a++) {
	    for (int k = 0; k < 4; k++) {
		const int bone = weights[area[a]].bones[k];
		const float value = strength[a] * weights[area[a]].weights[k];
		const auto found = sums.find (bone);

		if (found == sums.end ()) {
		    sums[bone] = value;
		} else {
		    found->second = value + found->second;
		}
	    }
	}

	std::map<float, int> byValue;

	for (const auto& [bone, value] : sums) {
	    byValue[value] = bone;
	}

	while (byValue.size () > 4) {
	    byValue.erase (byValue.begin ());
	}

	std::set<int> counted;

	for (const auto& entry : byValue) {
	    counted.insert (entry.second);
	}

	return counted;
    }

    struct LentWeights {
	std::array<std::pair<int, float>, 4> items;
	size_t size = 0;

	float& at (int bone) {
	    size_t place = 0;

	    while (place < size && items[place].first < bone) {
		place++;
	    }

	    if (place < size && items[place].first == bone) {
		return items[place].second;
	    }

	    for (size_t move = size; move > place; move--) {
		items[move] = items[move - 1];
	    }

	    items[place] = { bone, 0.0f };
	    size++;

	    return items[place].second;
	}
    };

    LentWeights neighbourWeights (
	const std::vector<AutoWeight>& weights, const std::vector<std::array<float, 2>>& positions,
	const std::vector<size_t>& area, const std::set<int>& counted, const float outer, const size_t j
    ) {
	LentWeights collected;
	// a vertex clearly outside the brush's reach has a factor of 0 whatever the rounding, no need for the root
	const float reach = outer * outer * 1.001f;

	for (size_t other = 0; other < area.size (); other++) {
	    if (other == j) {
		continue;
	    }

	    const float dx = positions[area[j]][0] - positions[area[other]][0];
	    const float dy = positions[area[j]][1] - positions[area[other]][1];

	    if (dx * dx + dy * dy > reach) {
		continue;
	    }

	    const float factor = 1.0f - std::min (std::sqrt (dx * dx + dy * dy) / outer, 1.0f);

	    if (!(factor > 1.1754944e-38f)) {
		continue;
	    }

	    const AutoWeight& neighbour = weights[area[other]];

	    for (int k = 0; k < 4; k++) {
		if (neighbour.weights[k] != 0.0f && counted.count (neighbour.bones[k]) != 0) {
		    collected.at (neighbour.bones[k]) += factor * neighbour.weights[k];
		}
	    }
	}

	return collected;
    }

    void blendTowards (AutoWeight& vertex, const LentWeights& collected, const float step) {
	std::vector<std::pair<int, float>> entries (
	    collected.items.begin (), collected.items.begin () + collected.size
	);

	std::stable_sort (entries.begin (), entries.end (), [] (const auto& a, const auto& b) {
	    return a.second > b.second;
	});

	if (entries.size () > 4) {
	    entries.resize (4);
	}

	for (const auto& [bone, value] : entries) {
	    setVertexWeight (vertex, bone, value, step, false);
	}

	const float sum = ((vertex.weights[1] + vertex.weights[0]) + vertex.weights[2]) + vertex.weights[3];

	if (sum > 1.1754944e-38f) {
	    for (float& weight : vertex.weights) {
		weight = weight / sum;
	    }
	}
    }
}

void paintSmoothDab (
    std::vector<AutoWeight>& weights, const std::vector<std::array<float, 2>>& positions, const WeightBrush& brush
) {
    const float outer = brush.size * 0.5f + (1.0f - brush.hardness) * (brush.size * 0.5f);
    std::vector<size_t> area;
    std::vector<float> strength;

    forEachInRange (weights, positions, brush, [&] (AutoWeight& vertex, float value) {
	area.push_back (static_cast<size_t> (&vertex - weights.data ()));
	strength.push_back (value);
    });

    const std::set<int> counted = heaviestBonesInArea (weights, area, strength);
    std::vector<LentWeights> collected (area.size ());

    for (size_t j = 0; j < area.size (); j++) {
	collected[j] = neighbourWeights (weights, positions, area, counted, outer, j);
    }

    for (size_t j = 0; j < area.size (); j++) {
	blendTowards (weights[area[j]], collected[j], strength[j] * 0.025f);
    }
}
}
