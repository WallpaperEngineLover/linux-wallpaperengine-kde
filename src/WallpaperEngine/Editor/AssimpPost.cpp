#include "AssimpScene.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <set>
#include <stdexcept>

#include <cmath>
#include <memory>
#include <tuple>

#include "ModelParts.h"

namespace WallpaperEngine::Editor::Assimp {
namespace {
    std::string g (double value) {
	char text[40];

	std::snprintf (text, sizeof (text), "%.9g", value);

	return text;
    }

    void dumpNode (const Node& node, int depth, std::string& out) {
	out += "node " + std::to_string (depth) + " " + node.name + " meshes";

	for (const unsigned mesh : node.meshes) {
	    out += " " + std::to_string (mesh);
	}

	out += " matrix";

	for (const float v : node.transform) {
	    out += " " + g (v);
	}

	out += "\n";

	for (const auto& child : node.children) {
	    dumpNode (*child, depth + 1, out);
	}
    }
}

std::string dumpScene (const Scene& scene, bool geometry) {
    std::string out = "meshes " + std::to_string (scene.meshes.size ()) + "\n";

    for (size_t m = 0; m < scene.meshes.size (); m++) {
	const Mesh& mesh = scene.meshes[m];

	out += "mesh " + std::to_string (m) + " vertices " + std::to_string (mesh.positions.size ()) + " faces "
	    + std::to_string (mesh.faces.size ()) + " bones " + std::to_string (mesh.bones.size ()) + " material "
	    + std::to_string (mesh.material) + "\n";

	if (!geometry) {
	    continue;
	}

	const auto three = [&out] (const std::vector<Vec3>& list, size_t i) {
	    if (list.empty ()) {
		out += " - - -";
	    } else {
		out += " " + g (list[i][0]) + " " + g (list[i][1]) + " " + g (list[i][2]);
	    }
	};

	for (size_t v = 0; v < mesh.positions.size (); v++) {
	    out += "v";
	    three (mesh.positions, v);
	    three (mesh.normals, v);
	    three (mesh.tangents, v);
	    three (mesh.bitangents, v);
	    three (mesh.uv[0], v);
	    three (mesh.uv[1], v);
	    out += "\n";
	}

	for (const auto& face : mesh.faces) {
	    out += "f";

	    for (const uint32_t index : face) {
		out += " " + std::to_string (index);
	    }

	    out += "\n";
	}
    }

    for (size_t m = 0; m < scene.meshes.size (); m++) {
	for (const Bone& bone : scene.meshes[m].bones) {
	    out += "bone " + std::to_string (m) + " " + bone.name + " weights " + std::to_string (bone.weights.size ())
		+ " offset";

	    for (const float v : bone.offset) {
		out += " " + g (v);
	    }

	    out += "\n";

	    for (const VertexWeight& w : bone.weights) {
		out += "w " + std::to_string (w.vertex) + " " + g (w.weight) + "\n";
	    }
	}
    }

    for (size_t m = 0; m < scene.meshes.size (); m++) {
	const Mesh& mesh = scene.meshes[m];

	out += "meshname " + std::to_string (m) + " " + mesh.name + "\n";

	for (size_t a = 0; a < mesh.animMeshes.size (); a++) {
	    const AnimMesh& anim = mesh.animMeshes[a];

	    out += "animmesh " + std::to_string (m) + " " + std::to_string (a) + " " + anim.name + " vertices "
		+ std::to_string (anim.positions.size ()) + " weight " + g (anim.weight) + "\n";

	    for (size_t v = 0; v < anim.positions.size (); v++) {
		out += "av " + g (anim.positions[v][0]) + " " + g (anim.positions[v][1]) + " "
		    + g (anim.positions[v][2]);

		if (anim.normals.empty ()) {
		    out += " - - -";
		} else {
		    out += " " + g (anim.normals[v][0]) + " " + g (anim.normals[v][1]) + " " + g (anim.normals[v][2]);
		}

		out += "\n";
	    }
	}
    }

    if (scene.root) {
	dumpNode (*scene.root, 0, out);
    }

    for (const Animation& animation : scene.animations) {
	out += "anim " + animation.name + " duration " + g (animation.duration) + " tps " + g (animation.ticksPerSecond)
	    + " channels " + std::to_string (animation.channels.size ()) + "\n";

	for (const MorphChannel& channel : animation.morphChannels) {
	    out += "morph " + channel.name + " keys " + std::to_string (channel.keys.size ()) + "\n";

	    for (const MorphKey& key : channel.keys) {
		out += "mk " + g (key.time);

		for (size_t i = 0; i < key.values.size (); i++) {
		    out += " " + std::to_string (key.values[i]) + ":" + g (key.weights[i]);
		}

		out += "\n";
	    }
	}

	for (const NodeAnimation& channel : animation.channels) {
	    out += "channel " + channel.node + " pos " + std::to_string (channel.positions.size ()) + " rot "
		+ std::to_string (channel.rotations.size ()) + " scale " + std::to_string (channel.scalings.size ())
		+ " pre 0 post 0\n";

	    for (const VectorKey& key : channel.positions) {
		out += "p " + g (key.time) + " " + g (key.value[0]) + " " + g (key.value[1]) + " " + g (key.value[2])
		    + "\n";
	    }

	    for (const QuatKey& key : channel.rotations) {
		out += "r " + g (key.time) + " " + g (key.value.w) + " " + g (key.value.x) + " " + g (key.value.y) + " "
		    + g (key.value.z) + "\n";
	    }

	    for (const VectorKey& key : channel.scalings) {
		out += "s " + g (key.time) + " " + g (key.value[0]) + " " + g (key.value[1]) + " " + g (key.value[2])
		    + "\n";
	    }
	}
    }

    return out;
}

// ScenePreprocessor::ProcessAnimation: a channel without rotation, position or scaling keys gets one from its node's
// matrix
void preprocessScene (Scene& scene) {
    for (Animation& animation : scene.animations) {
	double first = 10e10, last = -10e10;

	for (NodeAnimation& channel : animation.channels) {
	    if (animation.duration == -1.0) {
		for (const VectorKey& key : channel.positions) {
		    first = std::min (first, key.time);
		    last = std::max (last, key.time);
		}

		for (const VectorKey& key : channel.scalings) {
		    first = std::min (first, key.time);
		    last = std::max (last, key.time);
		}

		for (const QuatKey& key : channel.rotations) {
		    first = std::min (first, key.time);
		    last = std::max (last, key.time);
		}
	    }

	    if (channel.rotations.empty () || channel.positions.empty () || channel.scalings.empty ()) {
		const Node* node = scene.root ? findNode (scene.root.get (), channel.node) : nullptr;

		if (node != nullptr) {
		    Vec3 scaling, position;
		    Quat rotation;

		    fDecompose (node->transform, scaling, rotation, position);

		    if (channel.rotations.empty ()) {
			channel.rotations.push_back ({ 0.0, rotation });
		    }

		    if (channel.scalings.empty ()) {
			channel.scalings.push_back ({ 0.0, scaling });
		    }

		    if (channel.positions.empty ()) {
			channel.positions.push_back ({ 0.0, position });
		    }
		}
	    }
	}

	if (animation.duration == -1.0) {
	    animation.duration = last - std::min (first, 0.0);
	}
    }

    if (scene.materials.empty () && !scene.meshes.empty ()) {
	Material material;

	material.name = "DefaultMaterial";
	scene.materials.push_back (material);

	for (Mesh& mesh : scene.meshes) {
	    mesh.material = 0;
	}
    }
}

namespace {
    void removeRedundantMaterials (Scene& scene) {
	std::vector<Material> kept;
	std::vector<unsigned> place;

	for (const Material& material : scene.materials) {
	    const auto same = std::ranges::find (kept, material.content, &Material::content);

	    place.push_back (static_cast<unsigned> (same - kept.begin ()));

	    if (same == kept.end ()) {
		kept.push_back (material);
	    }
	}

	for (Mesh& mesh : scene.meshes) {
	    mesh.material = place.at (mesh.material);
	}

	scene.materials = std::move (kept);
    }

    // --- OptimizeGraph

    struct GraphState {
	Scene& scene;
	std::set<std::string> locked;
	std::vector<unsigned> instances;
	unsigned merged = 0;
    };

    void countInstances (const Node& node, std::vector<unsigned>& counts) {
	for (const unsigned mesh : node.meshes) {
	    counts[mesh]++;
	}

	for (const auto& child : node.children) {
	    countInstances (*child, counts);
	}
    }

    void transformMesh (Mesh& mesh, const FMatrix& m) {
	const auto turned = fNormalMatrix (m);

	for (size_t v = 0; v < mesh.positions.size (); v++) {
	    const Vec3 p = mesh.positions[v];

	    mesh.positions[v]
		= { m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3], m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7],
		    m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11] };

	    if (!mesh.normals.empty ()) {
		mesh.normals[v] = fTurn (turned, mesh.normals[v]);
	    }

	    if (!mesh.tangents.empty () && !mesh.bitangents.empty ()) {
		mesh.tangents[v] = fTurn (turned, mesh.tangents[v]);
		mesh.bitangents[v] = fTurn (turned, mesh.bitangents[v]);
	    }
	}
    }

    using NodeList = std::list<std::unique_ptr<Node>>;

    void liftUnlockedChildren (GraphState& state, const Node& nd, NodeList& childNodes, NodeList& nodes) {
	for (auto it = childNodes.begin (); it != childNodes.end ();) {
	    if (state.locked.find ((*it)->name) == state.locked.end ()) {
		(*it)->transform = fMultiply (nd.transform, (*it)->transform);
		nodes.push_back (std::move (*it));
		it = childNodes.erase (it);
		continue;
	    }

	    ++it;
	}
    }

    bool onlySingleInstances (const GraphState& state, const Node& child) {
	return std::none_of (child.meshes.begin (), child.meshes.end (), [&state] (const unsigned mesh) {
	    return state.instances[mesh] > 1;
	});
    }

    void joinChildMeshes (GraphState& state, Node& joinMaster, const NodeList& join) {
	joinMaster.name = "$MergedNode_" + std::to_string (state.merged++);

	for (auto& joined : join) {
	    for (const unsigned meshIndex : joined->meshes) {
		Mesh& mesh = state.scene.meshes[meshIndex];

		if (fDeterminant (joined->transform) < 0) {
		    for (auto& face : mesh.faces) {
			std::reverse (face.begin (), face.end ());
		    }
		}

		transformMesh (mesh, joined->transform);
		joinMaster.meshes.push_back (meshIndex);
	    }
	}
    }

    void joinUnlockedLeaves (GraphState& state, NodeList& childNodes) {
	Node* joinMaster = nullptr;
	FMatrix inverse = fIdentity ();
	NodeList join;

	for (auto it = childNodes.begin (); it != childNodes.end ();) {
	    Node* child = it->get ();

	    if (child->children.empty () && state.locked.find (child->name) == state.locked.end ()
		&& onlySingleInstances (state, *child)) {
		if (joinMaster == nullptr) {
		    joinMaster = child;
		    inverse = fInverse (joinMaster->transform);
		} else {
		    child->transform = fMultiply (inverse, child->transform);
		    join.push_back (std::move (*it));
		    it = childNodes.erase (it);
		    continue;
		}
	    }

	    ++it;
	}

	if (joinMaster != nullptr && !join.empty ()) {
	    joinChildMeshes (state, *joinMaster, join);
	}
    }

    void collectNewChildren (GraphState& state, std::unique_ptr<Node> nd, NodeList& nodes) {
	NodeList childNodes;
	auto children = std::move (nd->children);

	nd->children.clear ();

	for (auto& child : children) {
	    collectNewChildren (state, std::move (child), childNodes);
	}

	if (state.locked.find (nd->name) == state.locked.end ()) {
	    liftUnlockedChildren (state, *nd, childNodes, nodes);

	    if (nd->meshes.empty () && childNodes.empty ()) {
		return;
	    }

	    nodes.push_back (std::move (nd));
	} else {
	    nodes.push_back (std::unique_ptr<Node> ());
	    joinUnlockedLeaves (state, childNodes);
	    nodes.back () = std::move (nd);
	}

	Node* self = nodes.back ().get ();

	for (auto& child : childNodes) {
	    child->parent = self;
	    self->children.push_back (std::move (child));
	}
    }

    void optimizeGraph (Scene& scene) {
	GraphState state { scene, {}, std::vector<unsigned> (scene.meshes.size (), 0), 0 };

	countInstances (*scene.root, state.instances);

	for (const Animation& animation : scene.animations) {
	    for (const NodeAnimation& channel : animation.channels) {
		state.locked.insert (channel.node);
	    }
	}

	for (size_t i = 0; i < scene.meshes.size (); i++) {
	    for (const Bone& bone : scene.meshes[i].bones) {
		state.locked.insert (bone.name);
		state.instances[i] += 2;
	    }
	}

	for (const std::string& name : scene.lightAndCameraNames) {
	    state.locked.insert (name);
	}

	const std::string previous = scene.root->name;
	auto dummy = std::make_unique<Node> ();

	dummy->name = "<MeshRoot>";
	state.locked.insert (dummy->name);
	scene.root->parent = dummy.get ();
	dummy->children.push_back (std::move (scene.root));

	std::list<std::unique_ptr<Node>> nodes;

	collectNewChildren (state, std::move (dummy), nodes);

	if (nodes.size () != 1) {
	    throw std::runtime_error ("OptimizeGraph: the dummy root went missing");
	}

	std::unique_ptr<Node> top = std::move (nodes.front ());

	if (top->children.empty ()) {
	    throw std::runtime_error ("After optimizing the scene graph, no data remains");
	}

	if (top->children.size () > 1) {
	    top->name = previous;
	    scene.root = std::move (top);
	} else {
	    scene.root = std::move (top->children.front ());
	}

	scene.root->parent = nullptr;
    }

    void triangulate (Scene& scene) {
	for (Mesh& mesh : scene.meshes) {
	    if (!(mesh.primitiveTypes & PolygonPrimitive)) {
		continue;
	    }

	    std::vector<float> vertices (mesh.positions.size () * 12, 0.0f);

	    for (size_t v = 0; v < mesh.positions.size (); v++) {
		vertices[v * 12] = mesh.positions[v][0];
		vertices[v * 12 + 1] = mesh.positions[v][1];
		vertices[v * 12 + 2] = mesh.positions[v][2];
	    }

	    std::vector<std::vector<uint32_t>> faces;
	    uint32_t last = 0xFFFFFFFFu;

	    for (const auto& face : mesh.faces) {
		if (face.size () <= 3) {
		    faces.push_back (face);
		    continue;
		}

		for (const auto& triangle : Parts::triangulate (face, vertices, last)) {
		    faces.push_back ({ triangle[0], triangle[1], triangle[2] });
		}
	    }

	    mesh.faces = std::move (faces);
	    mesh.hadPolygons = true;
	    mesh.primitiveTypes = (mesh.primitiveTypes & ~PolygonPrimitive) | TrianglePrimitive | 0x10u;
	}
    }

    // --- SortByPType with PP_SBP_REMOVE 3 (points and lines): a mesh of one primitive type stays as it is (a mesh of
    // points or lines is deleted); a mesh of several types becomes one mesh per kept type whose faces are written out
    // with their own vertices (corner by corner), the bone weights and blend shape data following

    using WeightsOf = std::vector<std::vector<std::pair<size_t, float>>>;

    WeightsOf weightsPerVertex (const Mesh& mesh) {
	WeightsOf weightsOf (mesh.positions.size ());

	for (size_t bone = 0; bone < mesh.bones.size (); bone++) {
	    for (const VertexWeight& w : mesh.bones[bone].weights) {
		weightsOf[w.vertex].emplace_back (bone, w.weight);
	    }
	}

	return weightsOf;
    }

    bool isPrimitiveKind (const std::vector<uint32_t>& face, unsigned real) {
	return real == 3 ? face.size () > 3 : face.size () == real + 1;
    }

    // the faces of one primitive kind written out with their own vertices (corner by corner), the bone weights and
    // blend shape data following
    Mesh primitivePiece (const Mesh& mesh, unsigned real, const WeightsOf& weightsOf) {
	const auto kind = [real] (const std::vector<uint32_t>& face) { return isPrimitiveKind (face, real); };

	Mesh piece;
	std::vector<std::vector<VertexWeight>> tempBones (mesh.bones.size ());

	piece.name = mesh.name;
	piece.primitiveTypes = 1u << real;
	piece.material = mesh.material;
	piece.colors.resize (mesh.colors.size ());
	piece.animMeshes.resize (mesh.animMeshes.size ());

	// the rewritten anim meshes are new aiAnimMesh objects that keep neither name nor weight
	for (AnimMesh& anim : piece.animMeshes) {
	    anim.weight = 0.0f;
	}

	for (const auto& face : mesh.faces) {
	    if (!kind (face)) {
		continue;
	    }

	    std::vector<uint32_t> placed;

	    for (const uint32_t index : face) {
		const auto at = static_cast<uint32_t> (piece.positions.size ());

		for (const auto& [bone, weight] : weightsOf[index]) {
		    tempBones[bone].push_back ({ at, weight });
		}

		piece.positions.push_back (mesh.positions[index]);

		if (!mesh.normals.empty ()) {
		    piece.normals.push_back (mesh.normals[index]);
		}

		if (!mesh.tangents.empty ()) {
		    piece.tangents.push_back (mesh.tangents[index]);
		}

		if (!mesh.bitangents.empty ()) {
		    piece.bitangents.push_back (mesh.bitangents[index]);
		}

		for (size_t set = 0; set < 2; set++) {
		    if (!mesh.uv[set].empty ()) {
			piece.uv[set].push_back (mesh.uv[set][index]);
		    }
		}

		for (size_t set = 0; set < mesh.colors.size (); set++) {
		    piece.colors[set].push_back (mesh.colors[set][index]);
		}

		for (size_t k = 0; k < mesh.animMeshes.size (); k++) {
		    piece.animMeshes[k].positions.push_back (mesh.animMeshes[k].positions[index]);

		    if (!mesh.animMeshes[k].normals.empty ()) {
			piece.animMeshes[k].normals.push_back (mesh.animMeshes[k].normals[index]);
		    }
		}

		placed.push_back (at);
	    }

	    piece.faces.push_back (std::move (placed));
	}

	for (size_t bone = 0; bone < mesh.bones.size (); bone++) {
	    if (!tempBones[bone].empty ()) {
		Bone made;

		made.name = mesh.bones[bone].name;
		made.offset = mesh.bones[bone].offset;
		made.weights = std::move (tempBones[bone]);
		piece.bones.push_back (std::move (made));
	    }
	}

	return piece;
    }

    void remapNodeMeshes (Node& node, const std::vector<std::array<unsigned, 4>>& replace, unsigned none) {
	std::vector<unsigned> meshes;

	for (const unsigned old : node.meshes) {
	    for (unsigned k = 0; k < 4; k++) {
		if (replace[old][k] != none) {
		    meshes.push_back (replace[old][k]);
		}
	    }
	}

	node.meshes = std::move (meshes);

	for (auto& child : node.children) {
	    remapNodeMeshes (*child, replace, none);
	}
    }

    void sortByPrimitiveType (Scene& scene) {
	constexpr unsigned removed = PointPrimitive | LinePrimitive;
	constexpr unsigned none = 0xFFFFFFFFu;
	std::vector<Mesh> out;
	std::vector<std::array<unsigned, 4>> replace (scene.meshes.size (), { none, none, none, none });
	bool changes = false;

	for (size_t i = 0; i < scene.meshes.size (); i++) {
	    Mesh& mesh = scene.meshes[i];
	    const unsigned types = mesh.primitiveTypes & 0xFu;

	    if (types == 0) {
		throw std::runtime_error ("a mesh of the FBX model has no primitive type");
	    }

	    int num = 0;

	    for (unsigned bit = 1; bit <= 8; bit <<= 1) {
		num += (types & bit) != 0 ? 1 : 0;
	    }

	    if (num == 1) {
		if (!(removed & types)) {
		    replace[i][0] = static_cast<unsigned> (out.size ());
		    out.push_back (std::move (mesh));
		} else {
		    changes = true;
		}

		continue;
	    }

	    changes = true;

	    const WeightsOf weightsOf = weightsPerVertex (mesh);

	    for (unsigned real = 0; real < 4; real++) {
		if ((removed & (1u << real)) != 0) {
		    continue;
		}

		const auto kind = [real] (const std::vector<uint32_t>& face) { return isPrimitiveKind (face, real); };

		if (std::none_of (mesh.faces.begin (), mesh.faces.end (), kind)) {
		    continue;
		}

		replace[i][real] = static_cast<unsigned> (out.size ());
		out.push_back (primitivePiece (mesh, real, weightsOf));
	    }
	}

	if (out.empty ()) {
	    throw std::runtime_error ("no meshes remaining in the FBX model");
	}

	if (changes && scene.root) {
	    remapNodeMeshes (*scene.root, replace, none);
	}

	scene.meshes = std::move (out);
    }

    // --- FindInvalidData

    std::vector<bool> usedVertices (const Mesh& mesh) {
	std::vector<bool> used (mesh.positions.size (), mesh.faces.empty ());

	for (const auto& face : mesh.faces) {
	    for (const uint32_t index : face) {
		used[index] = true;
	    }
	}

	return used;
    }

    // of the vertices the faces use; one that is not finite, or without a length where that is not allowed, is as bad
    bool allIdentical (
	const std::vector<Vec3>& list, const std::vector<bool>& used, bool zeroAllowed, bool identicalAllowed
    ) {
	bool different = false;
	size_t counted = 0;

	for (size_t i = 0; i < list.size (); i++) {
	    if (!used[i]) {
		continue;
	    }

	    counted++;

	    if (!std::isfinite (list[i][0]) || !std::isfinite (list[i][1]) || !std::isfinite (list[i][2])) {
		return true;
	    }

	    if (!zeroAllowed && list[i][0] == 0.0f && list[i][1] == 0.0f && list[i][2] == 0.0f) {
		return true;
	    }

	    if (i != 0 && list[i] != list[i - 1]) {
		different = true;
	    }
	}

	return counted > 1 && !different && !identicalAllowed;
    }

    // a mesh whose vertices are all at one place is taken out of the scene
    void dropShapelessMeshes (Scene& scene) {
	constexpr unsigned none = 0xFFFFFFFFu;
	std::vector<Mesh> kept;
	std::vector<std::array<unsigned, 4>> place (scene.meshes.size (), { none, none, none, none });

	for (size_t i = 0; i < scene.meshes.size (); i++) {
	    if (!allIdentical (scene.meshes[i].positions, usedVertices (scene.meshes[i]), true, false)) {
		place[i][0] = static_cast<unsigned> (kept.size ());
		kept.push_back (std::move (scene.meshes[i]));
	    }
	}

	if (kept.empty ()) {
	    throw std::runtime_error ("no meshes remaining in the FBX model");
	}

	if (kept.size () != scene.meshes.size ()) {
	    remapNodeMeshes (*scene.root, place, none);
	}

	scene.meshes = std::move (kept);
    }

    void findInvalidData (Scene& scene) {
	dropShapelessMeshes (scene);

	for (Mesh& mesh : scene.meshes) {
	    const std::vector<bool> used = usedVertices (mesh);

	    for (size_t set = 0; set < 2; set++) {
		if (!mesh.uv[set].empty () && allIdentical (mesh.uv[set], used, true, false)) {
		    mesh.uv[set].clear ();

		    if (set == 0) {
			mesh.uv[1].clear ();
		    }

		    break;
		}
	    }

	    if (!mesh.normals.empty () && allIdentical (mesh.normals, used, false, true)) {
		mesh.normals.clear ();
	    }

	    // tangents (or bitangents) that are all alike say nothing: both are calculated then
	    if (!mesh.tangents.empty ()
		&& (allIdentical (mesh.tangents, used, true, false)
		    || allIdentical (mesh.bitangents, used, true, false))) {
		mesh.tangents.clear ();
		mesh.bitangents.clear ();
	    }
	}

	const auto identical = [] (const auto& keys) {
	    for (size_t i = 0; i + 1 < keys.size (); i++) {
		if (keys[i].value != keys[i + 1].value) {
		    return false;
		}
	    }

	    return true;
	};
	const auto quatIdentical = [] (const std::vector<QuatKey>& keys) {
	    for (size_t i = 0; i + 1 < keys.size (); i++) {
		const Quat& a = keys[i].value;
		const Quat& b = keys[i + 1].value;

		if (a.x != b.x || a.y != b.y || a.z != b.z || a.w != b.w) {
		    return false;
		}
	    }

	    return true;
	};

	for (Animation& animation : scene.animations) {
	    for (NodeAnimation& channel : animation.channels) {
		if (channel.positions.empty () && channel.rotations.empty () && channel.scalings.empty ()) {
		    continue;
		}

		if (channel.positions.size () > 1 && identical (channel.positions)) {
		    channel.positions.resize (1);
		}

		if (channel.rotations.size () > 1 && quatIdentical (channel.rotations)) {
		    channel.rotations.resize (1);
		}

		if (channel.scalings.size () > 1 && identical (channel.scalings)) {
		    channel.scalings.resize (1);
		}
	    }
	}
    }

    // --- OptimizeMeshes (the unskinned meshes of one node with the same material and layout are one)

    std::tuple<bool, bool, bool, bool, size_t> layoutOf (const Mesh& mesh) {
	return { !mesh.normals.empty (), !mesh.tangents.empty (), !mesh.uv[0].empty (), !mesh.uv[1].empty (),
		 mesh.colors.size () };
    }

    bool canMergeMeshes (const Mesh& ma, const Mesh& mb) {
	return layoutOf (ma) == layoutOf (mb) && ma.material == mb.material && ma.bones.empty () == mb.bones.empty ()
	    && ma.primitiveTypes == mb.primitiveTypes && ma.bones.empty ();
    }

    void appendMesh (Mesh& merged, const Mesh& source) {
	const auto base = static_cast<uint32_t> (merged.positions.size ());

	merged.positions.insert (merged.positions.end (), source.positions.begin (), source.positions.end ());
	merged.normals.insert (merged.normals.end (), source.normals.begin (), source.normals.end ());
	merged.tangents.insert (merged.tangents.end (), source.tangents.begin (), source.tangents.end ());
	merged.bitangents.insert (merged.bitangents.end (), source.bitangents.begin (), source.bitangents.end ());

	for (size_t set = 0; set < 2; set++) {
	    merged.uv[set].insert (merged.uv[set].end (), source.uv[set].begin (), source.uv[set].end ());
	}

	merged.colors.resize (source.colors.size ());

	for (size_t set = 0; set < source.colors.size (); set++) {
	    merged.colors[set].insert (
		merged.colors[set].end (), source.colors[set].begin (), source.colors[set].end ()
	    );
	}

	for (const auto& face : source.faces) {
	    std::vector<uint32_t> shifted = face;

	    for (uint32_t& value : shifted) {
		value += base;
	    }

	    merged.faces.push_back (std::move (shifted));
	}

	merged.hadPolygons = merged.hadPolygons || source.hadPolygons;
    }

    // SceneCombiner::MergeMeshes: the others first, this mesh last
    Mesh mergeMeshes (const Scene& scene, const std::vector<unsigned>& order) {
	Mesh merged;

	// the merged mesh is named by all the names joined with "." and has no blend shapes (MergeMeshes does not copy
	// them)
	std::string joinedName;

	for (size_t k = 0; k < order.size (); k++) {
	    joinedName += scene.meshes[order[k]].name + (k + 1 < order.size () ? "." : "");
	}

	const Mesh& head = scene.meshes[order.front ()];

	merged.name = joinedName;
	merged.material = head.material;
	merged.primitiveTypes = head.primitiveTypes;
	merged.hadPolygons = head.hadPolygons;

	for (const unsigned index : order) {
	    appendMesh (merged, scene.meshes[index]);
	}

	return merged;
    }

    struct MeshOptimizer {
	Scene& scene;
	const std::vector<unsigned>& instances;
	const std::vector<long>& outputOf;
	std::vector<Mesh> output;

	std::vector<unsigned> takeMergeable (Node& node, size_t i) {
	    const unsigned im = node.meshes[i];
	    std::vector<unsigned> mergeList;

	    for (size_t a = i + 1; a < node.meshes.size (); a++) {
		const unsigned am = node.meshes[a];

		if (instances[am] == 1 && canMergeMeshes (scene.meshes[im], scene.meshes[am])) {
		    mergeList.push_back (am);
		    node.meshes[a] = node.meshes.back ();
		    node.meshes.pop_back ();
		    a--;
		}
	    }

	    return mergeList;
	}

	void visit (Node& node) {
	    for (size_t i = 0; i < node.meshes.size (); i++) {
		const unsigned im = node.meshes[i];

		if (instances[im] > 1) {
		    node.meshes[i] = static_cast<unsigned> (outputOf[im]);
		    continue;
		}

		std::vector<unsigned> order = takeMergeable (node, i);

		if (order.empty ()) {
		    output.push_back (scene.meshes[im]);
		} else {
		    order.push_back (im);
		    output.push_back (mergeMeshes (scene, order));
		}

		node.meshes[i] = static_cast<unsigned> (output.size () - 1);
	    }

	    for (auto& child : node.children) {
		visit (*child);
	    }
	}
    };

    void optimizeMeshes (Scene& scene) {
	if (scene.meshes.size () <= 1) {
	    return;
	}

	std::vector<unsigned> instances (scene.meshes.size (), 0);

	countInstances (*scene.root, instances);

	std::vector<Mesh> shared;
	std::vector<long> outputOf (scene.meshes.size (), -1);

	for (size_t i = 0; i < scene.meshes.size (); i++) {
	    if (instances[i] > 1 && outputOf[i] < 0) {
		outputOf[i] = static_cast<long> (shared.size ());
		shared.push_back (scene.meshes[i]);
	    }
	}

	MeshOptimizer optimizer { scene, instances, outputOf, std::move (shared) };

	optimizer.visit (*scene.root);

	if (optimizer.output.empty ()) {
	    throw std::runtime_error ("OptimizeMeshes: No meshes remaining");
	}

	scene.meshes = std::move (optimizer.output);
    }

    // --- the vertex steps: GenSmoothNormals, CalcTangentSpace, JoinIdenticalVertices, LimitBoneWeights,
    // ImproveCacheLocality

    void limitBoneWeights (Mesh& mesh, size_t maxWeights) {
	if (mesh.bones.empty ()) {
	    return;
	}

	struct Weight {
	    size_t bone;
	    float weight;
	};

	std::vector<std::vector<Weight>> perVertex (mesh.positions.size ());
	size_t maxVertexWeights = 0;

	for (size_t b = 0; b < mesh.bones.size (); b++) {
	    for (const VertexWeight& vw : mesh.bones[b].weights) {
		if (perVertex.size () <= vw.vertex) {
		    continue;
		}

		perVertex[vw.vertex].push_back ({ b, vw.weight });
		maxVertexWeights = std::max (maxVertexWeights, perVertex[vw.vertex].size ());
	    }
	}

	if (maxVertexWeights <= maxWeights) {
	    return;
	}

	for (auto& weights : perVertex) {
	    if (weights.size () <= maxWeights) {
		continue;
	    }

	    // descending by weight; Assimp sorts a short array, which the standard library of the original's build does
	    // by insertion
	    std::stable_sort (weights.begin (), weights.end (), [] (const Weight& a, const Weight& b) {
		return a.weight > b.weight;
	    });
	    weights.resize (maxWeights);

	    float sum = 0.0f;

	    for (const Weight& w : weights) {
		sum += w.weight;
	    }

	    if (0.0f != sum) {
		const float invSum = 1.0f / sum;

		for (Weight& w : weights) {
		    w.weight *= invSum;
		}
	    }
	}

	for (Bone& bone : mesh.bones) {
	    bone.weights.clear ();
	}

	for (size_t a = 0; a < perVertex.size (); a++) {
	    for (const Weight& w : perVertex[a]) {
		mesh.bones[w.bone].weights.push_back ({ static_cast<uint32_t> (a), w.weight });
	    }
	}
    }

    void vertexSteps (Mesh& mesh) {
	ObjMesh obj;
	const size_t count = mesh.positions.size ();
	const bool hasNormals = !mesh.normals.empty ();
	const bool hasUv = !mesh.uv[0].empty ();

	obj.polygons = mesh.hadPolygons;

	for (size_t v = 0; v < count; v++) {
	    float vertex[12] = { 0 };

	    vertex[0] = mesh.positions[v][0];
	    vertex[1] = mesh.positions[v][1];
	    vertex[2] = mesh.positions[v][2];

	    if (hasNormals) {
		vertex[3] = mesh.normals[v][0];
		vertex[4] = mesh.normals[v][1];
		vertex[5] = mesh.normals[v][2];
	    }

	    vertex[10] = hasUv ? mesh.uv[0][v][0] : 0.0f;
	    vertex[11] = hasUv ? 1.0f - mesh.uv[0][v][1] : 1.0f;
	    obj.rawV.push_back (hasUv ? mesh.uv[0][v][1] : 0.0f);
	    obj.uv2.push_back (mesh.uv[1].empty () ? 0.0f : mesh.uv[1][v][0]);
	    obj.uv2.push_back (mesh.uv[1].empty () ? 0.0f : mesh.uv[1][v][1]);
	    obj.vertices.insert (obj.vertices.end (), vertex, vertex + 12);
	}

	for (const auto& face : mesh.faces) {
	    obj.indices.insert (obj.indices.end (), face.begin (), face.end ());
	}

	if (mesh.tangents.size () == count && mesh.bitangents.size () == count) {
	    obj.givenTangents = mesh.tangents;
	    obj.givenBitangents = mesh.bitangents;
	}

	for (size_t set = 0; set < mesh.colors.size (); set++) {
	    std::vector<float>& flatSet = set == 0 ? obj.colors : obj.moreColors.emplace_back ();

	    for (const Color& rgba : mesh.colors[set]) {
		flatSet.insert (flatSet.end (), rgba.begin (), rgba.end ());
	    }
	}

	const std::vector<bool> flat (count, !hasNormals);
	const std::vector<bool> textured (count, hasUv);
	std::vector<uint32_t> remap;
	std::vector<std::array<float, 3>> bitangents;

	Parts::finish (obj, flat, textured, &remap, &bitangents, false);

	const size_t kept = obj.vertices.size () / 12;

	mesh.positions.resize (kept);
	mesh.normals.assign (kept, { 0, 0, 0 });
	mesh.tangents.assign (kept, { 0, 0, 0 });
	mesh.bitangents = {};

	for (auto& set : mesh.uv) {
	    set.clear ();
	}

	for (size_t v = 0; v < kept; v++) {
	    const float* vertex = &obj.vertices[v * 12];

	    mesh.positions[v] = { vertex[0], vertex[1], vertex[2] };
	    mesh.normals[v] = { vertex[3], vertex[4], vertex[5] };
	    mesh.tangents[v] = { vertex[6], vertex[7], vertex[8] };
	    mesh.uv[0].push_back ({ vertex[10], obj.rawV[v], 0.0f });

	    if (!obj.uv2.empty ()) {
		mesh.uv[1].push_back ({ obj.uv2[v * 2], obj.uv2[v * 2 + 1], 0.0f });
	    }
	}

	mesh.bitangents = std::move (bitangents);

	for (size_t set = 0; set < mesh.colors.size (); set++) {
	    const std::vector<float>& flatSet = set == 0 ? obj.colors : obj.moreColors[set - 1];

	    mesh.colors[set].resize (kept);

	    for (size_t v = 0; v < kept; v++) {
		std::copy_n (&flatSet[v * 4], 4, mesh.colors[set][v].begin ());
	    }
	}

	if (!hasUv) {
	    mesh.uv[0].clear ();
	}

	// the faces after the join and the cache order
	mesh.faces.clear ();

	for (size_t i = 0; i + 2 < obj.indices.size (); i += 3) {
	    mesh.faces.push_back ({ obj.indices[i], obj.indices[i + 1], obj.indices[i + 2] });
	}

	// bone weights: a weight of a vertex that was joined into an earlier one is dropped, the others get the new
	// index
	std::vector<bool> firstOfGroup (count, false);
	std::vector<bool> taken (kept, false);

	for (size_t v = 0; v < count; v++) {
	    if (remap[v] != Parts::UNUSED_VERTEX && !taken[remap[v]]) {
		taken[remap[v]] = true;
		firstOfGroup[v] = true;
	    }
	}

	// the blend shape targets follow the join: the first vertex of a group gives its position and normal
	for (AnimMesh& anim : mesh.animMeshes) {
	    std::vector<Vec3> positions (kept), normals (anim.normals.empty () ? 0 : kept);

	    for (size_t v = 0; v < count; v++) {
		if (firstOfGroup[v]) {
		    positions[remap[v]] = anim.positions[v];

		    if (!anim.normals.empty ()) {
			normals[remap[v]] = anim.normals[v];
		    }
		}
	    }

	    anim.positions = std::move (positions);
	    anim.normals = std::move (normals);
	}

	for (Bone& bone : mesh.bones) {
	    std::vector<VertexWeight> weights;

	    for (const VertexWeight& w : bone.weights) {
		if (w.vertex < count && firstOfGroup[w.vertex]) {
		    weights.push_back ({ remap[w.vertex], w.weight });
		}
	    }

	    if (!weights.empty ()) {
		bone.weights = std::move (weights);
	    }
	}

	limitBoneWeights (mesh, 4);
    }
}

void postProcess (Scene& scene) {
    preprocessScene (scene);

    // the order of Assimp's registry for flags 0x2629A4B: RemoveRedundantMaterials, OptimizeGraph, Triangulate,
    // SortByPType, FindInvalidData, OptimizeMeshes, SplitByBoneCount, then the vertex steps
    removeRedundantMaterials (scene);
    optimizeGraph (scene);
    triangulate (scene);
    sortByPrimitiveType (scene);
    findInvalidData (scene);
    optimizeMeshes (scene);

    for (const Mesh& mesh : scene.meshes) {
	if (mesh.bones.size () > 128) {
	    throw std::runtime_error (
		"a mesh of the FBX model has more than 128 bones: SplitByBoneCount is not ported"
	    );
	}
    }

    for (Mesh& mesh : scene.meshes) {
	vertexSteps (mesh);
    }
}
}
