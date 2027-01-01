#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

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

std::string ratingFor (const std::string& sexualContent);
// the rating of a project.json the Workshop would turn down: a value it does not know, or an age rating too low for the
// sexual content. Ratings that are not set are fine
std::optional<std::string> refusedRating (const nlohmann::json& project);
// the Workshop takes no wallpaper without a genre among its tags
bool hasGenre (const nlohmann::json& project);
std::string genreList ();
}
