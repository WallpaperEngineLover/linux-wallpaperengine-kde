#pragma once

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>

namespace WallpaperEngine::Data::Utils {
[[nodiscard]] inline std::string lowerCase (std::string text) {
    std::ranges::transform (text, text.begin (), [] (unsigned char c) { return static_cast<char> (std::tolower (c)); });

    return text;
}

[[nodiscard]] inline std::string lowerExtension (const std::filesystem::path& path) {
    return lowerCase (path.extension ().string ());
}
}
