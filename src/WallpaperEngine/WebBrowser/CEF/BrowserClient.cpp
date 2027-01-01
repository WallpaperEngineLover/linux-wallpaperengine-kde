#include "BrowserClient.h"
#include "WebCompat.h"
#include "include/cef_task.h"
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <nlohmann/json.hpp>
#include <random>
#include <sstream>
#include <unordered_map>

using namespace WallpaperEngine::WebBrowser::CEF;
using namespace WallpaperEngine::Data::Model;

// Wallpaper Engine hands web pages colors and vectors as "x y z" and combo values as numbers
// ("value == 1" and switch/case both show up in wallpapers, and the latter is strict)
nlohmann::json WallpaperEngine::WebBrowser::CEF::toPageValue (const DynamicValue& property) {
    std::ostringstream ss;

    switch (property.getType ()) {
	case DynamicValue::Boolean:
	    return nlohmann::json (property.getBool ());
	case DynamicValue::Int:
	    return property.getInt ();
	case DynamicValue::Float:
	    return property.getFloat ();
	case DynamicValue::Vec2:
	    ss << property.getVec2 ().x << " " << property.getVec2 ().y;
	    return ss.str ();
	case DynamicValue::Vec3:
	case DynamicValue::Vec4:
	    ss << property.getVec3 ().x << " " << property.getVec3 ().y << " " << property.getVec3 ().z;
	    return ss.str ();
	case DynamicValue::String:
	    {
		const auto& text = property.getString ();

		if (dynamic_cast<const PropertyCombo*> (&property) == nullptr) {
		    return text;
		}

		int asInt = 0;
		const auto end = text.data () + text.size ();
		const auto parsed = std::from_chars (text.data (), end, asInt);

		if (parsed.ec == std::errc () && parsed.ptr == end) {
		    return asInt;
		}

		char* parsedEnd = nullptr;
		const double asNumber = std::strtod (text.c_str (), &parsedEnd);

		if (!text.empty () && parsedEnd == text.c_str () + text.size () && std::isfinite (asNumber)) {
		    return asNumber;
		}

		return text;
	    }
	default:
	    return property.toString ();
    }
}

std::string WallpaperEngine::WebBrowser::CEF::toJson (const nlohmann::json& value) {
    return value.dump (-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

BrowserClient::BrowserClient (CefRefPtr<CefRenderHandler> ptr, const Properties& properties) :
    m_renderHandler (std::move (ptr)), m_properties (properties) { }

CefRefPtr<CefRenderHandler> BrowserClient::GetRenderHandler () { return m_renderHandler; }

CefRefPtr<CefLifeSpanHandler> BrowserClient::GetLifeSpanHandler () { return this; }

CefRefPtr<CefDisplayHandler> BrowserClient::GetDisplayHandler () { return this; }

CefRefPtr<CefLoadHandler> BrowserClient::GetLoadHandler () { return this; }

CefRefPtr<CefRequestHandler> BrowserClient::GetRequestHandler () { return this; }

bool BrowserClient::OnBeforeBrowse (
    CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefRefPtr<CefRequest> request, bool userGesture,
    bool isRedirect
) {
    const std::string url = request->GetURL ().ToString ();
    const auto web
	= [] (const std::string& address) { return address.starts_with ("http:") || address.starts_with ("https:"); };

    if (url.empty ()) {
	return true;
    }

    if (web (url)) {
	return !web (this->m_pageUrl);
    }

    if (web (this->m_pageUrl)) {
	if (url == "about:blank") {
	    return false;
	}

	return frame->IsMain () || !(url == "about:srcdoc" || url.starts_with ("data:") || url.starts_with ("blob:"));
    }

    if (!frame->IsMain () || isRedirect) {
	return true;
    }

    const auto transition = static_cast<uint32_t> (request->GetTransitionType ());

    if ((transition & TT_FORWARD_BACK_FLAG) != 0) {
	return true;
    }

    if ((transition & TT_DIRECT_LOAD_FLAG) != 0 && (transition & TT_CLIENT_REDIRECT_FLAG) == 0) {
	this->m_directUrl = url;
    }

    return url != this->m_directUrl;
}

void BrowserClient::OnBeforeClose (CefRefPtr<CefBrowser> browser) { this->m_closed = true; }

bool BrowserClient::OnConsoleMessage (
    CefRefPtr<CefBrowser> browser, cef_log_severity_t level, const CefString& message, const CefString& source, int line
) {
    if (!this->m_animatedToken.empty () && message.ToString () == this->m_animatedToken) {
	this->m_onPageAnimated ();
	return true;
    }

    // some wallpapers log continuously, below warnings only the first few messages are forwarded
    static std::atomic<int> chatterBudget = 60;

    if (level < LOGSEVERITY_WARNING && chatterBudget.fetch_sub (1) <= 0) {
	return false;
    }

    // A page that trips over the same error every animation frame (WebGL: INVALID_ENUM from a legacy particle
    // script) would otherwise write hundreds of identical lines a second: show the first few, then every tenfold
    static std::mutex repeatLock;
    static std::unordered_map<std::string, unsigned> repeats;

    const std::string text = message.ToString ();
    unsigned seen = 0;

    {
	std::lock_guard guard (repeatLock);

	// a page with a number or a time in its warnings never repeats one, what comes past this many is not shown
	if (repeats.size () < 4096 || repeats.contains (text)) {
	    seen = ++repeats[text];
	}
    }

    bool show = seen >= 1 && seen <= 3;

    for (unsigned step = 10; !show && step <= seen; step *= 10) {
	show = seen == step;
    }

    if (!show) {
	return false;
    }

    std::cout << "[web console] " << source.ToString () << ":" << line << ": " << text;

    if (seen > 3) {
	std::cout << " (seen " << seen << " times)";
    }

    std::cout << std::endl;
    return false;
}

namespace {
// the 5 s countdown of WE's frame loop, as a task
class RetryLoad : public CefTask {
public:
    RetryLoad (CefRefPtr<CefBrowser> browser, std::string url) :
	m_browser (std::move (browser)), m_url (std::move (url)) { }

    void Execute () override {
	if (m_browser != nullptr && m_browser->GetMainFrame () != nullptr) {
	    m_browser->GetMainFrame ()->LoadURL (m_url);
	}
    }

private:
    CefRefPtr<CefBrowser> m_browser;
    std::string m_url;

    IMPLEMENT_REFCOUNTING (RetryLoad);
};
}

void BrowserClient::OnLoadError (
    CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, ErrorCode errorCode, const CefString& errorText,
    const CefString& failedUrl
) {
    std::cout << "[web load error] " << failedUrl.ToString () << ": " << errorText.ToString () << " (" << errorCode
	      << ")" << std::endl;

    if (frame->IsMain () && !this->m_closed && shouldRetryLoad (errorCode, this->m_pageUrl, failedUrl.ToString ())) {
	std::cout << "[web load error] trying " << this->m_pageUrl << " again in " << PageLoadRetrySeconds << " s"
		  << std::endl;
	CefPostDelayedTask (TID_UI, new RetryLoad (browser, this->m_pageUrl), PageLoadRetrySeconds * 1000);
    }
}

// the page would stand still for good, most often the kernel's memory killer ended its process
void BrowserClient::OnRenderProcessTerminated (
    CefRefPtr<CefBrowser> browser, TerminationStatus status, int errorCode, const CefString& errorText
) {
    if (this->m_closed) {
	return;
    }

    std::cout << "--web-host: the page's process ended (" << errorText.ToString () << "), loading the page again in "
	      << PageLoadRetrySeconds << " s" << std::endl;
    CefPostDelayedTask (TID_UI, new RetryLoad (browser, this->m_pageUrl), PageLoadRetrySeconds * 1000);
}

void BrowserClient::setOnPageAnimated (std::function<void ()> callback) {
    std::random_device random;

    this->m_onPageAnimated = std::move (callback);
    this->m_animatedToken = "lwe-animated-" + std::to_string (random ()) + "-" + std::to_string (random ());
}

void BrowserClient::OnLoadStart (CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, TransitionType transition) {
    if (!frame->IsMain () || this->m_animatedToken.empty ()) {
	return;
    }

    // both a count and a time: Chromium holds a new page's first paint back for up to half a second
    const std::string script = "(function (log, next) { var frames = 0, start = 0; next(function count(now) { "
			       "start = start || now; "
			       "if (++frames >= 20 && now - start >= 1000) log('"
	+ this->m_animatedToken
	+ "'); else next(count); }); })(console.log.bind(console), window.requestAnimationFrame.bind(window));";

    frame->ExecuteJavaScript (script, frame->GetURL (), 0);
}

void BrowserClient::OnLoadEnd (CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, int httpStatusCode) {
    if (!frame->IsMain ()) {
	return;
    }

    nlohmann::json props = nlohmann::json::object ();

    for (const auto& [name, property] : this->m_properties) {
	const auto value = toPageValue (*property);

	props[name] = { { "value", value } };
    }

    // through the page shim (see SubprocessApp) when there is one, it holds on to them for pages whose listener isn't
    // defined yet
    const std::string values = toJson (props);
    const std::string script = "if (window.__lweProperties) { window.__lweProperties(" + values
	+ "); } else if (window.wallpaperPropertyListener && window.wallpaperPropertyListener.applyUserProperties) { "
	  "window.wallpaperPropertyListener.applyUserProperties("
	+ values + "); }";

    frame->ExecuteJavaScript (script, frame->GetURL (), 0);
    this->m_loadCount++;
}
