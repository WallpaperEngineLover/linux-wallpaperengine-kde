#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace WallpaperEngine::Editor {
// Import Model of the editor's Edit menu, for Wavefront .obj files: the triangles become the meshes of a static 3D
// model (MDLV0014 with the 48 byte vertex 0xf: position, normal, tangent with the handedness in w, texture coordinates,
// the layout of the library's static models), one mesh for each material the file uses. The model is centred and scaled
// so that its largest side is 1 unit; the scene object's scale gives it its size in the scene.
struct ObjMesh {
    std::string material;
    // 12 floats a vertex: position (3), normal (3), tangent (4), texture coordinates (2)
    std::vector<float> vertices;
    std::vector<uint32_t> indices;
    // ObjMode::Compiler: each vertex's v as the file has it, before the flip
    std::vector<float> rawV;
    // ObjMode::Compiler: a face with more than three corners was triangulated (the importer's cache optimisation leaves
    // such a mesh alone)
    bool polygons = false;
    // ObjMode::Compiler: the second texture coordinate set of each vertex (0 0 when there is none); it is not written,
    // but the join compares it
    std::vector<float> uv2;
    // tangents and bitangents the file brought along (an FBX with tangent layers): the importer keeps them and the
    // tangent calculation is skipped; empty when the compiler has to compute them
    std::vector<std::array<float, 3>> givenTangents;
    std::vector<std::array<float, 3>> givenBitangents;
    // ObjMode::Compiler: the key of the (material, vertex format) group the mesh was made for, empty when the file does
    // not split a material by format (see the `lwegroup` line of parseObj)
    std::string group;
};

struct ObjMaterial {
    std::array<float, 3> diffuse { 1.0f, 1.0f, 1.0f };
    std::string texture;
};

struct ObjModel {
    std::vector<ObjMesh> meshes;
    // ObjMode::Compiler: the texture file (as the .mtl names it) of each mesh's material, which that mode names after
    // the file
    std::map<std::string, std::string> textureOfMaterial;
    std::array<float, 6> bounds { 0, 0, 0, 0, 0, 0 };
    std::map<std::string, ObjMaterial> materials;
    float originalSize = 1.0f;
};

// Library: the model is centred and scaled to one unit (Import Model into a 2D scene, MDLV0014 like the library's
// static models). Compiler: what resourcecompiler64 -mdl makes of an .obj (the 3D scene import of the 2.8.42 editor,
// checked on the cube and eight variants through `probes/compile_obj.py`): no centring or scaling, a missing normal is
// the sum of the face normals at that position, the tangent is orthogonalised against the normal as the file has it
// (not yet unit) and w is the handedness, a missing texture coordinate is (0, 1), a file without any is a tangent (1,
// 0, 0); a material with a `map_Kd` is named after that file (its name without folder and extension, so two materials
// with one picture are one mesh), the others after `usemtl`
enum class ObjMode { Library, Compiler };

// `mtl` is the text of the material library (empty = none). Throws for a file without any triangle
ObjModel parseObj (const std::string& obj, const std::string& mtl = {}, ObjMode mode = ObjMode::Library);

std::vector<std::string> objMaterialLibraries (const std::string& obj);

inline std::string defaultMaterialPath (const std::string& folder, const std::string& material) {
    return folder + "/" + (material.empty () ? std::string ("DefaultMaterial") : material) + ".json";
}

std::vector<uint8_t> compileStaticModel (
    const ObjModel& model, const std::function<std::string (const std::string& material)>& materialPath
);

// MDLV0023 as resourcecompiler64 writes it for a parsed `ObjMode::Compiler` model (vertex format 0xf; the box of the
// whole model in every mesh, six bytes after each mesh and one at the end)
std::vector<uint8_t> compileStaticModel23 (
    const ObjModel& model, const std::function<std::string (const std::string& material)>& materialPath
);
}
