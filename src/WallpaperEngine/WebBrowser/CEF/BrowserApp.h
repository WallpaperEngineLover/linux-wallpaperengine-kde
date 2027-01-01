#pragma once

#include "SubprocessApp.h"
#include "WPSchemeHandlerFactory.h"
#include "WallpaperEngine/WebBrowser/WebBrowserContext.h"
#include "include/cef_app.h"

namespace WallpaperEngine::Application {
class WallpaperApplication;
}

namespace WallpaperEngine::WebBrowser::CEF {
class BrowserApp : public SubprocessApp, public CefBrowserProcessHandler {
public:
    explicit BrowserApp (WallpaperEngine::Application::WallpaperApplication& application);

    [[nodiscard]] CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler () override;

    void OnContextInitialized () override;
    void OnBeforeCommandLineProcessing (const CefString& process_type, CefRefPtr<CefCommandLine> command_line) override;
    void OnBeforeChildProcessLaunch (CefRefPtr<CefCommandLine> command_line) override;

private:
    /** a page of the wallpaper's own files, not a web address (webwallpaper64 `-urlWallpaper 0`) */
    [[nodiscard]] bool localPage () const;

    WallpaperEngine::Application::WallpaperApplication& m_application;
    IMPLEMENT_REFCOUNTING (BrowserApp);
    BrowserApp (const BrowserApp&) = delete;
    const BrowserApp& operator= (const BrowserApp&) = delete;
};
}