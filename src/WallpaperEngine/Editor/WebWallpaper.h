#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "VideoWallpaper.h"

// Web wallpapers: a folder with an HTML page (project.json `file`), whatever the page loads, a project.json of type
// "web" and a preview picture. The editor makes one from an existing page, edits the project.json values
// (VideoWallpaper::Settings with type "web") and the user properties the page reads through wallpaperPropertyListener;
// it does not edit the page.
namespace WallpaperEngine::Editor::WebWallpaper {
struct PageFiles {
    int count = 0;
    std::uintmax_t bytes = 0;
};

PageFiles scan (const std::filesystem::path& folder);

// the limits of a page's folder, so that picking a wrong one (a home folder) does not copy a disk
constexpr int MAX_FILES = 20000;
constexpr std::uintmax_t MAX_BYTES = 2ull * 1024 * 1024 * 1024;

std::filesystem::path createProject (
    const std::filesystem::path& workspace, const std::filesystem::path& page, VideoWallpaper::Settings settings
);

void exportFolder (const std::filesystem::path& projectFolder, const std::filesystem::path& outFolder);

nlohmann::json readProperties (const std::filesystem::path& folder);

void writeProperties (const std::filesystem::path& folder, const nlohmann::json& properties);

std::string propertiesProblem (const nlohmann::json& properties);

std::vector<std::string> propertiesHints (const nlohmann::json& properties);
}
