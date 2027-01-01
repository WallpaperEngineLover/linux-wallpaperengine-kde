#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

#include <cmath>
#include <zlib.h>

#include "WallpaperEngine/Editor/ModelCompiler.h"
#include "WallpaperEngine/Render/Objects/PuppetMeshFile.h"

using namespace WallpaperEngine::Editor;
using namespace WallpaperEngine::Render::Objects;

namespace {
const char* CUBE = R"(# a cube of side 2 with quads, no normals
mtllib cube.mtl
v -1 -1 -1
v  1 -1 -1
v  1  1 -1
v -1  1 -1
v -1 -1  1
v  1 -1  1
v  1  1  1
v -1  1  1
vt 0 0
vt 1 0
vt 1 1
vt 0 1
usemtl red
f 1/1 2/2 3/3 4/4
f 5/1 6/2 7/3 8/4
usemtl plain
f 1/1 2/2 6/3 5/4
f 4 3 7 8
)";

const char* MTL = R"(newmtl red
Kd 0.8 0.1 0.1
map_Kd -s 1 1 1 red.png
newmtl plain
Kd 1 1 1
)";
}

TEST_CASE ("an obj becomes meshes by material, centred and one unit large", "[editor][model]") {
    const ObjModel model = parseObj (CUBE, MTL);

    REQUIRE (model.meshes.size () == 2);
    CHECK (model.originalSize == 2.0f);
    CHECK (model.meshes[0].material == "red");
    CHECK (model.meshes[0].vertices.size () == 8 * 12);
    CHECK (model.meshes[0].indices.size () == 12);
    CHECK (model.meshes[1].material == "plain");
    CHECK (model.materials.at ("red").texture == "red.png");
    CHECK (model.materials.at ("red").diffuse[0] == 0.8f);
    CHECK (objMaterialLibraries (CUBE) == std::vector<std::string> { "cube.mtl" });
    CHECK (
	objMaterialLibraries ("mtllib a.mtl\no x\nmtllib a.mtl\nmtllib b.mtl\nmtllib a.mtl\n")
	== std::vector<std::string> { "a.mtl", "b.mtl", "a.mtl" }
    );

    for (const ObjMesh& mesh : model.meshes) {
	for (size_t v = 0; v < mesh.vertices.size (); v += 12) {
	    for (size_t axis = 0; axis < 3; axis++) {
		CHECK (std::abs (mesh.vertices[v + axis]) == 0.5f);
	    }

	    const float* normal = &mesh.vertices[v + 3];
	    const float* tangent = &mesh.vertices[v + 6];

	    CHECK (
		std::abs (std::sqrt (normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]) - 1.0f)
		< 1e-4f
	    );
	    CHECK (
		std::abs (
		    std::sqrt (tangent[0] * tangent[0] + tangent[1] * tangent[1] + tangent[2] * tangent[2]) - 1.0f
		)
		< 1e-4f
	    );
	    CHECK (std::abs (normal[0] * tangent[0] + normal[1] * tangent[1] + normal[2] * tangent[2]) < 1e-3f);
	    CHECK (mesh.vertices[v + 9] == -1.0f);
	}
    }

    CHECK (model.meshes[0].vertices[11] == 1.0f);
}

TEST_CASE (
    "an obj with normals keeps them and a corner with a new texture coordinate is a new vertex", "[editor][model]"
) {
    const ObjModel model = parseObj (R"(v 0 0 0
v 1 0 0
v 0 1 0
vt 0 0
vt 1 0
vt 0 1
vt 1 1
vn 0 0 1
f 1/1/1 2/2/1 3/3/1
f 3/4/1 2/2/1 1/1/1
f -3/1/1 -2/2/1 -1/3/1
)");

    REQUIRE (model.meshes.size () == 1);
    CHECK (model.meshes[0].material.empty ());
    CHECK (model.meshes[0].vertices.size () == 4 * 12);
    CHECK (model.meshes[0].indices.size () == 9);
    CHECK (model.meshes[0].vertices[5] == 1.0f);
}

TEST_CASE ("an obj can break its lines and list its vertices behind the faces", "[editor][model]") {
    const std::string list = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\n";
    const ObjModel plain = parseObj (list + "usemtl a\nf 1//1 2//1 3//1\n");

    for (const std::string& text :
	 { "# from C:\\\n" + list + "usemtl a\nf 1//1 2//1 \\\n3//1\n",
	   std::string ("v 0 0 0\r\nv 1 0 \\\r\n0\r\nv 0 1 0\r\nvn 0 0 1\r\nusemtl a\r\nf -3//-1 -2//-1 -1//-1\r\n"),
	   "usemtl a\nf 1//1 2//1 3//1\nusemtl b\n" + list, list + "usemtl a\nf 1//7 2//7 3//7\n",
	   list + "lwegroup a|0 1\nusemtl a\nf 1 2 3\n" }) {
	CAPTURE (text);

	const ObjModel model = parseObj (text);

	REQUIRE (model.meshes.size () == 1);
	CHECK (model.meshes[0].material == "a");
	CHECK (model.meshes[0].vertices == plain.meshes.at (0).vertices);
	CHECK (model.meshes[0].indices == plain.meshes[0].indices);
    }

    CHECK_THROWS_WITH (parseObj (list + "f 1 2 x\n"), "a face with an invalid index");
}

TEST_CASE ("the compiled model reads back like the library's static models", "[editor][model]") {
    const ObjModel model = parseObj (CUBE, MTL);
    const auto bytes = compileStaticModel (model, [] (const std::string& material) {
	return "materials/models/cube/" + material + ".json";
    });
    const std::vector<char> data (bytes.begin (), bytes.end ());
    const auto read = readMdlvMeshes (data);

    CHECK (read.version == 14);
    REQUIRE (read.meshes.size () == 2);
    CHECK (read.meshes[0].materials == std::vector<std::string> { "materials/models/cube/red.json" });
    CHECK (read.meshes[0].format == 0xf);
    CHECK (read.meshes[0].flags == 0);
    CHECK (read.meshes[0].vertices.second == 8 * 48);
    CHECK (read.meshes[0].indices.second == 12 * 2);
    CHECK (read.meshes[1].vertices.second == 8 * 48);
    CHECK (read.end == bytes.size () - 1);
}

TEST_CASE ("a file without triangles or with a bad face is refused", "[editor][model]") {
    CHECK_THROWS (parseObj ("v 0 0 0\nv 1 0 0\n"));
    CHECK_THROWS (parseObj ("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 9\n"));
    CHECK_THROWS (compileStaticModel ({}, [] (const std::string&) { return std::string (); }));
}

namespace {
// the cube of `tools/wecompare/probes/compile_obj.py`: six quads with their own normals and texture coordinates
std::string compilerCube (bool normals, bool uvs, bool mirror = false) {
    static const int faces[6][4]
	= { { 1, 2, 3, 4 }, { 5, 8, 7, 6 }, { 1, 5, 6, 2 }, { 2, 6, 7, 3 }, { 3, 7, 8, 4 }, { 5, 1, 4, 8 } };
    std::string text = "mtllib cube.mtl\n";

    for (const char* corner : { "-1 -1 -1", "1 -1 -1", "1 1 -1", "-1 1 -1", "-1 -1 1", "1 -1 1", "1 1 1", "-1 1 1" }) {
	text += std::string ("v ") + corner + "\n";
    }

    if (uvs) {
	text += mirror ? "vt 1 0\nvt 0 0\nvt 0 1\nvt 1 1\n" : "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n";
    }

    if (normals) {
	text += "vn 0 0 -1\nvn 0 0 1\nvn 0 -1 0\nvn 1 0 0\nvn 0 1 0\nvn -1 0 0\n";
    }

    text += "usemtl red\n";

    for (int f = 0; f < 6; f++) {
	text += "f";

	for (int k = 0; k < 4; k++) {
	    text += " " + std::to_string (faces[f][k]);

	    if (uvs) {
		text += "/" + std::to_string (k + 1);
	    }

	    if (normals) {
		text += std::string (uvs ? "" : "/") + "/" + std::to_string (f + 1);
	    }
	}

	text += "\n";
    }

    return text;
}

std::vector<float> floatsOf (const std::vector<uint8_t>& bytes, size_t offset, size_t count) {
    std::vector<float> out (count);

    std::memcpy (out.data (), bytes.data () + offset, count * sizeof (float));

    return out;
}
}

TEST_CASE (
    "the compiler's obj mode keeps size and place and writes MDLV0026 like resourcecompiler64 2.9", "[editor][model]"
) {
    // real compiler (Wine) and the real editor's import (Windows VM) gave these bytes for this cube: 1323 bytes, 24
    // vertices (2.8.42's MDLV0023; 2.9.50 writes the same with the version 26 tail, 8 bytes more)
    const ObjModel model = parseObj (compilerCube (true, true), "newmtl red\nKd 0.8 0.2 0.2\n", ObjMode::Compiler);
    const auto bytes = compileStaticModel26 (model, [] (const std::string& material) {
	return "materials/models/cube/" + material + ".json";
    });

    REQUIRE (model.meshes.size () == 1);
    CHECK (model.meshes[0].vertices.size () == 24 * 12);
    CHECK (model.meshes[0].indices.size () == 36);
    CHECK (bytes.size () == 1331);
    CHECK (std::string (bytes.begin (), bytes.begin () + 8) == "MDLV0026");
    CHECK (model.bounds == std::array<float, 6> { -1, -1, -1, 1, 1, 1 });

    const size_t material = 9 + 12;
    const size_t afterName = material + std::string ("materials/models/cube/red.json").size () + 1;
    const auto first = floatsOf (bytes, afterName + 4 + 24 + 8, 12);

    CHECK (bytes[afterName + 4 + 24] == 0x0f);
    CHECK (first == std::vector<float> { -1, -1, -1, 0, 0, -1, 1, 0, 0, 1, 0, 1 });

    CHECK (std::all_of (bytes.end () - 7, bytes.end (), [] (uint8_t b) { return b == 0; }));
}

TEST_CASE ("the compiler's obj mode computes what the file leaves out like the real one", "[editor][model]") {
    SECTION ("no normals: the angle weighted face normals at the position, a vertex for every face's corner") {
	const ObjModel model = parseObj (compilerCube (false, true), "", ObjMode::Compiler);
	const auto& v = model.meshes[0].vertices;

	CHECK (v.size () == 24 * 12);
	CHECK_THAT (v[3], Catch::Matchers::WithinAbs (0.57735, 1e-5));
	CHECK_THAT (v[4], Catch::Matchers::WithinAbs (0.57735, 1e-5));
	CHECK_THAT (v[5], Catch::Matchers::WithinAbs (0.57735, 1e-5));
	CHECK_THAT (v[3] * v[6] + v[4] * v[7] + v[5] * v[8], Catch::Matchers::WithinAbs (0.0, 1e-5));
    }

    SECTION ("neither: the corners merge by position, the tangent is (1, 0, 0) and w 1") {
	const ObjModel model = parseObj (compilerCube (false, false), "", ObjMode::Compiler);
	const auto& v = model.meshes[0].vertices;

	CHECK (v.size () == 8 * 12);
	CHECK (v[6] == 1.0f);
	CHECK (v[7] == 0.0f);
	CHECK (v[9] == 1.0f);
	CHECK (v[10] == 0.0f);
	CHECK (v[11] == 1.0f);
    }

    SECTION ("mirrored texture coordinates turn the tangent and its handedness") {
	const ObjModel model = parseObj (compilerCube (true, true, true), "", ObjMode::Compiler);
	const auto& v = model.meshes[0].vertices;

	CHECK (v[6] == -1.0f);
	CHECK (v[9] == -1.0f);
    }

    SECTION ("a normal that is not one unit long is orthogonalised against as it is") {
	std::string text = compilerCube (true, true);
	const size_t at = text.find ("vn 0 0 -1");

	text.replace (at, 9, "vn 0.3 0.1 -0.9");

	const ObjModel model = parseObj (text, "", ObjMode::Compiler);
	const auto& v = model.meshes[0].vertices;

	CHECK_THAT (v[3], Catch::Matchers::WithinAbs (0.31448546, 1e-6));
	CHECK_THAT (v[6], Catch::Matchers::WithinAbs (0.9582133, 1e-6));
	CHECK_THAT (v[7], Catch::Matchers::WithinAbs (-0.03158945, 1e-6));
	CHECK_THAT (v[8], Catch::Matchers::WithinAbs (0.28430507, 1e-6));
    }
}

// a real Maya export (the install's dna_fragment/models/curve.fbx, node rotated 90 degrees, so the data is full of
// 1e-16 noise) through resourcecompiler64: the tangent is made from the texture coordinates as the file has them
// (v 2.19e-8, which the flip rounds to 1), not from the flipped ones, and a quad's two triangles share their corners,
// the later one decides
TEST_CASE ("the compiler's tangents follow the texture coordinates before the flip", "[editor][model]") {
    const char* text = R"(v 5.55111512e-16 -1 0.5
v -3.33066907e-16 1 0.5
v 3.33066907e-16 -1 -0.5
v -5.55111512e-16 1 -0.5
vt 1 2.18556941e-08
vt 1 1
vt 2.98023224e-08 0
vt 0 1
vn -1 -4.4408921e-16 2.22044605e-16
vn -1 -4.4408921e-16 2.22044605e-16
vn -1 -4.4408921e-16 2.22044605e-16
vn -1 -4.4408921e-16 2.22044605e-16
f 1/1/1 2/2/2 4/4/3 3/3/4
)";
    const auto model = parseObj (text, {}, ObjMode::Compiler);

    REQUIRE (model.meshes.size () == 1);

    const auto& mesh = model.meshes.front ();

    REQUIRE (mesh.vertices.size () == 4 * 12);

    // resourcecompiler64 on this text (the numbers of a text file go through Assimp's fast_atof): tangent y
    // -4.37113847e-08 on three of the four, 0 on the corner only the first triangle uses, w -1 on all
    const float expected[4] = { -4.37113847e-08f, 0.0f, -4.37113847e-08f, -4.37113847e-08f };

    for (size_t v = 0; v < 4; v++) {
	INFO ("vertex " << v);
	CHECK (mesh.vertices[v * 12 + 7] == expected[v]);
	CHECK (mesh.vertices[v * 12 + 8] == 1.0f);
	CHECK (mesh.vertices[v * 12 + 9] == -1.0f);
    }
}

namespace {
std::string gridObj (bool quads) {
    std::string text = "usemtl red\n";
    char line[96];
    constexpr int n = 7;

    for (int y = 0; y <= n; y++) {
	for (int x = 0; x <= n; x++) {
	    std::snprintf (
		line, sizeof (line), "v %.6f %.6f %.6f\n", x + 0.1 * std::sin (y), y + 0.05 * x, 0.2 * std::sin (x + y)
	    );
	    text += line;
	}
    }

    for (int y = 0; y <= n; y++) {
	for (int x = 0; x <= n; x++) {
	    std::snprintf (
		line, sizeof (line), "vt %.6f %.6f\n", static_cast<double> (x) / n, static_cast<double> (y) / n
	    );
	    text += line;
	}
    }

    text += "vn 0 0 1\n";

    for (int y = 0; y < n; y++) {
	for (int x = 0; x < n; x++) {
	    const int a = y * (n + 1) + x + 1;
	    const int b = a + 1;
	    const int c = a + n + 1;
	    const int d = c + 1;
	    const auto corner = [&line] (int i) {
		std::snprintf (line, sizeof (line), " %d/%d/1", i, i);
		return std::string (line);
	    };

	    if (quads) {
		text += "f" + corner (a) + corner (b) + corner (d) + corner (c) + "\n";
	    } else {
		text
		    += "f" + corner (a) + corner (b) + corner (c) + "\nf" + corner (b) + corner (d) + corner (c) + "\n";
	    }
	}
    }

    return text;
}
}

TEST_CASE (
    "a mesh of triangles is written in the importer's cache order, one with quads in its own order", "[editor][model]"
) {
    // Assimp's ImproveCacheLocality reorders the faces of a triangle mesh (more than 12 vertices); a mesh that had
    // polygons carries the triangulation's NGON flag and is left alone
    const ObjModel triangles = parseObj (gridObj (false), "", ObjMode::Compiler);
    const ObjModel quads = parseObj (gridObj (true), "", ObjMode::Compiler);

    REQUIRE (triangles.meshes.size () == 1);
    REQUIRE (quads.meshes.size () == 1);
    CHECK (triangles.meshes[0].vertices.size () == 64 * 12);
    CHECK (triangles.meshes[0].indices.size () == 294);

    const std::vector<uint32_t> expectedTriangles
	= { 0,  1,  2, 1,  3,  2,  1,  4,  3,  2,  3,  16, 4,  5,  3,  3,  17, 16, 3,  5,
	    17, 4,  6, 5,  6,  7,  5,  5,  18, 17, 5,  7,  18, 16, 17, 24, 17, 25, 24, 17,
	    18, 25, 7, 19, 18, 18, 26, 25, 18, 19, 26, 6,  8,  7,  8,  9,  7,  7,  9,  19 };
    const std::vector<uint32_t> expectedQuads
	= { 0,  1,  2, 0, 2,  3,  1,  4,  5,  1, 5,  2,  4,  6,  7,  4,  7,  5,  6,  8,
	    9,  6,  9, 7, 8,  10, 11, 8,  11, 9, 10, 12, 13, 10, 13, 11, 12, 14, 15, 12,
	    15, 13, 3, 2, 16, 3,  16, 17, 2,  5, 18, 2,  18, 16, 5,  7,  19, 5,  19, 18 };

    CHECK (
	std::vector<uint32_t> (triangles.meshes[0].indices.begin (), triangles.meshes[0].indices.begin () + 60)
	== expectedTriangles
    );
    CHECK (
	std::vector<uint32_t> (quads.meshes[0].indices.begin (), quads.meshes[0].indices.begin () + 60) == expectedQuads
    );
    CHECK (triangles.meshes[0].polygons == false);
    CHECK (quads.meshes[0].polygons == true);
}

TEST_CASE ("a concave polygon is cut like the importer cuts it", "[editor][model]") {
    const char* text = R"(usemtl red
v 0 0 0
v 2 0 0
v 2 2 0
v 1 0.6 0
v 0 2 0
vt 0 0
vt 1 0
vt 1 1
vt 0.5 0.3
vt 0 1
vn 0 0 1
f 1/1/1 2/2/1 3/3/1 4/4/1 5/5/1
v 3 0 0
vt 0.5 0
v 5 0 0
vt 0.833333 0
v 4 1.5 0
vt 0.666667 0.75
v 4 0.4 0
vt 0.666667 0.2
f 6/6/1 7/7/1 8/8/1 9/9/1
)";
    const ObjModel model = parseObj (text, "", ObjMode::Compiler);

    REQUIRE (model.meshes.size () == 1);
    CHECK (model.meshes[0].vertices.size () == 9 * 12);
    CHECK (model.meshes[0].indices == std::vector<uint32_t> { 1, 2, 3, 3, 4, 0, 0, 1, 3, 8, 5, 6, 8, 6, 7 });
}

TEST_CASE ("a mesh of more than 65535 vertices says that its indices have 32 bits", "[editor][model]") {
    const auto flagsOf = [] (int side) {
	std::string text = "vn 0 0 1\nusemtl a\n";

	for (int y = 0; y < side; y++) {
	    for (int x = 0; x < side; x++) {
		text += "v " + std::to_string (x) + " " + std::to_string (y) + " 0\n";
	    }
	}

	for (int y = 0; y + 1 < side; y++) {
	    for (int x = 0; x + 1 < side; x++) {
		const int at = y * side + x + 1;

		text += "f";
		for (const int corner : { at, at + 1, at + side + 1, at + side }) {
		    text += " " + std::to_string (corner) + "//1";
		}
		text += "\n";
	    }
	}

	const auto bytes = compileStaticModel26 (parseObj (text, "", ObjMode::Compiler), [] (const std::string&) {
	    return "m.json";
	});
	const auto meshes = readMdlvMeshes ({ bytes.begin (), bytes.end () }).meshes;

	REQUIRE (meshes.size () == 1);
	CHECK (
	    meshes[0].indices.second
	    == static_cast<size_t> (side - 1) * (side - 1) * 6 * (side > 255 ? sizeof (uint32_t) : sizeof (uint16_t))
	);

	return meshes[0].flags;
    };

    CHECK (flagsOf (20) == 0);
    CHECK (flagsOf (260) == 1);
}

TEST_CASE ("each mesh of a compiled model has the box of its own vertices", "[editor][model]") {
    // a real model with several materials (the pistols of the install) shows it: the box of a mesh is its vertices',
    // not the model's
    const char* text = R"(mtllib m.mtl
v 0 0 0
v 1 0 0
v 0 1 0
v 10 10 10
v 11 10 10
v 10 11 10
vt 0 0
vt 1 0
vt 0 1
vn 0 0 1
usemtl a
f 1/1/1 2/2/1 3/3/1
usemtl b
f 4/1/1 5/2/1 6/3/1
)";
    const ObjModel model = parseObj (text, "newmtl a\nKd 1 0 0\nnewmtl b\nKd 0 1 0\n", ObjMode::Compiler);

    REQUIRE (model.meshes.size () == 2);

    const auto bytes
	= compileStaticModel26 (model, [] (const std::string& material) { return "m/" + material + ".json"; });
    const auto readFloat = [&bytes] (size_t at) {
	float value = 0.0f;

	std::memcpy (&value, bytes.data () + at, 4);

	return value;
    };
    size_t at = 9 + 12;
    const std::string first = "m/a.json";

    at += first.size () + 1 + 4;
    CHECK (readFloat (at + 12) == 1.0f);
    CHECK (readFloat (at + 16) == 1.0f);

    const size_t secondStart = at + 24 + 4 + 4 + 3 * 48 + 4 + 3 * 2 + 6;

    CHECK (readFloat (secondStart + std::string ("m/b.json").size () + 1 + 4) == 10.0f);
    CHECK (readFloat (secondStart + std::string ("m/b.json").size () + 1 + 4 + 12) == 11.0f);
}

namespace {
const char* COLOURED_PAIR = R"(v 0 0 0 1 0 0
v 1 0 0 1 0 0
v 1 1 0 1 0 0
v 0 1 0 1 0 0
v 1 0 0 0 0 1
v 2 0 0 0 0 1
v 2 1 0 0 0 1
v 1 1 0 0 0 1
vt 0 0
vt 0.5 0
vt 0.5 1
vt 0 1
vt 1 0
vt 1 1
vn 0 0 1
usemtl red
f 1/1/1 2/2/1 3/3/1 4/4/1
f 5/2/1 6/5/1 7/6/1 8/3/1
)";

uint32_t u32At (const std::vector<uint8_t>& bytes, size_t at) {
    uint32_t value = 0;

    std::memcpy (&value, bytes.data () + at, 4);

    return value;
}
}

TEST_CASE ("resourcecompiler64 2.9 packs a vertex colour by truncating each clamped channel", "[editor][model]") {
    const float red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    const float half[4] = { 0.5f, 0.25f, 0.75f, 1.0f };
    const float outside[4] = { 1.5f, -0.2f, 0.999f, 0.0f };

    CHECK (packVertexColor (red) == 0xff0000ffu);
    CHECK (packVertexColor (half) == 0xffbf3f7fu);
    CHECK (packVertexColor (outside) == 0x00fe00ffu);
}

TEST_CASE ("an obj's vertex colours keep vertices apart and go last in the vertex", "[editor][model]") {
    const ObjModel model = parseObj (COLOURED_PAIR, "", ObjMode::Compiler);

    REQUIRE (model.meshes.size () == 1);
    CHECK (model.hasVertexColors);
    CHECK_FALSE (model.hasVertexAlpha);
    // the shared edge is written twice in other colours: eight vertices, not six
    CHECK (model.meshes[0].vertices.size () == 8 * 12);
    CHECK (model.meshes[0].colors.size () == 8 * 4);

    const auto material = [] (const std::string& name) { return "m/" + name + ".json"; };
    const auto plain = compileStaticModel26 (model, material);
    const auto coloured = compileStaticModel26 (model, material, true);
    const size_t head = 8 + 1 + 12;
    const size_t format = head + std::string ("m/red.json").size () + 1 + 4 + 24;

    CHECK (std::string (plain.begin (), plain.begin () + 8) == "MDLV0026");
    CHECK (u32At (plain, 8 + 1) == 0xfu);
    CHECK (u32At (coloured, 8 + 1) == 0x800000fu);
    CHECK (u32At (coloured, format) == 0x800000fu);
    CHECK (u32At (coloured, format + 4) == 8 * 52);
    CHECK (u32At (coloured, format + 8 + 48) == 0xff0000ffu);
    CHECK (u32At (coloured, format + 8 + 4 * 52 + 48) == 0xffff0000u);
    CHECK (coloured.size () == plain.size () + 8 * 4);
    CHECK (std::all_of (plain.end () - 15, plain.end (), [] (uint8_t b) { return b == 0; }));
}

TEST_CASE ("an obj with a colour on some positions gives the others black", "[editor][model]") {
    const ObjModel model = parseObj ("v 0 0 0\nv 1 0 0 0 1 0\nv 0 1 0\nusemtl a\nf 1 2 3\n", "", ObjMode::Compiler);

    REQUIRE (model.meshes.size () == 1);
    REQUIRE (model.meshes[0].colors.size () == 12);
    CHECK (
	std::vector<float> (model.meshes[0].colors.begin (), model.meshes[0].colors.end ())
	== std::vector<float> { 0, 0, 0, 1, 0, 1, 0, 1, 0, 0, 0, 1 }
    );
}

TEST_CASE ("the WPX line turns the third texture coordinate minus one into the alpha", "[editor][model]") {
    const std::string text = "v 0 0 0 1 1 1\nv 1 0 0 1 1 1\nv 0 1 0 1 1 1\nvt 0 0 1.25\nvt 1 0 1.5\nvt 0 1 2\n"
			     "usemtl a\nf 1/1 2/2 3/3\n";
    const ObjModel withLine = parseObj ("# WPX_OBJ_VERTEX_ALPHA_UV3_OFFSET1\n" + text, "", ObjMode::Compiler);
    const ObjModel without = parseObj (text, "", ObjMode::Compiler);

    REQUIRE (withLine.meshes[0].colors.size () == 12);
    CHECK (withLine.meshes[0].colors[3] == 0.25f);
    CHECK (withLine.meshes[0].colors[7] == 0.5f);
    CHECK (withLine.meshes[0].colors[11] == 1.0f);
    CHECK (withLine.hasVertexAlpha);
    CHECK (without.meshes[0].colors[3] == 1.0f);
    CHECK_FALSE (without.hasVertexAlpha);
}

TEST_CASE ("texture coordinates that are all alike are dropped like FindInvalidData does", "[editor][model]") {
    const std::string text = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0.5 0.5\nusemtl a\nf 1/1 2/1 3/1\n";
    const ObjModel dropped = parseObj (text, "", ObjMode::Compiler);
    // the WPX line turns the check off, as PP_FID_IGNORE_TEXTURECOORDS does in the compiler
    const ObjModel kept = parseObj ("# WPX_OBJ_VERTEX_ALPHA_UV3_OFFSET1\n" + text, "", ObjMode::Compiler);

    REQUIRE (dropped.meshes.size () == 1);
    CHECK (dropped.meshes[0].vertices[10] == 0.0f);
    CHECK (dropped.meshes[0].vertices[11] == 1.0f);
    CHECK (dropped.meshes[0].vertices[6] == 1.0f);
    CHECK (kept.meshes[0].vertices[10] == 0.5f);
    CHECK (kept.meshes[0].vertices[11] == 0.5f);
}

namespace {
struct ObjCase {
    const char* name;
    const char* faces;
    size_t size;
    uint32_t crc;
};

// size and CRC of what resourcecompiler64 2.9.74 writes for OBJ_HEAD + faces, models/<name>/<name>.obj
const char* OBJ_LIBRARY = "newmtl red\nKd 0.8 0.2 0.2\nmap_Kd -s 2 2 2 leaf.png\nnewmtl twin\nKd 0.8 0.2 0.2\n"
			  "map_Kd leaf.png\nnewmtl bare\nKd 1 1 0\nnewmtl last\nKd 1 1 0\n";
const char* OBJ_HEAD = "mtllib case.mtl\nv 0 0 0\nv 1.7 0 0.35\nv 2 1.3 0\nv 0.2 1.1 0.4\nv 0.7 2.2 1.9\nv -1.3 0.6 2\n"
		       "vt 0 0\nvt 1 0.35\nvt 0.7 1\nvt 0.1 0.8 0.5\nvn 0 0 1\nvn 0.3 0.4 0.9\n";
const ObjCase OBJ_CASES[] = {
    { "materials",
      "f 1/1 2/2 3/3\nusemtl red\nf 1/1 3/3 4/1\nusemtl twin\nf 3/3 4/2 5/1\nusemtl bare\nf 4/1 5/2 6/3\n"
      "usemtl unknown\nf 1/1 5/2 6/3\n",
      1115, 0x5a2a978e },
    { "formats",
      "usemtl bare\no one\nf 1/1/1 2/2/2 3/3/1\no two\nf 1/1 3/3 4/2\no three\nf 3 4 5\no four\nf 4/4 5/2 6/3\n"
      "o five\nf 1/2/1 5/3 6/1/2\n",
      1104, 0xc02a79d1 },
    { "smooth", "usemtl bare\nf 1 2 3\nf 1 3 4\nf 4 3 5\nf 4 5 6\nf 1 4 6\nf 1 1 2\n", 434, 0x013735b0 },
    { "lines", "usemtl bare\nf 1/1 2/2 3/3 4/1\nl 1/1 5/2\nf 4/1 3/3 5/2\n f 1/1 2/2 6/3\nf 1/1 2/2 \\\n6/3\n", 709,
      0x011d5862 },
    { "folded",
      "usemtl bare\nv 1 0 0\nv 0 0 0\nv 2 0 0\nv 3 0 0\nv 4 0 0\nf 1/1/2 2/1/2 3/1/2\nf 7/1/1 8/2/1 9/3/1 10/1/1 "
      "11/2/1\n",
      260, 0x3a6f4566 },
};
}

TEST_CASE ("an obj's objects, materials and vertex formats become the real compiler's meshes", "[editor][model]") {
    for (const ObjCase& one : OBJ_CASES) {
	INFO (one.name);

	const auto model = parseObj (std::string (OBJ_HEAD) + one.faces, OBJ_LIBRARY, ObjMode::Compiler);
	const auto bytes = compileStaticModel26 (model, [&one] (const std::string& material) {
	    return defaultMaterialPath (std::string ("materials/models/") + one.name, material);
	});

	CHECK (bytes.size () == one.size);
	CHECK (crc32 (0, bytes.data (), static_cast<uInt> (bytes.size ())) == one.crc);
    }
}

// compared with resourcecompiler64 2.9.74
TEST_CASE ("the lines of a material library count by their first letters", "[editor][model]") {
    const std::string obj = "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\n"
			    "usemtl m\nf 1/1 2/2 3/3\nusemtl n\nf 2/1 4/2 3/3\n";
    const auto namesWith = [&obj] (const std::string& library) {
	std::vector<std::string> names;

	for (const ObjMesh& mesh : parseObj (obj, library, ObjMode::Compiler).meshes) {
	    names.push_back (mesh.material);
	}

	return names;
    };
    const std::vector<std::string> both { "a", "n" }, two { "a", "a" }, one { "a" };

    for (const char* line :
	 { "map_kd a.png", "map_KD a.png", "\t map_Kd a.png", "map_Kd -CLAMP on a.png", "map_Kda.png a.png" }) {
	INFO (line);
	CHECK (namesWith (std::string ("newmtl m\n") + line + "\nnewmtl n\n") == both);
    }

    CHECK (namesWith ("newmtl m\nMap_Kd a.png\nnewmtl n\n") == std::vector<std::string> { "m", "n" });
    CHECK (namesWith ("newmtl m\nmap_Kd a.png\nmap_Kd\nnewmtl n\n") == std::vector<std::string> { "m", "n" });
    CHECK (namesWith ("newmtl m\t\nmap_Kd a.png\rnewmtl n\r") == both);

    CHECK (namesWith ("newmtl m\nns 5\nmap_Kd a.png\nnewmtl n\nNs 5\nmap_Kd a.png\n") == one);
    CHECK (namesWith ("newmtl m\nkd 0 1 0\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n") == two);
    CHECK (namesWith ("newmtl m\nni 1.5\nmap_Kd a.png\nnewmtl n\nmap_Kd a.png\n") == two);

    const std::string plain = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    const ObjModel pictured = parseObj (plain, "newmtl DefaultMaterial\nmap_Kd a.png\n", ObjMode::Compiler);

    CHECK (pictured.meshes.at (0).material == "a");
    CHECK (pictured.textureOfMaterial.at ("a") == "a.png");
}

TEST_CASE ("an obj with the line ends of an old Mac is read", "[editor][model]") {
    std::string obj = CUBE;

    std::ranges::replace (obj, '\n', '\r');

    CHECK (objMaterialLibraries (obj) == std::vector<std::string> { "cube.mtl" });
    CHECK (parseObj (obj, MTL).meshes.size () == 2);
}

TEST_CASE ("a model's files are found as on Windows", "[editor][model]") {
    const std::filesystem::path folder
	= std::filesystem::temp_directory_path () / ("lwe-model-test-" + std::to_string (getpid ()));

    std::filesystem::create_directories (folder / "Maps");

    for (const char* name : { "cube.mtl", "Maps/Skin.PNG", "Maps/other.mtl" }) {
	std::ofstream (folder / name) << name;
    }

    CHECK (modelFile (folder, "Maps/Skin.PNG") == folder / "Maps" / "Skin.PNG");
    CHECK (modelFile (folder, "maps\\skin.png") == folder / "Maps" / "Skin.PNG");
    CHECK (modelFile (folder, ".\\MAPS\\OTHER.MTL") == folder / "." / "Maps" / "other.mtl");
    CHECK (modelFile (folder, "maps\\gone.png").empty ());
    CHECK (modelFile (folder, "Maps").empty ());
    CHECK (modelFile (folder, "").empty ());

    CHECK (objMaterialLibrary ("mtllib maps\\OTHER.mtl\n", folder / "cube.obj") == "Maps/other.mtl\n");
    CHECK (objMaterialLibrary ("mtllib gone.mtl\n", folder / "cube.obj") == "cube.mtl\n");
    CHECK (objMaterialLibrary ("mtllib gone.mtl\n", folder / "gone too.obj").empty ());
    CHECK (objMaterialLibrary ("v 0 0 0\n", folder / "cube.obj").empty ());

    std::filesystem::remove_all (folder);
}
