#pragma once

#include <glm/vec4.hpp>
#include <memory>
#include <string>
#include <vector>

#include "FullScreenDetector.h"
#include "WallpaperEngine/Desktop/PantheonShell.h"
#include "WallpaperEngine/Desktop/WindowState.h"
#include "WallpaperEngine/Render/Drivers/VideoDriver.h"
#include <X11/Xlib.h>

namespace WallpaperEngine::Render::Drivers {
class GLFWOpenGLDriver;

namespace Detectors {
    class X11FullScreenDetector final : public FullScreenDetector {
    public:
	X11FullScreenDetector (Application::ApplicationContext& appContext, VideoDriver& driver);
	~X11FullScreenDetector () override;

	[[nodiscard]] bool anythingFullscreen () const override;
	void reset () override;
	void requestReset ();

    private:
	void initialize ();
	[[nodiscard]] Window clientOf (Window window) const;
	[[nodiscard]] bool hasFullscreenState (const std::vector<Atom>& states) const;
	[[nodiscard]] bool hasMaximizedState (const std::vector<Atom>& states) const;
	[[nodiscard]] bool isHidden (Window client, const std::vector<Atom>& states) const;
	[[nodiscard]] bool onCurrentDesktop (Window client) const;
	[[nodiscard]] bool coversScreen (Window client) const;
	[[nodiscard]] bool applicationFocused (Window ourWindow) const;
	[[nodiscard]] Window activeWindow () const;
	[[nodiscard]] bool hasEwmhWindowManager () const;
	[[nodiscard]] std::vector<std::string> ownOutputs () const;
	[[nodiscard]] std::vector<Desktop::WindowState> windowStates (Window ourWindow) const;
	[[nodiscard]] bool galaWindowCovers (bool& focused) const;
	void stop ();

	Display* m_display = nullptr;
	Window m_root;
	std::map<std::string, glm::ivec4> m_screens = {};
	VideoDriver& m_driver;
	std::unique_ptr<Desktop::PantheonShell> m_gala;
	bool m_resetPending = false;
	int m_screenChangeEvent = 0;
    };
}
}