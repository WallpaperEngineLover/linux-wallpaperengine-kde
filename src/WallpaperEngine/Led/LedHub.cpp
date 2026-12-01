#include "LedHub.h"

#include <algorithm>
#include <atomic>

namespace WallpaperEngine::Led {
namespace {
    std::atomic<const void*> s_feeder = nullptr;

    bool claimFeed (const void* scene) {
	const void* none = nullptr;
	return s_feeder.compare_exchange_strong (none, scene) || none == scene;
    }
}

LedOutput& sharedOutput () {
    static LedOutput output;
    return output;
}

bool wantsFeed (
    const std::string& sourceMonitor, const std::string& screen, const std::vector<std::string>& spanScreens
) {
    if (sourceMonitor.empty () || sourceMonitor == screen) {
	return true;
    }

    if (const auto slot = screen.rfind ('#');
	slot != std::string::npos && screen.compare (0, slot, sourceMonitor) == 0) {
	return true;
    }

    return std::find (spanScreens.begin (), spanScreens.end (), sourceMonitor) != spanScreens.end ();
}

bool acceptsFeed (
    const void* scene, const bool kindEnabled, const std::string& sourceMonitor, const std::string& screen,
    const std::vector<std::string>& spanScreens
) {
    return kindEnabled && sharedOutput ().running () && wantsFeed (sourceMonitor, screen, spanScreens)
	&& claimFeed (scene);
}

void releaseFeed (const void* scene) {
    const void* expected = scene;
    s_feeder.compare_exchange_strong (expected, nullptr);
}
}
