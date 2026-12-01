#pragma once

#include <filesystem>
#include <string>

namespace WallpaperEngine::Editor::ProjectStorage {
// A scene's scripts keep their `localStorage` in files named by a hash of the scene's path (wallpaper64's way, the
// engine's `LocalStorage`). The editor's preview runs a staged copy of the project, so it gives the engine a folder of
// its own per project (`LWE_LOCALSTORAGE_DIR`) and the project's path as the scene's identity
// (`LWE_LOCALSTORAGE_IDENTITY`): what the scripts stored survives the editor's restarts and Clean Local Storage knows
// what to delete.

std::filesystem::path folderFor (const std::filesystem::path& root, const std::filesystem::path& project);
std::string identityFor (const std::filesystem::path& project);
bool hasData (const std::filesystem::path& folder);
int clean (const std::filesystem::path& folder);
}
