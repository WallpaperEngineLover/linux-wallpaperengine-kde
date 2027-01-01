#pragma once

#include "include/cef_app.h"

namespace WallpaperEngine::WebBrowser::CEF {
/** the browser's extra info: the page is a web address, not a file of the wallpaper */
constexpr const char* URL_WALLPAPER = "isUrlWallpaper";

class SubprocessApp : public CefApp, public CefRenderProcessHandler {
public:
    SubprocessApp () = default;

    void OnRegisterCustomSchemes (CefRawPtr<CefSchemeRegistrar> registrar) override;

    [[nodiscard]] CefRefPtr<CefRenderProcessHandler> GetRenderProcessHandler () override;

    void OnBrowserCreated (CefRefPtr<CefBrowser> browser, CefRefPtr<CefDictionaryValue> extraInfo) override;

    void OnContextCreated (
	CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefV8Context> context
    ) override;

private:
    bool m_urlWallpaper = false;

    IMPLEMENT_REFCOUNTING (SubprocessApp);
    SubprocessApp (const SubprocessApp&) = delete;
    const SubprocessApp& operator= (const SubprocessApp&) = delete;
};
}