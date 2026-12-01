#pragma once

#include <cstdlib>
#include <string_view>

namespace WallpaperEngine::Desktop {
inline std::string_view sessionType () {
    const char* type = std::getenv ("XDG_SESSION_TYPE");

    return type != nullptr ? std::string_view (type) : std::string_view ();
}
}
