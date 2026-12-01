#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace WallpaperEngine::Editor::Fbx {
// The record tree of an FBX file, binary or ASCII (what Assimp's tokeniser and parser make): a Node has a name,
// properties (numbers, text and number arrays) and children
struct Property {
    // 'N' a number (`number` holds it, `integer` the exact value of an integer), 'S' text, 'A' an array of numbers
    char kind = 'N';
    double number = 0.0;
    int64_t integer = 0;
    std::string text;
    std::vector<double> array;
};

struct Node {
    std::string name;
    std::vector<Property> properties;
    std::vector<Node> children;

    [[nodiscard]] const Node* child (const std::string& wanted) const {
	for (const Node& node : children) {
	    if (node.name == wanted) {
		return &node;
	    }
	}

	return nullptr;
    }
};

std::vector<Node> parseTree (const std::string& data);

struct Link {
    int64_t source = 0;
    int64_t destination = 0;
    std::string property;
};

// the Objects by id and the links of a parsed file; the pointers stay valid while `roots` does. Throws for a file
// without Objects
struct ObjectIndex {
    const Node* objects = nullptr;
    const Node* connections = nullptr;
    const Node* settings = nullptr;
    std::map<int64_t, const Node*> byId;
    std::vector<Link> links;
};

ObjectIndex indexObjects (const std::vector<Node>& roots);
}
