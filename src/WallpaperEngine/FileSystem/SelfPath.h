#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

namespace WallpaperEngine::FileSystem {
// the running executable; a reinstall leaves "<path> (deleted)" in the link, the new binary sits at <path> (`replaced`
// says the link had the suffix)
inline std::filesystem::path selfExecutable (std::error_code& error, bool* replaced = nullptr) {
    constexpr std::string_view deletedSuffix = " (deleted)";
    std::string self = std::filesystem::read_symlink ("/proc/self/exe", error).string ();

    if (replaced != nullptr) {
	*replaced = false;
    }

    if (!error && self.ends_with (deletedSuffix)) {
	self.resize (self.size () - deletedSuffix.size ());

	if (replaced != nullptr) {
	    *replaced = true;
	}
    }

    return self;
}
}
