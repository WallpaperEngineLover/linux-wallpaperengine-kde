#pragma once

#include <cstdlib>
#include <filesystem>

namespace WallpaperEngine::FileSystem {
inline std::filesystem::path xdgFolder (const char* variable, const char* fallback) {
    if (const char* base = std::getenv (variable); base != nullptr && base[0] == '/') {
	return std::filesystem::path (base) / "linux-wallpaperengine";
    }

    if (const char* home = std::getenv ("HOME"); home != nullptr && home[0] != '\0') {
	return std::filesystem::path (home) / fallback / "linux-wallpaperengine";
    }

    return {};
}

/** $XDG_STATE_HOME/linux-wallpaperengine, else ~/.local/state/linux-wallpaperengine, empty when neither is known */
inline std::filesystem::path stateRoot () { return xdgFolder ("XDG_STATE_HOME", ".local/state"); }

inline std::filesystem::path cacheRoot () { return xdgFolder ("XDG_CACHE_HOME", ".cache"); }
}
