#pragma once

#include <string>
#include <vector>

namespace WallpaperEngine::Editor::ScriptSnippets {
struct Function {
    std::string name;
    bool divided = false;
    bool cameraOnly = false;
};

const std::vector<Function>& functions ();

// the script a property starts with; `type` is Number, Boolean, String, Vec2, Vec3 or Vec4
std::string start (const std::string& type, const std::string& property);

std::string
addFunction (const std::string& script, const std::string& name, const std::string& type, const std::string& property);

// with "import * as <module>" below the other imports, unchanged when it is there already
std::string addImport (const std::string& script, const std::string& module);

// with a script property (".addSlider({ ... })") as the last one, the createScriptProperties () around it is made when
// the script has none
std::string addProperty (const std::string& script, const std::string& property);
}
