#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>

#include "AssimpMath.h"
#include "FbxTree.h"

namespace WallpaperEngine::Editor::Fbx {
// the object name of a Model / Geometry / Deformer ... record: ASCII "Model::root" and the binary form (name, a zero, a
// one, the class) both give "root"
std::string objectName (const Node& node);

const Node* findProperty (const Node& node, const std::string& wanted);

std::array<double, 3> vectorProperty (const Node& node, const std::string& wanted, double fallback);
int integerProperty (const Node& node, const std::string& wanted, int fallback);

// the RelativeFilename of a material's texture: of `properties` (one kind of texture under the names the programs give
// it) the last one the material has, of several textures on one property the last; nothing when it has none of them
std::optional<std::string>
texturePath (const ObjectIndex& index, int64_t material, std::initializer_list<const char*> properties);

// the picture resourcecompiler64 names a material after: Assimp's diffuse texture, without one its base colour
std::string materialTexture (const ObjectIndex& index, int64_t material);

// what a material is made of. RemoveRedundantMaterials makes one of the materials that are alike in it: the name counts
// only for one without a diffuse, base colour or opacity texture
std::string materialContent (const ObjectIndex& index, int64_t material);

// FBXConverter::GenerateTransformationNodeChain without preserved pivots (the original sets IMPORT_FBX_PRESERVE_PIVOTS
// to 0): the matrix of the one node a Model becomes, the product of the components in the order T Roff Rp Rpre R Rpost
// Rp^-1 Soff Sp S Sp^-1 Gt Gr Gs, a component with a squared length of 1.19e-7 or less is the identity, and the
// PostRotation is NOT inverted on this path
Assimp::FMatrix localMatrix (const Node& model);
}
