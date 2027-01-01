#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <string>
#include <vector>

#include <zlib.h>

#include "WallpaperEngine/Editor/FbxReader.h"
#include "WallpaperEngine/Editor/FbxTree.h"
#include "WallpaperEngine/Editor/ModelCompiler.h"

using namespace WallpaperEngine::Editor;
using Catch::Matchers::WithinAbs;

namespace {
const char* ASCII_QUAD = R"(; FBX 7.4.0 project file
Objects:  {
	Geometry: 100, "Geometry::", "Mesh" {
		Vertices: *12 {
			a: 0,0,0,2,0,0,2,2,0,0,2,0
		}
		PolygonVertexIndex: *4 {
			a: 0,1,2,-4
		}
		LayerElementNormal: 0 {
			MappingInformationType: "ByPolygonVertex"
			ReferenceInformationType: "Direct"
			Normals: *12 {
				a: 0,0,1,0,0,1,0,0,1,0,0,1
			}
		}
		LayerElementUV: 0 {
			MappingInformationType: "ByPolygonVertex"
			ReferenceInformationType: "IndexToDirect"
			UV: *8 {
				a: 0,0,1,0,1,1,0,1
			}
			UVIndex: *4 {
				a: 0,1,2,3
			}
		}
		LayerElementMaterial: 0 {
			MappingInformationType: "AllSame"
			ReferenceInformationType: "IndexToDirect"
			Materials: *1 {
				a: 0
			}
		}
	}
	Model: 200, "Model::quad", "Mesh" {
		Properties70:  {
			P: "Lcl Translation", "Lcl Translation", "", "A", 10,20,30
		}
	}
	Material: 300, "Material::red", "" {
	}
	Material: 301, "Material::unused", "" {
	}
	Texture: 400, "Texture::t", "" {
		RelativeFilename: "maps\wood.png"
	}
}
Connections:  {
	C: "OO", 200, 0
	C: "OO", 100, 200
	C: "OO", 300, 200
	C: "OP", 400, 300, "DiffuseColor"
}
)";

struct Tree {
    std::string name;
    std::vector<std::string> properties;
    std::vector<Tree> children;

    [[nodiscard]] std::string write (size_t at) const {
	std::string list;

	for (const auto& p : properties) {
	    list += p;
	}

	std::string kids;
	size_t next = at + 13 + name.size () + list.size ();

	for (const Tree& child : children) {
	    const std::string bytes = child.write (next);

	    kids += bytes;
	    next += bytes.size ();
	}

	if (!children.empty ()) {
	    kids.append (13, '\0');
	}

	const auto end = static_cast<uint32_t> (at + 13 + name.size () + list.size () + kids.size ());
	const auto count = static_cast<uint32_t> (properties.size ());
	const auto length = static_cast<uint32_t> (list.size ());
	std::string out;

	out.append (reinterpret_cast<const char*> (&end), 4);
	out.append (reinterpret_cast<const char*> (&count), 4);
	out.append (reinterpret_cast<const char*> (&length), 4);
	out.push_back (static_cast<char> (name.size ()));

	return out + name + list + kids;
    }
};

std::string property (char type, const void* payload, size_t size) {
    return std::string (1, type) + std::string (static_cast<const char*> (payload), size);
}

std::string integer64 (int64_t v) { return property ('L', &v, 8); }
std::string real (double v) { return property ('D', &v, 8); }

std::string text (const std::string& s) {
    const auto n = static_cast<uint32_t> (s.size ());

    return property ('S', &n, 4) + s;
}

std::string array (char type, uint32_t count, uint32_t encoding, const std::string& raw) {
    const auto length = static_cast<uint32_t> (raw.size ());

    return std::string (1, type) + std::string (reinterpret_cast<const char*> (&count), 4)
	+ std::string (reinterpret_cast<const char*> (&encoding), 4)
	+ std::string (reinterpret_cast<const char*> (&length), 4) + raw;
}

std::string packedDoubles (const std::vector<double>& values) {
    const std::string raw (reinterpret_cast<const char*> (values.data ()), values.size () * 8);
    uLongf size = compressBound (static_cast<uLong> (raw.size ()));
    std::string packed (size, '\0');

    compress (
	reinterpret_cast<Bytef*> (packed.data ()), &size, reinterpret_cast<const Bytef*> (raw.data ()),
	static_cast<uLong> (raw.size ())
    );
    packed.resize (size);

    return array ('d', static_cast<uint32_t> (values.size ()), 1, packed);
}

std::string plainInts (const std::vector<int32_t>& values) {
    return array (
	'i', static_cast<uint32_t> (values.size ()), 0,
	std::string (reinterpret_cast<const char*> (values.data ()), values.size () * 4)
    );
}
}

TEST_CASE ("an ASCII FBX becomes the OBJ text of its meshes with the node transform baked in", "[editor][model]") {
    std::string mtl;
    const std::string obj = fbxToObj (ASCII_QUAD, mtl);

    CHECK (obj.find ("v 10 20 30\n") != std::string::npos);
    CHECK (obj.find ("v 12 22 30\n") != std::string::npos);
    CHECK (obj.find ("usemtl red\n") != std::string::npos);
    CHECK (mtl == "newmtl red\nmap_Kd maps\\wood.png\n");

    const ObjModel model = parseObj (obj, mtl, ObjMode::Compiler);

    REQUIRE (model.meshes.size () == 1);
    CHECK (model.meshes[0].material == "wood");
    CHECK (model.meshes[0].vertices.size () == 4 * 12);
    CHECK (model.meshes[0].indices.size () == 6);
    CHECK_THAT (model.bounds[0], WithinAbs (10.0, 1e-6));
    CHECK_THAT (model.bounds[4], WithinAbs (22.0, 1e-6));
    CHECK_THAT (model.meshes[0].vertices[5], WithinAbs (1.0, 1e-6));
}

// compared with resourcecompiler64 2.9.74 byte for byte
TEST_CASE ("materials of one name in an FBX keep their own pictures", "[editor][model]") {
    const auto labels = [] (const std::string& first, const std::string& second) {
	const auto picture = [] (const std::string& id, const std::string& file) {
	    return file.empty () ? std::string ()
				 : "Texture: " + id + ", \"Texture::t\", \"\" { RelativeFilename: \"" + file + "\" }\n";
	};
	const auto link = [] (const std::string& id, const std::string& material, const std::string& file) {
	    return file.empty () ? std::string () : "C: \"OP\", " + id + ", " + material + ", \"DiffuseColor\"\n";
	};
	std::string mtl;
	const std::string obj = fbxToObj (
	    R"(; FBX 7.4.0 project file
Objects: {
Geometry: 100, "Geometry::", "Mesh" {
Vertices: *18 { a: 0,0,0,1,0,0,0,1,0,3,0,0,4,0,0,3,1,0 }
PolygonVertexIndex: *6 { a: 0,1,-3,3,4,-6 }
LayerElementMaterial: 0 {
MappingInformationType: "ByPolygon"
ReferenceInformationType: "IndexToDirect"
Materials: *2 { a: 0,1 }
}
}
Model: 200, "Model::m", "Mesh" { }
Material: 300, "Material::mat.x", "" { }
Material: 301, "Material::mat.x", "" { }
)" + picture ("400", first)
		+ picture ("401", second) + R"(}
Connections: {
C: "OO", 200, 0
C: "OO", 100, 200
C: "OO", 300, 200
C: "OO", 301, 200
)" + link ("400", "300", first)
		+ link ("401", "301", second) + "}\n",
	    mtl
	);
	std::vector<std::string> names;

	for (const auto& mesh : parseObj (obj, mtl, ObjMode::Compiler).meshes) {
	    names.push_back (mesh.material);
	}

	return names;
    };

    CHECK (labels ("a.png", "b.png") == std::vector<std::string> { "a", "b" });
    CHECK (labels ("a.png", "") == std::vector<std::string> { "a", "mat" });
    CHECK (labels ("", "b.png") == std::vector<std::string> { "mat", "b" });
    CHECK (labels ("a.png", "a.png") == std::vector<std::string> { "a" });
    CHECK (labels ("", "") == std::vector<std::string> { "mat" });
}

// compared with resourcecompiler64 2.9.74 byte for byte, and the same on an animated file
TEST_CASE ("the picture an FBX material is named after", "[editor][model]") {
    using Pictures = std::vector<std::pair<std::string, std::string>>;

    const auto label = [] (const Pictures& pictures) {
	std::string file = ASCII_QUAD, textures, links;
	int id = 500;

	for (const auto& [property, name] : pictures) {
	    textures += "Texture: " + std::to_string (id) + ", \"Texture::t\", \"\" {\n"
		+ (name.empty () ? "" : "RelativeFilename: \"" + name + "\"\n") + "FileName: \"C:/other.png\"\n}\n";
	    links += "C: \"OP\", " + std::to_string (id++) + ", 300, \"" + property + "\"\n";
	}

	const std::string old = "\tC: \"OP\", 400, 300, \"DiffuseColor\"\n";

	file.replace (file.find (old), old.size (), links);
	file.insert (file.find ("\tTexture: 400"), textures);

	std::string mtl;
	const std::string obj = fbxToObj (file, mtl);

	return parseObj (obj, mtl, ObjMode::Compiler).meshes.at (0).material;
    };

    CHECK (label ({ { "DiffuseColor", "a.png" }, { "DiffuseColor", "b.png" } }) == "b");
    CHECK (label ({ { "Maya|DiffuseTexture", "b.png" }, { "DiffuseColor", "a.png" } }) == "b");
    CHECK (label ({ { "Maya|baseColor", "a.png" } }) == "a");
    CHECK (label ({ { "3dsMax|Parameters|base_color_map", "a.png" } }) == "a");
    CHECK (label ({ { "DiffuseColor", "a.png" }, { "Maya|baseColor", "b.png" } }) == "a");
    CHECK (label ({ { "TransparentColor", "a.png" } }) == "red");
    CHECK (label ({ { "XDiffuseColorY", "a.png" } }) == "red");
    CHECK (label ({ { "DiffuseColor", "" } }) == "red");
    CHECK (label ({ { "DiffuseColor", "a.png" }, { "DiffuseColor", "" } }) == "red");
}

// compared with resourcecompiler64 2.9.74 byte for byte
TEST_CASE ("the layers of an FBX count as the original's importer takes them", "[editor][model]") {
    const auto modelWith = [] (const std::string& from, const std::string& to) {
	std::string file = ASCII_QUAD;

	file.replace (file.find (from), from.size (), to);

	std::string mtl;
	const std::string obj = fbxToObj (file, mtl);

	return parseObj (obj, mtl, ObjMode::Compiler);
    };
    const std::string normals = R"(			MappingInformationType: "ByPolygonVertex"
			ReferenceInformationType: "Direct"
			Normals: *12 {
				a: 0,0,1,0,0,1,0,0,1,0,0,1
			}
)";
    const auto normalOf = [&] (const std::string& mapping, const std::string& reference, const std::string& values) {
	const ObjModel model = modelWith (
	    normals,
	    "MappingInformationType: \"" + mapping + "\"\nReferenceInformationType: \"" + reference
		+ "\"\nNormals: *1 { a: " + values + " }\n"
	);
	const auto& vertices = model.meshes.at (0).vertices;

	return std::array { vertices.at (3), vertices.at (4), vertices.at (5) };
    };
    const std::array given { 0.0f, 1.0f, 0.0f }, calculated { 0.0f, 0.0f, 1.0f };
    const std::string four = "0,1,0,0,1,0,0,1,0,0,1,0";

    CHECK (normalOf ("ByVertice", "Direct", four) == given);
    CHECK (normalOf ("ByPolygonVertex", "Direct", four) == given);
    CHECK (normalOf ("ByPolygonVertex", "IndexToDirect", four) == given);
    CHECK (normalOf ("ByPolygonVertex", "IndexToDirect", "0,1,0 } NormalsIndex: *4 { a: 0,0,0,0") == given);
    CHECK (normalOf ("ByVertex", "Direct", four) == calculated);
    CHECK (normalOf ("AllSame", "Direct", "0,1,0") == calculated);
    CHECK (normalOf ("ByPolygon", "Direct", "0,1,0") == calculated);
    CHECK (normalOf ("ByPolygonVertex", "Direct", "0,1,0,0,1,0,0,1,0") == calculated);
    CHECK (normalOf ("ByPolygonVertex", "Index", "0,1,0 } NormalsIndex: *4 { a: 0,0,0,0") == calculated);
    CHECK (normalOf ("ByPolygonVertex", "IndexToDirect", "0,1,0 } NormalsIndex: *3 { a: 0,0,0") == calculated);
    // one without a length costs the mesh all of them
    CHECK (normalOf ("ByPolygonVertex", "Direct", "0,1,0,0,1,0,0,1,0,0,0,0") == calculated);

    const auto uvs = modelWith ("a: 0,1,2,3", "a: 1,1,2,-1").meshes.at (0);
    bool corner = false;

    for (size_t v = 0; v < uvs.vertices.size (); v += 12) {
	corner = corner
	    || (uvs.vertices[v] == 10.0f && uvs.vertices[v + 1] == 22.0f && uvs.vertices[v + 10] == 0.0f
		&& uvs.vertices[v + 11] == 1.0f);
    }

    CHECK (corner);
}

// compared with resourcecompiler64 2.9.74 byte for byte
TEST_CASE ("the meshes of an FBX come in the order of its nodes and materials", "[editor][model]") {
    std::string file = ASCII_QUAD;
    const std::string models = "\tMaterial: 300,";

    // 201 hangs on 202, which comes first; nothing holds 203
    file.insert (
	file.find (models),
	"Model: 201, \"Model::b\", \"Mesh\" { Properties70: { P: \"Lcl Translation\", \"\", \"\", \"A\", 1,0,0 } }\n"
	"Model: 202, \"Model::c\", \"Null\" { Properties70: { P: \"Lcl Translation\", \"\", \"\", \"A\", 0,5,0 } }\n"
	"Model: 203, \"Model::d\", \"Mesh\" { }\n"
    );
    file.replace (
	file.find ("\tC: \"OO\", 200, 0\n"), 18,
	"C: \"OO\", 202, 0\nC: \"OO\", 200, 0\nC: \"OO\", 201, 202\nC: \"OO\", 100, 201\nC: \"OO\", 100, 203\n"
	"C: \"OO\", 301, 201\n"
    );

    std::string mtl;
    const ObjModel model = parseObj (fbxToObj (file, mtl), mtl, ObjMode::Compiler);

    REQUIRE (model.meshes.size () == 2);
    CHECK (model.meshes[0].material == "unused");
    CHECK (model.meshes[0].vertices[0] == 1.0f);
    CHECK (model.meshes[0].vertices[1] == 5.0f);
    CHECK (model.meshes[1].material == "wood");
    CHECK (model.meshes[1].vertices[0] == 10.0f);
}

TEST_CASE ("a binary FBX is read with packed arrays and 64 bit ids", "[editor][model]") {
    const int64_t modelId = 5000000000LL, geometryId = 5000000001LL;
    const Tree geometry { "Geometry",
			  { integer64 (geometryId), text ("Geometry"), text ("Mesh") },
			  { { "Vertices", { packedDoubles ({ 0, 0, 0, 1, 0, 0, 0, 1, 0 }) }, {} },
			    { "PolygonVertexIndex", { plainInts ({ 0, 1, -3 }) }, {} } } };
    const Tree scale { "P",
		       { text ("Lcl Scaling"), text ("Lcl Scaling"), text (""), text ("A"), real (3.0), real (3.0),
			 real (3.0) },
		       {} };
    const Tree model { "Model",
		       { integer64 (modelId), text ("quad"), text ("Mesh") },
		       { { "Properties70", {}, { scale } } } };
    const Tree link { "C", { text ("OO"), integer64 (geometryId), integer64 (modelId) }, {} };
    const Tree objects { "Objects", {}, { model, geometry } };
    const Tree connections { "Connections", {}, { link } };
    // Assimp reads an array of bytes ('c') too
    const Tree bytes { "Extra", { array ('c', 4, 0, "abcd") }, {} };
    std::string file ("Kaydara FBX Binary  \0\x1a\0", 23);
    const uint32_t version = 7400;

    file.append (reinterpret_cast<const char*> (&version), 4);
    file += bytes.write (file.size ());
    file += objects.write (file.size ());
    file += connections.write (file.size ());
    file.append (13, '\0');

    std::string mtl;
    const std::string obj = fbxToObj (file, mtl);

    CHECK (obj.find ("v 0 0 0\n") != std::string::npos);
    CHECK (obj.find ("v 3 0 0\n") != std::string::npos);
    CHECK (obj.find ("v 0 3 0\n") != std::string::npos);
    CHECK_THROWS (fbxToObj ("not an fbx", mtl));
}

TEST_CASE ("a binary FBX whose records reach out of each other or their lists is refused", "[editor][model]") {
    const auto header = [] (uint32_t end, uint32_t count, uint32_t length) {
	std::string out;

	for (const uint32_t value : { end, count, length }) {
	    out.append (reinterpret_cast<const char*> (&value), 4);
	}

	return out + '\0';
    };
    std::string start = "Kaydara FBX Binary  ";
    const uint32_t version = 7400;

    start.append ("\0\x1a\0", 3);
    start.append (reinterpret_cast<const char*> (&version), 4);
    REQUIRE (start.size () == 27);

    const std::string number = integer64 (1);

    CHECK (
	Fbx::parseTree (start + header (62, 1, 9) + number + header (62, 0, 0) + std::string (13, '\0')).size () == 1
    );
    CHECK_THROWS (Fbx::parseTree (start + header (53, 0, 0) + header (66, 0, 0) + std::string (26, '\0')));
    CHECK_THROWS (Fbx::parseTree (start + header (49, 1, 0xFFFFFFF0u) + number + std::string (13, '\0')));
    CHECK_THROWS (Fbx::parseTree (start + header (49, 1, 3) + number + std::string (13, '\0')));
}

TEST_CASE (
    "the compiler's mode makes a mesh for every vertex format of a material, formats ascending", "[editor][model]"
) {
    // `lwegroup <material> <format>` is what fbxToObj writes for a mesh: format 0x103 has texture coordinates, 3 has
    // none
    const std::string obj = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nvt 0 0\nvt 1 0\nvt 0 1\n"
			    "lwegroup red|a 259\nusemtl red\nf 1/1/1 2/2/1 3/3/1\n"
			    "lwegroup red|a 3\nusemtl red\nf 1//1 2//1 3//1\n"
			    "lwegroup red|a 259\nusemtl red\nf 2/1/1 3/2/1 1/3/1\n"
			    "lwegroup blue|a 259\nusemtl blue\nf 2/1/1 3/2/1 1/3/1\n";
    const ObjModel model = parseObj (obj, "newmtl red\nmap_Kd a.png\nnewmtl blue\nmap_Kd a.png\n", ObjMode::Compiler);

    // another material with the same picture keeps a mesh of its own
    REQUIRE (model.meshes.size () == 3);
    CHECK (model.meshes[2].material == "a");
    CHECK (model.meshes[2].vertices.size () == 3 * 12);
    CHECK (model.meshes[0].material == "a");
    CHECK (model.meshes[0].vertices.size () == 3 * 12);
    CHECK (model.meshes[1].vertices.size () == 6 * 12);
    CHECK (model.meshes[1].material == "a");
}

TEST_CASE (
    "tangents and bitangents of an FBX corner skip the tangent calculation, the bitangent is flipped like the v",
    "[editor][model]"
) {
    const std::string obj = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nvt 0 0\nvt 1 0\nvt 0 1\n"
			    "vtan 0 1 0\nvbit 1 0 0\nvtan 0 1 0.5\nvbit 1 0.5 0\n"
			    "lwegroup m 262\nusemtl m\nf 1/1/1//1/1 2/2/1//1/1 3/3/1//2/2\n";
    const ObjModel model = parseObj (obj, "", ObjMode::Compiler);

    REQUIRE (model.meshes.size () == 1);
    REQUIRE (model.meshes[0].vertices.size () == 3 * 12);
    CHECK_THAT (model.meshes[0].vertices[6], WithinAbs (0.0, 1e-6));
    CHECK_THAT (model.meshes[0].vertices[7], WithinAbs (1.0, 1e-6));
    CHECK_THAT (model.meshes[0].vertices[9], WithinAbs (1.0, 1e-6));
}

TEST_CASE ("tangents of an FBX that are all alike are calculated from the texture", "[editor][model]") {
    const std::string start = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nvt 0 0\nvt 1 0\nvt 0 1\n";
    const std::string face = "lwegroup m 262\nusemtl m\n";
    const ObjModel none = parseObj (start + face + "f 1/1/1 2/2/1 3/3/1\n", "", ObjMode::Compiler);

    // empty ones, and a wall whose bitangents all point up
    for (const std::string& given : { std::string ("vtan 0 0 0\nvbit 0 0 0\nvtan 0 0 0\nvbit 0 0 0\n"),
				      std::string ("vtan 0 1 0\nvbit 0 0 1\nvtan 1 0 0\nvbit 0 0 1\n") }) {
	const ObjModel model
	    = parseObj (start + given + face + "f 1/1/1//1/1 2/2/1//1/1 3/3/1//2/2\n", "", ObjMode::Compiler);

	REQUIRE (model.meshes.size () == 1);
	CHECK (model.meshes[0].vertices == none.meshes.at (0).vertices);
    }
}

TEST_CASE ("tangents that only some corners of a mesh have are calculated for all of them", "[editor][model]") {
    const std::string start = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nvt 0 0\nvt 1 0\nvt 0 1\n"
			      "vtan 0 1 0\nvbit 1 0 0\nlwegroup m 262\nusemtl m\n";
    const std::string bare = "f 1/1/1 2/2/1 3/3/1\n";
    // the line makes the triangles get corners of their own
    const std::string line = "f 1/1/1 2/2/1\n";
    const ObjModel mixed
	= parseObj (start + bare + "f 1/1/1//1/1 2/2/1//1/1 3/3/1//1/1\n" + line, "", ObjMode::Compiler);
    const ObjModel none = parseObj (start + bare + bare + line, "", ObjMode::Compiler);

    REQUIRE (mixed.meshes.size () == 1);
    REQUIRE (none.meshes.size () == 1);
    CHECK (mixed.meshes[0].vertices == none.meshes[0].vertices);
}

TEST_CASE ("a vertex with a zero tangent gets the tangent 1 0 0 and the handedness -1", "[editor][model]") {
    const std::string obj
	= "v 0 0 0\nv 0 0 0\nv 0 0 0\nvn 0 0 1\nvt 0 0\nvt 1 0\nvt 0 1\nusemtl m\nf 1/1/1 2/2/1 3/3/1\n";
    const ObjModel model = parseObj (obj, "", ObjMode::Compiler);

    REQUIRE (model.meshes.size () == 1);
    CHECK_THAT (model.meshes[0].vertices[6], WithinAbs (1.0, 1e-6));
    CHECK_THAT (model.meshes[0].vertices[7], WithinAbs (0.0, 1e-6));
    CHECK_THAT (model.meshes[0].vertices[9], WithinAbs (-1.0, 1e-6));
}

TEST_CASE ("an FBX that lists several materials for all polygons means the first of the model", "[editor][model]") {
    const auto materialWith = [] (const std::string& list) {
	std::string file = ASCII_QUAD;
	const std::string one = "Materials: *1 {\n\t\t\t\ta: 0\n", hung = "\tC: \"OO\", 300, 200\n";

	file.replace (file.find (one), one.size (), "Materials: *1 {\n\t\t\t\ta: " + list + "\n");
	file.replace (file.find (hung), hung.size (), hung + "\tC: \"OO\", 301, 200\n");

	std::string mtl;
	const std::string obj = fbxToObj (file, mtl);

	return parseObj (obj, mtl, ObjMode::Compiler).meshes.at (0).material;
    };

    CHECK (materialWith ("0") == "wood");
    CHECK (materialWith ("1") == "unused");
    CHECK (materialWith ("1,1") == "wood");
}

TEST_CASE ("an FBX colour layer reaches the compiler's mesh as one colour a corner", "[editor][model]") {
    std::string quad = ASCII_QUAD;
    const std::string layer = R"(		LayerElementColor: 0 {
			MappingInformationType: "ByPolygonVertex"
			ReferenceInformationType: "IndexToDirect"
			Colors: *8 {
				a: 1,0,0,1,0,0,1,0.5
			}
			ColorIndex: *4 {
				a: 0,0,1,1
			}
		}
		LayerElementMaterial: 0 {)";

    quad.replace (
	quad.find ("\t\tLayerElementMaterial: 0 {"), std::string ("\t\tLayerElementMaterial: 0 {").size (), layer
    );

    std::string mtl;
    const std::string obj = fbxToObj (quad, mtl);

    CHECK (obj.find ("vc 1 0 0 1\n") != std::string::npos);
    CHECK (obj.find ("vc 0 0 1 0.5\n") != std::string::npos);
    // the colour bit of assimp's vertex format
    CHECK (obj.find ("lwegroup red|maps\\wood.png|0 16777475\n") != std::string::npos);

    const ObjModel model = parseObj (obj, mtl, ObjMode::Compiler);

    REQUIRE (model.meshes.size () == 1);
    CHECK (model.hasVertexColors);
    CHECK (model.hasVertexAlpha);
    REQUIRE (model.meshes[0].colors.size () == 4 * 4);
}

TEST_CASE ("a second FBX colour layer only keeps vertices apart", "[editor][model]") {
    const std::string element = "\t\tLayerElementMaterial: 0 {";
    const auto cornersWith = [&element] (const std::string& second) {
	std::string quads = ASCII_QUAD;
	const auto layer = [] (int set, const std::string& index) {
	    return "\t\tLayerElementColor: " + std::to_string (set)
		+ " {\n\t\t\tMappingInformationType: \"ByPolygonVertex\"\n"
		  "\t\t\tReferenceInformationType: \"IndexToDirect\"\n"
		  "\t\t\tColors: *8 {\n\t\t\t\ta: 1,0,0,1,0,0,1,1\n\t\t\t}\n"
		  "\t\t\tColorIndex: *4 {\n\t\t\t\ta: "
		+ index + "\n\t\t\t}\n\t\t}\n";
	};

	quads.replace (quads.find (element), element.size (), layer (0, "0,0,0,0") + layer (1, second) + element);

	std::string mtl;

	return fbxToObj (quads, mtl);
    };
    const std::string obj = cornersWith ("0,1,-1,0");

    CHECK (obj.find ("vc 1 0 0 1\nvcmore 0 0 1 1\n") != std::string::npos);
    CHECK (obj.find ("vc 1 0 0 1\nvcmore 0 0 0 0\n") != std::string::npos);
    CHECK (obj.find ("lwegroup red|maps\\wood.png|0 50331907\n") != std::string::npos);
}
