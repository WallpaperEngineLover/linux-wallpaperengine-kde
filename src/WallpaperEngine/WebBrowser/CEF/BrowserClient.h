#pragma once

#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Data/Model/UserSetting.h"
#include "include/cef_client.h"
#include <atomic>
#include <nlohmann/json.hpp>
#include <string>

namespace WallpaperEngine::WebBrowser::CEF {
nlohmann::json toPageValue (const WallpaperEngine::Data::Model::DynamicValue& property);

class BrowserClient : public CefClient, public CefLifeSpanHandler, public CefDisplayHandler, public CefLoadHandler {
public:
    BrowserClient (CefRefPtr<CefRenderHandler> ptr, const WallpaperEngine::Data::Model::Properties& properties);

    [[nodiscard]] CefRefPtr<CefRenderHandler> GetRenderHandler () override;
    [[nodiscard]] CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler () override;
    [[nodiscard]] CefRefPtr<CefDisplayHandler> GetDisplayHandler () override;
    [[nodiscard]] CefRefPtr<CefLoadHandler> GetLoadHandler () override;

    // CEF tears the browser down async, our CefRefPtr must not drop it before this fires
    void OnBeforeClose (CefRefPtr<CefBrowser> browser) override;
    [[nodiscard]] bool isClosed () const { return this->m_closed; }

    bool OnConsoleMessage (
	CefRefPtr<CefBrowser> browser, cef_log_severity_t level, const CefString& message, const CefString& source,
	int line
    ) override;

    void OnLoadError (
	CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, ErrorCode errorCode, const CefString& errorText,
	const CefString& failedUrl
    ) override;

    // WE pages expect wallpaperPropertyListener.applyUserProperties once ready, some never render without it
    void OnLoadEnd (CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int httpStatusCode) override;

    [[nodiscard]] bool isLoaded () const { return this->m_loadCount > 0; }

    [[nodiscard]] uint32_t loadCount () const { return this->m_loadCount; }

    void setPageUrl (std::string url) { this->m_pageUrl = std::move (url); }

    CefRefPtr<CefRenderHandler> m_renderHandler = nullptr;

    IMPLEMENT_REFCOUNTING (BrowserClient);

private:
    const WallpaperEngine::Data::Model::Properties& m_properties;
    std::atomic<bool> m_closed = false;
    std::atomic<uint32_t> m_loadCount = 0;
    std::string m_pageUrl;
};
}
