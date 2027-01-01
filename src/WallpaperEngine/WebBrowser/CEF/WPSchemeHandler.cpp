#include "WPSchemeHandler.h"
#include "PropertyAccess.h"
#include "WallpaperEngine/Assets/AssetLoadException.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <set>
#include <sstream>

#include "MimeTypes.h"
#include "WebCompat.h"
#include "include/cef_parser.h"

#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Property.h"
#include <ranges>
#include <vector>

using namespace WallpaperEngine::WebBrowser::CEF;

namespace {
// pages build "file:///" + property URLs a custom scheme can't load, SubprocessApp's scripts rewrite them to this
constexpr auto LOCAL_FILE_PREFIX = "__lwe_file__/";

// called from several threads; a slideshow, a looping video or a page that polls asks for the same files for days
void logOnce (const std::string& line) {
    static std::mutex lock;
    static std::set<std::string> said;
    const std::lock_guard guard (lock);

    if (said.size () < 512 && said.insert (line).second) {
	std::cout << line << std::endl;
    }
}

// A file the user picked through one of the wallpaper's own file properties, or anything inside a directory property
bool isPropertyFile (const Project& project, const std::filesystem::path& path) {
    std::error_code error;
    const auto resolved = std::filesystem::weakly_canonical (path, error);

    if (error) {
	return false;
    }

    struct FileValue {
	std::filesystem::path value;
	bool directory;
    };

    std::vector<FileValue> values;

    {
	const WallpaperEngine::Debugging::LockGuard lock (propertyValues ());

	for (const auto& property : project.properties | std::views::values) {
	    if (const auto* file = dynamic_cast<const PropertyFile*> (property.get ()); file != nullptr) {
		values.push_back ({ file->getString (), file->isDirectory () });
	    }
	}
    }

    for (const auto& [value, directory] : values) {
	// a relative value would be resolved against the host's working directory
	if (!value.is_absolute ()) {
	    continue;
	}

	if (!directory) {
	    if (value == path) {
		return true;
	    }

	    continue;
	}

	const auto root = std::filesystem::weakly_canonical (value, error);

	if (error) {
	    continue;
	}

	const auto relative = resolved.lexically_relative (root);

	if (!relative.empty () && *relative.begin () != "..") {
	    return true;
	}
    }

    return false;
}
}

WPSchemeHandler::WPSchemeHandler (const Project& project, std::shared_ptr<const std::vector<CompatAction>> compat) :
    m_project (project), m_compat (std::move (compat)), m_assetLoader (*this->m_project.assetLocator) { }

bool WPSchemeHandler::Open (CefRefPtr<CefRequest> request, bool& handle_request, CefRefPtr<CefCallback> callback) {
    DCHECK (!CefCurrentlyOn (TID_UI) && !CefCurrentlyOn (TID_IO));

    CefURLParts parts;

    if (!CefParseURL (request->GetURL (), parts)) {
	return false;
    }

    // still percent-encoded ("Corin%20[M3].png")
    const std::string path = CefURIDecode (
	CefString (&parts.path), false,
	static_cast<cef_uri_unescape_rule_t> (UU_SPACES | UU_URL_SPECIAL_CHARS_EXCEPT_PATH_SEPARATORS)
    );

    // path is "/<file>" under this wallpaper's origin, no workshop id to strip
    const std::string file = path.size () > 1 ? path.substr (1) : path;

    try {
	if (const char* mime = MimeTypes::getType (file.c_str ()); !mime) {
	    this->m_mimeType = "application/octet+stream";
	} else {
	    this->m_mimeType = mime;
	}

	if (file.starts_with (LOCAL_FILE_PREFIX)) {
	    // only files picked through (or inside folders of) this wallpaper's properties
	    std::filesystem::path local = "/" + file.substr (std::char_traits<char>::length (LOCAL_FILE_PREFIX));
	    std::error_code error;

	    // the scripts escape '?' because a file name can have one, a "?123" the page put behind it is none
	    if (const auto query = local.native ().rfind ('?');
		query != std::string::npos && !std::filesystem::exists (local, error)) {
		local = local.native ().substr (0, query);
	    }

	    if (!isPropertyFile (this->m_project, local) || !std::filesystem::is_regular_file (local, error)) {
		throw AssetLoadException (
		    "Not a file or directory property of this wallpaper", local,
		    std::make_error_code (std::errc::permission_denied)
		);
	    }

	    logOnce ("--web-host: serving " + local.string () + " to the page");
	    this->m_contents = std::make_shared<std::ifstream> (local, std::ios::binary);
	} else {
	    this->m_contents = this->m_assetLoader.read (file);
	    this->applyCompat (file);
	}

	// Chromium can't demux WebM (Cues at the end) without a length and Range support
	this->m_contents->seekg (0, std::ios::end);
	const int64_t size = this->m_contents->tellg ();
	this->m_contents->seekg (0, std::ios::beg);

	if (size >= 0 && !this->m_contents->fail ()) {
	    this->m_knownSize = true;
	    this->m_totalSize = size;
	    this->m_remaining = size;

	    // "bytes=<start>-[<end>]", the only form media elements send
	    if (const std::string range = request->GetHeaderByName ("Range").ToString ();
		range.starts_with ("bytes=")) {
		const auto dash = range.find ('-');
		const int64_t start = std::strtoll (range.c_str () + 6, nullptr, 10);
		const int64_t last = dash != std::string::npos && dash + 1 < range.size ()
		    ? std::strtoll (range.c_str () + dash + 1, nullptr, 10)
		    : this->m_totalSize - 1;

		if (start >= 0 && start < this->m_totalSize && last >= start) {
		    this->m_partial = true;
		    this->m_rangeStart = start;
		    this->m_remaining = std::min (last, this->m_totalSize - 1) - start + 1;
		    // MemoryStream only implements seekoff
		    this->m_contents->seekg (start, std::ios::beg);
		}
	    }
	} else {
	    this->m_contents->clear ();
	}

	callback->Continue ();
    } catch (const std::exception& e) {
	logOnce ("Cannot read file " + file + ": " + e.what ());
    }

    handle_request = true;

    return true;
}

void WPSchemeHandler::GetResponseHeaders (
    CefRefPtr<CefResponse> response, int64_t& response_length, CefString& redirectUrl
) {
    CEF_REQUIRE_IO_THREAD ();

    if (!this->m_contents) {
	response->SetError (ERR_FILE_NOT_FOUND);
	response->SetStatus (404);
	response_length = 0;
	return;
    }

    response->SetMimeType (this->m_mimeType);

    if (this->m_knownSize) {
	response->SetHeaderByName ("Accept-Ranges", "bytes", true);

	if (this->m_partial) {
	    response->SetStatus (206);
	    response->SetHeaderByName (
		"Content-Range",
		"bytes " + std::to_string (this->m_rangeStart) + "-"
		    + std::to_string (this->m_rangeStart + this->m_remaining - 1) + "/"
		    + std::to_string (this->m_totalSize),
		true
	    );
	} else {
	    response->SetStatus (200);
	}

	response_length = this->m_remaining;
	return;
    }

    response->SetStatus (200);

    // signals an unknown-length file
    response_length = -1;
}

void WPSchemeHandler::Cancel () { CEF_REQUIRE_IO_THREAD (); }

bool WPSchemeHandler::Read (
    void* data_out, int bytes_to_read, int& bytes_read, CefRefPtr<CefResourceReadCallback> callback
) {
    DCHECK (!CefCurrentlyOn (TID_UI) && !CefCurrentlyOn (TID_IO));

    bytes_read = 0;

    if (this->m_contents->eof () || this->m_remaining == 0) {
	return false;
    }

    if (this->m_remaining > 0) {
	bytes_to_read = static_cast<int> (std::min<int64_t> (bytes_to_read, this->m_remaining));
    }

    try {
	this->m_contents->read (static_cast<std::istream::char_type*> (data_out), bytes_to_read);
    } catch (std::ios::failure&) {
	bytes_read = -1;
	return false;
    }

    bytes_read = static_cast<int> (this->m_contents->gcount ());

    if (this->m_remaining > 0) {
	this->m_remaining -= bytes_read;
    }

    return true;
}
// WE's page fixes for a few old workshop items (assets/zcompat/web/<id>.json), done on the way out instead of on disk
void WPSchemeHandler::applyCompat (const std::string& file) {
    if (this->m_compat->empty ()) {
	return;
    }

    const auto wanted = std::filesystem::path (file).lexically_normal ();
    std::string content;
    bool read = false;

    for (const auto& action : *this->m_compat) {
	if (action.file != wanted) {
	    continue;
	}

	if (!read) {
	    content.assign (std::istreambuf_iterator<char> (*this->m_contents), std::istreambuf_iterator<char> ());
	    read = true;
	}

	content = applyCompatAction (std::move (content), action);
    }

    if (read) {
	this->m_contents = std::make_shared<std::istringstream> (std::move (content), std::ios::binary);
    }
}
