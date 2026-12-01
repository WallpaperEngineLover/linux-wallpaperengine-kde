#pragma once

#include "WallpaperEngine/Application/ApplicationContext.h"
#include "WallpaperEngine/Desktop/WindowState.h"

#include <string>
#include <vector>

namespace WallpaperEngine::Render::Drivers::Detectors {
class FullScreenDetector {
public:
    explicit FullScreenDetector (Application::ApplicationContext& appContext);
    virtual ~FullScreenDetector () = default;

    [[nodiscard]] virtual bool anythingFullscreen () const;
    virtual void reset ();
    [[nodiscard]] Application::ApplicationContext& getApplicationContext () const;
    [[nodiscard]] const std::string& pauseCause () const;

protected:
    bool pausedBy (const std::vector<Desktop::WindowState>& windows, const std::vector<std::string>& outputs) const;

private:
    mutable std::vector<Desktop::WindowState> m_pausing;
    mutable std::string m_pauseCause;
    Application::ApplicationContext& m_applicationContext;
};
}