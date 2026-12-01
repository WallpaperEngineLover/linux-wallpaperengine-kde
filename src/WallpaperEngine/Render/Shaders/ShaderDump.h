#pragma once

#include "WallpaperEngine/Data/Utils/FileIo.h"

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace WallpaperEngine::Render::Shaders {
[[nodiscard]] inline const char* shaderDumpDirectory () {
    const char* dir = std::getenv ("LWE_SHADER_DUMP_DIR");

    return dir != nullptr && *dir != '\0' ? dir : nullptr;
}

inline std::optional<std::filesystem::path> dumpShaderText (const std::string_view file, const std::string_view text) {
    const char* dir = shaderDumpDirectory ();

    if (dir == nullptr) {
	return std::nullopt;
    }

    std::error_code ec;
    std::filesystem::create_directories (dir, ec);
    const auto path = std::filesystem::path (dir) / file;
    WallpaperEngine::Data::Utils::writeText (path, text);

    return path;
}
}
