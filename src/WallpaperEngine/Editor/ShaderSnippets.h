#pragma once

#include <optional>
#include <string>
#include <vector>

namespace WallpaperEngine::Editor::ShaderSnippets {
constexpr int SAMPLERS = 10;

struct Uniform {
    std::string type;
    std::string name;
    std::string annotation;
};

struct Entry {
    std::string label;
    Uniform uniform;
};

struct Group {
    std::string label;
    std::vector<Entry> entries;
};

const std::vector<Group>& constants ();
const std::vector<Entry>& variables ();
// textures of the effect, the name comes from the first free sampler
const std::vector<Entry>& samplers ();
const std::vector<std::pair<std::string, std::string>>& combos ();

// all of them leave a shader alone that has the line already
std::string addInclude (const std::string& shader, const std::string& file);
std::string addUniform (const std::string& shader, const Uniform& uniform);
std::string addCombo (const std::string& shader, const std::string& annotation);
std::optional<std::string> addSampler (const std::string& shader, const std::string& annotation);
}
