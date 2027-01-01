#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace WallpaperEngine::Editor::AssetPack {
// Workshop assets are single layers (or a few) and scripts that other people build into their own wallpapers. An item
// is a folder like a wallpaper's: `project.json` (`category: "Asset"`, `file`, `preview`, `title`, `tags`,
// `variantsenabled` ...) and the file it names,
//   assets.json   {"objects": [scene objects]}  with the files they use below `contents/` (materials, models,
//   particles, effects, scripts ...) script.json   {"script": "<source>", "type": "<property type>"}
// as the 26 asset items of the installed library are.

struct Layer {
    int id = -1;
    int parent = -1;
    std::string name;
    std::string kind;
};

std::vector<Layer> layers (const nlohmann::json& scene);
std::vector<int> withDescendants (const nlohmann::json& scene, const std::vector<int>& chosen);

struct Request {
    std::filesystem::path project;
    std::vector<int> layers;
    std::string effect;
    std::string script;
    std::string scriptType;
    // each top level layer can be taken alone by the people who import the pack
    bool variants = false;
    std::string title;
    std::string description;
    std::string contentRating = "Everyone";
    std::vector<std::string> tags;
    // Wallpaper Engine's own assets folder: a file the project has under the same path as one in there is not copied
    // (the installation has it)
    std::filesystem::path assets;
    std::filesystem::path preview;
};

struct Result {
    bool ok = false;
    std::string error;
    std::vector<std::string> files;
};

// The folder an item is written to, always the same one for a title, below `<workspace>/.assets`, so the id an upload
// wrote into it is still there at the next share.
std::filesystem::path folderFor (const std::filesystem::path& workspace, const std::string& title);

// Writes the item into `out` (made if needed, the files of an earlier share of the same item are replaced, its
// project.json keeps a `workshopid` it carries). Files that exist in the project and are named by the layers (or by the
// files those name) go to `contents/`; what only the installation has (the assets folder) is not copied.
Result write (const nlohmann::json& scene, const Request& request, const std::filesystem::path& out);

struct Pack {
    std::filesystem::path folder;
    std::string title;
    std::string workshopId;
    std::string kind;
    bool variants = false;
    nlohmann::json objects = nlohmann::json::array ();
    std::string script;
    std::string scriptType;
    std::filesystem::path preview;
};

std::optional<Pack> read (const std::filesystem::path& folder);
std::vector<Pack> find (const std::vector<std::filesystem::path>& folders);

struct Taken {
    std::vector<nlohmann::json> objects;
    std::vector<int> parents;
    std::vector<int> oldIds;
    std::vector<std::pair<std::string, std::filesystem::path>> files;
};

// The objects of a pack that are imported: `roots` and what hangs below them (all of them when `roots` is empty), in
// the order they are drawn in. `parents` has the place of each one's parent in the list, which can come later; -1 for
// none
Taken take (const Pack& pack, const std::vector<int>& roots);
std::vector<Layer> topLevel (const Pack& pack);
}
