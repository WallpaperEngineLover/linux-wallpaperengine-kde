#include "FullScreenDetector.h"

#include <algorithm>

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render::Drivers::Detectors;

FullScreenDetector::FullScreenDetector (Application::ApplicationContext& appContext) :
    m_applicationContext (appContext) { }

Application::ApplicationContext& FullScreenDetector::getApplicationContext () const {
    return this->m_applicationContext;
}

bool FullScreenDetector::anythingFullscreen () const { return false; }

void FullScreenDetector::reset () { }

const std::string& FullScreenDetector::pauseCause () const {
    if (this->m_pauseCause.empty () && !this->m_pausing.empty ()) {
	this->m_pauseCause = Desktop::describePausingWindows (this->m_pausing);
    }

    return this->m_pauseCause;
}

bool FullScreenDetector::pausedBy (
    const std::vector<Desktop::WindowState>& windows, const std::vector<std::string>& outputs
) const {
    const auto pausing = Desktop::pausingWindows (windows, outputs, this->m_applicationContext);

    if (pausing.empty ()) {
	this->m_pausing.clear ();
	this->m_pauseCause.clear ();

	return false;
    }

    const bool same = std::ranges::equal (pausing, this->m_pausing, [] (const auto* now, const auto& before) {
	return now->appId == before.appId && now->output == before.output && now->flags == before.flags;
    });

    if (!same) {
	this->m_pausing.clear ();

	for (const auto* window : pausing) {
	    this->m_pausing.push_back (*window);
	}

	this->m_pauseCause.clear ();
    }

    return true;
}
