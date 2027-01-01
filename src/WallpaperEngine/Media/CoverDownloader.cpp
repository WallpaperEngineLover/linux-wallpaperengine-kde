#include "CoverDownloader.h"

#include "CoverImage.h"
#include "WallpaperEngine/Data/Utils/AtomicFile.h"
#include "WallpaperEngine/Data/Utils/Fnv1a.h"
#include "WallpaperEngine/FileSystem/StateDirectory.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Logging/ThreadGuard.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <system_error>

extern "C" {
#include <libavformat/avformat.h>
#include <libavformat/avio.h>
#include <libavutil/dict.h>
}

using namespace WallpaperEngine::Media;

namespace {
constexpr auto DOWNLOAD_DEADLINE = std::chrono::seconds (15);
constexpr size_t MAX_CACHED_COVERS = 64;
constexpr auto KEEP_FRESH = std::chrono::minutes (1);

std::filesystem::path cacheDirectory () {
    const auto root = WallpaperEngine::FileSystem::cacheRoot ();

    return root.empty () ? std::filesystem::temp_directory_path () / "linux-wallpaperengine-covers" : root / "covers";
}

// some FFmpeg builds don't find the CA bundle themselves
const char* certificateBundle () {
    for (const char* path :
	 { "/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/cert.pem" }) {
	if (std::filesystem::exists (path)) {
	    return path;
	}
    }

    return nullptr;
}

bool writeCover (const std::filesystem::path& target, std::span<const uint8_t> bytes) {
    std::error_code error;
    std::filesystem::create_directories (target.parent_path (), error);

    // a short write (full disk) must not become a cover that is served from the cache from then on
    return WallpaperEngine::Data::Utils::writeFileAtomic (
	target, std::string_view (reinterpret_cast<const char*> (bytes.data ()), bytes.size ())
    );
}

struct Interrupt {
    const std::atomic<bool>& cancelled;
    std::chrono::steady_clock::time_point deadline;
};

int shouldAbort (void* opaque) {
    const auto* interrupt = static_cast<const Interrupt*> (opaque);

    return interrupt->cancelled || std::chrono::steady_clock::now () > interrupt->deadline;
}
}

CoverDownloader::CoverDownloader () : m_directory (cacheDirectory ()) { }

CoverDownloader::~CoverDownloader () {
    for (const auto& job : this->m_jobs) {
	job->cancelled = true;
    }

    for (const auto& job : this->m_jobs) {
	if (job->thread.joinable ()) {
	    job->thread.join ();
	}
    }
}

std::filesystem::path CoverDownloader::cachePath (const std::string& url) const {
    return this->m_directory / (WallpaperEngine::Data::Utils::fnv1aHex (url) + ".img");
}

void CoverDownloader::cancelOthers (const std::string& url) {
    for (const auto& job : this->m_jobs) {
	if (job->url != url) {
	    job->cancelled = true;
	}
    }
}

std::optional<std::filesystem::path>
CoverDownloader::cached (const std::string& url, const std::filesystem::path& target) {
    this->cancelOthers (url);

    std::error_code error;

    if (!std::filesystem::is_regular_file (target, error)) {
	return std::nullopt;
    }

    const auto now = std::filesystem::file_time_type::clock::now ();
    const auto written = std::filesystem::last_write_time (target, error);

    if (!error && now - written > KEEP_FRESH) {
	std::filesystem::last_write_time (target, now, error);
    }

    return target;
}

std::optional<std::filesystem::path> CoverDownloader::request (const std::string& url) {
    auto target = this->cachePath (url);

    if (const auto hit = this->cached (url, target)) {
	return hit;
    }

    const bool running = std::ranges::any_of (this->m_jobs, [&] (const auto& job) {
	return job->url == url && !job->cancelled && !job->finished;
    });

    if (running) {
	return std::nullopt;
    }

    auto job = std::make_unique<Job> ();
    job->url = url;
    job->target = std::move (target);

    try {
	job->thread = std::thread ([raw = job.get ()] {
	    WallpaperEngine::Logging::guardThread ("Cover download", [raw] { run (*raw); });
	    raw->finished = true;
	});
    } catch (const std::system_error&) {
	return std::nullopt;
    }

    this->m_jobs.push_back (std::move (job));

    return std::nullopt;
}

std::vector<CoverDownloader::Finished> CoverDownloader::collect () {
    std::vector<Finished> done;

    for (auto it = this->m_jobs.begin (); it != this->m_jobs.end ();) {
	auto& job = **it;

	if (!job.finished) {
	    ++it;
	    continue;
	}

	job.thread.join ();

	done.push_back ({ job.url, job.succeeded ? std::optional (job.target) : std::nullopt });
	it = this->m_jobs.erase (it);
    }

    if (std::ranges::any_of (done, [] (const auto& item) { return item.path.has_value (); })) {
	this->prune ();
    }

    return done;
}

std::optional<std::vector<uint8_t>> CoverDownloader::download (Job& job) {
    // needed by older FFmpeg builds before the first https connection
    static const int networkReady = avformat_network_init ();
    (void)networkReady;

    const Interrupt interrupt { job.cancelled, std::chrono::steady_clock::now () + DOWNLOAD_DEADLINE };
    const AVIOInterruptCB callback { shouldAbort, const_cast<Interrupt*> (&interrupt) };

    AVDictionary* options = nullptr;
    av_dict_set (&options, "rw_timeout", "8000000", 0);
    av_dict_set (&options, "user_agent", "linux-wallpaperengine", 0);
    // keep redirects off file: and other local protocols
    av_dict_set (&options, "protocol_whitelist", "http,https,tcp,tls,crypto", 0);
    av_dict_set (&options, "tls_verify", "1", 0);

    if (const char* bundle = certificateBundle ()) {
	av_dict_set (&options, "ca_file", bundle, 0);
    }

    AVIOContext* io = nullptr;
    const int opened = avio_open2 (&io, job.url.c_str (), AVIO_FLAG_READ, &callback, &options);
    av_dict_free (&options);

    if (opened < 0) {
	if (!job.cancelled) {
	    sLog.error ("Cannot download the cover art ", job.url, " (FFmpeg error ", opened, ")");
	}

	return std::nullopt;
    }

    std::vector<uint8_t> bytes;
    uint8_t chunk[16 * 1024];
    int count = 0;

    while ((count = avio_read (io, chunk, sizeof (chunk))) > 0) {
	bytes.insert (bytes.end (), chunk, chunk + count);

	if (bytes.size () > MAX_COVER_BYTES) {
	    bytes.clear ();
	    break;
	}
    }

    avio_closep (&io);

    // the connection broke or took too long: half a JPEG still decodes and would stay in the cache
    if (count < 0 && count != AVERROR_EOF) {
	if (!job.cancelled) {
	    sLog.error ("The cover art ", job.url, " did not arrive whole (FFmpeg error ", count, ")");
	}

	return std::nullopt;
    }

    return bytes;
}

void CoverDownloader::run (Job& job) {
    const bool embedded = job.url.starts_with ("data:");
    const auto bytes = embedded ? decodeDataUrl (job.url) : download (job);

    if (bytes.has_value () && !job.cancelled) {
	if (!bytes->empty () && decodeCoverImage (*bytes).has_value ()) {
	    job.succeeded = writeCover (job.target, *bytes);
	} else if (embedded) {
	    sLog.error ("The embedded cover art is not a usable image");
	} else {
	    sLog.error ("The cover art ", job.url, " is not a usable image");
	}
    } else if (embedded && !job.cancelled) {
	sLog.error ("The embedded cover art is not base64 data of a size that is kept");
    }

    job.finished = true;
}

void CoverDownloader::prune () const {
    std::error_code error;
    std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> files;

    for (const auto& entry : std::filesystem::directory_iterator (this->m_directory, error)) {
	if (entry.is_regular_file (error) && entry.path ().extension () == ".img") {
	    files.emplace_back (entry.last_write_time (error), entry.path ());
	}
    }

    if (files.size () <= MAX_CACHED_COVERS) {
	return;
    }

    std::ranges::sort (files);

    for (size_t i = 0; i + MAX_CACHED_COVERS < files.size (); i++) {
	std::filesystem::remove (files[i].second, error);
    }
}
