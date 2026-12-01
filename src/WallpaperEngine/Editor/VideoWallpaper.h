#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "TextureCompiler.h"

// Video wallpapers: a folder with the video file, a project.json of type "video" and a preview picture (no package, no
// scene). The editor makes them from a video file and edits the project.json's values; the video itself is never
// re-encoded or changed.
namespace WallpaperEngine::Editor::VideoWallpaper {
struct Info {
    bool ok = false;
    int width = 0;
    int height = 0;
    double duration = 0.0;
    double fps = 0.0;
    bool hasAudio = false;
    std::string codec;
    // why it is not ok
    std::string error;
};

Info probe (const std::filesystem::path& file);

std::optional<TextureImage> frameAt (const std::filesystem::path& file, double seconds, int maxWidth = 640);

struct Settings {
    std::string title;
    std::string description;
    // "Everyone", "Questionable" or "Mature", as Wallpaper Engine writes it
    std::string contentRating = "Everyone";
    std::string file;
    std::string preview;
    std::vector<std::string> tags;
    // "r g b" in 0..1, what the interface takes its accent colour from
    std::string schemeColor = "0 0 0";
    // "video" or "web": both are a folder with a project.json, a file it names and a preview, WebWallpaper.h
    // handles the pages
    std::string type = "video";
};

nlohmann::json projectJson (const Settings& settings);

std::optional<Settings> readSettings (const std::filesystem::path& folder);

void writeSettings (const std::filesystem::path& folder, const Settings& settings);

std::filesystem::path
createProject (const std::filesystem::path& workspace, const std::filesystem::path& video, Settings settings);

void copyFile (const std::filesystem::path& from, const std::filesystem::path& to);

void exportFolder (const std::filesystem::path& projectFolder, const std::filesystem::path& outFolder);
}
