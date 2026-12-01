#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include <cmath>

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
    "the compiler's obj mode keeps size and place and writes MDLV0023 like resourcecompiler64", "[editor][model]"
) {
    // real compiler (Wine) and the real editor's import (Windows VM) gave these bytes for this cube: 1323 bytes, 24
    // vertices
    const ObjModel model = parseObj (compilerCube (true, true), "newmtl red\nKd 0.8 0.2 0.2\n", ObjMode::Compiler);
    const auto bytes = compileStaticModel23 (model, [] (const std::string& material) {
	return "materials/models/cube/" + material + ".json";
    });

    REQUIRE (model.meshes.size () == 1);
    CHECK (model.meshes[0].vertices.size () == 24 * 12);
    CHECK (model.meshes[0].indices.size () == 36);
    CHECK (bytes.size () == 1323);
    CHECK (std::string (bytes.begin (), bytes.begin () + 8) == "MDLV0023");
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

    // the real file: tangent y -4.37113883e-08 on three of the four, 0 on the corner only the first triangle uses, w -1
    // on all
    const float expected[4] = { -4.37113883e-08f, 0.0f, -4.37113883e-08f, -4.37113883e-08f };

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
	= compileStaticModel23 (model, [] (const std::string& material) { return "m/" + material + ".json"; });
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
