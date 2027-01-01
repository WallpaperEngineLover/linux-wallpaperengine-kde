#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/WebBrowser/IPC/WebHostSharedMemory.h"
#include "include/cef_browser.h"

namespace WallpaperEngine::WebBrowser::CEF {
class BrowserClient;

class PageBridge {
public:
    PageBridge (
	CefRefPtr<CefBrowser> browser, const IPC::WebHostSharedMemory& shm,
	const WallpaperEngine::Data::Model::Properties& properties, const BrowserClient& client
    );

    void update ();

private:
    using FileTimes = std::map<std::string, std::filesystem::file_time_type>;

    void forwardAudio (const CefRefPtr<CefFrame>& frame);
    void forwardMedia (const CefRefPtr<CefFrame>& frame);
    void forwardProperties (const CefRefPtr<CefFrame>& frame);
    void forwardPause (const CefRefPtr<CefFrame>& frame);
    void forwardGeneral (const CefRefPtr<CefFrame>& frame);
    void scanDirectories (const CefRefPtr<CefFrame>& frame);

    CefRefPtr<CefBrowser> m_browser;
    const IPC::WebHostSharedMemory& m_shm;
    const WallpaperEngine::Data::Model::Properties& m_properties;
    const BrowserClient& m_client;

    bool m_started = false;
    uint32_t m_seenLoads = 0;
    std::chrono::steady_clock::time_point m_nextAudio;
    uint32_t m_lastMediaSeq = 0;
    uint32_t m_lastPropertiesSeq = 0;
    uint32_t m_lastCoverVersion = 0;
    std::string m_loggedMedia;
    bool m_lastPaused = false;
    std::optional<uint32_t> m_lastFps;
    std::chrono::steady_clock::time_point m_lastDirectoryScan;
    std::map<std::string, FileTimes> m_directories;
    std::set<std::string> m_reportedMissing;
};
}
