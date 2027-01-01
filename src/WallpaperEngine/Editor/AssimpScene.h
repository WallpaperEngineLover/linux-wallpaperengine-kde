#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "AssimpMath.h"

namespace WallpaperEngine::Editor::Assimp {
// The part of Assimp 5.3.0's aiScene that an FBX with a skeleton and animations needs, with the importer's own float
// math (AssimpMath.h): FbxSceneImport.cpp makes it from an FBX file the way FBXConverter does, AssimpPost.cpp runs the
// post processing steps resourcecompiler64 asks for (0x2629A4B) on it, SkeletalModel.cpp turns it into an .mdl
using Vec3 = std::array<float, 3>;

using Quat = FQuat;

struct VertexWeight {
    uint32_t vertex = 0;
    float weight = 0.0f;
};

struct Bone {
    std::string name;
    FMatrix offset = fIdentity ();
    std::vector<VertexWeight> weights;
};

enum PrimitiveType : unsigned { PointPrimitive = 1, LinePrimitive = 2, TrianglePrimitive = 4, PolygonPrimitive = 8 };

// an aiAnimMesh: one blend shape target of a mesh, the absolute positions (and normals when the mesh has them) of the
// target in the mesh's own space
struct AnimMesh {
    std::string name;
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    float weight = 1.0f;
};

using Color = std::array<float, 4>;

struct Mesh {
    std::string name;
    unsigned primitiveTypes = 0;
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<Vec3> tangents;
    std::vector<Vec3> bitangents;
    std::array<std::vector<Vec3>, 2> uv;
    // the colour sets in the file's order: the first is written, all of them keep vertices apart in the join
    std::vector<std::vector<Color>> colors;
    std::vector<std::vector<uint32_t>> faces;
    std::vector<Bone> bones;
    std::vector<AnimMesh> animMeshes;
    unsigned material = 0;
    // whether the mesh had faces with more than three corners before the triangulation (it is then not reordered for
    // the vertex cache)
    bool hadPolygons = false;
};

struct Material {
    std::string name;
    std::string texture;
    // aiTextureType_NORMALS: the texture of "NormalMap", replaced by "Maya|NormalTexture" when the material has both
    std::string normalTexture;
    // the same for two materials that become one (Fbx::materialContent)
    std::string content;
};

struct Node {
    std::string name;
    FMatrix transform = fIdentity ();
    Node* parent = nullptr;
    std::vector<std::unique_ptr<Node>> children;
    std::vector<unsigned> meshes;
};

struct VectorKey {
    double time = 0.0;
    Vec3 value {};
};

struct QuatKey {
    double time = 0.0;
    Quat value;
};

struct NodeAnimation {
    std::string node;
    std::vector<VectorKey> positions;
    std::vector<QuatKey> rotations;
    std::vector<VectorKey> scalings;
};

struct MorphKey {
    double time = 0.0;
    std::vector<unsigned> values;
    std::vector<double> weights;
};

struct MorphChannel {
    std::string name;
    std::vector<MorphKey> keys;
};

struct Animation {
    std::string name;
    double duration = 0.0;
    double ticksPerSecond = 0.0;
    std::vector<NodeAnimation> channels;
    std::vector<MorphChannel> morphChannels;
};

// An FBX Video's embedded picture as FBXConverter::ConvertVideo keeps it (compressed: the file's bytes) with the
// video's RelativeFilename, else its FileName
struct EmbeddedTexture {
    std::string fileName;
    std::vector<uint8_t> data;
};

struct Scene {
    std::unique_ptr<Node> root;
    std::vector<Mesh> meshes;
    std::vector<Material> materials;
    // in the order the materials' textures reach them (scene.mTextures); orphaned textures are not collected
    std::vector<EmbeddedTexture> textures;
    std::vector<Animation> animations;
    std::vector<std::string> lightAndCameraNames;
};

// FBXConverter on the file's document (skins, animation stacks and node transforms; IMPORT_FBX_PRESERVE_PIVOTS 0).
// Throws for data that is not an FBX file
Scene importFbxScene (const std::string& fbx);

// importFbxScene for a file that has animation stacks that convert to channels, parsed once (resourcecompiler64 keeps
// such a scene as it is, a scene without them is read again with PreTransformVertices and loses its bones); nothing
// for a file that has none or that the animation reader cannot make sense of
std::optional<Scene> importAnimatedFbxScene (const std::string& fbx);

// ScenePreprocessor: the dummy tracks of animation channels that lack some of them, a default material
void preprocessScene (Scene& scene);

// ScenePreprocessor and the post processing steps of aiProcess flags 0x2629A4B in Assimp's order (resourcecompiler64's
// own set for an .fbx: PP_SBBC_MAX_BONES 128, PP_LBW_MAX_WEIGHTS 4, AI_CONFIG_IMPORT_REMOVE_EMPTY_BONES 0,
// PP_SBP_REMOVE 3)
void postProcess (Scene& scene);

// text like assimp_oracle's: meshes with bones, the node tree and the animations, for comparing with the original's
// Assimp
std::string dumpScene (const Scene& scene, bool geometry);

Node* findNode (Node* node, const std::string& name);

}
