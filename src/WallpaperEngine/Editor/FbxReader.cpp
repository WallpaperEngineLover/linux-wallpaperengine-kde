#include "FbxReader.h"
#include "AssimpMath.h"
#include "FbxLayer.h"
#include "FbxModel.h"
#include "FbxTree.h"
#include "PathSafety.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <zlib.h>

namespace WallpaperEngine::Editor {
namespace {
    using Fbx::Node;
    using Fbx::Property;

    using namespace Assimp;

    // far more than a file has, and less than the call stack holds
    constexpr int MOST_NESTED_MODELS = 1000;
    constexpr size_t MOST_MODELS = 250000;

    struct PlacedModel {
	int64_t id = 0;
	FMatrix world;
    };

    struct Scene {
	Fbx::ObjectIndex index;
	// in the order of the node tree
	std::vector<PlacedModel> models;
    };

    // the models as FBXConverter's nodes: down from the root, a model that hangs on nothing is none of them
    class ModelTree {
    public:
	explicit ModelTree (Scene& scene) : scene (scene) {
	    for (const Fbx::Link& link : scene.index.links) {
		if (link.property.empty () && isModel (link.source)) {
		    children[link.destination].push_back (link.source);
		}
	    }

	    placeChildren (0, fIdentity (), 0);

	    if (!scene.models.empty ()) {
		return;
	    }

	    // a file without a root still has its models
	    for (const Node& object : scene.index.objects->children) {
		const bool hangs = std::ranges::any_of (children, [&object] (const auto& entry) {
		    return !object.properties.empty ()
			&& std::ranges::find (entry.second, object.properties[0].integer) != entry.second.end ();
		});

		if (object.name == "Model" && !object.properties.empty () && !hangs) {
		    place (object.properties[0].integer, fIdentity (), 0);
		}
	    }
	}

    private:
	Scene& scene;
	std::map<int64_t, std::vector<int64_t>> children;

	[[nodiscard]] bool isModel (int64_t id) const {
	    const auto found = scene.index.byId.find (id);

	    if (found == scene.index.byId.end () || found->second->name != "Model") {
		return false;
	    }

	    const auto& properties = found->second->properties;

	    return properties.size () < 3 || (properties[2].text != "IKEffector" && properties[2].text != "FKEffector");
	}

	void place (int64_t id, const FMatrix& above, int depth) {
	    if (depth > MOST_NESTED_MODELS || scene.models.size () >= MOST_MODELS) {
		throw std::runtime_error ("the models of the FBX file hang on each other in a circle or too deep");
	    }

	    const FMatrix world = fMultiply (above, Fbx::localMatrix (*scene.index.byId.at (id)));

	    scene.models.push_back ({ id, world });
	    placeChildren (id, world, depth + 1);
	}

	void placeChildren (int64_t id, const FMatrix& world, int depth) {
	    if (const auto found = children.find (id); found != children.end ()) {
		for (const int64_t child : found->second) {
		    place (child, world, depth);
		}
	    }
	}
    };

    std::string number (double value) {
	char text[40];

	std::snprintf (text, sizeof (text), "%.9g", static_cast<double> (static_cast<float> (value)));

	return text;
    }

    using Vec3f = std::array<float, 3>;

    const std::vector<double>* arrayOf (const Node* node) {
	return node != nullptr && !node->properties.empty () ? &node->properties[0].array : nullptr;
    }

    using Fbx::Layer;
    using Fbx::slotOf;
    using Fbx::vectorAt;

    struct Layers {
	Layer normals, tangents, binormals, uvs, uvs2, materials;
	std::vector<Layer> colors;
	// file tangents (the converter keeps them with the file's binormals or normal x tangent; the compiler then
	// skips its own tangent calculation)
	bool fileTangents = false;

	explicit Layers (const Node& geometry) {
	    normals = Fbx::vertexLayer (geometry, "LayerElementNormal", "Normals", "NormalsIndex", 3);
	    tangents = Fbx::tangentLayer (geometry, "LayerElementTangent", "Tangent");
	    binormals = Fbx::tangentLayer (geometry, "LayerElementBinormal", "Binormal");

	    fileTangents = tangents.values != nullptr && normals.values != nullptr;
	    uvs = Fbx::vertexLayer (geometry, "LayerElementUV", "UV", "UVIndex", 2);
	    uvs2 = uvs.values != nullptr ? Fbx::vertexLayer (geometry, "LayerElementUV", "UV", "UVIndex", 2, 1)
					 : Layer {};
	    materials = Fbx::layerOf (geometry, "LayerElementMaterial", "Materials", nullptr);
	    colors = Fbx::colorLayers (geometry);
	}

	// the compiler's mesh for a material object and vertex layout (Assimp's GetMeshVFormatUnique)
	[[nodiscard]] unsigned vertexFormat () const {
	    return 1u | (normals.values != nullptr ? 0x2u : 0u) | (fileTangents ? 0x4u : 0u)
		| (uvs.values != nullptr ? 0x100u : 0u) | (uvs2.values != nullptr ? 0x200u : 0u)
		| ((1u << colors.size ()) - 1) << 24;
	}
    };

    // PreTransformVertices: the node's absolute matrix (parent * child), a node within 0.01 of the identity leaves its
    // vertices and normals as the file has them, any other moves the vertices and turns the normals with the inverse
    // transpose of the upper 3x3
    struct NodeTransform {
	FMatrix world;
	bool identity;
	std::array<float, 9> normalMatrix {};

	explicit NodeTransform (const FMatrix& matrix) : world (matrix), identity (fIsIdentity (matrix)) {
	    if (!identity) {
		normalMatrix = fNormalMatrix (world);
	    }
	}

	// aiMatrix3x3 * vector, then Normalize (a multiplication by the reciprocal of the length)
	[[nodiscard]] Vec3f turn (const Vec3f& raw) const {
	    if (identity) {
		return raw;
	    }

	    Vec3f turned = fTurn (normalMatrix, raw);

	    const float length = std::sqrt (turned[0] * turned[0] + turned[1] * turned[1] + turned[2] * turned[2]);

	    if (length != 0.0f) {
		const float inverse = 1.0f / length;

		turned = { turned[0] * inverse, turned[1] * inverse, turned[2] * inverse };
	    }

	    return turned;
	}
    };

    // where the elements of the models before the current one end, the obj numbers them across the whole file
    struct Bases {
	size_t vertex = 0, uv = 0, uv2 = 0, normal = 0, tangent = 0, color = 0;
    };

    void writeVector (std::ostream& out, const char* key, const Vec3f& v) {
	out << key << ' ' << number (v[0]) << ' ' << number (v[1]) << ' ' << number (v[2]) << '\n';
    }

    void writeTextureCoordinates (std::ostream& out, const char* key, const Layer& uvs) {
	if (uvs.values == nullptr) {
	    return;
	}

	for (size_t u = 0; u + 1 < uvs.values->size (); u += 2) {
	    out << key << ' ' << number ((*uvs.values)[u]) << ' ' << number ((*uvs.values)[u + 1]) << '\n';
	}

	// what a corner without a place in the list has
	out << key << " 0 0\n";
    }

    size_t textureCoordinates (const Layer& uvs) { return uvs.values != nullptr ? uvs.values->size () / 2 : 0; }

    void writeVertices (std::ostream& out, const std::vector<double>& coordinates, const NodeTransform& transform) {
	for (size_t v = 0; v < coordinates.size () / 3; v++) {
	    Vec3f p = { static_cast<float> (coordinates[v * 3]), static_cast<float> (coordinates[v * 3 + 1]),
			static_cast<float> (coordinates[v * 3 + 2]) };

	    if (!transform.identity) {
		p = fApply (transform.world, p);
	    }

	    writeVector (out, "v", p);
	}
    }

    Scene readScene (const std::vector<Node>& roots) {
	Scene scene;

	scene.index = Fbx::indexObjects (roots);
	const ModelTree tree { scene };

	return scene;
    }

    struct FbxMaterial {
	std::string name;
	// the name in the obj: two materials of the file can have one name and different pictures
	std::string written;
	std::string texture;
	// the same for materials the compiler makes one of
	std::string id;
	std::string content;
    };

    struct ModelParts {
	std::vector<const Node*> geometries;
	std::vector<const FbxMaterial*> materials;
    };

    const FbxMaterial& materialAt (const Scene& scene, int64_t id, std::map<int64_t, FbxMaterial>& materials) {
	const auto known = materials.find (id);

	if (known != materials.end ()) {
	    return known->second;
	}

	const std::string content = Fbx::materialContent (scene.index, id);
	const auto same = std::ranges::find_if (materials, [&content] (const auto& other) {
	    return other.second.content == content;
	});

	if (same != materials.end ()) {
	    return materials.emplace (id, FbxMaterial { same->second }).first->second;
	}

	const std::string name = Fbx::objectName (*scene.index.byId.at (id));
	FbxMaterial made { name, name, Fbx::materialTexture (scene.index, id), {}, content };
	const auto taken = [&materials, &made] {
	    return std::ranges::any_of (materials, [&made] (const auto& other) {
		return other.second.written == made.written && other.second.texture != made.texture;
	    });
	};

	// the stem, what a material without a picture is called by, stays the same
	for (int number = 2; taken (); number++) {
	    made.written = fileStem (name) + "." + std::to_string (number);
	}

	made.id = made.name + '|' + made.texture + '|' + std::to_string (materials.size ());

	return materials.emplace (id, std::move (made)).first->second;
    }

    ModelParts findModelParts (const Scene& scene, int64_t modelId, std::map<int64_t, FbxMaterial>& materials) {
	ModelParts parts;

	for (const Fbx::Link& link : scene.index.linksTo (modelId)) {
	    const auto found = scene.index.byId.find (link.source);

	    if (found == scene.index.byId.end ()) {
		continue;
	    }

	    const Node& linked = *found->second;

	    if (linked.name == "Geometry" && linked.properties.size () > 2 && linked.properties[2].text == "Mesh") {
		parts.geometries.push_back (&linked);
	    } else if (linked.name == "Material") {
		parts.materials.push_back (&materialAt (scene, link.source, materials));
	    }
	}

	return parts;
    }

    // The faces of one model; the vertex normals and tangents go to the obj as the corners that use them are met, the
    // faces are kept apart and follow the lines of the whole model
    class FaceWriter {
    public:
	FaceWriter (
	    std::ostream& obj, const Layers& layers, const NodeTransform& transform, const ModelParts& parts,
	    const Bases& bases
	) : obj (obj), layers (layers), transform (transform), parts (parts), bases (bases) { }

	// the converter makes a mesh of each material, in the order the polygons first name them
	void write (const std::vector<double>& polygonIndex) {
	    struct MaterialMesh {
		long material = -1;
		std::vector<std::vector<size_t>> polygons;
	    };

	    std::vector<MaterialMesh> meshes;
	    std::vector<size_t> current;

	    for (size_t i = 0; i < polygonIndex.size (); i++) {
		current.push_back (i);

		if (static_cast<long> (polygonIndex[i]) >= 0) {
		    continue;
		}

		const long material = materialOf (polygons++);
		auto mesh = std::ranges::find (meshes, material, &MaterialMesh::material);

		if (mesh == meshes.end ()) {
		    mesh = meshes.insert (mesh, { material, {} });
		}

		mesh->polygons.push_back (std::exchange (current, {}));
	    }

	    for (const MaterialMesh& mesh : meshes) {
		for (const auto& corners : mesh.polygons) {
		    writePolygon (polygonIndex, corners, mesh.material);
		}
	    }
	}

	std::string text () const { return faces.str (); }

	size_t polygonCount () const { return polygons; }

	size_t normalCount () const { return normalsWritten; }

	size_t tangentCount () const { return tangentsWritten; }

	size_t colorCount () const { return colorsWritten; }

    private:
	std::ostream& obj;
	const Layers& layers;
	const NodeTransform& transform;
	const ModelParts& parts;
	const Bases& bases;

	std::ostringstream faces;
	size_t normalsWritten = 0, tangentsWritten = 0, colorsWritten = 0;
	size_t polygons = 0;
	std::string currentMaterial = "\x01";
	std::string currentMaterialId = "\x01";

	long materialOf (size_t polygon) const {
	    const Layer& layer = layers.materials;

	    // the converter wants one number here, a longer list means the model's first material
	    if (layer.mapping == "AllSame" && layer.values != nullptr && !layer.values->empty ()) {
		return layer.values->size () > 1 ? 0 : static_cast<long> ((*layer.values)[0]);
	    }

	    if (layer.mapping == "ByPolygon" && layer.values != nullptr) {
		return polygon < layer.values->size () ? static_cast<long> ((*layer.values)[polygon]) : 0;
	    }

	    return -1;
	}

	void writePolygon (const std::vector<double>& polygonIndex, const std::vector<size_t>& corners, long at) {
	    static const FbxMaterial none { {}, {}, {}, "-", {} };
	    const FbxMaterial& material = at >= 0 && static_cast<size_t> (at) < parts.materials.size ()
		? *parts.materials[static_cast<size_t> (at)]
		: none;
	    const std::string& name = material.written;

	    if (name != currentMaterial || material.id != currentMaterialId) {
		faces << "lwegroup " << material.id << ' ' << layers.vertexFormat () << '\n';
		faces << "usemtl " << name << '\n';
		currentMaterial = name;
		currentMaterialId = material.id;
	    }

	    faces << 'f';

	    for (const size_t corner : corners) {
		const long code = static_cast<long> (polygonIndex[corner]);

		writeCorner (corner, static_cast<size_t> (code < 0 ? ~code : code));
	    }

	    faces << '\n';
	}

	// an index of -1 is black and clear, one past the values white
	void writeColor (const Layer& layer, long at) {
	    for (size_t i = 0; i < 4; i++) {
		const size_t slot = static_cast<size_t> (std::max (at, 0L)) * 4 + i;

		obj << ' ' << number (at < 0 ? 0.0 : slot < layer.values->size () ? (*layer.values)[slot] : 1.0);
	    }
	}

	// v/vt/vn/vt2/vtan/vbit/vc, empty slots at the end left out
	void writeCorner (size_t cornerNumber, size_t vertex) {
	    const long uv = slotOf (layers.uvs, cornerNumber, vertex);
	    const long normal = slotOf (layers.normals, cornerNumber, vertex);
	    const long uv2 = slotOf (layers.uvs2, cornerNumber, vertex);
	    std::string slots[7];

	    slots[0] = std::to_string (bases.vertex + vertex + 1);

	    if (layers.uvs.values != nullptr) {
		const size_t place = uv >= 0 ? static_cast<size_t> (uv) : textureCoordinates (layers.uvs);

		slots[1] = std::to_string (bases.uv + place + 1);
	    }

	    if (normal >= 0 && layers.normals.values != nullptr
		&& static_cast<size_t> (normal) * 3 + 2 < layers.normals.values->size ()) {
		writeVector (obj, "vn", transform.turn (vectorAt (layers.normals, normal)));
		slots[2] = std::to_string (bases.normal + normalsWritten + 1);
		normalsWritten++;

		if (layers.fileTangents) {
		    writeTangent (cornerNumber, vertex, normal);
		    slots[4] = slots[5] = std::to_string (bases.tangent + tangentsWritten);
		}
	    }

	    if (uv2 >= 0) {
		slots[3] = std::to_string (bases.uv2 + static_cast<size_t> (uv2) + 1);
	    }

	    if (!layers.colors.empty ()) {
		for (size_t set = 0; set < layers.colors.size (); set++) {
		    obj << (set == 0 ? "vc" : set == 1 ? "vcmore" : "");
		    writeColor (layers.colors[set], slotOf (layers.colors[set], cornerNumber, vertex));

		    if (set == 0 || set + 1 == layers.colors.size ()) {
			obj << '\n';
		    }
		}

		slots[6] = std::to_string (bases.color + colorsWritten + 1);
		colorsWritten++;
	    }

	    size_t used = 7;

	    while (used > 1 && slots[used - 1].empty ()) {
		used--;
	    }

	    faces << ' ' << slots[0];

	    for (size_t k = 1; k < used; k++) {
		faces << '/' << slots[k];
	    }
	}

	// the binormal is the file's or normal x tangent
	void writeTangent (size_t cornerNumber, size_t vertex, long normal) {
	    const Vec3f n = vectorAt (layers.normals, normal);
	    const Vec3f t = vectorAt (layers.tangents, slotOf (layers.tangents, cornerNumber, vertex));
	    const Vec3f b = layers.binormals.values != nullptr
		? vectorAt (layers.binormals, slotOf (layers.binormals, cornerNumber, vertex))
		: Vec3f { n[1] * t[2] - n[2] * t[1], n[2] * t[0] - n[0] * t[2], n[0] * t[1] - n[1] * t[0] };

	    writeVector (obj, "vtan", transform.turn (t));
	    writeVector (obj, "vbit", transform.turn (b));
	    tangentsWritten++;
	}
    };
}

std::string fbxToObj (const std::string& fbx, std::string& mtl) {
    const std::vector<Node> roots = Fbx::parseTree (fbx);
    const Scene scene = readScene (roots);
    std::ostringstream obj;
    std::map<int64_t, FbxMaterial> materials;
    Bases bases;
    size_t polygons = 0;

    for (const PlacedModel& model : scene.models) {
	const ModelParts parts = findModelParts (scene, model.id, materials);
	const NodeTransform transform (model.world);

	for (const Node* geometry : parts.geometries) {
	    const auto* coordinates = arrayOf (geometry->child ("Vertices"));
	    const auto* corners = arrayOf (geometry->child ("PolygonVertexIndex"));

	    if (coordinates == nullptr || corners == nullptr) {
		continue;
	    }

	    const Layers layers (*geometry);

	    writeVertices (obj, *coordinates, transform);

	    // texture coordinates are written once; normals per corner, already turned
	    writeTextureCoordinates (obj, "vt", layers.uvs);
	    writeTextureCoordinates (obj, "vt2", layers.uvs2);

	    FaceWriter faces (obj, layers, transform, parts, bases);

	    faces.write (*corners);
	    obj << faces.text ();
	    polygons += faces.polygonCount ();
	    bases.vertex += coordinates->size () / 3;
	    bases.uv += layers.uvs.values != nullptr ? textureCoordinates (layers.uvs) + 1 : 0;
	    bases.uv2 += layers.uvs2.values != nullptr ? textureCoordinates (layers.uvs2) + 1 : 0;
	    bases.normal += faces.normalCount ();
	    bases.tangent += faces.tangentCount ();
	    bases.color += faces.colorCount ();
	}
    }

    if (polygons == 0) {
	throw std::runtime_error ("the FBX file has no polygons");
    }

    std::map<std::string, std::string> textures;

    for (const auto& [id, material] : materials) {
	if (!material.texture.empty ()) {
	    textures[material.written] = material.texture;
	}
    }

    for (const auto& [name, file] : textures) {
	mtl += "newmtl " + name + "\nmap_Kd " + file + "\n";
    }

    return "mtllib fbx.mtl\n" + obj.str ();
}
}
