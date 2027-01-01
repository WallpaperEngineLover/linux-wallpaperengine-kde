#include "BrowserApp.h"
#include "NvidiaGbm.h"
#include "TestHookPolicy.h"
#include "WPSchemeHandlerFactory.h"
#include "WallpaperEngine/Application/WallpaperApplication.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Data/Parsers/ProjectParser.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/GpuVendor.h"

#include "include/cef_request_context.h"
#include "include/cef_values.h"

#include <cstdlib>
#include <sstream>
#include <string>
#include <string_view>

using namespace WallpaperEngine::WebBrowser::CEF;

BrowserApp::BrowserApp (WallpaperEngine::Application::WallpaperApplication& application) :
    m_application (application) { }

CefRefPtr<CefBrowserProcessHandler> BrowserApp::GetBrowserProcessHandler () { return this; }

bool BrowserApp::localPage () const {
    for (const auto& [screen, project] : this->m_application.getBackgrounds ()) {
	if (project != nullptr && project->wallpaper != nullptr
	    && project->wallpaper->is<WallpaperEngine::Data::Model::Web> ()
	    && !WallpaperEngine::Data::Parsers::ProjectParser::isWebAddress (project->wallpaper->filename)) {
	    return true;
	}
    }

    return false;
}

// webwallpaper64 2.9.74 (`sub_18000EA80`): the renderers of a page from the wallpaper's own files get XSLT off by
// policy
void BrowserApp::OnBeforeChildProcessLaunch (CefRefPtr<CefCommandLine> command_line) {
    if (command_line->GetSwitchValue ("type") == "renderer" && this->localPage ()) {
	command_line->AppendSwitchWithValue ("xslt-enabled-policy", "false");
    }
}

void BrowserApp::OnContextInitialized () {
    // nullptr domain matches every host, the factory picks the project by workshop id
    CefRegisterSchemeHandlerFactory (
	WPENGINE_SCHEME, static_cast<const char*> (nullptr), new WPSchemeHandlerFactory (this->m_application)
    );

    // WE 2.9 sets these on the global context: no printing, clipboard and file system access blocked (2) with any
    // stored per site exceptions cleared
    const auto context = CefRequestContext::GetGlobalContext ();
    const auto setPreference = [&context] (const char* name, const CefRefPtr<CefValue>& value) {
	CefString error;
	if (!context->SetPreference (name, value, error)) {
	    sLog.error ("CEF preference ", name, " not set: ", error.ToString ());
	}
    };

    const auto disabled = CefValue::Create ();
    disabled->SetBool (false);
    const auto blocked = CefValue::Create ();
    blocked->SetInt (2);
    const auto noExceptions = CefValue::Create ();
    noExceptions->SetDictionary (CefDictionaryValue::Create ());

    setPreference ("printing.enabled", disabled);
    // 2.9.74 blocks the device, payment, placement and XR permissions the same way
    for (const char* setting :
	 { "clipboard", "file_system_read_guard", "file_system_write_guard", "notifications", "window_placement",
	   "usb_guard", "hid_guard", "serial_guard", "bluetooth_guard", "bluetooth_scanning", "vr", "ar",
	   "hand_tracking", "payment_handler", "nfc_devices" }) {
	setPreference ((std::string ("profile.default_content_setting_values.") + setting).c_str (), blocked);
	setPreference ((std::string ("profile.content_settings.exceptions.") + setting).c_str (), noExceptions);
    }
}

void BrowserApp::OnBeforeCommandLineProcessing (const CefString& process_type, CefRefPtr<CefCommandLine> command_line) {
    command_line->AppendSwitchWithValue (
	"--disable-features",
	"IsolateOrigins,HardwareMediaKeyHandling,WebContentsOcclusion,RendererCodeIntegrityEnabled,site-per-process,"
	"Autofill,PrivacySandboxAdsAPIs,CalculateNativeWinOcclusion,AttributionReportingCrossAppWeb,"
	"ConversionMeasurement,"
	"AttributionReporting"
	    + std::string (this->localPage () ? ",WebPayments" : "")
    );
    command_line->AppendSwitch ("--disable-back-forward-cache");
    // WE 2.9 turns these web APIs off for wallpapers
    command_line->AppendSwitchWithValue (
	"--disable-blink-features",
	"WebAuth,XSLT,Notifications,PushMessaging,BackgroundFetch,WebUSB,WebHID,Serial,WebBluetooth,EyeDropperAPI,"
	"WebXR,"
	"Presentation,DocumentPictureInPictureAPI,PaymentRequest,AIPromptAPI,FencedFrames,WebNFC,SmartCard,Database,"
	"MachineLearningNeuralNetwork,Fledge"
    );
    // the rest of webwallpaper64.exe's own list
    command_line->AppendSwitch ("--disable-extensions");
    command_line->AppendSwitch ("--disable-pdf-extension");
    command_line->AppendSwitch ("--disable-plugins-discovery");
    command_line->AppendSwitch ("--disable-default-apps");
    command_line->AppendSwitch ("--disable-sync");
    command_line->AppendSwitch ("--disable-gpu-shader-disk-cache");
    // no keyring is ever needed, and without this every process tries (and fails) to reach kwalletd
    command_line->AppendSwitchWithValue ("--password-store", "basic");
    command_line->AppendSwitch ("--disable-site-isolation-trials");
    command_line->AppendSwitch ("--disable-web-security");
    command_line->AppendSwitchWithValue ("--remote-allow-origins", "*");
    command_line->AppendSwitchWithValue ("--autoplay-policy", "no-user-gesture-required");
    command_line->AppendSwitch ("--disable-background-timer-throttling");
    command_line->AppendSwitch ("--disable-backgrounding-occluded-windows");
    command_line->AppendSwitch ("--disable-background-media-suspend");
    command_line->AppendSwitch ("--disable-renderer-backgrounding");
    command_line->AppendSwitch ("--disable-test-root-certs");
    command_line->AppendSwitch ("--disable-bundled-ppapi-flash");
    command_line->AppendSwitch ("--disable-breakpad");
    command_line->AppendSwitch ("--disable-field-trial-config");
    command_line->AppendSwitch ("--no-experiments");

    const char* extra = std::getenv ("LWE_CEF_SWITCHES");

    // Chromium starts its X11 platform even for windowless browsers and exits without an X server: a Flatpak on
    // Wayland (fallback-x11 hides X when Wayland is there) or a session without Xwayland. The headless platform with
    // ANGLE on EGL renders the same, WebGL on the GPU included
    const char* display = std::getenv ("DISPLAY");
    const bool dmabufFrames = m_application.getContext ().settings.general.webHostFrames == "dmabuf";

    if (dmabufFrames && WallpaperEngine::Render::GpuVendor::nvidiaDriverLoaded ()) {
	setenv (PRELOAD_NVIDIA_GBM, "1", 1);
    }

    if (dmabufFrames
	&& (extra == nullptr || std::string_view (extra).find ("--ozone-platform") == std::string_view::npos)) {
	// headless makes no GPU buffers one can share ("unable to allocate frame"), Wayland's come from the
	// compositor's dmabuf support and X11's need DRI3 on the server
	const char* wayland = std::getenv ("WAYLAND_DISPLAY");
	command_line->AppendSwitchWithValue (
	    "--ozone-platform", wayland != nullptr && wayland[0] != '\0' ? "wayland" : "x11"
	);
	command_line->AppendSwitchWithValue ("--use-gl", "angle");
	command_line->AppendSwitchWithValue ("--use-angle", "gl-egl");
    } else if (
	(display == nullptr || *display == '\0')
	&& (extra == nullptr || std::string_view (extra).find ("--ozone-platform") == std::string_view::npos)
    ) {
	command_line->AppendSwitchWithValue ("--ozone-platform", "headless");
	command_line->AppendSwitchWithValue ("--use-gl", "angle");
	command_line->AppendSwitchWithValue ("--use-angle", "gl-egl");
    }

    // Chromium 146's GPU process loses its context on the first decoded video frame under the headless platform
    // ("Could not find SharedImageBackingFactory ... BGRA_8888", then a restart loop and a page that never paints, seen
    // with 2681203626's webm), software decoding is fine; not rechecked on CEF 156
    const bool headlessPlatform
	= (!dmabufFrames && (display == nullptr || *display == '\0')
	   && (extra == nullptr || std::string_view (extra).find ("--ozone-platform") == std::string_view::npos))
	|| (extra != nullptr && std::string_view (extra).find ("--ozone-platform=headless") != std::string_view::npos);

    if (headlessPlatform) {
	command_line->AppendSwitch ("--disable-accelerated-video-decode");
    }

    // debugging: extra Chromium switches, e.g. swiftshader where the GPU process can't start
    if (extra != nullptr) {
	std::istringstream stream (extra);
	std::string word;

	while (stream >> word) {
	    if (weakensWebSandbox (word)) {
		sLog.error ("LWE_CEF_SWITCHES: ignoring ", word, ", it would weaken the web sandbox");
		continue;
	    }

	    if (const auto equals = word.find ('='); equals != std::string::npos) {
		command_line->AppendSwitchWithValue (word.substr (0, equals), word.substr (equals + 1));
	    } else {
		command_line->AppendSwitch (word);
	    }
	}
    }
}
