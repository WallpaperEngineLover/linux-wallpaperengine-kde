#include "VideoWallpaper.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>
#include <stdexcept>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

#include "AssetJson.h"
#include "FileIo.h"
#include "PathSafety.h"
#include "StyledJsonWriter.h"
#include "WallpaperEngine/Data/Parsers/ProjectParser.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"
#include "WallpaperSource.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace WallpaperEngine::Editor::VideoWallpaper {
namespace {
    struct FormatCloser {
	void operator() (AVFormatContext* context) const { avformat_close_input (&context); }
    };

    struct CodecFreer {
	void operator() (AVCodecContext* context) const { avcodec_free_context (&context); }
    };

    struct FrameFreer {
	void operator() (AVFrame* frame) const { av_frame_free (&frame); }
    };

    struct PacketFreer {
	void operator() (AVPacket* packet) const { av_packet_free (&packet); }
    };

    struct ScalerFreer {
	void operator() (SwsContext* context) const { sws_freeContext (context); }
    };

    using Format = std::unique_ptr<AVFormatContext, FormatCloser>;

    Format openFile (const fs::path& file) {
	AVFormatContext* raw = nullptr;

	if (avformat_open_input (&raw, file.c_str (), nullptr, nullptr) != 0) {
	    return nullptr;
	}

	Format format (raw);

	if (avformat_find_stream_info (format.get (), nullptr) < 0) {
	    return nullptr;
	}

	return format;
    }

    void writeBytes (const fs::path& path, const std::string& text) {
	std::error_code ignored;

	fs::create_directories (path.parent_path (), ignored);
	// not through an existing link
	fs::remove (path, ignored);

	if (!writeText (path, text)) {
	    throw std::runtime_error ("cannot write " + path.string ());
	}
    }
}

Info probe (const fs::path& file) {
    Info info;
    const Format format = openFile (file);

    if (!format) {
	info.error = "not a media file FFmpeg can read";

	return info;
    }

    for (unsigned int i = 0; i < format->nb_streams; i++) {
	const AVStream* stream = format->streams[i];
	const AVCodecParameters* parameters = stream->codecpar;

	if (parameters->codec_type == AVMEDIA_TYPE_AUDIO) {
	    info.hasAudio = true;
	} else if (
	    parameters->codec_type == AVMEDIA_TYPE_VIDEO && info.width == 0 && parameters->width > 0
	    && parameters->height > 0 && !(stream->disposition & AV_DISPOSITION_ATTACHED_PIC)
	) {
	    info.width = parameters->width;
	    info.height = parameters->height;

	    if (const AVCodec* codec = avcodec_find_decoder (parameters->codec_id)) {
		info.codec = codec->name;
	    }

	    const AVRational rate = stream->avg_frame_rate.num > 0 ? stream->avg_frame_rate : stream->r_frame_rate;

	    info.fps = rate.den > 0 ? static_cast<double> (rate.num) / rate.den : 0.0;
	}
    }

    if (info.width == 0) {
	info.error = "no video stream";

	return info;
    }

    info.duration = format->duration > 0 ? static_cast<double> (format->duration) / AV_TIME_BASE : 0.0;
    info.ok = true;

    return info;
}

std::optional<TextureImage> frameAt (const fs::path& file, double seconds, int maxWidth) {
    const Format format = openFile (file);

    if (!format) {
	return std::nullopt;
    }

    int index = -1;

    for (unsigned int i = 0; i < format->nb_streams; i++) {
	if (format->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO
	    && !(format->streams[i]->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
	    index = static_cast<int> (i);

	    break;
	}
    }

    if (index < 0) {
	return std::nullopt;
    }

    const AVStream* stream = format->streams[index];
    const AVCodec* codec = avcodec_find_decoder (stream->codecpar->codec_id);

    if (codec == nullptr) {
	return std::nullopt;
    }

    std::unique_ptr<AVCodecContext, CodecFreer> decoder (avcodec_alloc_context3 (codec));

    if (!decoder || avcodec_parameters_to_context (decoder.get (), stream->codecpar) < 0
	|| avcodec_open2 (decoder.get (), codec, nullptr) < 0) {
	return std::nullopt;
    }

    const double duration = format->duration > 0 ? static_cast<double> (format->duration) / AV_TIME_BASE : 0.0;
    const double target = std::clamp (seconds, 0.0, std::max (0.0, duration - 0.1));

    if (target > 0.0) {
	const auto timestamp = static_cast<int64_t> (target * AV_TIME_BASE);

	av_seek_frame (format.get (), -1, timestamp, AVSEEK_FLAG_BACKWARD);
	avcodec_flush_buffers (decoder.get ());
    }

    std::unique_ptr<AVPacket, PacketFreer> packet (av_packet_alloc ());
    std::unique_ptr<AVFrame, FrameFreer> frame (av_frame_alloc ());
    bool got = false;
    int decoded = 0;

    while (!got && av_read_frame (format.get (), packet.get ()) >= 0) {
	if (packet->stream_index == index && avcodec_send_packet (decoder.get (), packet.get ()) >= 0) {
	    while (avcodec_receive_frame (decoder.get (), frame.get ()) >= 0) {
		const double at = frame->best_effort_timestamp != AV_NOPTS_VALUE
		    ? frame->best_effort_timestamp * av_q2d (stream->time_base)
		    : 0.0;

		decoded++;

		// the first frame after the wanted time; a stream that never gets there gives its last decoded frame
		// after a while
		if (at >= target - 0.001 || decoded > 600) {
		    got = true;

		    break;
		}
	    }
	}

	av_packet_unref (packet.get ());
    }

    if (!got) {
	avcodec_send_packet (decoder.get (), nullptr);
	got = avcodec_receive_frame (decoder.get (), frame.get ()) >= 0;
    }

    if (!got || frame->width <= 0 || frame->height <= 0) {
	return std::nullopt;
    }

    const double scale = std::min (1.0, static_cast<double> (std::max (16, maxWidth)) / frame->width);
    TextureImage image;

    image.width = std::max (2, static_cast<int> (std::lround (frame->width * scale)) & ~1);
    image.height = std::max (2, static_cast<int> (std::lround (frame->height * scale)) & ~1);
    image.rgba.assign (static_cast<size_t> (image.width) * image.height * 4, 0);

    std::unique_ptr<SwsContext, ScalerFreer> scaler (sws_getContext (
	frame->width, frame->height, static_cast<AVPixelFormat> (frame->format), image.width, image.height,
	AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr
    ));

    if (!scaler) {
	return std::nullopt;
    }

    uint8_t* destination[4] = { image.rgba.data (), nullptr, nullptr, nullptr };
    const int strides[4] = { image.width * 4, 0, 0, 0 };

    sws_scale (scaler.get (), frame->data, frame->linesize, 0, frame->height, destination, strides);

    return image;
}

const char* typeName (const ProjectType type) {
    switch (type) {
	case ProjectType::Web:
	    return "web";
	case ProjectType::Image:
	    return "image";
	case ProjectType::Video:
	    break;
    }

    return "video";
}

// Wallpaper Engine makes a still image wallpaper of a picture main file whatever "type" says
std::string projectType (const json& project) {
    const std::string file = stringField (project, "file", "");

    if (Data::Parsers::ProjectParser::typeOfFile (file) == Data::Model::Project::Type_StillImage) {
	return "image";
    }

    return Data::Utils::lowerCase (stringField (project, "type", ""));
}

json projectJson (const Settings& settings) {
    json project = {
	{ "contentrating", settings.contentRating },
	{ "description", settings.description },
	{ "file", settings.file },
	{ "general",
	  { { "properties",
	      { { "schemecolor",
		  { { "order", 0 },
		    { "text", "ui_browse_properties_scheme_color" },
		    { "type", "color" },
		    { "value", settings.schemeColor } } } } } } },
	{ "tags", settings.tags },
	{ "title", settings.title },
	{ "type", typeName (settings.type) },
	{ "version", 1 },
	{ "visibility", "public" },
    };

    if (!settings.preview.empty ()) {
	project["preview"] = settings.preview;
    }

    return project;
}

std::optional<Settings> readSettings (const fs::path& folder) {
    std::error_code error;

    if (!fs::is_regular_file (folder / "project.json", error)) {
	return std::nullopt;
    }

    json project;

    try {
	const auto bytes = readBytes (folder / "project.json");

	project = parseAssetJson (bytes);
    } catch (const std::exception&) {
	return std::nullopt;
    }

    const std::string name = projectType (project);
    const auto types = { ProjectType::Video, ProjectType::Web, ProjectType::Image };
    const auto type = std::ranges::find (types, name, typeName);

    if (type == types.end ()) {
	return std::nullopt;
    }

    Settings settings;

    settings.type = *type;

    settings.title = stringField (project, "title", folder.filename ().string ());
    settings.description = stringField (project, "description", "");
    settings.contentRating = stringField (project, "contentrating", "Everyone");
    settings.file = stringField (project, "file", "");
    settings.preview = stringField (project, "preview", "");

    if (project.contains ("tags") && project["tags"].is_array ()) {
	for (const auto& tag : project["tags"]) {
	    if (tag.is_string ()) {
		settings.tags.push_back (tag.get<std::string> ());
	    }
	}
    }

    if (const json* color = objectAt (project, { "general", "properties", "schemecolor" })) {
	settings.schemeColor = stringField (*color, "value", settings.schemeColor);
    }

    return settings;
}

void writeSettings (const fs::path& folder, const Settings& settings) {
    json project = json::object ();
    std::error_code error;

    if (fs::is_regular_file (folder / "project.json", error)) {
	const auto bytes = readBytes (folder / "project.json");

	project = parseAssetJson (bytes);

	if (!project.is_object ()) {
	    project = json::object ();
	}
    }

    const json fresh = projectJson (settings);

    for (const char* key : { "contentrating", "description", "file", "tags", "title" }) {
	project[key] = fresh[key];
    }

    // the library spells it "Web" and "Video" as often as "web": a type that already means the same is left as it is
    {
	const std::string current = Data::Utils::lowerCase (stringField (project, "type"));

	if (current != typeName (settings.type)) {
	    project["type"] = typeName (settings.type);
	}
    }

    if (settings.preview.empty ()) {
	project.erase ("preview");
    } else {
	project["preview"] = settings.preview;
    }

    // the scheme colour keeps whatever else its property has (order, text), only the value is the editor's
    if (!project.contains ("general") || !project["general"].is_object ()) {
	project["general"] = fresh["general"];
    } else {
	json& properties = project["general"]["properties"];

	if (!properties.is_object ()) {
	    properties = json::object ();
	}

	if (!properties.contains ("schemecolor") || !properties["schemecolor"].is_object ()) {
	    properties["schemecolor"] = fresh["general"]["properties"]["schemecolor"];
	}

	properties["schemecolor"]["value"] = settings.schemeColor;
    }

    for (const char* key : { "version", "visibility" }) {
	if (!project.contains (key)) {
	    project[key] = fresh[key];
	}
    }

    writeBytes (folder / "project.json", writeStyled (project));
}

void copyFile (const fs::path& from, const fs::path& to) {
    std::error_code error;

    fs::create_directories (to.parent_path (), error);
    // a link at the target would be written through: the old name goes first
    fs::remove (to, error);
    fs::copy_file (from, to, fs::copy_options::overwrite_existing);
}

fs::path createProject (const fs::path& workspace, const fs::path& video, Settings settings) {
    std::error_code error;

    if (!fs::is_regular_file (video, error)) {
	throw std::runtime_error ("there is no video file " + video.string ());
    }

    const std::string name = video.filename ().string ();

    if (!plainName (name)) {
	throw std::runtime_error ("the video's file name is not usable");
    }

    if (settings.title.empty ()) {
	settings.title = video.stem ().string ();
    }

    fs::create_directories (workspace);

    const fs::path folder = WallpaperSource::newProjectPath (settings.title, workspace);

    fs::create_directories (folder);

    try {
	copyFile (video, folder / name);
	settings.file = name;
	writeSettings (folder, settings);
    } catch (...) {
	fs::remove_all (folder, error);

	throw;
    }

    return folder;
}

void exportFolder (const fs::path& projectFolder, const fs::path& outFolder) {
    std::error_code error;

    if (fs::exists (outFolder, error)) {
	throw std::runtime_error (outFolder.string () + " exists already");
    }

    const auto settings = readSettings (projectFolder);

    if (!settings || settings->type == ProjectType::Web || !plainName (settings->file)
	|| !fs::is_regular_file (projectFolder / settings->file, error)) {
	throw std::runtime_error (
	    settings && settings->type == ProjectType::Image ? "the project has no picture file"
							     : "the project has no video file"
	);
    }

    fs::create_directories (outFolder);
    copyFile (projectFolder / settings->file, outFolder / settings->file);
    writeBytes (outFolder / "project.json", [&] {
	const auto bytes = readBytes (projectFolder / "project.json");

	return std::string (bytes.begin (), bytes.end ());
    }());

    // a picture may be its own preview, it is copied already
    if (!settings->preview.empty () && settings->preview != settings->file && plainName (settings->preview)
	&& fs::is_regular_file (projectFolder / settings->preview, error)) {
	fs::copy_file (projectFolder / settings->preview, outFolder / settings->preview);
    }
}
}
