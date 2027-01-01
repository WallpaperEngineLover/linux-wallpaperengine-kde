#pragma once

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// Wallpapers the editor can start from. A Wallpaper Engine item (Workshop library, a we_manager backup, anything shaped
// like them) is a folder with a project.json, usually a scene.pkg and a preview picture. The editor never changes such
// a folder: it makes a working copy (the package unpacked next to the loose files) in its own workspace and edits that;
// a finished wallpaper goes back out as the same kind of folder (project.json, scene.pkg, preview).
namespace WallpaperEngine::Editor::WallpaperSource {
struct Item {
    std::filesystem::path folder;
    std::string id;
    std::string title;
    std::string type;
    std::filesystem::path preview;
    bool editable = false;
    std::string reason;
};

std::vector<Item> listWallpapers (const std::filesystem::path& root);

Item describe (const std::filesystem::path& folder);

std::filesystem::path workingCopyPath (const Item& item, const std::filesystem::path& workspace);

std::filesystem::path
createWorkingCopy (const Item& item, const std::filesystem::path& workspace, bool replace = false);

std::filesystem::path newProjectPath (const std::string& name, const std::filesystem::path& workspace);

// what of a project folder may go into its package, by name, without the .tex sources (they can be big)
std::map<std::string, std::vector<uint8_t>> packageFiles (const std::filesystem::path& projectFolder);

// who lists the properties reads project.json alone, their pictures have to lie next to it
std::set<std::string> propertyPictures (const nlohmann::json& project);

// A project folder as a wallpaper folder: project.json (with `file` scene.json), scene.pkg with everything that belongs
// in a package, the preview picture and the pictures its properties show. Throws std::runtime_error when the project
// has no scene.json or project.json
void exportWallpaper (const std::filesystem::path& projectFolder, const std::filesystem::path& outFolder);
}
