#pragma once

#include "WebCompat.h"
#include "include/cef_scheme.h"
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace WallpaperEngine::Application {
class WallpaperApplication;
}

namespace WallpaperEngine::WebBrowser::CEF {
class WPSchemeHandlerFactory : public CefSchemeHandlerFactory {
public:
    explicit WPSchemeHandlerFactory (const WallpaperEngine::Application::WallpaperApplication& application);

    CefRefPtr<CefResourceHandler> Create (
	CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, const CefString& scheme_name,
	CefRefPtr<CefRequest> request
    ) override;

private:
    const WallpaperEngine::Application::WallpaperApplication& m_application;
    std::map<std::string, std::shared_ptr<const std::vector<CompatAction>>> m_compat;

    IMPLEMENT_REFCOUNTING (WPSchemeHandlerFactory);
    WPSchemeHandlerFactory (const WPSchemeHandlerFactory&) = delete;
    const WPSchemeHandlerFactory& operator= (const WPSchemeHandlerFactory&) = delete;
};
}