#pragma once

#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Data/Model/UserSetting.h"
#include "include/cef_client.h"
#include <atomic>
#include <functional>
#include <nlohmann/json.hpp>
#include <string>

namespace WallpaperEngine::WebBrowser::CEF {
nlohmann::json toPageValue (const WallpaperEngine::Data::Model::DynamicValue& property);
// pages get every string as it is on disk / on the bus, which is not guaranteed to be valid UTF-8
std::string toJson (const nlohmann::json& value);

class BrowserClient : public CefClient,
		      public CefLifeSpanHandler,
		      public CefDisplayHandler,
		      public CefLoadHandler,
		      public CefRequestHandler {
public:
    BrowserClient (CefRefPtr<CefRenderHandler> ptr, const WallpaperEngine::Data::Model::Properties& properties);

    [[nodiscard]] CefRefPtr<CefRenderHandler> GetRenderHandler () override;
    [[nodiscard]] CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler () override;
    [[nodiscard]] CefRefPtr<CefDisplayHandler> GetDisplayHandler () override;
    [[nodiscard]] CefRefPtr<CefLoadHandler> GetLoadHandler () override;
    [[nodiscard]] CefRefPtr<CefRequestHandler> GetRequestHandler () override;

    // WE 2.9: a page from the wallpaper's files never navigates to http(s), and no frame but the main one loads
    // anything (srcdoc and script-filled frames do not navigate); a web address wallpaper's frames take only
    // about:blank, about:srcdoc, data: and blob:
    bool OnBeforeBrowse (
	CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request, bool userGesture,
	bool isRedirect
    ) override;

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

    void OnRenderProcessTerminated (
	CefRefPtr<CefBrowser> browser, TerminationStatus status, int errorCode, const CefString& errorText
    ) override;

    void OnLoadStart (CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, TransitionType transition) override;

    // WE pages expect wallpaperPropertyListener.applyUserProperties once ready, some never render without it
    void OnLoadEnd (CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int httpStatusCode) override;

    [[nodiscard]] bool isLoaded () const { return this->m_loadCount > 0; }

    [[nodiscard]] uint32_t loadCount () const { return this->m_loadCount; }

    void setPageUrl (std::string url) { this->m_pageUrl = std::move (url); }

    /** calls back once the page has run animation frames for a while, a browser that paints has painted by then */
    void setOnPageAnimated (std::function<void ()> callback);

    CefRefPtr<CefRenderHandler> m_renderHandler = nullptr;

    IMPLEMENT_REFCOUNTING (BrowserClient);

private:
    const WallpaperEngine::Data::Model::Properties& m_properties;
    std::atomic<bool> m_closed = false;
    std::atomic<uint32_t> m_loadCount = 0;
    std::string m_pageUrl;
    /** the URL the host itself loaded last, the only one the main frame may navigate to */
    std::string m_directUrl;
    std::function<void ()> m_onPageAnimated;
    /** what the page's frame counter logs, random so that no wallpaper logs it by itself */
    std::string m_animatedToken;
};
}
