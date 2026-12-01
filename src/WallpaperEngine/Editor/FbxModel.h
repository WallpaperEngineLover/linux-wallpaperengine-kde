#pragma once

#include <array>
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

// FBXConverter::GenerateTransformationNodeChain without preserved pivots (the original sets IMPORT_FBX_PRESERVE_PIVOTS
// to 0): the matrix of the one node a Model becomes, the product of the components in the order T Roff Rp Rpre R Rpost
// Rp^-1 Soff Sp S Sp^-1 Gt Gr Gs, a component with a squared length of 1.19e-7 or less is the identity, and the
// PostRotation is NOT inverted on this path
Assimp::FMatrix localMatrix (const Node& model);
}
