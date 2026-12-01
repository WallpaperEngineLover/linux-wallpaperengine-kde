#include "WPSchemeHandlerFactory.h"
#include "WPSchemeHandler.h"
#include "WallpaperEngine/Application/WallpaperApplication.h"
#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Logging/Log.h"
#include "include/cef_parser.h"
#include "include/wrapper/cef_helpers.h"
#include <iostream>
#include <ranges>

using namespace WallpaperEngine::WebBrowser::CEF;

WPSchemeHandlerFactory::WPSchemeHandlerFactory (const WallpaperEngine::Application::WallpaperApplication& application) :
    m_application (application) { }

CefRefPtr<CefResourceHandler> WPSchemeHandlerFactory::Create (
    CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, const CefString& scheme_name,
    CefRefPtr<CefRequest> request
) {
    CEF_REQUIRE_IO_THREAD ();

    CefURLParts parts;

    if (!CefParseURL (request->GetURL (), parts)) {
	return nullptr;
    }

    // hosts are "w<workshopId>", Chromium rewrites all-digit hosts as IPv4 addresses
    const std::string host = CefString (&parts.host);

    if (host.size () < 2 || host[0] != 'w') {
	return nullptr;
    }

    const std::string workshopId = host.substr (1);

    for (const auto& info : this->m_application.getBackgrounds () | std::views::values) {
	if (info->workshopId == workshopId) {
	    auto& compat = this->m_compat[workshopId];

	    if (compat == nullptr) {
		std::vector<CompatAction> actions;

		try {
		    actions = loadCompatActions (
			this->m_application.getContext ().settings.general.assets,
			info->assetLocator->physicalPath ("project.json").parent_path ()
		    );
		} catch (const std::exception& error) {
		    sLog.error ("Cannot read the web page patches of ", workshopId, ": ", error.what ());
		}

		compat = std::make_shared<const std::vector<CompatAction>> (std::move (actions));
	    }

	    return new WPSchemeHandler (*info, compat);
	}
    }

    std::cout << "WPSchemeHandlerFactory: no loaded project for workshop id " << workshopId
	      << " (request: " << request->GetURL ().ToString () << ")" << std::endl;

    return nullptr;
}