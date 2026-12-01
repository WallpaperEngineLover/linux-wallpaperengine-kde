#pragma once

#include <string>
#include <string_view>

namespace WallpaperEngine::Data::Utils {
[[nodiscard]] inline std::string trim (const std::string& value, std::string_view chars = " \t\r\n") {
    const auto begin = value.find_first_not_of (chars);

    if (begin == std::string::npos) {
	return {};
    }

    return value.substr (begin, value.find_last_not_of (chars) - begin + 1);
}
}
