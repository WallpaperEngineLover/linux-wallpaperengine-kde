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

// a layer with `width` numbers for each vertex or corner as Assimp takes it: by control point or by corner, straight or
// through an index (without one straight), and with as many entries as there are of these. Any other one is left out
inline Layer vertexLayer (
    const Node& geometry, const char* element, const char* values, const char* index, size_t width, size_t ordinal = 0
) {
    Layer layer = layerOf (geometry, element, values, index, ordinal);
    const auto sizeOf = [&geometry] (const char* name) {
	const Node* list = geometry.child (name);

	return list != nullptr && !list->properties.empty () ? list->properties[0].array.size () : size_t { 0 };
    };

    if (layer.values == nullptr) {
	return layer;
    }

    if (layer.reference == "IndexToDirect" && layer.index == nullptr) {
	layer.reference = "Direct";
    }

    const bool indexed = layer.reference == "IndexToDirect";
    const bool byPoint = layer.mapping == "ByVertice";
    const size_t wanted = byPoint ? sizeOf ("Vertices") / 3 : sizeOf ("PolygonVertexIndex");
    const size_t given = indexed ? layer.index->size () : layer.values->size () / width;

    // more indices than corners do no harm
    if ((indexed || layer.reference == "Direct") && (byPoint || layer.mapping == "ByPolygonVertex")
	&& (given == wanted || (given > wanted && indexed && !byPoint))) {
	return layer;
    }

    return {};
}

// assimp's colour sets: up to eight, the first empty one ends them
inline std::vector<Layer> colorLayers (const Node& geometry) {
    std::vector<Layer> out;

    while (out.size () < 8) {
	const Layer layer = vertexLayer (geometry, "LayerElementColor", "Colors", "ColorIndex", 4, out.size ());

	if (layer.values == nullptr || layer.values->empty ()) {
	    break;
	}

	out.push_back (layer);
    }

    return out;
}

// the tangent / binormal layer: the element has "Tangents" or "Tangent" (likewise Binormals) for its values
inline Layer tangentLayer (const Node& geometry, const char* element, const char* name) {
    const std::string plural = std::string (name) + "s";
    Layer plain = vertexLayer (geometry, element, plural.c_str (), (plural + "Index").c_str (), 3);

    if (plain.values != nullptr) {
	return plain;
    }

    return vertexLayer (geometry, element, name, (std::string (name) + "Index").c_str (), 3);
}

// the place of a corner's entry in a layer of vertexLayer
inline long slotOf (const Layer& source, size_t corner, size_t vertex) {
    if (source.values == nullptr) {
	return -1;
    }

    const size_t position = source.mapping == "ByVertice" ? vertex : corner;

    if (source.reference == "IndexToDirect") {
	if (position >= source.index->size ()) {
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
