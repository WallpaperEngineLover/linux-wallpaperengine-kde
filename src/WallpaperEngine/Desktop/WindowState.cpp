#include "WindowState.h"

#include "WallpaperEngine/Application/ApplicationContext.h"

#include <algorithm>
#include <cctype>

using namespace WallpaperEngine::Desktop;

bool WallpaperEngine::Desktop::containsIgnoringCase (std::string_view haystack, std::string_view needle) {
    return std::ranges::search (
	       haystack, needle, [] (unsigned char a, unsigned char b) { return std::tolower (a) == std::tolower (b); }
	   ).begin ()
	!= haystack.end ();
}

std::vector<std::string> WallpaperEngine::Desktop::outputsCoveredBy (
    const glm::ivec4& window, const std::map<std::string, glm::ivec4>& outputs
) {
    std::vector<std::string> covered;
    std::string holdingCentre;
    const int centreX = window.x + window.z / 2;
    const int centreY = window.y + window.w / 2;

    for (const auto& [name, area] : outputs) {
	const long long width = std::min (window.x + window.z, area.x + area.z) - std::max (window.x, area.x);
	const long long height = std::min (window.y + window.w, area.y + area.w) - std::max (window.y, area.y);

	if (width > 0 && height > 0 && 2 * width * height >= static_cast<long long> (area.z) * area.w) {
	    covered.push_back (name);
	}

	if (centreX >= area.x && centreX < area.x + area.z && centreY >= area.y && centreY < area.y + area.w) {
	    holdingCentre = name;
	}
    }

    if (covered.empty () && !holdingCentre.empty ()) {
	covered.push_back (holdingCentre);
    }

    return covered;
}

std::vector<const WindowState*> WallpaperEngine::Desktop::pausingWindows (
    const std::vector<WindowState>& windows, const std::vector<std::string>& outputs,
    const Application::ApplicationContext& context
) {
    const auto& settings = context.settings.render;
    const uint32_t pausing = (settings.pauseOnFullscreen ? WindowState::Maximized | WindowState::Fullscreen : 0)
	| (settings.pauseOnFocus ? WindowState::Focused : 0);

    const auto pauses = [&] (const WindowState& window) {
	if ((window.flags & pausing) == 0) {
	    return false;
	}

	if (settings.pauseOnFullscreenOnlyWhenActive && (window.flags & WindowState::Focused) == 0) {
	    return false;
	}

	return !std::ranges::any_of (settings.fullscreenPauseIgnoreAppIds, [&window] (const std::string& ignore) {
	    return !ignore.empty () && containsIgnoringCase (window.appId, ignore);
	});
    };

    std::vector<const WindowState*> result;

    for (const auto& output : outputs) {
	const auto found = std::ranges::find_if (windows, [&] (const WindowState& window) {
	    return window.output == output && pauses (window);
	});

	if (found == windows.end ()) {
	    return {};
	}

	result.push_back (&*found);
    }

    return result;
}

std::string WallpaperEngine::Desktop::describePausingWindow (const WindowState* window) {
    if (window == nullptr) {
	return {};
    }

    std::string text = window->appId.empty () ? "unnamed window" : window->appId;
    text += " on " + (window->output.empty () ? std::string ("an output") : window->output);

    if (window->flags & WindowState::Fullscreen) {
	text += ", fullscreen";
    } else if (window->flags & WindowState::Maximized) {
	text += ", maximized";
    } else if (window->flags & WindowState::Focused) {
	text += ", focused";
    }

    return text;
}

std::string WallpaperEngine::Desktop::describePausingWindows (const std::vector<WindowState>& pausing) {
    std::string text;

    for (const auto& window : pausing) {
	text += (text.empty () ? "" : "; ") + describePausingWindow (&window);
    }

    return text;
}
