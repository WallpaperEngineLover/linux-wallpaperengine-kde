#pragma once

#include <array>
#include <string>
#include <vector>

#include "FbxTree.h"

namespace WallpaperEngine::Editor::Fbx {
struct Layer {
    std::string mapping;
    std::string reference;
    const std::vector<double>* values = nullptr;
    const std::vector<double>* index = nullptr;
};

inline Layer
layerOf (const Node& geometry, const char* element, const char* values, const char* index, size_t ordinal = 0) {
    Layer out;
    const Node* node = nullptr;
    size_t seen = 0;

    for (const Node& candidate : geometry.children) {
	if (candidate.name == element && seen++ == ordinal) {
	    node = &candidate;
	    break;
	}
    }

    if (node == nullptr) {
	return out;
    }

    const auto text = [] (const Node* from) {
	return from != nullptr && !from->properties.empty () ? from->properties[0].text : std::string ();
    };
    const auto array = [] (const Node* from) {
	return from != nullptr && !from->properties.empty () ? &from->properties[0].array : nullptr;
    };

    out.mapping = text (node->child ("MappingInformationType"));
    out.reference = text (node->child ("ReferenceInformationType"));
    out.values = array (node->child (values));
    out.index = index != nullptr ? array (node->child (index)) : nullptr;

    return out;
}

// the tangent / binormal layer: the element has "Tangents" or "Tangent" (likewise Binormals) for its values
inline Layer tangentLayer (const Node& geometry, const char* element, const char* name) {
    const std::string plural = std::string (name) + "s";
    Layer plain = layerOf (geometry, element, plural.c_str (), (plural + "Index").c_str ());

    if (plain.values != nullptr) {
	return plain;
    }

    return layerOf (geometry, element, name, (std::string (name) + "Index").c_str ());
}

inline long slotOf (const Layer& source, size_t corner, size_t polygon, size_t vertex) {
    if (source.values == nullptr) {
	return -1;
    }

    size_t position = 0;

    if (source.mapping == "ByPolygonVertex") {
	position = corner;
    } else if (source.mapping == "ByVertice" || source.mapping == "ByVertex") {
	position = vertex;
    } else if (source.mapping == "ByPolygon") {
	position = polygon;
    }

    if (source.reference == "IndexToDirect" || source.reference == "Index") {
	if (source.index == nullptr || position >= source.index->size ()) {
	    return -1;
	}

	return static_cast<long> ((*source.index)[position]);
    }

    return static_cast<long> (position);
}

inline std::array<float, 3> vectorAt (const Layer& source, long at) {
    if (source.values == nullptr || at < 0 || static_cast<size_t> (at) * 3 + 2 >= source.values->size ()) {
	return { 0.0f, 0.0f, 0.0f };
    }

    const size_t base = static_cast<size_t> (at) * 3;

    return { static_cast<float> ((*source.values)[base]), static_cast<float> ((*source.values)[base + 1]),
	     static_cast<float> ((*source.values)[base + 2]) };
}
}
