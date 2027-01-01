#pragma once

#include <algorithm>
#include <string>

namespace WallpaperEngine::Data::Utils {
/** WE 2.9.72's test for a path from a preset (wallpaper64 `sub_140126300`): absolute, with a drive or climbing up */
[[nodiscard]] inline bool leavesFolder (std::string path) {
    std::ranges::replace (path, '\\', '/');

    return path.starts_with ('/') || path.find (':') != std::string::npos || path.find ('\0') != std::string::npos
	|| ("/" + path + "/").find ("/../") != std::string::npos;
}
}
