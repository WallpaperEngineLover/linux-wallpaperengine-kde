#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace WallpaperEngine::Editor::PublishFolder {
// the wallpaper folder that is handed to the Workshop uploader: <workspace>/.publish/<name> (hidden, so no project of
// that name can collide with it and a project's own export never packs it), always the same one for a project so the
// item id an upload wrote into its project.json is still there at the next publish
std::filesystem::path pathFor (const std::filesystem::path& workspace, const std::string& projectName);

std::filesystem::path applyPathFor (const std::filesystem::path& library, const std::string& projectName);

struct ItemId {
    std::string id;
    std::string url;
};

std::optional<ItemId> readItemId (const std::filesystem::path& folder);

bool carryItemId (const std::filesystem::path& folder, const ItemId& item);

bool dropItemId (const std::filesystem::path& folder);

void writeUpdateMarker (const std::filesystem::path& folder, const std::string& id);

std::string readUpdateMarker (const std::filesystem::path& folder);
}
