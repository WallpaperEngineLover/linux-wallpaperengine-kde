#include "GpuVendor.h"

#include "WallpaperEngine/Data/Utils/FileIo.h"

#include <GL/glew.h>
#include <filesystem>
#include <string_view>

namespace WallpaperEngine::Render::GpuVendor {
bool nvidiaDriverLoaded () {
    std::error_code error;

    return std::filesystem::exists ("/proc/driver/nvidia/version", error);
}

bool nvidiaVendor (const char* vendor) {
    return vendor != nullptr && std::string_view (vendor).find ("NVIDIA") != std::string_view::npos;
}

bool nvidiaContext () { return nvidiaVendor (reinterpret_cast<const char*> (glGetString (GL_VENDOR))); }

bool nvidiaNode (const std::string& renderNode) {
    if (renderNode.empty ()) {
	return false;
    }

    std::error_code error;
    const auto driver = std::filesystem::read_symlink (
	std::filesystem::path ("/sys/class/drm") / std::filesystem::path (renderNode).filename () / "device" / "driver",
	error
    );

    return !error && driver.filename () == "nvidia";
}

bool amdOrIntelPresent () {
    std::error_code error;

    for (const auto& card : std::filesystem::directory_iterator ("/sys/class/drm", error)) {
	const std::string vendor = Data::Utils::readText (card.path () / "device" / "vendor");

	if (vendor.find ("0x1002") != std::string::npos || vendor.find ("0x8086") != std::string::npos) {
	    return true;
	}
    }

    return false;
}
}
