#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace WallpaperEngine::Editor::Fbx {
// The record tree of an FBX file, binary or ASCII (what Assimp's tokeniser and parser make): a Node has a name,
// properties (numbers, text and number arrays) and children
struct Property {
    // 'N' a number (`number` holds it, `integer` the exact value of an integer), 'S' text, 'R' raw bytes (binary
    // files; in `text`), 'A' an array of numbers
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

// Assimp 5.3.0's fast_atoreal_move<float>: the integer part, then up to 15 digits of the fraction as a double times a
// table power of ten, both added in float, an exponent by powf; not the correctly rounded value strtod gives, so a text
// file has its numbers as the importer reads them
float fastAtof (const char* c);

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
    std::map<int64_t, std::vector<Link>> linksInto;

    [[nodiscard]] const std::vector<Link>& linksTo (int64_t destination) const {
	static const std::vector<Link> none;
	const auto found = linksInto.find (destination);

	return found != linksInto.end () ? found->second : none;
    }
};

ObjectIndex indexObjects (const std::vector<Node>& roots);
}
