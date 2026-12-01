#pragma once

#include <cctype>

namespace WallpaperEngine::Data::Utils {
[[nodiscard]] inline bool isWordChar (const char c) {
    return std::isalnum (static_cast<unsigned char> (c)) || c == '_';
}
}
