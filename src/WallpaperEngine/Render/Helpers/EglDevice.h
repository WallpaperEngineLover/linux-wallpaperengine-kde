#pragma once

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <string>
#include <string_view>

namespace WallpaperEngine::Render {
inline bool hasExtension (const char* list, std::string_view name) {
    if (list == nullptr) {
	return false;
    }

    const std::string_view all (list);

    for (size_t at = all.find (name); at != std::string_view::npos; at = all.find (name, at + 1)) {
	const bool startsWord = at == 0 || all[at - 1] == ' ';
	const bool endsWord = at + name.size () == all.size () || all[at + name.size ()] == ' ';

	if (startsWord && endsWord) {
	    return true;
	}
    }

    return false;
}

// the DRM render node of the display's device, empty when the driver cannot name it
inline std::string renderNodeOf (EGLDisplay display) {
    const auto queryDisplay
	= reinterpret_cast<PFNEGLQUERYDISPLAYATTRIBEXTPROC> (eglGetProcAddress ("eglQueryDisplayAttribEXT"));
    const auto queryDevice
	= reinterpret_cast<PFNEGLQUERYDEVICESTRINGEXTPROC> (eglGetProcAddress ("eglQueryDeviceStringEXT"));
    EGLAttrib device = 0;

    if (display == EGL_NO_DISPLAY || queryDisplay == nullptr || queryDevice == nullptr
	|| !queryDisplay (display, EGL_DEVICE_EXT, &device) || device == 0) {
	return {};
    }

    const char* node = queryDevice (reinterpret_cast<EGLDeviceEXT> (device), EGL_DRM_RENDER_NODE_FILE_EXT);

    return node != nullptr ? node : std::string ();
}
}
