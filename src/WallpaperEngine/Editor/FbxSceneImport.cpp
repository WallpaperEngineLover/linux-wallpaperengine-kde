#include "AssimpScene.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

#include "FbxLayer.h"
#include "FbxModel.h"
#include "FbxTree.h"

namespace WallpaperEngine::Editor::Assimp {
namespace {
    using FbxNode = Fbx::Node;

    using Fbx::Link;

    // far more than a rig has, and less than the call stack holds
    constexpr int MOST_NESTED_MODELS = 1000;
    constexpr size_t MOST_NODES = 250000;
    constexpr size_t MOST_ROTATION_KEYS = 1000000;

    // an array of numbers of a record (the first property), as floats the way Assimp's ParseVectorDataArray makes them
    std::vector<float> floatsOf (const FbxNode* record) {
	std::vector<float> out;

	if (record == nullptr || record->properties.empty ()) {
	    return out;
	}

	for (const double v : record->properties[0].array) {
	    out.push_back (static_cast<float> (v));
	}

	return out;
    }

    // FileGlobalSettings::FrameRate
    double frameRateToDouble (int mode, double custom) {
	switch (mode) {
	    case 0:
		return 1.0;
	    case 1:
		return 120.0;
	    case 2:
		return 100.0;
	    case 3:
		return 60.0;
	    case 4:
		return 50.0;
	    case 5:
		return 48.0;
	    case 6:
	    case 7:
		return 30.0;
	    case 8:
	    case 9:
		return 29.9700262;
	    case 10:
		return 25.0;
	    case 11:
		return 24.0;
	    case 12:
		return 1000.0;
	    case 13:
		return 23.976;
	    case 14:
		return custom;
	    default:
		return -1.0;
	}
    }

    struct Curve {
	std::vector<int64_t> keys;
	std::vector<float> values;
    };

    struct CurveNode {
	int64_t id = 0;
	int64_t target = 0;
	std::string property;
	std::map<std::string, Curve> curves;
	std::array<double, 3> defaults { 0, 0, 0 };
    };

    struct KeyList {
	std::vector<int64_t> keys;
	std::vector<float> values;
	unsigned component = 0;
    };

    int componentOfCurve (const std::string& name) {
	return name == "d|X" ? 0 : name == "d|Y" ? 1 : name == "d|Z" ? 2 : -1;
    }

    class Importer {
    public:
	explicit Importer (const std::string& fbx) : roots (Fbx::parseTree (fbx)), doc (Fbx::indexObjects (roots)) {
	    for (const FbxNode& object : doc.objects->children) {
		if (!object.properties.empty () && object.name == "AnimationStack") {
		    stacks.push_back (object.properties[0].integer);
		}
	    }

	    for (size_t i = 0; i < doc.links.size (); i++) {
		linksBySource[doc.links[i].source].push_back (i);
	    }

	    int timeMode = 0;
	    double custom = -1.0;

	    if (const FbxNode* settings = doc.settings; settings != nullptr) {
		timeMode = Fbx::integerProperty (*settings, "TimeMode", 0);

		if (const FbxNode* p = Fbx::findProperty (*settings, "CustomFrameRate");
		    p != nullptr && p->properties.size () >= 5) {
		    custom = static_cast<float> (p->properties[4].number);
		}
	    }

	    fps = frameRateToDouble (timeMode, custom);
	}

	Scene run () {
	    convertAnimations ();

	    scene.root = std::make_unique<Assimp::Node> ();
	    scene.root->name = "RootNode";
	    convertNodes (0, scene.root.get (), 0);

	    for (Animation& animation : animations) {
		scene.animations.push_back (std::move (animation));
	    }

	    return std::move (scene);
	}

	bool hasAnimation () {
	    convertAnimations ();

	    return !animations.empty ();
	}

    private:
	std::vector<FbxNode> roots;
	Fbx::ObjectIndex doc;
	std::map<int64_t, std::vector<size_t>> linksBySource;
	std::vector<int64_t> stacks;
	double fps = 0.0;
	Scene scene;
	std::vector<Animation> animations;
	bool animationsDone = false;
	size_t nodesMade = 0;
	std::map<int64_t, std::vector<unsigned>> convertedMeshes;
	std::map<int64_t, unsigned> convertedMaterials;
	std::set<int64_t> convertedVideos;
	int defaultMaterial = -1;

	[[nodiscard]] const FbxNode* object (int64_t id) const {
	    const auto found = doc.byId.find (id);

	    return found == doc.byId.end () ? nullptr : found->second;
	}

	[[nodiscard]] std::string nameOf (int64_t id) const {
	    const FbxNode* record = object (id);

	    return record == nullptr ? std::string () : Fbx::objectName (*record);
	}

	std::vector<const Link*> byDestination (int64_t id, const char* kind) const {
	    std::vector<const Link*> out;

	    for (const Link& link : doc.linksTo (id)) {
		const FbxNode* other = object (link.source);

		if (other != nullptr && other->name == kind) {
		    out.push_back (&link);
		}
	    }

	    return out;
	}

	[[nodiscard]] std::vector<const Link*> bySource (int64_t id) const {
	    std::vector<const Link*> out;
	    const auto found = linksBySource.find (id);

	    if (found == linksBySource.end ()) {
		return out;
	    }

	    for (const size_t index : found->second) {
		const Link& link = doc.links[index];

		if (object (link.destination) != nullptr) {
		    out.push_back (&link);
		}
	    }

	    return out;
	}

	void convertNodes (int64_t id, Assimp::Node* parent, int depth) {
	    if (depth > MOST_NESTED_MODELS) {
		throw std::runtime_error ("the models of the FBX file hang on each other in a circle or too deep");
	    }

	    for (const Link* link : byDestination (id, "Model")) {
		if (!link->property.empty ()) {
		    continue;
		}

		if (++nodesMade > MOST_NODES) {
		    throw std::runtime_error ("the FBX file has too many nodes");
		}

		const FbxNode* model = object (link->source);

		if (model->properties.size () > 2
		    && (model->properties[2].text == "IKEffector" || model->properties[2].text == "FKEffector")) {
		    continue;
		}

		auto node = std::make_unique<Assimp::Node> ();

		node->name = Fbx::objectName (*model);
		node->transform = Fbx::localMatrix (*model);
		node->parent = parent;

		Assimp::Node* raw = node.get ();

		parent->children.push_back (std::move (node));

		for (const Link* attribute : byDestination (link->source, "NodeAttribute")) {
		    const FbxNode* record = object (attribute->source);

		    if (record->properties.size () > 2
			&& (record->properties[2].text == "Light" || record->properties[2].text == "Camera")) {
			scene.lightAndCameraNames.push_back (raw->name);
		    }
		}

		convertModel (link->source, *raw);
		convertNodes (link->source, raw, depth + 1);
	    }
	}

	void convertModel (int64_t modelId, Assimp::Node& node) {
	    const FbxNode* model = object (modelId);
	    std::vector<const FbxNode*> materialRecords;
	    std::vector<int64_t> materialIds;

	    for (const Link* link : byDestination (modelId, "Material")) {
		materialRecords.push_back (object (link->source));
		materialIds.push_back (link->source);
	    }

	    for (const Link* link : byDestination (modelId, "Geometry")) {
		const FbxNode* geometry = object (link->source);

		if (geometry->properties.size () < 3 || geometry->properties[2].text != "Mesh") {
		    continue;
		}

		const auto known = convertedMeshes.find (link->source);

		if (known != convertedMeshes.end ()) {
		    node.meshes.insert (node.meshes.end (), known->second.begin (), known->second.end ());
		    continue;
		}

		std::vector<unsigned> made = convertMesh (link->source, *geometry, *model, materialIds);

		convertedMeshes[link->source] = made;
		node.meshes.insert (node.meshes.end (), made.begin (), made.end ());
	    }
	}

	struct Geometry {
	    std::vector<Vec3> positions;
	    std::vector<Vec3> normals;
	    std::vector<Vec3> tangents;
	    std::vector<Vec3> binormals;
	    std::array<std::vector<Vec3>, 2> uv;
	    std::vector<std::vector<Color>> colors;
	    std::vector<unsigned> faceSizes;
	    std::vector<int> materialIndices;
	    std::vector<unsigned> controlPoints;
	    std::vector<std::vector<unsigned>> outputOf;
	};

	using Layer = Fbx::Layer;

	struct GeometryLayers {
	    Layer normals;
	    Layer tangents;
	    Layer binormals;
	    Layer uv0;
	    Layer uv1;
	    Layer materials;
	    std::vector<Layer> colors;
	};

	static GeometryLayers layersOf (const FbxNode& geometry) {
	    const Layer uv = Fbx::vertexLayer (geometry, "LayerElementUV", "UV", "UVIndex", 2);

	    return { Fbx::vertexLayer (geometry, "LayerElementNormal", "Normals", "NormalsIndex", 3),
		     Fbx::tangentLayer (geometry, "LayerElementTangent", "Tangent"),
		     Fbx::tangentLayer (geometry, "LayerElementBinormal", "Binormal"),
		     uv,
		     uv.values != nullptr ? Fbx::vertexLayer (geometry, "LayerElementUV", "UV", "UVIndex", 2, 1)
					  : Layer {},
		     Fbx::layerOf (geometry, "LayerElementMaterial", "Materials", nullptr),
		     Fbx::colorLayers (geometry) };
	}

	static void appendNormal (Geometry& out, const Layer& normals, long n) {
	    if (n >= 0 && static_cast<size_t> (n) * 3 + 2 < normals.values->size ()) {
		out.normals.push_back (
		    { static_cast<float> ((*normals.values)[static_cast<size_t> (n) * 3]),
		      static_cast<float> ((*normals.values)[static_cast<size_t> (n) * 3 + 1]),
		      static_cast<float> ((*normals.values)[static_cast<size_t> (n) * 3 + 2]) }
		);
	    } else {
		out.normals.push_back ({ 0.0f, 0.0f, 0.0f });
	    }
	}

	static void appendUv (Geometry& out, const Layer& layer, size_t set, long u) {
	    if (u >= 0 && static_cast<size_t> (u) * 2 + 1 < layer.values->size ()) {
		out.uv[set].push_back (
		    { static_cast<float> ((*layer.values)[static_cast<size_t> (u) * 2]),
		      static_cast<float> ((*layer.values)[static_cast<size_t> (u) * 2 + 1]), 0.0f }
		);
	    } else {
		out.uv[set].push_back ({ 0.0f, 0.0f, 0.0f });
	    }
	}

	// a corner without a colour is black and clear. The converter drops a mesh whose colour index points past the
	// values, here such a corner is white
	static void appendColor (std::vector<Color>& out, const Layer& layer, long c) {
	    if (c < 0) {
		out.push_back ({ 0.0f, 0.0f, 0.0f, 0.0f });
		return;
	    }

	    const size_t at = static_cast<size_t> (c) * 4;

	    if (at + 3 >= layer.values->size ()) {
		out.push_back ({ 1.0f, 1.0f, 1.0f, 1.0f });
		return;
	    }

	    Color& rgba = out.emplace_back ();

	    for (size_t i = 0; i < 4; i++) {
		rgba[i] = static_cast<float> ((*layer.values)[at + i]);
	    }
	}

	static void appendCorner (
	    Geometry& out, const GeometryLayers& layers, const std::vector<float>& coordinates, size_t vertex,
	    size_t atCorner
	) {
	    out.outputOf[vertex].push_back (static_cast<unsigned> (out.positions.size ()));
	    out.controlPoints.push_back (static_cast<unsigned> (vertex));
	    out.positions.push_back (
		{ coordinates[vertex * 3], coordinates[vertex * 3 + 1], coordinates[vertex * 3 + 2] }
	    );

	    if (layers.normals.values != nullptr) {
		appendNormal (out, layers.normals, Fbx::slotOf (layers.normals, atCorner, vertex));
	    }

	    if (layers.tangents.values != nullptr) {
		out.tangents.push_back (
		    Fbx::vectorAt (layers.tangents, Fbx::slotOf (layers.tangents, atCorner, vertex))
		);
	    }

	    if (layers.binormals.values != nullptr) {
		out.binormals.push_back (
		    Fbx::vectorAt (layers.binormals, Fbx::slotOf (layers.binormals, atCorner, vertex))
		);
	    }

	    const Layer* sets[2] = { &layers.uv0, &layers.uv1 };

	    for (size_t set = 0; set < 2; set++) {
		if (sets[set]->values != nullptr) {
		    appendUv (out, *sets[set], set, Fbx::slotOf (*sets[set], atCorner, vertex));
		}
	    }

	    for (size_t set = 0; set < layers.colors.size (); set++) {
		appendColor (out.colors[set], layers.colors[set], Fbx::slotOf (layers.colors[set], atCorner, vertex));
	    }
	}

	static int materialOf (const Layer& materials, size_t polygon) {
	    if (materials.values == nullptr) {
		return -1;
	    }

	    // the converter wants one number here, a longer list means the model's first material
	    if (materials.mapping == "AllSame" && !materials.values->empty ()) {
		return materials.values->size () > 1 ? 0 : static_cast<int> ((*materials.values)[0]);
	    }

	    if (materials.mapping == "ByPolygon") {
		return polygon < materials.values->size () ? static_cast<int> ((*materials.values)[polygon]) : 0;
	    }

	    return -1;
	}

	[[nodiscard]] static Geometry readGeometry (const FbxNode& geometry) {
	    Geometry out;
	    const FbxNode* vertices = geometry.child ("Vertices");
	    const FbxNode* indices = geometry.child ("PolygonVertexIndex");

	    if (vertices == nullptr || indices == nullptr || vertices->properties.empty ()
		|| indices->properties.empty ()) {
		return out;
	    }

	    const std::vector<float> coordinates = floatsOf (vertices);
	    const auto& polygonIndex = indices->properties[0].array;
	    const GeometryLayers layers = layersOf (geometry);
	    const size_t controlPoints = coordinates.size () / 3;

	    out.outputOf.resize (controlPoints);
	    out.colors.resize (layers.colors.size ());

	    size_t corner = 0, polygon = 0;
	    std::vector<size_t> current;

	    for (size_t i = 0; i < polygonIndex.size (); i++) {
		const long raw = static_cast<long> (polygonIndex[i]);

		current.push_back (i);

		if (raw >= 0) {
		    continue;
		}

		for (const size_t k : current) {
		    const long code = static_cast<long> (polygonIndex[k]);
		    const auto vertex = static_cast<size_t> (code < 0 ? ~code : code);

		    if (vertex >= controlPoints) {
			throw std::runtime_error ("a polygon of the FBX file names a vertex that is not there");
		    }

		    appendCorner (out, layers, coordinates, vertex, corner + (k - current.front ()));
		}

		out.faceSizes.push_back (static_cast<unsigned> (current.size ()));
		out.materialIndices.push_back (materialOf (layers.materials, polygon));
		corner += current.size ();
		polygon++;
		current.clear ();
	    }

	    return out;
	}

	// of a mesh with several skins the last one counts
	[[nodiscard]] std::vector<int64_t> skinClustersOf (int64_t geometryId) const {
	    std::vector<int64_t> clusters;

	    for (const Link* link : byDestination (geometryId, "Deformer")) {
		const FbxNode* deformer = object (link->source);

		if (deformer->properties.size () > 2 && deformer->properties[2].text == "Skin") {
		    clusters.clear ();

		    for (const Link* inner : byDestination (link->source, "Deformer")) {
			const FbxNode* cluster = object (inner->source);

			if (cluster->properties.size () > 2 && cluster->properties[2].text == "Cluster") {
			    clusters.push_back (inner->source);
			}
		    }
		}
	    }

	    return clusters;
	}

	std::vector<unsigned> convertMesh (
	    int64_t geometryId, const FbxNode& record, const FbxNode& model, const std::vector<int64_t>& materialIds
	) {
	    Geometry geometry = readGeometry (record);

	    if (geometry.positions.empty () || geometry.faceSizes.empty ()) {
		return {};
	    }

	    const std::vector<int64_t> clusters = skinClustersOf (geometryId);
	    const std::vector<int64_t> shapeChannels = blendShapeChannelsOf (geometryId);

	    std::vector<unsigned> made;
	    std::set<int> had;
	    bool multiple = false;

	    for (const int index : geometry.materialIndices) {
		if (index != geometry.materialIndices.front ()) {
		    multiple = true;
		}
	    }

	    if (!multiple) {
		made.push_back (makeMesh (
		    geometry, record, model, materialIds, geometry.materialIndices.front (), false, clusters,
		    shapeChannels
		));
	    } else {
		for (const int index : geometry.materialIndices) {
		    if (had.insert (index).second) {
			made.push_back (
			    makeMesh (geometry, record, model, materialIds, index, true, clusters, shapeChannels)
			);
		    }
		}
	    }

	    return made;
	}

	static unsigned primitiveFor (unsigned corners) {
	    switch (corners) {
		case 1:
		    return PointPrimitive;
		case 2:
		    return LinePrimitive;
		case 3:
		    return TrianglePrimitive;
		default:
		    return PolygonPrimitive;
	    }
	}

	static void appendFace (
	    Mesh& mesh, const Geometry& geometry, unsigned count, unsigned& cursor, unsigned& inputCursor,
	    std::vector<unsigned>& input
	) {
	    std::vector<uint32_t> face;

	    for (unsigned i = 0; i < count; i++, cursor++, inputCursor++) {
		face.push_back (cursor);
		input.push_back (inputCursor);
		mesh.positions.push_back (geometry.positions[inputCursor]);

		if (!geometry.normals.empty ()) {
		    mesh.normals.push_back (geometry.normals[inputCursor]);
		}

		if (!geometry.tangents.empty ()) {
		    mesh.tangents.push_back (geometry.tangents[inputCursor]);
		}

		if (!geometry.binormals.empty ()) {
		    mesh.bitangents.push_back (geometry.binormals[inputCursor]);
		}

		for (size_t set = 0; set < 2; set++) {
		    if (!geometry.uv[set].empty ()) {
			mesh.uv[set].push_back (geometry.uv[set][inputCursor]);
		    }
		}

		mesh.colors.resize (geometry.colors.size ());

		for (size_t set = 0; set < geometry.colors.size (); set++) {
		    mesh.colors[set].push_back (geometry.colors[set][inputCursor]);
		}
	    }

	    mesh.primitiveTypes |= primitiveFor (count);
	    mesh.faces.push_back (std::move (face));
	}

	// the converter keeps file tangents only with a bitangent for each: the file's binormals, else normal x tangent
	static void completeTangents (Mesh& mesh) {
	    if (mesh.tangents.empty ()) {
		mesh.bitangents.clear ();
		return;
	    }

	    if (!mesh.bitangents.empty ()) {
		return;
	    }

	    if (mesh.normals.empty ()) {
		mesh.tangents.clear ();
		return;
	    }

	    for (size_t v = 0; v < mesh.tangents.size (); v++) {
		const Vec3& n = mesh.normals[v];
		const Vec3& t = mesh.tangents[v];

		mesh.bitangents.push_back (
		    { n[1] * t[2] - n[2] * t[1], n[2] * t[0] - n[0] * t[2], n[0] * t[1] - n[1] * t[0] }
		);
	    }
	}

	// ConvertMeshSingleMaterial (`split` false: every face) and ConvertMeshMultiMaterial (the faces of one
	// material)
	unsigned makeMesh (
	    const Geometry& geometry, const FbxNode& record, const FbxNode&, const std::vector<int64_t>& materialIds,
	    int material, bool split, const std::vector<int64_t>& clusters, const std::vector<int64_t>& shapeChannels
	) {
	    Mesh mesh;

	    mesh.name = Fbx::objectName (record);

	    std::vector<unsigned> input;
	    unsigned cursor = 0, inputCursor = 0;

	    for (size_t f = 0; f < geometry.faceSizes.size (); f++) {
		const unsigned count = geometry.faceSizes[f];

		if (split && geometry.materialIndices[f] != material) {
		    inputCursor += count;
		    continue;
		}

		appendFace (mesh, geometry, count, cursor, inputCursor, input);
	    }

	    completeTangents (mesh);

	    mesh.material = materialIndexFor (materialIds, material);

	    if (!clusters.empty ()) {
		convertWeights (mesh, geometry, clusters, input, split);
	    }

	    if (!shapeChannels.empty ()) {
		convertBlendShapes (mesh, geometry, shapeChannels, input, split);
	    }

	    scene.meshes.push_back (std::move (mesh));

	    return static_cast<unsigned> (scene.meshes.size () - 1);
	}

	// the BlendShapeChannel deformers of the geometry's BlendShape deformers, in the order of the file (Assimp
	// keeps them in an unordered_set of pointers, whose order depends on the heap addresses of the original's run)
	[[nodiscard]] std::vector<int64_t> blendShapeChannelsOf (int64_t geometryId) const {
	    std::vector<int64_t> channels;

	    for (const Link* link : byDestination (geometryId, "Deformer")) {
		const FbxNode* deformer = object (link->source);

		if (deformer->properties.size () > 2 && deformer->properties[2].text == "BlendShape") {
		    for (const int64_t channel : channelsOfBlendShape (link->source)) {
			channels.push_back (channel);
		    }
		}
	    }

	    return channels;
	}

	[[nodiscard]] std::vector<int64_t> channelsOfBlendShape (int64_t blendShapeId) const {
	    std::vector<int64_t> channels;

	    for (const Link* inner : byDestination (blendShapeId, "Deformer")) {
		const FbxNode* channel = object (inner->source);

		if (channel->properties.size () > 2 && channel->properties[2].text == "BlendShapeChannel") {
		    channels.push_back (inner->source);
		}
	    }

	    return channels;
	}

	// the shapes of a channel; one without its three lists does not exist for the converter
	[[nodiscard]] std::vector<const FbxNode*> shapesOf (int64_t channelId) const {
	    std::vector<const FbxNode*> shapes;

	    for (const Link* link : byDestination (channelId, "Geometry")) {
		const FbxNode* shape = object (link->source);
		const auto has = [shape] (const char* name) {
		    const FbxNode* list = shape->child (name);

		    return list != nullptr && !list->properties.empty ();
		};

		if (shape->properties.size () > 2 && shape->properties[2].text == "Shape" && has ("Indexes")
		    && has ("Vertices") && has ("Normals")) {
		    shapes.push_back (shape);
		}
	    }

	    return shapes;
	}

	// FBXConverter::FixAnimMeshName
	static std::string fixAnimMeshName (const std::string& name) {
	    if (!name.empty ()) {
		const size_t at = name.find_first_of ("::");

		if (at != std::string::npos && at + 2 < name.size ()) {
		    return name.substr (at + 2);
		}
	    }

	    return name.empty () ? std::string ("AnimMesh") : name;
	}

	static void normalizeSafe (Vec3& v) {
	    const float length = std::sqrt (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

	    if (length > 0.0f) {
		const float inverse = 1.0f / length;

		v = { v[0] * inverse, v[1] * inverse, v[2] * inverse };
	    }
	}

	// the aiAnimMesh of every shape of every channel: the mesh's vertices with the shape's offsets added (to every
	// output vertex of a control point), normals added and normalised when the mesh has them
	void convertBlendShapes (
	    Mesh& mesh, const Geometry& geometry, const std::vector<int64_t>& channels,
	    const std::vector<unsigned>& input, bool split
	) {
	    std::map<unsigned, unsigned> translate;

	    for (size_t i = 0; i < input.size (); i++) {
		translate[input[i]] = static_cast<unsigned> (i);
	    }

	    for (const int64_t channelId : channels) {
		const std::vector<const FbxNode*> shapes = shapesOf (channelId);
		const FbxNode& channel = *object (channelId);
		const FbxNode* percent = channel.child ("DeformPercent");
		const float deformPercent = percent != nullptr && !percent->properties.empty ()
		    ? static_cast<float> (percent->properties[0].number)
		    : 0.0f;

		for (const FbxNode* record : shapes) {
		    const FbxNode& shape = *record;
		    const auto& list = shape.child ("Indexes")->properties[0].array;
		    const auto& offsets = shape.child ("Vertices")->properties[0].array;
		    const auto& deltaNormals = shape.child ("Normals")->properties[0].array;

		    if (offsets.size () < list.size () * 3 || deltaNormals.size () < list.size () * 3) {
			throw std::runtime_error ("a blend shape of the FBX file has fewer vertices than indexes");
		    }

		    AnimMesh anim;

		    anim.positions = mesh.positions;
		    anim.normals = mesh.normals;

		    for (size_t j = 0; j < list.size (); j++) {
			const auto controlPoint = static_cast<size_t> (list[j]);

			if (controlPoint >= geometry.outputOf.size ()) {
			    continue;
			}

			const Vec3 delta
			    = { static_cast<float> (offsets[j * 3]), static_cast<float> (offsets[j * 3 + 1]),
				static_cast<float> (offsets[j * 3 + 2]) };
			const Vec3 normal
			    = { static_cast<float> (deltaNormals[j * 3]), static_cast<float> (deltaNormals[j * 3 + 1]),
				static_cast<float> (deltaNormals[j * 3 + 2]) };

			for (const unsigned out : geometry.outputOf[controlPoint]) {
			    unsigned index = out;

			    if (split) {
				const auto found = translate.find (out);

				if (found == translate.end ()) {
				    continue;
				}

				index = found->second;
			    }

			    for (size_t axis = 0; axis < 3; axis++) {
				anim.positions[index][axis] += delta[axis];
			    }

			    if (!anim.normals.empty ()) {
				for (size_t axis = 0; axis < 3; axis++) {
				    anim.normals[index][axis] += normal[axis];
				}

				normalizeSafe (anim.normals[index]);
			    }
			}
		    }

		    const std::string shapeName = fixAnimMeshName (Fbx::objectName (shape));

		    if (split) {
			anim.name = shapeName;
		    } else {
			std::string channelName = fixAnimMeshName (Fbx::objectName (channel));

			if (channelName.empty ()) {
			    channelName = shapeName;
			} else if (channelName.find ('.') == std::string::npos) {
			    channelName += "." + shapeName;
			}

			anim.name = channelName;
		    }

		    anim.weight = shapes.size () > 1 ? deformPercent / 100.0f : 1.0f;
		    mesh.animMeshes.push_back (std::move (anim));
		}
	    }
	}

	// ConvertWeights / ConvertCluster. `input` maps the output vertices of this mesh to the geometry's (all of them
	// when not split)
	void convertWeights (
	    Mesh& mesh, const Geometry& geometry, const std::vector<int64_t>& clusters,
	    const std::vector<unsigned>& input, bool
	) {
	    std::map<unsigned, unsigned> translate;

	    for (size_t i = 0; i < input.size (); i++) {
		translate[input[i]] = static_cast<unsigned> (i);
	    }

	    std::map<std::string, size_t> boneMap;

	    for (const int64_t clusterId : clusters) {
		const FbxNode& cluster = *object (clusterId);
		const std::vector<float> weights = floatsOf (cluster.child ("Weights"));
		const std::vector<const Link*> targets = byDestination (clusterId, "Model");

		// the converter leaves out a cluster whose bone is not in the file
		if (targets.empty ()) {
		    continue;
		}

		const std::string deformerName = nameOf (targets.front ()->source);

		if (boneMap.count (deformerName)) {
		    continue;
		}

		Bone bone;

		bone.name = deformerName;

		// the offset matrix of the original's Assimp is the cluster's TransformLink, read by ReadMatrix (a1 ..
		// d4 in the file's order, then transposed); checked against assimp-vc143-mt64.dll with non-identity
		// Transform and TransformLink
		const std::vector<float> matrix = floatsOf (cluster.child ("TransformLink"));

		if (matrix.size () == 16) {
		    for (size_t row = 0; row < 4; row++) {
			for (size_t column = 0; column < 4; column++) {
			    bone.offset[row * 4 + column] = matrix[column * 4 + row];
			}
		    }
		}

		static const std::vector<double> none;
		const FbxNode* indexNode = cluster.child ("Indexes");
		const auto& rawIndexes
		    = indexNode != nullptr && !indexNode->properties.empty () ? indexNode->properties[0].array : none;

		for (size_t i = 0; i < rawIndexes.size () && i < weights.size (); i++) {
		    const auto controlPoint = static_cast<size_t> (rawIndexes[i]);

		    if (controlPoint >= geometry.outputOf.size ()) {
			continue;
		    }

		    for (const unsigned out : geometry.outputOf[controlPoint]) {
			const auto found = translate.find (out);

			if (found != translate.end ()) {
			    bone.weights.push_back ({ found->second, weights[i] });
			}
		    }
		}

		boneMap[deformerName] = mesh.bones.size ();
		mesh.bones.push_back (std::move (bone));
	    }
	}

	unsigned defaultMaterialIndex () {
	    if (defaultMaterial < 0) {
		Material material;

		material.name = material.content = "DefaultMaterial";
		scene.materials.push_back (material);
		defaultMaterial = static_cast<int> (scene.materials.size () - 1);
	    }

	    return static_cast<unsigned> (defaultMaterial);
	}

	unsigned materialIndexFor (const std::vector<int64_t>& materialIds, int index) {
	    if (index < 0 || static_cast<size_t> (index) >= materialIds.size ()) {
		return defaultMaterialIndex ();
	    }

	    const int64_t id = materialIds[static_cast<size_t> (index)];
	    const auto known = convertedMaterials.find (id);

	    if (known != convertedMaterials.end ()) {
		return known->second;
	    }

	    Material material;

	    material.name = nameOf (id);
	    material.texture = Fbx::materialTexture (doc, id);
	    material.normalTexture
		= Fbx::texturePath (doc, id, { "NormalMap", "Maya|NormalTexture" }).value_or (std::string ());
	    material.content = Fbx::materialContent (doc, id);
	    scene.materials.push_back (material);
	    convertedMaterials[id] = static_cast<unsigned> (scene.materials.size () - 1);
	    convertEmbeddedTextures (id);

	    return convertedMaterials[id];
	}

	// FBXConverter::SetTextureProperties for the material's plain textures: each texture property in this order,
	// a texture whose Video has content becomes the next scene texture the first time it is met (layered textures
	// and 3ds Max's glossiness pair are not followed)
	void convertEmbeddedTextures (int64_t materialId) {
	    static const char* const order[] = {
		"DiffuseColor",
		"AmbientColor",
		"EmissiveColor",
		"SpecularColor",
		"SpecularFactor",
		"TransparentColor",
		"ReflectionColor",
		"DisplacementColor",
		"NormalMap",
		"Bump",
		"ShininessExponent",
		"TransparencyFactor",
		"EmissiveFactor",
		"ReflectionFactor",
		"Maya|DiffuseTexture",
		"Maya|NormalTexture",
		"Maya|SpecularTexture",
		"Maya|FalloffTexture",
		"Maya|ReflectionMapTexture",
		"Maya|baseColor",
		"Maya|normalCamera",
		"Maya|emissionColor",
		"Maya|metalness",
		"Maya|diffuseRoughness",
		"Maya|TEX_color_map",
		"Maya|TEX_normal_map",
		"Maya|TEX_emissive_map",
		"Maya|TEX_metallic_map",
		"Maya|TEX_roughness_map",
		"Maya|TEX_ao_map",
		"3dsMax|Parameters|base_color_map",
		"3dsMax|Parameters|bump_map",
		"3dsMax|Parameters|emission_map",
		"3dsMax|Parameters|metalness_map",
		"3dsMax|Parameters|roughness_map",
		"3dsMax|main|base_color_map",
		"3dsMax|main|norm_map",
		"3dsMax|main|emit_color_map",
		"3dsMax|main|ao_map",
		"3dsMax|main|opacity_map",
		"3dsMax|main|metalness_map",
		"3dsMax|main|specular_map",
	    };
	    std::map<std::string, int64_t> textureOfProperty;

	    for (const Link& link : doc.linksTo (materialId)) {
		const FbxNode* source = object (link.source);

		if (!link.property.empty () && source != nullptr && source->name == "Texture") {
		    textureOfProperty[link.property] = link.source;
		}
	    }

	    for (const char* property : order) {
		const auto found = textureOfProperty.find (property);

		if (found != textureOfProperty.end ()) {
		    convertVideoOf (found->second);
		}
	    }
	}

	void convertVideoOf (int64_t textureId) {
	    int64_t videoId = 0;
	    const FbxNode* video = nullptr;

	    for (const Link& link : doc.linksTo (textureId)) {
		const FbxNode* source = object (link.source);

		if (source != nullptr && source->name == "Video") {
		    videoId = link.source;
		    video = source;
		}
	    }

	    if (video == nullptr || convertedVideos.contains (videoId)) {
		return;
	    }

	    std::vector<uint8_t> content = videoContent (*video);

	    if (content.empty ()) {
		return;
	    }

	    std::string fileName;

	    for (const char* key : { "RelativeFilename", "FileName", "Filename" }) {
		const FbxNode* file = video->child (key);

		if (file != nullptr && !file->properties.empty () && !file->properties[0].text.empty ()) {
		    fileName = file->properties[0].text;
		    break;
		}
	    }

	    convertedVideos.insert (videoId);
	    scene.textures.push_back ({ fileName, std::move (content) });
	}

	// a binary file's raw bytes, an ASCII file's base64 strings decoded one after the other
	static std::vector<uint8_t> videoContent (const FbxNode& video) {
	    const FbxNode* content = video.child ("Content");
	    std::vector<uint8_t> out;

	    if (content == nullptr) {
		return out;
	    }

	    for (const Fbx::Property& property : content->properties) {
		if (property.kind == 'R') {
		    return { property.text.begin (), property.text.end () };
		}

		if (property.kind == 'S') {
		    const std::vector<uint8_t> decoded = decodeBase64 (property.text);

		    out.insert (out.end (), decoded.begin (), decoded.end ());
		}
	    }

	    return out;
	}

	static std::vector<uint8_t> decodeBase64 (const std::string& text) {
	    std::vector<uint8_t> out;
	    uint32_t bits = 0;
	    int count = 0;

	    for (const char c : text) {
		int value = -1;

		if (c >= 'A' && c <= 'Z') {
		    value = c - 'A';
		} else if (c >= 'a' && c <= 'z') {
		    value = c - 'a' + 26;
		} else if (c >= '0' && c <= '9') {
		    value = c - '0' + 52;
		} else if (c == '+') {
		    value = 62;
		} else if (c == '/') {
		    value = 63;
		}

		if (value < 0) {
		    continue;
		}

		bits = bits << 6 | static_cast<uint32_t> (value);
		count += 6;

		if (count >= 8) {
		    count -= 8;
		    out.push_back (static_cast<uint8_t> (bits >> count));
		}
	    }

	    return out;
	}

	static bool isTransformProperty (const std::string& property) {
	    return property == "Lcl Scaling" || property == "Lcl Rotation" || property == "Lcl Translation";
	}

	void convertAnimations () {
	    if (animationsDone) {
		return;
	    }

	    animationsDone = true;

	    for (const int64_t stackId : stacks) {
		convertStack (stackId);
	    }
	}

	[[nodiscard]] CurveNode curveNodeOf (int64_t id) const {
	    CurveNode node;
	    const FbxNode& record = *object (id);

	    node.id = id;

	    for (const Link* link : bySource (id)) {
		const FbxNode* target = object (link->destination);

		if (target == nullptr
		    || (target->name != "Model" && target->name != "NodeAttribute" && target->name != "Deformer")) {
		    continue;
		}

		if (link->property.empty ()) {
		    continue;
		}

		node.target = link->destination;
		node.property = link->property;
		break;
	    }

	    for (const Link* link : byDestination (id, "AnimationCurve")) {
		if (link->property.empty ()) {
		    continue;
		}

		const FbxNode& curve = *object (link->source);
		const FbxNode* keyTime = curve.child ("KeyTime");
		const FbxNode* keyValue = curve.child ("KeyValueFloat");

		// a curve the converter cannot read is as good as not there, the others still play
		if (keyTime == nullptr || keyValue == nullptr || keyTime->properties.empty ()) {
		    continue;
		}

		Curve c;

		for (const double t : keyTime->properties[0].array) {
		    c.keys.push_back (static_cast<int64_t> (t));
		}

		c.values = floatsOf (keyValue);

		if (c.keys.empty () || c.keys.size () != c.values.size ()
		    || std::ranges::adjacent_find (c.keys, std::ranges::greater_equal {}) != c.keys.end ()) {
		    continue;
		}

		node.curves[link->property] = std::move (c);
	    }

	    (void)record;

	    return node;
	}

	using NodeCurves = std::vector<std::pair<std::string, std::vector<CurveNode>>>;
	using MorphKeys = std::map<std::string, std::map<int64_t, MorphKey>>;

	// the curve nodes of the layers: transform curves by the name of the node they drive (in the order the layers
	// list them), blend shape weights by mesh
	void collectStackCurves (const std::vector<int64_t>& layerIds, NodeCurves& byNode, MorphKeys& morphs) const {
	    for (const int64_t layerId : layerIds) {
		for (const Link* link : byDestination (layerId, "AnimationCurveNode")) {
		    if (!link->property.empty ()) {
			continue;
		    }

		    CurveNode node = curveNodeOf (link->source);

		    if (!isTransformProperty (node.property) && node.property != "DeformPercent") {
			continue;
		    }

		    const FbxNode* target = object (node.target);

		    if (target != nullptr && target->name == "Deformer" && node.property == "DeformPercent") {
			collectMorph (morphs, node);

			continue;
		    }

		    if (target == nullptr || target->name != "Model") {
			continue;
		    }

		    const std::string key = Fbx::objectName (*target);
		    auto found = std::find_if (byNode.begin (), byNode.end (), [&key] (const auto& e) {
			return e.first == key;
		    });

		    if (found == byNode.end ()) {
			byNode.push_back ({ key, {} });
			found = byNode.end () - 1;
		    }

		    found->second.push_back (std::move (node));
		}
	    }

	    std::sort (byNode.begin (), byNode.end (), [] (const auto& a, const auto& b) { return a.first < b.first; });
	}

	// the local time span of the stack; without one every key counts; whether the stack had it
	static bool stackTimeSpan (const FbxNode& stack, int64_t& startTime, int64_t& stopTime) {
	    startTime = 0;
	    stopTime = 0;

	    if (const FbxNode* p = Fbx::findProperty (stack, "LocalStart");
		p != nullptr && p->properties.size () >= 5) {
		startTime = p->properties[4].integer;
	    }

	    if (const FbxNode* p = Fbx::findProperty (stack, "LocalStop"); p != nullptr && p->properties.size () >= 5) {
		stopTime = p->properties[4].integer;
	    }

	    const bool hasLocal = startTime != 0 || stopTime != 0;

	    if (!hasLocal) {
		startTime = -9223372036854775807ll + 20000;
		stopTime = 9223372036854775807ll - 20000;
	    }

	    return hasLocal;
	}

	void convertStack (int64_t stackId) {
	    const FbxNode& stack = *object (stackId);
	    const std::vector<const Link*> layers = byDestination (stackId, "AnimationLayer");

	    // a layer attached to the stack without a property
	    std::vector<int64_t> layerIds;

	    for (const Link* link : layers) {
		if (link->property.empty ()) {
		    layerIds.push_back (link->source);
		}
	    }

	    if (layerIds.empty ()) {
		return;
	    }

	    Animation animation;

	    animation.name = Fbx::objectName (stack);

	    NodeCurves byNode;
	    MorphKeys morphs;

	    collectStackCurves (layerIds, byNode, morphs);

	    int64_t startTime = 0, stopTime = 0;
	    const bool hasLocal = stackTimeSpan (stack, startTime, stopTime);
	    double minTime = 1e10, maxTime = -1e10;

	    for (auto& [fixed, curves] : byNode) {
		generateNodeAnimations (animation.channels, fixed, curves, startTime, stopTime, maxTime, minTime);
	    }

	    if (animation.channels.empty () && morphs.empty ()) {
		return;
	    }

	    const double startFps = hasLocal ? static_cast<double> (startTime) / 46186158000LL * fps : minTime;
	    const double stopFps = hasLocal ? static_cast<double> (stopTime) / 46186158000LL * fps : maxTime;

	    for (NodeAnimation& channel : animation.channels) {
		for (VectorKey& key : channel.positions) {
		    key.time -= startFps;
		}

		for (QuatKey& key : channel.rotations) {
		    key.time -= startFps;
		}

		for (VectorKey& key : channel.scalings) {
		    key.time -= startFps;
		}
	    }

	    for (auto& [meshName, keys] : morphs) {
		MorphChannel channel;

		channel.name = meshName;

		for (auto& [time, key] : keys) {
		    key.time = static_cast<double> (time) / 46186158000LL * fps - startFps;
		    channel.keys.push_back (std::move (key));
		}

		animation.morphChannels.push_back (std::move (channel));
	    }

	    animation.duration = stopFps - startFps;
	    animation.ticksPerSecond = fps;
	    animations.push_back (std::move (animation));
	}

	// ProcessMorphAnimDatas: the DeformPercent curve of a blend shape channel gives the weight (percent / 100) of
	// the shape whose index is the channel's place in its BlendShape, to every mesh of the geometry the blend shape
	// deforms; the channel of the original's DLL is named after the geometry
	void collectMorph (std::map<std::string, std::map<int64_t, MorphKey>>& morphs, const CurveNode& node) const {
	    const auto curve = node.curves.find ("d|DeformPercent");

	    if (curve == node.curves.end ()) {
		return;
	    }

	    for (const Link* toBlend : bySource (node.target)) {
		const FbxNode* blend = object (toBlend->destination);

		if (blend == nullptr || blend->name != "Deformer" || blend->properties.size () < 3
		    || blend->properties[2].text != "BlendShape") {
		    continue;
		}

		const std::vector<int64_t> siblings = channelsOfBlendShape (toBlend->destination);
		const auto place = std::find (siblings.begin (), siblings.end (), node.target);

		if (place == siblings.end ()) {
		    continue;
		}

		const unsigned channelIndex = static_cast<unsigned> (place - siblings.begin ());

		for (const Link* toGeometry : bySource (toBlend->destination)) {
		    const FbxNode* geometry = object (toGeometry->destination);

		    if (geometry == nullptr || geometry->name != "Geometry") {
			continue;
		    }

		    auto& keys = morphs[Fbx::objectName (*geometry)];

		    for (size_t k = 0; k < curve->second.keys.size (); k++) {
			MorphKey& key = keys[curve->second.keys[k]];

			key.values.push_back (channelIndex);
			key.weights.push_back (static_cast<double> (curve->second.values[k] / 100.0f));
		    }
		}
	    }
	}

	// IsRedundantAnimationData
	static bool redundantAnimationData (
	    const FbxNode& target, const char* property, const std::vector<CurveNode>& curves, double fallback
	) {
	    if (curves.size () > 1) {
		return false;
	    }

	    const CurveNode& node = curves.front ();
	    const auto dx = node.curves.find ("d|X");
	    const auto dy = node.curves.find ("d|Y");
	    const auto dz = node.curves.find ("d|Z");

	    if (dx == node.curves.end () || dy == node.curves.end () || dz == node.curves.end ()) {
		return false;
	    }

	    if (dx->second.values.size () != 1 || dy->second.values.size () != 1 || dz->second.values.size () != 1) {
		return false;
	    }

	    const auto stored = Fbx::vectorProperty (target, property, fallback);
	    const float x = dx->second.values[0] - static_cast<float> (stored[0]);
	    const float y = dy->second.values[0] - static_cast<float> (stored[1]);
	    const float z = dz->second.values[0] - static_cast<float> (stored[2]);

	    return x * x + y * y + z * z < std::numeric_limits<float>::epsilon ();
	}

	static bool needsComplexChain (const FbxNode& model) {
	    constexpr float epsilon = std::numeric_limits<float>::epsilon ();

	    for (const char* name : { "RotationOffset", "RotationPivot", "ScalingOffset", "ScalingPivot",
				      "GeometricTranslation", "GeometricRotation" }) {
		if (const FbxNode* p = Fbx::findProperty (model, name); p != nullptr && p->properties.size () >= 7) {
		    const auto x = static_cast<float> (p->properties[4].number);
		    const auto y = static_cast<float> (p->properties[5].number);
		    const auto z = static_cast<float> (p->properties[6].number);

		    if (x * x + y * y + z * z > epsilon) {
			return true;
		    }
		}
	    }

	    if (const FbxNode* p = Fbx::findProperty (model, "GeometricScaling");
		p != nullptr && p->properties.size () >= 7) {
		const float x = static_cast<float> (p->properties[4].number) - 1.0f;
		const float y = static_cast<float> (p->properties[5].number) - 1.0f;
		const float z = static_cast<float> (p->properties[6].number) - 1.0f;

		if (x * x + y * y + z * z > epsilon) {
		    return true;
		}
	    }

	    return false;
	}

	void generateNodeAnimations (
	    std::vector<NodeAnimation>& out, const std::string& fixedName, const std::vector<CurveNode>& curves,
	    int64_t start, int64_t stop, double& maxTime, double& minTime
	) {
	    std::map<std::string, std::vector<CurveNode>> byProperty;
	    const CurveNode* last = nullptr;

	    for (const CurveNode& node : curves) {
		if (node.property.empty ()) {
		    continue;
		}

		last = &node;

		if (node.curves.empty ()) {
		    continue;
		}

		byProperty[node.property].push_back (node);
	    }

	    if (last == nullptr) {
		return;
	    }

	    const FbxNode& target = *object (last->target);
	    const char* names[3] = { "Lcl Translation", "Lcl Rotation", "Lcl Scaling" };
	    const double defaults[3] = { 0.0, 0.0, 1.0 };
	    const std::vector<CurveNode>* chain[3] = { nullptr, nullptr, nullptr };
	    bool hasAny = false;

	    for (size_t i = 0; i < 3; i++) {
		const auto found = byProperty.find (names[i]);

		if (found == byProperty.end ()) {
		    continue;
		}

		if (redundantAnimationData (target, names[i], found->second, defaults[i])) {
		    continue;
		}

		chain[i] = &found->second;
		hasAny = true;
	    }

	    if (!hasAny) {
		return;
	    }

	    if (needsComplexChain (target)) {
		generateChain (out, fixedName, target, chain, start, stop, maxTime, minTime);

		return;
	    }

	    NodeAnimation animation = generateSimple (fixedName, target, chain, start, stop, maxTime, minTime);

	    if (animation.positions.empty () && animation.rotations.empty () && animation.scalings.empty ()) {
		return;
	    }

	    out.push_back (std::move (animation));
	}

	static std::vector<KeyList> keyframeList (const std::vector<CurveNode>& nodes, int64_t start, int64_t stop) {
	    std::vector<KeyList> inputs;
	    const int64_t adjStart = start - 10000;
	    const int64_t adjStop = stop + 10000;

	    for (const CurveNode& node : nodes) {
		for (const auto& [name, curve] : node.curves) {
		    const int mapto = componentOfCurve (name);

		    if (mapto < 0) {
			continue;
		    }

		    KeyList list;

		    list.component = static_cast<unsigned> (mapto);

		    for (size_t n = 0; n < curve.keys.size (); n++) {
			const int64_t k = curve.keys[n];

			if (k >= adjStart && k <= adjStop) {
			    list.keys.push_back (k);
			    list.values.push_back (curve.values[n]);
			}
		    }

		    inputs.push_back (std::move (list));
		}
	    }

	    return inputs;
	}

	static std::vector<KeyList>
	rotationKeyframeList (const std::vector<CurveNode>& nodes, int64_t start, int64_t stop) {
	    std::vector<KeyList> inputs;
	    const int64_t adjStart = start - 10000;
	    const int64_t adjStop = stop + 10000;

	    for (const CurveNode& node : nodes) {
		for (const auto& [name, curve] : node.curves) {
		    const int mapto = componentOfCurve (name);

		    if (mapto < 0) {
			continue;
		    }

		    KeyList list;

		    list.component = static_cast<unsigned> (mapto);

		    const size_t count = curve.keys.size ();
		    int64_t tp = curve.keys.at (0);
		    float vp = curve.values.at (0);

		    list.keys.push_back (tp);
		    list.values.push_back (vp);

		    if (count > 1) {
			int64_t tc = curve.keys.at (1);
			float vc = curve.values.at (1);

			for (size_t n = 1; n < count; n++) {
			    while (std::abs (vc - vp) >= 180.0f) {
				const double step = std::floor (double (tc - tp) / std::abs (vc - vp) * 179.0f);
				const int64_t tnew = tp + int64_t (step);
				const float vnew = vp + (vc - vp) * float (step / (tc - tp));

				if (tnew >= adjStart && tnew <= adjStop) {
				    // between keys too close together the turn never gets shorter
				    if (vnew == vp || list.keys.size () > count + MOST_ROTATION_KEYS) {
					throw std::runtime_error (
					    "a rotation of the FBX file turns too far between two keys"
					);
				    }

				    list.keys.push_back (tnew);
				    list.values.push_back (vnew);
				} else {
				    break;
				}

				tp = tnew;
				vp = vnew;
			    }

			    if (tc >= adjStart && tc <= adjStop) {
				list.keys.push_back (tc);
				list.values.push_back (vc);
			    }

			    if (n + 1 < count) {
				tp = tc;
				vp = vc;
				tc = curve.keys.at (n + 1);
				vc = curve.values.at (n + 1);
			    }
			}
		    }

		    inputs.push_back (std::move (list));
		}
	    }

	    return inputs;
	}

	// InterpolateKeys for vectors: every key time of `keys`, a linear blend of the neighbouring keys of each list
	void interpolate (
	    std::vector<VectorKey>& out, const std::vector<int64_t>& keys, const std::vector<KeyList>& inputs,
	    const std::array<float, 3>& fallback, double& maxTime, double& minTime
	) const {
	    std::vector<size_t> nextPosition (inputs.size (), 0);

	    for (const int64_t time : keys) {
		float result[3] = { fallback[0], fallback[1], fallback[2] };

		for (size_t i = 0; i < inputs.size (); i++) {
		    const KeyList& list = inputs[i];
		    const size_t size = list.keys.size ();

		    if (size == 0) {
			continue;
		    }

		    if (size > nextPosition[i] && list.keys[nextPosition[i]] == time) {
			++nextPosition[i];
		    }

		    const size_t id0 = nextPosition[i] > 0 ? nextPosition[i] - 1 : 0;
		    const size_t id1 = nextPosition[i] == size ? size - 1 : nextPosition[i];
		    const float valueA = list.values[id0];
		    const float valueB = list.values[id1];
		    const int64_t timeA = list.keys[id0];
		    const int64_t timeB = list.keys[id1];
		    const float factor = timeB == timeA ? 0.0f : static_cast<float> (time - timeA) / (timeB - timeA);

		    result[list.component] = static_cast<float> (valueA + (valueB - valueA) * factor);
		}

		VectorKey key;

		key.time = static_cast<double> (time) / 46186158000LL * fps;
		minTime = std::min (minTime, key.time);
		maxTime = std::max (maxTime, key.time);
		key.value = { result[0], result[1], result[2] };
		out.push_back (key);
	    }
	}

	static std::vector<int64_t> keyTimes (const std::vector<KeyList>& inputs) {
	    std::vector<int64_t> keys;
	    std::vector<size_t> nextPosition (inputs.size (), 0);

	    while (true) {
		int64_t minTick = std::numeric_limits<int64_t>::max ();

		for (size_t i = 0; i < inputs.size (); i++) {
		    if (inputs[i].keys.size () > nextPosition[i] && inputs[i].keys[nextPosition[i]] < minTick) {
			minTick = inputs[i].keys[nextPosition[i]];
		    }
		}

		if (minTick == std::numeric_limits<int64_t>::max ()) {
		    break;
		}

		keys.push_back (minTick);

		for (size_t i = 0; i < inputs.size (); i++) {
		    while (inputs[i].keys.size () > nextPosition[i] && inputs[i].keys[nextPosition[i]] == minTick) {
			++nextPosition[i];
		    }
		}
	    }

	    return keys;
	}

	static FQuat eulerToQuaternion (const std::array<float, 3>& euler, int order) {
	    return fQuatFromMatrix (fEuler (euler, order));
	}

	// InterpolateKeys for rotations: the Euler keys as quaternions, each on the shortest path from the one before
	static std::vector<QuatKey> quaternionKeys (const std::vector<VectorKey>& euler, int order) {
	    std::vector<QuatKey> out;
	    FQuat lastq;

	    for (const VectorKey& key : euler) {
		FQuat quat = eulerToQuaternion (key.value, order);

		if (quat.x * lastq.x + quat.y * lastq.y + quat.z * lastq.z + quat.w * lastq.w < 0) {
		    quat.x = -quat.x;
		    quat.y = -quat.y;
		    quat.z = -quat.z;
		    quat.w = -quat.w;
		}

		lastq = quat;
		out.push_back ({ key.time, quat });
	    }

	    return out;
	}

	// A node with pivots, offsets or geometric transforms: Assimp makes a channel for each element of the transform
	// chain (translation, rotation, scaling here, the layer lets no others through) named after the chain's node,
	// with dummy keys for the other two kinds. The importer then collapses the chain into one node
	// (IMPORT_FBX_PRESERVE_PIVOTS 0), so no node has those names and the compiler never finds the channels: they
	// only decide whether the animation exists and, without a stack range, how long it is
	void generateChain (
	    std::vector<NodeAnimation>& out, const std::string& fixedName, const FbxNode& target,
	    const std::vector<CurveNode>* chain[3], int64_t start, int64_t stop, double& maxTime, double& minTime
	) const {
	    static const char* const names[3] = { "Translation", "Rotation", "Scaling" };
	    const int order = Fbx::integerProperty (target, "RotationOrder", 0);

	    for (size_t i = 0; i < 3; i++) {
		if (chain[i] == nullptr) {
		    continue;
		}

		NodeAnimation animation;

		animation.node = fixedName + "_$AssimpFbx$_" + names[i];

		const std::vector<KeyList> inputs
		    = i == 1 ? rotationKeyframeList (*chain[i], start, stop) : keyframeList (*chain[i], start, stop);
		const std::vector<int64_t> times = keyTimes (inputs);
		const std::array<float, 3> fallback
		    = i == 2 ? std::array<float, 3> { 1.0f, 1.0f, 1.0f } : std::array<float, 3> { 0.0f, 0.0f, 0.0f };
		std::vector<VectorKey> keys;

		if (!times.empty ()) {
		    interpolate (keys, times, inputs, fallback, maxTime, minTime);
		}

		animation.positions = { { 0.0, { 0.0f, 0.0f, 0.0f } } };
		animation.rotations = { { 0.0, FQuat () } };
		animation.scalings = { { 0.0, { 1.0f, 1.0f, 1.0f } } };

		if (i == 0) {
		    animation.positions = std::move (keys);
		} else if (i == 1) {
		    animation.rotations = quaternionKeys (keys, order);
		} else {
		    animation.scalings = std::move (keys);
		}

		out.push_back (std::move (animation));
	    }
	}

	NodeAnimation generateSimple (
	    const std::string& name, const FbxNode& target, const std::vector<CurveNode>* chain[3], int64_t start,
	    int64_t stop, double& maxTime, double& minTime
	) const {
	    NodeAnimation animation;

	    animation.node = name;

	    std::vector<KeyList> lists[3];
	    std::vector<int64_t> times;

	    for (size_t i = 0; i < 3; i++) {
		if (chain[i] == nullptr) {
		    continue;
		}

		lists[i]
		    = i == 1 ? rotationKeyframeList (*chain[i], start, stop) : keyframeList (*chain[i], start, stop);

		for (const KeyList& list : lists[i]) {
		    times.insert (times.end (), list.keys.begin (), list.keys.end ());
		}

		std::sort (times.begin (), times.end ());
		times.erase (std::unique (times.begin (), times.end ()), times.end ());
	    }

	    const int order = Fbx::integerProperty (target, "RotationOrder", 0);
	    const size_t keyCount = times.size ();
	    const auto readVector = [&target] (const char* property, double fallback) {
		const auto v = Fbx::vectorProperty (target, property, fallback);

		return std::array<float, 3> { static_cast<float> (v[0]), static_cast<float> (v[1]),
					      static_cast<float> (v[2]) };
	    };
	    const std::array<float, 3> defaultTranslation = readVector ("Lcl Translation", 0.0);
	    const std::array<float, 3> defaultRotation = readVector ("Lcl Rotation", 0.0);
	    const std::array<float, 3> defaultScale = readVector ("Lcl Scaling", 1.0);
	    const FQuat defaultQuat = eulerToQuaternion (defaultRotation, order);

	    std::vector<VectorKey> translations, scales;
	    std::vector<QuatKey> rotations;

	    if (!lists[0].empty ()) {
		interpolate (translations, times, lists[0], defaultTranslation, maxTime, minTime);
	    } else {
		for (size_t i = 0; i < keyCount; i++) {
		    translations.push_back (
			{ static_cast<double> (times[i]) / 46186158000LL * fps, defaultTranslation }
		    );
		}
	    }

	    if (!lists[1].empty ()) {
		std::vector<VectorKey> temp;

		interpolate (temp, times, lists[1], defaultRotation, maxTime, minTime);
		rotations = quaternionKeys (temp, order);
	    } else {
		for (size_t i = 0; i < keyCount; i++) {
		    rotations.push_back ({ static_cast<double> (times[i]) / 46186158000LL * fps, defaultQuat });
		}
	    }

	    if (!lists[2].empty ()) {
		interpolate (scales, times, lists[2], defaultScale, maxTime, minTime);
	    } else {
		for (size_t i = 0; i < keyCount; i++) {
		    scales.push_back ({ static_cast<double> (times[i]) / 46186158000LL * fps, defaultScale });
		}
	    }

	    const auto preRotation = readVector ("PreRotation", 0.0);

	    if (preRotation[0] * preRotation[0] + preRotation[1] * preRotation[1] + preRotation[2] * preRotation[2]
		> 0.000001f) {
		const FQuat pre = eulerToQuaternion (preRotation, 0);

		for (QuatKey& key : rotations) {
		    key.value = fQuatMultiply (pre, key.value);
		}
	    }

	    const auto postRotation = readVector ("PostRotation", 0.0);

	    if (postRotation[0] * postRotation[0] + postRotation[1] * postRotation[1]
		    + postRotation[2] * postRotation[2]
		> 0.000001f) {
		const FQuat post = eulerToQuaternion (postRotation, 0);

		for (QuatKey& key : rotations) {
		    key.value = fQuatMultiply (key.value, post);
		}
	    }

	    // TRS to SRT
	    for (size_t i = 0; i < keyCount; i++) {
		FMatrix mat = fTranslation (translations[i].value);

		mat = fMultiply (mat, fMatrixFromQuat (rotations[i].value));
		mat = fMultiply (mat, fScaling (scales[i].value));

		fDecompose (mat, scales[i].value, rotations[i].value, translations[i].value);
	    }

	    animation.positions = std::move (translations);
	    animation.rotations = std::move (rotations);
	    animation.scalings = std::move (scales);

	    return animation;
	}
    };
}

Scene importFbxScene (const std::string& fbx) {
    Importer importer (fbx);

    return importer.run ();
}

std::optional<Scene> importAnimatedFbxScene (const std::string& fbx) {
    std::unique_ptr<Importer> importer;

    try {
	importer = std::make_unique<Importer> (fbx);

	if (!importer->hasAnimation ()) {
	    return std::nullopt;
	}
    } catch (const std::exception&) {
	return std::nullopt;
    }

    return importer->run ();
}

Node* findNode (Node* node, const std::string& name) {
    if (node->name == name) {
	return node;
    }

    for (auto& child : node->children) {
	if (Node* found = findNode (child.get (), name)) {
	    return found;
	}
    }

    return nullptr;
}
}
