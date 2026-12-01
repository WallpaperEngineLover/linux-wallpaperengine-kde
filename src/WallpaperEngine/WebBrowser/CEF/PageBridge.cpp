#include "PageBridge.h"
#include "PropertyAccess.h"
#include "WallpaperEngine/Data/Utils/FileIo.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <ranges>
#include <sstream>

#include "BrowserClient.h"
#include "WallpaperEngine/Data/Parsers/Localization.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"
#include "WallpaperEngine/Logging/Log.h"
#include "include/cef_parser.h"

using namespace WallpaperEngine::WebBrowser::CEF;
using namespace WallpaperEngine::WebBrowser::IPC;
using namespace WallpaperEngine::Data::Model;

namespace {
constexpr std::size_t MAX_COVER_SIZE = 8 * 1024 * 1024;
constexpr auto DIRECTORY_SCAN_INTERVAL = std::chrono::seconds (2);

void runScript (const CefRefPtr<CefFrame>& frame, const std::string& script) {
    frame->ExecuteJavaScript (script, frame->GetURL (), 0);
}

// pages get every string as it is on disk / on the bus, which is not guaranteed to be valid UTF-8
std::string toJson (const nlohmann::json& value) {
    return value.dump (-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

using WallpaperEngine::Data::Utils::lowerExtension;

// Same split Wallpaper Engine makes for directory properties: images unless the project asks for videos
bool matchesFileType (const std::filesystem::path& path, const std::string& fileType) {
    static const std::array images
	= { ".jpg", ".jpeg", ".png", ".gif", ".bmp", ".webp", ".tga", ".tif", ".tiff", ".avif", ".jfif", ".svg" };
    static const std::array videos = { ".mp4", ".webm", ".mkv", ".avi", ".mov", ".m4v", ".ogv", ".wmv", ".flv" };

    const std::string extension = lowerExtension (path);

    if (fileType == "video") {
	return std::ranges::find (videos, extension) != videos.end ();
    }

    return std::ranges::find (images, extension) != images.end ();
}

const char* imageMimeType (const std::string& data) {
    if (data.starts_with ("\x89PNG")) {
	return "image/png";
    }
    if (data.starts_with ("\xFF\xD8")) {
	return "image/jpeg";
    }
    if (data.starts_with ("GIF8")) {
	return "image/gif";
    }
    if (data.size () > 12 && data.compare (0, 4, "RIFF") == 0 && data.compare (8, 4, "WEBP") == 0) {
	return "image/webp";
    }
    if (data.starts_with ("BM")) {
	return "image/bmp";
    }

    return nullptr;
}

// Media players hand out local files, pages get them inline like they do on Windows. Anything that isn't a known
// image format is not sent at all - the path comes from whatever program registered on the bus.
std::string coverDataUrl (const std::string& path) {
    if (path.empty ()) {
	return "";
    }

    std::error_code error;

    if (!std::filesystem::is_regular_file (path, error) || std::filesystem::file_size (path, error) > MAX_COVER_SIZE) {
	return "";
    }

    const std::string data = WallpaperEngine::Data::Utils::readText (path);
    const char* mime = imageMimeType (data);

    if (mime == nullptr) {
	return "";
    }

    return std::string ("data:") + mime + ";base64," + CefBase64Encode (data.data (), data.size ()).ToString ();
}

std::string cssColor (const uint8_t (&color)[3]) {
    return "rgb(" + std::to_string (color[0]) + ", " + std::to_string (color[1]) + ", " + std::to_string (color[2])
	+ ")";
}
}

PageBridge::PageBridge (
    CefRefPtr<CefBrowser> browser, const WebHostSharedMemory& shm, const Properties& properties,
    const BrowserClient& client
) : m_browser (std::move (browser)), m_shm (shm), m_properties (properties), m_client (client) { }

void PageBridge::update () {
    if (!this->m_client.isLoaded ()) {
	return;
    }

    const auto frame = this->m_browser->GetMainFrame ();

    if (!frame) {
	return;
    }

    const auto now = std::chrono::steady_clock::now ();

    if (const uint32_t loads = this->m_client.loadCount (); loads != this->m_seenLoads) {
	this->m_seenLoads = loads;
	this->m_started = false;
	this->m_lastPaused = false;
	this->m_lastFps.reset ();
	this->m_lastMediaSeq = 0;
	this->m_lastCoverVersion = 0;
	this->m_directories.clear ();
    }

    if (!this->m_started) {
	this->m_started = true;
	this->m_lastDirectoryScan = now;

	runScript (frame, "window.__lweMedia&&window.__lweMedia({status:{enabled:true}});");
	this->scanDirectories (frame);

	// the page shim holds the user properties back until this, so pages get their files first
	runScript (frame, "window.__lweDirectoriesReady&&window.__lweDirectoriesReady();");
    }

    this->forwardGeneral (frame);
    this->forwardPause (frame);
    this->forwardAudio (frame);
    this->forwardMedia (frame);
    this->forwardProperties (frame);

    if (now - this->m_lastDirectoryScan >= DIRECTORY_SCAN_INTERVAL) {
	this->m_lastDirectoryScan = now;
	this->scanDirectories (frame);
    }
}

// webwallpaper64 sub_14001FDA0 message 3: a changed pause state calls the page's setPaused(state) unless a pause locked
// it, and
// ___wpxPause/___wpxUnpause stop and start the page's timers, animations and media (the page shim does it in
// __lwePause)
void PageBridge::forwardPause (const CefRefPtr<CefFrame>& frame) {
    const bool paused = this->m_shm.paused.load (std::memory_order_relaxed);

    if (paused == this->m_lastPaused) {
	return;
    }

    this->m_lastPaused = paused;
    runScript (
	frame, paused ? "window.__lwePause&&window.__lwePause(true);" : "window.__lwePause&&window.__lwePause(false);"
    );
}

// message 6: the general settings go to window.wallpaperPropertyListener.applyGeneralProperties, with the language
// replaced by one of WE's language codes (sub_14001FDA0). The shim keeps them until the page has a listener. The host
// of WE calls applyGeneralProperties for every message 6 and only reads the fps key afterwards, so an fps of 0 still
// delivers the language
void PageBridge::forwardGeneral (const CefRefPtr<CefFrame>& frame) {
    const uint32_t fps = this->m_shm.fps.load (std::memory_order_relaxed);

    if (this->m_lastFps == fps) {
	return;
    }

    this->m_lastFps = fps;
    runScript (
	frame,
	"window.__lweGeneral&&window.__lweGeneral({fps:" + std::to_string (fps) + ",language:\""
	    + WallpaperEngine::Data::Parsers::Localization::interfaceLanguage () + "\"});"
    );
}

// WE sends the latest 128 bands unprocessed every 33 ms (sub_14011AF50, webwallpaper64 sub_14000F090)
void PageBridge::forwardAudio (const CefRefPtr<CefFrame>& frame) {
    const auto now = std::chrono::steady_clock::now ();

    if (now < this->m_nextAudio) {
	return;
    }

    this->m_nextAudio = now + std::chrono::milliseconds (33);

    std::string script = "window.__lweAudio&&window.__lweAudio([";
    char number[24];

    for (const auto& audioBand : this->m_shm.audioBands) {
	snprintf (number, sizeof (number), "%.9g,", audioBand.load (std::memory_order_relaxed));
	script += number;
    }

    script.back () = ']';
    script += ");";

    runScript (frame, script);
}

void PageBridge::forwardProperties (const CefRefPtr<CefFrame>& frame) {
    const auto& shm = this->m_shm;
    const uint32_t seq = shm.propertiesSeq.load (std::memory_order_acquire);

    if (seq == this->m_lastPropertiesSeq || seq % 2 != 0) {
	return;
    }

    const std::string text (shm.propertiesText, strnlen (shm.propertiesText, WebHostSharedMemory::PROPERTIES_TEXT));
    std::atomic_thread_fence (std::memory_order_seq_cst);

    if (shm.propertiesSeq.load (std::memory_order_acquire) != seq) {
	return;
    }

    this->m_lastPropertiesSeq = seq;

    nlohmann::json changed = nlohmann::json::object ();
    std::istringstream lines (text);
    std::string line;

    while (std::getline (lines, line)) {
	const auto separator = line.find ('=');

	if (separator == std::string::npos) {
	    continue;
	}

	const std::string name = line.substr (0, separator);
	const auto property = this->m_properties.find (name);

	if (property == this->m_properties.end ()) {
	    continue;
	}

	const auto before = toPageValue (*property->second);

	try {
	    const WallpaperEngine::Debugging::LockGuard lock (propertyValues ());
	    property->second->update (line.substr (separator + 1), DynamicValue::UpdateSource::User);
	} catch (const std::exception& e) {
	    sLog.error ("Ignoring invalid value for property ", name, ": ", e.what ());
	    continue;
	}

	if (const auto after = toPageValue (*property->second); after != before) {
	    changed[name] = { { "value", after } };
	}
    }

    if (!changed.empty ()) {
	runScript (frame, "window.__lweChangedProperties&&window.__lweChangedProperties(" + changed.dump () + ");");
    }
}

void PageBridge::forwardMedia (const CefRefPtr<CefFrame>& frame) {
    const auto& shm = this->m_shm;
    const uint32_t seq = shm.mediaSeq.load (std::memory_order_acquire);

    // odd means the main process is in the middle of writing it
    if (seq == this->m_lastMediaSeq || seq % 2 != 0) {
	return;
    }

    const int32_t state = shm.mediaState;
    const double position = shm.mediaPosition;
    const double duration = shm.mediaDuration;
    const uint32_t coverVersion = shm.mediaCoverVersion;
    const std::string title (shm.mediaTitle, strnlen (shm.mediaTitle, WebHostSharedMemory::MEDIA_TEXT));
    const std::string artist (shm.mediaArtist, strnlen (shm.mediaArtist, WebHostSharedMemory::MEDIA_TEXT));
    const std::string album (shm.mediaAlbum, strnlen (shm.mediaAlbum, WebHostSharedMemory::MEDIA_TEXT));
    const std::string coverPath (shm.mediaCoverPath, strnlen (shm.mediaCoverPath, WebHostSharedMemory::MEDIA_PATH));
    uint8_t palette[5][3];

    std::copy (&shm.mediaPalette[0][0], &shm.mediaPalette[0][0] + 15, &palette[0][0]);
    std::atomic_thread_fence (std::memory_order_seq_cst);

    if (shm.mediaSeq.load (std::memory_order_acquire) != seq) {
	return;
    }

    this->m_lastMediaSeq = seq;

    nlohmann::json event = {
	{ "properties",
	  { { "title", title },
	    { "artist", artist },
	    { "subTitle", "" },
	    { "albumTitle", album },
	    { "albumArtist", artist },
	    { "genres", "" },
	    { "contentType", "" } } },
	{ "playback", { { "state", state } } },
	{ "timeline", { { "position", position }, { "duration", duration } } },
    };

    if (coverVersion != this->m_lastCoverVersion) {
	this->m_lastCoverVersion = coverVersion;

	event["thumbnail"] = {
	    { "thumbnail", coverDataUrl (coverPath) },   { "primaryColor", cssColor (palette[0]) },
	    { "secondaryColor", cssColor (palette[1]) }, { "tertiaryColor", cssColor (palette[2]) },
	    { "textColor", cssColor (palette[3]) },      { "highContrastColor", cssColor (palette[4]) },
	};
    }

    sLog.out (
	"--web-host: media state ", state, " (0 stopped, 1 playing, 2 paused), title '", title, "', artist '", artist,
	"', cover ", coverPath.empty () ? "none" : coverPath
    );

    runScript (frame, "window.__lweMedia&&window.__lweMedia(" + toJson (event) + ");");
}

// polled, this process has nothing to receive change notifications on
void PageBridge::scanDirectories (const CefRefPtr<CefFrame>& frame) {
    for (const auto& [name, property] : this->m_properties) {
	const auto* file = dynamic_cast<const PropertyFile*> (property.get ());

	if (file == nullptr || !file->isDirectory ()) {
	    continue;
	}

	FileTimes current;
	// a relative value would be resolved against the host's working directory
	const std::string directory
	    = std::filesystem::path (file->getString ()).is_absolute () ? file->getString () : std::string ();
	std::error_code error;

	if (!directory.empty () && !std::filesystem::is_directory (directory, error)) {
	    if (this->m_reportedMissing.insert (name).second) {
		sLog.error (
		    "--web-host: directory property ", name, " points to a folder that does not exist: ", directory
		);
	    }
	} else if (!directory.empty ()) {
	    for (std::filesystem::directory_iterator it (directory, error), end; !error && it != end;
		 it.increment (error)) {
		const auto& entry = *it;
		std::error_code entryError;

		if (entry.path ().filename ().string ().starts_with (".") || !entry.is_regular_file (entryError)
		    || !matchesFileType (entry.path (), file->getFileType ())) {
		    continue;
		}

		current[entry.path ().string ()] = entry.last_write_time (entryError);
	    }
	}

	auto& known = this->m_directories[name];
	std::vector<std::string> changed;
	std::vector<std::string> removed;

	for (const auto& [path, time] : current) {
	    if (const auto previous = known.find (path); previous == known.end () || previous->second != time) {
		changed.push_back (path);
	    }
	}

	for (const auto& path : known | std::views::keys) {
	    if (!current.contains (path)) {
		removed.push_back (path);
	    }
	}

	known = std::move (current);

	if (!changed.empty () || !removed.empty ()) {
	    sLog.out (
		"--web-host: directory property ", name, ": ", changed.size (), " new or changed and ", removed.size (),
		" removed file(s) in ", directory
	    );
	}

	if (!changed.empty ()) {
	    runScript (
		frame,
		"window.__lweDirectory&&window.__lweDirectory('added'," + toJson (name) + "," + toJson (changed) + ");"
	    );
	}

	if (!removed.empty ()) {
	    runScript (
		frame,
		"window.__lweDirectory&&window.__lweDirectory('removed'," + toJson (name) + "," + toJson (removed)
		    + ");"
	    );
	}
    }
}
