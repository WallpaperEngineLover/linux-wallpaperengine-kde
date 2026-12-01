#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WebCompat.h"

#include "include/cef_resource_handler.h"
#include "include/wrapper/cef_helpers.h"

namespace WallpaperEngine::Data::Model {
struct Project;
}

namespace WallpaperEngine::WebBrowser::CEF {

using namespace WallpaperEngine::Assets;
using namespace WallpaperEngine::Data::Model;

class WPSchemeHandler : public CefResourceHandler {
public:
    WPSchemeHandler (const Project& project, std::shared_ptr<const std::vector<CompatAction>> compat);

    bool Open (CefRefPtr<CefRequest> request, bool& handle_request, CefRefPtr<CefCallback> callback) override;

    void
    GetResponseHeaders (CefRefPtr<CefResponse> response, int64_t& response_length, CefString& redirectUrl) override;

    void Cancel () override;

    bool
    Read (void* data_out, int bytes_to_read, int& bytes_read, CefRefPtr<CefResourceReadCallback> callback) override;

private:
    void applyCompat (const std::string& file);

    const Project& m_project;
    std::shared_ptr<const std::vector<CompatAction>> m_compat;

    const AssetLocator& m_assetLoader;
    ReadStreamSharedPtr m_contents = nullptr;
    std::string m_mimeType;

    // without a size there is no length or Range support
    bool m_knownSize = false;
    bool m_partial = false;
    int64_t m_totalSize = 0;
    int64_t m_rangeStart = 0;
    int64_t m_remaining = -1;

    IMPLEMENT_REFCOUNTING (WPSchemeHandler);
    WPSchemeHandler (const WPSchemeHandler&) = delete;
    const WPSchemeHandler& operator= (const WPSchemeHandler&) = delete;
};
};