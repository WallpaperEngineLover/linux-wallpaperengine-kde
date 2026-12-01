#include "FbxReader.h"
#include "AssimpMath.h"
#include "FbxLayer.h"
#include "FbxModel.h"
#include "FbxTree.h"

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
#include <tuple>
#include <vector>

#include <zlib.h>

namespace WallpaperEngine::Editor {
namespace {
    using Fbx::Node;
    using Fbx::Property;

    using namespace Assimp;

    struct Scene {
	Fbx::ObjectIndex index;
	std::vector<const Node*> models;
	std::map<int64_t, FMatrix> world;

	static std::string nameOf (const Node& node) { return Fbx::objectName (node); }

	[[nodiscard]] static FMatrix local (const Node& model) { return Fbx::localMatrix (model); }

	FMatrix worldOf (int64_t id, int depth = 0) {
	    const auto known = world.find (id);

	    if (known != world.end ()) {
		return known->second;
	    }

	    FMatrix m = local (*index.byId.at (id));

	    if (depth < 64) {
		for (const Fbx::Link& link : index.links) {
		    const auto parent = index.byId.find (link.destination);

		    if (link.source == id && link.destination != 0 && parent != index.byId.end ()
			&& parent->second->name == "Model") {
			m = fMultiply (worldOf (link.destination, depth + 1), m);

			break;
		    }
		}
	    }

	    world[id] = m;

	    return m;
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
	// file tangents (the converter keeps them with the file's binormals or normal x tangent; the compiler then
	// skips its own tangent calculation)
	bool fileTangents = false;

	explicit Layers (const Node& geometry) {
	    normals = Fbx::layerOf (geometry, "LayerElementNormal", "Normals", "NormalsIndex");
	    tangents = Fbx::tangentLayer (geometry, "LayerElementTangent", "Tangent");
	    binormals = Fbx::tangentLayer (geometry, "LayerElementBinormal", "Binormal");

	    fileTangents = tangents.values != nullptr && normals.values != nullptr;
	    uvs = Fbx::layerOf (geometry, "LayerElementUV", "UV", "UVIndex");
	    uvs2 = Fbx::layerOf (geometry, "LayerElementUV", "UV", "UVIndex", 1);
	    materials = Fbx::layerOf (geometry, "LayerElementMaterial", "Materials", nullptr);
	}

	// the compiler's mesh for a material object and vertex layout (Assimp's GetMeshVFormatUnique)
	[[nodiscard]] unsigned vertexFormat () const {
	    return 1u | (normals.values != nullptr ? 0x2u : 0u) | (fileTangents ? 0x4u : 0u)
		| (uvs.values != nullptr ? 0x100u : 0u)
		| (uvs.values != nullptr && uvs2.values != nullptr ? 0x200u : 0u);
	}
    };

    // PreTransformVertices: the node's absolute matrix (parent * child), a node within 0.01 of the identity leaves its
    // vertices and normals as the file has them, any other moves the vertices and turns the normals with the inverse
    // transpose of the upper 3x3
    struct NodeTransform {
	FMatrix world;
	bool identity;
	FMatrix normalMatrix = fIdentity ();

	explicit NodeTransform (const FMatrix& matrix) : world (matrix), identity (fIsIdentity (matrix)) {
	    if (identity) {
		return;
	    }

	    FMatrix inverseTranspose = fInverse (world);

	    for (size_t row = 0; row < 4; row++) {
		for (size_t column = row + 1; column < 4; column++) {
		    std::swap (inverseTranspose[row * 4 + column], inverseTranspose[column * 4 + row]);
		}
	    }

	    normalMatrix = inverseTranspose;
	}

	// aiMatrix3x3 * vector, then Normalize (a multiplication by the reciprocal of the length)
	[[nodiscard]] Vec3f turn (const Vec3f& raw) const {
	    if (identity) {
		return raw;
	    }

	    Vec3f turned = { normalMatrix[0] * raw[0] + normalMatrix[1] * raw[1] + normalMatrix[2] * raw[2],
			     normalMatrix[4] * raw[0] + normalMatrix[5] * raw[1] + normalMatrix[6] * raw[2],
			     normalMatrix[8] * raw[0] + normalMatrix[9] * raw[1] + normalMatrix[10] * raw[2] };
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
	size_t vertex = 0, uv = 0, uv2 = 0, normal = 0, tangent = 0;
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
    }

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

	for (const Node& object : scene.index.objects->children) {
	    if (!object.properties.empty () && object.name == "Model") {
		scene.models.push_back (&object);
	    }
	}

	return scene;
    }

    struct ModelParts {
	const Node* geometry = nullptr;
	std::vector<std::string> materials;
    };

    void findDiffuseTexture (
	const Scene& scene, int64_t material, const std::string& name, std::map<std::string, std::string>& textures
    ) {
	for (const Fbx::Link& link : scene.index.links) {
	    const auto texture = scene.index.byId.find (link.source);

	    if (link.destination != material || texture == scene.index.byId.end () || texture->second->name != "Texture"
		|| link.property.find ("DiffuseColor") == std::string::npos) {
		continue;
	    }

	    const Node& picture = *texture->second;
	    const Node* file = picture.child ("RelativeFilename");

	    if (file == nullptr || file->properties.empty () || file->properties[0].text.empty ()) {
		file = picture.child ("FileName");
	    }

	    if (file != nullptr && !file->properties.empty ()) {
		textures[name] = file->properties[0].text;
	    }
	}
    }

    ModelParts findModelParts (const Scene& scene, int64_t modelId, std::map<std::string, std::string>& textures) {
	ModelParts parts;

	for (const Fbx::Link& link : scene.index.links) {
	    const auto found = scene.index.byId.find (link.source);

	    if (link.destination != modelId || found == scene.index.byId.end ()) {
		continue;
	    }

	    const Node& linked = *found->second;

	    if (linked.name == "Geometry" && parts.geometry == nullptr) {
		parts.geometry = &linked;
	    } else if (linked.name == "Material") {
		const std::string name = Scene::nameOf (linked);

		parts.materials.push_back (name);
		findDiffuseTexture (scene, link.source, name, textures);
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
	    const std::map<std::string, std::string>& textures, const Bases& bases
	) : obj (obj), layers (layers), transform (transform), parts (parts), textures (textures), bases (bases) { }

	void write (const std::vector<double>& polygonIndex) {
	    std::vector<size_t> current;

	    for (size_t i = 0; i < polygonIndex.size (); i++) {
		current.push_back (i);

		if (static_cast<long> (polygonIndex[i]) >= 0) {
		    continue;
		}

		writePolygon (polygonIndex, current);
		corner += current.size ();
		polygon++;
		polygons++;
		current.clear ();
	    }
	}

	std::string text () const { return faces.str (); }

	size_t polygonCount () const { return polygons; }

	size_t normalCount () const { return normalsWritten; }

	size_t tangentCount () const { return tangentsWritten; }

    private:
	std::ostream& obj;
	const Layers& layers;
	const NodeTransform& transform;
	const ModelParts& parts;
	const std::map<std::string, std::string>& textures;
	const Bases& bases;

	std::ostringstream faces;
	size_t normalsWritten = 0, tangentsWritten = 0;
	size_t corner = 0, polygon = 0, polygons = 0;
	std::string currentMaterial = "\x01";
	std::string currentMaterialId = "\x01";

	long materialOf () const {
	    const Layer& layer = layers.materials;

	    if (layer.mapping == "AllSame" && layer.values != nullptr && !layer.values->empty ()) {
		return layer.index != nullptr && !layer.index->empty () ? static_cast<long> ((*layer.index)[0])
									: static_cast<long> ((*layer.values)[0]);
	    }

	    if (layer.mapping == "ByPolygon" && layer.values != nullptr && polygon < layer.values->size ()) {
		return static_cast<long> ((*layer.values)[polygon]);
	    }

	    return -1;
	}

	void writePolygon (const std::vector<double>& polygonIndex, const std::vector<size_t>& current) {
	    const long material = materialOf ();
	    const std::string name = material >= 0 && static_cast<size_t> (material) < parts.materials.size ()
		? parts.materials[static_cast<size_t> (material)]
		: std::string ();

	    // RemoveRedundantMaterials folds materials that are the same in everything, so the name (with the texture)
	    // stands for the material
	    const auto texture = textures.find (name);
	    const std::string materialId = material >= 0
		? name + '|' + (texture != textures.end () ? texture->second : std::string ())
		: std::string ("-");

	    if (name != currentMaterial || materialId != currentMaterialId) {
		faces << "lwegroup " << materialId << ' ' << layers.vertexFormat () << '\n';
		faces << "usemtl " << name << '\n';
		currentMaterial = name;
		currentMaterialId = materialId;
	    }

	    faces << 'f';

	    for (const size_t k : current) {
		const long code = static_cast<long> (polygonIndex[k]);

		writeCorner (corner + (k - current.front ()), static_cast<size_t> (code < 0 ? ~code : code));
	    }

	    faces << '\n';
	}

	void writeCorner (size_t cornerNumber, size_t vertex) {
	    const long uv = slotOf (layers.uvs, cornerNumber, polygon, vertex);
	    const long normal = slotOf (layers.normals, cornerNumber, polygon, vertex);
	    const long uv2 = slotOf (layers.uvs2, cornerNumber, polygon, vertex);

	    faces << ' ' << bases.vertex + vertex + 1;

	    if (uv >= 0 || normal >= 0 || uv2 >= 0) {
		faces << '/';

		if (uv >= 0) {
		    faces << bases.uv + static_cast<size_t> (uv) + 1;
		}
	    }

	    bool normalWritten = false;

	    if (normal >= 0 && layers.normals.values != nullptr
		&& static_cast<size_t> (normal) * 3 + 2 < layers.normals.values->size ()) {
		normalWritten = true;
		writeVector (obj, "vn", transform.turn (vectorAt (layers.normals, normal)));
		faces << '/' << bases.normal + normalsWritten + 1;
		normalsWritten++;
	    } else if (uv2 >= 0) {
		faces << '/';
	    }

	    if (uv2 >= 0) {
		faces << '/' << bases.uv2 + static_cast<size_t> (uv2) + 1;
	    }

	    if (layers.fileTangents && normalWritten) {
		writeTangent (cornerNumber, vertex, normal, uv2 < 0);
	    }
	}

	// the binormal is the file's or normal x tangent
	void writeTangent (size_t cornerNumber, size_t vertex, long normal, bool closeUv2) {
	    const Vec3f n = vectorAt (layers.normals, normal);
	    const Vec3f t = vectorAt (layers.tangents, slotOf (layers.tangents, cornerNumber, polygon, vertex));
	    const Vec3f b = layers.binormals.values != nullptr
		? vectorAt (layers.binormals, slotOf (layers.binormals, cornerNumber, polygon, vertex))
		: Vec3f { n[1] * t[2] - n[2] * t[1], n[2] * t[0] - n[0] * t[2], n[0] * t[1] - n[1] * t[0] };

	    writeVector (obj, "vtan", transform.turn (t));
	    writeVector (obj, "vbit", transform.turn (b));

	    if (closeUv2) {
		faces << '/';
	    }

	    faces << '/' << bases.tangent + tangentsWritten + 1 << '/' << bases.tangent + tangentsWritten + 1;
	    tangentsWritten++;
	}
    };
}

std::string fbxToObj (const std::string& fbx, std::string& mtl) {
    const std::vector<Node> roots = Fbx::parseTree (fbx);
    Scene scene = readScene (roots);
    std::ostringstream obj;
    std::map<std::string, std::string> textures;
    Bases bases;
    size_t polygons = 0;

    for (const Node* model : scene.models) {
	const int64_t modelId = model->properties[0].integer;
	const ModelParts parts = findModelParts (scene, modelId, textures);

	if (parts.geometry == nullptr) {
	    continue;
	}

	const auto* coordinateValues = arrayOf (parts.geometry->child ("Vertices"));
	const auto* cornerValues = arrayOf (parts.geometry->child ("PolygonVertexIndex"));

	if (coordinateValues == nullptr || cornerValues == nullptr) {
	    continue;
	}

	const NodeTransform transform (scene.worldOf (modelId));
	const Layers layers (*parts.geometry);
	const auto& coordinates = *coordinateValues;

	writeVertices (obj, coordinates, transform);

	// texture coordinates are written once; normals per corner, already turned
	writeTextureCoordinates (obj, "vt", layers.uvs);
	writeTextureCoordinates (obj, "vt2", layers.uvs2);

	FaceWriter faces (obj, layers, transform, parts, textures, bases);

	faces.write (*cornerValues);
	obj << faces.text ();
	polygons += faces.polygonCount ();
	bases.vertex += coordinates.size () / 3;
	bases.uv += layers.uvs.values != nullptr ? layers.uvs.values->size () / 2 : 0;
	bases.uv2 += layers.uvs2.values != nullptr ? layers.uvs2.values->size () / 2 : 0;
	bases.normal += faces.normalCount ();
	bases.tangent += faces.tangentCount ();
    }

    if (polygons == 0) {
	throw std::runtime_error ("the FBX file has no polygons");
    }

    for (const auto& [name, file] : textures) {
	mtl += "newmtl " + name + "\nmap_Kd " + file + "\n";
    }

    return "mtllib fbx.mtl\n" + obj.str ();
}
}
