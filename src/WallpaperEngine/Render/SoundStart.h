#pragma once

#include <optional>

namespace WallpaperEngine::Render {
/** How the sounds of a scene begin, they are made while it still loads */
struct SoundStart {
    /** 0-128, nothing is the global volume */
    std::optional<int> volume = std::nullopt;
    /** they wait for the wallpaper to be shown (CWallpaper::setStaged) */
    bool held = false;
};
}
