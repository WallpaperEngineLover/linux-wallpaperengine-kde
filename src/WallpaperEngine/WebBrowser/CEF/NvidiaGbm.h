#pragma once

#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <sstream>
#include <string>
#include <unistd.h>

namespace WallpaperEngine::WebBrowser::CEF {
constexpr auto PRELOAD_NVIDIA_GBM = "LWE_PRELOAD_NVIDIA_GBM";

// Chromium's GPU sandbox grants no access to libgbm's backends: loaded before it is up, NVIDIA's is found by the later
// dlopen without opening a file. Every directory is tried because the loader only knows the paths it was asked for, and
// with a lib64 -> lib symlink libgbm may name the other one
inline void preloadNvidiaGbm () {
    if (std::getenv (PRELOAD_NVIDIA_GBM) == nullptr) {
	return;
    }

    const char* configured = std::getenv ("GBM_BACKENDS_PATH");
    std::istringstream directories (
	configured != nullptr
	    ? configured
	    : "/usr/lib/x86_64-linux-gnu/gbm:/usr/lib/x86_64-linux-gnu/GL/lib/gbm:/usr/lib/gbm:/usr/lib64/gbm:"
	      "/run/opengl-driver/lib/gbm"
    );
    bool loaded = false;
    std::string failures;

    for (std::string directory; std::getline (directories, directory, ':');) {
	const std::string backend = directory + "/nvidia-drm_gbm.so";

	if (access (backend.c_str (), F_OK) != 0) {
	    continue;
	}

	if (dlopen (backend.c_str (), RTLD_NOW | RTLD_GLOBAL | RTLD_NODELETE) != nullptr) {
	    loaded = true;
	    continue;
	}

	const char* reason = dlerror ();
	failures += std::string ("\n  ") + (reason != nullptr ? reason : backend + ": no reason given");
    }

    if (!loaded) {
	std::fprintf (
	    stderr, "No nvidia-drm_gbm.so preloaded%s\n", failures.empty () ? ", none found" : failures.c_str ()
	);
    }
}
}
