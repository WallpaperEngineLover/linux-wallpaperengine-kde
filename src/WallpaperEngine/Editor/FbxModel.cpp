#include "FbxModel.h"

#include <algorithm>
#include <cstddef>
#include <sstream>

using namespace WallpaperEngine::Editor::Assimp;

namespace WallpaperEngine::Editor::Fbx {
std::string objectName (const Node& node) {
    if (node.properties.size () < 2 || node.properties[1].kind != 'S') {
	return std::string ();
    }

    const std::string& name = node.properties[1].text;

    // binary files: "name\0\1class"
    if (const auto zero = name.find ('\0'); zero != std::string::npos) {
	return name.substr (0, zero);
    }

    const auto split = name.find ("::");

    return split == std::string::npos ? name : name.substr (split + 2);
}

const Node* findProperty (const Node& node, const std::string& wanted) {
    const Node* list = node.child ("Properties70");

    if (list == nullptr) {
	return nullptr;
    }

    for (const Node& p : list->children) {
	if (p.name == "P" && !p.properties.empty () && p.properties[0].text == wanted) {
	    return &p;
	}
    }

    return nullptr;
}

std::array<double, 3> vectorProperty (const Node& node, const std::string& wanted, double fallback) {
    const Node* p = findProperty (node, wanted);

    if (p == nullptr || p->properties.size () < 7) {
	return { fallback, fallback, fallback };
    }

    return { p->properties[4].number, p->properties[5].number, p->properties[6].number };
}

int integerProperty (const Node& node, const std::string& wanted, int fallback) {
    const Node* p = findProperty (node, wanted);

    return p == nullptr || p->properties.size () < 5 ? fallback : static_cast<int> (p->properties[4].number);
}

std::optional<std::string>
texturePath (const ObjectIndex& index, int64_t material, std::initializer_list<const char*> properties) {
    const Node* chosen = nullptr;

    for (const char* property : properties) {
	const Node* texture = nullptr;

	for (const Link& link : index.linksTo (material)) {
	    const auto source = index.byId.find (link.source);

	    if (link.property == property && source != index.byId.end () && source->second->name == "Texture") {
		texture = source->second;
	    }
	}

	chosen = texture != nullptr ? texture : chosen;
    }

    if (chosen == nullptr) {
	return std::nullopt;
    }

    const Node* file = chosen->child ("RelativeFilename");

    return file != nullptr && !file->properties.empty () ? file->properties[0].text : std::string ();
}

std::string materialTexture (const ObjectIndex& index, int64_t material) {
    if (const auto diffuse = texturePath (index, material, { "DiffuseColor", "Maya|DiffuseTexture" })) {
	return *diffuse;
    }

    return texturePath (
	       index, material,
	       { "Maya|baseColor", "Maya|TEX_color_map", "3dsMax|Parameters|base_color_map",
		 "3dsMax|main|base_color_map" }
    )
	.value_or (std::string ());
}

std::string materialContent (const ObjectIndex& index, int64_t material) {
    const Node& record = *index.byId.at (material);
    std::ostringstream content;

    if (!texturePath (
	    index, material,
	    { "DiffuseColor", "Maya|DiffuseTexture", "Maya|baseColor", "Maya|TEX_color_map",
	      "3dsMax|Parameters|base_color_map", "3dsMax|main|base_color_map", "TransparentColor",
	      "TransparencyFactor", "Maya|FalloffTexture", "3dsMax|main|opacity_map" }
	)) {
	content << objectName (record);
    }

    const auto add = [&content] (const Node& node) {
	content << '\n' << node.name;

	for (const Property& property : node.properties) {
	    content << '\t' << property.text << ' ' << property.number;
	}
    };

    if (const Node* model = record.child ("ShadingModel")) {
	add (*model);
    }

    if (const Node* properties = record.child ("Properties70")) {
	std::ranges::for_each (properties->children, add);
    }

    for (const Link& link : index.linksTo (material)) {
	const auto texture = index.byId.find (link.source);

	if (texture != index.byId.end () && texture->second->name == "Texture") {
	    content << '\n'
		    << link.property << '\t'
		    << texturePath (index, material, { link.property.c_str () }).value_or (std::string ());
	}
    }

    return content.str ();
}

// FBXConverter::GenerateTransformationNodeChain without preserved pivots (the original sets
// IMPORT_FBX_PRESERVE_PIVOTS to 0): one node whose matrix is the product of the components in the order T Roff
// Rp Rpre R Rpost Rp^-1 Soff Sp S Sp^-1 Gt Gr Gs, a component with a squared length of 1.19e-7 or less is the
// identity, and the PostRotation is NOT inverted on this path
Assimp::FMatrix localMatrix (const Node& model) {
    constexpr float epsilon = 1.1920929e-7f;
    const auto read = [&model] (const char* name, double fallback) {
	const auto v = vectorProperty (model, name, fallback);

	return std::array<float, 3> { static_cast<float> (v[0]), static_cast<float> (v[1]), static_cast<float> (v[2]) };
    };
    const auto squared = [] (const std::array<float, 3>& v) { return v[0] * v[0] + v[1] * v[1] + v[2] * v[2]; };
    const auto negative = [] (const std::array<float, 3>& v) { return std::array<float, 3> { -v[0], -v[1], -v[2] }; };
    const int order = integerProperty (model, "RotationOrder", 0);
    const auto translation = read ("Lcl Translation", 0.0);
    const auto rotation = read ("Lcl Rotation", 0.0);
    const auto scale = read ("Lcl Scaling", 1.0);
    const auto preRotation = read ("PreRotation", 0.0);
    const auto postRotation = read ("PostRotation", 0.0);
    const auto rotationOffset = read ("RotationOffset", 0.0);
    const auto rotationPivot = read ("RotationPivot", 0.0);
    const auto scalingOffset = read ("ScalingOffset", 0.0);
    const auto scalingPivot = read ("ScalingPivot", 0.0);
    const auto geometricTranslation = read ("GeometricTranslation", 0.0);
    const auto geometricRotation = read ("GeometricRotation", 0.0);
    const auto geometricScaling = read ("GeometricScaling", 1.0);
    const std::array<float, 3> ones = { 1.0f, 1.0f, 1.0f };
    const auto differs = [&squared] (const std::array<float, 3>& v, const std::array<float, 3>& base) {
	return squared ({ v[0] - base[0], v[1] - base[1], v[2] - base[2] }) > 1.1920929e-7f;
    };
    FMatrix m = fIdentity ();
    const auto append = [&m] (const FMatrix& component) { m = fMultiply (m, component); };

    const auto translate = [&] (const std::array<float, 3>& v) {
	if (squared (v) > epsilon) {
	    append (fTranslation (v));
	}
    };
    const auto translateBack = [&] (const std::array<float, 3>& v) {
	if (squared (v) > epsilon) {
	    append (fTranslation (negative (v)));
	}
    };
    const auto rotate = [&] (const std::array<float, 3>& v, const int rotationOrder) {
	if (squared (v) > epsilon) {
	    append (fEuler (v, rotationOrder));
	}
    };
    const auto scaleBy = [&] (const std::array<float, 3>& v) {
	if (differs (v, ones)) {
	    append (fScaling (v));
	}
    };

    translate (translation);
    translate (rotationOffset);
    translate (rotationPivot);
    rotate (preRotation, 0);
    rotate (rotation, order);
    rotate (postRotation, 0);
    translateBack (rotationPivot);
    translate (scalingOffset);
    translate (scalingPivot);
    scaleBy (scale);
    translateBack (scalingPivot);
    translate (geometricTranslation);
    rotate (geometricRotation, order);
    scaleBy (geometricScaling);

    return m;
}

}
