#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <string>
#include <vector>

#include <zlib.h>

#include "WallpaperEngine/Editor/FbxReader.h"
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
    std::string file ("Kaydara FBX Binary  \0\x1a\0", 23);
    const uint32_t version = 7400;

    file.append (reinterpret_cast<const char*> (&version), 4);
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

TEST_CASE (
    "the compiler's mode makes a mesh for every vertex format of a material, formats ascending", "[editor][model]"
) {
    // `lwegroup <material> <format>` is what fbxToObj writes for a mesh: format 0x103 has texture coordinates, 3 has
    // none
    const std::string obj = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nvt 0 0\nvt 1 0\nvt 0 1\n"
			    "lwegroup red|a 259\nusemtl red\nf 1/1/1 2/2/1 3/3/1\n"
			    "lwegroup red|a 3\nusemtl red\nf 1//1 2//1 3//1\n"
			    "lwegroup blue|a 259\nusemtl blue\nf 2/1/1 3/2/1 1/3/1\n";
    const ObjModel model = parseObj (obj, "newmtl red\nmap_Kd a.png\nnewmtl blue\nmap_Kd a.png\n", ObjMode::Compiler);

    REQUIRE (model.meshes.size () == 2);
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
			    "vtan 0 1 0\nvbit 1 0 0\n"
			    "lwegroup m 262\nusemtl m\nf 1/1/1//1/1 2/2/1//1/1 3/3/1//1/1\n";
    const ObjModel model = parseObj (obj, "", ObjMode::Compiler);

    REQUIRE (model.meshes.size () == 1);
    REQUIRE (model.meshes[0].vertices.size () == 3 * 12);
    CHECK_THAT (model.meshes[0].vertices[6], WithinAbs (0.0, 1e-6));
    CHECK_THAT (model.meshes[0].vertices[7], WithinAbs (1.0, 1e-6));
    CHECK_THAT (model.meshes[0].vertices[9], WithinAbs (1.0, 1e-6));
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
