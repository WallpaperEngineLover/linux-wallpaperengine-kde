#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace WallpaperEngine::Editor::CustomEffect {
using Files = std::map<std::string, std::vector<uint8_t>>;

struct Made {
    std::string file;
    Files files;
};

// the folder a name gets: letters and digits in lower case, _ for the rest
std::string folderOf (const std::string& name);

// `files` are the source's at their package paths (EffectPackager::makeEffectFile), `file` its effect.json. The files
// whose names start with the source's `replacementkey` get the new name instead, and so does what refers to them;
// throws std::runtime_error when the source has no such key
Made duplicate (const Files& files, const std::string& file, const std::string& name);

bool isCustom (const nlohmann::json& definition);

std::vector<std::string> shadersOf (const nlohmann::json& definition);
}
