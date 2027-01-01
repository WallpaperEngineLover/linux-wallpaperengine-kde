#include "WallpaperApplication.h"

#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Data/Parsers/ProjectParser.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/WebBrowser/CEF/BrowserClient.h"
#include "WallpaperEngine/WebBrowser/CEF/PageBridge.h"
#include "WallpaperEngine/WebBrowser/CEF/SharedMemoryRenderHandler.h"
#include "WallpaperEngine/WebBrowser/CEF/SubprocessApp.h"
#include "WallpaperEngine/WebBrowser/IPC/WebHostSharedMemory.h"
#include "WallpaperEngine/WebBrowser/Scheme.h"
#include "include/cef_browser.h"

#include <algorithm>
#include <chrono>
#include <sys/types.h>
#include <thread>
#include <unistd.h>

using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::WebBrowser;
using namespace WallpaperEngine::WebBrowser::IPC;
using WallpaperEngine::Input::MouseClickStatus;

namespace {
// a project whose file is a page address opens that page, "www." gets the http:// CEF adds
std::string pageAddress (const Project& project, const Web& web) {
    // the "w" prefix + workshop id host must match what the scheme handler factory expects to resolve
    if (WallpaperEngine::Data::Parsers::ProjectParser::isWebAddress (web.filename)) {
	return web.filename.starts_with ("www.") ? "http://" + web.filename : web.filename;
    }

    return std::string (WPENGINE_SCHEME) + "://w" + project.workshopId + "/" + web.filename;
}

CefRefPtr<CefBrowser> createHostBrowser (
    const CefRefPtr<CEF::BrowserClient>& client, const std::string& url, bool webAddress, bool dmabufFrames,
    int maximumFPS
) {
    CefWindowInfo windowInfo;
    windowInfo.SetAsWindowless (0);
    // frames come when the main process asks, so they line up with what it presents
    windowInfo.external_begin_frame_enabled = true;
    windowInfo.shared_texture_enabled = dmabufFrames;

    CefBrowserSettings browserSettings;
    // only a ceiling while external begin frames are on, the main process decides when a frame is produced
    browserSettings.windowless_frame_rate = std::max (60, maximumFPS);

    const auto extra = CefDictionaryValue::Create ();
    extra->SetBool (CEF::URL_WALLPAPER, webAddress);

    return CefBrowserHost::CreateBrowserSync (windowInfo, client, url, browserSettings, extra, nullptr);
}

// what the host last told the browser, so one pass of the loop only forwards what changed in shared memory
class HostPump {
public:
    HostPump (
	const CefRefPtr<CefBrowser>& browser, WebHostSharedMemory& shm,
	const CefRefPtr<CEF::SharedMemoryRenderHandler>& renderHandler
    ) :
	m_browser (browser), m_shm (shm), m_renderHandler (renderHandler),
	m_lastFrameRequest (shm.frameRequestSeq.load (std::memory_order_acquire)),
	m_lastBeginFrame (std::chrono::steady_clock::now ()),
	m_lastDesiredWidth (shm.desiredWidth.load (std::memory_order_relaxed)),
	m_lastDesiredHeight (shm.desiredHeight.load (std::memory_order_relaxed)),
	m_lastAudioMuted (shm.audioMuted.load (std::memory_order_relaxed)) {
	this->m_browser->GetHost ()->SetAudioMuted (this->m_lastAudioMuted);
    }

    void run (CEF::PageBridge& bridge) {
	// an engine that was killed asks for nothing, and Chromium has a handler of its own for the kernel's SIGTERM
	const pid_t engine = getppid ();

	while (!this->m_shm.quitRequested.load (std::memory_order_acquire) && getppid () == engine) {
	    this->sendBeginFrame ();

	    CefDoMessageLoopWork ();

	    this->followViewSize ();
	    this->followAudioMute ();

	    bridge.update ();

	    this->forwardPointer ();

	    this->m_shm.waitForFrameRequest (this->m_lastFrameRequest, 1);
	}
    }

private:
    // the heartbeat keeps the page alive while the main process isn't rendering (surface covered, no frame
    // callbacks)
    void sendBeginFrame () {
	const auto now = std::chrono::steady_clock::now ();
	const uint32_t frameRequest = this->m_shm.frameRequestSeq.load (std::memory_order_acquire);

	if (frameRequest != this->m_lastFrameRequest
	    || now - this->m_lastBeginFrame > std::chrono::milliseconds (100)) {
	    this->m_lastFrameRequest = frameRequest;
	    this->m_lastBeginFrame = now;
	    this->m_browser->GetHost ()->SendExternalBeginFrame ();
	}
    }

    void followViewSize () {
	const uint32_t desiredWidth = this->m_shm.desiredWidth.load (std::memory_order_relaxed);
	const uint32_t desiredHeight = this->m_shm.desiredHeight.load (std::memory_order_relaxed);

	// also compare with what CEF was last told, else a resize during CreateBrowserSync is lost (16x17 page)
	const bool viewDiffers
	    = std::clamp (desiredWidth, 1u, this->m_shm.maxWidth) != this->m_renderHandler->viewWidth ()
	    || std::clamp (desiredHeight, 1u, this->m_shm.maxHeight) != this->m_renderHandler->viewHeight ();

	if (!viewDiffers) {
	    this->m_resizeRequested = false;
	}

	if (desiredWidth != this->m_lastDesiredWidth || desiredHeight != this->m_lastDesiredHeight
	    || (viewDiffers && !this->m_resizeRequested)) {
	    this->m_resizeRequested = viewDiffers;
	    this->m_lastDesiredWidth = desiredWidth;
	    this->m_lastDesiredHeight = desiredHeight;
	    this->m_browser->GetHost ()->WasResized ();
	}
    }

    void followAudioMute () {
	const bool desiredAudioMuted = this->m_shm.audioMuted.load (std::memory_order_relaxed);

	if (desiredAudioMuted != this->m_lastAudioMuted) {
	    this->m_lastAudioMuted = desiredAudioMuted;
	    this->m_browser->GetHost ()->SetAudioMuted (this->m_lastAudioMuted);
	}
    }

    void forwardPointer () {
	CefMouseEvent evt;
	evt.x = static_cast<int> (this->m_shm.mouseX.load (std::memory_order_relaxed));
	evt.y = static_cast<int> (this->m_shm.mouseY.load (std::memory_order_relaxed));

	if (evt.x != this->m_lastMouseX || evt.y != this->m_lastMouseY) {
	    this->m_lastMouseX = evt.x;
	    this->m_lastMouseY = evt.y;
	    this->m_browser->GetHost ()->SendMouseMoveEvent (evt, false);
	}

	const auto left = static_cast<MouseClickStatus> (this->m_shm.leftClick.load (std::memory_order_relaxed));
	const auto right = static_cast<MouseClickStatus> (this->m_shm.rightClick.load (std::memory_order_relaxed));

	if (left != this->m_lastLeft) {
	    this->m_browser->GetHost ()->SendMouseClickEvent (
		evt, CefBrowserHost::MouseButtonType::MBT_LEFT, left == WallpaperEngine::Input::Released, 1
	    );
	    this->m_lastLeft = left;
	}

	if (right != this->m_lastRight) {
	    this->m_browser->GetHost ()->SendMouseClickEvent (
		evt, CefBrowserHost::MouseButtonType::MBT_RIGHT, right == WallpaperEngine::Input::Released, 1
	    );
	    this->m_lastRight = right;
	}
    }

    CefRefPtr<CefBrowser> m_browser;
    WebHostSharedMemory& m_shm;
    CefRefPtr<CEF::SharedMemoryRenderHandler> m_renderHandler;

    MouseClickStatus m_lastLeft = WallpaperEngine::Input::Released;
    MouseClickStatus m_lastRight = WallpaperEngine::Input::Released;
    uint32_t m_lastFrameRequest;
    std::chrono::steady_clock::time_point m_lastBeginFrame;
    int m_lastMouseX = -1;
    int m_lastMouseY = -1;
    uint32_t m_lastDesiredWidth;
    uint32_t m_lastDesiredHeight;
    bool m_lastAudioMuted;
    bool m_resizeRequested = false;
};
}

void WallpaperApplication::runWebHost () {
    const auto backgroundIt = this->m_backgrounds.find ("default");

    if (backgroundIt == this->m_backgrounds.end () || !backgroundIt->second->wallpaper->is<Web> ()) {
	sLog.error ("--web-host requires a single Web wallpaper background, none found");
	return;
    }

    if (!this->m_browserContext) {
	sLog.error ("--web-host: CEF was not initialized (setupBrowser() found no Web project?)");
	return;
    }

    const Project& project = *backgroundIt->second;
    const Web& web = *project.wallpaper->as<Web> ();
    const int width = static_cast<int> (this->m_context.settings.general.webHostWidth);
    const int height = static_cast<int> (this->m_context.settings.general.webHostHeight);

    if (width <= 0 || height <= 0) {
	sLog.error ("--web-host: invalid --web-host-width/--web-host-height");
	return;
    }

    auto* shm = attachSharedMemory (this->m_context.settings.general.webHostShm, width, height);

    if (shm == nullptr) {
	sLog.error ("--web-host: failed to attach shared memory ", this->m_context.settings.general.webHostShm);
	return;
    }

    const bool dmabufFrames = this->m_context.settings.general.webHostFrames == "dmabuf"
	&& this->m_context.settings.general.webHostSocket >= 0;

    const CefRefPtr<CEF::SharedMemoryRenderHandler> renderHandler
	= new CEF::SharedMemoryRenderHandler (shm, dmabufFrames ? this->m_context.settings.general.webHostSocket : -1);
    const CefRefPtr<CEF::BrowserClient> client = new CEF::BrowserClient (renderHandler, project.properties);

    const std::string htmlURL = pageAddress (project, web);

    client->setPageUrl (htmlURL);

    if (dmabufFrames) {
	client->setOnPageAnimated ([shm] {
	    if (shm->dmabufSent.load (std::memory_order_relaxed) == 0) {
		shm->dmabufMissing.store (true, std::memory_order_release);
	    }
	});
    }

    sLog.out ("--web-host: creating browser for ", htmlURL, " (pid ", static_cast<long> (getpid ()), ")");

    const CefRefPtr<CefBrowser> browser = createHostBrowser (
	client, htmlURL, WallpaperEngine::Data::Parsers::ProjectParser::isWebAddress (web.filename), dmabufFrames,
	this->m_context.settings.render.maximumFPS
    );

    if (!browser) {
	sLog.error ("--web-host: failed to create the CEF browser");
	shm->helperFailed.store (true, std::memory_order_release);
	closeSharedMemory (shm, this->m_context.settings.general.webHostShm, width, height, false);
	return;
    }

    // a windowless browser is treated as backgrounded by default, which freezes the page's own timers and rAF
    browser->GetHost ()->WasHidden (false);

    shm->helperReady.store (true, std::memory_order_release);

    HostPump pump (browser, *shm, renderHandler);
    CEF::PageBridge bridge (browser, *shm, project.properties, *client);

    pump.run (bridge);

    browser->GetHost ()->CloseBrowser (true);

    // CloseBrowser() is async, give it time to finish before CefShutdown() and before the memory it paints into goes
    for (int i = 0; i < 2000 && !client->isClosed (); i++) {
	CefDoMessageLoopWork ();
	std::this_thread::sleep_for (std::chrono::milliseconds (1));
    }

    closeSharedMemory (shm, this->m_context.settings.general.webHostShm, width, height, false);
}
