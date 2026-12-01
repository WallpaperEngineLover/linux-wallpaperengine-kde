#pragma once

#include <string>
#include <vector>

#include "LedOutput.h"

namespace WallpaperEngine::Led {
LedOutput& sharedOutput ();
/** sourcemonitor: empty takes any output; a split slot's key is "<output>#<n>", a span group's wallpaper shows on every
 * output of it */
[[nodiscard]] bool
wantsFeed (const std::string& sourceMonitor, const std::string& screen, const std::vector<std::string>& spanScreens);
[[nodiscard]] bool acceptsFeed (
    const void* scene, bool kindEnabled, const std::string& sourceMonitor, const std::string& screen,
    const std::vector<std::string>& spanScreens
);
void releaseFeed (const void* scene);
}
